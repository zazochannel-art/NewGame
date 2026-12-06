# Imports Export/survivor.fbx (make_survivor.py) as /Game/Art/Character/SKM_Survivor on the mannequin's skeleton and
# gives it M_Survivor: albedo from the vertex colour, the surface kind from its alpha (skin, cloth, leather, hair, metal,
# eye) setting roughness, metal and fine normal detail.
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Character\import_survivor.py" -unattended -nosplash
import os
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
FBX = os.path.join(HERE, "Export", "survivor.fbx")
DEST = "/Game/Art/Character"
SKELETON = "/Game/Characters/Mannequins/Meshes/SK_Mannequin"
MAT = DEST + "/M_Survivor"
assets = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary

# kind = round(A * 5): 0 skin, 1 cloth, 2 leather, 3 hair, 4 metal, 5 eye
SURFACE_CODE = """
float k = round(A * 5.0);
float skin = k < 0.5;
float cloth = abs(k - 1.0) < 0.5;
float leather = abs(k - 2.0) < 0.5;
float hairk = abs(k - 3.0) < 0.5;
float metal = abs(k - 4.0) < 0.5;
float eye = k > 4.5;
Rough = skin * 0.52 + cloth * 0.88 + leather * 0.58 + hairk * 0.42 + metal * 0.32 + eye * 0.06;
Metal = metal * 0.9;
float strength = skin * 0.12 + cloth * 0.55 + leather * 0.45 + hairk * 0.35 + metal * 0.15;
float3 n = lerp(Nd, Ng, hairk + leather * 0.5) * 2.0 - 1.0;
n.xy *= strength;
return normalize(n);
"""


def build_material():
    mat = unreal.load_asset(MAT)
    if mat is None:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Survivor", DEST, unreal.Material,
                                                                       unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat)
    vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -900, 0)
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1200, 300)
    uv.set_editor_property("u_tiling", 28.0)
    uv.set_editor_property("v_tiling", 28.0)
    nd = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -900, 250)
    nd.set_editor_property("texture", unreal.load_asset("/Game/Art/Terrain/T_LI_Detail_N"))
    nd.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    ng = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -900, 500)
    ng.set_editor_property("texture", unreal.load_asset("/Game/Art/Terrain/T_LI_Grain_N"))
    ng.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_expressions(uv, "", nd, "UVs")
    mel.connect_material_expressions(uv, "", ng, "UVs")
    custom = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -500, 250)
    custom.set_editor_property("code", SURFACE_CODE)
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    custom.set_editor_property("description", "LI survivor surface")
    inputs = []
    for name in ("A", "Nd", "Ng"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    custom.set_editor_property("inputs", inputs)
    outs = []
    for name in ("Rough", "Metal"):
        out = unreal.CustomOutput()
        out.set_editor_property("output_name", name)
        out.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        outs.append(out)
    custom.set_editor_property("additional_outputs", outs)
    mel.connect_material_expressions(vc, "A", custom, "A")
    mel.connect_material_expressions(nd, "RGB", custom, "Nd")
    mel.connect_material_expressions(ng, "RGB", custom, "Ng")
    mel.connect_material_property(vc, "", unreal.MaterialProperty.MP_BASE_COLOR)  # VertexColor: "" is RGB
    mel.connect_material_property(custom, "", unreal.MaterialProperty.MP_NORMAL)
    mel.connect_material_property(custom, "Rough", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(custom, "Metal", unreal.MaterialProperty.MP_METALLIC)
    mat.set_editor_property("used_with_skeletal_mesh", True)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    return mat


def import_mesh():
    opts = unreal.FbxImportUI()
    opts.set_editor_property("import_mesh", True)
    opts.set_editor_property("import_as_skeletal", True)
    opts.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    opts.set_editor_property("skeleton", unreal.load_asset(SKELETON))
    opts.set_editor_property("import_materials", False)
    opts.set_editor_property("import_textures", False)
    opts.set_editor_property("import_animations", False)
    opts.set_editor_property("create_physics_asset", False)
    data = opts.get_editor_property("skeletal_mesh_import_data")
    data.set_editor_property("vertex_color_import_option", unreal.VertexColorImportOption.REPLACE)
    data.set_editor_property("import_morph_targets", False)
    data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", FBX)
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("destination_name", "SKM_Survivor")
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    task.set_editor_property("options", opts)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return unreal.load_asset(DEST + "/SKM_Survivor")


material = build_material()
mesh = import_mesh()
if not isinstance(mesh, unreal.SkeletalMesh):
    unreal.log_error("LISurvivor ERROR mesh did not import")
else:
    slots = mesh.get_editor_property("materials")
    for slot in slots:
        slot.set_editor_property("material_interface", material)
    mesh.set_editor_property("materials", slots)
    assets.save_loaded_asset(mesh)
    unreal.log("LISurvivor OK %d material slot(s), skeleton %s" % (len(slots), mesh.get_editor_property("skeleton").get_name()))
