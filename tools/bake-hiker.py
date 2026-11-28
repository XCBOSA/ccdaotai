"""Blender: --background --python tools/bake-hiker.py -- UNPACKED.glb hiker.lwh."""
from array import array
from math import copysign
from struct import pack
import sys

import bpy


src, out = sys.argv[sys.argv.index("--") + 1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src)
scene = bpy.context.scene
rig = next(obj for obj in scene.objects if obj.type == "ARMATURE")
meshes = [obj for obj in scene.objects if obj.type == "MESH"
          and any(m.type == "ARMATURE" for m in obj.modifiers)]
if len(meshes) != 7:
    raise RuntimeError("Unexpected hiker source meshes")
idle = next(action for action in bpy.data.actions if action.name.startswith("Trail Idle_Loop"))
rig.animation_data.nla_tracks.clear() if hasattr(rig.animation_data.nla_tracks, "clear") else None
for track in rig.animation_data.nla_tracks:
    track.mute = True
rig.animation_data.action = idle
if idle.slots:
    rig.animation_data.action_slot = idle.slots[0]
scene.frame_set(14)


def material_sampler(mat):
    shader = next((node for node in mat.node_tree.nodes if node.type == "BSDF_PRINCIPLED"), None)
    socket = shader.inputs["Base Color"] if shader else None
    image = socket.links[0].from_node.image if socket and socket.is_linked and socket.links[0].from_node.type == "TEX_IMAGE" else None
    if image is not None:
        width, height = image.size
        pixels = array("f", [0.0]) * (4 * width * height)
        image.pixels.foreach_get(pixels)

        def sample(u, v):
            i = 4 * (int(v % 1 * height) * width + int(u % 1 * width))
            return pixels[i:i + 3]
        return sample

    color = tuple(socket.default_value[:3]) if socket else tuple(mat.diffuse_color[:3])
    return lambda u, v: tuple(max(0.0, c) ** (1 / 2.2) for c in color)


size = 0
parts = []
for obj in meshes:
    name = obj.name.lower()
    ratio = (0.12 if "pack" in name else 0.20 if "short02" in name else
             0.20 if "high-poly" in name else 0.065 if "hood" in name else 0.056)
    # Decimate before the armature so the rest silhouette is evaluated by
    # the source rig, rather than flattening the joints into a T-pose.
    reduction = obj.modifiers.new("CCD static actor mesh", "DECIMATE")
    reduction.ratio = ratio
    obj.modifiers.move(len(obj.modifiers) - 1, 0)
    samplers = [material_sampler(mat) for mat in obj.data.materials]
    parts.append((obj, samplers))

bpy.context.view_layer.update()
graph = bpy.context.evaluated_depsgraph_get()
all_points = []
by_part = []
for obj, samplers in parts:
    evaluated = obj.evaluated_get(graph)
    mesh = evaluated.to_mesh()
    mesh.calc_loop_triangles()
    uv = mesh.uv_layers.active
    transform = evaluated.matrix_world
    normal_basis = transform.to_3x3().inverted().transposed()
    points = [transform @ vertex.co for vertex in mesh.vertices]
    all_points.extend(points)
    by_part.append((obj.name.lower(), points, mesh, evaluated, normal_basis, uv, samplers))

bottom = min(p.z for p in all_points)
top = max(p.z for p in all_points)
if not 0.5 < top - bottom < 4:
    raise RuntimeError("Unexpected source character dimensions")
scale = 1.78 / (top - bottom)
body = next(points for name, points, *_ in by_part if name == "human")
pack_points = next(points for name, points, *_ in by_part if "trekking pack" in name)
back = 1 if sum(p.y for p in pack_points) / len(pack_points) > sum(p.y for p in body) / len(body) else -1
mid_x = (min(p.x for p in body) + max(p.x for p in body)) * 0.5
mid_y = sum(p.y for p in body) / len(body)


def octahedral(n):
    x, y, z = n.x, n.z, n.y * back
    q = abs(x) + abs(y) + abs(z)
    if q < 1e-8:
        return 0, 0
    x, z = x / q, z / q
    if y < 0:
        x, z = copysign(1 - abs(z), x), copysign(1 - abs(x), z)
    return round(x * 32767), round(z * 32767)


vertices = bytearray()
for part, positions, mesh, obj, normals, uv, samplers in by_part:
    for triangle in mesh.loop_triangles:
        if triangle.area < 1e-10:
            continue
        sampler = samplers[triangle.material_index]
        polygon = mesh.polygons[triangle.polygon_index]
        for vid, lid in zip(triangle.vertices, triangle.loops):
            p = positions[vid]
            n = (normals @ (mesh.vertices[vid].normal if polygon.use_smooth else triangle.normal)).normalized()
            tex = uv.data[lid].uv if uv else (0, 0)
            r, g, b = (round(max(0, min(1, v)) * 255) for v in sampler(*tex))
            values = ((p.x - mid_x) * scale, (p.z - bottom) * scale, (p.y - mid_y) * scale * back)
            vertices.extend(pack("<hhhhhBBBBH", *(round(v * 4096) for v in values), *octahedral(n), r, g, b, 0, 0))
            size += 1
    obj.to_mesh_clear()

if size < 3000 or size > 40000 or size % 3:
    raise RuntimeError("Hiker vertex budget violated")
with open(out, "wb") as file:
    file.write(pack("<4sIII", b"LWH1", size, 0, 0))
    file.write(vertices)
print(f"Character: {size // 3} triangles, {len(vertices)} bytes, original pack / clothing / skin")
