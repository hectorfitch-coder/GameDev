"""Imports the M1's plants and road surface and builds their materials in /Game/UKMotorway (UE 5.9 editor Python).

  1. Get-UKSources.ps1 -OutDir <folder outside the repository>
  2. Optional: put the zips named in sources.json under "fab" in another folder (docs/uk-motorway.md says where from).
  3. UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/build_uk_motorway.py <first folder> [<second folder>]" -unattended -nosplash -dx11 -AllowCommandletRendering

Git ignores /Game/UKMotorway: run this once in each folder the game is built from. Without it the road keeps its
older surface and has no plants. Without the Fab zips it has the Poly Haven surface, no stains or cracks and a plainer
steel barrier. Add --materials to rebuild the materials only, from what was imported before.
"""

import json
import os
import sys
import zipfile

import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), "look")]
import wire_city_world  # noqa: E402
from build_look_assets import ASSET_TOOLS, finish, import_texture, new_material, save  # noqa: E402
from split_gltf import split  # noqa: E402
from surface_nodes import OUTPUT, SAMPLER, custom, expr, link, number, output, texture, world_noise  # noqa: E402

FOLDER = "/Game/UKMotorway"
PROPERTY = unreal.MaterialProperty
COMPRESSION = unreal.TextureCompressionSettings
# How each map is stored: compression, whether it holds colours as seen, and how the shader reads it.
MAPS = {
    "BaseColor": (COMPRESSION.TC_DEFAULT, True), "Colour": (COMPRESSION.TC_DEFAULT, True), "Dry": (COMPRESSION.TC_DEFAULT, True),
    "Normal": (COMPRESSION.TC_NORMALMAP, False),
    "Roughness": (COMPRESSION.TC_MASKS, False), "AO": (COMPRESSION.TC_MASKS, False), "Alpha": (COMPRESSION.TC_MASKS, False), "ARM": (COMPRESSION.TC_MASKS, False),
    "Opacity": (COMPRESSION.TC_MASKS, False), "Cavity": (COMPRESSION.TC_MASKS, False),
}


def import_map(file, name, kind, opengl=False):
    """opengl: the normal map's green points up the picture, not down as Unreal reads it."""
    compression, colours = MAPS[kind]
    tex = import_texture(file, f"{name}_{kind}", compression, unreal.TextureGroup.TEXTUREGROUP_WORLD, 2048, FOLDER)
    tex.set_editor_property("srgb", colours)
    tex.set_editor_property("virtual_texture_streaming", False)  # Unreal may choose it for a 4K picture, and the materials can't read it
    tex.set_editor_property("flip_green_channel", opengl and kind == "Normal")
    save(tex, f"{FOLDER}/{name}_{kind}")


def import_model(source, model, name, work, scale, material, levels):
    """One model from a .gltf file as the static mesh called name. levels: the share of triangles and the screen size of each."""
    path = f"{FOLDER}/{name}"
    file = os.path.join(work, "split", f"{name}.gltf")
    height = split(source, model, file, scale)
    task = unreal.AssetImportTask()
    for key, value in {"filename": file, "destination_path": FOLDER, "destination_name": name,
                       "automated": True, "replace_existing": True, "save": False}.items():
        task.set_editor_property(key, value)
    # Unreal's own choice for glTF puts each mesh in folders of its own.
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.set_editor_property("scene_name_sub_folder", False)
    pipeline.set_editor_property("asset_type_sub_folders", False)
    options = unreal.InterchangePipelineStackOverride()
    options.add_pipeline(pipeline)
    task.set_editor_property("options", options)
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

    # Nanite, on by default for imports, would thin leaves where it isn't supported, and DX11 would get its one fallback.
    meshes = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    nanite = meshes.get_nanite_settings(mesh)
    nanite.set_editor_property("enabled", False)
    meshes.set_nanite_settings(mesh, nanite, True)
    options = unreal.StaticMeshReductionOptions()
    options.set_editor_property("auto_compute_lod_screen_size", False)
    options.set_editor_property("reduction_settings", [unreal.StaticMeshReductionSettings(percent, size) for percent, size in levels])
    made = meshes.set_lods(mesh, options)
    if made != len(levels):
        raise RuntimeError(f"[UKMotorway] {name} got {made} levels of detail, not {len(levels)}")
    save(mesh, path)
    size = mesh.get_bounding_box()
    unreal.log(f"[UKMotorway] {name}: from {size.min} to {size.max}, triangles {[mesh.get_num_triangles(i) for i in range(made)]}")
    return mesh


