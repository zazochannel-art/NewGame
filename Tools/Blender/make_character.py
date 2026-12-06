# Builds LOST ISLAND's own cartoon castaway in Blender: one rigid piece per bone of the animated mannequin
# (head, torso, upper/lower arms, hands, thighs, calves, shoes...), modelled around the mannequin's reference pose
# from skeleton.json (written by dump_skeleton.py). The game hangs each piece on its bone, so the mannequin's
# animations (walk, run, gather, swim, death...) move the cartoon figure: a jointed, toy-like look.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_character.py -- [--preview]
# Output: Tools/Blender/Export/li_character.glb -> /Game/Art/Character/SM_Char_<bone> (import_art.py).
# Pieces are modelled in the skeletal mesh's own space (cm -> m, Y negated for the glTF -> Unreal conversion):
# the character faces -Y here and its left is +X.
import json
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from li_blender import Model, R, S, T, make_material, run  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

SEED = 9311
HERE = os.path.dirname(os.path.abspath(__file__))
BONES = json.load(open(os.path.join(HERE, "skeleton.json")))["bones"]
FWD = Vector((0.0, -1.0, 0.0))  # the way the character faces, in this space

M = {
    "skin": make_material("M_LI_Skin", (0.94, 0.72, 0.55)),
    "cheek": make_material("M_LI_Cheek", (0.96, 0.58, 0.50)),
    "hair": make_material("M_LI_Hair", (0.40, 0.24, 0.12)),
    "shirt": make_material("M_LI_Shirt", (0.22, 0.64, 0.68)),
    "shirt_dark": make_material("M_LI_ShirtDark", (0.16, 0.48, 0.52)),
    "shorts": make_material("M_LI_Shorts", (0.80, 0.66, 0.44)),
    "rope": make_material("M_LI_RopeBelt", (0.62, 0.48, 0.28)),
    "shoe": make_material("M_LI_Shoe", (0.42, 0.27, 0.16)),
    "sole": make_material("M_LI_Sole", (0.90, 0.86, 0.78)),
    "eye": make_material("M_LI_CharEye", (0.06, 0.06, 0.07), roughness=0.2),
    "eye_white": make_material("M_LI_CharEyeWhite", (1.0, 1.0, 1.0), roughness=0.3),
    "mouth": make_material("M_LI_Mouth", (0.48, 0.18, 0.14)),
}


def P(bone):
    """A joint's reference-pose position, in metres in this space."""
    x, y, z = BONES[bone]["loc"]
    return Vector((x, -y, z)) / 100.0


def toward(direction):
    """Rotation taking +Z onto direction."""
    return direction.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()


def limb(m, a, b, r1, r2, mat, cap_a=True, cap_b=True):
    """Rounded tapered capsule from point a to point b."""
    d = b - a
    m.cone(T(*a) @ toward(d), 10, r1, r2, d.length, mat)
    if cap_a:
        m.blob(T(*a) @ S(r1), mat, 0.0, 2)
    if cap_b:
        m.blob(T(*b) @ S(r2), mat, 0.0, 2)


def lerp(a, b, k):
    return a + (b - a) * k


def head(rng):
    m = Model("Char_head", rng)
    c = P("head") + Vector((0, 0.005, 0.10))         # centre of the skull, a bit above the head joint
    r = 0.155                                       # big cartoon head
    m.blob(T(*c) @ S(r, r * 0.95, r * 1.02), M["skin"], 0.0, 2)
    f = c + FWD * r * 0.9                           # face front
    for side in (-1, 1):
        e = f + Vector((side * 0.055, 0, 0.025))
        m.blob(T(*e) @ S(0.034, 0.02, 0.042), M["eye_white"], 0.0, 1)
        m.blob(T(*(e + FWD * 0.016 + Vector((0, 0, -0.004)))) @ S(0.018, 0.01, 0.024), M["eye"], 0.0, 1)
        m.blob(T(*(f + Vector((side * 0.085, 0.025, -0.045)))) @ S(0.026, 0.01, 0.018), M["cheek"], 0.0, 1)
        m.blob(T(*(c + Vector((side * r * 0.98, 0.01, -0.005)))) @ S(0.022, 0.035, 0.045), M["skin"], 0.0, 1)  # ears
        m.box(tuple(e + Vector((0, 0.004, 0.06))), (0.03, 0.008, 0.008), M["hair"], R(roll=0, yaw=0, pitch=0))  # level brows: a calm, friendly look
    m.blob(T(*(f + FWD * 0.02 + Vector((0, 0, -0.01)))) @ S(0.026, 0.03, 0.024), M["skin"], 0.0, 1)                  # nose
    for i in range(7):                                                              # a wide smile, corners up
        k = (i - 3) / 3.0
        m.blob(T(*(f + Vector((k * 0.045, 0.008 + 0.012 * k * k, -0.072 + 0.022 * k * k)))) @ S(0.012), M["mouth"], 0.0, 1)
    # Messy hair: a cap plus tufts, leaving the face clear.
    m.blob(T(*(c + Vector((0, 0.03, 0.045)))) @ S(r * 1.04, r * 1.0, r * 0.82), M["hair"], 0.0, 2)
    for _ in range(9):
        a = rng.uniform(-2.4, 2.4)
        tuft = c + Vector((r * 0.75 * math.sin(a), r * 0.6 * math.cos(a) + 0.04, r * rng.uniform(0.55, 0.85)))
        m.blob(T(*tuft) @ S(rng.uniform(0.045, 0.065)), M["hair"], 0.0, 1)
    m.blob(T(*(f + Vector((0.03, 0.03, 0.115)))) @ S(0.07, 0.03, 0.035) @ R(yaw=20), M["hair"], 0.0, 1)                # fringe
    return m.build()


