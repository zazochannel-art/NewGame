"""Turn the Quaternius (CC0) platformer character into Milo, a mouse that walks on two legs.

Usage: python3 tools/blender_milo_biped.py <Character.glb> <out.glb>
(`pip install bpy`; Character.glb is public/glb/platformer_game_pack/Character.glb in
github.com/trebeljahr/quaternius-showcase.)

The rig and its animations (Idle, Walk, Run, Jump, ...) are kept as they are. The long ears are
replaced by round mouse ears, and a pink nose, whiskers and a long tail are added, each bound to a
bone (Head, Hips) so they follow the animations. Colours become mouse fur.
"""
import math
import sys

import bpy
from mathutils import Matrix, Vector

src, out = sys.argv[-2], sys.argv[-1]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src)
scene = bpy.context.scene
for o in list(scene.objects):
    if o.name.startswith("Icosphere") or o.name == "Ears":
        bpy.data.objects.remove(o, do_unlink=True)
arm = next(o for o in scene.objects if o.type == "ARMATURE")
head_mesh = scene.objects["Head"]


def colour(name, rgb, rough=0.75, sheen=0.0):
    m = bpy.data.materials[name]
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1.0)
    b.inputs["Roughness"].default_value = rough
    if sheen:
        b.inputs["Sheen Weight"].default_value = sheen
    return m


fur = colour("Main", (0.30, 0.25, 0.21), 0.85, 0.4)  # body: warm grey-brown fur
colour("Main_Light", (0.80, 0.62, 0.55), 0.6)  # face and paws: pale pink-cream
colour("Main2", (0.80, 0.72, 0.62), 0.8)  # belly: cream
colour("EyeColor", (0.02, 0.015, 0.012), 0.15)
pink = bpy.data.materials.new("Pink")
pink.use_nodes = True
pb = pink.node_tree.nodes["Principled BSDF"]
pb.inputs["Base Color"].default_value = (0.92, 0.55, 0.55, 1.0)
pb.inputs["Roughness"].default_value = 0.45
dark = bpy.data.materials.new("Whisker")
dark.use_nodes = True
dark.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.05, 0.04, 0.035, 1.0)


def bind(obj, bone):
    """Parent obj to a bone, keeping where it is now."""
    world = obj.matrix_world.copy()
    obj.parent = arm
    obj.parent_type = "BONE"
    obj.parent_bone = bone
    bpy.context.view_layer.update()
    obj.matrix_world = world


def smooth(obj):
    for p in obj.data.polygons:
        p.use_smooth = True


def front_of_head(x, z):
    """Point on the face surface (rest pose) straight in front of (x, z)."""
    inv = head_mesh.matrix_world.inverted()
    o = inv @ Vector((x, -10.0, z))
    d = (inv.to_3x3() @ Vector((0, 1, 0))).normalized()
    hit, loc, _n, _i = head_mesh.ray_cast(o, d)
    assert hit, "no face in front"
    return head_mesh.matrix_world @ loc


# Head size from the mesh, to place things.
vs = [head_mesh.matrix_world @ v.co for v in head_mesh.data.vertices]
top = max(v.z for v in vs)
half_w = max(v.x for v in vs)
eye_z = 1.82 + (top - 1.82) * 0.42

# Round ears: a flattened sphere with a pink inner disc, tilted out a little.
for side in (1, -1):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=1.0)
    ear = bpy.context.object
    ear.name = f"Ear.{'L' if side > 0 else 'R'}"
    ear.scale = (0.62, 0.16, 0.6)
    ear.location = (side * half_w * 0.78, 0.18, top - 0.12)
    ear.rotation_euler = (0.0, side * 0.45, 0.0)
    ear.data.materials.append(fur)
    smooth(ear)
    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=1.0)
    inner = bpy.context.object
    inner.name = f"EarInner.{'L' if side > 0 else 'R'}"
    inner.scale = (0.46, 0.08, 0.44)
    inner.location = ear.location + Vector((side * 0.0, -0.1, -0.02))
    inner.rotation_euler = ear.rotation_euler
    inner.data.materials.append(pink)
    smooth(inner)
    bind(ear, "Head")
    bind(inner, "Head")

# Nose on the face, between and below the eyes, plus whiskers.
nose_at = front_of_head(0.0, eye_z - 0.32)
bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=12, radius=0.13, location=nose_at + Vector((0, 0.03, 0)))
nose = bpy.context.object
nose.name = "Nose"
nose.scale = (1.15, 0.85, 0.85)
nose.data.materials.append(pink)
smooth(nose)
bind(nose, "Head")
for side in (1, -1):
    for k, tilt in enumerate((0.18, 0.0, -0.16)):
        length = 0.75
        root = front_of_head(side * 0.22, eye_z - 0.38 + k * 0.05)
        d = Vector((side, -0.35, tilt)).normalized()
        bpy.ops.mesh.primitive_cylinder_add(vertices=6, radius=0.009, depth=length)
        w = bpy.context.object
        w.name = f"Whisker.{side}.{k}"
        w.matrix_world = Matrix.Translation(root + d * length * 0.5) @ d.to_track_quat("Z", "Y").to_matrix().to_4x4()
        w.data.materials.append(dark)
        bind(w, "Head")

# Tail: a tapered curve from the lower back, curling up behind.
curve = bpy.data.curves.new("TailCurve", "CURVE")
curve.dimensions = "3D"
curve.bevel_depth = 0.09
curve.bevel_resolution = 4
curve.resolution_u = 16
spl = curve.splines.new("BEZIER")
pts = [(0.0, 0.62, 0.55), (0.0, 1.35, 0.32), (0.0, 2.05, 0.55), (0.0, 2.45, 1.25)]
radii = [1.0, 0.75, 0.45, 0.12]
spl.bezier_points.add(len(pts) - 1)
for p, co, r in zip(spl.bezier_points, pts, radii):
    p.co = co
    p.handle_left_type = p.handle_right_type = "AUTO"
    p.radius = r
tail = bpy.data.objects.new("Tail", curve)
scene.collection.objects.link(tail)
bpy.context.view_layer.objects.active = tail
tail.select_set(True)
bpy.ops.object.convert(target="MESH")
tail = bpy.context.object
tail.data.materials.append(pink)
smooth(tail)
bind(tail, "Hips")

bpy.ops.export_scene.gltf(filepath=out, export_format="GLB", export_animations=True, export_skins=True, export_apply=False)
print("WROTE", out)
