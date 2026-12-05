# Builds LOST ISLAND's own loose farm-yard props in Blender (crate, barrels, traffic cone, pallet, round hay bale)
# and exports them as one .glb. Sizes match the physics bodies in LIPhysicsProp.cpp; each model is centred on the
# body's centre (not its base). The hay bale lies along its local Z axis, like the capsule it rides on.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_props.py -- [--preview]
# Output: Tools/Blender/Export/li_props.glb; import with Tools/Blender/import_art.py.
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from li_blender import Model, R, S, T, make_material, run  # noqa: E402

SEED = 911

M = {
    "crate": make_material("M_LI_CrateWood", (0.66, 0.48, 0.27)),
    "crate_dark": make_material("M_LI_CrateWoodDark", (0.44, 0.30, 0.16)),
    "crate_inside": make_material("M_LI_CrateInside", (0.22, 0.15, 0.09)),
    "pallet": make_material("M_LI_PalletWood", (0.76, 0.62, 0.42)),
    "pallet_block": make_material("M_LI_PalletBlock", (0.58, 0.45, 0.28)),
    "drum_blue": make_material("M_LI_DrumBlue", (0.13, 0.34, 0.64), roughness=0.5, metallic=0.3),
    "drum_red": make_material("M_LI_DrumRed", (0.72, 0.17, 0.11), roughness=0.5, metallic=0.3),
    "drum_green": make_material("M_LI_DrumGreen", (0.21, 0.44, 0.21), roughness=0.5, metallic=0.3),
    "drum_lid": make_material("M_LI_DrumLid", (0.33, 0.33, 0.35), roughness=0.45, metallic=0.5),
    "cone": make_material("M_LI_ConeOrange", (0.98, 0.38, 0.07), roughness=0.6),
    "cone_band": make_material("M_LI_ConeBand", (0.96, 0.96, 0.93), roughness=0.3),
    "cone_base": make_material("M_LI_ConeBase", (0.12, 0.12, 0.13)),
    "straw": make_material("M_LI_Straw", (0.86, 0.73, 0.40)),
    "straw_end": make_material("M_LI_StrawEnd", (0.74, 0.58, 0.29)),
    "straw_dark": make_material("M_LI_StrawDark", (0.62, 0.47, 0.22)),
    "net": make_material("M_LI_BaleNet", (0.90, 0.90, 0.86)),
    "fence": make_material("M_LI_FenceWood", (0.82, 0.64, 0.42)),
    "fence_post": make_material("M_LI_FencePost", (0.58, 0.42, 0.26)),
}


def crate(name, rng):
    m = Model(name, rng)
    h = 0.4  # half size: 80 cm cube
    m.box((0, 0, 0), (h - 0.03, h - 0.03, h - 0.03), M["crate_inside"])
    # three planks per face with small gaps
    for i in range(3):
        c = -h + 0.135 + i * 0.265
        for s in (-1, 1):
            m.box((s * (h - 0.02), 0, c), (0.02, h - 0.02, 0.12), M["crate"])   # +-X faces, horizontal planks
            m.box((0, s * (h - 0.02), c), (h - 0.02, 0.02, 0.12), M["crate"])   # +-Y faces
            m.box((c, 0, s * (h - 0.02)), (0.12, h - 0.02, 0.02), M["crate"])   # top and bottom
    # battens on every edge
    for a in (-1, 1):
        for b in (-1, 1):
            m.box((a * (h - 0.04), b * (h - 0.04), 0), (0.045, 0.045, h), M["crate_dark"])
            m.box((a * (h - 0.04), 0, b * (h - 0.04)), (0.045, h, 0.045), M["crate_dark"])
            m.box((0, a * (h - 0.04), b * (h - 0.04)), (h, 0.045, 0.045), M["crate_dark"])
    for s in (-1, 1):  # diagonal braces on the X faces
        m.box((s * (h + 0.005), 0, 0), (0.02, h * 1.2, 0.04), M["crate_dark"], R(roll=45))
    # nail heads where the planks meet the battens, two per plank end, on the four side faces
    for i in range(3):
        c = -h + 0.135 + i * 0.265
        for s in (-1, 1):
            for e in (-1, 1):
                for off in (-0.04, 0.04):
                    m.box((s * (h + 0.003), e * (h - 0.04), c + off), (0.004, 0.006, 0.006), M["drum_lid"])
                    m.box((e * (h - 0.04), s * (h + 0.003), c + off), (0.006, 0.004, 0.006), M["drum_lid"])
    return m.build()


