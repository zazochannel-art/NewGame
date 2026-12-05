# Imports the Blender nature pack (Export/li_nature.glb from make_nature.py) into /Game/Art/Nature as SM_<Name>,
# the paths ULIVisualAssets uses for trees, rocks, bushes and grass.
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Blender\import_nature.py" -unattended -nosplash
# The editor must be closed. Check the log for "LINature OK" or "LINature ERROR".
import os
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
FOLDER = "/Game/Art/Nature"
NAMES = ["Tree_Round", "Tree_RoundB", "Tree_Pine", "Tree_Birch", "Rock_Boulder", "Rock_Flat", "Rock_Tall",
         "Bush_Round", "Bush_Wide", "Grass_Clump"]

assets = unreal.EditorAssetLibrary
task = unreal.AssetImportTask()
task.filename = os.path.join(HERE, "Export", "li_nature.glb")
task.destination_path = FOLDER + "/Source"
task.automated = True
task.replace_existing = True
task.save = True
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
paths = list(task.imported_object_paths)
unreal.log("LINature imported %d objects" % len(paths))

found = {}
for path in paths:
    asset = unreal.load_asset(path)
    if isinstance(asset, unreal.StaticMesh):
        found[asset.get_name().lower()] = asset.get_path_name().split(".")[0]

ok = True
for name in NAMES:
    # longest match first, so "tree_round" does not take "tree_roundb"
    key = next((k for k in sorted(found, key=len, reverse=True) if k.endswith(name.lower()) or k == "sm_" + name.lower()), None)
    if key is None:
        ok = False
        unreal.log_error("LINature ERROR no mesh for %s (got %s)" % (name, sorted(found)))
        continue
    target = "%s/SM_%s" % (FOLDER, name)
    if found[key] != target:
        if assets.does_asset_exist(target):
            assets.delete_asset(target)
        assets.rename_asset(found[key], target)
    del found[key]
    mesh = unreal.load_asset(target)
    box = mesh.get_bounding_box()
    unreal.log("LINature %s -> %s min=%s max=%s" % (name, target, box.min, box.max))

assets.save_directory(FOLDER)
unreal.log("LINature %s" % ("OK" if ok else "ERROR (see above)"))
