"""
import_scenery.py

Unreal Engine 5.9 Editor Python script: makes the trees that stand beside the road from pictures with alpha.

The folder given holds the PNGs and trees.json, which lists up to three of them in the order A, B, C:

    {"trees": [{"file": "oak.png", "height_m": 14.0, "width_m": 9.0}]}

The trunk is taken to meet the ground at the middle of the picture's bottom edge, so crop the pictures closely.

It makes, under /Game/Scenery only:
  - T_VDS_Tree_A, _B, _C     the pictures
  - M_VDS_Foliage            one masked, two-sided foliage material, lit mostly from above
  - MI_VDS_Tree_A, _B, _C    the material with each picture
  - SM_VDS_Tree_A, _B, _C    two crossed cards of the given size, with the base at the origin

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


def import_texture(disk_path, asset_name):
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
    # So that leaves at one edge do not show along the other.
    texture.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    try:
        # Keeps the leaves from thinning out in the small mips.
        texture.set_editor_property("do_scale_mips_for_alpha_coverage", True)
        texture.set_editor_property("alpha_coverage_thresholds", unreal.Vector4(0.0, 0.0, 0.0, CLIP))
    except Exception as error:
        unreal.log_warning(f"[VDSScenery] Alpha coverage not set on {asset_name}: {error}")
    save(asset_path)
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


if __name__ == "__main__":
    if len(sys.argv) < 2 or not os.path.isdir(sys.argv[1]):
        raise RuntimeError("[VDSScenery] Give the folder holding the pictures and trees.json")
    main(os.path.abspath(sys.argv[1]))
