# Builds LOST ISLAND's own stylised nature pack in Blender (trees, rocks, bushes, grass) and exports it as one .glb.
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
import bmesh  # noqa: E402
from mathutils import Vector, noise  # noqa: E402

SEED = 7341

M = {
    "bark": make_material("M_LI_Bark", (0.48, 0.32, 0.20)),
    "bark_pale": make_material("M_LI_BarkPale", (0.84, 0.82, 0.76)),
    "bark_mark": make_material("M_LI_BarkMark", (0.20, 0.19, 0.18)),
    "leaf": make_material("M_LI_Leaf", (0.36, 0.64, 0.22)),
    "leaf_sun": make_material("M_LI_LeafSun", (0.42, 0.64, 0.25)),
    "leaf_dark": make_material("M_LI_LeafDark", (0.20, 0.40, 0.17)),
    "leaf_yellow": make_material("M_LI_LeafYellow", (0.66, 0.76, 0.26)),
    "pine": make_material("M_LI_Pine", (0.20, 0.50, 0.32)),
    "pine_sun": make_material("M_LI_PineSun", (0.24, 0.46, 0.30)),
    "pine_dark": make_material("M_LI_PineDark", (0.11, 0.29, 0.21)),
    "rock": make_material("M_LI_Rock", (0.62, 0.60, 0.57)),
    "rock_dark": make_material("M_LI_RockDark", (0.50, 0.48, 0.46)),
    "rock_light": make_material("M_LI_RockLight", (0.60, 0.58, 0.54)),
    "moss": make_material("M_LI_Moss", (0.36, 0.48, 0.22)),
    "bush": make_material("M_LI_Bush", (0.32, 0.60, 0.22)),
    "bush_sun": make_material("M_LI_BushSun", (0.36, 0.56, 0.23)),
    "bush_dark": make_material("M_LI_BushDark", (0.17, 0.36, 0.15)),
    "leaf_yellow_dark": make_material("M_LI_LeafYellowDark", (0.46, 0.57, 0.18)),
    "grass": make_material("M_LI_Grass", (0.33, 0.55, 0.20)),
    "grass_tip": make_material("M_LI_GrassTip", (0.52, 0.67, 0.27)),
    "petal_white": make_material("M_LI_PetalWhite", (0.93, 0.92, 0.86)),
    "petal_yellow": make_material("M_LI_PetalYellow", (0.96, 0.78, 0.18)),
    "petal_pink": make_material("M_LI_PetalPink", (0.88, 0.46, 0.66)),
    "flower_heart": make_material("M_LI_FlowerHeart", (0.86, 0.62, 0.12)),
}


# ---------------------------------------------------------------- trees (~6-9 m)
# Stylised but detailed: a trunk with root flares and a slight lean, real branches, and a crown built from many small
# leaf clusters at the branch ends (lit tops, darker insides), so the silhouette is broken up like real foliage.

def _tip(base, yaw, pitch, length):
    return base @ R(yaw, pitch) @ Vector((0, 0, length))


def _roots(m, rng, r, mat):
    for k in range(5):
        yaw = k * 72 + rng.uniform(-20, 20)
        m.cone(T(0, 0, r * 1.3) @ R(yaw, 118 + rng.uniform(-8, 8)), 4, r * 0.55, r * 0.12, r * 2.6, mat)


def _cluster(m, rng, centre, size, h, sun, mid, dark):
    """A clump of 3-4 lumpy leaf blobs; lighter toward the top of the tree, darker low and inside."""
    for k in range(rng.randint(3, 4)):
        off = Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.4, 0.6))) * size * 0.55
        p = centre + off
        r = size * rng.uniform(0.45, 0.7)
        level = p.z / h
        mat = sun if level > 0.78 and rng.random() < 0.75 else (dark if level < 0.6 or rng.random() < 0.2 else mid)
        # a darker core gives the clump its volume and shade; leaves on its surface give it a broken, leafy edge
        core = dark if mat is dark else mid
        sx, sy, sz = r * 0.72, r * 0.72 * rng.uniform(0.85, 1.1), r * 0.55
        m.blob(T(*p) @ R(rng.uniform(0, 360)) @ S(sx, sy, sz), core, 0.32, 1)
        _leaves(m, rng, p, (sx, sy, sz), size * 0.46, h, sun, mid, dark, count=20)