def neck(rng):
    m = Model("Char_neck_01", rng)
    limb(m, P("neck_01") + Vector((0, 0, -0.03)), P("head") + Vector((0, 0, 0.02)), 0.062, 0.058, M["skin"])
    return m.build()


def torso(rng):
    m = Model("Char_spine_03", rng)
    top, low = P("spine_05"), P("pelvis")
    c = lerp(low, top, 0.55)
    m.blob(T(*c) @ S(0.17, 0.12, 0.26), M["shirt"], 0.0, 2)                       # round chest and belly
    m.blob(T(*(top + Vector((0, 0.005, 0.0)))) @ S(0.19, 0.11, 0.07), M["shirt"], 0.0, 2)  # shoulders
    for side in (-1, 1):                                                           # a pocket and a seam line
        m.box(tuple(c + Vector((side * 0.07, 0, 0.09)) + FWD * 0.112), (0.035, 0.005, 0.03), M["shirt_dark"])
    m.box(tuple(c + FWD * 0.118 + Vector((0, 0, -0.02))), (0.006, 0.004, 0.17), M["shirt_dark"])
    return m.build()


def pelvis(rng):
    m = Model("Char_pelvis", rng)
    c = P("pelvis") + Vector((0, 0.005, -0.03))
    m.blob(T(*c) @ S(0.165, 0.115, 0.1), M["shorts"], 0.0, 2)
    m.cone(T(*(c + Vector((0, 0, 0.055)))), 16, 0.168, 0.165, 0.03, M["rope"])     # rope belt
    m.blob(T(*(c + FWD * 0.115 + Vector((0.04, 0, 0.07)))) @ S(0.025, 0.012, 0.02), M["rope"], 0.0, 1)  # knot
    return m.build()


def upperarm(rng, s):
    m = Model("Char_upperarm_%s" % s, rng)
    a, b = P("upperarm_" + s), P("lowerarm_" + s)
    sleeve = lerp(a, b, 0.45)
    limb(m, a, sleeve, 0.068, 0.062, M["shirt"], cap_b=False)                         # short sleeve
    limb(m, sleeve, b, 0.052, 0.047, M["skin"], cap_a=False)
    return m.build()


def lowerarm(rng, s):
    m = Model("Char_lowerarm_%s" % s, rng)
    limb(m, P("lowerarm_" + s), P("hand_" + s), 0.047, 0.04, M["skin"])
    return m.build()


def hand(rng, s):
    m = Model("Char_hand_%s" % s, rng)
    a, tip = P("hand_" + s), P("middle_01_" + s)
    c = lerp(a, tip, 0.75)
    m.blob(T(*c) @ toward(tip - a) @ S(0.052, 0.04, 0.065), M["skin"], 0.0, 2)      # mitten
    thumb = P("thumb_02_" + s) if "thumb_02_" + s in BONES else lerp(a, tip, 0.5)
    m.blob(T(*thumb) @ S(0.022), M["skin"], 0.0, 1)
    return m.build()


def thigh(rng, s):
    m = Model("Char_thigh_%s" % s, rng)
    a, b = P("thigh_" + s), P("calf_" + s)
    hem = lerp(a, b, 0.55)
    limb(m, a, hem, 0.1, 0.092, M["shorts"], cap_b=False)                              # baggy shorts leg
    m.cone(T(*hem) @ toward(b - a), 12, 0.095, 0.095, 0.015, M["shorts"])
    limb(m, hem, b, 0.072, 0.064, M["skin"], cap_a=False)
    return m.build()


def calf(rng, s):
    m = Model("Char_calf_%s" % s, rng)
    limb(m, P("calf_" + s), P("foot_" + s), 0.066, 0.05, M["skin"])
    return m.build()


def foot(rng, s):
    m = Model("Char_foot_%s" % s, rng)
    a, ball = P("foot_" + s), P("ball_" + s)
    toe = ball + (ball - a).normalized() * 0.03
    toe.z = 0.035
    heel = Vector((a.x, a.y + 0.03, 0.04))
    c = lerp(heel, toe, 0.5)
    along = toward(Vector((toe.x - heel.x, toe.y - heel.y, 0.0)))  # local Z heel -> toe, local Y up
    length = (toe - heel).length
    m.blob(T(*c) @ along @ S(0.058, 0.05, length * 0.6), M["shoe"], 0.0, 2)  # chunky shoe
    m.blob(T(c.x, c.y, 0.014) @ along @ S(0.062, 0.014, length * 0.63), M["sole"], 0.0, 2)
    m.blob(T(*(a + Vector((0, 0, 0.02)))) @ S(0.05), M["shoe"], 0.0, 1)              # ankle
    return m.build()


def build_all():
    rng = random.Random(SEED)
    parts = [head(rng), neck(rng), torso(rng), pelvis(rng)]
    for s in ("l", "r"):
        parts += [upperarm(rng, s), lowerarm(rng, s), hand(rng, s), thigh(rng, s), calf(rng, s), foot(rng, s)]
    return parts


run("LIChar", "li_character", build_all, view_yaw=-30.0, grouped=True, base_z=0.0)
