# Imports the synthesised sounds (Tools/Audio/Export/*.wav, from make_sounds.py) as /Game/Audio/SW_<name>.
# Files ending in "_loop" are set to loop. The editor must be closed:
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Audio\import_sounds.py" -unattended -nosplash
# Check the log for "LISound OK".
import os
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
FOLDER = "/Game/Audio"
assets = unreal.EditorAssetLibrary
export = os.path.join(HERE, "Export")
names = sorted(f[:-4] for f in os.listdir(export) if f.endswith(".wav")) if os.path.isdir(export) else []

tasks = []
for name in names:
    task = unreal.AssetImportTask()
    task.filename = os.path.join(export, name + ".wav")
    task.destination_path = FOLDER
    task.destination_name = "SW_" + name
    task.automated = True
    task.replace_existing = True
    task.save = True
    tasks.append(task)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

ok = bool(names)
for name in names:
    path = "%s/SW_%s" % (FOLDER, name)
    sound = unreal.load_asset(path)
    if not isinstance(sound, unreal.SoundWave):
        ok = False
        unreal.log_error("LISound ERROR %s did not import" % name)
        continue
    sound.set_editor_property("looping", name.endswith("_loop"))
    assets.save_loaded_asset(sound)
    unreal.log("LISound %s -> %s %.2f s%s" % (name, path, sound.get_editor_property("duration"),
                                              " (loop)" if name.endswith("_loop") else ""))
unreal.log("LISound %s" % ("OK" if ok else "ERROR (see above)"))
