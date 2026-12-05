# Builds LOST ISLAND's own cartoon farm animals in Blender: cow, sheep and chicken. Each is a body (head included,
# standing on the origin, facing +X) plus one mesh per leg whose origin is the hip, so the game swings it from there.
# Hip positions must match the species table in Source/LostIsland/Private/World/LIFarmAnimal.cpp.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_animals.py -- [--preview]
# Output: Tools/Blender/Export/li_animals.glb; import with Tools/Blender/import_art.py (-> /Game/Art/Animals).
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from li_blender import Model, R, S, T, make_material, run  # noqa: E402

SEED = 4471

M = {
    "cow": make_material("M_LI_CowWhite", (0.96, 0.95, 0.92)),
    "cow_spot": make_material("M_LI_CowSpot", (0.16, 0.14, 0.13)),
    "pink": make_material("M_LI_Pink", (0.95, 0.66, 0.66)),
    "horn": make_material("M_LI_Horn", (0.92, 0.86, 0.68)),
    "hoof": make_material("M_LI_Hoof", (0.20, 0.17, 0.15)),
    "wool": make_material("M_LI_Wool", (0.97, 0.96, 0.92)),
    "sheep_face": make_material("M_LI_SheepFace", (0.20, 0.18, 0.17)),
    "eye": make_material("M_LI_Eye", (0.05, 0.05, 0.06), roughness=0.2),
    "eye_white": make_material("M_LI_EyeWhite", (1.0, 1.0, 1.0), roughness=0.3),
    "hen": make_material("M_LI_Hen", (0.98, 0.97, 0.94)),
    "comb": make_material("M_LI_Comb", (0.90, 0.12, 0.10)),
    "beak": make_material("M_LI_Beak", (0.98, 0.70, 0.12)),
}

# hip positions (m) -- keep in step with LIFarmAnimal.cpp
COW_HIPS = [(0.55, -0.24, 0.78), (0.55, 0.24, 0.78), (-0.55, -0.24, 0.78), (-0.55, 0.24, 0.78)]
SHEEP_HIPS = [(0.32, -0.15, 0.42), (0.32, 0.15, 0.42), (-0.32, -0.15, 0.42), (-0.32, 0.15, 0.42)]
HEN_HIPS = [(0.0, -0.06, 0.18), (0.0, 0.06, 0.18)]


def eyes(m, x, y, z, r):
    for side in (-1, 1):
        m.blob(T(x, side * y, z) @ S(r), M["eye_white"], 0.0, 1)
        m.blob(T(x + r * 0.55, side * (y + r * 0.15), z) @ S(r * 0.55), M["eye"], 0.0, 1)


def legs(name, rng, hips, length, radius, mat, foot=None, foot_len=0.0):
    out = []
    for index, hip in enumerate(hips):
        m = Model("%s_Leg%d" % (name, index), rng)
        m.cone(T(0, 0, -length), 8, radius * 0.85, radius, length, mat)  # hip at the origin, hoof at -length
        if foot is not None:
            if foot_len > 0:  # bird toes
                for yaw in (-35, 0, 35):
                    m.box((0, 0, -length + 0.008), (foot_len, 0.008, 0.006), foot, R(yaw) @ T(foot_len * 0.6, 0, 0))
            else:
                m.cone(T(0, 0, -length), 8, radius * 1.05, radius * 1.05, 0.07, foot)
        obj = m.build()
        obj["preview_offset"] = hip  # preview only: the game places legs from its own hip table
        out.append(obj)
    return out


