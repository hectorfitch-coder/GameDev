"""Imports the M1's plants and road surface and builds their materials in /Game/UKMotorway (UE 5.9 editor Python).

  1. Get-UKSources.ps1 -OutDir <folder outside the repository>
  2. UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/build_uk_motorway.py <that folder>" -unattended -nosplash -dx11 -AllowCommandletRendering

Git ignores /Game/UKMotorway: run this once in each folder the game is built from. Without it the road keeps its
older surface and has no plants. Add --materials after the folder to rebuild the materials only.
"""

import json
import os
import sys

import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), "look")]
import wire_city_world  # noqa: E402
from build_look_assets import ASSET_TOOLS, finish, import_texture, new_material, save  # noqa: E402
from split_gltf import split  # noqa: E402
from surface_nodes import OUTPUT, SAMPLER, custom, expr, number, output, texture, world_noise  # noqa: E402

FOLDER = "/Game/UKMotorway"
PROPERTY = unreal.MaterialProperty
COMPRESSION = unreal.TextureCompressionSettings
# How each map is stored: compression, whether it holds colours as seen, and how the shader reads it.
MAPS = {
    "BaseColor": (COMPRESSION.TC_DEFAULT, True), "Colour": (COMPRESSION.TC_DEFAULT, True), "Dry": (COMPRESSION.TC_DEFAULT, True),
    "Normal": (COMPRESSION.TC_NORMALMAP, False),
    "Roughness": (COMPRESSION.TC_MASKS, False), "AO": (COMPRESSION.TC_MASKS, False), "Alpha": (COMPRESSION.TC_MASKS, False), "ARM": (COMPRESSION.TC_MASKS, False),
}


def import_map(source, name, kind):
    compression, colours = MAPS[kind]
    tex = import_texture(os.path.join(source, f"{name}_{kind}.jpg"), f"{name}_{kind}", compression,
                         unreal.TextureGroup.TEXTUREGROUP_WORLD, 2048, FOLDER)
    if colours:
        tex.set_editor_property("srgb", True)
        save(tex, f"{FOLDER}/{name}_{kind}")


def import_plant(source, plant, index, material):
    name = f"SM_UK_{plant['name']}_{'ABC'[index]}"
    path = f"{FOLDER}/{name}"
    file = os.path.join(source, "split", f"{name}.gltf")
    height = split(os.path.join(source, plant["id"], f"{plant['id']}.gltf"), plant["models"][index], file, plant["scale"])
    task = unreal.AssetImportTask()
    for key, value in {"filename": file, "destination_path": FOLDER, "destination_name": name,
                       "automated": True, "replace_existing": True, "save": False}.items():
        task.set_editor_property(key, value)
    ASSET_TOOLS.import_asset_tasks([task])
    mesh = next((a for a in map(unreal.load_asset, task.get_editor_property("imported_object_paths")) if isinstance(a, unreal.StaticMesh)), None)
    if not mesh:
        raise RuntimeError(f"[UKMotorway] {file} gave no mesh: {task.get_editor_property('imported_object_paths')}")
    if mesh.get_path_name().split(".")[0] != path:
        raise RuntimeError(f"[UKMotorway] {file} was imported as {mesh.get_path_name()}, not {path}")
    top = mesh.get_bounding_box().max.z
    if abs(top - height * 100.0) > 1.0:
        raise RuntimeError(f"[UKMotorway] {name} is {top:.1f} cm tall, not {height * 100.0:.1f}")
    for slot in range(len(mesh.static_materials)):
        mesh.set_material(slot, material)

    # Nanite, on by default for imports, would thin the leaves where it isn't supported.
    meshes = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    nanite = meshes.get_nanite_settings(mesh)
    nanite.set_editor_property("enabled", False)
    meshes.set_nanite_settings(mesh, nanite, True)
    # Plants are drawn by the hundred, so they lose detail early.
    options = unreal.StaticMeshReductionOptions()
    options.set_editor_property("auto_compute_lod_screen_size", False)
    options.set_editor_property("reduction_settings", [
        unreal.StaticMeshReductionSettings(percent, size) for percent, size in ((1.0, 1.0), (0.4, 0.12), (0.12, 0.04))])
    levels = meshes.set_lods(mesh, options)
    if levels != 3:
        raise RuntimeError(f"[UKMotorway] {name} got {levels} levels of detail, not 3")
    save(mesh, path)
    unreal.log(f"[UKMotorway] {name}: {top:.0f} cm tall, triangles {[mesh.get_num_triangles(i) for i in range(levels)]}")


