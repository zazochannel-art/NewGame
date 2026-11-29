# Imports the vehicle models in this folder into /Game/Vehicles/<Name>. Each .glb was first merged into one mesh
# with flatten_glb.py (python flatten_glb.py original.glb name.glb), so each imports as a single static mesh.
#   UnrealEditor-Cmd.exe C:\Dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\Dev\NewGame\Tools\VehicleModels\import_vehicles.py" -unattended -nosplash
# Sources and licences: Docs/Credits.md. The game fits each model to its vehicle (ALIVehicle::ModelMesh).
import os
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
MODELS = ["Tractor", "Pickup", "Bulldozer", "Buggy", "SUV"]

tasks = []
for name in MODELS:
    task = unreal.AssetImportTask()
    task.filename = os.path.join(HERE, name.lower() + ".glb")
    task.destination_path = "/Game/Vehicles/" + name
    task.destination_name = "SM_" + name
    task.automated = True
    task.replace_existing = True
    task.save = True
    tasks.append(task)

unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
for task in tasks:
    unreal.log("LIImport %s -> %s" % (task.filename, list(task.imported_object_paths)))
    for path in task.imported_object_paths:
        mesh = unreal.load_asset(path)
        if isinstance(mesh, unreal.StaticMesh):
            box = mesh.get_bounding_box()
            unreal.log("LIBounds %s min=%s max=%s" % (path, box.min, box.max))
unreal.EditorAssetLibrary.save_directory("/Game/Vehicles")
