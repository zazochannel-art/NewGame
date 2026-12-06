# Writes the reference pose of the character's animated mannequin (ULIVisualAssets::CharacterMesh) to
# Tools/Blender/skeleton.json: every bone's mesh-space location (cm) and rotation (quaternion x, y, z, w) and its parent.
# make_character.py builds the cartoon body parts around these joints. Run headless (editor closed):
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Blender\dump_skeleton.py" -unattended -nosplash
import json
import os
import unreal

MESH = "/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple"
mesh = unreal.load_asset(MESH)
skeleton = mesh.get_editor_property("skeleton")
pose = unreal.AnimPoseExtensions.get_reference_pose(skeleton)
bones = {}
for name in unreal.AnimPoseExtensions.get_bone_names(pose):
    t = unreal.AnimPoseExtensions.get_ref_bone_pose(pose, name, unreal.AnimPoseSpaces.WORLD)
    loc, rot = t.translation, t.rotation
    parent = unreal.AnimPoseExtensions.get_parent_bone_name(pose, name) if hasattr(unreal.AnimPoseExtensions, "get_parent_bone_name") else ""
    bones[str(name)] = {"loc": [loc.x, loc.y, loc.z], "rot": [rot.x, rot.y, rot.z, rot.w], "parent": str(parent)}
path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "skeleton.json")
with open(path, "w") as f:
    json.dump({"mesh": MESH, "bones": bones}, f, indent=1)
unreal.log("LISkeleton %d bones -> %s" % (len(bones), path))