def _leaves(m, rng, centre, axes, length, h, sun, mid, dark, count=26, slim=1.0):
    """Single leaves standing out of a clump's surface, tipped outward and drooping: lit ones on top, shaded below."""
    for _ in range(count):
        d = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1) + 0.35)).normalized()
        base = centre + Vector((d.x * axes[0], d.y * axes[1], d.z * axes[2])) * rng.uniform(0.75, 1.0)
        tip_dir = (d + Vector((rng.uniform(-0.6, 0.6), rng.uniform(-0.6, 0.6), rng.uniform(-0.4, 0.3)))).normalized()
        side = tip_dir.cross(Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), 1.0))).normalized()
        L = length * rng.uniform(0.7, 1.2)
        w = L * rng.uniform(0.36, 0.5) * slim
        droop = Vector((0, 0, -0.18 * L))
        mid_pt = base + tip_dir * L * 0.45
        tip = base + tip_dir * L + droop
        lit = d.z > 0.35 and base.z > h * 0.55
        mat = sun if lit and rng.random() < 0.8 else (dark if d.z < -0.55 else mid)
        m.tri_strip([base, mid_pt + side * w * 0.5 + d * w * 0.15, mid_pt - side * w * 0.5 + d * w * 0.15, tip], mat)


def tree_broad(name, rng, h, spread, branches, sun, mid, dark):
    m = Model(name, rng)
    lean = rng.uniform(-4, 4)
    r0 = 0.11 * h / 3.0 + 0.1
    _roots(m, rng, r0, M["bark"])
    m.cone(T(), 7, r0, r0 * 0.72, h * 0.36, M["bark"], jitter=0.06)
    top = T(0, 0, h * 0.34) @ R(rng.uniform(0, 360), lean)
    m.cone(top, 6, r0 * 0.74, r0 * 0.42, h * 0.32, M["bark"], jitter=0.06)
    crown_base = top @ Vector((0, 0, h * 0.3))
    tips = []
    for i in range(branches):
        yaw = i * 360 / branches + rng.uniform(-18, 18)
        z0 = h * rng.uniform(0.38, 0.62)
        pitch = rng.uniform(38, 62)
        length = h * spread * rng.uniform(0.26, 0.34)
        base = T(0, 0, z0)
        m.cone(base @ R(yaw, pitch), 4, r0 * 0.32, r0 * 0.12, length, M["bark"])
        mid_pt = _tip(base, yaw, pitch, length * 0.55)
        tip = _tip(base, yaw, pitch, length)
        tips.append(tip)
        for side in (-1, 1):  # two twigs off each branch
            ty, tp = yaw + side * rng.uniform(25, 45), pitch - rng.uniform(5, 20)
            tl = length * rng.uniform(0.35, 0.5)
            m.cone(T(*mid_pt) @ R(ty, tp), 3, r0 * 0.12, r0 * 0.05, tl, M["bark"])
            tips.append(_tip(T(*mid_pt), ty, tp, tl))
    for tip in tips:
        _cluster(m, rng, tip, h * 0.16 * spread, h, sun, mid, dark)
    for k in range(5):  # close the top of the crown
        a = k * 72 + rng.uniform(0, 30)
        p = crown_base + Vector((math.cos(math.radians(a)), math.sin(math.radians(a)), 0)) * h * 0.08 * spread \
            + Vector((0, 0, h * rng.uniform(0.0, 0.12)))
        _cluster(m, rng, p, h * 0.15 * spread, h, sun, mid, dark)
    return m.build()


