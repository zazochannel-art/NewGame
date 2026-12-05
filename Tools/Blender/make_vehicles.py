# Builds LOST ISLAND's own cartoon vehicles in Blender: tractor, pickup, off-roader, buggy and bulldozer, each as a
# body plus one mesh per wheel, in the vehicle's own chassis space (front +X, origin = chassis centre) so the game
# places them as they are. Wheel positions and sizes come from Tools/Blender/vehicles.json, which the game writes
# with the dev command LIDumpVehicles, so the models always sit on the physics wheels.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_vehicles.py -- [--preview]
# Output: Tools/Blender/Export/li_vehicles.glb; import with Tools/Blender/import_art.py (-> /Game/Art/Vehicles).
import json
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from li_blender import Model, R, T, make_material, run  # noqa: E402

SEED = 3307
HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, "vehicles.json")) as f:
    LAYOUT = {v["art"]: v for v in json.load(f) if v["art"]}

M = {
    "tyre": make_material("M_LI_Tyre", (0.13, 0.13, 0.14), roughness=0.95),
    "glass": make_material("M_LI_Glass", (0.62, 0.84, 0.92), roughness=0.15),
    "dark": make_material("M_LI_VehDark", (0.22, 0.23, 0.25), roughness=0.6),
    "chrome": make_material("M_LI_Chrome", (0.80, 0.80, 0.78), roughness=0.3, metallic=0.6),
    "light": make_material("M_LI_HeadLight", (1.0, 0.96, 0.78), roughness=0.2),
    "tail": make_material("M_LI_TailLight", (0.92, 0.12, 0.10), roughness=0.3),
    "seat": make_material("M_LI_Seat", (0.30, 0.20, 0.14)),
    "white": make_material("M_LI_VehWhite", (0.95, 0.95, 0.92), roughness=0.5),
    "red": make_material("M_LI_VehRed", (0.86, 0.17, 0.12), roughness=0.45),
    "yellow": make_material("M_LI_VehYellow", (0.98, 0.76, 0.12), roughness=0.45),
    "blue": make_material("M_LI_VehBlue", (0.16, 0.45, 0.85), roughness=0.4),
    "green": make_material("M_LI_VehGreen", (0.32, 0.58, 0.28), roughness=0.5),
    "orange": make_material("M_LI_VehOrange", (0.98, 0.48, 0.10), roughness=0.45),
}


def B(m, c, h, mat, rot=None):
    """Rounded box in centimetres (centre, half size)."""
    return m.box(tuple(v / 100.0 for v in c), tuple(v / 100.0 for v in h), mat, rot)


def cyl_y(m, c, r, w, mat, r2=None):
    """Cylinder with its axis along Y, centred on c (cm)."""
    m.cone(T(*(v / 100.0 for v in c)) @ R(roll=-90) @ T(0, 0, -w / 200.0), 14, r / 100.0,
           (r if r2 is None else r2) / 100.0, w / 100.0, mat)


def cyl_z(m, c, r, h, mat, r2=None):
    """Upright cylinder standing on c (cm)."""
    m.cone(T(*(v / 100.0 for v in c)), 10, r / 100.0, (r if r2 is None else r2) / 100.0, h / 100.0, mat)


def cyl_x(m, c, r, w, mat):
    m.cone(T(*(v / 100.0 for v in c)) @ R(pitch=90) @ T(0, 0, -w / 200.0), 14, r / 100.0, r / 100.0, w / 100.0, mat)


def wheels(name, rng, rim, lugs=False):
    """One model per physics wheel: chunky tyre, coloured rim, hub cap (and tractor lugs)."""
    out = []
    for index, wheel in enumerate(LAYOUT[name]["wheels"]):
        m = Model("%s_Wheel%d" % (name, index), rng)
        x, y, z = wheel["center"]
        r, w = wheel["radius"], wheel["width"]
        side = 1.0 if y >= 0 else -1.0
        cyl_y(m, (x, y, z), r, w, M["tyre"])
        cyl_y(m, (x, y + side * w * 0.5, z), r * 0.62, 3.0, rim)            # rim face, outside
        cyl_y(m, (x, y + side * (w * 0.5 + 2.5), z), r * 0.22, 3.0, M["chrome"])  # hub cap
        if lugs:
            for i in range(14):
                a = i / 14.0 * math.tau
                B(m, (x + math.cos(a) * r, y, z + math.sin(a) * r), (r * 0.09, w * 0.46, r * 0.06), M["tyre"],
                  R(pitch=-math.degrees(a)))
        out.append(m.build())
    return out


