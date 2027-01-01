"""
build_pbr_materials.py

Unreal Engine 5.9 Editor Python script that imports 4K CC0 Poly Haven PBR textures
from Content/RawTextures/ into /Game/Textures/ and builds + compiles + saves 10 real
PBR materials under /Game/Materials/.

Run headless via:
  UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/build_pbr_materials.py" -unattended -nop4 -nosplash -dx11 -AllowCommandletRendering

Add "car-paint" after the script's path, inside the quotes, to rebuild only the car paint. That needs no raw textures.
"""

import os
import sys
import unreal

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "look"))
from surface_nodes import OUTPUT, SAMPLER, compile_material, custom, expr, link, output, texture, world_noise

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
RAW_TEX_ROOT = os.path.join(PROJECT_DIR, "Content", "RawTextures")
TEX_DEST = "/Game/Textures"
MAT_DEST = "/Game/Materials"

ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MAT_LIB = unreal.MaterialEditingLibrary
EDITOR_LIB = unreal.EditorAssetLibrary


def ensure_dir(content_path: str):
    if not EDITOR_LIB.does_directory_exist(content_path):
        EDITOR_LIB.make_directory(content_path)


def import_texture(disk_path: str, asset_name: str, is_normal: bool = False, is_linear: bool = False):
    dest_asset = f"{TEX_DEST}/{asset_name}"
    if EDITOR_LIB.does_asset_exist(dest_asset):
        tex = unreal.load_asset(dest_asset)
        if tex:
            apply_texture_settings(tex, is_normal, is_linear)
            EDITOR_LIB.save_asset(dest_asset, only_if_is_dirty=False)
            unreal.log(f"[VDS] Reused texture: {dest_asset}")
            return tex

    if not os.path.isfile(disk_path):
        unreal.log_error(f"[VDS] Missing texture file on disk: {disk_path}")
        return None

    task = unreal.AssetImportTask()
    task.filename = disk_path
    task.destination_path = TEX_DEST
    task.destination_name = asset_name
    task.automated = True
    task.replace_existing = True
    task.save = False
    ASSET_TOOLS.import_asset_tasks([task])

    tex = unreal.load_asset(dest_asset)
    if not tex:
        unreal.log_error(f"[VDS] Failed to load imported texture: {dest_asset}")
        return None

    apply_texture_settings(tex, is_normal, is_linear)
    EDITOR_LIB.save_asset(dest_asset, only_if_is_dirty=False)
    unreal.log(f"[VDS] Imported texture: {dest_asset}")
    return tex


def apply_texture_settings(tex, is_normal: bool, is_linear: bool):
    if is_normal:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property("srgb", False)
    elif is_linear:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property("srgb", False)
    else:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        tex.set_editor_property("srgb", True)

    # Keep packaged .uasset sizes reasonable for Git & Cook (max 2048 for in-game GPU memory
    # friendliness on Adreno X1-45 while keeping crisp 4K source on disk in RawTextures/).
    tex.set_editor_property("max_texture_size", 2048)
    tex.set_editor_property("never_stream", False)
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP if is_normal else unreal.TextureGroup.TEXTUREGROUP_WORLD)


def create_or_reset_material(mat_name: str):
    dest_path = f"{MAT_DEST}/{mat_name}"
    if EDITOR_LIB.does_asset_exist(dest_path):
        mat = unreal.load_asset(dest_path)
        if mat:
            MAT_LIB.delete_all_material_expressions(mat)
            return mat

    factory = unreal.MaterialFactoryNew()
    mat = ASSET_TOOLS.create_asset(mat_name, MAT_DEST, unreal.Material, factory)
    return mat


def make_expr(mat, expr_class, x=0, y=0):
    return MAT_LIB.create_material_expression(mat, expr_class, x, y)


def finalize_material(mat, mat_name: str):
    MAT_LIB.layout_material_expressions(mat)
    compile_material(mat)
    dest_path = f"{MAT_DEST}/{mat_name}"
    ok = EDITOR_LIB.save_asset(dest_path, only_if_is_dirty=False)
    unreal.log(f"[VDS] Saved material {dest_path}: {ok}")
    return ok


