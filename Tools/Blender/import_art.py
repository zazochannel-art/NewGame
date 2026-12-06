# Imports the Blender art packs into Unreal as SM_<Name> meshes, the paths the game looks for:
#   Export/li_nature.glb    (make_nature.py)    -> /Game/Art/Nature     trees, rocks, bushes, grass (ULIVisualAssets)
#   Export/li_buildings.glb (make_buildings.py) -> /Game/Art/Buildings  barn, house, silo, depots, fuel pump (LIAttachArtMesh)
#   Export/li_props.glb     (make_props.py)     -> /Game/Art/Props      crate, barrels, cone, pallet, hay bale (LIPhysicsProp)
#   Export/li_animals.glb  (make_animals.py)   -> /Game/Art/Animals    cow, sheep, hen: body + legs pivoting at the hip (ALIFarmAnimal)
#   Export/li_character.glb (make_character.py) -> /Game/Art/Character cartoon castaway, one piece per mannequin bone (ALICharacter)
#   Export/Textures/*.png   (make_textures.py)  -> /Game/Art/Terrain    ground and water textures (ULIVisualAssets)
#   UnrealEditor-Cmd.exe C:\dev\NewGame\LostIsland.uproject -run=pythonscript -script="C:\dev\NewGame\Tools\Blender\import_art.py" -unattended -nosplash
# A pack whose .glb is missing is skipped. The editor must be closed. Check the log for "LIArt OK" or "LIArt ERROR".
import os
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
# Bones that carry a piece of the cartoon castaway (make_character.py); ALICharacter::AttachCartoonCharacter uses the same list.
CHARACTER_BONES = ["head", "neck_01", "spine_03", "pelvis"] + [p + s for s in ("_l", "_r")
                                                            for p in ("upperarm", "lowerarm", "hand", "thigh", "calf", "foot")]