def import_plants(plant, source, work, material):
    # Plants are drawn by the hundred, so they lose detail early.
    for letter, model in zip("ABC", plant["models"]):
        import_model(source, model, f"SM_UK_{plant['name']}_{letter}", work, plant["scale"], material, ((1.0, 1.0), (0.4, 0.12), (0.12, 0.04)))


def unpack(zips, each, work):
    """A Fab zip in a folder of its own. Returns that folder."""
    folder = os.path.join(work, "fab", each["name"])
    with zipfile.ZipFile(os.path.join(zips, each["zip"])) as file:
        file.extractall(folder)
    return folder


def import_fab(fab, zips, work):
    grass = fab["grass"]
    folder = unpack(zips, grass, work)
    for kind, file in grass["maps"].items():
        import_map(os.path.join(folder, file), f"T_UK_{grass['name']}", kind, opengl=True)
    import_plants(grass, os.path.join(folder, grass["gltf"]), work, build_plant_material(grass))
    for each in fab["textures"]:
        folder = unpack(zips, each, work)
        for kind in each["maps"]:
            import_map(os.path.join(folder, f"{each['files']}_{kind}.jpg"), each["name"], kind, opengl=True)
    rail = fab["rail"]
    folder = unpack(zips, rail, work)
    for kind, file in rail["maps"].items():
        import_map(os.path.join(folder, file), "T_UK_Rail", kind, opengl=True)
    # About 23,000 triangles as scanned, and there are 3,000 of them along the road.
    mesh = import_model(os.path.join(folder, rail["gltf"]), rail["model"], "SM_UK_Rail", work, rail["scale"], build_rail_material(),
                        ((0.35, 1.0), (0.08, 0.35), (0.02, 0.12), (0.006, 0.045)))
    # VDSMotorwayDressing.cpp places it by these: posts at the start, beam along X, front towards +Y.
    size = mesh.get_bounding_box()
    if not (400.0 < size.max.x < 440.0 and -30.0 < size.min.x < 0.0 and 6.0 < size.max.y < 9.0 and size.min.y < -9.0):
        unreal.EditorAssetLibrary.delete_asset(f"{FOLDER}/SM_UK_Rail")
        raise RuntimeError(f"[UKMotorway] SM_UK_Rail lies the wrong way: {size.min} to {size.max}")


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

    picture = read("Colour", SAMPLER.SAMPLERTYPE_COLOR, -400)
    green = (picture, "RGB")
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
    # Fab's pictures hold their own cut-out.
    output((picture, "A") if plant.get("cutout") else (read("Alpha", SAMPLER.SAMPLERTYPE_MASKS, 400), "R"), PROPERTY.MP_OPACITY_MASK)
    return finish(mat)


def has(name):
    return unreal.EditorAssetLibrary.does_asset_exist(f"{FOLDER}/{name}")


def build_rail_material():
    mat = new_material("M_UK_Rail", folder=FOLDER)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)

    def read(kind, sampler, y):
        return texture(mat, unreal.load_asset(f"{FOLDER}/T_UK_Rail_{kind}"), sampler, None, -900, y)

    arm = read("ARM", SAMPLER.SAMPLERTYPE_MASKS, 200)
    # The scan repeats every 4 m, so each length is a little lighter or darker than the next.
    output(custom(mat, "Colour", OUTPUT.CMOT_FLOAT3, "return Map * lerp(1.15, 1.6, Own);",
                  {"Map": (read("BaseColor", SAMPLER.SAMPLERTYPE_COLOR, -200), "RGB"), "Own": expr(mat, "PerInstanceRandom", -900, 500)},
                  -400, -200), PROPERTY.MP_BASE_COLOR)
    output((read("Normal", SAMPLER.SAMPLERTYPE_NORMAL, 0), "RGB"), PROPERTY.MP_NORMAL)
    output((arm, "R"), PROPERTY.MP_AMBIENT_OCCLUSION)
    output((arm, "G"), PROPERTY.MP_ROUGHNESS)
    output(number(mat, 0.6, -400, 300), PROPERTY.MP_METALLIC)
    return finish(mat)


