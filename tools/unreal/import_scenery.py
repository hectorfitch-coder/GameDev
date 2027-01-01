"""
import_scenery.py

Unreal Engine 5.9 Editor Python script: makes the trees that stand beside the road from pictures with alpha, and the
wall of the far-off towers.

The folder given holds the PNGs and trees.json, which lists up to three of them in the order A, B, C:

    {"trees": [{"file": "oak.png", "height_m": 14.0, "width_m": 9.0}]}

If the folder also holds facade.png (from make_facade.py, alpha marking the lit windows), it makes the towers' wall.

The trunk is taken to meet the ground at the middle of the picture's bottom edge, so crop the pictures closely.

It makes, under /Game/Scenery only:
  - T_VDS_Tree_A, _B, _C     the pictures
  - M_VDS_Foliage            one masked, two-sided foliage material, lit mostly from above
  - MI_VDS_Tree_A, _B, _C    the material with each picture
  - SM_VDS_Tree_A, _B, _C    two crossed cards of the given size, with the base at the origin
  - T_VDS_Facade             the wall picture
  - M_VDS_Facade             the wall, laid on by position so that it does not stretch, with Tint, Offset and Glow
  - M_VDS_FarLamp            the lamps of the far carriageway's cars, unlit, with GlowColor and GlowStrength

Run headless via:
  UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/import_scenery.py <folder>" -unattended -nop4 -nosplash -dx11 -AllowCommandletRendering
"""

import json
import os
import sys

import unreal

DEST = "/Game/Scenery"
MATERIAL_NAME = "M_VDS_Foliage"
NAMES = ["A", "B", "C"]
CLIP = 0.33
# The arena keeps trees clear of the road on the assumption that none reaches further than 9 m at 1.25 size.
MAX_WIDTH_M = 14.4
FACADE_NAME = "M_VDS_Facade"
LAMP_NAME = "M_VDS_FarLamp"
FACADE_TILE_CM = 2800.0  # eight windows each way

ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MAT_LIB = unreal.MaterialEditingLibrary
EDITOR_LIB = unreal.EditorAssetLibrary


def read_trees(folder):
    """The listed trees, each checked before anything is made."""
    with open(os.path.join(folder, "trees.json"), encoding="utf-8") as handle:
        trees = json.load(handle)["trees"]
    if not 1 <= len(trees) <= len(NAMES):
        raise RuntimeError(f"[VDSScenery] trees.json must list 1 to {len(NAMES)} trees")

    checked = []
    for entry in trees:
        path = os.path.join(folder, entry["file"])
        with open(path, "rb") as handle:
            data = handle.read()
        # Colour types 4 and 6 carry alpha, and a tRNS chunk gives it to the others.
        if data[:8] != b"\x89PNG\r\n\x1a\n" or (data[25] not in (4, 6) and b"tRNS" not in data):
            raise RuntimeError(f"[VDSScenery] {path} is not a PNG with alpha")
        height = float(entry["height_m"])
        width = float(entry["width_m"])
        if height <= 0.0 or width <= 0.0:
            raise RuntimeError(f"[VDSScenery] {entry['file']}: height_m and width_m must be above zero")
        if width > MAX_WIDTH_M:
            unreal.log_warning(f"[VDSScenery] {entry['file']} is wider than {MAX_WIDTH_M} m and may overhang more than allowed for")
        checked.append((path, height * 100.0, width * 100.0))
    return checked


def save(asset_path):
    if not EDITOR_LIB.save_asset(asset_path, only_if_is_dirty=False):
        raise RuntimeError(f"[VDSScenery] Could not save {asset_path}")
    unreal.log(f"[VDSScenery] Saved {asset_path}")


def import_texture_asset(disk_path, asset_name):
    """An sRGB colour picture under DEST. The caller sets the rest and saves it."""
    task = unreal.AssetImportTask()
    task.filename = disk_path
    task.destination_path = DEST
    task.destination_name = asset_name
    task.automated = True
    task.replace_existing = True
    task.save = False
    ASSET_TOOLS.import_asset_tasks([task])

    asset_path = f"{DEST}/{asset_name}"
    texture = unreal.load_asset(asset_path)
    if not texture:
        raise RuntimeError(f"[VDSScenery] Could not import {disk_path}")
    texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    texture.set_editor_property("srgb", True)
    return texture


