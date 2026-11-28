"""Bake original GLB rig poses, UVs and a color/coverage atlas for CCD's SDL renderer."""
from array import array
from math import copysign, floor
from pathlib import Path
from struct import pack
import sys

import bpy

source, destination = sys.argv[sys.argv.index("--") + 1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=source)
scene = bpy.context.scene
rig = next(o for o in scene.objects if o.type == "ARMATURE")
meshes = [o for o in scene.objects if o.type == "MESH" and any(m.type == "ARMATURE" for m in o.modifiers)]
if len(meshes) != 7:
    raise RuntimeError("Unexpected source mesh count")
for track in rig.animation_data.nla_tracks:
    track.mute = True

def action(word):
    return next(a for a in bpy.data.actions if a.name.startswith("Trail " + word))

def sample(clip, t):
    rig.animation_data.action = clip
    if clip.slots:
        rig.animation_data.action_slot = clip.slots[0]
    begin, end = clip.frame_range
    time = begin + (end - begin) * t
    scene.frame_set(floor(time), subframe=time - floor(time))
    bpy.context.view_layer.update()

def encode(color):
    value=max(0,min(1,color))
    return round(255*(value*12.92 if value<=.0031308 else 1.055*value**(1/2.4)-.055))

atlas = bytearray(1024 * 1024 * 4)
materials = {}
for obj in meshes:
    for mat in obj.data.materials:
        if mat.name in materials:
            continue
        idx = len(materials)
        if idx >= 16:
            raise RuntimeError("Atlas full")
        ox, oy = (idx % 4) * 256, (idx // 4) * 256
        materials[mat.name] = (ox, oy)
        shader = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
        socket = shader.inputs["Base Color"]
        image = socket.links[0].from_node.image if socket.is_linked and socket.links[0].from_node.type == "TEX_IMAGE" else None
        if image:
            w, h = image.size
            pixels = array("f", [0.0]) * (4*w*h)
            image.pixels.foreach_get(pixels)
        rgba = tuple(encode(c) for c in socket.default_value[:3]) + (255,)
        cutout = mat.name in {"Human.high-poly","Human.short02"}
        for y in range(256):
            for x in range(256):
                at=4*((oy+y)*1024+ox+x)
                if image:
                    i=4*(min(h-1,max(0,round((252-y)*(h-1)/250)))*w+min(w-1,max(0,round((x-2)*(w-1)/250))))
                    rgb = pixels[i:i+3]
                    # Blender's byte-image pixel buffer is already sRGB.
                    rgb = tuple(round(255*max(0,min(1,c))) for c in rgb)
                    atlas[at:at+4] = bytes(rgb + (round(255*pixels[i+3]) if cutout else 255,))
                else:
                    atlas[at:at+4] = bytes(rgba)

# Apply simplification once, before skinning, so every pose has the same
# topology. Keep the original face, fingers and eye surfaces at full detail.
for obj in meshes:
    if obj.name in {"Human", "Human.high-poly", "Human.short02"} or "boots" in obj.name:
        continue
    bpy.context.view_layer.objects.active = obj
    reduction = obj.modifiers.new("CCD stable skin topology", "DECIMATE")
    reduction.ratio = (0.23 if "pack" in obj.name else .49 if "hood" in obj.name else .40)
    obj.modifiers.move(len(obj.modifiers)-1,0)
    bpy.ops.object.modifier_apply(modifier=reduction.name)

static_uv = bytearray()
indices = array("I")
parts = []
index_count = 0
for obj in meshes:
    base = obj.data
    base.calc_loop_triangles()
    uv = base.uv_layers.active
    keys, vertices = {}, []
    for t in base.loop_triangles:
        ids = list(t.vertices)
        if obj.name == "Human":
            # MakeHuman has skin under the outer layer. That hidden geometry
            # must not cross the jacket as the retargeted arm bends.
            p = [(obj.matrix_world @ base.vertices[i].co) for i in ids]
            visible = [(v.z>1.432 and abs(v.x)<.148) or abs(v.x)>.463 for v in p]
            if not all(visible):
                continue
        ox,oy = materials[base.materials[t.material_index].name]
        for vi,li in zip(ids,t.loops):
            u,v = uv.data[li].uv if uv else (.5,.5)
            u,v = min(1,max(0,u)),min(1,max(0,v))
            q = (round((ox+2.5+250*u)*64), round((oy+2.5+250*(1-v))*64))
            key = (vi,*q, -1 if base.polygons[t.polygon_index].use_smooth else t.polygon_index)
            index = keys.get(key)
            if index is None:
                index = index_count
                index_count += 1
                keys[key] = index
                vertices.append((vi,li))
                static_uv.extend(pack("<HH",*q))
            indices.append(index)
    parts.append((obj,vertices))
if not 4000<index_count<40000 or len(indices)>180000:
    raise RuntimeError(f"Unexpected hiker topology: {index_count} / {len(indices)}")

def capture():
    result = []
    graph = bpy.context.evaluated_depsgraph_get()
    for obj, lookup in parts:
        evaluated = obj.evaluated_get(graph)
        mesh = evaluated.to_mesh()
        to_world = evaluated.matrix_world
        normal_space = to_world.to_3x3().inverted().transposed()
        rows = [(to_world@mesh.vertices[vi].co,(normal_space@mesh.corner_normals[li].vector).normalized()) for vi,li in lookup]
        result.append(rows)
        evaluated.to_mesh_clear()
    return result

boots = next(i for i,(o,_) in enumerate(parts) if "boots" in o.name)
body = next(i for i,(o,_) in enumerate(parts) if o.name=="Human")
def floor_pair(pose):
    points=[p for p,_ in pose[boots]]
    return tuple(min(p.z for p in points if (p.x<0)==left) for left in (True,False))

# The web preview's idle clip deliberately stops with one foot far ahead
# and turned sideways. Keep its relaxed upper body; use the original
# symmetric standing rest transform below the hips for this game's idle.
sample(action("Idle_Loop"),.34)
for bone in rig.pose.bones:
    if bone.name in {"Root","pelvis"} or bone.name.startswith(("thigh_", "calf_", "foot_", "ball_")):
        bone.matrix_basis.identity()
bpy.context.view_layer.update()
neutral=capture()
baseline=min(floor_pair(neutral))
scale=1.78/(max(p.z for p,_ in neutral[body])-baseline)

def oct_encode(n):
    x,y,z=n.x,n.z,n.y
    length=abs(x)+abs(y)+abs(z)
    if length<1e-8:
        return 0,0
    x,z=x/length,z/length
    if y<0:
        x,z=copysign(1-abs(z),x),copysign(1-abs(x),z)
    return round(x*32767),round(z*32767)

walk=action("Walk_Loop")
frames=20
target=Path(destination)
with target.open("wb") as out:
    out.write(pack("<4sIII",b"LWH2",index_count,len(indices),frames))
    out.write(static_uv)
    if sys.byteorder!="little":
        indices.byteswap()
    out.write(indices)
    for i in range(-1,frames):
        if i>=0:
            sample(walk,i/frames)
        pose=neutral if i<0 else capture()
        sole=min(floor_pair(pose))
        rows=bytearray()
        for part in pose:
            for p,n in part:
                rows.extend(pack("<hhhhh",round(p.x*scale*4096),round((p.z-sole)*scale*4096),
                                 round(p.y*scale*4096),*oct_encode(n)))
        out.write(rows)
target.with_name("hiker-albedo.rgba").write_bytes(atlas)
print(f"Hiker: {index_count} vertices, {len(indices)//3} triangles, {frames} walk poses, original eye/hair alpha retained")
