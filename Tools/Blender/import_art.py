# Imports the Blender art packs into Unreal as SM_<Name> meshes, the paths the game looks for:
#   Export/li_nature.glb    (make_nature.py)    -> /Game/Art/Nature     trees, rocks, bushes, grass (ULIVisualAssets)
#   Export/li_buildings.glb (make_buildings.py) -> /Game/Art/Buildings  barn, house, silo, depots, fuel pump (LIAttachArtMesh)
#   Export/li_props.glb     (make_props.py)     -> /Game/Art/Props      crate, barrels, cone, pallet, hay bale (LIPhysicsProp)
#   Export/li_animals.glb  (make_animals.py)   -> /Game/Art/Animals    cow, sheep, hen: body + legs pivoting at the hip (ALIFarmAnimal)
#   Export/li_character.glb (make_character.py) -> /Game/Art/Character cartoon castaway, one piece per mannequin bone (ALICharacter)
#   Export/Textures/*.png   (make_textures.py)  -> /Game/Art/Terrain    ground and water textures (ULIVisualAssets)
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Blender\import_art.py" -unattended -nosplash
# A pack whose .glb is missing is skipped. The editor must be closed. Check the log for "LIArt OK" or "LIArt ERROR".
import os
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
# Bones that carry a piece of the cartoon castaway (make_character.py); ALICharacter::AttachCartoonCharacter uses the same list.
CHARACTER_BONES = ["head", "neck_01", "spine_03", "pelvis"] + [p + s for s in ("_l", "_r")
                                                            for p in ("upperarm", "lowerarm", "hand", "thigh", "calf", "foot")]

PACKS = [
    ("li_nature.glb", "/Game/Art/Nature", ["Tree_Round", "Tree_RoundB", "Tree_Pine", "Tree_Birch", "Rock_Boulder",
                                           "Rock_Flat", "Rock_Tall", "Bush_Round", "Bush_Wide", "Grass_Clump"]),
    ("li_props.glb", "/Game/Art/Props", ["Crate", "Barrel_Blue", "Barrel_Red", "Barrel_Green", "Cone", "Pallet", "HayBale",
                                       "Plank", "Fence_Post", "Fence_Rail"]),
    ("li_buildings.glb", "/Game/Art/Buildings", ["Barn", "House", "Silo", "Depot_Gravel", "Depot_Lumber",
                                                 "Depot_Bricks", "FuelPump"]),
    ("li_animals.glb", "/Game/Art/Animals", ["Cow_Body", "Sheep_Body", "Hen_Body"]
     + ["%s_Leg%d" % (a, i) for a, n in (("Cow", 4), ("Sheep", 4), ("Hen", 2)) for i in range(n)]),
    ("li_character.glb", "/Game/Art/Character", ["Char_" + b for b in CHARACTER_BONES]),
]

assets = unreal.EditorAssetLibrary
ok = True
for file_name, folder, names in PACKS:
    path = os.path.join(HERE, "Export", file_name)
    if not os.path.exists(path):
        unreal.log("LIArt skip %s (not built)" % file_name)
        continue
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = folder + "/Source"
    task.automated = True
    task.replace_existing = True
    task.save = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    found = {}
    for imported in task.imported_object_paths:
        asset = unreal.load_asset(imported)
        if isinstance(asset, unreal.StaticMesh):
            found[asset.get_name().lower()] = asset.get_path_name().split(".")[0]
    unreal.log("LIArt %s: %d meshes" % (file_name, len(found)))

    for name in names:
        # exact name (or SM_ prefix) first, so "Tree_Round" does not take "Tree_RoundB"
        key = next((k for k in sorted(found, key=len) if k in (name.lower(), "sm_" + name.lower())), None)
        if key is None:
            ok = False
            unreal.log_error("LIArt ERROR no mesh for %s (got %s)" % (name, sorted(found)))
            continue
        target = "%s/SM_%s" % (folder, name)
        if found[key] != target:
            if assets.does_asset_exist(target):
                assets.delete_asset(target)
            assets.rename_asset(found[key], target)
        del found[key]
        box = unreal.load_asset(target).get_bounding_box()
        unreal.log("LIArt %s -> %s size=%.0fx%.0fx%.0f cm" % (
            name, target, box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z))
    assets.save_directory(folder)

unreal.log("LIArt %s" % ("OK" if ok else "ERROR (see above)"))

