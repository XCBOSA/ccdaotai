"""Bake guest-only 2800 branches from a pinned DEM and reviewed OSM extracts.

Usage: python tools/bake-branches.py WEB_PROJECT NEAR.osm NORTH.osm SOUTH.osm
Requires numpy, rasterio and scipy (no runtime dependencies for CCD).
"""
from pathlib import Path
import argparse
import hashlib
import heapq
import json
import math
import struct
import xml.etree.ElementTree as ET

import numpy as np
import rasterio
from rasterio.warp import transform
from scipy.ndimage import map_coordinates
from scipy.spatial import cKDTree


def smooth(v):
    v = np.clip(v, 0, 1)
    return v * v * (3 - 2 * v)


def resample(points, interval):
    distance = np.linalg.norm(np.diff(points, axis=0), axis=1)
    keep = np.r_[True, distance > .02]
    points = np.asarray(points)[keep]
    marks = np.r_[0, np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1))]
    marks_out = np.linspace(0, marks[-1], int(np.ceil(marks[-1] / interval)) + 1)
    return np.column_stack([np.interp(marks_out, marks, a) for a in points.T]), marks_out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path)
    parser.add_argument("xml", nargs="+", type=Path)
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[1] / "Contents/Assets")
    args = parser.parse_args()
    out = args.output
    manifest = json.loads((args.project / "public/assets/worlds/aotai/manifest.json").read_text())
    dem_path = args.project / "assets/source/aotai/aotai-region-30m.tif"
    ox = manifest["origin"]["easting"] - 19912
    oz = manifest["origin"]["northing"] + 7584
    with rasterio.open(dem_path) as raster:
        if raster.crs.to_epsg() != 32648:
            raise ValueError("Unexpected survey CRS")
        dem = raster.read(1)
        pix0, row0, stepx, stepz = raster.transform.c, raster.transform.f, raster.transform.a, raster.transform.e

    def height(points):
        x, z = np.moveaxis(points, -1, 0)
        return map_coordinates(dem, [(z + oz - row0) / stepz - .5, (x + ox - pix0) / stepx - .5],
                               order=1, mode="nearest") - 1850

    nodes, ways = {}, {}
    for path in args.xml:
        root = ET.parse(path).getroot()
        nodes.update({int(x.attrib["id"]): (float(x.attrib["lon"]), float(x.attrib["lat"])) for x in root.findall("node")})
        ways.update({int(x.attrib["id"]): ([int(n.attrib["ref"]) for n in x.findall("nd")], x.attrib["version"])
                     for x in root.findall("way")})
    sources = {}

    def extract(way, reverse=False, begin=None, end=None):
        refs, version = ways[way]
        sources[str(way)] = int(version)
        refs = refs[::-1] if reverse else refs
        if begin is not None:
            refs = refs[refs.index(begin):]
        if end is not None:
            refs = refs[:refs.index(end) + 1]
        return refs

    def chain(*pieces):
        refs = pieces[0][:]
        for more in pieces[1:]:
            if refs[-1] != more[0]:
                raise ValueError(f"Unmapped connection: {refs[-1]} and {more[0]}")
            refs.extend(more[1:])
        return refs

    def project(refs):
        longitude, latitude = zip(*(nodes[k] for k in refs))
        x, z = transform("EPSG:4326", "EPSG:32648", longitude, latitude)
        return np.column_stack([np.asarray(x) - ox, np.asarray(z) - oz])

    south_refs = chain(extract(429805422, end=6078625171), extract(647204059), extract(405435557),
                       extract(405435573), extract(405435566, reverse=True), extract(1487071639, reverse=True),
                       extract(405435565, reverse=True, begin=4563202010, end=4076387651))
    logging_road = project([4076388813])[0]
    south = project(south_refs)
    south_water = project(extract(159641210))
    north_water = project(chain(extract(491494612), extract(491494614), extract(491494611)))
    spur = project(extract(429805422))

    # Link to the exact point in the unaffected CCD mainline. No parallel
    # route is fabricated on the ridge and no legacy chainage is shifted.
    main_archive = (out / "aotai-upper.lwa").read_bytes()
    main_count, tile_count = struct.unpack_from("<II", main_archive, 4)
    mainline = np.frombuffer(main_archive, "<f4", count=main_count * 5, offset=16).reshape(-1, 5)
    index = int(np.argmin(np.linalg.norm(mainline[:, :2] - south[0], axis=1)))
    junction = mainline[index]
    if np.linalg.norm(junction[:2] - south[0]) > 3:
        raise ValueError("OSM camp junction must be on the CCD mainline")

    # North is an expressly fictional in-game tread across real geography,
    # not a surveyed/safe route. Reach the west bank of the mapped canyon;
    # the stream geometry never becomes a walkable track or escape advice.
    # A slope-aware local DEM search controls the approach and each canyon
    # traverse. Scenic bank goals follow the mapped channel's orientation.
    north_river, _ = resample(north_water, 24)
    first_bank = int(np.argmin(np.linalg.norm(north_river - [21100, -8380], axis=1)))
    last_bank = int(np.argmin(np.linalg.norm(north_river - [20400, -2700], axis=1)))
    river_slice = north_river[first_bank:last_bank + 1]
    tangent = np.gradient(river_slice, axis=0)
    offset = np.column_stack([-tangent[:, 1], tangent[:, 0]])
    offset /= np.maximum(.01, np.linalg.norm(offset, axis=1)[:, None])
    banks = river_slice + 35 * offset
    wet = cKDTree(north_river)
    scale = 12

    def traverse(a, b):
        lo = np.floor((np.minimum(a, b) - 420) / scale) * scale
        hi = np.ceil((np.maximum(a, b) + 420) / scale) * scale
        nx, nz = (np.rint((hi - lo) / scale).astype(int) + 1)
        ix, iz = np.meshgrid(np.arange(nx), np.arange(nz))
        grid = lo + scale * np.stack([ix, iz], axis=-1)
        heights = height(grid).reshape(-1)
        bank_dist = wet.query(grid.reshape(-1, 2))[0]
        i, j = np.rint((a - lo) / scale).astype(int)
        u, v = np.rint((b - lo) / scale).astype(int)
        start, goal = j * nx + i, v * nx + u
        todo, score, prior = [(0, 0, start)], {start: 0}, {}
        while todo:
            _, cost, p = heapq.heappop(todo)
            if p == goal:
                break
            if cost != score[p]:
                continue
            z, x = divmod(p, nx)
            for dz, dx in ((-1,0),(1,0),(0,-1),(0,1),(-1,-1),(1,1),(1,-1),(-1,1)):
                if not (0 <= z + dz < nz and 0 <= x + dx < nx):
                    continue
                q = p + dz * nx + dx
                d = scale * math.hypot(dx, dz)
                dh = float(heights[q] - heights[p])
                # The canyon ribbon is not a road. Give the riverbed very
                # high cost and favor gentle movement along the banks.
                w = d * (1 + 5 * (dh/d)**2 + 8 * max(0, 1-bank_dist[q]/32)**2) + max(0, dh) * 1.8
                new = cost + w
                if new < score.get(q, math.inf):
                    score[q], prior[q] = new, p
                    heapq.heappush(todo, (new + scale * math.hypot(u-x-dx, v-z-dz), new, q))
        if goal not in score:
            raise ValueError("North canyon scenic traverse is disconnected")
        path = []
        p = goal
        while p != start:
            z, x = divmod(p, nx)
            path.append(lo + np.array([x, z]) * scale)
            p = prior[p]
        return np.vstack([a, np.array(path[::-1])[:-1], b]) if len(path) > 1 else np.vstack([a, b])

    # Alternating banks reproduce the physical character of the gorge:
    # leave the river only to clear a cliff, then cross at a shallower
    # stretch. The passage and the crossing sites are game design.
    north_pieces=[spur[:-1]]
    previous=spur[-1]
    side=1
    fords=[]
    river_y=height(river_slice)
    for k in range(0,len(river_slice)-8,19):
        bank=river_slice[k]+side*35*offset[k]
        north_pieces.append(traverse(previous,bank)[:-1])
        previous=bank
        if not k or (k//19)%3==0:
            continue
        candidates=range(k,min(len(river_slice)-5,k+6))
        c=min(candidates,key=lambda j:abs(float(river_y[j+2]-river_y[j-2])))
        pivot=river_slice[c]
        approach=pivot+side*22*offset[c]
        exit=pivot-side*21*offset[c]
        north_pieces.append(traverse(previous,approach)[:-1])
        north_pieces.append(np.vstack([approach,pivot]))
        fords.append(pivot)
        previous=exit
        side=-side
    end=river_slice[-1]+side*35*offset[-1]
    north_pieces.append(traverse(previous,end))
    north=np.vstack(north_pieces)
    south[0] = north[0] = junction[:2]

    # Keep authored ledges near the old camp solid. Where a branch leaves
    # the ledge, grade the tread up to its real top instead of filtering
    # away the matching collision cells at runtime.
    collision = (out / "aotai-collision.lwc").read_bytes()
    collision_count = struct.unpack_from("<I",collision,4)[0]
    blocks = []
    for i in range(collision_count):
        off = 16 + 516*i
        x,z = struct.unpack_from("<hh",collision,off)
        if np.linalg.norm(np.array([8*x,8*z])-junction[:2])>530:
            continue
        values=np.frombuffer(collision,"<i2",256,off+4).reshape(16,16)
        j,k=np.where(values>-32768)
        if len(j):
            blocks.append(np.column_stack([8*x+.5*k+.25,8*z+.5*j+.25,values[j,k]/16]))
    contact = np.vstack(blocks)
    contact_tree = cKDTree(contact[:,:2])

    def make_trail(raw):
        xyz, marks = resample(raw, 2)
        y = height(xyz).astype(float)
        # Keep the grade continuous through the existing art at the junction.
        y = np.where(marks < 95, y + (junction[2] - y[0]) * (1 - smooth(marks / 95)), y)
        d,q=contact_tree.query(xyz,k=24)
        y=np.maximum(y,np.max(np.where(d<5,contact[q,2]+.11-d*.22,-1e9),axis=1))
        y[0] = junction[2]
        for i in range(1, len(y)):
            span = (marks[i] - marks[i-1]) * .54
            y[i] = np.clip(y[i], y[i-1] - span, y[i-1] + span)
        for i in range(len(y)-2, 0, -1):
            span = (marks[i+1] - marks[i]) * .57
            y[i] = np.clip(y[i], y[i+1] - span, y[i+1] + span)
        width = np.full(len(y), 1.25)
        return np.column_stack([xyz, y, width, marks]).astype("<f4")

    north, south = make_trail(north), make_trail(south)
    offset = int(np.argmin(np.linalg.norm(south[:, :2] - logging_road, axis=1)))
    south[:, 3] += 2.25 * smooth((south[:, 4] - south[offset, 4]) / 38)
    trails = [north, south]
    north_tree=cKDTree(north[:,:2])
    ford_knots=sorted(set(map(int,north_tree.query(np.array(fords))[1])))
    rope_edges=[]
    metre, y=north[:,4],north[:,2]
    for low,high in ((.28,.43),(.46,.64),(.68,.91)):
        candidates=np.arange(int(low*len(y)),int(high*len(y)))
        candidates=candidates[(wet.query(north[candidates,:2])[0]>16) &
            (np.min(np.abs(candidates[:,None]-np.array(ford_knots)[None,:]),axis=1)>35)]
        best=int(candidates[np.argmax(y[candidates]-y[candidates+8])])
        if y[best]-y[best+8]<3:
            raise ValueError("No prominent enough north cliff for rope travel")
        rope_edges.append((best,best+8))
    tunnel=int(np.argmin(np.abs(south[:,4]-15000)))

    # Extend only the southern raster rows for 核桃坪. Keep all previously
    # shipped pixels (and the existing mainline navigation and saves).
    far = bytearray((out / "aotai-wide.lwg").read_bytes())
    scree = bytearray((out / "aotai-scree.lwr").read_bytes())
    fw, fh, fx, fz = struct.unpack_from("<HHii", far, 4)
    # Rebuild only derived rows, even when this command is run twice.
    # The shipped ridge and its original pixels remain byte-for-byte.
    if fz < -15360:
        drop=(-15360-fz)//32
        del far[32:32+drop*fw*4]
        del scree[24:24+drop*fw]
        fh-=drop
        fz=-15360
    target = -25600
    if fz > target:
        rows = (fz - target) // 32
        assert rows * 32 == fz - target and fh + rows <= 32 * 32 + 1
        gx, gz = np.meshgrid(fx+32*np.arange(fw), target+32*np.arange(rows))
        h = height(np.stack([gx, gz], axis=-1))
        old_edge = np.frombuffer(far, "<i4", fw, 32) / 32 - height(np.column_stack([gx[0], np.full(fw, fz)]))
        h += (1 - smooth((fz-gz) / 320)) * old_edge
        far[32:32] = np.rint(h * 32).astype("<i4").tobytes()
        scree[24:24] = bytes(rows * fw)
        for data, size in ((far, 24), (scree, 20)):
            struct.pack_into("<H", data, 6, fh + rows)
            struct.pack_into("<i", data, 12, target)
            struct.pack_into("<I", data, size, fw * (fh + rows))
        fh, fz = fh + rows, target
    far_grid = np.frombuffer(far, "<i4", fw * fh, 32).reshape(fh, fw) / 32

    def coarse_at(points):
        x,z = np.moveaxis(points,-1,0)
        a,b = (x-fx)/32,(z-fz)/32
        i,j = np.clip(a.astype(int),0,fw-2),np.clip(b.astype(int),0,fh-2)
        u,v = a-i,b-j
        p,q,r,s = far_grid[j,i],far_grid[j,i+1],far_grid[j+1,i],far_grid[j+1,i+1]
        return np.where(u+v<=1,p+(q-p)*u+(r-p)*v,s+(r-s)*(1-u)+(q-s)*(1-v))

    old_at = {}
    for i in range(tile_count):
        p = 16 + main_count * 20 + i * 590
        tx,tz = struct.unpack_from("<hh", main_archive, p)
        old_at[tx,tz] = np.frombuffer(main_archive,"<i2",289,p+12).reshape((17,17))/16
    old_tree = cKDTree(mainline[::2,:2])
    skeletons = [cKDTree(t[:, :2]) for t in trails]
    river_dense = [resample(river, 3)[0] for river in (north_water, south_water)]
    rivers = [cKDTree(r) for r in river_dense]

    # Mark a DEM-selected cascade profile near each playable bank. These
    # stage viewpoints illustrate valley morphology, not confirmed named falls.
    cascade_rows = []
    for trail, waterline, tree in zip(trails, river_dense, skeletons):
        raw = height(waterline)
        windows = 10
        cut = raw[:-windows] - raw[windows:]
        g, ni = tree.query(waterline[windows//2:-windows//2])
        feasible = (g > 11) & (g < 43) & (trail[ni,4] > 600) & (trail[ni,4] < trail[-1,4]-650)
        if not np.any(feasible):
            raise ValueError("No terrain-supported scenic cascade beside the route")
        best=None
        for k in np.argsort(np.where(feasible,cut - g*.13,-1.e9))[-100:]:
            if not feasible[k] or cut[k]<4:
                continue
            a,b=waterline[k],waterline[k+windows]
            for index in range(max(1,ni[k]-5),min(len(trail)-1,ni[k]+6)):
                p=trail[index]
                centre=(a+b)*.5
                gap=np.linalg.norm(p[:2]-centre)
                if not 10 < gap < 52:
                    continue
                t=np.linspace(.10,.91,11)
                aim=(raw[k]+raw[k+windows])*.5-.6
                eye=p[2]+2.0
                los=height(p[:2]+(centre-p[:2])*t[:,None])-(eye+(aim-eye)*t)
                occluded=np.maximum(0,los+.45).max()
                score=float(cut[k]*.72-gap*.18-5.7*occluded-abs(eye-aim)*.31)
                if best is None or score>best[0]:
                    best=(score,index,a,b,raw[k]-.55,raw[k+windows]-1.2)
        if best is None:
            raise ValueError("No cascade with a player approach")
        cascade_rows.append(best[1:])

    tiles = set()
    for t in trails:
        for x,z in t[::8,:2]:
            a,b = (int(math.floor(x/32)),int(math.floor(z/32)))
            tiles.update((a+i,b+j) for i in range(-2,3) for j in range(-2,3))
    for _, a, b, *_ in cascade_rows:
        x, z = (a + b) * .5
        i, j = (int(math.floor(x/32)),int(math.floor(z/32)))
        tiles.update((i+u,j+v) for u in range(-2,3) for v in range(-2,3))
    # Where the new tread crosses an existing fine tile, retain its terrain
    # outside the narrow branch paint. Baking both sides together avoids
    # introducing a height step on the seam of a walking route.
    fresh = sorted(tiles, key=lambda k:(k[1],k[0]))
    if len(fresh) > 16000:
        raise ValueError("Branch tile budget exceeded")
    channel_parts = []
    for raw, skeleton, index in zip((north_water, south_water), skeletons, range(2)):
        coords, marks = resample(raw, 5)
        grade = np.convolve(np.pad(height(coords),2,mode="edge"),[.08,.17,.5,.17,.08],mode="valid")
        # Width expands through the South's lower tree-lined valley; use
        # the narrow, broken-up channel scale in the northern slot canyon.
        w = (1.15 if index==0 else 1.65) + .55*marks/marks[-1] + .45*np.sin(marks*.096)**2
        near = skeleton.query(coords)[0]
        segments = []
        for begin in range(0,len(coords)-1,24):
            end=min(begin+25,len(coords))
            if min(near[begin:end])>165:
                continue
            t = np.column_stack([coords[begin:end],grade[begin:end]-1.15,w[begin:end]]).astype("<f4")
            segments.append(t)
        channel_parts.extend(segments)
    if len(channel_parts)>255:
        raise ValueError(f"Stream batch budget exceeded: {len(channel_parts)}")
    payload = bytearray(struct.pack("<4sIIIfIIII",b"LWB3",len(north),len(south),len(fresh),float(junction[4]),
                                    len(channel_parts),len(ford_knots),len(rope_edges),tunnel))
    for t in trails:
        payload += t.tobytes()
    for index,a,b,top,bottom in cascade_rows:
        # Save the viewpoint knot and the water's measured-channel segment.
        payload += struct.pack("<I6f",index,*a,*b,float(top),float(bottom))
    for i in ford_knots:
        payload+=struct.pack("<I",i)
    for a,b in rope_edges:
        payload+=struct.pack("<II",a,b)
    for part in channel_parts:
        payload += struct.pack("<I",len(part)) + part.tobytes()
    xx,zz = np.meshgrid(np.arange(17)*2,np.arange(17)*2)
    for tx,tz in fresh:
        points = np.stack([xx + tx*32, zz + tz*32], axis=-1)
        gr = height(points)
        base = coarse_at(points)
        near = [idx.query(points) for idx in skeletons]
        choose = near[1][0] < near[0][0]
        gap = np.minimum(near[0][0],near[1][0])
        along = np.where(choose,south[near[1][1],4],north[near[0][1],4])
        alt = np.where(choose,south[near[1][1],2],north[near[0][1],2])
        span = np.where(choose,south[near[1][1],3],north[near[0][1],3])
        water = np.minimum(rivers[0].query(points)[0],rivers[1].query(points)[0])
        old_gap = old_tree.query(points)[0]
        # Raised branch tread carries only as far as the playable bench.
        # The near-bank walls and distant slopes retain DEM elevations.
        path_mix = (1 - smooth((gap-span*.55-1.8)/4.8)) * smooth((old_gap-2.7)/8.5)
        tile_fade = 1 - smooth((gap-27)/38)
        t = base + (gr-base)*tile_fade
        t -= (1-smooth(water/5.5))*tile_fade*2.3
        if (tx,tz) in old_at:
            t = old_at[tx,tz].copy()
        for ox_,oz_,sel,other in ((-1,0,(slice(None),0),(slice(None),16)),
                                  (1,0,(slice(None),16),(slice(None),0)),
                                  (0,-1,(0,slice(None)),(16,slice(None))),
                                  (0,1,(16,slice(None)),(0,slice(None)))):
            neighbour = (tx+ox_,tz+oz_)
            if neighbour in old_at:
                t[sel] = old_at[neighbour][other]
        # Locally incise a stepped rock channel into the surveyed shoulder.
        # The water and the visible cut share the same profile and pool.
        for k,(_,a,b,high,low) in enumerate(cascade_rows):
            if np.linalg.norm(np.array([tx*32+16,tz*32+16])-(a+b)*.5)>72:
                continue
            length=np.linalg.norm(b-a)
            axis=(b-a)/length
            u=np.sum((points-a)*axis,axis=-1)
            h=np.clip(u/length,0,1)
            side=np.linalg.norm(points-a-u[:,:,None]*axis,axis=-1)
            fall=.20*h+.29*smooth((h-.18)/.09)+.29*smooth((h-.48)/.085)+.22*smooth((h-.73)/.10)
            w=2.4 if k==0 else 3.05
            channel=(1-smooth((side-w)/3.7))*smooth((u+9)/6)*(1-smooth((u-length-4)/9))
            bed=high+(low-high)*fall-.62
            t+=np.minimum(0,bed-t)*channel
            pool=np.sqrt(((u-length-2.4)/6.2)**2+(side/(w+1.45))**2)
            t+=np.minimum(0,low-1.42-t)*(1-smooth((pool-.71)/.67))
        t += (alt-t)*path_mix
        for ox_,oz_,sel,other in ((-1,0,(slice(None),0),(slice(None),16)),
                                  (1,0,(slice(None),16),(slice(None),0)),
                                  (0,-1,(0,slice(None)),(16,slice(None))),
                                  (0,1,(16,slice(None)),(0,slice(None)))):
            neighbour = (tx+ox_,tz+oz_)
            if neighbour in old_at and neighbour not in tiles:
                t[sel] = old_at[neighbour][other]
            elif neighbour not in tiles:
                t[sel] = base[sel]
        channel = float(water[8,8])
        cover = int(224*smooth((channel-5)/25))
        kind = 2 if choose[8,8] else 1
        payload += struct.pack("<hhf4B",tx,tz,float(along[8,8]),cover,205,171,kind)
        payload += np.rint(t*16).astype("<i2").tobytes()
    (out / "aotai-branches.lwb").write_bytes(payload)
    (out / "aotai-wide.lwg").write_bytes(far)
    (out / "aotai-scree.lwr").write_bytes(scree)
    (out / "aotai-branches-provenance.json").write_text(json.dumps({
        "dem": "Copernicus GLO-30 from original Aotai map, SHA-256 " + hashlib.sha256(dem_path.read_bytes()).hexdigest(),
        "osmWays": sources, "attribution": "© OpenStreetMap contributors, ODbL 1.0",
        "notes": ["South uses connected mapped ways to the road at 核桃坪; terminal is a village approach.",
                  "North is a game-only tread staged beside the mapped 白云峡 stream on a real DEM.",
                  "Cascade profiles are synthesized from steep river reaches; not surveyed named waterfalls."],
        "references": ["https://www.8264.com/youji/2157843.html", "https://www.8264.com/youji/5695120.html",
                       "https://www.8264.com/youji/5734660.html"],
        "junction": float(junction[4]), "lengths": [float(t[-1,4]) for t in trails],
        "streamParts": len(channel_parts),
        "northernFords": len(ford_knots),"ropeDrops": [round(float(y[a]-y[b]),2) for a,b in rope_edges],
        "southernTunnelMetre": float(south[tunnel,4]),
        "archiveSHA256": {name:hashlib.sha256(b).hexdigest() for name,b in
                          (("aotai-branches.lwb",payload),("aotai-wide.lwg",far),("aotai-scree.lwr",scree))},
        "cascadeMetres": [float(t[c[0],4]) for t,c in zip(trails,cascade_rows)]
        }, indent=2, ensure_ascii=False) + "\n")
    print("Baked", len(fresh), "tiles;", [round(float(t[-1,4])) for t in trails], "metres")


if __name__ == "__main__":
    main()