def build_plant_material(plant):
    """Cut-out leaves that let light through. Each plant is a little lighter, darker or drier than the next."""
    name = plant["name"]
    mat = new_material(f"M_UK_{name}", unreal.BlendMode.BLEND_MASKED, FOLDER)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)

    def read(kind, sampler, y):
        tex = unreal.load_asset(f"{FOLDER}/T_UK_{name}_{kind}")
        if not tex:
            raise RuntimeError(f"[UKMotorway] Missing T_UK_{name}_{kind}")
        return texture(mat, tex, sampler, None, -900, y)

    green = (read("Colour", SAMPLER.SAMPLERTYPE_COLOR, -400), "RGB")
    dry = (read("Dry", SAMPLER.SAMPLERTYPE_COLOR, -200), "RGB") if plant.get("dry") else green
    arm = read("ARM", SAMPLER.SAMPLERTYPE_MASKS, 200)
    colour = custom(mat, "Colour", OUTPUT.CMOT_FLOAT3, """
float Other = frac(Own * 7.31);
return lerp(Green, Dry, smoothstep(0.45, 0.95, Own)) * lerp(0.75, 1.1, Other);""",
                    {"Green": green, "Dry": dry, "Own": expr(mat, "PerInstanceRandom", -900, 600)}, -400, -300)
    output(colour, PROPERTY.MP_BASE_COLOR)
    output(custom(mat, "Through", OUTPUT.CMOT_FLOAT3, "return Colour * float3(0.55, 0.6, 0.25);", {"Colour": colour}, -200, -100),
           PROPERTY.MP_SUBSURFACE_COLOR)
    output((read("Normal", SAMPLER.SAMPLERTYPE_NORMAL, 0), "RGB"), PROPERTY.MP_NORMAL)
    output((arm, "R"), PROPERTY.MP_AMBIENT_OCCLUSION)
    output((arm, "G"), PROPERTY.MP_ROUGHNESS)
    output(number(mat, 0.3, -400, 300), PROPERTY.MP_SPECULAR)
    output((read("Alpha", SAMPLER.SAMPLERTYPE_MASKS, 400), "R"), PROPERTY.MP_OPACITY_MASK)
    return finish(mat)


