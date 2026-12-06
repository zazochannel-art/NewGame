# Exports the animated mannequin (SKM_Quinn_Simple, skeleton SK_Mannequin) to Tools/Character/Export/mannequin.fbx,
# so make_survivor.py can build the survivor's skinned mesh on exactly the same bones and weights.
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Character\export_mannequin.py" -unattended -nosplash
import os
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "Export")
os.makedirs(OUT, exist_ok=True)
mesh = unreal.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple")
task = unreal.AssetExportTask()
task.object = mesh
task.filename = os.path.join(OUT, "mannequin.fbx")
task.automated = True
task.prompt = False
task.replace_identical = True
task.exporter = unreal.SkeletalMeshExporterFBX()
options = unreal.FbxExportOption()
options.ascii = False
options.export_morph_targets = False
options.level_of_detail = False
options.collision = False
task.options = options
ok = unreal.Exporter.run_asset_export_task(task)
unreal.log("LIMannequin export %s -> %s" % (ok, task.filename))
unreal.SystemLibrary.quit_editor()