def lights(m, x, ys, z, r=7.0, mat=None):
    for y in ys:
        cyl_x(m, (x, y, z), r, 6.0, mat or M["light"])


def tractor(rng):
    m = Model("Tractor_Body", rng)
    B(m, (10, 0, -38), (125, 26, 14), M["dark"])                  # frame
    B(m, (78, 0, 2), (66, 34, 32), M["red"])                      # engine hood
    B(m, (146, 0, -2), (4, 28, 26), M["dark"])                    # grille
    for z in (-14, -2, 10, 22):
        B(m, (150, 0, z), (2, 24, 2), M["chrome"])
    lights(m, 148, (-22, 22), 24)
    B(m, (112, 0, -50), (10, 66, 7), M["dark"])                   # front axle
    cyl_z(m, (100, 20, 30), 5, 70, M["dark"])                     # exhaust stack
    cyl_z(m, (100, 20, 100), 6.5, 6, M["dark"])
    B(m, (-75, 0, -10), (55, 56, 10), M["red"])                   # cab floor
    for x in (-25, -125):
        for y in (-52, 52):
            B(m, (x, y, 62), (4, 4, 66), M["dark"])               # cab posts
    B(m, (-75, 0, 132), (64, 62, 7), M["white"])                  # roof
    B(m, (-24, 0, 62), (2, 48, 52), M["glass"])                   # windscreen
    B(m, (-126, 0, 72), (2, 48, 42), M["glass"])                  # back window
    B(m, (-82, 0, 14), (20, 22, 14), M["seat"])
    B(m, (-96, 0, 40), (6, 22, 22), M["seat"])
    cyl_z(m, (-50, 0, 0), 3, 34, M["dark"])                        # steering column
    m.cone(T(-0.5, 0, 0.34) @ R(pitch=-30), 12, 0.13, 0.13, 0.03, M["dark"])  # steering wheel
    for side in (-1, 1):                                          # rear mudguards over the big wheels
        B(m, (-92, side * 86, 48), (60, 25, 4), M["red"])
        B(m, (-38, side * 86, 22), (4, 25, 26), M["red"], R(pitch=-30))
        B(m, (-146, side * 86, 22), (4, 25, 26), M["red"], R(pitch=30))
        B(m, (-92, side * 60, 10), (52, 3, 34), M["red"])
    B(m, (-150, 0, -40), (8, 20, 8), M["dark"])                   # hitch
    return [m.build()] + wheels("Tractor", rng, M["yellow"], lugs=True)


def pickup(rng):
    m = Model("Pickup_Body", rng)
    B(m, (0, 0, -16), (228, 70, 28), M["blue"])                   # lower body
    B(m, (20, 0, 46), (62, 66, 36), M["blue"])                    # cab
    B(m, (84, 0, 46), (3, 58, 26), M["glass"], R(pitch=-25))      # windscreen
    B(m, (-43, 0, 48), (2, 56, 22), M["glass"])
    for side in (-1, 1):
        B(m, (20, side * 66, 50), (46, 2, 20), M["glass"])        # side windows
        B(m, (-130, side * 66, 28), (96, 4, 16), M["blue"])       # bed walls
        for x in (148, -148):
            B(m, (x, side * 82, 18), (48, 17, 5), M["blue"])      # wheel arches
    B(m, (-224, 0, 28), (4, 70, 16), M["blue"])                   # tailgate
    B(m, (-130, 0, 12), (92, 62, 2), M["dark"])                   # bed floor
    B(m, (234, 0, -24), (8, 74, 10), M["chrome"])                 # bumpers
    B(m, (-234, 0, -24), (8, 74, 10), M["chrome"])
    B(m, (229, 0, -2), (3, 40, 10), M["dark"])                    # grille
    lights(m, 230, (-54, 54), 0)
    for y in (-60, 60):
        B(m, (-228, y, 6), (3, 8, 8), M["tail"])
    return [m.build()] + wheels("Pickup", rng, M["white"])


