# Builds LOST ISLAND's own farm-yard buildings in Blender and exports them as one .glb:
# finished barn and farmhouse, grain silo, the three material depots and the fuel pump.
# Sizes and the +X front match the code-built versions (and their collision), so the game can swap them in.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_buildings.py -- [--preview]
# Output: Tools/Blender/Export/li_buildings.glb; import with Tools/Blender/import_buildings.py.
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from li_blender import Model, R, S, T, make_material, run  # noqa: E402
from mathutils import Vector  # noqa: E402

SEED = 5120

M = {
    "barn_red": make_material("M_LI_BarnRed", (0.62, 0.17, 0.13)),
    "barn_red_dark": make_material("M_LI_BarnRedDark", (0.48, 0.12, 0.10)),
    "trim": make_material("M_LI_Trim", (0.93, 0.92, 0.88)),
    "roof_grey": make_material("M_LI_RoofGrey", (0.30, 0.31, 0.33), roughness=0.7),
    "roof_grey_dark": make_material("M_LI_RoofGreyDark", (0.22, 0.23, 0.25), roughness=0.7),
    "roof_blue": make_material("M_LI_RoofBlue", (0.30, 0.36, 0.44), roughness=0.8),
    "roof_blue_dark": make_material("M_LI_RoofBlueDark", (0.23, 0.28, 0.35), roughness=0.8),
    "plaster": make_material("M_LI_Plaster", (0.90, 0.84, 0.70)),
    "stone": make_material("M_LI_Stone", (0.55, 0.53, 0.50)),
    "wood": make_material("M_LI_Wood", (0.55, 0.40, 0.24)),
    "wood_light": make_material("M_LI_WoodLight", (0.74, 0.56, 0.35)),
    "wood_dark": make_material("M_LI_WoodDark", (0.36, 0.25, 0.15)),
    "shutter": make_material("M_LI_Shutter", (0.25, 0.45, 0.36)),
    "glass": make_material("M_LI_Glass", (0.20, 0.30, 0.38), roughness=0.15),
    "brick": make_material("M_LI_Brick", (0.66, 0.30, 0.20)),
    "brick_dark": make_material("M_LI_BrickDark", (0.52, 0.23, 0.16)),
    "concrete": make_material("M_LI_Concrete", (0.70, 0.69, 0.66)),
    "hay": make_material("M_LI_Hay", (0.86, 0.74, 0.40)),
    "metal": make_material("M_LI_Metal", (0.78, 0.80, 0.81), roughness=0.4, metallic=0.6),
    "metal_dark": make_material("M_LI_MetalDark", (0.50, 0.53, 0.55), roughness=0.45, metallic=0.6),
    "silo_roof": make_material("M_LI_SiloRoof", (0.64, 0.26, 0.16), roughness=0.6),
    "flower_red": make_material("M_LI_FlowerRed", (0.88, 0.25, 0.22)),
    "flower_yellow": make_material("M_LI_FlowerYellow", (0.97, 0.80, 0.22)),
    "leaf": make_material("M_LI_BLeaf", (0.30, 0.52, 0.22)),
    "leaf_dark": make_material("M_LI_BLeafDark", (0.16, 0.32, 0.13)),
    "leaf_sun": make_material("M_LI_BLeafSun", (0.42, 0.62, 0.25)),
    "gravel": make_material("M_LI_Gravel", (0.57, 0.56, 0.52)),
    "gravel_light": make_material("M_LI_GravelLight", (0.70, 0.68, 0.63)),
    "board": make_material("M_LI_Board", (0.92, 0.88, 0.78)),
    "pump_red": make_material("M_LI_PumpRed", (0.75, 0.13, 0.10)),
    "dark": make_material("M_LI_Dark", (0.10, 0.10, 0.11)),
    "display": make_material("M_LI_Display", (0.35, 0.85, 0.45), roughness=0.3),
    "stripe": make_material("M_LI_Stripe", (0.95, 0.75, 0.10)),
    "post": make_material("M_LI_Post", (0.30, 0.30, 0.32), roughness=0.5, metallic=0.4),
}


