#!/usr/bin/env python3
"""Fit Kenney (CC0) GLB models to the game's furniture boxes.

Usage: bake_models.py <sources dir> <out dir> < boxes.txt
<sources dir> holds `kenney/` (Kenney's 3d folder: furniture/, food/) and `polyhaven/` (Poly Haven
models as glTF folders, e.g. the zuujis-cc0/polyhaven-models-furniture mirror on GitHub, 2k).
A .gltf source is packed into one .glb with its .bin and textures inside.
boxes.txt holds the lines printed by `cargo test dump_model_boxes -- --ignored --nocapture`
("BOX name sx sy sz yaw"). Each mapped model gets a new root node that scales it to the box
(in the model's own frame, so a box turned by +-90 degrees swaps x and z) and moves its bottom
centre to the origin, which is what the game expects. Only the JSON chunk changes; meshes stay.
"""
import os
import json, math, struct, sys

# object -> (file, fit[, turn degrees[, pivot z]]): fit "z" scales evenly by the length, "y" by the height; fit "xyz" stretches to the whole box, "xz" keeps the model's proportions in
# height (for objects whose collider is only the low, solid part, like the armchair seat).
MAP = {
    # Realistic (Poly Haven, CC0, 2k PBR textures).
    "chair": ("polyhaven/painted_wooden_chair_02/2k/painted_wooden_chair_02_2k.gltf", "xyz"),
    "kitchen_table": ("polyhaven/WoodenTable_01/2k/WoodenTable_01_2k.gltf", "xyz"),
    "dining_table": ("polyhaven/dining_table/2k/dining_table_2k.gltf", "xyz"),
    "sofa": ("polyhaven/sofa_03/2k/sofa_03_2k.gltf", "xyz"),
    "armchair": ("polyhaven/ArmChair_01/2k/ArmChair_01_2k.gltf", "xz"),
    "coffee_table": ("polyhaven/modern_coffee_table_01/2k/modern_coffee_table_01_2k.gltf", "xyz", 90),
    "tv_stand": ("polyhaven/modern_wooden_cabinet/2k/modern_wooden_cabinet_2k.gltf", "xyz"),
    "bed": ("polyhaven/GothicBed_01/2k/GothicBed_01_2k.gltf", "xz"),
    "nightstand": ("polyhaven/ClassicNightstand_01/2k/ClassicNightstand_01_2k.gltf", "xyz"),
    "dresser": ("polyhaven/GothicCommode_01/2k/GothicCommode_01_2k.gltf", "xyz"),
    "bookshelf": ("polyhaven/wooden_bookshelf_worn/2k/wooden_bookshelf_worn_2k.gltf", "xyz"),
    # Kenney (CC0), where Poly Haven has nothing that fits.
    "fridge": ("kenney/furniture/kitchenFridgeLarge.glb", "xyz"),
    "bin": ("kenney/furniture/trashcan.glb", "xyz"),
    "tv": ("kenney/furniture/televisionModern.glb", "xyz"),
    "item_cheese": ("kenney/food/cheese.glb", "xyz"),
    # More Poly Haven (other categories of the same mirror, linked as ph_<category>) and ambientCG scans
    # (CC0, converted from .obj by tools/blender_obj_to_glb.py).
    "item_cookie": ("ambientcg/3DCookie001.glb", "xz"),
    "trap": ("ph_tools/mousetrap/2k/mousetrap_2k.gltf", "xz"),
    "toy_box": ("ph_containers/treasure_chest/2k/treasure_chest_2k.gltf", "xyz"),
    "plate": ("ph_food/carved_wooden_plate/2k/carved_wooden_plate_2k.gltf", "xz"),
    "bread": ("ambientcg/3DBread001.glb", "y"),
    "apple": ("ph_food/food_apple_01/2k/food_apple_01_2k.gltf", "y"),
    "alarm_clock": ("ph_electronics/alarm_clock_01/2k/alarm_clock_01_2k.gltf", "y"),
    "books": ("ph_office/book_encyclopedia_set_01/2k/book_encyclopedia_set_01_2k.gltf", "xyz"),
    "desk_lamp": ("ph_lighting/desk_lamp_arm_01/2k/desk_lamp_arm_01_2k.gltf", "y"),
    "chess": ("ph_leisure/chess_set/2k/chess_set_2k.gltf", "xz"),
    "pillows": ("ph_decor/throw_pillows_01/2k/throw_pillows_01_2k.gltf", "y"),
    "tea_set": ("ph_food/tea_set_01/2k/tea_set_01_2k.gltf", "xz"),
    "vase": ("ph_decor/ceramic_vase_02/2k/ceramic_vase_02_2k.gltf", "y"),
    "plant_a": ("ph_nature5/potted_plant_01/2k/potted_plant_01_2k.gltf", "y"),
    "plant_b": ("ph_nature5/potted_plant_02/2k/potted_plant_02_2k.gltf", "y"),
    "plant_c": ("ph_nature5/potted_plant_01/2k/potted_plant_01_2k.gltf", "y"),
    "plant_small": ("ph_nature5/potted_plant_04/2k/potted_plant_04_2k.gltf", "y"),
    "fruit_bowl": ("ph_food/wooden_bowl_01/2k/wooden_bowl_01_2k.gltf", "xz"),
    "cutting_board": ("ph_food/wooden_cutting_board/2k/wooden_cutting_board_2k.gltf", "xz"),
    "loaf": ("ambientcg/3DBread003.glb", "y"),
    "jug": ("ph_food/jug_01/2k/jug_01_2k.gltf", "y"),
    "hob_pot": ("ph_food/pot_enamel_01/2k/pot_enamel_01_2k.gltf", "y"),
    "wall_clock": ("ph_decor/wall_clock/2k/wall_clock_2k.gltf", "y"),
    # Milo: Quaternius' platformer character (CC0) made into a mouse on two legs by
    # tools/blender_milo_biped.py (round ears, nose, whiskers, tail), clips Idle/Walk/Run/Jump; turned to
    # face -Z and scaled by its height. (The four-legged Rat version: tools/blender_milo_ultra.py, fit "z", 180, -0.45.)
    "milo": ("blender/milo_biped.glb", "y", 180, 0.0),
}

