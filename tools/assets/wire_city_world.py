"""
wire_city_world.py

Unreal Engine 5.9 Editor Python script for Pileup Lab Phase 2 world dressing:
  1. Verifies the 10 lightweight CitySampleBuildings BPP_* Packed Level Actor skyscrapers/mid-rises
     and lightweight street furniture StaticMeshes exist & load cleanly (zero heavy 400+ MB buildings).
  2. Verifies lightweight CitySampleCrowd clothed body meshes, Helmet_LOD5 static hair, civilian
     urban animations, AnimStarterPack SK_Mannequin fallback, and CitySampleVehicles fractured glass.
  3. Builds/polishes lightweight DX11+DX12-safe PBR materials under /Game/Materials/:
       - M_VDS_Asphalt  (upgraded with scalar Wetness parameter for Rain roughness/specular response)
       - M_VDS_Sidewalk (crisp architectural urban concrete paving for elevated sidewalks & overpasses)
       - M_VDS_SkinTone (lightweight skin-tone PBR material with SkinColor vector param)
       - M_VDS_LampGlow (warm golden-amber emissive material for streetlamp heads & signage accents)
  4. Creates/updates `/Game/VDSWorld/DA_VDSWorldManifest` (`UVDSWorldManifestDataAsset`) with hard
     UPROPERTY references ONLY to our curated ~80 MB assets so UE's cooker packages them cleanly
     via `+DirectoriesToAlwaysCook=(Path="/Game/VDSWorld")` without pulling in 20+ GB unused Fab trees!
  5. Saves an audit JSON report to Saved/VDSWorldAudit.json.

Run headless via:
  UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/wire_city_world.py" -unattended -nop4 -nosplash -dx11 -AllowCommandletRendering
"""

import json
import os
import sys

import unreal

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "look"))
from surface_nodes import OUTPUT, SAMPLER, by_quality, compile_material, custom, expr, link, number, output, texture, world_noise

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
MAT_DEST = "/Game/Materials"
TEX_DEST = "/Game/Textures"
WORLD_DEST = "/Game/VDSWorld"
MANIFEST_NAME = "DA_VDSWorldManifest"

ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MAT_LIB = unreal.MaterialEditingLibrary
EDITOR_LIB = unreal.EditorAssetLibrary

LIGHTWEIGHT_BPP_BUILDINGS = [
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Tower_CHJ_A01_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Tower_CHJ_B01_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Tower_CHE_B01_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_CHH_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Mid_SFE_C01_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Mid_SFC_Triangle_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Low_SFD_Long_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_SFD_RoundSplitTower_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Ref_Bldg/LevelInstance/BPP_CHF_Ref_A1_N1",
    "/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_NYG_Modern_Square_A01_N1",
]

STREET_PROPS = [
    "/Game/CitySampleBuildings/Building/SF/B/Kit_Prop_SFB/Mesh/SM_BLDG_Prop_Lamp_SFB_A01",
    "/Game/CitySampleBuildings/Building/NY/A/Kit_PROP_NYA/Mesh/SM_PROP_NYA_A_Billboard_02_N1",
    "/Game/CitySampleBuildings/Building/NY/A/Kit_PROP_NYA/Mesh/SM_PROP_NYA_A_BillboardLrg_03_N1",
    "/Game/CitySampleBuildings/Building/NY/A/Kit_PROP_NYA/Mesh/SM_PROP_NYA_A_Sign_01_N1",
]

HAIR_HELMET_STATIC_MESHES = [
    "/Game/CitySampleCrowd/Character/Male/m_001/Hair/Helmets/Hair_S_AfroFade_Helmet_LOD5",
    "/Game/CitySampleCrowd/Character/Female/f_003/Hair/Helmets/Hair_S_LowPonytail_Helmet_LOD5",
    "/Game/CitySampleCrowd/Character/Female/f_005/Hair/Helmets/Hair_M_BobCurly_Helmet_LOD5",
]

CROWD_SKELETAL_MESHES = [
    "/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_body",
    "/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_crewneck",
    "/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_buttonDown",
    "/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_jeansLong",
    "/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_slacks",
    "/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_loafers",
    "/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_body",
    "/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_turtleneck",
    "/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_scoopneck_blazer",
    "/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_jeans",
    "/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_skirt",
    "/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_dressFlats",
    "/Game/AnimStarterPack/UE4_Mannequin/Mesh/SK_Mannequin",
]