def tree_pine(name, rng):
    """A spruce: tall straight trunk, whorls of drooping, layered branch fans getting shorter toward the tip."""
    m = Model(name, rng)
    h = 8.5
    _roots(m, rng, 0.24, M["bark"])
    m.cone(T(), 6, 0.24, 0.03, h, M["bark"], jitter=0.04)
    z = 1.1
    whorl = 0
    while z < h - 0.3:
        count = 7 if z < h - 2.5 else 5
        length = (h - z) * 0.36 + 0.35
        for k in range(count):
            yaw = k * 360 / count + whorl * 23 + rng.uniform(-12, 12)
            pitch = rng.uniform(96, 112)  # out and a little down
            centre = _tip(T(0, 0, z), yaw, pitch, length * 0.5)
            level = z / h
            mat = M["pine_sun"] if level > 0.7 and rng.random() < 0.7 else (M["pine_dark"] if rng.random() < 0.45 else M["pine"])
            # a fan: long along the branch, wide sideways, thin vertically (local Y is vertical after R(yaw, ~90))
            m.blob(T(*centre) @ R(yaw, pitch) @ S(length * 0.36, length * 0.16, length * 0.55), mat, 0.3, 1)
            # needle sprigs bristling from the fan, so its outline is feathery
            _leaves(m, rng, centre, (length * 0.32, length * 0.32, length * 0.12), length * 0.3, h, M["pine_sun"], M["pine"],
                    M["pine_dark"], count=8, slim=0.4)
        z += 0.48 + rng.uniform(-0.05, 0.08)
        whorl += 1
    m.blob(T(0, 0, h + 0.1) @ S(0.16, 0.16, 0.5), M["pine_sun"], 0.1, 1)
    return m.build()


def tree_birch(name, rng):
    """A slender pale birch with dark bark marks, thin upswept branches and small airy leaf clusters."""
    m = Model(name, rng)
    h = 7.5
    lean = rng.uniform(-6, 6)
    trunk = R(rng.uniform(0, 360), lean)
    m.cone(trunk, 6, 0.16, 0.06, h * 0.85, M["bark_pale"], jitter=0.04)
    for z in (0.6, 1.3, 1.9, 2.6, 3.4, 4.1, 4.9):
        m.cone(trunk @ T(0, 0, z) @ R(rng.uniform(0, 360)), 6, 0.163 - z * 0.014, 0.16 - z * 0.014,
               rng.uniform(0.05, 0.12), M["bark_mark"])
    tips = []
    for i in range(7):
        yaw = i * 51 + rng.uniform(-15, 15)
        z0 = h * rng.uniform(0.42, 0.75)
        pitch = rng.uniform(28, 48)
        length = rng.uniform(1.2, 1.9)
        base = trunk @ T(0, 0, z0)
        m.cone(base @ R(yaw, pitch), 3, 0.05, 0.02, length, M["bark_pale"])
        tips.append(_tip(base, yaw, pitch, length))
        tips.append(_tip(base, yaw, pitch, length * 0.55))
    tips.append(trunk @ Vector((0, 0, h * 0.88)))
    for tip in tips:
        _cluster(m, rng, tip, 0.95, h, M["leaf_sun"], M["leaf_yellow"], M["leaf_yellow_dark"])
    return m.build()


# ---------------------------------------------------------------- rocks (~1.7 m wide, fitted in game)