def scattered(mat, name, cell, chance, size, sideways, seed):
    """Where a mark's picture falls on the lanes: x and y run from 0 to 1 over a mark, and z is 1 on one and 0 elsewhere.

    One lane's length is cut into cells, and some cells hold one mark, clear of the cell's ends.
    """
    return custom(mat, name, OUTPUT.CMOT_FLOAT3, f"""
float Across = Place.y < 1045.0 ? -Place.y : Place.y - 2090.0;
float Lane = floor((Across + 720.0) / 360.0);
if (Lane < 0.0 || Lane > 3.0) return float3(0.0, 0.0, 0.0);
float Cell = floor(Place.x / {cell});
float Key = Cell * 4.0 + Lane + (Place.y < 1045.0 ? 0.0 : 0.5) + {seed};
float4 Chance = frac(sin(float4(Key * 12.99, Key * 39.35, Key * 73.16, Key * 27.17)) * 4375.85);
float2 Size = float2({size[0]}, {size[1]}) * lerp(0.6, 1.3, Chance.y);
float2 Middle = float2(lerp(Size.x, {cell} - Size.x, Chance.z), Lane * 360.0 - 540.0 + (Chance.w - 0.5) * {sideways});
float2 Spot = (float2(Place.x - Cell * {cell}, Across) - Middle) / Size + 0.5;
bool Inside = all(Spot > 0.0) && all(Spot < 1.0) && Chance.x < {chance};
return float3(Spot, Inside ? 1.0 : 0.0);""", {"Place": expr(mat, "WorldPosition", -1700, seed * 100)}, -1400, seed * 100)


def marked_wear(mat, patches):
    """Traffic's wear, with scanned oil stains and cracks where they have been imported."""
    worn = traffic_wear(mat, patches)
    if not (has("T_UK_Oil_BaseColor") and has("T_UK_Crack_Cavity") and has("T_UK_Crack_Opacity")):
        return worn
    oil_at = scattered(mat, "Oil place", 1900.0, 0.35, (200.0, 100.0), 60.0, 1)
    crack_at = scattered(mat, "Crack place", 1700.0, 0.25, (260.0, 65.0), 220.0, 7)

    def read(name, sampler, at, y):
        flat = expr(mat, "ComponentMask", -1250, y, r=True, g=True, b=False, a=False)
        link(at, flat, "")
        return texture(mat, unreal.load_asset(f"{FOLDER}/{name}"), sampler, flat, -1100, y)

    both = custom(mat, "Marks", OUTPUT.CMOT_FLOAT3, """
// The stain's picture is about 0.034 bright around the stain. The crack's hollows are darker than 0.70. They are only
// millimetres wide and average away a few metres off, so the broken surface around them is darkened too.
float Oil = OilAt.z * OilShape * saturate(1.0 - dot(OilMap, 0.3333) / 0.034) * 0.95;
float Crack = CrackAt.z * saturate(0.38 * CrackShape + saturate((0.70 - CrackMap) * 5.0) * 0.75);
return float3(1.0 - (1.0 - Worn.x) * (1.0 - Oil) * (1.0 - Crack), Worn.y + 0.2 * Oil, 0.0);""",
                  {"Worn": worn, "OilAt": oil_at, "CrackAt": crack_at,
                   "OilMap": (read("T_UK_Oil_BaseColor", SAMPLER.SAMPLERTYPE_COLOR, oil_at, 100), "RGB"),
                   "OilShape": (read("T_UK_Oil_Opacity", SAMPLER.SAMPLERTYPE_MASKS, oil_at, 300), "R"),
                   "CrackMap": (read("T_UK_Crack_Cavity", SAMPLER.SAMPLERTYPE_MASKS, crack_at, 700), "R"),
                   "CrackShape": (read("T_UK_Crack_Opacity", SAMPLER.SAMPLERTYPE_MASKS, crack_at, 900), "R")}, -800, 100)
    return both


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