CROWD_ANIM_SEQUENCES = [
    "/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_N_Idle",
    "/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_N_Walk_F_VarB",
    "/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_Phone_LookAt_A",
    "/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_Cup_Hold_A",
    "/Game/CitySampleCrowd/Character/Anims/Loco/FTN_Set/FTN_N_Idle_Base",
    "/Game/CitySampleCrowd/Character/Anims/Loco/FTN_Set/FTN_N_Walk_F",
    "/Game/CitySampleCrowd/Character/Anims/Loco/FTN_Set/FTN_CellPhoneIdle_1",
]

EXTRA_MATERIALS = [
    "/Game/CitySampleVehicles/Material/MI/MI_Veh_Glass_Clear_Fractured",
    "/Game/Materials/M_VDS_Asphalt",
    "/Game/Materials/M_VDS_Sidewalk",
    "/Game/Materials/M_VDS_SkinTone",
    "/Game/Materials/M_VDS_BloodDecal",
    "/Game/Materials/M_VDS_LampGlow",
]


def ensure_dir(content_path: str):
    if not EDITOR_LIB.does_directory_exist(content_path):
        EDITOR_LIB.make_directory(content_path)


def create_or_reset_material(mat_name: str, folder: str = MAT_DEST):
    dest_path = f"{folder}/{mat_name}"
    if EDITOR_LIB.does_asset_exist(dest_path):
        mat = unreal.load_asset(dest_path)
        if mat:
            MAT_LIB.delete_all_material_expressions(mat)
            return mat
    factory = unreal.MaterialFactoryNew()
    return ASSET_TOOLS.create_asset(mat_name, folder, unreal.Material, factory)


def make_expr(mat, expr_class, x=0, y=0):
    return MAT_LIB.create_material_expression(mat, expr_class, x, y)


def finalize_material(mat, mat_name: str, folder: str = MAT_DEST):
    MAT_LIB.layout_material_expressions(mat)
    compile_material(mat)
    dest_path = f"{folder}/{mat_name}"
    ok = EDITOR_LIB.save_asset(dest_path, only_if_is_dirty=False)
    unreal.log(f"[VDSWorld] Saved material {dest_path}: {ok}")
    return ok