def traffic_wear(mat, patches):
    """What traffic does to the lanes: x is how much darker, y how much smoother.

    Distances are from the central barrier (Road::CentralBarrierY), so both carriageways wear alike.
    """
    return custom(mat, "Wear", OUTPUT.CMOT_FLOAT3, """
float Across = abs(Place.y - 1045.0) - 1045.0; // from the middle of its carriageway, outwards
float Lane = clamp(floor((Across + 720.0) / 360.0), 0.0, 3.0);
float InLane = Across - (Lane * 360.0 - 540.0);
float Running = 1.0 - smoothstep(700.0, 740.0, abs(Across));
float Main = step(abs(Across), 1000.0); // not the roads that join
// Lorries keep to the outer lanes, which wear most.
float Heavy = lerp(0.45, 1.0, Lane / 3.0) * (1.0 + 0.3 * Patches);
float Wheel = (abs(InLane) - 88.0) / 34.0;
float Tracks = exp(-Wheel * Wheel) * Heavy * Running;
float Drips = InLane / 38.0;
float Oil = exp(-Drips * Drips) * Heavy * Running;
// Here and there a lane has been dug up and laid again, with a sealed edge.
float Cell = floor(Place.x / 4700.0);
float3 Chance = frac(sin(float3(Cell * 12.99 + Lane * 78.23, Cell * 39.35 + Lane * 11.13, Cell * 73.16 + Lane * 52.24)) * 4375.85);
float Along = Place.x - Cell * 4700.0;
float2 Inside = float2(min(Along - 300.0, 300.0 + 700.0 + 3000.0 * Chance.y - Along), 168.0 - abs(InLane));
float Edge = min(Inside.x, Inside.y);
float Repaired = step(Chance.x, 0.11) * Running * step(0.0, Edge);
float Seal = Repaired * step(Edge, 6.0);
// The hard shoulder is hardly driven on: paler, with dust.
float Shoulder = Main * step(740.0, Across);
float Darker = 0.10 * Tracks + 0.22 * Oil + 0.24 * Repaired + 0.25 * Seal - 0.10 * Shoulder;
float Smoother = 0.14 * Tracks + 0.10 * Oil + 0.35 * Seal - 0.05 * Repaired;
return float3(Darker, Smoother, 0.0) * Main;""",
                  {"Place": expr(mat, "WorldPosition", -900, -700), "Patches": patches}, -600, -700)


def build_paint():
    """Road markings in the mesh's own colour, dirty and worn through in places."""
    mat = new_material("M_UK_Paint", folder=FOLDER)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    wear = world_noise(mat, 26.0, -900, 200)
    dirt = world_noise(mat, 310.0, -900, 500, stretch=(0.4, 1.0, 1.0))
    inputs = {"Wear": wear, "Dirt": dirt}
    output(custom(mat, "Colour", OUTPUT.CMOT_FLOAT3, """
float Gone = smoothstep(0.22, 0.5, Wear + 0.25 * Dirt) * 0.75;
return lerp(Paint * (0.82 + 0.12 * Dirt), float3(0.10, 0.10, 0.105), Gone);""",
                  {"Paint": (expr(mat, "VertexColor", -900, -100), "RGB"), **inputs}, -400, 0), PROPERTY.MP_BASE_COLOR)
    output(custom(mat, "Roughness", OUTPUT.CMOT_FLOAT1, "return 0.62 + 0.12 * Wear;", {"Wear": wear}, -400, 300), PROPERTY.MP_ROUGHNESS)
    output(number(mat, 0.45, -400, 500), PROPERTY.MP_SPECULAR)
    return finish(mat)


def main():
    arguments = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(arguments) != 1:
        raise RuntimeError("[UKMotorway] Give the folder that Get-UKSources.ps1 filled.")
    source = arguments[0]
    with open(os.path.join(HERE, "sources.json"), encoding="utf-8") as file:
        sources = json.load(file)
    importing = "--materials" not in sys.argv
    if importing:
        for each in sources["textures"]:
            for kind in each["maps"]:
                import_map(source, each["name"], kind)
        for plant in sources["plants"]:
            for kind in ("Colour", "Alpha", "Normal", "ARM") + (("Dry",) if plant.get("dry") else ()):
                import_map(source, f"T_UK_{plant['name']}", kind)
    for plant in sources["plants"]:
        material = build_plant_material(plant)
        for index in range(len(plant["models"]) if importing else 0):
            import_plant(source, plant, index, material)
    build_paint()
    # The picture is about 0.22 bright and worn British asphalt about 0.11: an estimate, to be judged in the game.
    if not wire_city_world.build_asphalt_with_wetness("M_UK_Asphalt", FOLDER, f"{FOLDER}/T_UK_Asphalt", dry=(0.47, 0.50, 0.53),
                                                       wetted=(0.22, 0.235, 0.25), wear=traffic_wear):
        raise RuntimeError("[UKMotorway] The road surface was not saved.")
    unreal.log("[UKMotorway] Done: every texture, mesh and material is saved.")


if __name__ == "__main__":
    main()
