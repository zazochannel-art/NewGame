# Builds LOST ISLAND's own farm animals in Blender: cow, sheep and chicken. Each is a body (head included, standing on
# the origin, facing +X) plus one mesh per leg whose origin is the hip, so the game swings it from there.
# Hip positions must match the species table in Source/LostIsland/Private/World/LIFarmAnimal.cpp.
# The bodies are sculpted from overlapping anatomical volumes (barrel, chest, haunches, neck, skull, muzzle...) that are
# fused by a voxel remesh, smoothed and decimated: one continuous organic surface instead of separate primitives.
# Cow patches are painted onto that surface; the sheep's fleece is a remeshed mass of small curls.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_animals.py -- [--preview]
# Output: Tools/Blender/Export/li_animals.glb; import with Tools/Blender/import_art.py (-> /Game/Art/Animals).
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Vector, noise

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from li_blender import Model, R, S, T, make_material, run  # noqa: E402

SEED = 4471

M = {
    "cow": make_material("M_LI_CowWhite", (0.93, 0.91, 0.87), roughness=0.75),
    "cow_spot": make_material("M_LI_CowSpot", (0.13, 0.11, 0.10), roughness=0.7),
    "pink": make_material("M_LI_Pink", (0.86, 0.60, 0.58), roughness=0.6),
    "horn": make_material("M_LI_Horn", (0.86, 0.80, 0.64), roughness=0.5),
    "hoof": make_material("M_LI_Hoof", (0.17, 0.15, 0.13), roughness=0.6),
    "wool": make_material("M_LI_Wool", (0.90, 0.88, 0.82), roughness=0.95),
    "sheep_face": make_material("M_LI_SheepFace", (0.17, 0.15, 0.14), roughness=0.8),
    "eye": make_material("M_LI_Eye", (0.04, 0.03, 0.03), roughness=0.1),
    "hen": make_material("M_LI_Hen", (0.95, 0.93, 0.88), roughness=0.85),
    "comb": make_material("M_LI_Comb", (0.78, 0.10, 0.08), roughness=0.55),
    "beak": make_material("M_LI_Beak", (0.93, 0.66, 0.18), roughness=0.5),
}

# hip positions (m) -- keep in step with LIFarmAnimal.cpp
COW_HIPS = [(0.55, -0.24, 0.78), (0.55, 0.24, 0.78), (-0.55, -0.24, 0.78), (-0.55, 0.24, 0.78)]
SHEEP_HIPS = [(0.32, -0.15, 0.42), (0.32, 0.15, 0.42), (-0.32, -0.15, 0.42), (-0.32, 0.15, 0.42)]
HEN_HIPS = [(0.0, -0.06, 0.18), (0.0, 0.06, 0.18)]


def toward(direction):
    return direction.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()


def limb(m, a, b, r1, r2, mat):
    """Rounded tapered capsule from a to b."""
    a, b = Vector(a), Vector(b)
    m.cone(T(*a) @ toward(b - a), 10, r1, r2, (b - a).length, mat)
    m.blob(T(*a) @ S(r1), mat, 0.0, 2)
    m.blob(T(*b) @ S(r2), mat, 0.0, 2)


def fuse(obj, voxel, smooth, ratio):
    """Voxel-remesh an object's overlapping volumes into one surface, relax it and thin it out."""
    remesh = obj.modifiers.new("remesh", "REMESH")
    remesh.mode = "VOXEL"
    remesh.voxel_size = voxel
    remesh.adaptivity = 0.0
    if smooth > 0:
        relax = obj.modifiers.new("relax", "SMOOTH")
        relax.factor = 0.6
        relax.iterations = smooth
    if ratio < 1.0:
        thin = obj.modifiers.new("thin", "DECIMATE")
        thin.ratio = ratio
    depsgraph = bpy.context.evaluated_depsgraph_get()
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(depsgraph))
    bpy.data.objects.remove(obj)
    return mesh