def build_asphalt_with_wetness(name="M_VDS_Asphalt", folder=MAT_DEST, maps=f"{TEX_DEST}/T_Asphalt",
                               dry=(0.28, 0.29, 0.32), wetted=(0.13, 0.14, 0.16), wear=None, tiles=1.0):
    """The road: worn and patchy when dry, with puddles that mirror what stands over them when wet.

    Wetness runs from 0 to 1. MirrorTexture and MirrorStrength are set by UVDSWorldLook, which draws the scene
    upside down from under the road; at strength 0 puddles are left to the engine's own reflections.
    At Low effects the road has no noise, and so no puddles: it is evenly wet.
    maps is where the four textures' names start, dry and wetted colour them, and wear makes a node that gives how
    much darker (x) and smoother (y) traffic has made each place. tiles repeats the textures more often.
    """
    names = ("BaseColor", "Normal", "Roughness", "AO")
    diff_tex, norm_tex, rough_tex, ao_tex = (unreal.load_asset(f"{maps}_{kind}") for kind in names)
    if not (diff_tex and norm_tex and rough_tex and ao_tex):
        raise RuntimeError(f"[VDSWorld] Missing {maps}_* textures: import them first (tools/assets/look or tools/assets/uk_motorway).")

    P = unreal.MaterialProperty
    mat = create_or_reset_material(name, folder)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    # One-sided: the mirror looks up at the road from below and has to see past it.
    mat.set_editor_property("two_sided", False)

    uv = expr(mat, "TextureCoordinate", -1400, 0, u_tiling=tiles, v_tiling=tiles)
    near_uv = expr(mat, "TextureCoordinate", -1400, 200, u_tiling=5.3, v_tiling=5.3)
    wet = expr(mat, "ScalarParameter", -1400, 400, parameter_name="Wetness", default_value=0.0)
    mirror_strength = expr(mat, "ScalarParameter", -1400, 500, parameter_name="MirrorStrength", default_value=0.0)
    diff = texture(mat, diff_tex, SAMPLER.SAMPLERTYPE_COLOR, uv, -1000, -300)
    norm = texture(mat, norm_tex, SAMPLER.SAMPLERTYPE_NORMAL, uv, -1000, 0)
    flat = expr(mat, "Constant3Vector", -1000, 260, constant=unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
    near_norm = by_quality(mat, (texture(mat, norm_tex, SAMPLER.SAMPLERTYPE_NORMAL, near_uv, -1000, 200), "RGB"), flat, flat, -800, 200)
    rough = texture(mat, rough_tex, SAMPLER.SAMPLERTYPE_MASKS, uv, -1000, 400)
    hollows = (texture(mat, ao_tex, SAMPLER.SAMPLERTYPE_MASKS, uv, -1000, 600), "R")
    occlusion = by_quality(mat, hollows, hollows, number(mat, 1.0, -1000, 700), -800, 600)
    depth = expr(mat, "PixelDepth", -1000, 800)
    # Patches are drawn out along the road, as wear and standing water are.
    patches = world_noise(mat, 420.0, -1000, 1000, stretch=(0.4, 1.0, 1.0))
    grit = world_noise(mat, 55.0, -1000, 1200)

    puddle = custom(mat, "Puddle", OUTPUT.CMOT_FLOAT1, """
float Water = saturate((Wet - 0.3) / 0.5);
float Height = Patches * 0.5 + 0.5 + Grit * 0.06;
return Water * smoothstep(0.84 - 0.26 * Water, 0.90 - 0.26 * Water, Height);""",
                    {"Wet": wet, "Patches": patches, "Grit": grit}, -600, 900)
    worn = {"Worn": wear(mat, patches)} if wear else {}
    base = custom(mat, "Colour", OUTPUT.CMOT_FLOAT3, f"""
float3 Tint = lerp(float3{dry}, float3{wetted}, Wet);
return Map * Tint * (1.0 + 0.16 * Patches + 0.07 * Grit) * (1.0 - 0.35 * Puddle){" * (1.0 - Worn.x)" if wear else ""};""",
                  {"Map": (diff, "RGB"), "Wet": wet, "Patches": patches, "Grit": grit, "Puddle": puddle, **worn}, -300, -300)
    output(base, P.MP_BASE_COLOR)
    surface = custom(mat, "Normal", OUTPUT.CMOT_FLOAT3, """
float Close = saturate(1.0 - Depth / 1500.0);
float3 N = normalize(float3(Map.xy + Near.xy * 0.6 * Close, Map.z));
return normalize(lerp(N, float3(0.0, 0.0, 1.0), Puddle * 0.97));""",
                     {"Map": (norm, "RGB"), "Near": near_norm, "Depth": depth, "Puddle": puddle}, -300, 0)
    output(surface, P.MP_NORMAL)
    roughness = custom(mat, "Roughness", OUTPUT.CMOT_FLOAT1, f"""
float Dry = Map * (1.0 - 0.12 * Patches + 0.05 * Grit){" * (1.0 - Worn.y)" if wear else ""};
return clamp(lerp(lerp(Dry, 0.16, Wet), 0.03, Puddle), 0.03, 1.0);""",
                       {"Map": (rough, "R"), "Wet": wet, "Patches": patches, "Grit": grit, "Puddle": puddle, **worn}, -300, 300)
    output(roughness, P.MP_ROUGHNESS)
    output(custom(mat, "Occlusion", OUTPUT.CMOT_FLOAT1, "return lerp(Map, 1.0, Puddle);",
                  {"Map": occlusion, "Puddle": puddle}, -300, 600), P.MP_AMBIENT_OCCLUSION)
    # Where the mirror supplies the reflection, the engine's own is taken away.
    output(custom(mat, "Specular", OUTPUT.CMOT_FLOAT1, "return lerp(0.48, 0.85, Wet) * (1.0 - Puddle * saturate(Mirror));",
                  {"Wet": wet, "Puddle": puddle, "Mirror": mirror_strength}, -300, 800), P.MP_SPECULAR)

    screen = expr(mat, "ScreenPosition", -1000, 1400)
    mirror_uv = custom(mat, "Mirror place", OUTPUT.CMOT_FLOAT2,
                       "return saturate(float2(Screen.x, 1.0 - Screen.y) + Grit * 0.0015);",
                       {"Screen": (screen, "ViewportUV"), "Grit": grit}, -700, 1400)
    mirror = expr(mat, "TextureSampleParameter2D", -450, 1400, parameter_name="MirrorTexture",
                  texture=unreal.load_asset("/Engine/EngineResources/Black"), sampler_type=SAMPLER.SAMPLERTYPE_COLOR)
    link(mirror_uv, mirror, "UVs")
    # How much water reflects at this angle (Schlick's rule, 2% from straight above).
    output(custom(mat, "Mirror", OUTPUT.CMOT_FLOAT3, """
float Share = 0.02 + 0.98 * pow(1.0 - saturate(Eye.z), 5.0);
return min(Map, 1000.0) * Share * Puddle * Mirror;""",
                  {"Map": (mirror, "RGB"), "Eye": expr(mat, "CameraVectorWS", -700, 1600), "Puddle": puddle,
                   "Mirror": mirror_strength}, -150, 1400), P.MP_EMISSIVE_COLOR)

    return finalize_material(mat, name, folder)


def build_sidewalk_material():
    """Crisp architectural urban concrete paving for elevated sidewalks & overpass decks."""
    diff_tex = unreal.load_asset(f"{TEX_DEST}/T_Concrete_BaseColor")
    norm_tex = unreal.load_asset(f"{TEX_DEST}/T_Concrete_Normal")
    rough_tex = unreal.load_asset(f"{TEX_DEST}/T_Concrete_Roughness")
    if not (diff_tex and norm_tex and rough_tex):
        unreal.log_warning("[VDSWorld] Missing T_Concrete_* textures; skipping M_VDS_Sidewalk.")
        return False

    mat = create_or_reset_material("M_VDS_Sidewalk")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    uv = make_expr(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    uv.set_editor_property("u_tiling", 1.5)
    uv.set_editor_property("v_tiling", 1.5)

    diff = make_expr(mat, unreal.MaterialExpressionTextureSample, -600, -240)
    diff.set_editor_property("texture", diff_tex)
    diff.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    MAT_LIB.connect_material_expressions(uv, "", diff, "UVs")

    tint = make_expr(mat, unreal.MaterialExpressionConstant3Vector, -600, -420)
    tint.set_editor_property("constant", unreal.LinearColor(0.84, 0.83, 0.80, 1.0))
    mul = make_expr(mat, unreal.MaterialExpressionMultiply, -280, -240)
    MAT_LIB.connect_material_expressions(diff, "RGB", mul, "A")
    MAT_LIB.connect_material_expressions(tint, "", mul, "B")
    grime = world_noise(mat, 260.0, -600, 500)
    output(custom(mat, "Grime", OUTPUT.CMOT_FLOAT3, "return Map * (1.0 + 0.16 * Grime);",
                  {"Map": mul, "Grime": grime}, -100, -240), unreal.MaterialProperty.MP_BASE_COLOR)
    ao_tex = unreal.load_asset(f"{TEX_DEST}/T_Concrete_AO")
    if ao_tex:
        hollows = (texture(mat, ao_tex, SAMPLER.SAMPLERTYPE_MASKS, uv, -600, 700), "R")
        output(by_quality(mat, hollows, hollows, number(mat, 1.0, -600, 800), -300, 700), unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    norm = make_expr(mat, unreal.MaterialExpressionTextureSample, -600, 180)
    norm.set_editor_property("texture", norm_tex)
    norm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    MAT_LIB.connect_material_expressions(uv, "", norm, "UVs")
    MAT_LIB.connect_material_property(norm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    rough = make_expr(mat, unreal.MaterialExpressionTextureSample, -600, -20)
    rough.set_editor_property("texture", rough_tex)
    rough.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    MAT_LIB.connect_material_expressions(uv, "", rough, "UVs")
    MAT_LIB.connect_material_property(rough, "R", unreal.MaterialProperty.MP_ROUGHNESS)

    spec = make_expr(mat, unreal.MaterialExpressionConstant, -280, 320)
    spec.set_editor_property("r", 0.35)
    MAT_LIB.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    return finalize_material(mat, "M_VDS_Sidewalk")


def skin_profile():
    path = f"{MAT_DEST}/SP_VDS_Skin"
    profile = unreal.load_asset(path) if EDITOR_LIB.does_asset_exist(path) else None
    if not profile:
        # The engine's own defaults for a new profile are measured human skin.
        profile = ASSET_TOOLS.create_asset("SP_VDS_Skin", MAT_DEST, unreal.SubsurfaceProfile, unreal.SubsurfaceProfileFactory())
    if not profile or not EDITOR_LIB.save_asset(path, only_if_is_dirty=False):
        raise RuntimeError(f"[VDSWorld] Could not make {path}")
    return profile


def build_skin_tone_material():
    """Lightweight matte-satin skin-tone PBR material for LOD-light crowd/driver heads."""
    mat = create_or_reset_material("M_VDS_SkinTone")
    # Light enters skin, scatters and comes out redder nearby.
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SUBSURFACE_PROFILE)
    mat.set_editor_property("subsurface_profile", skin_profile())

    col = make_expr(mat, unreal.MaterialExpressionVectorParameter, -450, -120)
    col.set_editor_property("parameter_name", "SkinColor")
    col.set_editor_property("default_value", unreal.LinearColor(0.58, 0.38, 0.28, 1.0))
    MAT_LIB.connect_material_property(col, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -450, 60)
    rough.set_editor_property("r", 0.56)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    spec = make_expr(mat, unreal.MaterialExpressionConstant, -450, 140)
    spec.set_editor_property("r", 0.36)
    MAT_LIB.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    return finalize_material(mat, "M_VDS_SkinTone")


def build_lamp_glow_material():
    """Warm streetlamp & urban accent emissive material."""
    mat = create_or_reset_material("M_VDS_LampGlow")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    col = make_expr(mat, unreal.MaterialExpressionVectorParameter, -520, -100)
    col.set_editor_property("parameter_name", "GlowColor")
    col.set_editor_property("default_value", unreal.LinearColor(1.0, 0.84, 0.58, 1.0))
    MAT_LIB.connect_material_property(col, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    strength = make_expr(mat, unreal.MaterialExpressionScalarParameter, -520, 80)
    strength.set_editor_property("parameter_name", "GlowStrength")
    strength.set_editor_property("default_value", 6.0)

    mul = make_expr(mat, unreal.MaterialExpressionMultiply, -240, 0)
    MAT_LIB.connect_material_expressions(col, "RGB", mul, "A")
    MAT_LIB.connect_material_expressions(strength, "", mul, "B")
    MAT_LIB.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -240, 160)
    rough.set_editor_property("r", 0.15)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    return finalize_material(mat, "M_VDS_LampGlow")


def build_world_cooking_manifest():
    """Create /Game/VDSWorld/DA_VDSWorldManifest hard-referencing ONLY our curated lightweight assets."""
    ensure_dir(WORLD_DEST)
    manifest_path = f"{WORLD_DEST}/{MANIFEST_NAME}"

    manifest = None
    if EDITOR_LIB.does_asset_exist(manifest_path):
        manifest = unreal.load_asset(manifest_path)

    if not manifest:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.VDSWorldManifestDataAsset)
        manifest = ASSET_TOOLS.create_asset(MANIFEST_NAME, WORLD_DEST, unreal.VDSWorldManifestDataAsset, factory)

    if not manifest:
        raise RuntimeError(f"[VDSWorld] Failed to create {manifest_path} (is VDSWorldManifestDataAsset compiled?)")

    report = {
        "buildings_ok": [],
        "buildings_missing": [],
        "static_meshes_ok": [],
        "static_meshes_missing": [],
        "skeletal_meshes_ok": [],
        "skeletal_meshes_missing": [],
        "anims_ok": [],
        "anims_missing": [],
        "materials_ok": [],
        "materials_missing": [],
        "hair_bounds_z": {},
        "manifest_saved": False,
    }

    bldg_classes = []
    for path in LIGHTWEIGHT_BPP_BUILDINGS:
        asset_name = path.rsplit("/", 1)[-1]
        cls_path = f"{path}.{asset_name}_C"
        cls = unreal.load_class(None, cls_path)
        if not cls and EDITOR_LIB.does_asset_exist(path):
            bp = unreal.load_asset(path)
            if bp and hasattr(bp, "generated_class"):
                cls = bp.generated_class()
        if cls:
            bldg_classes.append(cls)
            report["buildings_ok"].append(path)
        else:
            report["buildings_missing"].append(path)

    static_meshes = []
    for path in STREET_PROPS + HAIR_HELMET_STATIC_MESHES:
        sm = unreal.load_asset(path)
        if sm and isinstance(sm, unreal.StaticMesh):
            static_meshes.append(sm)
            report["static_meshes_ok"].append(path)
            if "Helmet" in path:
                b = sm.get_bounds()
                report["hair_bounds_z"][path.rsplit("/", 1)[-1]] = round(float(b.origin.z), 2)
        else:
            report["static_meshes_missing"].append(path)

    skeletal_meshes = []
    for path in CROWD_SKELETAL_MESHES:
        sk = unreal.load_asset(path)
        if sk and isinstance(sk, unreal.SkeletalMesh):
            skeletal_meshes.append(sk)
            report["skeletal_meshes_ok"].append(path)
        else:
            report["skeletal_meshes_missing"].append(path)

    anims = []
    for path in CROWD_ANIM_SEQUENCES:
        anim = unreal.load_asset(path)
        if anim and isinstance(anim, unreal.AnimSequence):
            anims.append(anim)
            report["anims_ok"].append(path)
        else:
            report["anims_missing"].append(path)

    materials = []
    for path in EXTRA_MATERIALS:
        mat = unreal.load_asset(path)
        if mat and isinstance(mat, unreal.MaterialInterface):
            materials.append(mat)
            report["materials_ok"].append(path)
        else:
            report["materials_missing"].append(path)

    manifest.set_editor_property("building_classes", bldg_classes)
    manifest.set_editor_property("static_meshes", static_meshes)
    manifest.set_editor_property("skeletal_meshes", skeletal_meshes)
    manifest.set_editor_property("anim_sequences", anims)
    manifest.set_editor_property("materials", materials)

    saved = EDITOR_LIB.save_asset(manifest_path, only_if_is_dirty=False)
    report["manifest_saved"] = bool(saved)
    unreal.log(
        f"[VDSWorld] Saved manifest {manifest_path}={saved} "
        f"(Buildings={len(bldg_classes)}/{len(LIGHTWEIGHT_BPP_BUILDINGS)}, "
        f"StaticMeshes={len(static_meshes)}/{len(STREET_PROPS) + len(HAIR_HELMET_STATIC_MESHES)}, "
        f"SkeletalMeshes={len(skeletal_meshes)}/{len(CROWD_SKELETAL_MESHES)}, "
        f"Anims={len(anims)}/{len(CROWD_ANIM_SEQUENCES)}, "
        f"Materials={len(materials)}/{len(EXTRA_MATERIALS)})"
    )
    return report


def main():
    ensure_dir(MAT_DEST)
    mat_results = {
        "M_VDS_Asphalt": build_asphalt_with_wetness(),
        "M_VDS_Sidewalk": build_sidewalk_material(),
        "M_VDS_SkinTone": build_skin_tone_material(),
        "M_VDS_LampGlow": build_lamp_glow_material(),
    }

    report = build_world_cooking_manifest()
    report["materials_built"] = mat_results

    out_path = os.path.join(PROJECT_DIR, "Saved", "VDSWorldAudit.json")
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)

    unreal.log(f"[VDSWorld] Audit JSON written to: {out_path}")
    if report["buildings_missing"] or report["static_meshes_missing"] or report["skeletal_meshes_missing"] or report["anims_missing"] or report["materials_missing"]:
        unreal.log_warning(f"[VDSWorld] Some assets were missing — inspect {out_path}!")


if __name__ == "__main__":
    main()