def barrel(name, rng, paint):
    m = Model(name, rng)
    r, hh = 0.29, 0.45
    m.cone(T(0, 0, -hh), 32, r, r, hh * 2, paint)
    for z in (-hh, -0.15, 0.13, hh - 0.03):  # rolling hoops and rims
        m.cone(T(0, 0, z), 32, r + 0.015, r + 0.015, 0.03, M["drum_lid"] if abs(z) > 0.4 else paint)
    m.cone(T(0, 0, hh - 0.005), 32, r - 0.03, r - 0.03, 0.01, M["drum_lid"])
    m.cone(T(0.13, 0, hh), 6, 0.035, 0.035, 0.025, M["drum_lid"])  # bung
    m.cone(T(-0.15, 0.05, hh), 6, 0.022, 0.022, 0.02, M["drum_lid"])  # vent
    return m.build()


def cone(name, rng):
    m = Model(name, rng)
    base = -0.35
    m.box((0, 0, base + 0.02), (0.19, 0.19, 0.02), M["cone_base"])
    m.cone(T(0, 0, base + 0.04), 28, 0.14, 0.025, 0.66, M["cone"])
    for z0, height in ((0.22, 0.1), (0.42, 0.07)):  # reflective bands, following the taper
        r0 = 0.14 - (z0 - 0.04) / 0.66 * 0.115
        r1 = 0.14 - (z0 + height - 0.04) / 0.66 * 0.115
        m.cone(T(0, 0, base + z0), 28, r0 + 0.004, r1 + 0.004, height, M["cone_band"])
    return m.build()


def pallet(name, rng):
    m = Model(name, rng)
    for x in (-0.5, 0.0, 0.5):
        for y in (-0.42, 0.0, 0.42):
            m.box((x, y, -0.03), (0.07, 0.07, 0.05), M["pallet_block"])  # nine blocks
    for y in (-0.42, 0.0, 0.42):
        m.box((0, y, 0.035), (0.6, 0.07, 0.012), M["pallet_block"])   # stringer boards
        m.box((0, y, -0.09), (0.6, 0.07, 0.01), M["pallet"])          # bottom boards
    for i in range(5):
        x = -0.5 + i * 0.25
        m.box((x, 0, 0.062), (0.075 + rng.uniform(-0.005, 0.005), 0.5, 0.012), M["pallet"])  # top boards
    return m.build()