def organic(name, rng, groups, voxel, smooth=4, ratio=0.35, paint=None, tint=(0.0, 0.0, 0.0)):
    """groups: [(material, builder(model), fuse?)]. Fused groups are remeshed; the rest stay as modelled.
    paint(point) -> 0..1 blends each vertex colour from white towards `tint` (patches; used by materials that
    multiply by vertex colour, see UseVertexColor in import_art.py)."""
    out = bmesh.new()
    mats = []
    for index, (mat, build, fused) in enumerate(groups):
        m = Model("%s_part%d" % (name, index), rng)
        build(m)
        obj = m.build()
        mesh = fuse(obj, voxel, smooth, ratio) if fused else bpy.data.meshes.new_from_object(obj)
        if not fused:
            bpy.data.objects.remove(obj)
        part = bmesh.new()
        part.from_mesh(mesh)
        if mat not in mats:
            mats.append(mat)
        for face in part.faces:
            face.material_index = mats.index(mat)
            face.smooth = True
        part.to_mesh(mesh)
        part.free()
        out.from_mesh(mesh)
        bpy.data.meshes.remove(mesh)
    mesh = bpy.data.meshes.new(name)
    out.to_mesh(mesh)
    out.free()
    if paint is not None:
        colors = mesh.color_attributes.new("Col", "BYTE_COLOR", "POINT")
        for vertex in mesh.vertices:
            k = paint(vertex.co)
            colors.data[vertex.index].color = (1.0 - k * (1.0 - tint[0]), 1.0 - k * (1.0 - tint[1]), 1.0 - k * (1.0 - tint[2]), 1.0)
        mesh.color_attributes.active_color = colors
    for mat in mats:
        mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def eyes(m, x, y, z, r, lean=0.0):
    for side in (-1, 1):
        m.blob(T(x, side * y, z) @ S(r, r * 0.8, r * 0.9) @ R(yaw=side * lean), M["eye"], 0.0, 2)


# ------------------------------------------------------------------ cow

COW_PATCHES = None


def cow_patch(p):
    """How far inside a black patch a point is: 0 outside, 1 inside, a soft 2-3 cm edge between (vertex colour)."""
    best = 0.0
    for c, r in COW_PATCHES:
        d = Vector(((p.x - c.x) / r.x, (p.y - c.y) / r.y, (p.z - c.z) / r.z))
        wobble = 0.28 * noise.noise(p * 7.0) + 0.12 * noise.noise(p * 19.0)
        edge = (1.0 + wobble - d.length) * min(r.x, r.y, r.z) / 0.006  # signed distance in edge widths
        best = max(best, min(1.0, max(0.0, edge * 0.5 + 0.5)))
    return best


COW_SPOT_TINT = (0.016, 0.013, 0.012)  # patch colour relative to the hide (the engine reads the stored sRGB bytes as linear)


def cow(rng):
    global COW_PATCHES
    COW_PATCHES = []
    for _ in range(7):  # irregular black patches over the back, flanks and haunches
        c = Vector((rng.uniform(-0.75, 0.55), rng.choice((-1, 1)) * rng.uniform(0.05, 0.4), rng.uniform(0.9, 1.4)))
        COW_PATCHES.append((c, Vector((rng.uniform(0.18, 0.32), rng.uniform(0.25, 0.4), rng.uniform(0.15, 0.28)))))
    COW_PATCHES.append((Vector((1.12, 0.0, 1.32)), Vector((0.12, 0.2, 0.08))))  # dark poll between the ears

    def hide(m):
        w = M["cow"]
        m.blob(T(0.0, 0, 1.06) @ S(0.74, 0.36, 0.34), w, 0.0, 3)       # barrel
        m.blob(T(0.42, 0, 1.03) @ S(0.40, 0.32, 0.40), w, 0.0, 3)      # deep chest
        m.blob(T(0.40, 0, 1.30) @ S(0.30, 0.20, 0.14), w, 0.0, 2)      # withers
        m.blob(T(-0.52, 0, 1.12) @ S(0.36, 0.33, 0.34), w, 0.0, 3)     # haunches
        m.blob(T(0.0, 0, 0.86) @ S(0.55, 0.30, 0.18), w, 0.0, 2)       # belly
        for side in (-1, 1):
            m.blob(T(-0.52, side * 0.22, 1.30) @ S(0.08, 0.07, 0.07), w, 0.0, 2)  # hip bones
            m.blob(T(-0.55, side * 0.20, 0.86) @ S(0.17, 0.12, 0.26), w, 0.0, 2)  # thighs
            m.blob(T(0.52, side * 0.20, 0.86) @ S(0.15, 0.11, 0.22), w, 0.0, 2)   # shoulders
        m.blob(T(-0.72, 0, 1.30) @ S(0.16, 0.12, 0.12), w, 0.0, 2)     # tail head
        limb(m, (0.62, 0, 1.18), (0.98, 0, 1.24), 0.22, 0.15, w)       # neck
        m.blob(T(0.78, 0, 0.94) @ S(0.20, 0.07, 0.20), w, 0.0, 2)      # dewlap
        m.blob(T(1.10, 0, 1.24) @ S(0.17, 0.15, 0.15), w, 0.0, 3)      # skull
        limb(m, (1.12, 0, 1.22), (1.34, 0, 1.07), 0.13, 0.10, w)       # long face
        for side in (-1, 1):
            m.blob(T(1.06, side * 0.21, 1.30) @ S(0.05, 0.11, 0.025) @ R(roll=side * 15), w, 0.0, 2)  # ears
        limb(m, (-0.80, 0, 1.30), (-0.86, 0, 0.62), 0.03, 0.02, w)      # tail

    def muzzle(m):
        m.blob(T(1.36, 0, 1.05) @ S(0.09, 0.11, 0.09), M["pink"], 0.0, 3)
        m.blob(T(-0.38, 0, 0.72) @ S(0.17, 0.14, 0.11), M["pink"], 0.0, 3)  # udder
        for x in (-0.44, -0.32):
            for side in (-1, 1):
                limb(m, (x, side * 0.06, 0.68), (x, side * 0.06, 0.58), 0.02, 0.015, M["pink"])

    def details(m):
        for side in (-1, 1):
            m.blob(T(1.43, side * 0.05, 1.07) @ S(0.018, 0.012, 0.012), M["hoof"], 0.0, 1)  # nostrils
            m.cone(T(1.08, side * 0.12, 1.36) @ R(roll=side * 55) @ R(pitch=-10), 8, 0.03, 0.008, 0.13, M["horn"])
        eyes(m, 1.16, 0.135, 1.27, 0.028, 20)
        m.blob(T(-0.87, 0, 0.56) @ S(0.045, 0.045, 0.1), M["cow_spot"], 0.0, 2)  # tail switch

    body = organic("Cow_Body", rng, [(M["cow"], hide, True), (M["pink"], muzzle, True), (M["hoof"], details, False)],
                   voxel=0.016, smooth=3, ratio=0.85, paint=cow_patch, tint=COW_SPOT_TINT)
    return [body] + legs("Cow", rng, COW_HIPS, 0.78, 0.085, M["cow"], M["hoof"], voxel=0.012)