def slope(m, x_half, a, b, thick, mat, x_center=0.0):
    """A roof panel from YZ point a to b (left to right), lying on the outside of that line."""
    a, b = Vector(a), Vector(b)
    d = b - a
    angle = math.atan2(d.y, d.x)
    normal = Vector((-math.sin(angle), math.cos(angle)))
    mid = (a + b) / 2 + normal * thick
    m.box((x_center, mid.x, mid.y), (x_half, d.length / 2, thick), mat, R(roll=math.degrees(angle)))


def roof(m, x_half, profile, panel, batten, thick=0.07, rows=4):
    """Roof panels along a convex YZ profile, with battens (shingle rows) on each panel."""
    for a, b in zip(profile, profile[1:]):
        slope(m, x_half, a, b, thick, panel)
        for i in range(rows):
            t = (i + 0.5) / rows
            pa = Vector(a).lerp(Vector(b), t - 0.04)
            pb = Vector(a).lerp(Vector(b), t + 0.04)
            slope(m, x_half, pa, pb, thick * 2.0, batten)


def window(m, center, facing_x, w=0.62, h=0.52, shutters=None):
    """Frame + glass + cross bars on a wall facing +-X (facing_x=+-1) or +-Y (facing_x=0, sign in center)."""
    x, y, z = center
    if facing_x:
        out = (facing_x * 0.03, 0, 0)
        m.box((x, y, z), (0.04, w, h), M["trim"])
        m.box((x + out[0], y, z), (0.03, w - 0.08, h - 0.08), M["glass"])
        m.box((x + out[0] * 1.5, y, z), (0.03, 0.025, h - 0.08), M["trim"])
        m.box((x + out[0] * 1.5, y, z), (0.03, w - 0.08, 0.025), M["trim"])
        if shutters:
            for side in (-1, 1):
                m.box((x + out[0], y + side * (w + 0.22), z), (0.03, 0.2, h), shutters)
    else:
        sy = 1 if y > 0 else -1
        m.box((x, y, z), (w, 0.04, h), M["trim"])
        m.box((x, y + sy * 0.03, z), (w - 0.08, 0.03, h - 0.08), M["glass"])
        m.box((x, y + sy * 0.045, z), (0.025, 0.03, h - 0.08), M["trim"])
        m.box((x, y + sy * 0.045, z), (w - 0.08, 0.03, 0.025), M["trim"])
        if shutters:
            for side in (-1, 1):
                m.box((x + side * (w + 0.22), y + sy * 0.03, z), (0.2, 0.03, h), shutters)


# ---------------------------------------------------------------- barn: 14 x 10 m, walls 4.5 m, door 4.2 x 3.6 m at +X