def hay_bale(name, rng):
    m = Model(name, rng)
    r, hh = 0.6, 0.75
    seg = 40
    edge = 0.07  # the round bale's ends are rolled over, not cut square
    m.cone(T(0, 0, -hh + edge), seg, r, r, (hh - edge) * 2, M["straw"], jitter=0.012)
    for s in (-1, 1):  # rounded shoulders: three short tapering rings
        for k, (z0, z1) in enumerate(((0.0, 0.03), (0.03, 0.055), (0.055, edge))):
            r0 = r - edge * (1 - math.cos(z0 / edge * math.pi / 2)) * 0.9
            r1 = r - edge * (1 - math.cos(z1 / edge * math.pi / 2)) * 0.9
            if s > 0:
                m.cone(T(0, 0, hh - edge + z0), seg, r0, r1, z1 - z0, M["straw"], jitter=0.01)
            else:
                m.cone(T(0, 0, -hh + edge - z1), seg, r1, r0, z1 - z0, M["straw"], jitter=0.01)
    rim = r - edge * 0.9
    for z in (-hh - 0.002, hh - 0.018):  # spiral ends: five rings in alternating shades, sunk toward the middle
        for k, f in enumerate((1.0, 0.8, 0.6, 0.4, 0.2)):
            dz = 0.003 * k * (1 if z > 0 else -1)
            m.cone(T(0, 0, z + dz), seg, rim * f, rim * f, 0.02, M["straw_end"] if k % 2 == 0 else M["straw_dark"])
    for z in (-0.5, -0.25, 0.0, 0.25, 0.5):  # net wrap: thin bands
        m.cone(T(0, 0, z), seg, r + 0.006, r + 0.006, 0.018, M["net"])
    for i in range(70):  # loose straws poking out of the surface and the ends
        a = rng.uniform(0, math.tau)
        z = rng.uniform(-hh + 0.05, hh - 0.05)
        m.box((math.cos(a) * (r + 0.005), math.sin(a) * (r + 0.005), z),
              (0.004, 0.004, rng.uniform(0.04, 0.09)), M["straw_dark"] if i % 3 else M["straw_end"],
              R(math.degrees(a) + rng.uniform(-30, 30), rng.uniform(-70, 70)))
    return m.build()


def plank(name, rng):
    """Loose crate plank: the debris a smashed crate breaks into (centred on its origin)."""
    m = Model(name, rng)
    m.box((0, 0, 0), (0.38, 0.12, 0.02), M["crate"])
    m.box((0.3, 0, 0.022), (0.045, 0.11, 0.008), M["crate_dark"])  # a bit of batten still nailed on
    return m.build()


def fence_post(name, rng):
    """Fence post standing on its origin, 1.15 m tall, with a rounded cap."""
    m = Model(name, rng)
    # a split, weathered round post: eight-sided, a little uneven, narrowing slightly to a bevelled top
    m.cone(T(0, 0, 0), 8, 0.072, 0.064, 1.06, M["fence_post"], jitter=0.06)
    m.cone(T(0, 0, 1.06), 8, 0.064, 0.03, 0.06, M["fence_post"], jitter=0.05)
    for k in range(3):  # weather cracks running down the grain
        a = rng.uniform(0, math.tau)
        z = rng.uniform(0.35, 0.8)
        m.box((math.cos(a) * 0.066, math.sin(a) * 0.066, z), (0.004, 0.006, rng.uniform(0.12, 0.25)), M["crate_inside"],
              R(math.degrees(a)))
    m.box((0, 0, 0.03), (0.08, 0.08, 0.03), M["crate_inside"])  # damp, dark foot where it enters the ground
    return m.build()


def fence_rail(name, rng):
    """Fence rail, 2 m along X, centred on its origin (the game stretches it to the bay length)."""
    m = Model(name, rng)
    # a sawn board with eased edges, two dark knots and nail heads at both ends
    m.box((0, 0, 0), (1.0, 0.025, 0.07), M["fence"])
    for x in (rng.uniform(-0.7, -0.2), rng.uniform(0.2, 0.7)):
        z = rng.uniform(-0.03, 0.03)
        for s in (-1, 1):
            m.box((x, s * 0.0255, z), (0.013, 0.002, 0.009), M["fence_post"])
    for x in (-0.96, 0.96):
        for z in (-0.035, 0.035):
            m.box((x, 0.027, z), (0.005, 0.003, 0.005), M["drum_lid"])
    return m.build()


def build_all():
    rng = random.Random(SEED)
    return [
        crate("Crate", rng),
        barrel("Barrel_Blue", rng, M["drum_blue"]),
        barrel("Barrel_Red", rng, M["drum_red"]),
        barrel("Barrel_Green", rng, M["drum_green"]),
        cone("Cone", rng),
        pallet("Pallet", rng),
        hay_bale("HayBale", rng),
        plank("Plank", rng),
        fence_post("Fence_Post", rng),
        fence_rail("Fence_Rail", rng),
    ]


run("LIProps", "li_props", build_all, view_yaw=-30.0)
