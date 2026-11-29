# Imports the split vehicle models (<name>_parts.glb from split_wheels.py: a body + 4 wheels each) into
# /Game/Vehicles/<Name>/Parts as SM_<Name>_Body and SM_<Name>_Wheel0..3, the paths ALIVehicle::UseModelParts expects.
#   UnrealEditor-Cmd.exe C:\Dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\Dev\NewGame\Tools\VehicleModels\import_vehicle_parts.py" -unattended -nosplash
# The editor must be closed. Check the log for "LIParts OK" (one per vehicle) or "LIParts ERROR".
import os
import re
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
MODELS = ["Tractor", "Pickup", "Bulldozer", "Buggy", "SUV"]
WHEELS = 4

assets = unreal.EditorAssetLibrary
ok = True
for name in MODELS:
    folder = "/Game/Vehicles/%s/Parts" % name
    task = unreal.AssetImportTask()
    task.filename = os.path.join(HERE, name.lower() + "_parts.glb")
    task.destination_path = folder
    task.automated = True
    task.replace_existing = True
    task.save = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    paths = list(task.imported_object_paths)
    unreal.log("LIParts %s imported %s" % (name, paths))

    found = {}
    for path in paths:
        asset = unreal.load_asset(path)
        if not isinstance(asset, unreal.StaticMesh):
            continue
        short = asset.get_name().lower()
        match = re.search(r"wheel_?(\d+)", short)
        part = ("Wheel%d" % int(match.group(1))) if match else ("Body" if "body" in short else None)
        if part:
            found[part] = asset.get_path_name().split(".")[0]

    wanted = ["Body"] + ["Wheel%d" % i for i in range(WHEELS)]
    missing = [part for part in wanted if part not in found]
    if missing:
        ok = False
        unreal.log_error("LIParts ERROR %s: no mesh for %s (got %s)" % (name, missing, found))
        continue
    for part in wanted:
        target = "%s/SM_%s_%s" % (folder, name, part)
        if found[part] != target:
            if assets.does_asset_exist(target):
                assets.delete_asset(target)
            assets.rename_asset(found[part], target)
        mesh = unreal.load_asset(target)
        box = mesh.get_bounding_box()
        unreal.log("LIParts %s -> %s min=%s max=%s" % (part, target, box.min, box.max))
    unreal.log("LIParts OK %s" % name)

assets.save_directory("/Game/Vehicles")
unreal.log("LIParts DONE %s" % ("all OK" if ok else "with errors"))
