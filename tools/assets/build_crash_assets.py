"""
build_crash_assets.py

UE 5.9 Editor Python script that imports the 8 procedurally synthesized crash WAVs
from Content/RawAudio/ into /Game/Audio/ as USoundWave assets and builds, compiles,
and saves 7 VFX/glass materials under /Game/Materials/:
  - M_VDS_Spark
  - M_VDS_Smoke
  - M_VDS_SkidMark
  - M_VDS_CrackedGlass
  - M_VDS_FluidPuddle
  - M_VDS_Fire
  - M_VDS_BloodDecal
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW_AUDIO_ROOT = os.path.join(PROJECT_DIR, "Content", "RawAudio")
AUDIO_DEST = "/Game/Audio"
MAT_DEST = "/Game/Materials"

ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MAT_LIB = unreal.MaterialEditingLibrary
EDITOR_LIB = unreal.EditorAssetLibrary

WAV_LIST = [
    ("SFX_Crash_Light", False),
    ("SFX_Crash_Medium", False),
    ("SFX_Crash_Heavy", False),
    ("SFX_Glass_Shatter", False),
    ("SFX_Tyre_Screech", True),
    ("SFX_Metal_Scrape", True),
    ("SFX_Engine_Loop", True),
    ("SFX_Shockwave_Boom", False),
    ("SFX_Tyre_Blowout", False),
    ("SFX_Fire_Loop", True),
]


def ensure_dir(content_path: str):
    if not EDITOR_LIB.does_directory_exist(content_path):
        EDITOR_LIB.make_directory(content_path)


def import_audio(base_name: str, is_loop: bool):
    wav_path = os.path.join(RAW_AUDIO_ROOT, f"{base_name}.wav")
    dest_asset = f"{AUDIO_DEST}/{base_name}"
    if not os.path.isfile(wav_path):
        unreal.log_error(f"[VDS] Missing WAV file: {wav_path}")
        return False

    task = unreal.AssetImportTask()
    task.filename = wav_path
    task.destination_path = AUDIO_DEST
    task.destination_name = base_name
    task.automated = True
    task.replace_existing = True
    task.save = False
    ASSET_TOOLS.import_asset_tasks([task])

    wave = unreal.load_asset(dest_asset)
    if not wave:
        unreal.log_error(f"[VDS] Failed to load imported USoundWave: {dest_asset}")
        return False

    if is_loop:
        try:
            wave.set_editor_property("looping", True)
        except Exception as e:
            unreal.log_warning(f"[VDS] Could not set looping=True on {base_name}: {e}")

    ok = EDITOR_LIB.save_asset(dest_asset, only_if_is_dirty=False)
    unreal.log(f"[VDS] Saved sound {dest_asset} (loop={is_loop}): {ok}")
    return ok


def create_or_reset_material(mat_name: str):
    dest_path = f"{MAT_DEST}/{mat_name}"
    if EDITOR_LIB.does_asset_exist(dest_path):
        mat = unreal.load_asset(dest_path)
        if mat:
            MAT_LIB.delete_all_material_expressions(mat)
            return mat
    factory = unreal.MaterialFactoryNew()
    return ASSET_TOOLS.create_asset(mat_name, MAT_DEST, unreal.Material, factory)


def make_expr(mat, expr_class, x=0, y=0):
    return MAT_LIB.create_material_expression(mat, expr_class, x, y)


def finalize_material(mat, mat_name: str):
    MAT_LIB.layout_material_expressions(mat)
    MAT_LIB.recompile_material(mat)
    dest_path = f"{MAT_DEST}/{mat_name}"
    ok = EDITOR_LIB.save_asset(dest_path, only_if_is_dirty=False)
    unreal.log(f"[VDS] Saved material {dest_path}: {ok}")
    return ok


def build_spark():
    mat_name = "M_VDS_Spark"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("two_sided", True)

    vc = make_expr(mat, unreal.MaterialExpressionVertexColor, -500, -100)
    boost = make_expr(mat, unreal.MaterialExpressionConstant, -500, 80)
    boost.set_editor_property("r", 18.0)

    mul = make_expr(mat, unreal.MaterialExpressionMultiply, -250, -40)
    MAT_LIB.connect_material_expressions(vc, "RGB", mul, "A")
    MAT_LIB.connect_material_expressions(boost, "", mul, "B")

    MAT_LIB.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MAT_LIB.connect_material_property(vc, "A", unreal.MaterialProperty.MP_OPACITY)
    return finalize_material(mat, mat_name)


def build_smoke():
    mat_name = "M_VDS_Smoke"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)

    vc = make_expr(mat, unreal.MaterialExpressionVertexColor, -500, -250)
    MAT_LIB.connect_material_property(vc, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -500, -80)
    rough.set_editor_property("r", 0.95)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # Soft circular radial falloff using 100% standard UE nodes (SM5/SM6/WebGPU safe).
    tc = make_expr(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 120)
    half = make_expr(mat, unreal.MaterialExpressionConstant2Vector, -1100, 260)
    half.set_editor_property("r", 0.5)
    half.set_editor_property("g", 0.5)

    sub = make_expr(mat, unreal.MaterialExpressionSubtract, -900, 140)
    MAT_LIB.connect_material_expressions(tc, "", sub, "A")
    MAT_LIB.connect_material_expressions(half, "", sub, "B")

    dot = make_expr(mat, unreal.MaterialExpressionDotProduct, -740, 140)
    MAT_LIB.connect_material_expressions(sub, "", dot, "A")
    MAT_LIB.connect_material_expressions(sub, "", dot, "B")

    four = make_expr(mat, unreal.MaterialExpressionConstant, -740, 280)
    four.set_editor_property("r", 4.0)
    mul4 = make_expr(mat, unreal.MaterialExpressionMultiply, -580, 140)
    MAT_LIB.connect_material_expressions(dot, "", mul4, "A")
    MAT_LIB.connect_material_expressions(four, "", mul4, "B")

    oneminus = make_expr(mat, unreal.MaterialExpressionOneMinus, -420, 140)
    MAT_LIB.connect_material_expressions(mul4, "", oneminus, "")

    clamp = make_expr(mat, unreal.MaterialExpressionClamp, -280, 140)
    clamp.set_editor_property("min_default", 0.0)
    clamp.set_editor_property("max_default", 1.0)
    MAT_LIB.connect_material_expressions(oneminus, "", clamp, "")

    exp_c = make_expr(mat, unreal.MaterialExpressionConstant, -280, 280)
    exp_c.set_editor_property("r", 1.8)
    power = make_expr(mat, unreal.MaterialExpressionPower, -120, 140)
    MAT_LIB.connect_material_expressions(clamp, "", power, "Base")
    MAT_LIB.connect_material_expressions(exp_c, "", power, "Exp")

    op_mul = make_expr(mat, unreal.MaterialExpressionMultiply, 40, 80)
    MAT_LIB.connect_material_expressions(power, "", op_mul, "A")
    MAT_LIB.connect_material_expressions(vc, "A", op_mul, "B")
    MAT_LIB.connect_material_property(op_mul, "", unreal.MaterialProperty.MP_OPACITY)

    return finalize_material(mat, mat_name)


def build_skid_mark():
    mat_name = "M_VDS_SkidMark"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)

    col = make_expr(mat, unreal.MaterialExpressionConstant3Vector, -400, -140)
    col.set_editor_property("constant", unreal.LinearColor(0.015, 0.015, 0.018, 1.0))
    MAT_LIB.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    vc = make_expr(mat, unreal.MaterialExpressionVertexColor, -400, 40)
    scale = make_expr(mat, unreal.MaterialExpressionConstant, -400, 180)
    scale.set_editor_property("r", 0.72)

    mul = make_expr(mat, unreal.MaterialExpressionMultiply, -180, 80)
    MAT_LIB.connect_material_expressions(vc, "A", mul, "A")
    MAT_LIB.connect_material_expressions(scale, "", mul, "B")
    MAT_LIB.connect_material_property(mul, "", unreal.MaterialProperty.MP_OPACITY)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -180, 220)
    rough.set_editor_property("r", 0.85)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    return finalize_material(mat, mat_name)


def build_cracked_glass():
    """Broken glass you can still see through: nearly clear, with a web of thin pale cracks fixed to the car."""
    mat_name = "M_VDS_CrackedGlass"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)

    col = make_expr(mat, unreal.MaterialExpressionConstant3Vector, -400, -100)
    col.set_editor_property("constant", unreal.LinearColor(0.70, 0.78, 0.82, 1.0))
    MAT_LIB.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -400, 20)
    rough.set_editor_property("r", 0.25)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # Local space, so the cracks stay on the glass while the car moves.
    pos = make_expr(mat, unreal.MaterialExpressionWorldPosition, -1300, 260)
    local = make_expr(mat, unreal.MaterialExpressionTransformPosition, -1100, 260)
    local.set_editor_property("transform_source_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    local.set_editor_property("transform_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    MAT_LIB.connect_material_expressions(pos, "", local, "")
    # Voronoi noise is highest along the borders between cells, which is where the cracks go.
    cells = make_expr(mat, unreal.MaterialExpressionNoise, -900, 260)
    cells.set_editor_property("noise_function", unreal.NoiseFunction.NOISEFUNCTION_VORONOI_ALU)
    cells.set_editor_property("scale", 0.07)
    cells.set_editor_property("quality", 1)
    cells.set_editor_property("levels", 1)
    cells.set_editor_property("turbulence", False)
    cells.set_editor_property("output_min", 0.0)
    cells.set_editor_property("output_max", 1.0)
    MAT_LIB.connect_material_expressions(local, "", cells, "Position")
    lines = make_expr(mat, unreal.MaterialExpressionSmoothStep, -650, 260)
    lines.set_editor_property("const_min", 0.62)
    lines.set_editor_property("const_max", 0.80)
    MAT_LIB.connect_material_expressions(cells, "", lines, "Value")

    clear = make_expr(mat, unreal.MaterialExpressionConstant, -650, 420)
    clear.set_editor_property("r", 0.05)
    crack = make_expr(mat, unreal.MaterialExpressionConstant, -650, 500)
    crack.set_editor_property("r", 0.38)
    opacity = make_expr(mat, unreal.MaterialExpressionLinearInterpolate, -400, 300)
    MAT_LIB.connect_material_expressions(clear, "", opacity, "A")
    MAT_LIB.connect_material_expressions(crack, "", opacity, "B")
    MAT_LIB.connect_material_expressions(lines, "", opacity, "Alpha")
    MAT_LIB.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)

    return finalize_material(mat, mat_name)


def make_radial_mask(mat, exponent: float, x_base=-1100, y_base=120):
    tc = make_expr(mat, unreal.MaterialExpressionTextureCoordinate, x_base, y_base)
    half = make_expr(mat, unreal.MaterialExpressionConstant2Vector, x_base, y_base + 140)
    half.set_editor_property("r", 0.5)
    half.set_editor_property("g", 0.5)

    sub = make_expr(mat, unreal.MaterialExpressionSubtract, x_base + 200, y_base + 20)
    MAT_LIB.connect_material_expressions(tc, "", sub, "A")
    MAT_LIB.connect_material_expressions(half, "", sub, "B")

    dot = make_expr(mat, unreal.MaterialExpressionDotProduct, x_base + 360, y_base + 20)
    MAT_LIB.connect_material_expressions(sub, "", dot, "A")
    MAT_LIB.connect_material_expressions(sub, "", dot, "B")

    four = make_expr(mat, unreal.MaterialExpressionConstant, x_base + 360, y_base + 160)
    four.set_editor_property("r", 4.0)
    mul4 = make_expr(mat, unreal.MaterialExpressionMultiply, x_base + 520, y_base + 20)
    MAT_LIB.connect_material_expressions(dot, "", mul4, "A")
    MAT_LIB.connect_material_expressions(four, "", mul4, "B")

    oneminus = make_expr(mat, unreal.MaterialExpressionOneMinus, x_base + 680, y_base + 20)
    MAT_LIB.connect_material_expressions(mul4, "", oneminus, "")

    clamp = make_expr(mat, unreal.MaterialExpressionClamp, x_base + 820, y_base + 20)
    clamp.set_editor_property("min_default", 0.0)
    clamp.set_editor_property("max_default", 1.0)
    MAT_LIB.connect_material_expressions(oneminus, "", clamp, "")

    exp_c = make_expr(mat, unreal.MaterialExpressionConstant, x_base + 820, y_base + 160)
    exp_c.set_editor_property("r", exponent)
    power = make_expr(mat, unreal.MaterialExpressionPower, x_base + 980, y_base + 20)
    MAT_LIB.connect_material_expressions(clamp, "", power, "Base")
    MAT_LIB.connect_material_expressions(exp_c, "", power, "Exp")
    return power


def build_fluid_puddle():
    mat_name = "M_VDS_FluidPuddle"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)

    vc = make_expr(mat, unreal.MaterialExpressionVertexColor, -500, -240)
    MAT_LIB.connect_material_property(vc, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -500, -100)
    rough.set_editor_property("r", 0.06)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    spec = make_expr(mat, unreal.MaterialExpressionConstant, -500, -20)
    spec.set_editor_property("r", 0.98)
    MAT_LIB.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    metal = make_expr(mat, unreal.MaterialExpressionConstant, -500, 60)
    metal.set_editor_property("r", 0.15)
    MAT_LIB.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)

    mask = make_radial_mask(mat, 1.3, -1100, 140)
    op_mul = make_expr(mat, unreal.MaterialExpressionMultiply, 40, 80)
    MAT_LIB.connect_material_expressions(mask, "", op_mul, "A")
    MAT_LIB.connect_material_expressions(vc, "A", op_mul, "B")
    MAT_LIB.connect_material_property(op_mul, "", unreal.MaterialProperty.MP_OPACITY)

    return finalize_material(mat, mat_name)


def build_fire():
    mat_name = "M_VDS_Fire"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("two_sided", True)

    vc = make_expr(mat, unreal.MaterialExpressionVertexColor, -500, -180)
    boost = make_expr(mat, unreal.MaterialExpressionConstant, -500, -40)
    boost.set_editor_property("r", 14.0)
    em_mul = make_expr(mat, unreal.MaterialExpressionMultiply, -240, -120)
    MAT_LIB.connect_material_expressions(vc, "RGB", em_mul, "A")
    MAT_LIB.connect_material_expressions(boost, "", em_mul, "B")
    MAT_LIB.connect_material_property(em_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mask = make_radial_mask(mat, 1.6, -1100, 120)
    op_mul = make_expr(mat, unreal.MaterialExpressionMultiply, 40, 80)
    MAT_LIB.connect_material_expressions(mask, "", op_mul, "A")
    MAT_LIB.connect_material_expressions(vc, "A", op_mul, "B")
    MAT_LIB.connect_material_property(op_mul, "", unreal.MaterialProperty.MP_OPACITY)

    return finalize_material(mat, mat_name)


def build_blood_decal():
    """Deferred decal for blood on clothing: dark red with a ragged, noise-broken edge."""
    mat_name = "M_VDS_BloodDecal"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)

    col = make_expr(mat, unreal.MaterialExpressionConstant3Vector, -400, -200)
    col.set_editor_property("constant", unreal.LinearColor(0.07, 0.002, 0.002, 1.0))
    MAT_LIB.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -400, -60)
    rough.set_editor_property("r", 0.3)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    mask = make_radial_mask(mat, 0.8, -1100, 120)
    pos = make_expr(mat, unreal.MaterialExpressionWorldPosition, -700, 380)
    noise = make_expr(mat, unreal.MaterialExpressionNoise, -500, 380)
    noise.set_editor_property("scale", 0.18)
    noise.set_editor_property("output_min", 0.2)
    noise.set_editor_property("output_max", 2.2)
    MAT_LIB.connect_material_expressions(pos, "", noise, "Position")

    op_mul = make_expr(mat, unreal.MaterialExpressionMultiply, 40, 160)
    MAT_LIB.connect_material_expressions(mask, "", op_mul, "A")
    MAT_LIB.connect_material_expressions(noise, "", op_mul, "B")
    clamp = make_expr(mat, unreal.MaterialExpressionClamp, 200, 160)
    clamp.set_editor_property("min_default", 0.0)
    clamp.set_editor_property("max_default", 0.95)
    MAT_LIB.connect_material_expressions(op_mul, "", clamp, "")
    MAT_LIB.connect_material_property(clamp, "", unreal.MaterialProperty.MP_OPACITY)

    return finalize_material(mat, mat_name)


def main():
    ensure_dir(AUDIO_DEST)
    ensure_dir(MAT_DEST)

    ok_audio = True
    for name, is_loop in WAV_LIST:
        if not import_audio(name, is_loop):
            ok_audio = False
    if not ok_audio:
        raise RuntimeError("[VDS] One or more audio WAV files failed to import!")

    ok_mats = all([
        build_spark(),
        build_smoke(),
        build_skid_mark(),
        build_cracked_glass(),
        build_fluid_puddle(),
        build_fire(),
        build_blood_decal(),
    ])
    if not ok_mats:
        raise RuntimeError("[VDS] One or more crash VFX materials failed to save!")

    unreal.log("[VDS] Successfully imported 10 crash WAVs and saved 7 VFX materials!")


if __name__ == "__main__":
    main()
