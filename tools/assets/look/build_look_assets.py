"""Imports the skies and occlusion maps and builds every material the look of the world needs (UE 5.9 editor Python).

  1. Get-LookSources.ps1 -OutDir <folder outside the repository>
  2. UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/build_look_assets.py <that folder>" -unattended -nosplash -dx11 -AllowCommandletRendering

Add --materials after the folder to rebuild the materials only, or --sky=Afterglow to add that one sky and leave every
material as it is, the sky's shader included. Surfaces and rain are saved under /Game/Textures
and /Game/Materials. The skies go in /Game/Skies, which Git ignores because their sources are about 300 MB: run this
once in each folder the game is built from. Without them the game keeps its computed sky.
"""

import os
import sys

import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
from surface_nodes import MAT_LIB, OUTPUT, SAMPLER, compile_material, custom, expr, link, output  # noqa: E402

ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EDITOR_LIB = unreal.EditorAssetLibrary
TEXTURES = "/Game/Textures"
MATERIALS = "/Game/Materials"
SKY_FOLDER = "/Game/Skies"
SKIES = ("Noon", "GoldenHour", "Dusk", "Afterglow", "Midnight", "Overcast")
OCCLUSION = {"Asphalt": "asphalt_02", "Concrete": "concrete_wall_008", "Steel": "corrugated_iron", "Grass": "aerial_grass_rock"}


def save(asset, path):
    if not EDITOR_LIB.save_asset(path, only_if_is_dirty=False):
        raise RuntimeError(f"[VDSLook] Could not save {path}")
    unreal.log(f"[VDSLook] Saved {path}")
    return asset


def import_texture(file, name, compression, group, max_size, folder=TEXTURES):
    if not os.path.isfile(file):
        raise RuntimeError(f"[VDSLook] Missing {file}")
    task = unreal.AssetImportTask()
    for key, value in {"filename": file, "destination_path": folder, "destination_name": name,
                       "automated": True, "replace_existing": True, "save": False}.items():
        task.set_editor_property(key, value)
    ASSET_TOOLS.import_asset_tasks([task])
    tex = unreal.load_asset(f"{folder}/{name}")
    if not isinstance(tex, unreal.Texture2D):
        raise RuntimeError(f"[VDSLook] {file} did not become a flat texture: {tex}")
    tex.set_editor_property("compression_settings", compression)
    tex.set_editor_property("srgb", False)
    tex.set_editor_property("lod_group", group)
    tex.set_editor_property("max_texture_size", max_size)
    return save(tex, f"{folder}/{name}")


def new_material(name, blend=unreal.BlendMode.BLEND_OPAQUE, folder=MATERIALS):
    path = f"{folder}/{name}"
    mat = unreal.load_asset(path) if EDITOR_LIB.does_asset_exist(path) else None
    if mat:
        MAT_LIB.delete_all_material_expressions(mat)
    else:
        mat = ASSET_TOOLS.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", blend)
    return mat


def finish(mat):
    compile_material(mat)
    return save(mat, mat.get_path_name().split(".")[0])


def scalar(mat, name, value):
    return expr(mat, "ScalarParameter", -900, 0, parameter_name=name, default_value=value)