# ------------------------------------------------------------------ sheep

def sheep(rng):
    def fleece(m):
        w = M["wool"]
        m.blob(T(0, 0, 0.68) @ S(0.40, 0.25, 0.19), w, 0.0, 3)         # core
        m.blob(T(0.24, 0, 0.72) @ S(0.20, 0.20, 0.17), w, 0.0, 2)      # shoulders
        for _ in range(110):                                            # curls all over the fleece
            a = rng.uniform(0, 2 * math.pi)
            b = rng.uniform(-0.25, 1.0)
            x = rng.uniform(-0.42, 0.40)
            p = Vector((x, math.cos(a) * 0.24 * math.cos(b * 0.6), 0.68 + math.sin(a) * 0.19 + b * 0.02))
            if p.z < 0.52 and abs(x) < 0.25:
                p.z = 0.52                                              # flatter belly between the legs
            m.blob(T(*p) @ S(rng.uniform(0.055, 0.085)), w, 0.0, 2)
        m.blob(T(0.47, 0, 0.88) @ S(0.08, 0.08, 0.055), w, 0.0, 2)     # topknot
        m.blob(T(-0.44, 0, 0.72) @ S(0.07, 0.06, 0.08), w, 0.0, 2)     # tail

    def face(m):
        f = M["sheep_face"]
        limb(m, (0.40, 0, 0.76), (0.50, 0, 0.82), 0.08, 0.075, f)      # neck into the head
        m.blob(T(0.52, 0, 0.82) @ S(0.10, 0.075, 0.09), f, 0.0, 3)     # skull
        limb(m, (0.55, 0, 0.80), (0.66, 0, 0.72), 0.06, 0.042, f)      # long nose
        for side in (-1, 1):
            m.blob(T(0.49, side * 0.11, 0.83) @ S(0.03, 0.08, 0.022) @ R(roll=side * 25), f, 0.0, 2)  # ears

    def details(m):
        eyes(m, 0.58, 0.058, 0.84, 0.018, 25)
        for side in (-1, 1):
            m.blob(T(0.68, side * 0.022, 0.72) @ S(0.01), M["eye"], 0.0, 1)  # nostrils

    body = organic("Sheep_Body", rng, [(M["wool"], fleece, True), (M["sheep_face"], face, True),
                                       (M["eye"], details, False)], voxel=0.012, smooth=2, ratio=0.3)
    return [body] + legs("Sheep", rng, SHEEP_HIPS, 0.42, 0.035, M["sheep_face"], M["hoof"], voxel=0.008)


# ------------------------------------------------------------------ hen