def barn(name, rng):
    m = Model(name, rng)
    hx, hy, base, wall_h, roof_h, door, door_h, t = 7.0, 5.0, 0.24, 4.5, 3.2, 2.1, 3.6, 0.08
    top = base + wall_h
    m.box((0, 0, base / 2), (hx + 0.3, hy + 0.3, base / 2), M["concrete"])
    # walls (front split around the door)
    z = base + wall_h / 2
    front_half = (hy - door) / 2
    m.box((-hx + t, 0, z), (t, hy, wall_h / 2), M["barn_red"])
    for s in (-1, 1):
        m.box((0, s * (hy - t), z), (hx, t, wall_h / 2), M["barn_red"])
        m.box((hx - t, s * (door + front_half), z), (t, front_half, wall_h / 2), M["barn_red"])
    m.box((hx - t, 0, base + (door_h + wall_h) / 2), (t, door, (wall_h - door_h) / 2), M["barn_red"])
    # board-and-batten: thin vertical strips on the long walls and the back
    for i in range(int(hx * 2 / 0.55)):
        x = -hx + 0.3 + i * 0.55
        for s in (-1, 1):
            m.box((x, s * (hy + 0.01), z), (0.035, 0.03, wall_h / 2), M["barn_red_dark"])
    for i in range(int(hy * 2 / 0.55)):
        m.box((-hx - 0.01, -hy + 0.3 + i * 0.55, z), (0.03, 0.035, wall_h / 2), M["barn_red_dark"])
    # white corner posts, sill and eave boards
    for x in (-hx, hx):
        for y in (-hy, hy):
            m.box((x - math.copysign(0.06, x), y - math.copysign(0.06, y), z), (0.13, 0.13, wall_h / 2), M["trim"])
    for s in (-1, 1):
        m.box((0, s * (hy + 0.03), top - 0.1), (hx, 0.05, 0.1), M["trim"])
    # gambrel gable (solid attic) and roof
    knee_y, knee_z = hy * 0.62, top + roof_h * 0.66
    gable = [(-hy, top), (-knee_y, knee_z), (0, top + roof_h), (knee_y, knee_z), (hy, top)]
    m.prism(gable, -hx, hx, M["barn_red"])
    eave = [(-hy - 0.5, top - 0.38), (-knee_y, knee_z), (0, top + roof_h), (knee_y, knee_z), (hy + 0.5, top - 0.38)]
    roof(m, hx + 0.4, eave, M["roof_grey"], M["roof_grey_dark"], rows=4)
    m.box((0, 0, top + roof_h + 0.1), (hx + 0.4, 0.16, 0.08), M["trim"])
    # gable trim and hay-loft hatch at the front, a round vent at the back
    m.box((hx + 0.03, 0, top + roof_h * 0.36), (0.05, 0.75, 0.62), M["trim"])
    m.box((hx + 0.06, 0, top + roof_h * 0.36), (0.04, 0.62, 0.5), M["barn_red_dark"])
    m.box((hx + 0.09, 0, top + roof_h * 0.36), (0.03, 0.62, 0.05), M["trim"])
    m.box((hx + 0.05, 0, top + roof_h * 0.36 + 0.9), (0.06, 0.08, 0.3), M["wood_dark"])  # hay hoist beam
    m.cone(T(-hx - 0.02, 0, top + roof_h * 0.45) @ R(pitch=-90), 10, 0.5, 0.5, 0.06, M["trim"])
    # door frame and two open doors with white X-bracing
    m.box((hx + 0.02, 0, base + door_h + 0.08), (0.06, door + 0.12, 0.08), M["trim"])
    for s in (-1, 1):
        m.box((hx + 0.02, s * (door + 0.06), base + door_h / 2), (0.06, 0.07, door_h / 2), M["trim"])
        leaf = Vector((hx + 0.1, s * (door + door / 2 + 0.14), base + door_h / 2))
        m.box(leaf, (0.05, door / 2, door_h / 2), M["barn_red"])
        for zz in (-door_h / 2 + 0.08, door_h / 2 - 0.08):
            m.box(leaf + Vector((0.05, 0, zz)), (0.02, door / 2, 0.07), M["trim"])
        for yy in (-door / 2 + 0.07, door / 2 - 0.07):
            m.box(leaf + Vector((0.05, yy, 0)), (0.02, 0.07, door_h / 2), M["trim"])
        diag = math.degrees(math.atan2(door_h, door))
        length = math.hypot(door, door_h) / 2 - 0.1
        for sign in (-1, 1):
            m.box(leaf + Vector((0.06, 0, 0)), (0.02, length, 0.06), M["trim"], R(roll=sign * diag))
    # side windows
    for s in (-1, 1):
        for x in (-4.0, 0.0, 4.0):
            window(m, (x, s * (hy + 0.02), base + 2.9), 0, w=0.45, h=0.4)
    # cupola on the ridge
    m.box((0, 0, top + roof_h + 0.5), (0.6, 0.6, 0.45), M["trim"])
    for s in (-1, 1):
        m.box((s * 0.61, 0, top + roof_h + 0.55), (0.02, 0.4, 0.28), M["dark"])
        m.box((0, s * 0.61, top + roof_h + 0.55), (0.4, 0.02, 0.28), M["dark"])
    m.cone(T(0, 0, top + roof_h + 0.95) @ R(45), 4, 0.95, 0.0, 0.75, M["roof_grey"])
    m.box((0, 0, top + roof_h + 1.95), (0.02, 0.02, 0.3), M["dark"])
    m.box((0, 0, top + roof_h + 2.1), (0.28, 0.02, 0.06), M["dark"])  # weather vane
    # hay inside, a bale and a pitchfork outside
    for x, y, layers in ((-5.2, -3.4, 3), (-5.2, -1.9, 2), (-3.7, -3.4, 2), (-5.2, 3.3, 1)):
        for k in range(layers):
            m.box((x, y, base + 0.32 + k * 0.62), (0.62, 0.42, 0.3), M["hay"])
    m.box((hx + 0.9, -hy + 0.6, 0.3), (0.6, 0.42, 0.3), M["hay"])
    m.box((hx + 0.35, -hy + 1.4, 0.75), (0.02, 0.02, 0.75), M["wood_light"], R(pitch=12))
    return m.build()