def offroader(rng):
    m = Model("Offroader_Body", rng)
    B(m, (0, 0, -14), (210, 68, 30), M["green"])                  # lower body
    B(m, (-28, 0, 52), (160, 64, 36), M["green"])                 # cabin
    B(m, (134, 0, 52), (3, 56, 28), M["glass"], R(pitch=-18))
    for side in (-1, 1):
        B(m, (-28, side * 64, 58), (140, 2, 20), M["glass"])
        for x in (140, -140):
            B(m, (x, side * 80, 20), (50, 16, 5), M["green"])
    B(m, (-189, 0, 58), (2, 56, 20), M["glass"])
    for x in (-130, -28, 74):                                     # roof rack
        B(m, (x, 0, 94), (4, 60, 3), M["dark"])
    for y in (-58, 58):
        B(m, (-28, y, 97), (110, 3, 3), M["dark"])
    cyl_x(m, (-222, 0, 26), 34, 22, M["tyre"])                    # spare wheel
    cyl_x(m, (-234, 0, 26), 20, 4, M["green"])
    B(m, (216, 0, -22), (8, 72, 12), M["dark"])
    B(m, (-216, 0, -22), (8, 72, 12), M["dark"])
    lights(m, 212, (-50, 50), 4, r=9)
    for y in (-60, 60):
        B(m, (-212, y, 4), (3, 7, 9), M["tail"])
    return [m.build()] + wheels("Offroader", rng, M["white"])


def buggy(rng):
    m = Model("Buggy_Body", rng)
    B(m, (0, 0, -24), (120, 46, 7), M["dark"])                    # floor pan
    B(m, (118, 0, -12), (40, 44, 14), M["orange"])                # nose
    B(m, (150, 0, -20), (10, 50, 6), M["dark"])                   # front bumper
    for side in (-1, 1):
        B(m, (105, side * 78, 4), (34, 16, 4), M["orange"])       # mudguards
        B(m, (-105, side * 78, 4), (34, 16, 4), M["orange"])
        B(m, (0, side * 46, -6), (90, 4, 14), M["orange"])        # side panels
    B(m, (-10, 0, -6), (26, 24, 14), M["seat"])
    B(m, (-34, 0, 22), (6, 24, 26), M["seat"])
    B(m, (-98, 0, -2), (30, 36, 22), M["dark"])                   # engine
    for y in (-14, 14):
        cyl_x(m, (-132, y, 6), 4, 30, M["chrome"])                 # exhausts
    for x, lean in ((44, -22), (-54, 12)):                        # roll cage hoops
        for y in (-40, 40):
            B(m, (x, y, 38), (3, 3, 48), M["dark"], R(pitch=lean))
        B(m, (x + (lean * -0.9 if lean < 0 else -lean * 0.9), 0, 84), (3, 42, 3), M["dark"])
    for y in (-40, 40):
        B(m, (-6, y, 84), (52, 3, 3), M["dark"])
    lights(m, 28, (-22, 22), 92, r=7)
    m.cone(T(0.3, 0, 0.12) @ R(pitch=-40), 12, 0.12, 0.12, 0.03, M["dark"])  # steering wheel
    return [m.build()] + wheels("Buggy", rng, M["orange"])


def bulldozer(rng):
    m = Model("Bulldozer_Body", rng)
    B(m, (-20, 0, -30), (150, 70, 18), M["dark"])                 # undercarriage
    B(m, (-10, 0, 20), (140, 86, 38), M["yellow"])                # body
    B(m, (70, 0, 66), (56, 70, 10), M["yellow"])                  # engine deck
    for z in (40, 52, 64):
        B(m, (128, 0, z), (2, 60, 3), M["dark"])                  # grille slats
    B(m, (-70, 0, 108), (58, 62, 52), M["yellow"])                # cab
    B(m, (-11, 0, 110), (2, 52, 38), M["glass"])
    B(m, (-129, 0, 110), (2, 52, 38), M["glass"])
    for side in (-1, 1):
        B(m, (-70, side * 62, 112), (46, 2, 34), M["glass"])
    B(m, (-70, 0, 164), (66, 70, 6), M["dark"])                   # roof
    cyl_z(m, (40, 30, 70), 6, 70, M["dark"])
    lights(m, -10, (-46, 46), 166, r=7)
    B(m, (212, 0, -26), (12, 152, 46), M["yellow"], R(pitch=8))   # blade
    B(m, (222, 0, -70), (6, 152, 6), M["chrome"])                 # cutting edge
    for y in (-60, 60):
        B(m, (168, y, -6), (44, 9, 9), M["dark"], R(pitch=10))    # push arms
        cyl_x(m, (150, y, 30), 7, 60, M["chrome"])                 # rams
    return [m.build()] + wheels("Bulldozer", rng, M["yellow"])


def build_all():
    rng = random.Random(SEED)
    out = []
    for build in (tractor, pickup, offroader, buggy, bulldozer):
        out += build(rng)
    return out


run("LIVehicles", "li_vehicles", build_all, view_yaw=-30.0, grouped=True)