PACKS = [
    ("li_nature.glb", "/Game/Art/Nature", ["Tree_Round", "Tree_RoundB", "Tree_Pine", "Tree_Birch", "Rock_Boulder",
                                           "Rock_Flat", "Rock_Tall", "Bush_Round", "Bush_Wide", "Grass_Clump",
                                           "Flower_White", "Flower_Yellow", "Flower_Pink", "Pebble"]),
    ("li_props.glb", "/Game/Art/Props", ["Crate", "Barrel_Blue", "Barrel_Red", "Barrel_Green", "Cone", "Pallet", "HayBale",
                                       "Plank", "Fence_Post", "Fence_Rail"]),
    ("li_buildings.glb", "/Game/Art/Buildings", ["Barn", "House", "Silo", "Depot_Gravel", "Depot_Lumber",
                                                 "Depot_Bricks", "FuelPump"]),
    ("li_animals.glb", "/Game/Art/Animals", ["Cow_Body", "Sheep_Body", "Hen_Body"]
     + ["%s_Leg%d" % (a, i) for a, n in (("Cow", 4), ("Sheep", 4), ("Hen", 2)) for i in range(n)]),
    ("li_character.glb", "/Game/Art/Character", ["Char_" + b for b in CHARACTER_BONES]),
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

# One shared material for every Blender model: /Game/Art/Materials/M_LI_Toon. The glTF importer gives each colour a
# material instance of its own default material (which also multiplies by vertex colour and renders black on
# instanced grass); those instances are re-parented here, keeping their BaseColorFactor / RoughnessFactor /
# MetallicFactor, and foliage gets a wind sway through World Position Offset (Wind = sway in cm at WindHeight cm).
WIND_CODE = """
float h = saturate(Rel.z / max(WindHeight, 1.0));
h *= h;
float phase = dot(Obj.xy, float2(0.0031, 0.0047));
float sway = sin(T * 1.3 + phase) * 0.7 + sin(T * 2.7 + phase * 1.9) * 0.3;
float flutter = sin(T * 5.5 + dot(Rel, float3(0.05, 0.04, 0.06)) + phase) * 0.18;
return float3(sway + flutter, sway * 0.45 - flutter, 0.0) * Wind * h;
"""
# material name prefix -> (Wind cm, WindHeight cm); first match wins, everything else stays still
WIND = [("M_LI_Bark", 16.0, 750.0), ("M_LI_Leaf", 16.0, 750.0), ("M_LI_Pine", 12.0, 800.0),
        ("M_LI_Bush", 5.0, 140.0), ("M_LI_Grass", 9.0, 70.0), ("M_LI_Petal", 4.0, 25.0),
        ("M_LI_FlowerHeart", 4.0, 25.0)]
TOON = "/Game/Art/Materials/M_LI_Toon"

# Realistic surfaces: every model gets small-scale relief (a detail normal map, or wood grain) and a soft colour and
# roughness variation, both projected in the model's own space (so nothing swims on moving animals and vehicles).
# Tuned per material by name below; the material keeps its name M_LI_Toon so every existing reference stays valid.
SURFACE_NORMAL_CODE = """
float3 n = normalize(N);
float3 w = pow(abs(n), 4.0);
w /= (w.x + w.y + w.z + 1e-4);
float3 p = P / max(Scale, 1.0);
float2 ux = float2(p.y, p.z), uy = float2(p.x, p.z), uz = float2(p.y, p.x);
float2 a = lerp(Texture2DSample(D, DSampler, ux).xy, Texture2DSample(G, GSampler, ux * float2(1.0, 0.2)).xy, Grain) * 2.0 - 1.0;
float2 b = lerp(Texture2DSample(D, DSampler, uy).xy, Texture2DSample(G, GSampler, uy * float2(1.0, 0.2)).xy, Grain) * 2.0 - 1.0;
float2 c = lerp(Texture2DSample(D, DSampler, uz).xy, Texture2DSample(G, GSampler, uz * float2(1.0, 0.2)).xy, Grain) * 2.0 - 1.0;
float3 nx = float3(n.x, n.y + a.x * Bump, n.z + a.y * Bump);
float3 ny = float3(n.x + b.x * Bump, n.y, n.z + b.y * Bump);
float3 nz = float3(n.x + c.y * Bump, n.y + c.x * Bump, n.z);
return normalize(nx * w.x + ny * w.y + nz * w.z);
"""
SURFACE_COLOR_CODE = """
C *= lerp(float3(1.0, 1.0, 1.0), V.rgb, U);  /* painted patches (vertex colour), only where UseVertexColor is on */
float big = Texture2DSample(M, MSampler, (P.xy + P.zz * 0.7) / 350.0).r;
float fine = Texture2DSample(M, MSampler, (P.yz + P.xx * 0.7) / 30.0).r;
float v = (big - 0.5) * 0.8 + (fine - 0.5) * 0.45;
C *= saturate(1.0 + v * Var * 1.6);
/* wear: grime and splashed dirt rising from the ground, and light streaks of scuffs and scratches */
float g = Texture2DSample(M, MSampler, P.xy / 90.0 + P.zz / 140.0).r;
float grime = Wear * (1.0 - saturate(P.z / 70.0)) * (0.5 + 0.9 * g);
C = lerp(C, C * float3(0.52, 0.47, 0.40), saturate(grime));
float s = Texture2DSample(M, MSampler, float2(P.x + P.y, P.z * 9.0) / 45.0).r;
C *= 1.0 + Wear * saturate((s - 0.74) * 7.0) * 0.35;
return C;
"""
SURFACE_ROUGH_CODE = """
float fine = Texture2DSample(M, MSampler, (P.xz + P.yy * 0.7) / 25.0).r;
float grime = Wear * (1.0 - saturate(P.z / 70.0));
return saturate(R + (fine - 0.5) * Var * 0.5 + grime * 0.25);
"""
# material name prefix -> Wear 0..1 (grime from the ground up, scuffs); everything else stays clean (animals, people)
WEAR = [("M_LI_Glass", 0.0), ("M_LI_Display", 0.0), ("M_LI_Roof", 0.25), ("M_LI_SiloRoof", 0.3),
        ("M_LI_Metal", 0.7), ("M_LI_Drum", 0.75), ("M_LI_Pump", 0.6), ("M_LI_Barrel", 0.75), ("M_LI_Cone", 0.5),
        ("M_LI_Brick", 0.5), ("M_LI_Concrete", 0.6), ("M_LI_Plaster", 0.55), ("M_LI_Stone", 0.45),
        ("M_LI_Hay", 0.3), ("M_LI_Bale", 0.3)] + [
    (p, 0.6) for p in ("M_LI_Wood", "M_LI_Board", "M_LI_Crate", "M_LI_Pallet", "M_LI_Fence", "M_LI_Post",
                       "M_LI_Shutter", "M_LI_Trim", "M_LI_Barn", "M_LI_Plank", "M_LI_Stripe", "M_LI_Dark")]
# material name prefix -> (Bump, Scale cm per texture tile, Grain 0..1, Var colour variation); first match wins
SURFACE = [
    ("M_LI_Wool", 1.6, 9.0, 0.0, 0.3), ("M_LI_Hair", 0.8, 5.0, 1.0, 0.25),
    ("M_LI_Cow", 0.45, 6.0, 0.7, 0.2), ("M_LI_SheepFace", 0.45, 6.0, 0.7, 0.2), ("M_LI_Hen", 0.6, 5.0, 0.8, 0.2),
    ("M_LI_Skin", 0.04, 20.0, 0.0, 0.06), ("M_LI_Cheek", 0.04, 20.0, 0.0, 0.0), ("M_LI_CharEye", 0.0, 20.0, 0.0, 0.0),
    ("M_LI_Eye", 0.0, 20.0, 0.0, 0.0), ("M_LI_Mouth", 0.0, 20.0, 0.0, 0.0), ("M_LI_Pink", 0.1, 10.0, 0.0, 0.1),
    ("M_LI_Glass", 0.0, 50.0, 0.0, 0.0), ("M_LI_Display", 0.0, 50.0, 0.0, 0.0),
    ("M_LI_Brick", 1.0, 45.0, 0.0, 0.35), ("M_LI_Concrete", 0.9, 60.0, 0.0, 0.35), ("M_LI_Plaster", 0.6, 50.0, 0.0, 0.25),
    ("M_LI_Stone", 1.1, 50.0, 0.0, 0.35), ("M_LI_Rock", 1.2, 70.0, 0.0, 0.4), ("M_LI_Gravel", 1.4, 20.0, 0.0, 0.4),
    ("M_LI_Roof", 0.7, 35.0, 0.6, 0.3), ("M_LI_SiloRoof", 0.3, 40.0, 0.2, 0.2),
    ("M_LI_Metal", 0.25, 30.0, 0.4, 0.2), ("M_LI_Drum", 0.25, 30.0, 0.0, 0.2), ("M_LI_Pump", 0.15, 30.0, 0.0, 0.12),
    ("M_LI_Hay", 1.0, 20.0, 1.0, 0.35), ("M_LI_Straw", 1.0, 20.0, 1.0, 0.35), ("M_LI_Bale", 0.6, 15.0, 0.0, 0.2),
    ("M_LI_Leaf", 0.5, 30.0, 0.0, 0.4), ("M_LI_BLeaf", 0.5, 30.0, 0.0, 0.4), ("M_LI_Pine", 0.5, 25.0, 0.6, 0.4),
    ("M_LI_Bush", 0.5, 30.0, 0.0, 0.4), ("M_LI_Grass", 0.2, 30.0, 1.0, 0.45), ("M_LI_Moss", 0.8, 20.0, 0.0, 0.4),
    ("M_LI_Bark", 1.3, 40.0, 1.0, 0.35), ("M_LI_Flower", 0.1, 20.0, 0.0, 0.2), ("M_LI_Petal", 0.1, 20.0, 0.0, 0.2),
    ("M_LI_Shirt", 0.5, 6.0, 0.0, 0.15), ("M_LI_Shorts", 0.5, 6.0, 0.0, 0.15), ("M_LI_Rope", 1.0, 6.0, 1.0, 0.2),
    ("M_LI_Shoe", 0.4, 10.0, 0.0, 0.15), ("M_LI_Sole", 0.3, 10.0, 0.0, 0.1),
    # every kind of wood: boards, crates, pallets, fences, posts, shutters, trim and barn walls
] + [(p, 0.9, 70.0, 1.0, 0.3) for p in ("M_LI_Wood", "M_LI_Board", "M_LI_Crate", "M_LI_Pallet", "M_LI_Fence", "M_LI_Post",
                                      "M_LI_Shutter", "M_LI_Trim", "M_LI_Barn", "M_LI_Plank")] + [
]
SURFACE_DEFAULT = (0.45, 40.0, 0.0, 0.2)
# materials whose models carry painted vertex colours (the cow's patches)
VERTEX_COLOR = ("M_LI_CowWhite",)
# material name prefix -> (Roughness, Metallic) replacing the imported values (realistic glass, metal and paint)
FINISH = [("M_LI_Glass", 0.06, 0.0), ("M_LI_Display", 0.15, 0.0), ("M_LI_MetalDark", 0.5, 0.75), ("M_LI_Metal", 0.42, 0.8),
          ("M_LI_Drum", 0.38, 0.3), ("M_LI_PumpRed", 0.32, 0.2), ("M_LI_CharEye", 0.12, 0.0), ("M_LI_Eye", 0.15, 0.0),
          ("M_LI_SiloRoof", 0.45, 0.6), ("M_LI_Leaf", 0.6, 0.0), ("M_LI_Skin", 0.55, 0.0)]


def build_toon_material():
    mel = unreal.MaterialEditingLibrary
    mat = unreal.load_asset(TOON)
    if mat is None:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_LI_Toon", "/Game/Art/Materials", unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat)

    def param(cls, name, value, y):
        node = mel.create_material_expression(mat, cls, -900, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", value)
        return node

    color = param(unreal.MaterialExpressionVectorParameter, "BaseColorFactor", unreal.LinearColor(1, 1, 1, 1), 0)
    rough = param(unreal.MaterialExpressionScalarParameter, "RoughnessFactor", 0.85, 200)
    metal = param(unreal.MaterialExpressionScalarParameter, "MetallicFactor", 0.0, 300)
    wind = param(unreal.MaterialExpressionScalarParameter, "Wind", 0.0, 500)
    height = param(unreal.MaterialExpressionScalarParameter, "WindHeight", 300.0, 600)
    world = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1200, 700)
    obj = mel.create_material_expression(mat, unreal.MaterialExpressionObjectPositionWS, -1200, 850)
    rel = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -1000, 750)
    time = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1000, 950)
    mel.connect_material_expressions(world, "", rel, "A")
    mel.connect_material_expressions(obj, "", rel, "B")

    custom = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -600, 600)
    custom.set_editor_property("code", WIND_CODE)
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    custom.set_editor_property("description", "LI wind sway")
    inputs = []
    for name in ("Rel", "Obj", "T", "Wind", "WindHeight"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    custom.set_editor_property("inputs", inputs)
    for node, pin in ((rel, "Rel"), (obj, "Obj"), (time, "T"), (wind, "Wind"), (height, "WindHeight")):
        mel.connect_material_expressions(node, "", custom, pin)

    # Realistic surface: relief and colour variation in the model's local space (see SURFACE_*_CODE).
    detail_tex = unreal.load_asset("/Game/Art/Terrain/T_LI_Detail_N")
    grain_tex = unreal.load_asset("/Game/Art/Terrain/T_LI_Grain_N")
    macro_tex = unreal.load_asset("/Game/Art/Terrain/T_LI_Macro")
    if detail_tex and grain_tex and macro_tex:
        bump = param(unreal.MaterialExpressionScalarParameter, "Bump", 0.45, 1100)
        scale = param(unreal.MaterialExpressionScalarParameter, "BumpScale", 40.0, 1200)
        grain = param(unreal.MaterialExpressionScalarParameter, "Grain", 0.0, 1300)
        var = param(unreal.MaterialExpressionScalarParameter, "Variation", 0.2, 1400)
        use_vc = param(unreal.MaterialExpressionScalarParameter, "UseVertexColor", 0.0, 1500)
        wear = param(unreal.MaterialExpressionScalarParameter, "Wear", 0.0, 1550)
        vcolor = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1200, -200)
        local = mel.create_material_expression(mat, unreal.MaterialExpressionLocalPosition, -1200, 1100)
        vnormal = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1400, 1250)
        to_local = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -1200, 1250)
        to_local.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        to_local.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
        mel.connect_material_expressions(vnormal, "", to_local, "")

        def tex_object(texture, y):
            node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureObject, -1200, y)
            node.set_editor_property("texture", texture)
            return node

        def custom_node(code, output, description, pins, y):
            node = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -600, y)
            node.set_editor_property("code", code)
            node.set_editor_property("output_type", output)
            node.set_editor_property("description", description)
            items = []
            for name, _ in pins:
                item = unreal.CustomInput()
                item.set_editor_property("input_name", name)
                items.append(item)
            node.set_editor_property("inputs", items)
            for name, source in pins:
                mel.connect_material_expressions(source, "", node, name)
            return node

        d_obj, g_obj, m_obj = tex_object(detail_tex, 1450), tex_object(grain_tex, 1600), tex_object(macro_tex, 1750)
        surface_normal = custom_node(SURFACE_NORMAL_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "LI surface relief",
                                     [("P", local), ("N", to_local), ("D", d_obj), ("G", g_obj), ("Scale", scale),
                                      ("Bump", bump), ("Grain", grain)], 1100)
        to_world = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, -300, 1100)
        to_world.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
        to_world.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        mel.connect_material_expressions(surface_normal, "", to_world, "")
        surface_color = custom_node(SURFACE_COLOR_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "LI colour variation",
                                    [("P", local), ("C", color), ("M", m_obj), ("Var", var), ("V", vcolor), ("U", use_vc), ("Wear", wear)], 0)
        surface_rough = custom_node(SURFACE_ROUGH_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "LI roughness variation",
                                    [("P", local), ("R", rough), ("M", m_obj), ("Var", var), ("Wear", wear)], 200)
        mat.set_editor_property("tangent_space_normal", False)
        mel.connect_material_property(surface_color, "", unreal.MaterialProperty.MP_BASE_COLOR)
        mel.connect_material_property(surface_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.connect_material_property(to_world, "", unreal.MaterialProperty.MP_NORMAL)
    else:
        unreal.log_warning("LIArt surface textures missing: plain colours (run import_art.py again)")
        mat.set_editor_property("tangent_space_normal", True)
        mel.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
        mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    mel.connect_material_property(custom, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    for usage in (unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES, unreal.MaterialUsage.MATUSAGE_STATIC_LIGHTING):
        try:
            mel.set_material_usage(mat, usage)
        except Exception:
            pass
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat)
    return mat


def apply_toon_material(toon, folders):
    mel = unreal.MaterialEditingLibrary
    count = 0
    for folder in folders:
        for path in assets.list_assets(folder + "/Source", recursive=True):
            mic = unreal.load_asset(path.split(".")[0])
            if not isinstance(mic, unreal.MaterialInstanceConstant):
                continue
            mel.set_material_instance_parent(mic, toon)
            name = mic.get_name()
            wind, height = next(((w, h) for prefix, w, h in WIND if name.startswith(prefix)), (0.0, 300.0))
            mel.set_material_instance_scalar_parameter_value(mic, "Wind", wind)
            mel.set_material_instance_scalar_parameter_value(mic, "WindHeight", height)
            bump, scale, grain, var = next((s[1:] for s in SURFACE if name.startswith(s[0])), SURFACE_DEFAULT)
            for key, value in (("Bump", bump), ("BumpScale", scale), ("Grain", grain), ("Variation", var)):
                mel.set_material_instance_scalar_parameter_value(mic, key, value)
            mel.set_material_instance_scalar_parameter_value(mic, "UseVertexColor", 1.0 if name in VERTEX_COLOR else 0.0)
            mel.set_material_instance_scalar_parameter_value(mic, "Wear", next((w for p, w in WEAR if name.startswith(p)), 0.0))
            finish = next((f[1:] for f in FINISH if name.startswith(f[0])), None)
            if finish:
                mel.set_material_instance_scalar_parameter_value(mic, "RoughnessFactor", finish[0])
                mel.set_material_instance_scalar_parameter_value(mic, "MetallicFactor", finish[1])
            mel.update_material_instance(mic)
            assets.save_loaded_asset(mic)
            count += 1
    unreal.log("LIArt toon material on %d material instances" % count)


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

# After the textures: the shared material samples T_LI_Detail_N, T_LI_Grain_N and T_LI_Macro.
toon_material = build_toon_material()
apply_toon_material(toon_material, [folder for _, folder, _ in PACKS])