# ---------------------------------------------------------------- farmhouse: 9 x 7.6 m, walls 3.2 m, door 1.3 x 2.2 m at +X

def house(name, rng):
    m = Model(name, rng)
    hx, hy, base, wall_h, roof_h, door, door_h, t = 4.5, 3.8, 0.24, 3.2, 2.4, 0.65, 2.2, 0.08
    top = base + wall_h
    m.box((0, 0, base / 2), (hx + 0.3, hy + 0.3, base / 2), M["concrete"])
    z = base + wall_h / 2
    front_half = (hy - door) / 2
    m.box((-hx + t, 0, z), (t, hy, wall_h / 2), M["plaster"])
    for s in (-1, 1):
        m.box((0, s * (hy - t), z), (hx, t, wall_h / 2), M["plaster"])
        m.box((hx - t, s * (door + front_half), z), (t, front_half, wall_h / 2), M["plaster"])
    m.box((hx - t, 0, base + (door_h + wall_h) / 2), (t, door, (wall_h - door_h) / 2), M["plaster"])
    # stone plinth, dark timber corners and a beam under the eaves
    for s in (-1, 1):
        m.box((0, s * (hy + 0.02), base + 0.3), (hx + 0.02, 0.04, 0.3), M["stone"])
        m.box((-hx - 0.02, s * hy / 2, base + 0.3), (0.04, hy / 2, 0.3), M["stone"])
        m.box((hx + 0.02, s * (door + front_half), base + 0.3), (0.04, front_half, 0.3), M["stone"])
        m.box((0, s * (hy + 0.03), top - 0.08), (hx + 0.03, 0.05, 0.08), M["wood_dark"])
    for x in (-hx, hx):
        for y in (-hy, hy):
            m.box((x, y, z), (0.09, 0.09, wall_h / 2), M["wood_dark"])
    # gable, roof, chimney
    gable = [(-hy, top), (0, top + roof_h), (hy, top)]
    m.prism(gable, -hx, hx, M["plaster"])
    for x in (-hx - 0.02, hx + 0.02):
        m.box((x, 0, top + roof_h * 0.45), (0.04, 0.08, roof_h * 0.45), M["wood_dark"])  # gable post
    eave = [(-hy - 0.5, top - 0.36), (0, top + roof_h), (hy + 0.5, top - 0.36)]
    roof(m, hx + 0.45, eave, M["roof_blue"], M["roof_blue_dark"], rows=6)
    m.box((0, 0, top + roof_h + 0.08), (hx + 0.45, 0.14, 0.08), M["roof_blue_dark"])
    cx, cy = -hx * 0.45, hy * 0.45
    m.box((cx, cy, top + roof_h * 0.6), (0.32, 0.32, roof_h * 0.65), M["brick"])
    m.box((cx, cy, top + roof_h * 1.25 + 0.05), (0.38, 0.38, 0.07), M["brick_dark"])
    # front door with a little porch roof on two posts, steps
    m.box((hx - 0.02, 0, base + door_h / 2), (0.05, door, door_h / 2), M["shutter"])
    m.box((hx + 0.03, 0.4, base + 1.05), (0.03, 0.04, 0.04), M["flower_yellow"])  # handle
    m.box((hx + 0.02, 0, base + door_h + 0.06), (0.05, door + 0.1, 0.06), M["wood_dark"])
    for s in (-1, 1):
        m.box((hx + 0.02, s * (door + 0.05), base + door_h / 2), (0.05, 0.06, door_h / 2), M["wood_dark"])
        m.box((hx + 1.25, s * 1.05, base + 1.25), (0.07, 0.07, 1.25), M["wood"])
    for s in (-1, 1):  # porch roof: two panels sloping out to the sides, ridge along X
        a = Vector((0, top - 0.25 + 0.35))
        b = Vector((s * 1.35, top - 0.55))
        pts = (b, a) if s < 0 else (a, b)
        slope(m, 0.8, pts[0], pts[1], 0.05, M["roof_blue"], x_center=hx + 0.7)
    m.box((hx + 0.55, 0, 0.12), (0.55, 1.2, 0.12), M["stone"])
    m.box((hx + 1.3, 0, 0.06), (0.25, 0.9, 0.06), M["stone"])
    # windows with green shutters and flower boxes
    for s in (-1, 1):
        window(m, (hx + 0.02, s * hy * 0.6, base + 1.7), 1, shutters=M["shutter"])
        m.box((hx + 0.14, s * hy * 0.6, base + 1.08), (0.12, 0.55, 0.08), M["wood"])
        for k in range(5):
            m.blob(T(hx + 0.16, s * hy * 0.6 - 0.44 + k * 0.22, base + 1.2) @ S(0.09),
                   M["flower_red"] if k % 2 else M["flower_yellow"], 0.1, 1)
        for x in (-hx * 0.5, hx * 0.5):
            window(m, (x, s * (hy + 0.02), base + 1.7), 0, shutters=M["shutter"])
    window(m, (-hx - 0.02, 0, base + 1.7), -1, shutters=M["shutter"])
    # small bushes along the front
    for y in (-2.9, 2.9):
        shrub(m, Vector((hx + 0.5, y, 0.0)))
    return m.build()