# One shared material for every Blender model: /Game/Art/Materials/M_LI_Toon. The glTF importer gives each colour a
# material instance of its own default material (which also multiplies by vertex colour and renders black on
# instanced grass); those instances are re-parented here, keeping their BaseColorFactor / RoughnessFactor /
# MetallicFactor, and foliage gets a wind sway through World Position Offset (Wind = sway in cm at WindHeight cm).
WIND_CODE = """
float h = saturate(Rel.z / max(WindHeight, 1.0));
h *= h;
float phase = dot(Obj.xy, float2(0.0031, 0.0047));
float sway = sin(T * 1.3 + phase) * 0.7 + sin(T * 2.7 + phase * 1.9) * 0.3;
float flutter = sin(T * 5.5 + dot(Rel, float3(0.05, 0.04, 0.06)) + phase) * 0.18;
return float3(sway + flutter, sway * 0.45 - flutter, 0.0) * Wind * h;
"""
# material name prefix -> (Wind cm, WindHeight cm); first match wins, everything else stays still
WIND = [("M_LI_Bark", 16.0, 750.0), ("M_LI_Leaf", 16.0, 750.0), ("M_LI_Pine", 12.0, 800.0),
        ("M_LI_Bush", 5.0, 140.0), ("M_LI_Grass", 9.0, 70.0)]
TOON = "/Game/Art/Materials/M_LI_Toon"


def build_toon_material():
    mel = unreal.MaterialEditingLibrary
    mat = unreal.load_asset(TOON)
    if mat is None:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_LI_Toon", "/Game/Art/Materials", unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat)

    def param(cls, name, value, y):
        node = mel.create_material_expression(mat, cls, -900, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", value)
        return node

    color = param(unreal.MaterialExpressionVectorParameter, "BaseColorFactor", unreal.LinearColor(1, 1, 1, 1), 0)
    rough = param(unreal.MaterialExpressionScalarParameter, "RoughnessFactor", 0.85, 200)
    metal = param(unreal.MaterialExpressionScalarParameter, "MetallicFactor", 0.0, 300)
    wind = param(unreal.MaterialExpressionScalarParameter, "Wind", 0.0, 500)
    height = param(unreal.MaterialExpressionScalarParameter, "WindHeight", 300.0, 600)
    world = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1200, 700)
    obj = mel.create_material_expression(mat, unreal.MaterialExpressionObjectPositionWS, -1200, 850)
    rel = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -1000, 750)
    time = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1000, 950)
    mel.connect_material_expressions(world, "", rel, "A")
    mel.connect_material_expressions(obj, "", rel, "B")

    custom = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -600, 600)
    custom.set_editor_property("code", WIND_CODE)
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    custom.set_editor_property("description", "LI wind sway")
    inputs = []
    for name in ("Rel", "Obj", "T", "Wind", "WindHeight"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    custom.set_editor_property("inputs", inputs)
    for node, pin in ((rel, "Rel"), (obj, "Obj"), (time, "T"), (wind, "Wind"), (height, "WindHeight")):
        mel.connect_material_expressions(node, "", custom, pin)

    mel.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    mel.connect_material_property(custom, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    for usage in (unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES, unreal.MaterialUsage.MATUSAGE_STATIC_LIGHTING):
        try:
            mel.set_material_usage(mat, usage)
        except Exception:
            pass
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    return mat


def apply_toon_material(toon, folders):
    mel = unreal.MaterialEditingLibrary
    count = 0
    for folder in folders:
        for path in assets.list_assets(folder + "/Source", recursive=True):
            mic = unreal.load_asset(path.split(".")[0])
            if not isinstance(mic, unreal.MaterialInstanceConstant):
                continue
            mel.set_material_instance_parent(mic, toon)
            name = mic.get_name()
            wind, height = next(((w, h) for prefix, w, h in WIND if name.startswith(prefix)), (0.0, 300.0))
            mel.set_material_instance_scalar_parameter_value(mic, "Wind", wind)
            mel.set_material_instance_scalar_parameter_value(mic, "WindHeight", height)
            mel.update_material_instance(mic)
            assets.save_loaded_asset(mic)
            count += 1
    unreal.log("LIArt toon material on %d material instances" % count)


toon_material = build_toon_material()
apply_toon_material(toon_material, [folder for _, folder, _ in PACKS])

# Ground and water textures (make_textures.py) -> /Game/Art/Terrain; *_N are normal maps, T_LI_Macro is linear data.
tex_dir = os.path.join(HERE, "Export", "Textures")
if os.path.isdir(tex_dir):
    tasks = []
    for file_name in sorted(os.listdir(tex_dir)):
        if file_name.endswith(".png"):
            task = unreal.AssetImportTask()
            task.filename = os.path.join(tex_dir, file_name)
            task.destination_path = "/Game/Art/Terrain"
            task.automated = True
            task.replace_existing = True
            task.save = True
            tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for task in tasks:
        name = os.path.splitext(os.path.basename(task.filename))[0]
        texture = unreal.load_asset("/Game/Art/Terrain/" + name)
        if not isinstance(texture, unreal.Texture2D):
            ok = False
            unreal.log_error("LIArt ERROR texture %s did not import" % name)
            continue
        if name.endswith("_N"):
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            texture.set_editor_property("srgb", False)
        elif name == "T_LI_Macro":
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
            texture.set_editor_property("srgb", False)
        assets.save_loaded_asset(texture)
        unreal.log("LIArt texture %s" % name)
    unreal.log("LIArt textures %s" % ("OK" if ok else "ERROR"))
