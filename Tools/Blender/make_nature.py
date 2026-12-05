# Builds LOST ISLAND's own low-poly nature pack in Blender (trees, rocks, bushes, grass) and exports it as one .glb.
# Everything is generated from code with a fixed seed, so the models are original and the same on every run.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_nature.py -- [--preview]
# Output: Tools/Blender/Export/li_nature.glb (+ li_nature_preview.png with --preview).
# Then import into Unreal with Tools/Blender/import_nature.py.
# Units are metres (glTF); Unreal scales them to centimetres. Every model stands on its origin.
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from li_blender import Model, R, S, T, make_material, run  # noqa: E402
from mathutils import Vector  # noqa: E402

SEED = 7341

M = {
    "bark": make_material("M_LI_Bark", (0.36, 0.25, 0.17)),
    "bark_pale": make_material("M_LI_BarkPale", (0.84, 0.82, 0.76)),
    "bark_mark": make_material("M_LI_BarkMark", (0.20, 0.19, 0.18)),
    "leaf": make_material("M_LI_Leaf", (0.27, 0.50, 0.20)),
    "leaf_sun": make_material("M_LI_LeafSun", (0.42, 0.64, 0.25)),
    "leaf_dark": make_material("M_LI_LeafDark", (0.20, 0.40, 0.17)),
    "leaf_yellow": make_material("M_LI_LeafYellow", (0.58, 0.68, 0.24)),
    "pine": make_material("M_LI_Pine", (0.15, 0.36, 0.25)),
    "pine_sun": make_material("M_LI_PineSun", (0.24, 0.46, 0.30)),
    "pine_dark": make_material("M_LI_PineDark", (0.11, 0.29, 0.21)),
    "rock": make_material("M_LI_Rock", (0.50, 0.49, 0.46)),
    "rock_dark": make_material("M_LI_RockDark", (0.38, 0.37, 0.36)),
    "rock_light": make_material("M_LI_RockLight", (0.60, 0.58, 0.54)),
    "moss": make_material("M_LI_Moss", (0.36, 0.48, 0.22)),
    "bush": make_material("M_LI_Bush", (0.23, 0.44, 0.19)),
    "bush_sun": make_material("M_LI_BushSun", (0.36, 0.56, 0.23)),
    "bush_dark": make_material("M_LI_BushDark", (0.17, 0.36, 0.15)),
    "leaf_yellow_dark": make_material("M_LI_LeafYellowDark", (0.46, 0.57, 0.18)),
    "grass": make_material("M_LI_Grass", (0.33, 0.55, 0.20)),
    "grass_tip": make_material("M_LI_GrassTip", (0.52, 0.67, 0.27)),
}


# ---------------------------------------------------------------- trees (~6-8 m)

def tree_round(name, rng):
    m = Model(name, rng)
    m.cone(T(), 7, 0.26, 0.14, 3.4, M["bark"], jitter=0.08)
    for yaw in (20, 150, 260):  # two short branches into the crown
        m.cone(T(0, 0, 2.3) @ R(yaw, 40), 5, 0.09, 0.05, 1.3, M["bark"])
    crown = [(0, 0, 4.7, 1.7), (0.9, 0.3, 4.1, 1.2), (-0.8, 0.6, 4.2, 1.25), (0.2, -0.9, 4.0, 1.15), (0, 0.1, 5.7, 1.1)]
    for x, y, z, r in crown:
        r *= rng.uniform(0.9, 1.1)
        m.blob(T(x, y, z) @ S(r, r, r * 0.85), M["leaf"], 0.12, 2, top=M["leaf_sun"], top_z=0.55, alt=M["leaf_dark"])
    return m.build()


def tree_pine(name, rng):
    m = Model(name, rng)
    m.cone(T(), 6, 0.22, 0.10, 2.0, M["bark"], jitter=0.06)
    z, radius = 1.3, 2.0
    for tier in range(5):
        m.cone(T(0, 0, z) @ R(rng.uniform(0, 60)), 8, radius, 0.0 if tier == 4 else radius * 0.25, 1.9,
               M["pine"], jitter=0.1, top=M["pine_sun"], top_z=0.75, alt=M["pine_dark"])
        z += 1.25
        radius *= 0.78
    return m.build()


