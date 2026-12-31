"""Import Hector's own SUV into /Game/HeroSUV for the SUV category.

Source meshes: tools/assets/hero_suv/ (made by merge_suv.py). Not Fab content, so these assets are committed.
Run with UnrealEditor-Cmd -ExecutePythonScript (see Wire-Hero-SUV.bat). Needs rendering: do not pass -nullrhi.
"""
import json
import os

import unreal

SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "hero_suv")
DEST = "/Game/HeroSUV"
MATS = DEST + "/Materials"
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
P = unreal.MaterialProperty
MESHES = ("SM_VDS_SUV", "SM_VDS_SUV_Glass", "SM_VDS_SUV_WheelFL", "SM_VDS_SUV_WheelRL")


def new_asset(name, folder, cls, factory):
    path = f"{folder}/{name}"
    return EAL.load_asset(path) if EAL.does_asset_exist(path) else TOOLS.create_asset(name, folder, cls, factory)


def run_task(filename, folder, name, options=None):
    t = unreal.AssetImportTask()
    for k, v in dict(filename=filename, destination_path=folder, destination_name=name, automated=True, replace_existing=True, save=False).items():
        t.set_editor_property(k, v)
    if options:
        t.set_editor_property("options", options)
    TOOLS.import_asset_tasks([t])
    asset = EAL.load_asset(f"{folder}/{name}")
    if not asset:
        raise RuntimeError(f"import failed: {filename}")
    return asset


def master(name, kind):
    m = new_asset(name, MATS, unreal.Material, unreal.MaterialFactoryNew())
    MEL.delete_all_material_expressions(m)
    m.set_editor_property("two_sided", kind != "glass")
    if kind == "glass":
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    elif kind == "coat":
        m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_CLEAR_COAT)
    y = [0]

    def node(cls, **props):
        e = MEL.create_material_expression(m, cls, -600, y[0])
        y[0] += 160
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def scalar(pname, value, prop=None):
        e = node(unreal.MaterialExpressionScalarParameter, parameter_name=pname, default_value=value)
        if prop is not None:
            MEL.connect_material_property(e, "", prop)
        return e

    c = node(unreal.MaterialExpressionVectorParameter, parameter_name="Color", default_value=unreal.LinearColor(.5, .5, .5, 1))
    MEL.connect_material_property(c, "", P.MP_BASE_COLOR)
    scalar("Metallic", 0., P.MP_METALLIC)
    scalar("Roughness", .5, P.MP_ROUGHNESS)
    if kind == "glass":
        scalar("Opacity", .3, P.MP_OPACITY)
    else:
        if kind == "coat":
            scalar("Coat", 0., P.MP_CUSTOM_DATA0)
            scalar("CoatRoughness", .03, P.MP_CUSTOM_DATA1)
        if kind == "screen":
            g = node(unreal.MaterialExpressionTextureSampleParameter2D, parameter_name="Screen")
        else:
            g = node(unreal.MaterialExpressionVectorParameter, parameter_name="Emissive", default_value=unreal.LinearColor(0, 0, 0, 1))
        s = scalar("Glow", 0.)
        mul = node(unreal.MaterialExpressionMultiply)
        MEL.connect_material_expressions(g, "RGB" if kind == "screen" else "", mul, "A")
        MEL.connect_material_expressions(s, "", mul, "B")
        MEL.connect_material_property(mul, "", P.MP_EMISSIVE_COLOR)
    MEL.recompile_material(m)
    return m


def instance(name, d, masters, textures):
    kind = "glass" if d.get("glass") else "screen" if d.get("texture") else "coat" if d.get("coat", 0) > 0 else "opaque"
    mi = new_asset("MI_" + name[2:], MATS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    MEL.set_material_instance_parent(mi, masters[kind])
    MEL.set_material_instance_vector_parameter_value(mi, "Color", unreal.LinearColor(*d["color"], 1))
    vals = {"Metallic": d["metallic"], "Roughness": d["roughness"]}
    if kind == "glass":
        vals["Opacity"] = d["opacity"]
    else:
        vals["Glow"] = d.get("emissive_strength", 0.)
        if kind == "coat":
            vals.update(Coat=d["coat"], CoatRoughness=d["coat_roughness"])
        if "emissive" in d:
            MEL.set_material_instance_vector_parameter_value(mi, "Emissive", unreal.LinearColor(*d["emissive"], 1))
        if kind == "screen":
            MEL.set_material_instance_texture_parameter_value(mi, "Screen", textures[d["texture"]])
    for k, v in vals.items():
        MEL.set_material_instance_scalar_parameter_value(mi, k, float(v))
    MEL.update_material_instance(mi)
    return mi


def main():
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    with open(os.path.join(SRC, "SUV_manifest.json")) as f:
        spec = json.load(f)["materials"]
    textures = {n: run_task(os.path.join(SRC, n + ".png"), MATS, n) for n in ("T_Screen1", "T_Screen2")}
    masters = {k: master("M_HeroSUV_" + k.capitalize(), k) for k in ("opaque", "coat", "glass", "screen")}
    mats = {n: instance(n, d, masters, textures) for n, d in spec.items()}
    # the game's own paint reads the vertex colours: player colour, scrapes and bare metal
    mats["M_Paint"] = EAL.load_asset("/Game/Materials/M_VDS_CarPaint")

    ui = unreal.FbxImportUI()
    for k, v in dict(import_mesh=True, import_as_skeletal=False, import_animations=False, import_materials=False, import_textures=False,
                     mesh_type_to_import=unreal.FBXImportType.FBXIT_STATIC_MESH, automated_import_should_detect_type=False).items():
        ui.set_editor_property(k, v)
    data = ui.get_editor_property("static_mesh_import_data")
    for k, v in dict(combine_meshes=True, auto_generate_collision=False, generate_lightmap_u_vs=False, remove_degenerates=False,
                     normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, import_uniform_scale=1.0,
                     convert_scene=True, force_front_x_axis=False, convert_scene_unit=False).items():
        data.set_editor_property(k, v)

    for name in MESHES:
        mesh = run_task(os.path.join(SRC, name + ".fbx"), DEST, name, ui)
        missing = []
        for i, s in enumerate(mesh.get_editor_property("static_materials")):
            slot = str(s.get_editor_property("imported_material_slot_name"))
            if slot in mats:
                mesh.set_material(i, mats[slot])
            else:
                missing.append(slot)
        mesh.set_editor_property("allow_cpu_access", True)
        b = mesh.get_bounding_box()
        unreal.log(f"[HeroSUV] {name}: tris={mesh.get_num_triangles(0)} sections={mesh.get_num_sections(0)} "
                   f"min=({b.min.x:.1f},{b.min.y:.1f},{b.min.z:.1f}) max=({b.max.x:.1f},{b.max.y:.1f},{b.max.z:.1f}) missing={missing}")
    EAL.save_directory(DEST, only_if_is_dirty=False, recursive=True)
    unreal.log("[HeroSUV] DONE")


main()