def add_uv_tiling(mat, tile_x: float, tile_y: float):
    tc = make_expr(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    tc.set_editor_property("u_tiling", tile_x)
    tc.set_editor_property("v_tiling", tile_y)
    return tc


def add_tex_sample(mat, tex, uv_node, sampler_type, x=-550, y=0):
    node = make_expr(mat, unreal.MaterialExpressionTextureSample, x, y)
    node.set_editor_property("texture", tex)
    node.set_editor_property("sampler_type", sampler_type)
    if uv_node:
        MAT_LIB.connect_material_expressions(uv_node, "", node, "UVs")
    return node


def build_textured_pbr_material(mat_name: str, diff_tex, norm_tex, rough_tex, metal_tex=None,
                                uv_tile=1.0, tint=(1.0, 1.0, 1.0), rough_scale=1.0,
                                specular=0.45, metal_const=0.0, ao_tex=None, grime_cm=0.0, grime=0.0, two_sided=True, moves=False):
    """grime_cm and grime: the size and strength of procedural patches that break up the texture's repeats."""
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", two_sided)

    uv = add_uv_tiling(mat, uv_tile, uv_tile)

    diff = add_tex_sample(mat, diff_tex, uv, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -550, -250)
    patches = world_noise(mat, grime_cm, -550, 700, local=moves) if grime > 0.0 else None
    if patches:
        output(custom(mat, "Colour", OUTPUT.CMOT_FLOAT3,
                      f"return Map * float3({tint[0]}, {tint[1]}, {tint[2]}) * (1.0 + {grime} * Patches);",
                      {"Map": (diff, "RGB"), "Patches": patches}, -250, -250), unreal.MaterialProperty.MP_BASE_COLOR)
    elif tint != (1.0, 1.0, 1.0):
        vc_tint = make_expr(mat, unreal.MaterialExpressionConstant3Vector, -550, -450)
        vc_tint.set_editor_property("constant", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
        mul = make_expr(mat, unreal.MaterialExpressionMultiply, -250, -250)
        MAT_LIB.connect_material_expressions(diff, "RGB", mul, "A")
        MAT_LIB.connect_material_expressions(vc_tint, "", mul, "B")
        MAT_LIB.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
    else:
        MAT_LIB.connect_material_property(diff, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    if norm_tex:
        norm = add_tex_sample(mat, norm_tex, uv, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, -550, 200)
        MAT_LIB.connect_material_property(norm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    if rough_tex:
        rough = add_tex_sample(mat, rough_tex, uv, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, -550, 0)
        if patches:
            output(custom(mat, "Roughness", OUTPUT.CMOT_FLOAT1,
                          f"return clamp(Map * {rough_scale} * (1.0 - {0.5 * grime} * Patches), 0.08, 1.0);",
                          {"Map": (rough, "R"), "Patches": patches}, -250, 0), unreal.MaterialProperty.MP_ROUGHNESS)
        elif rough_scale != 1.0:
            rmul = make_expr(mat, unreal.MaterialExpressionMultiply, -250, 0)
            rc = make_expr(mat, unreal.MaterialExpressionConstant, -400, 60)
            rc.set_editor_property("r", rough_scale)
            MAT_LIB.connect_material_expressions(rough, "R", rmul, "A")
            MAT_LIB.connect_material_expressions(rc, "", rmul, "B")
            clamp = make_expr(mat, unreal.MaterialExpressionClamp, -100, 0)
            clamp.set_editor_property("min_default", 0.08)
            clamp.set_editor_property("max_default", 1.0)
            MAT_LIB.connect_material_expressions(rmul, "", clamp, "")
            MAT_LIB.connect_material_property(clamp, "", unreal.MaterialProperty.MP_ROUGHNESS)
        else:
            MAT_LIB.connect_material_property(rough, "R", unreal.MaterialProperty.MP_ROUGHNESS)

    if ao_tex:
        output((texture(mat, ao_tex, SAMPLER.SAMPLERTYPE_MASKS, uv, -550, 600), "R"), unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    if metal_tex:
        metal = add_tex_sample(mat, metal_tex, uv, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, -550, 400)
        MAT_LIB.connect_material_property(metal, "R", unreal.MaterialProperty.MP_METALLIC)
    elif metal_const > 0.0:
        mc = make_expr(mat, unreal.MaterialExpressionConstant, -250, 350)
        mc.set_editor_property("r", metal_const)
        MAT_LIB.connect_material_property(mc, "", unreal.MaterialProperty.MP_METALLIC)

    sc = make_expr(mat, unreal.MaterialExpressionConstant, -250, 500)
    sc.set_editor_property("r", specular)
    MAT_LIB.connect_material_property(sc, "", unreal.MaterialProperty.MP_SPECULAR)

    return finalize_material(mat, mat_name)


def build_car_paint():
    mat_name = "M_VDS_CarPaint"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_CLEAR_COAT)
    mat.set_editor_property("two_sided", True)

    # A deformable car carries its colour in its vertices. A shared mesh cannot, so an undamaged car sets it in custom
    # primitive data 32 to 35, with 1 in the last. A mesh that sets none reads zeros and keeps its vertex colour.
    vc = make_expr(mat, unreal.MaterialExpressionVertexColor, -800, -150)
    shared = make_expr(mat, unreal.MaterialExpressionVectorParameter, -800, -350)
    shared.set_editor_property("parameter_name", "SharedMeshPaint")
    shared.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
    shared.set_editor_property("use_custom_primitive_data", True)
    shared.set_editor_property("primitive_data_index", 32)
    paint = make_expr(mat, unreal.MaterialExpressionLinearInterpolate, -400, -200)
    MAT_LIB.connect_material_expressions(vc, "RGB", paint, "A")
    MAT_LIB.connect_material_expressions(shared, "RGB", paint, "B")
    MAT_LIB.connect_material_expressions(shared, "A", paint, "Alpha")
    MAT_LIB.connect_material_property(paint, "", unreal.MaterialProperty.MP_BASE_COLOR)
    # Without this the game draws undamaged cars without Nanite.
    MAT_LIB.set_base_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NANITE, True)
    # Far traffic is drawn as instances of the same meshes, which a packaged game would otherwise draw in default grey.
    MAT_LIB.set_base_material_usage(mat, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES, True)

    metallic = make_expr(mat, unreal.MaterialExpressionConstant, -400, 0)
    metallic.set_editor_property("r", 0.65)
    MAT_LIB.connect_material_property(metallic, "", unreal.MaterialProperty.MP_METALLIC)

    # A film of road dirt in patches that stay with the car, as they are placed from its own centre.
    dirt = expr(mat, "Noise", -700, 80, noise_function=unreal.NoiseFunction.NOISEFUNCTION_GRADIENT_TEX3D,
                scale=1.0 / 60.0, levels=2, turbulence=False, output_min=-1.0, output_max=1.0)
    link(expr(mat, "LocalPosition", -900, 80), dirt, "Position")
    output(custom(mat, "Dirt", OUTPUT.CMOT_FLOAT1, "return 0.24 + 0.16 * smoothstep(-0.1, 0.5, Dirt);", {"Dirt": dirt}, -400, 80),
           unreal.MaterialProperty.MP_ROUGHNESS)

    spec = make_expr(mat, unreal.MaterialExpressionConstant, -400, 160)
    spec.set_editor_property("r", 0.6)
    MAT_LIB.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    cc = make_expr(mat, unreal.MaterialExpressionConstant, -400, 240)
    cc.set_editor_property("r", 1.0)
    MAT_LIB.connect_material_property(cc, "", unreal.MaterialProperty.MP_CUSTOM_DATA0)

    cc_rough = make_expr(mat, unreal.MaterialExpressionConstant, -400, 320)
    cc_rough.set_editor_property("r", 0.06)
    MAT_LIB.connect_material_property(cc_rough, "", unreal.MaterialProperty.MP_CUSTOM_DATA1)

    return finalize_material(mat, mat_name)


def build_car_glass():
    mat_name = "M_VDS_CarGlass"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("two_sided", True)

    # Dark glossy tinted automotive glass (opaque + high specular keeps DX11 SM5 fast,
    # crisp reflections, and zero sorting glitches inside the deformed cabin).
    col = make_expr(mat, unreal.MaterialExpressionConstant3Vector, -400, -100)
    col.set_editor_property("constant", unreal.LinearColor(0.018, 0.028, 0.038, 1.0))
    MAT_LIB.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    metal = make_expr(mat, unreal.MaterialExpressionConstant, -400, 20)
    metal.set_editor_property("r", 0.35)
    MAT_LIB.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -400, 100)
    rough.set_editor_property("r", 0.05)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    spec = make_expr(mat, unreal.MaterialExpressionConstant, -400, 180)
    spec.set_editor_property("r", 0.95)
    MAT_LIB.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    return finalize_material(mat, mat_name)


def build_rubber():
    mat_name = "M_VDS_Rubber"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", True)

    col = make_expr(mat, unreal.MaterialExpressionConstant3Vector, -400, -100)
    col.set_editor_property("constant", unreal.LinearColor(0.022, 0.023, 0.025, 1.0))
    MAT_LIB.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    metal = make_expr(mat, unreal.MaterialExpressionConstant, -400, 20)
    metal.set_editor_property("r", 0.0)
    MAT_LIB.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -400, 100)
    rough.set_editor_property("r", 0.86)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    spec = make_expr(mat, unreal.MaterialExpressionConstant, -400, 180)
    spec.set_editor_property("r", 0.25)
    MAT_LIB.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    return finalize_material(mat, mat_name)


def build_alloy():
    mat_name = "M_VDS_Alloy"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", True)

    col = make_expr(mat, unreal.MaterialExpressionConstant3Vector, -400, -100)
    col.set_editor_property("constant", unreal.LinearColor(0.58, 0.60, 0.63, 1.0))
    MAT_LIB.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    metal = make_expr(mat, unreal.MaterialExpressionConstant, -400, 20)
    metal.set_editor_property("r", 0.92)
    MAT_LIB.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -400, 100)
    rough.set_editor_property("r", 0.22)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    return finalize_material(mat, mat_name)