def shrub(m, at):
    """A clipped garden shrub ~0.9 m wide: a few shaded lumps bristling with single leaves, lit ones on top."""
    rng = random.Random(7700 + int(at.y * 10))  # own stream, so the other buildings keep their shapes
    for k in range(5):
        a = k / 5 * math.tau + rng.uniform(-0.3, 0.3)
        d = 0.0 if k == 0 else rng.uniform(0.16, 0.26)
        r = 0.3 if k == 0 else rng.uniform(0.17, 0.23)
        c = at + Vector((math.cos(a) * d, math.sin(a) * d, r * 0.85 + (0.12 if k == 0 else 0.0)))
        m.blob(T(*c) @ S(r * 0.75, r * 0.75, r * 0.65), M["leaf_dark"], 0.0, 1)
        for _ in range(16):
            n = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1) + 0.4)).normalized()
            base = c + Vector((n.x * r * 0.75, n.y * r * 0.75, n.z * r * 0.65)) * rng.uniform(0.8, 1.0)
            tip_dir = (n + Vector((rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5), rng.uniform(-0.3, 0.3)))).normalized()
            side = tip_dir.cross(Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), 1.0))).normalized()
            L = rng.uniform(0.1, 0.16)
            w = L * 0.45
            mid = base + tip_dir * L * 0.45
            mat = M["leaf_sun"] if n.z > 0.4 and c.z > 0.3 else (M["leaf_dark"] if n.z < -0.5 else M["leaf"])
            m.tri_strip([base, mid + side * w * 0.5, mid - side * w * 0.5, base + tip_dir * L - Vector((0, 0, L * 0.15))], mat)


# ---------------------------------------------------------------- grain silo: r 2.5 m, 8.2 m + roof, hopper at +X