def build_ground(name, maps, mean, near, far, keep, turned=True):
    """Ground or concrete from the game's own textures, recoloured and with its repeats broken up.

    The texture is read twice, the second time larger and, for what has no grain, turned. Patches decide which one shows.
    A third, very large reading varies the colour between near and far, at Low effects too. mean is how bright the texture
    is on average, and keep is how much of its own hue stays.
    """
    mat = new_material(name, folder=FOLDER)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    uv = expr(mat, "TextureCoordinate", -1500, 0)
    other = custom(mat, "Turned", OUTPUT.CMOT_FLOAT2, ("return float2(UV.x * 0.31 - UV.y * 0.24, UV.x * 0.24 + UV.y * 0.31) + 0.37;" if turned
                                                            else "return UV * 0.43 + 0.37;"),
                   {"UV": uv}, -1300, 200)
    patches = world_noise(mat, 1300.0, -900, 700)
    wide = custom(mat, "Wide", OUTPUT.CMOT_FLOAT2, "return float2(UV.x * 0.047 + UV.y * 0.021, UV.y * 0.047 - UV.x * 0.021);", {"UV": uv}, -1300, 400)

    def read(kind, sampler, at, y):
        tex = unreal.load_asset(f"{maps}_{kind}")
        if not tex:
            raise RuntimeError(f"[UKMotorway] Missing {maps}_{kind}")
        return texture(mat, tex, sampler, at, -1000, y)

    output(custom(mat, "Colour", OUTPUT.CMOT_FLOAT3, f"""
float3 Both = lerp(Map, Far, saturate(0.5 + 1.2 * Patches));
float Light = lerp(1.0, dot(Both, float3(0.3, 0.59, 0.11)) / {mean}, 0.75);
float3 Tone = lerp(float3{near}, float3{far}, saturate(0.5 + 1.5 * (dot(Broad, float3(0.3, 0.59, 0.11)) / {mean} - 1.0) + 0.3 * Patches));
return lerp(Tone * Light, Both, {keep}) * (1.0 + 0.12 * Patches);""",
                  {"Map": (read("BaseColor", SAMPLER.SAMPLERTYPE_COLOR, uv, -400), "RGB"),
                   "Far": (read("BaseColor", SAMPLER.SAMPLERTYPE_COLOR, other, -200), "RGB"), "Patches": patches,
                   "Broad": (read("BaseColor", SAMPLER.SAMPLERTYPE_COLOR, wide, 900), "RGB")},
                  -400, -300), PROPERTY.MP_BASE_COLOR)
    output((read("Normal", SAMPLER.SAMPLERTYPE_NORMAL, uv, 0), "RGB"), PROPERTY.MP_NORMAL)
    output((read("Roughness", SAMPLER.SAMPLERTYPE_MASKS, uv, 300), "R"), PROPERTY.MP_ROUGHNESS)
    output(number(mat, 0.25, -400, 500), PROPERTY.MP_SPECULAR)
    return finish(mat)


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
    if len(arguments) not in (1, 2):
        raise RuntimeError("[UKMotorway] Give the folder that Get-UKSources.ps1 filled, and if you have them, the one with the Fab zips.")
    source = arguments[0]
    with open(os.path.join(HERE, "sources.json"), encoding="utf-8") as file:
        sources = json.load(file)
    importing = "--materials" not in sys.argv
    if importing:
        for each in sources["textures"]:
            for kind in each["maps"]:
                import_map(os.path.join(source, f"{each['name']}_{kind}.jpg"), each["name"], kind)
        for plant in sources["plants"]:
            for kind in ("Colour", "Alpha", "Normal", "ARM") + (("Dry",) if plant.get("dry") else ()):
                import_map(os.path.join(source, f"T_UK_{plant['name']}_{kind}.jpg"), f"T_UK_{plant['name']}", kind)
    for plant in sources["plants"]:
        material = build_plant_material(plant)
        if importing:
            import_plants(plant, os.path.join(source, plant["id"], f"{plant['id']}.gltf"), source, material)
    build_paint()
    # British verge grass: olive, drier in places.
    build_ground("M_UK_Grass_Ground", "/Game/Textures/T_Grass", 0.125, (0.045, 0.105, 0.045), (0.070, 0.118, 0.048), 0.05)
    # The concrete's texture is tan, and British barriers and bridges are grey.
    build_ground("M_UK_Concrete", "/Game/Textures/T_Concrete", 0.237, (0.21, 0.22, 0.225), (0.27, 0.275, 0.27), 0.15, turned=False)
    if importing and len(arguments) == 2:
        import_fab(sources["fab"], arguments[1], source)
    if not importing and has("T_UK_Rail_BaseColor"):
        build_rail_material()
    if not importing and has("T_UK_WildGrass_Colour"):
        build_plant_material(sources["fab"]["grass"])
    # Worn British asphalt is about 0.11 bright (an estimate, to be judged in the game). Fab's picture is about 0.09 and
    # brownish, and covers 2 m. Poly Haven's is about 0.22 and covers 4 m.
    fab = has("T_UK_FabAsphalt_BaseColor")
    look = ({"maps": f"{FOLDER}/T_UK_FabAsphalt", "dry": (1.0, 1.15, 1.42), "wetted": (0.47, 0.54, 0.66), "tiles": 2.0} if fab else
            {"maps": f"{FOLDER}/T_UK_Asphalt", "dry": (0.47, 0.50, 0.53), "wetted": (0.22, 0.235, 0.25)})
    if not wire_city_world.build_asphalt_with_wetness("M_UK_Asphalt", FOLDER, wear=marked_wear, **look):
        raise RuntimeError("[UKMotorway] The road surface was not saved.")
    unreal.log("[UKMotorway] Done: every texture, mesh and material is saved.")


if __name__ == "__main__":
    main()