def cow(rng):
    m = Model("Cow_Body", rng)
    m.blob(T(0, 0, 1.02) @ S(0.82, 0.40, 0.40), M["cow"], 0.0, 2)                    # body
    for x, y, z, s in ((0.25, 0.30, 1.12, 0.22), (-0.35, -0.28, 1.05, 0.25), (-0.15, 0.2, 1.35, 0.2),
                       (0.45, -0.25, 1.25, 0.16)):
        m.blob(T(x, y, z) @ S(s, s * 0.7, s * 0.8), M["cow_spot"], 0.0, 2)             # spots poking out
    m.blob(T(0.92, 0, 1.22) @ S(0.24, 0.22, 0.24), M["cow"], 0.0, 2)                 # head
    m.blob(T(1.14, 0, 1.12) @ S(0.15, 0.19, 0.13), M["pink"], 0.0, 2)                # muzzle
    for side in (-1, 1):
        m.blob(T(1.27, side * 0.07, 1.14) @ S(0.02), M["eye"], 0.0, 1)               # nostrils
        m.cone(T(0.88, side * 0.16, 1.40) @ R(roll=side * 35), 8, 0.035, 0.012, 0.15, M["horn"])
        m.blob(T(0.85, side * 0.27, 1.30) @ S(0.05, 0.11, 0.035), M["cow"], 0.0, 1)  # ears
    eyes(m, 1.02, 0.12, 1.32, 0.05)
    m.blob(T(-0.30, 0, 0.66) @ S(0.14, 0.12, 0.08), M["pink"], 0.0, 1)               # udder
    m.cone(T(-0.80, 0, 0.45) @ R(pitch=8), 6, 0.025, 0.02, 0.62, M["cow"])           # tail
    m.blob(T(-0.78, 0, 0.42) @ S(0.05, 0.05, 0.09), M["cow_spot"], 0.0, 1)
    return [m.build()] + legs("Cow", rng, COW_HIPS, 0.78, 0.085, M["cow"], M["hoof"])


def sheep(rng):
    m = Model("Sheep_Body", rng)
    for _ in range(16):                                                              # fluffy wool cloud
        x, y, z = rng.uniform(-0.38, 0.38), rng.uniform(-0.2, 0.2), rng.uniform(0.55, 0.85)
        m.blob(T(x, y, z) @ S(rng.uniform(0.17, 0.23)), M["wool"], 0.0, 2)
    m.blob(T(0.50, 0, 0.82) @ S(0.15, 0.12, 0.14), M["sheep_face"], 0.0, 2)          # head
    m.blob(T(0.44, 0, 0.94) @ S(0.11, 0.12, 0.08), M["wool"], 0.0, 1)                # wool cap
    for side in (-1, 1):
        m.blob(T(0.45, side * 0.15, 0.86) @ S(0.03, 0.09, 0.03), M["sheep_face"], 0.0, 1)
    eyes(m, 0.6, 0.06, 0.86, 0.035)
    return [m.build()] + legs("Sheep", rng, SHEEP_HIPS, 0.42, 0.04, M["sheep_face"])


def hen(rng):
    m = Model("Hen_Body", rng)
    m.blob(T(0, 0, 0.32) @ S(0.17, 0.13, 0.14), M["hen"], 0.0, 2)                    # body
    m.blob(T(0.13, 0, 0.47) @ S(0.075), M["hen"], 0.0, 2)                            # head
    for i, x in enumerate((0.10, 0.13, 0.16)):
        m.blob(T(x, 0, 0.55 + (0.01 if i == 1 else 0)) @ S(0.025, 0.01, 0.035), M["comb"], 0.0, 1)
    m.cone(T(0.19, 0, 0.47) @ R(pitch=90), 8, 0.025, 0.0, 0.06, M["beak"])
    m.blob(T(0.18, 0, 0.41) @ S(0.015, 0.01, 0.03), M["comb"], 0.0, 1)              # wattle
    eyes(m, 0.17, 0.04, 0.49, 0.017)
    m.blob(T(-0.17, 0, 0.42) @ S(0.06, 0.04, 0.09) @ R(pitch=-25), M["hen"], 0.0, 1) # tail
    for side in (-1, 1):
        m.blob(T(-0.01, side * 0.12, 0.33) @ S(0.11, 0.03, 0.07), M["hen"], 0.0, 1)  # wings
    return [m.build()] + legs("Hen", rng, HEN_HIPS, 0.18, 0.012, M["beak"], M["beak"], foot_len=0.035)


def build_all():
    rng = random.Random(SEED)
    return cow(rng) + sheep(rng) + hen(rng)


run("LIAnimals", "li_animals", build_all, view_yaw=-30.0, grouped=True, base_z=0.0)
