# Imports the HUD icons from make_icons.py as /Game/Art/UI/T_LI_Icon_* (UI textures: no mips, no streaming).
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Blender\import_icons.py" -unattended -nosplash
import os

import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "Export", "Icons")
DEST = "/Game/Art/UI"

tasks = []
for file_name in sorted(os.listdir(SRC)):
    if file_name.endswith(".png"):
        task = unreal.AssetImportTask()
        task.filename = os.path.join(SRC, file_name)
        task.destination_path = DEST
        task.automated = True
        task.replace_existing = True
        task.save = True
        tasks.append(task)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
for task in tasks:
    name = os.path.splitext(os.path.basename(task.filename))[0]
    tex = unreal.load_asset("%s/%s" % (DEST, name))
    if not isinstance(tex, unreal.Texture2D):
        unreal.log_error("LIIcons ERROR %s did not import" % name)
        continue
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    tex.set_editor_property("never_stream", True)
    tex.set_editor_property("srgb", True)
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    unreal.log("LIIcons OK %s" % name)
