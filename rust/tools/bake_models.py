#!/usr/bin/env python3
"""Fit Kenney (CC0) GLB models to the game's furniture boxes.

Usage: bake_models.py <kenney 3d dir> <out dir> < boxes.txt
boxes.txt holds the lines printed by `cargo test dump_model_boxes -- --ignored --nocapture`
("BOX name sx sy sz yaw"). Each mapped model gets a new root node that scales it to the box
(in the model's own frame, so a box turned by +-90 degrees swaps x and z) and moves its bottom
centre to the origin, which is what the game expects. Only the JSON chunk changes; meshes stay.
"""
import json, math, struct, sys

# object -> (file, fit): fit "xyz" stretches to the whole box, "xz" keeps the model's proportions in
# height (for objects whose collider is only the low, solid part, like the armchair seat).
MAP = {
    "chair": ("furniture/chair.glb", "xyz"),
    "kitchen_table": ("furniture/table.glb", "xyz"),
    "dining_table": ("furniture/tableCloth.glb", "xyz"),
    "fridge": ("furniture/kitchenFridgeLarge.glb", "xyz"),
    "bin": ("furniture/trashcan.glb", "xyz"),
    "sofa": ("furniture/loungeSofa.glb", "xyz"),
    "armchair": ("furniture/loungeChair.glb", "xz"),
    "coffee_table": ("furniture/tableCoffee.glb", "xyz"),
    "tv_stand": ("furniture/cabinetTelevision.glb", "xyz"),
    "tv": ("furniture/televisionModern.glb", "xyz"),
    "bed": ("furniture/bedDouble.glb", "xyz"),
    "nightstand": ("furniture/cabinetBedDrawerTable.glb", "xyz"),
    "dresser": ("furniture/sideTableDrawers.glb", "xyz"),
    "bookshelf": ("furniture/bookcaseOpen.glb", "xyz"),
    "item_cheese": ("food/cheese.glb", "xyz"),
    "item_cookie": ("food/cookie-chocolate.glb", "xyz"),
}

# Things that are not level objects (mission pickups), with the size they should have in the game.
EXTRA = ["BOX item_cheese 0.11 0.04 0.11 0", "BOX item_cookie 0.09 0.03 0.09 0"]


def read_glb(path):
    b = open(path, "rb").read()
    n = struct.unpack("<I", b[12:16])[0]
    j = json.loads(b[20:20 + n])
    return j, b[20 + n:]


def write_glb(path, j, rest):
    data = json.dumps(j, separators=(",", ":")).encode()
    data += b" " * ((4 - len(data) % 4) % 4)
    chunk = struct.pack("<I", len(data)) + b"JSON" + data
    total = 12 + len(chunk) + len(rest)
    open(path, "wb").write(struct.pack("<4sII", b"glTF", 2, total) + chunk + rest)


def mat_mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def node_matrix(n):
    if "matrix" in n:
        m = n["matrix"]
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = n.get("translation", [0, 0, 0])
    x, y, z, w = n.get("rotation", [0, 0, 0, 1])
    s = n.get("scale", [1, 1, 1])
    r = [
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ]
    return [[r[i][0] * s[0], r[i][1] * s[1], r[i][2] * s[2], t[i]] for i in range(3)] + [[0, 0, 0, 1]]


def bounds(j):
    lo, hi = [math.inf] * 3, [-math.inf] * 3

    def visit(i, parent):
        n = j["nodes"][i]
        m = mat_mul(parent, node_matrix(n))
        if "mesh" in n:
            for prim in j["meshes"][n["mesh"]]["primitives"]:
                acc = j["accessors"][prim["attributes"]["POSITION"]]
                a, b = acc["min"], acc["max"]
                for cx in (a[0], b[0]):
                    for cy in (a[1], b[1]):
                        for cz in (a[2], b[2]):
                            p = [sum(m[r][k] * v for k, v in enumerate((cx, cy, cz, 1))) for r in range(3)]
                            for k in range(3):
                                lo[k], hi[k] = min(lo[k], p[k]), max(hi[k], p[k])
        for c in n.get("children", []):
            visit(c, m)

    ident = [[float(r == c) for c in range(4)] for r in range(4)]
    for i in j["scenes"][j.get("scene", 0)]["nodes"]:
        visit(i, ident)
    return lo, hi


def main():
    src, out = sys.argv[1], sys.argv[2]
    for line in list(sys.stdin) + EXTRA:
        parts = line.split()
        if len(parts) != 6 or parts[0] != "BOX" or parts[1] not in MAP:
            continue
        name = parts[1]
        sx, sy, sz, yaw = map(float, parts[2:])
        if abs(math.sin(yaw)) > 0.7:
            sx, sz = sz, sx
        file, fit = MAP[name]
        j, rest = read_glb(f"{src}/{file}")
        lo, hi = bounds(j)
        size = [hi[k] - lo[k] for k in range(3)]
        k = [sx / size[0], sy / size[1], sz / size[2]]
        if fit == "xz":
            k[1] = (k[0] + k[2]) * 0.5
        c = [(lo[0] + hi[0]) * 0.5, lo[1], (lo[2] + hi[2]) * 0.5]
        scene = j["scenes"][j.get("scene", 0)]
        j["nodes"].append({"name": f"fit_{name}", "scale": k, "translation": [-c[i] * k[i] for i in range(3)], "children": scene["nodes"]})
        scene["nodes"] = [len(j["nodes"]) - 1]
        j.setdefault("asset", {})["copyright"] = "Kenney (kenney.nl), CC0"
        write_glb(f"{out}/{name}.glb", j, rest)
        if any(img.get("uri", "").startswith("Textures/") for img in j.get("images", [])):
            import os, shutil
            os.makedirs(f"{out}/Textures", exist_ok=True)
            shutil.copy(f"{src}/{file.split('/')[0]}/Textures/colormap.png", f"{out}/Textures/colormap.png")
        print(f"{name:14} <- {file:40} model {size[0]:.2f}x{size[1]:.2f}x{size[2]:.2f}  scale {k[0]:.2f},{k[1]:.2f},{k[2]:.2f}")


main()