def silo(name, rng):
    m = Model(name, rng)
    r, h = 2.5, 8.2
    m.cone(T(), 24, r + 0.25, r + 0.25, 0.25, M["concrete"])
    m.cone(T(0, 0, 0.25), 24, r, r, h - 0.25, M["metal"])
    for i in range(24):  # corrugation ridges
        a = (i + 0.5) / 24 * math.tau
        m.box((math.cos(a) * r, math.sin(a) * r, h / 2 + 0.1), (0.04, 0.04, h / 2 - 0.15), M["metal_dark"], R(math.degrees(a)))
    for zz in (2.0, 4.2, 6.4):
        m.cone(T(0, 0, zz), 24, r + 0.06, r + 0.06, 0.14, M["metal_dark"])
    m.cone(T(0, 0, h), 24, r + 0.12, 0.45, 1.9, M["silo_roof"])
    m.cone(T(0, 0, h + 1.85), 8, 0.45, 0.45, 0.25, M["metal_dark"])
    m.cone(T(0, 0, h + 2.1), 8, 0.6, 0.0, 0.3, M["silo_roof"])
    # ladder with a safety cage on the -Y side
    for x in (-0.22, 0.22):
        m.box((x, -r - 0.18, (h + 0.6) / 2), (0.025, 0.025, (h + 0.6) / 2), M["post"])
    for i in range(int((h + 0.4) / 0.35)):
        m.box((0, -r - 0.18, 0.35 + i * 0.35), (0.22, 0.02, 0.02), M["post"])
    for zz in (2.6, 3.6, 4.6, 5.6, 6.6, 7.6):
        m.box((0, -r - 0.62, zz), (0.42, 0.02, 0.03), M["post"])
        for x in (-0.42, 0.42):
            m.box((x, -r - 0.4, zz), (0.02, 0.22, 0.03), M["post"])
    for x in (-0.42, 0.42, 0.0):
        m.box((x, -r - 0.62 if x == 0 else -r - 0.4, 5.1), (0.02, 0.02, 2.55), M["post"])
    # intake hopper at +X with an auger pipe up to the roof
    m.cone(T(3.3, 0, 0) @ R(45), 4, 0.9, 1.4, 1.2, M["metal_dark"])
    p0, p1 = Vector((3.2, 0, 1.0)), Vector((1.9, 0, h + 0.9))
    d = p1 - p0
    rot = Vector((0, 0, 1)).rotation_difference(d).to_matrix().to_4x4()
    m.cone(T(*p0) @ rot, 8, 0.17, 0.17, d.length, M["metal"])
    m.cone(T(*p1) @ R(pitch=110), 8, 0.2, 0.12, 0.6, M["metal_dark"])
    for frac in (0.35, 0.7):
        leg = p0.lerp(p1, frac)
        m.box((leg.x + 0.4, 0, leg.z / 2), (0.04, 0.04, leg.z / 2), M["post"])
    # sign by the road
    m.box((2.9, -2.3, 0.6), (0.06, 0.06, 0.6), M["wood"])
    m.box((2.9, -2.3, 1.6), (0.06, 0.7, 0.45), M["board"])
    m.box((2.97, -2.3, 1.6), (0.02, 0.5, 0.15), M["hay"])
    return m.build()


# ---------------------------------------------------------------- depots: 6 x 6 m, loading side +X, sign at (3.6, -2.3)

def depot_sign(m, badge):
    m.box((3.6, -2.3, 0.9), (0.07, 0.07, 0.9), M["wood_dark"])
    m.box((3.6, -2.3, 2.0), (0.05, 0.8, 0.4), M["board"])
    m.box((3.66, -2.3, 2.0), (0.02, 0.6, 0.22), badge)


def depot_gravel(name, rng):
    m = Model(name, rng)
    m.blob(T(-0.6, -0.8, 0.2) @ S(2.5, 2.2, 1.9), M["gravel"], 0.12, 2, top=M["gravel_light"], top_z=0.75)
    m.blob(T(1.2, 1.5, 0.1) @ S(1.7, 1.5, 1.2), M["gravel"], 0.14, 2, top=M["gravel_light"], top_z=0.75)
    for k in range(4):  # sleeper bin walls
        m.box((-2.9, 0, 0.13 + k * 0.26), (0.12, 2.9, 0.12), M["wood_dark"] if k % 2 else M["wood"])
        m.box((0, -2.9, 0.13 + k * 0.26), (2.9, 0.12, 0.12), M["wood"] if k % 2 else M["wood_dark"])
    for p in ((-2.9, -2.9), (-2.9, 2.9), (2.9, -2.9)):
        m.box((p[0], p[1], 0.6), (0.14, 0.14, 0.6), M["post"])
    for i in range(10):  # loose stones
        m.blob(T(rng.uniform(0.5, 2.6), rng.uniform(-2.6, 0.3), 0.08) @ S(rng.uniform(0.1, 0.2)), M["stone"], 0.2, 1)
    depot_sign(m, M["gravel"])
    return m.build()


