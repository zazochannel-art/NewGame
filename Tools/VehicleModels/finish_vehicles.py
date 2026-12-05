# Realistic finish for the imported vehicles (/Game/Vehicles): one shared master material, M_LI_VehiclePaint, that
# reads each model's own colour (atlas texture x colour factor) and derives the surface from it: saturated colours
# become glossy paint, light greys become bare metal and chrome, dark greys stay rough rubber and plastic.
# A little mud and dust collects on the lower part of every vehicle. Glass and lamps get smooth, reflective surfaces.
# Run headless after import_vehicles.py / import_vehicle_parts.py (editor closed):
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\VehicleModels\finish_vehicles.py" -unattended -nosplash
import unreal

MASTER = "/Game/Vehicles/M_LI_VehiclePaint"
assets = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary

FINISH_CODE = """
float hi = max(C.r, max(C.g, C.b));
float lo = min(C.r, min(C.g, C.b));
float sat = (hi - lo) / max(hi, 0.001);
float paint = saturate((sat - 0.18) * 5.0) * saturate((hi - 0.06) * 8.0);
float chrome = (1.0 - paint) * saturate((hi - 0.5) * 4.0);
float height = (P.z - Lo.z) / max(Hi.z - Lo.z, 1.0);
float grime = Texture2DSample(M, MSampler, (P.xy + P.zz) / 120.0).r;
float dirt = saturate((0.38 - height) * 3.0) * saturate(grime * 1.6 - 0.2) * Dirt;
dirt = max(dirt, saturate(grime * 2.0 - 1.35) * 0.35 * Dirt); /* dust spots higher up */
float3 colour = lerp(C, float3(0.23, 0.18, 0.12), dirt * 0.75);
/* x: base colour factor is applied outside; returns colour, packs the surface into the other outputs */
Rough = lerp(lerp(0.78, 0.22, paint), 0.32, chrome);
Rough = lerp(Rough, 0.92, dirt);
Metal = saturate(paint * 0.25 + chrome * 0.7) * (1.0 - dirt);
return colour;
"""


def build_master():
    mat = unreal.load_asset(MASTER)
    if mat is None:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_LI_VehiclePaint", "/Game/Vehicles", unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat)
    tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1200, 0)
    tex.set_editor_property("parameter_name", "BaseColorTexture")
    tex.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    factor = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1200, 250)
    factor.set_editor_property("parameter_name", "BaseColorFactor")
    factor.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    tint = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -950, 100)
    mel.connect_material_expressions(tex, "RGB", tint, "A")
    mel.connect_material_expressions(factor, "", tint, "B")
    dirt = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -1200, 400)
    dirt.set_editor_property("parameter_name", "Dirt")
    dirt.set_editor_property("default_value", 0.6)
    local = mel.create_material_expression(mat, unreal.MaterialExpressionLocalPosition, -1200, 500)
    bounds = mel.create_material_expression(mat, unreal.MaterialExpressionObjectLocalBounds, -1200, 600)
    macro = mel.create_material_expression(mat, unreal.MaterialExpressionTextureObject, -1200, 750)
    macro.set_editor_property("texture", unreal.load_asset("/Game/Art/Terrain/T_LI_Macro"))

    custom = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -600, 200)
    custom.set_editor_property("code", FINISH_CODE)
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    custom.set_editor_property("description", "LI vehicle finish")
    inputs = []
    for name in ("C", "P", "Lo", "Hi", "M", "Dirt"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    custom.set_editor_property("inputs", inputs)
    outputs = []
    for name in ("Rough", "Metal"):
        out = unreal.CustomOutput()
        out.set_editor_property("output_name", name)
        out.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        outputs.append(out)
    custom.set_editor_property("additional_outputs", outputs)
    mel.connect_material_expressions(tint, "", custom, "C")
    mel.connect_material_expressions(local, "", custom, "P")
    mel.connect_material_expressions(bounds, "Min", custom, "Lo")
    mel.connect_material_expressions(bounds, "Max", custom, "Hi")
    mel.connect_material_expressions(macro, "", custom, "M")
    mel.connect_material_expressions(dirt, "", custom, "Dirt")

    mel.connect_material_property(custom, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(custom, "Rough", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(custom, "Metal", unreal.MaterialProperty.MP_METALLIC)
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    return mat


master = build_master()
count = 0
reg = unreal.AssetRegistryHelpers.get_asset_registry()
for data in reg.get_assets_by_path("/Game/Vehicles", recursive=True):
    mic = data.get_asset()
    if not isinstance(mic, unreal.MaterialInstanceConstant):
        continue
    name = mic.get_name()
    if name in ("Glass", "Headlights", "BrakeLight"):
        # Smooth and reflective; lamps keep their colour.
        mel.set_material_instance_scalar_parameter_value(mic, "RoughnessFactor", 0.04 if name == "Glass" else 0.12)
        mel.set_material_instance_scalar_parameter_value(mic, "MetallicFactor", 0.0 if name == "Glass" else 0.3)
    else:
        mel.set_material_instance_parent(mic, master)
        mel.set_material_instance_scalar_parameter_value(mic, "Dirt", 0.6)
    mel.update_material_instance(mic)
    assets.save_loaded_asset(mic)
    count += 1
unreal.log("LIVehicles finish on %d material instances" % count)