def _rock_shape(m, rng, centre, scale, mat, top, alt, cuts, top_z=0.8, subdiv=4):
    """A weathered stone: a dense sphere roughened with layered noise, sliced by a few fracture planes (flat broken
    faces with crisp edges) and banded by faint horizontal strata, so it reads as rock rather than a smooth lump."""
    res = bmesh.ops.create_icosphere(m.bm, subdivisions=subdiv, radius=1.0, matrix=T(*centre) @ R(rng.uniform(0, 360)) @ S(*scale))
    verts = res["verts"]
    seed = Vector((rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(-50, 50)))
    c = Vector(centre)
    planes = []
    for _ in range(cuts):  # fracture planes: a random outward normal, cutting 8-22 % into the stone
        n = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.uniform(-0.2, 1.0))).normalized()
        reach = Vector((abs(n.x) * scale[0], abs(n.y) * scale[1], abs(n.z) * scale[2])).length
        planes.append((n, reach * rng.uniform(0.78, 0.92)))
    for v in verts:
        d = v.co - c
        p = Vector((d.x / scale[0], d.y / scale[1], d.z / scale[2])) * 1.6 + seed
        bump = noise.fractal(p, 0.6, 2.2, 4) * 0.09 + noise.noise(p * 4.0) * 0.025
        strata = math.sin(d.z / max(scale[2], 0.01) * 9.0 + seed.x) * 0.018
        v.co = c + d * (1.0 + bump + strata)
        for n, dist in planes:  # push anything beyond a fracture plane back onto it
            over = (v.co - c).dot(n) - dist
            if over > 0.0:
                v.co -= n * over
    return m._finish(verts, mat, 0.0, top=top, top_z=top_z, alt=alt)


def rock(name, rng, scale, moss):
    m = Model(name, rng)
    faces = _rock_shape(m, rng, (0, 0, scale[2] * 0.55), scale, M["rock"], M["moss"] if moss else M["rock_light"],
                        M["rock_dark"], cuts=rng.randint(4, 6), top_z=0.78 if moss else 0.85)
    floor = scale[2] * 0.2  # flatten the underside so it sits on the ground
    side = (scale[0] * 0.82, scale[1] * 0.3, scale[2] * 0.25)
    faces |= _rock_shape(m, rng, side, (scale[0] * 0.36, scale[1] * 0.33, scale[2] * 0.3), M["rock_dark"],
                         M["rock"], None, cuts=3)
    for v in {v for f in faces for v in f.verts}:
        v.co.z = max(v.co.z, floor) - floor
    return m.build()

def pebble(name, rng):
    """A small flat stone, modelled 1 m across (the game scales it like the old 1 m sphere)."""
    m = Model(name, rng)
    # a water-worn stone: rounded, with one or two chipped flats and a lighter, dry top
    faces = _rock_shape(m, rng, (0, 0, 0.12), (0.5, 0.42, 0.3), M["rock"], M["rock_light"], M["rock_dark"], cuts=2,
                        top_z=0.6, subdiv=3)
    for v in {v for f in faces for v in f.verts}:
        v.co.z = max(v.co.z, 0.0)
    return m.build()

# ---------------------------------------------------------------- bushes (~1.3 m wide)

def bush(name, rng, lumps):
    m = Model(name, rng)
    for k in range(5):  # woody stems in the middle
        m.cone(R(rng.uniform(0, 360), rng.uniform(10, 35)), 3, 0.035, 0.012, rng.uniform(0.5, 0.8), M["bark"])
    for i in range(lumps):
        angle = i / lumps * math.tau + rng.uniform(-0.3, 0.3)
        dist = 0.0 if i == 0 else rng.uniform(0.25, 0.55)
        r = rng.uniform(0.3, 0.42) if i == 0 else rng.uniform(0.18, 0.3)
        z = r * 0.8 + rng.uniform(0.0, 0.35) * (1 - dist)
        mat = M["bush_sun"] if z > 0.55 else (M["bush_dark"] if z < 0.3 else M["bush"])
        c = Vector((math.cos(angle) * dist, math.sin(angle) * dist, z))
        m.blob(T(*c) @ S(r * 0.7, r * 0.7, r * 0.6), M["bush_dark"] if mat is M["bush_dark"] else M["bush"], 0.3, 1)
        _leaves(m, rng, c, (r * 0.7, r * 0.7, r * 0.6), 0.19, 0.9, M["bush_sun"], M["bush"], M["bush_dark"], count=22)
    return m.build()


# ---------------------------------------------------------------- grass clump (~0.4 m) and wild flowers