# Things that are not level objects (mission pickups), with the size they should have in the game.
EXTRA = ["BOX trap 0.12 0.03 0.22 0", "BOX milo 0.09 0.13 0.09 0", "BOX item_cheese 0.11 0.04 0.11 0", "BOX item_cookie 0.09 0.03 0.09 0"]


def read_glb(path):
    b = open(path, "rb").read()
    n = struct.unpack("<I", b[12:16])[0]
    j = json.loads(b[20:20 + n])
    return j, b[20 + n:]


def shrink(data, uri, max_px):
    """Scale an image down so neither side exceeds max_px (small props need no 2k textures)."""
    import io
    from PIL import Image
    im = Image.open(io.BytesIO(data))
    if max(im.size) <= max_px:
        return data
    im.thumbnail((max_px, max_px), Image.LANCZOS)
    out = io.BytesIO()
    if uri.lower().endswith(".png"):
        im.save(out, "PNG", optimize=True)
    else:
        im.convert("RGB").save(out, "JPEG", quality=90)
    return out.getvalue()


def read_gltf(path, max_px=None):
    """A .gltf with external .bin and images, packed into (json, BIN chunk) like read_glb."""
    import os
    base = os.path.dirname(path)
    j = json.load(open(path))
    blob = bytearray()

    def add(data):
        while len(blob) % 8:
            blob.append(0)
        off = len(blob)
        blob.extend(data)
        return off

    offsets = [add(open(os.path.join(base, b["uri"]), "rb").read()) for b in j["buffers"]]
    for v in j.get("bufferViews", []):
        v["byteOffset"] = v.get("byteOffset", 0) + offsets[v["buffer"]]
        v["buffer"] = 0
    for img in j.get("images", []):
        uri = img.pop("uri")
        data = open(os.path.join(base, uri), "rb").read()
        if max_px:
            data = shrink(data, uri, max_px)
        j.setdefault("bufferViews", []).append({"buffer": 0, "byteOffset": add(data), "byteLength": len(data)})
        img["bufferView"] = len(j["bufferViews"]) - 1
        img["mimeType"] = "image/png" if uri.lower().endswith(".png") else "image/jpeg"
    while len(blob) % 4:
        blob.append(0)
    j["buffers"] = [{"byteLength": len(blob)}]
    return j, struct.pack("<I", len(blob)) + b"BIN\0" + bytes(blob)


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
    ident = [[float(r == c) for c in range(4)] for r in range(4)]
    lo, hi = [math.inf] * 3, [-math.inf] * 3

    def visit(i, parent):
        n = j["nodes"][i]
        m = mat_mul(parent, node_matrix(n))
        if "mesh" in n and "skin" in n:
            # A skinned mesh is drawn by its joints, not its node: in bind pose its vertices are where
            # they are written (in scene space), whatever the node's parents say.
            m = ident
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
        file, fit, *opt = MAP[name]
        turn = opt[:1]
        pivot_z = opt[1] if len(opt) > 1 else None
        # Texture size by object size: 2k for furniture, less for things that fit in a hand.
        big = max(sx, sy, sz)
        max_px = None if big >= 0.6 else 1024 if big >= 0.25 else 512
        cartoon = os.environ.get("CARTOON_DIR")  # cartoon versions from tools/blender_cartoon.py, one GLB per name
        if cartoon:
            j, rest = read_glb(f"{cartoon}/{name}.glb")
        else:
            j, rest = read_gltf(f"{src}/{file}", max_px) if file.endswith(".gltf") else read_glb(f"{src}/{file}")
        if turn:  # turn the model about Y first (degrees), e.g. a table modelled along Z
            scene = j["scenes"][j.get("scene", 0)]
            a = math.radians(turn[0]) * 0.5
            j["nodes"].append({"name": "turn", "rotation": [0, math.sin(a), 0, math.cos(a)], "children": scene["nodes"]})
            scene["nodes"] = [len(j["nodes"]) - 1]
        lo, hi = bounds(j)
        size = [hi[k] - lo[k] for k in range(3)]
        k = [sx / size[0], sy / size[1], sz / size[2]]
        if fit == "xz":
            k[1] = (k[0] + k[2]) * 0.5
        if fit == "z":
            k = [k[2]] * 3
        if fit == "y":
            k = [k[1]] * 3
        c = [(lo[0] + hi[0]) * 0.5, lo[1], (lo[2] + hi[2]) * 0.5 if pivot_z is None else pivot_z]
        scene = j["scenes"][j.get("scene", 0)]
        j["nodes"].append({"name": f"fit_{name}", "scale": k, "translation": [-c[i] * k[i] for i in range(3)], "children": scene["nodes"]})
        scene["nodes"] = [len(j["nodes"]) - 1]
        author = {"polyhaven": "Poly Haven (polyhaven.com)", "ph": "Poly Haven (polyhaven.com)", "kenney": "Kenney (kenney.nl)",
                  "ambientcg": "ambientCG (ambientcg.com)", "blender": "Quaternius (quaternius.com), edited"}
        j.setdefault("asset", {})["copyright"] = author[file.split("/")[0].split("_")[0]] + ", CC0"
        write_glb(f"{out}/{name}.glb", j, rest)
        if any(img.get("uri", "").startswith("Textures/") for img in j.get("images", [])):
            import shutil
            os.makedirs(f"{out}/Textures", exist_ok=True)
            shutil.copy(f"{src}/{'/'.join(file.split('/')[:2])}/Textures/colormap.png", f"{out}/Textures/colormap.png")
        print(f"{name:14} <- {file:40} model {size[0]:.2f}x{size[1]:.2f}x{size[2]:.2f}  scale {k[0]:.2f},{k[1]:.2f},{k[2]:.2f}")


main()