def build_sky(first_sky):
    """A photographed sky on a dome. The picture is looked up by direction, so the dome's own shape doesn't matter."""
    mat = new_material("M_VDS_Sky", folder=SKY_FOLDER)
    mat.set_editor_property("is_sky", True)
    picture = expr(mat, "TextureObjectParameter", -900, -200, parameter_name="Sky", texture=first_sky,
                   sampler_type=SAMPLER.SAMPLERTYPE_LINEAR_COLOR)
    inputs = {"Sky": picture, "Eye": expr(mat, "CameraVectorWS", -900, 200), "Turn": scalar(mat, "Turn", 0.0),
              "Limit": scalar(mat, "Clamp", 10.0), "Scale": scalar(mat, "Scale", 1.0),
              "Tint": (expr(mat, "VectorParameter", -900, 400, parameter_name="Tint", default_value=unreal.LinearColor(1, 1, 1, 1)), "RGB")}
    # CameraVectorWS points at the camera. Level 0 always: the picture's two ends meet, where a level worked out from
    # neighbouring pixels would draw a seam. Brighter than Limit is the sun's disc, which the sun light already gives.
    colour = custom(mat, "Sky", OUTPUT.CMOT_FLOAT3, """
float3 Look = -normalize(Eye);
float2 Place = float2(atan2(Look.y, Look.x) / 6.2831853 - Turn, acos(clamp(Look.z, -1.0, 0.99999)) / 3.14159265);
Place.x = frac(Place.x);
float3 Light = Sky.SampleLevel(SkySampler, Place, 0).rgb;
return min(Light, Limit) * Scale * Tint;""", inputs, -400, 0)
    output(colour, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    # What was measured, for the game to read.
    for index, name in enumerate(("SunU", "SunElevation", "SunContrast", "Mean")):
        node = expr(mat, "ScalarParameter", -900, 600 + 100 * index, parameter_name=name, default_value=0.0)
        keep = expr(mat, "Multiply", -600, 600 + 100 * index, const_b=0.0)
        link(node, keep, "A")
        # An unlinked parameter is dropped from the material, so each is added at nothing.
        total = expr(mat, "Add", -300, 600 + 100 * index)
        link(colour, total, "A")
        link(keep, total, "B")
        colour = total
    output(colour, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(mat)


def build_sky_instances(parent, source, skies=SKIES):
    from measure_sky import measure
    for sky in skies:
        name = f"MI_VDS_Sky_{sky}"
        path = f"{SKY_FOLDER}/{name}"
        instance = unreal.load_asset(path) if EDITOR_LIB.does_asset_exist(path) else ASSET_TOOLS.create_asset(
            name, SKY_FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        MAT_LIB.set_material_instance_parent(instance, parent)
        MAT_LIB.set_material_instance_texture_parameter_value(instance, "Sky", unreal.load_asset(f"{SKY_FOLDER}/T_Sky_{sky}"))
        found = measure(os.path.join(source, f"{sky}_1k.hdr"))
        if sky == "Midnight":
            found["clamp"] *= 4.0  # there is no sun to cut off, and the glow of a town was a grey disc with an edge
        unreal.log(f"[VDSLook] {sky}: {found}")
        for key, parameter in (("sun_u", "SunU"), ("sun_elevation", "SunElevation"), ("sun_contrast", "SunContrast"),
                               ("mean", "Mean"), ("clamp", "Clamp")):
            MAT_LIB.set_material_instance_scalar_parameter_value(instance, parameter, found[key])
            got = MAT_LIB.get_material_instance_scalar_parameter_value(instance, parameter)
            if abs(got - found[key]) > 1e-3 * max(1.0, abs(found[key])):
                raise RuntimeError(f"[VDSLook] {name}.{parameter} is {got}, not {found[key]}")
        save(instance, path)


def translucent(name):
    mat = new_material(name, unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("enable_responsive_aa", True)  # or the smoothing between frames wipes thin, fast drops out
    return mat


def texture_coordinates(mat):
    return {f"UV{i}": expr(mat, "TextureCoordinate", -1200, 100 * i, coordinate_index=i) for i in range(3)}


def place(mat, inputs, code):
    """Moves each corner to a place given relative to the camera."""
    own = expr(mat, "WorldPosition", -1200, 500, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_CAMERA_RELATIVE_NO_OFFSETS)
    output(custom(mat, "Place", OUTPUT.CMOT_FLOAT3, code, {**inputs, "Own": own}, -500, 500),
           unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)


def vector(mat, name):
    return (expr(mat, "VectorParameter", -1200, 700, parameter_name=name, default_value=unreal.LinearColor(0, 0, 0, 0)), "RGB")


def build_rain():
    """Falling drops: one mesh of quads, moved by the graphics card through a box that goes with the camera."""
    mat = translucent("M_VDS_Rain")
    inputs = {**texture_coordinates(mat), "Drift": vector(mat, "Drift"), "Fall": vector(mat, "Fall"), "Box": vector(mat, "Box")}
    # UV0 is the corner: -1 or 1 across, 0 or 1 along. UV1 and UV2.x are the drop's place in the box, 0 to 1.
    place(mat, inputs, """
float3 Centre = (frac(float3(UV1, UV2.x) + Drift) - 0.5) * Box;
float3 Along = normalize(Fall);
float3 Side = normalize(cross(Along, Centre) + float3(0.0001, 0.0, 0.0));
// Never thinner than about a pixel, or drops would flicker. The shader below fades them to make up for it.
float Half = max(0.12, length(Centre) * 0.0010);
return Centre + Side * UV0.x * Half + Along * (UV0.y - 0.5) * (22.0 + 22.0 * UV2.y) - Own;""")
    # None within 2.5 m, so that it doesn't rain inside the car.
    output(custom(mat, "Shape", OUTPUT.CMOT_FLOAT1, """
float Across = 1.0 - UV0.x * UV0.x;
float Ends = saturate(UV0.y * (1.0 - UV0.y) * 6.0);
float Near = saturate((Depth - 250.0) / 150.0) * saturate((1150.0 - Depth) / 350.0);
return Across * Ends * Near * saturate(0.4 / (Depth * 0.0010)) * Strength;""",
                  {"UV0": inputs["UV0"], "Depth": expr(mat, "PixelDepth", -1200, 900), "Strength": scalar(mat, "Strength", 0.7)}, -500, 900),
           unreal.MaterialProperty.MP_OPACITY)
    output(vector(mat, "Colour"), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(mat)


def build_splashes():
    """Rings where drops land. Each ring grows for a third of a second and then starts somewhere else."""
    mat = translucent("M_VDS_RainSplash")
    inputs = {**texture_coordinates(mat), "Drift": vector(mat, "Drift"), "Clock": scalar(mat, "Clock", 0.0),
              "Box": vector(mat, "Box"), "Road": scalar(mat, "Road", -150.0)}
    life = "float Turn = Clock * 3.0 + UV2.y * 7.0;\nfloat Age = frac(Turn);\n"
    place(mat, inputs, life + """
float2 Jump = frac(sin(floor(Turn) * float2(12.9898, 78.233) + UV2.x * 40.0) * 437.585);
float2 Centre = (frac(UV1 + Jump + Drift.xy) - 0.5) * Box.xy;
float2 Corner = float2(UV0.x, UV0.y * 2.0 - 1.0) * (0.8 + 4.2 * Age);
return float3(Centre + Corner, Road) - Own;""")
    output(custom(mat, "Ring", OUTPUT.CMOT_FLOAT1, life + """
float Out = length(float2(UV0.x, UV0.y * 2.0 - 1.0));
float Ring = saturate(1.0 - abs(Out - 0.8) * 6.0);
return Ring * (1.0 - Age) * saturate((1100.0 - Depth) / 400.0) * Strength;""",
                  {"UV0": inputs["UV0"], "UV2": inputs["UV2"], "Clock": inputs["Clock"],
                   "Depth": expr(mat, "PixelDepth", -1200, 900), "Strength": scalar(mat, "Strength", 0.5)}, -500, 900),
           unreal.MaterialProperty.MP_OPACITY)
    output(vector(mat, "Colour"), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(mat)


def import_sky(source, sky):
    import_texture(os.path.join(source, f"T_Sky_{sky}.exr"), f"T_Sky_{sky}", unreal.TextureCompressionSettings.TC_HDR_COMPRESSED,
                   unreal.TextureGroup.TEXTUREGROUP_SKYBOX, 4096, SKY_FOLDER)


def main():
    arguments = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(arguments) != 1:
        raise RuntimeError("[VDSLook] Give the folder that Get-LookSources.ps1 filled.")
    source = arguments[0]
    only = [a.split("=", 1)[1] for a in sys.argv[1:] if a.startswith("--sky=")]
    if only:
        if not set(only) <= set(SKIES):
            raise RuntimeError(f"[VDSLook] No such sky: {only}. Choose from {SKIES}.")
        parent = unreal.load_asset(f"{SKY_FOLDER}/M_VDS_Sky")
        if not parent:
            raise RuntimeError("[VDSLook] The sky material is missing. Run this once without --sky first.")
        for sky in only:
            import_sky(source, sky)
        build_sky_instances(parent, source, only)
        unreal.log(f"[VDSLook] Done: added {only}.")
        return
    if "--materials" not in sys.argv:
        compression, group = unreal.TextureCompressionSettings, unreal.TextureGroup
        for kind, asset in OCCLUSION.items():
            import_texture(os.path.join(source, f"{asset}_AO.jpg"), f"T_{kind}_AO", compression.TC_MASKS, group.TEXTUREGROUP_WORLD, 2048)
        for sky in SKIES:
            import_sky(source, sky)
    build_sky_instances(build_sky(unreal.load_asset(f"{SKY_FOLDER}/T_Sky_Noon")), source)
    build_rain()
    build_splashes()

    import build_pbr_materials
    import wire_city_world
    results = {"surfaces": build_pbr_materials.build_surfaces() or True, "car paint": build_pbr_materials.build_car_paint(),
               "road": wire_city_world.build_asphalt_with_wetness(), "footway": wire_city_world.build_sidewalk_material(),
               "skin": wire_city_world.build_skin_tone_material()}
    if not all(results.values()):
        raise RuntimeError(f"[VDSLook] Not everything was saved: {results}")
    unreal.log("[VDSLook] Done: every texture and material is saved.")


if __name__ == "__main__":
    main()