def depot_lumber(name, rng):
    m = Model(name, rng)
    for y in (-1.4, 1.4):
        for layer in range(5):
            for k in range(4):
                m.box((rng.uniform(-0.15, 0.15), y - 0.84 + k * 0.56, 0.2 + layer * 0.34), (2.7, 0.26, 0.15),
                      M["wood_light"] if (layer + k) % 2 else M["wood"])
            m.box((-1.8, y, 0.03 + layer * 0.34), (0.08, 1.12, 0.03), M["wood_dark"])
            m.box((1.8, y, 0.03 + layer * 0.34), (0.08, 1.12, 0.03), M["wood_dark"])
    for x in (-2.8, 2.8):
        for y in (-2.8, 2.8):
            m.box((x, y, 1.65), (0.1, 0.1, 1.65), M["wood_dark"])
        m.box((x, 0, 3.25), (0.1, 2.9, 0.1), M["wood_dark"])
    roof(m, 3.15, [(-3.2, 3.2), (0, 3.9), (3.2, 3.2)], M["roof_grey"], M["roof_grey_dark"], rows=3)
    depot_sign(m, M["wood_light"])
    return m.build()


def depot_bricks(name, rng):
    m = Model(name, rng)
    for ix in range(3):
        for iy in range(3):
            height = 1 + (ix + 2 * iy) % 2
            bx, by = -1.9 + ix * 1.9, -1.9 + iy * 1.9
            for level in range(height):
                z0 = level * 1.1
                m.box((bx, by, z0 + 0.07), (0.7, 0.7, 0.07), M["wood_light"])
                for row in range(6):
                    m.box((bx, by, z0 + 0.2 + row * 0.14), (0.64, 0.64, 0.065),
                          M["brick"] if (row + ix + iy) % 2 else M["brick_dark"])
    for k in range(3):  # cement bags
        m.box((2.6, 1.6 + k * 0.5, 0.15), (0.3, 0.22, 0.14), M["board"], R(rng.uniform(-10, 10)))
    depot_sign(m, M["brick"])
    return m.build()


# ---------------------------------------------------------------- fuel pump: island 1.4 x 3.2 m, canopy 5.2 x 4 m

def fuel_pump(name, rng):
    m = Model(name, rng)
    m.box((0, 0, 0.08), (0.7, 1.6, 0.08), M["concrete"])
    for s in (-1, 1):
        m.box((0, s * 1.52, 0.09), (0.71, 0.08, 0.09), M["stripe"])
    m.box((0, 0, 1.0), (0.32, 0.46, 0.84), M["pump_red"])
    m.box((0, 0, 1.5), (0.33, 0.47, 0.1), M["trim"])
    m.box((0, 0, 1.9), (0.3, 0.44, 0.06), M["dark"])
    for s in (-1, 1):
        m.box((s * 0.33, 0, 1.25), (0.015, 0.26, 0.11), M["display"])
        m.box((s * 0.33, 0, 0.85), (0.015, 0.3, 0.18), M["dark"])
    m.box((0, 0.47, 1.1), (0.08, 0.04, 0.12), M["dark"])
    m.box((0, 0.52, 0.7), (0.025, 0.025, 0.4), M["dark"])
    m.box((0, 0.54, 1.16), (0.03, 0.03, 0.12), M["dark"], R(roll=30))
    for y in (-1.4, 1.4):
        m.box((0, y, 1.8), (0.08, 0.08, 1.7), M["post"])
        m.box((0, y, 0.25), (0.14, 0.14, 0.25), M["stripe"])
    m.box((0, 0, 3.55), (2.6, 2.0, 0.08), M["trim"])
    m.box((0, 0, 3.4), (2.62, 2.02, 0.1), M["pump_red"])
    m.box((0, 0, 3.66), (2.5, 1.9, 0.03), M["post"])
    for x in (-1.6, 0.0, 1.6):  # lights under the canopy
        m.box((x, 0, 3.28), (0.35, 0.12, 0.02), M["board"])
    return m.build()


def build_all():
    rng = random.Random(SEED)
    return [
        barn("Barn", rng),
        house("House", rng),
        silo("Silo", rng),
        depot_gravel("Depot_Gravel", rng),
        depot_lumber("Depot_Lumber", rng),
        depot_bricks("Depot_Bricks", rng),
        fuel_pump("FuelPump", rng),
    ]


run("LIBuildings", "li_buildings", build_all, view_yaw=-35.0)