def hen(rng):
    def feathers(m):
        h = M["hen"]
        m.blob(T(0, 0, 0.31) @ S(0.15, 0.115, 0.12), h, 0.0, 3)        # body
        m.blob(T(0.07, 0, 0.30) @ S(0.10, 0.10, 0.11), h, 0.0, 2)      # breast
        m.blob(T(-0.06, 0, 0.24) @ S(0.11, 0.09, 0.07), h, 0.0, 2)     # fluffy underside
        limb(m, (0.07, 0, 0.36), (0.12, 0, 0.45), 0.055, 0.04, h)      # neck
        m.blob(T(0.13, 0, 0.47) @ S(0.048, 0.04, 0.045), h, 0.0, 3)    # head
        for i, pitch in enumerate((-55, -40, -25)):                     # tail feathers fanned upward
            m.blob(T(-0.15 - i * 0.012, 0, 0.40 + i * 0.02) @ R(pitch=pitch) @ S(0.012, 0.045, 0.09), h, 0.0, 2)
        for side in (-1, 1):
            m.blob(T(-0.01, side * 0.105, 0.33) @ R(pitch=-12) @ S(0.11, 0.025, 0.065), h, 0.0, 2)  # wings

    def comb(m):
        c = M["comb"]
        for i, x in enumerate((0.10, 0.125, 0.15, 0.17)):
            m.blob(T(x, 0, 0.52 + (0.012 if i in (1, 2) else 0)) @ S(0.018, 0.007, 0.028), c, 0.0, 2)
        for side in (-1, 1):
            m.blob(T(0.165, side * 0.012, 0.425) @ S(0.012, 0.007, 0.022), c, 0.0, 2)  # wattles

    def details(m):
        m.cone(T(0.168, 0, 0.465) @ R(pitch=100), 8, 0.017, 0.0, 0.04, M["beak"])
        eyes(m, 0.15, 0.033, 0.48, 0.008, 30)

    body = organic("Hen_Body", rng, [(M["hen"], feathers, True), (M["comb"], comb, True), (M["beak"], details, False)],
                   voxel=0.008, smooth=2, ratio=0.35)
    return [body] + legs("Hen", rng, HEN_HIPS, 0.18, 0.009, M["beak"], M["beak"], foot_len=0.035)


# ------------------------------------------------------------------ legs

def legs(name, rng, hips, length, radius, mat, foot=None, foot_len=0.0, voxel=0.0):
    """One mesh per leg, hip at the origin: an upper leg tapering into a knee (front) or hock (rear), a slim
    cannon bone, a fetlock and a hoof (or a bird's scaly shank and toes)."""
    out = []
    for index, hip in enumerate(hips):
        rear = hip[0] < 0
        leg_name = "%s_Leg%d" % (name, index)
        if foot_len > 0:  # bird: thin shank, three toes forward, one back
            m = Model(leg_name, rng)
            m.cone(T(0, 0, -length), 8, radius * 0.9, radius * 1.2, length, mat)
            for yaw in (-35, 0, 35, 180):
                toe = foot_len * (0.6 if yaw == 180 else 1.0)
                m.box((0, 0, -length + 0.006), (toe, 0.006, 0.005), foot, R(yaw) @ T(toe * 0.6, 0, 0))
            obj = m.build()
        else:
            joint = Vector((-0.035 if rear else 0.02, 0, -length * 0.5))  # hocks bend back, knees forward

            def skin(m, joint=joint):
                m.blob(T(0, 0, -length * 0.12) @ S(radius * 1.5, radius * 1.3, length * 0.2), mat, 0.0, 2)
                limb(m, (0, 0, -length * 0.1), joint, radius * 1.15, radius * 0.75, mat)
                m.blob(T(*joint) @ S(radius * 0.85), mat, 0.0, 2)
                limb(m, joint, (0, 0, -length * 0.86), radius * 0.62, radius * 0.55, mat)
                m.blob(T(0, 0, -length * 0.86) @ S(radius * 0.72), mat, 0.0, 2)  # fetlock

            def hoof(m):
                m.cone(T(0.01, 0, -length), 10, radius * 0.78, radius * 0.6, length * 0.11, foot)

            obj = organic(leg_name, rng, [(mat, skin, True), (foot, hoof, False)], voxel=voxel, smooth=2, ratio=0.35)
        obj["preview_offset"] = hip  # preview only: the game places legs from its own hip table
        out.append(obj)
    return out


def build_all():
    rng = random.Random(SEED)
    return cow(rng) + sheep(rng) + hen(rng)


run("LIAnimals", "li_animals", build_all, view_yaw=-30.0, grouped=True, base_z=0.0, vertex_colors=True)