def grass(name, rng, blades):
    m = Model(name, rng)
    for i in range(blades):
        yaw = rng.uniform(0, math.tau)
        base = Vector((math.cos(yaw), math.sin(yaw), 0)) * rng.uniform(0.0, 0.1)
        lean = Vector((math.cos(yaw), math.sin(yaw), 0)) * rng.uniform(0.04, 0.2)
        side = Vector((-math.sin(yaw + 1.2), math.cos(yaw + 1.2), 0))
        height = rng.uniform(0.18, 0.5)
        width = rng.uniform(0.012, 0.026)
        mid = base + lean * 0.15 + Vector((0, 0, height * 0.45))  # bends more toward the tip, like a real blade
        upper = base + lean * 0.5 + Vector((0, 0, height * 0.82))
        m.tri_strip([base - side * width, base + side * width, mid - side * width * 0.8, mid + side * width * 0.8],
                    M["grass"])
        m.tri_strip([mid - side * width * 0.8, mid + side * width * 0.8, upper - side * width * 0.5,
                     upper + side * width * 0.5, base + lean * 1.25 + Vector((0, 0, height * 0.94))], M["grass_tip"])
    return m.build()


def flower(name, rng, petal, petals):
    """A wild flower ~22 cm tall: a curved stem, two leaves, a ring of petals around a heart."""
    m = Model(name, rng)
    bend = Vector((rng.uniform(-0.02, 0.02), rng.uniform(-0.02, 0.02), 0))
    m.cone(T(), 3, 0.004, 0.003, 0.21, M["grass"])
    for k in (0, 1):
        yaw = k * math.pi + rng.uniform(-0.4, 0.4)
        d = Vector((math.cos(yaw), math.sin(yaw), 0))
        s = Vector((-d.y, d.x, 0))
        b = Vector((0, 0, 0.03 + 0.04 * k))
        m.tri_strip([b - s * 0.006, b + s * 0.006, b + d * 0.05 + Vector((0, 0, 0.03)) - s * 0.012,
                     b + d * 0.05 + Vector((0, 0, 0.03)) + s * 0.012, b + d * 0.1 + Vector((0, 0, 0.035))], M["grass"])
    head = Vector((0, 0, 0.215)) + bend
    for k in range(petals):
        a = k / petals * math.tau
        p = head + Vector((math.cos(a), math.sin(a), 0)) * 0.016
        m.blob(T(*p) @ R(math.degrees(a), 80) @ S(0.007, 0.004, 0.015), M[petal], 0.1, 0)
    m.blob(T(*head) @ S(0.008, 0.008, 0.005), M["flower_heart"], 0.1, 0)
    return m.build()


def build_all():
    rng = random.Random(SEED)
    return [
        tree_broad("Tree_Round", rng, 7.2, 1.0, 7, M["leaf_sun"], M["leaf"], M["leaf_dark"]),
        tree_broad("Tree_RoundB", rng, 6.0, 1.15, 6, M["leaf_sun"], M["leaf"], M["leaf_dark"]),
        tree_pine("Tree_Pine", rng),
        tree_birch("Tree_Birch", rng),
        rock("Rock_Boulder", rng, (1.0, 0.8, 0.62), moss=True),
        rock("Rock_Flat", rng, (1.0, 0.9, 0.42), moss=False),
        rock("Rock_Tall", rng, (0.8, 0.7, 0.85), moss=True),
        bush("Bush_Round", rng, 12),
        bush("Bush_Wide", rng, 16),
        grass("Grass_Clump", rng, 18),
        flower("Flower_White", rng, "petal_white", 7),
        flower("Flower_Yellow", rng, "petal_yellow", 6),
        flower("Flower_Pink", rng, "petal_pink", 5),
        pebble("Pebble", rng),
    ]


run("LINature", "li_nature", build_all, upscale={"Grass": 4.0, "Flower": 8.0, "Pebble": 0.4})