def tree_birch(name, rng):
    m = Model(name, rng)
    m.cone(T(), 6, 0.17, 0.08, 5.6, M["bark_pale"], jitter=0.05)
    for z in (0.7, 1.6, 2.4, 3.3, 4.1):  # dark bark marks
        m.cone(T(0, 0, z) @ R(rng.uniform(0, 360)), 6, 0.165 - z * 0.012, 0.16 - z * 0.012, 0.08, M["bark_mark"])
    for x, y, z, r in [(0, 0, 5.3, 1.1), (0.5, 0.3, 4.4, 0.9), (-0.45, -0.3, 4.6, 0.85), (0, 0, 6.3, 0.75)]:
        m.blob(T(x, y, z) @ S(r * 0.85, r * 0.85, r * 1.35), M["leaf_yellow"], 0.12, 2, top=M["leaf_sun"], top_z=0.6, alt=M["leaf_yellow_dark"])
    return m.build()


# ---------------------------------------------------------------- rocks (~1.7 m wide, fitted in game)

def rock(name, rng, scale, moss):
    m = Model(name, rng)
    faces = m.blob(T(0, 0, scale[2] * 0.55) @ R(rng.uniform(0, 360)) @ S(*scale), M["rock"], 0.2, 2,
                   top=M["moss"] if moss else M["rock_light"], top_z=0.8, alt=M["rock_light"])
    verts = {v for f in faces for v in f.verts}
    floor = scale[2] * 0.2  # flatten the underside so it sits on the ground
    for v in verts:
        v.co.z = max(v.co.z, floor) - floor
    # a smaller second stone leaning on it
    m.blob(T(scale[0] * 0.8, scale[1] * 0.3, scale[2] * 0.25) @ S(scale[0] * 0.38, scale[1] * 0.35, scale[2] * 0.32),
           M["rock_dark"], 0.18, 1)
    return m.build()


# ---------------------------------------------------------------- bushes (~1.3 m wide)

def bush(name, rng, lumps):
    m = Model(name, rng)
    for i in range(lumps):
        angle = i / lumps * math.tau + rng.uniform(-0.3, 0.3)
        dist = 0.0 if i == 0 else rng.uniform(0.3, 0.45)
        r = rng.uniform(0.38, 0.5) if i == 0 else rng.uniform(0.28, 0.4)
        m.blob(T(math.cos(angle) * dist, math.sin(angle) * dist, r * 0.8) @ S(r, r, r * 0.9),
               M["bush"], 0.14, 2, top=M["bush_sun"], top_z=0.5, alt=M["bush_dark"])
    return m.build()


# ---------------------------------------------------------------- grass clump (~0.4 m)

def grass(name, rng, blades):
    m = Model(name, rng)
    for i in range(blades):
        yaw = rng.uniform(0, math.tau)
        base = Vector((math.cos(yaw), math.sin(yaw), 0)) * rng.uniform(0.0, 0.09)
        lean = Vector((math.cos(yaw), math.sin(yaw), 0)) * rng.uniform(0.05, 0.16)
        side = Vector((-math.sin(yaw + 1.2), math.cos(yaw + 1.2), 0))
        height = rng.uniform(0.25, 0.45)
        width = rng.uniform(0.018, 0.028)
        lower = [base - side * width, base + side * width,
                 base + lean * 0.35 + Vector((0, 0, height * 0.5)) - side * width * 0.7,
                 base + lean * 0.35 + Vector((0, 0, height * 0.5)) + side * width * 0.7]
        m.tri_strip(lower, M["grass"])
        tip = [lower[2], lower[3], base + lean + Vector((0, 0, height))]
        m.tri_strip(tip, M["grass_tip"])
    return m.build()


def build_all():
    rng = random.Random(SEED)
    return [
        tree_round("Tree_Round", rng),
        tree_round("Tree_RoundB", rng),
        tree_pine("Tree_Pine", rng),
        tree_birch("Tree_Birch", rng),
        rock("Rock_Boulder", rng, (1.0, 0.8, 0.62), moss=True),
        rock("Rock_Flat", rng, (1.0, 0.9, 0.42), moss=False),
        rock("Rock_Tall", rng, (0.8, 0.7, 0.85), moss=True),
        bush("Bush_Round", rng, 6),
        bush("Bush_Wide", rng, 8),
        grass("Grass_Clump", rng, 11),
    ]


run("LINature", "li_nature", build_all, upscale={"Grass": 4.0})