def import_texture(disk_path, asset_name):
    """A tree's picture."""
    texture = import_texture_asset(disk_path, asset_name)
    # So that leaves at one edge do not show along the other.
    texture.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    try:
        # Keeps the leaves from thinning out in the small mips.
        texture.set_editor_property("do_scale_mips_for_alpha_coverage", True)
        texture.set_editor_property("alpha_coverage_thresholds", unreal.Vector4(0.0, 0.0, 0.0, CLIP))
    except Exception as error:
        unreal.log_warning(f"[VDSScenery] Alpha coverage not set on {asset_name}: {error}")
    save(f"{DEST}/{asset_name}")
    return texture


def build_material(default_texture):
    asset_path = f"{DEST}/{MATERIAL_NAME}"
    material = unreal.load_asset(asset_path) if EDITOR_LIB.does_asset_exist(asset_path) else None
    if material:
        MAT_LIB.delete_all_material_expressions(material)
    else:
        material = ASSET_TOOLS.create_asset(MATERIAL_NAME, DEST, unreal.Material, unreal.MaterialFactoryNew())

    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("opacity_mask_clip_value", CLIP)
    # The normal below is in world space, so the back of a card is lit as the front is.
    material.set_editor_property("tangent_space_normal", False)
    material.set_editor_property("used_with_instanced_static_meshes", True)

    def make(kind, x, y):
        return MAT_LIB.create_material_expression(material, kind, x, y)

    def constant(value, x, y):
        node = make(unreal.MaterialExpressionConstant, x, y)
        node.set_editor_property("r", value)
        return node

    picture = make(unreal.MaterialExpressionTextureSampleParameter2D, -700, -200)
    picture.set_editor_property("parameter_name", "Picture")
    picture.set_editor_property("texture", default_texture)
    MAT_LIB.connect_material_property(picture, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    MAT_LIB.connect_material_property(picture, "A", unreal.MaterialProperty.MP_OPACITY_MASK)

    # Light through the leaves.
    through = make(unreal.MaterialExpressionMultiply, -350, 80)
    MAT_LIB.connect_material_expressions(picture, "RGB", through, "A")
    MAT_LIB.connect_material_expressions(constant(0.45, -560, 120), "", through, "B")
    MAT_LIB.connect_material_property(through, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

    # Normals bent upwards, so that the cards do not light up and darken like boards.
    facing = make(unreal.MaterialExpressionVertexNormalWS, -700, 260)
    up = make(unreal.MaterialExpressionConstant3Vector, -700, 340)
    up.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 1.0, 0.0))
    bend = make(unreal.MaterialExpressionLinearInterpolate, -450, 280)
    MAT_LIB.connect_material_expressions(facing, "", bend, "A")
    MAT_LIB.connect_material_expressions(up, "", bend, "B")
    MAT_LIB.connect_material_expressions(constant(0.8, -700, 420), "", bend, "Alpha")
    normal = make(unreal.MaterialExpressionNormalize, -250, 280)
    MAT_LIB.connect_material_expressions(bend, "", normal, "")
    MAT_LIB.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)

    MAT_LIB.connect_material_property(constant(0.9, -350, 460), "", unreal.MaterialProperty.MP_ROUGHNESS)
    MAT_LIB.connect_material_property(constant(0.1, -350, 540), "", unreal.MaterialProperty.MP_SPECULAR)

    MAT_LIB.layout_material_expressions(material)
    MAT_LIB.recompile_material(material)
    save(asset_path)
    return material