def build_emissive():
    mat_name = "M_VDS_Emissive"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", True)

    vc = make_expr(mat, unreal.MaterialExpressionVertexColor, -500, -100)
    MAT_LIB.connect_material_property(vc, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    strength = make_expr(mat, unreal.MaterialExpressionConstant, -500, 80)
    strength.set_editor_property("r", 8.0)

    mul = make_expr(mat, unreal.MaterialExpressionMultiply, -250, 0)
    MAT_LIB.connect_material_expressions(vc, "RGB", mul, "A")
    MAT_LIB.connect_material_expressions(strength, "", mul, "B")
    MAT_LIB.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -250, 180)
    rough.set_editor_property("r", 0.15)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    return finalize_material(mat, mat_name)


def build_vertex_color_pbr():
    mat_name = "M_VDS_VertexColorPBR"
    mat = create_or_reset_material(mat_name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", True)

    vc = make_expr(mat, unreal.MaterialExpressionVertexColor, -400, -100)
    MAT_LIB.connect_material_property(vc, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    rough = make_expr(mat, unreal.MaterialExpressionConstant, -400, 80)
    rough.set_editor_property("r", 0.62)
    MAT_LIB.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    spec = make_expr(mat, unreal.MaterialExpressionConstant, -400, 160)
    spec.set_editor_property("r", 0.42)
    MAT_LIB.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    return finalize_material(mat, mat_name)


def build_surfaces():
    """Concrete, steel and grass, from textures already imported. The road is in wire_city_world.py."""
    def maps(kind):
        found = [unreal.load_asset(f"{TEX_DEST}/T_{kind}_{name}") for name in ("BaseColor", "Normal", "Roughness")]
        if not all(found):
            raise RuntimeError(f"[VDS] Missing textures for {kind}")
        path = f"{TEX_DEST}/T_{kind}_AO"
        return found, unreal.load_asset(path) if EDITOR_LIB.does_asset_exist(path) else None

    concrete, concrete_ao = maps("Concrete")
    build_textured_pbr_material("M_VDS_Concrete", *concrete, tint=(0.72, 0.72, 0.70), rough_scale=1.0, specular=0.32,
                                ao_tex=concrete_ao, grime_cm=180.0, grime=0.22, moves=True)
    steel, steel_ao = maps("Steel")
    build_textured_pbr_material("M_VDS_Steel", *steel, metal_tex=unreal.load_asset(f"{TEX_DEST}/T_Steel_Metallic"),
                                tint=(0.68, 0.71, 0.75), rough_scale=0.85, specular=0.6, ao_tex=steel_ao, grime_cm=90.0, grime=0.16, moves=True)
    # One-sided, as the road is: see build_asphalt_with_wetness in wire_city_world.py.
    grass, grass_ao = maps("Grass")
    build_textured_pbr_material("M_VDS_Grass", *grass, tint=(0.52, 0.62, 0.42), rough_scale=1.05, specular=0.22,
                                ao_tex=grass_ao, grime_cm=900.0, grime=0.25, two_sided=False)


def main():
    if "car-paint" in sys.argv[1:]:
        build_car_paint()
        return

    ensure_dir(TEX_DEST)
    ensure_dir(MAT_DEST)

    def raw(asset_id: str, map_name: str):
        return os.path.join(RAW_TEX_ROOT, asset_id, f"{asset_id}_{map_name}_4k.jpg")

    asphalt_d = import_texture(raw("asphalt_02", "Diffuse"), "T_Asphalt_BaseColor")
    asphalt_n = import_texture(raw("asphalt_02", "nor_dx"), "T_Asphalt_Normal", is_normal=True)
    asphalt_r = import_texture(raw("asphalt_02", "Rough"), "T_Asphalt_Roughness", is_linear=True)

    conc_d = import_texture(raw("concrete_wall_008", "Diffuse"), "T_Concrete_BaseColor")
    conc_n = import_texture(raw("concrete_wall_008", "nor_dx"), "T_Concrete_Normal", is_normal=True)
    conc_r = import_texture(raw("concrete_wall_008", "Rough"), "T_Concrete_Roughness", is_linear=True)

    steel_d = import_texture(raw("corrugated_iron", "Diffuse"), "T_Steel_BaseColor")
    steel_n = import_texture(raw("corrugated_iron", "nor_dx"), "T_Steel_Normal", is_normal=True)
    steel_r = import_texture(raw("corrugated_iron", "Rough"), "T_Steel_Roughness", is_linear=True)
    steel_m = import_texture(raw("corrugated_iron", "Metal"), "T_Steel_Metallic", is_linear=True)

    grass_d = import_texture(raw("aerial_grass_rock", "Diffuse"), "T_Grass_BaseColor")
    grass_n = import_texture(raw("aerial_grass_rock", "nor_dx"), "T_Grass_Normal", is_normal=True)
    grass_r = import_texture(raw("aerial_grass_rock", "Rough"), "T_Grass_Roughness", is_linear=True)

    if not all([asphalt_d, asphalt_n, asphalt_r, conc_d, conc_n, conc_r, steel_d, steel_n, steel_r, steel_m, grass_d, grass_n, grass_r]):
        raise RuntimeError("[VDS] One or more PBR textures failed to import!")

    build_surfaces()

    build_car_paint()
    build_car_glass()
    build_rubber()
    build_alloy()
    build_emissive()
    build_vertex_color_pbr()

    unreal.log("[VDS] Successfully built and saved all 10 PBR materials under /Game/Materials/")


if __name__ == "__main__":
    main()
