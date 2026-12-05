# Imports the Blender art packs into Unreal as SM_<Name> meshes, the paths the game looks for:
#   Export/li_nature.glb    (make_nature.py)    -> /Game/Art/Nature     trees, rocks, bushes, grass (ULIVisualAssets)
#   Export/li_buildings.glb (make_buildings.py) -> /Game/Art/Buildings  barn, house, silo, depots, fuel pump (LIAttachArtMesh)
#   Export/li_props.glb     (make_props.py)     -> /Game/Art/Props      crate, barrels, cone, pallet, hay bale (LIPhysicsProp)
#   Export/Textures/*.png   (make_textures.py)  -> /Game/Art/Terrain    ground and water textures (ULIVisualAssets)
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Blender\import_art.py" -unattended -nosplash
# A pack whose .glb is missing is skipped. The editor must be closed. Check the log for "LIArt OK" or "LIArt ERROR".
import os
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
PACKS = [
    ("li_nature.glb", "/Game/Art/Nature", ["Tree_Round", "Tree_RoundB", "Tree_Pine", "Tree_Birch", "Rock_Boulder",
                                           "Rock_Flat", "Rock_Tall", "Bush_Round", "Bush_Wide", "Grass_Clump"]),
    ("li_props.glb", "/Game/Art/Props", ["Crate", "Barrel_Blue", "Barrel_Red", "Barrel_Green", "Cone", "Pallet", "HayBale"]),
    ("li_buildings.glb", "/Game/Art/Buildings", ["Barn", "House", "Silo", "Depot_Gravel", "Depot_Lumber",
                                                 "Depot_Bricks", "FuelPump"]),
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