def build_instance(name, parent, texture):
    asset_path = f"{DEST}/{name}"
    instance = unreal.load_asset(asset_path) if EDITOR_LIB.does_asset_exist(asset_path) else None
    if not instance:
        instance = ASSET_TOOLS.create_asset(name, DEST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    MAT_LIB.set_material_instance_parent(instance, parent)
    MAT_LIB.set_material_instance_texture_parameter_value(instance, "Picture", texture)
    save(asset_path)
    return instance


def build_cards(name, material, height, width):
    """Two upright cards crossing at right angles, their bottom edges through the origin."""
    asset_path = f"{DEST}/{name}"
    if not EDITOR_LIB.does_asset_exist(asset_path):
        # A copy of the engine's plane gives an asset to fill; the original is only read.
        if not EDITOR_LIB.duplicate_asset("/Engine/BasicShapes/Plane", asset_path):
            raise RuntimeError(f"[VDSScenery] Could not make {asset_path}")
    mesh = unreal.load_asset(asset_path)

    description = mesh.create_static_mesh_description()
    group = description.create_polygon_group()
    description.set_polygon_group_material_slot_name(group, "Foliage")

    half = width * 0.5
    for along_x, along_y in ((1.0, 0.0), (0.0, 1.0)):
        corners = []
        # Each corner is (across, up); the top of the picture is at V = 0.
        for across, rise in ((-1.0, 0.0), (1.0, 0.0), (1.0, 1.0), (-1.0, 1.0)):
            vertex = description.create_vertex()
            description.set_vertex_position(vertex, unreal.Vector(along_x * across * half, along_y * across * half, rise * height))
            corner = description.create_vertex_instance(vertex)
            description.set_vertex_instance_uv(corner, unreal.Vector2D((across + 1.0) * 0.5, 1.0 - rise), 0)
            corners.append(corner)
        description.create_triangle(group, [corners[0], corners[1], corners[2]])
        description.create_triangle(group, [corners[0], corners[2], corners[3]])

    # Not the fast build, which would leave nothing to save.
    mesh.build_from_static_mesh_descriptions([description], build_simple_collision=False, fast_build=False)
    mesh.set_material(0, material)
    save(asset_path)


def import_facade_texture(disk_path):
    texture = import_texture_asset(disk_path, "T_VDS_Facade")
    texture.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
    texture.set_editor_property("address_y", unreal.TextureAddress.TA_WRAP)
    # A plain average, with no sharpening, so that the far mipmaps stay calm.
    texture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    save(f"{DEST}/T_VDS_Facade")
    return texture


def build_facade_material(picture_texture):
    """Lit, opaque. The picture is laid on the walls by world position; roofs are plain concrete."""
    asset_path = f"{DEST}/{FACADE_NAME}"
    material = unreal.load_asset(asset_path) if EDITOR_LIB.does_asset_exist(asset_path) else None
    if material:
        MAT_LIB.delete_all_material_expressions(material)
    else:
        material = ASSET_TOOLS.create_asset(FACADE_NAME, DEST, unreal.Material, unreal.MaterialFactoryNew())

    def make(kind, x, y):
        return MAT_LIB.create_material_expression(material, kind, x, y)

    def constant(value, x, y):
        node = make(unreal.MaterialExpressionConstant, x, y)
        node.set_editor_property("r", value)
        return node

    def colour(r, g, b, x, y):
        node = make(unreal.MaterialExpressionConstant3Vector, x, y)
        node.set_editor_property("constant", unreal.LinearColor(r, g, b, 1.0))
        return node

    def mask(source, channels, x, y):
        node = make(unreal.MaterialExpressionComponentMask, x, y)
        for channel in "rgba":
            node.set_editor_property(channel, channel in channels)
        MAT_LIB.connect_material_expressions(source, "", node, "")
        return node

    def join(kind, a, b, x, y, a_out="", b_out=""):
        node = make(kind, x, y)
        MAT_LIB.connect_material_expressions(a, a_out, node, "A")
        MAT_LIB.connect_material_expressions(b, b_out, node, "B")
        return node

    def parameter(name, value, x, y):
        kind = unreal.MaterialExpressionScalarParameter if isinstance(value, float) else unreal.MaterialExpressionVectorParameter
        node = make(kind, x, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", value)
        return node

    position = make(unreal.MaterialExpressionWorldPosition, -1500, -300)
    normal = make(unreal.MaterialExpressionVertexNormalWS, -1500, 100)
    # Along the wall: X on the walls that face along Y, and Y on those that face along X.
    facing = make(unreal.MaterialExpressionAbs, -1300, 100)
    MAT_LIB.connect_material_expressions(mask(normal, "rg", -1400, 160), "", facing, "")
    swapped = join(unreal.MaterialExpressionAppendVector, mask(facing, "g", -1200, 80), mask(facing, "r", -1200, 150), -1050, 100)
    along = join(unreal.MaterialExpressionDotProduct, mask(position, "rg", -1300, -300), swapped, -900, -200)
    down = join(unreal.MaterialExpressionMultiply, mask(position, "b", -1300, -120), constant(-1.0, -1300, -40), -1100, -100)
    place = join(unreal.MaterialExpressionAppendVector, along, down, -750, -160)
    tiled = join(unreal.MaterialExpressionDivide, place, constant(FACADE_TILE_CM, -750, -60), -600, -140)
    offset = parameter("Offset", unreal.LinearColor(0.0, 0.0, 0.0, 0.0), -750, 20)
    uv = join(unreal.MaterialExpressionAdd, tiled, mask(offset, "rg", -600, 20), -450, -100)

    picture = make(unreal.MaterialExpressionTextureSampleParameter2D, -300, -160)
    picture.set_editor_property("parameter_name", "Picture")
    picture.set_editor_property("texture", picture_texture)
    MAT_LIB.connect_material_expressions(uv, "", picture, "UVs")

    # 1 on a roof, 0 on a wall.
    roof = make(unreal.MaterialExpressionSaturate, -600, 260)
    steep = join(unreal.MaterialExpressionSubtract, mask(normal, "b", -900, 260), constant(0.5, -900, 340), -750, 280)
    sharp = join(unreal.MaterialExpressionMultiply, steep, constant(4.0, -750, 380), -680, 300)
    MAT_LIB.connect_material_expressions(sharp, "", roof, "")

    tint = parameter("Tint", unreal.LinearColor(1.0, 1.0, 1.0, 1.0), -100, -360)
    walls = make(unreal.MaterialExpressionLinearInterpolate, 100, -180)
    MAT_LIB.connect_material_expressions(picture, "RGB", walls, "A")
    MAT_LIB.connect_material_expressions(colour(0.16, 0.15, 0.14, -100, 40), "", walls, "B")
    MAT_LIB.connect_material_expressions(roof, "", walls, "Alpha")
    base = join(unreal.MaterialExpressionMultiply, walls, tint, 300, -200)
    MAT_LIB.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # The lit windows.
    lit = join(unreal.MaterialExpressionMultiply, picture, colour(1.0, 0.66, 0.32, -100, 140), 100, 40, a_out="A")
    glowing = join(unreal.MaterialExpressionMultiply, lit, parameter("Glow", 0.0, 100, 160), 250, 60)
    off_roof = make(unreal.MaterialExpressionOneMinus, 250, 240)
    MAT_LIB.connect_material_expressions(roof, "", off_roof, "")
    emissive = join(unreal.MaterialExpressionMultiply, glowing, off_roof, 420, 100)
    MAT_LIB.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # Dull, so that nothing sparkles from far off.
    MAT_LIB.connect_material_property(constant(0.75, 300, 280), "", unreal.MaterialProperty.MP_ROUGHNESS)
    MAT_LIB.connect_material_property(constant(0.25, 300, 360), "", unreal.MaterialProperty.MP_SPECULAR)

    MAT_LIB.layout_material_expressions(material)
    MAT_LIB.recompile_material(material)
    save(asset_path)


def build_lamp_material():
    """Unlit and marked for instances, without which a packaged game draws them in the default grey."""
    asset_path = f"{DEST}/{LAMP_NAME}"
    material = unreal.load_asset(asset_path) if EDITOR_LIB.does_asset_exist(asset_path) else None
    if material:
        MAT_LIB.delete_all_material_expressions(material)
    else:
        material = ASSET_TOOLS.create_asset(LAMP_NAME, DEST, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("used_with_instanced_static_meshes", True)

    colour = MAT_LIB.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -500, 0)
    colour.set_editor_property("parameter_name", "GlowColor")
    colour.set_editor_property("default_value", unreal.LinearColor(1.0, 0.92, 0.8, 1.0))
    strength = MAT_LIB.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -500, 220)
    strength.set_editor_property("parameter_name", "GlowStrength")
    strength.set_editor_property("default_value", 1.0)
    glow = MAT_LIB.create_material_expression(material, unreal.MaterialExpressionMultiply, -250, 60)
    MAT_LIB.connect_material_expressions(colour, "", glow, "A")
    MAT_LIB.connect_material_expressions(strength, "", glow, "B")
    MAT_LIB.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MAT_LIB.recompile_material(material)
    save(asset_path)


def main(folder):
    trees = read_trees(folder)
    if not EDITOR_LIB.does_directory_exist(DEST):
        EDITOR_LIB.make_directory(DEST)

    textures = [import_texture(path, f"T_VDS_Tree_{NAMES[i]}") for i, (path, _, _) in enumerate(trees)]
    parent = build_material(textures[0])
    for i, (_, height, width) in enumerate(trees):
        instance = build_instance(f"MI_VDS_Tree_{NAMES[i]}", parent, textures[i])
        build_cards(f"SM_VDS_Tree_{NAMES[i]}", instance, height, width)
    unreal.log(f"[VDSScenery] Made {len(trees)} trees under {DEST}")

    build_lamp_material()

    facade = os.path.join(folder, "facade.png")
    if os.path.isfile(facade):
        build_facade_material(import_facade_texture(facade))
        unreal.log(f"[VDSScenery] Made the tower wall {DEST}/{FACADE_NAME}")


if __name__ == "__main__":
    if len(sys.argv) < 2 or not os.path.isdir(sys.argv[1]):
        raise RuntimeError("[VDSScenery] Give the folder holding the pictures and trees.json")
    main(os.path.abspath(sys.argv[1]))
