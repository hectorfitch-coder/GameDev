"""
make_people_faces.py

Gives pedestrians and drivers real faces, from the same Epic pack (City Sample Crowd) their bodies come from.
Without these files the game draws a plain ball for a head, as before.

For each person in PEOPLE it makes, in /Game/VDSPeople:
  SK_VDS_Face_<id>   a copy of the pack's face that is never drawn at more than level of detail MIN_LOD
  SM_VDS_Hair_<id>   a copy of the pack's simplest hair for that face
  MI_VDS_Skin_<id>   the body's skin in that face's colour
The pack itself is only read, because its folder is shared by every copy of the project.

They are made from a Fab pack, so they must never go in Git: run this once in each project folder, or copy the files.
  UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/make_people_faces.py" -unattended -nop4 -nosplash -dx11 -AllowCommandletRendering -EnablePlugins=EditorScriptingUtilities

It worked if the log ends with "finished, 4 made, 0 failed". It is safe to run again. A second run also shows whether the first one's settings were kept ("lowest level before").
The cooker still writes the levels below MIN_LOD into a package, unless it is given
-dpcvars=r.SkeletalMesh.StripMinLodDataDuringCooking=1.
"""

import unreal

PACK = "/Game/CitySampleCrowd/Character"
OUT = "/Game/VDSPeople"
MIN_LOD = 3
BODIES = {
    "Male": f"{PACK}/Male/NormalWeight/Meshes/m_tal_nrw_body",
    "Female": f"{PACK}/Female/NormalWeight/Meshes/f_tal_nrw_body",
}
# Keep in step with VDSFindFace in VDSPeopleFaces.cpp.
PEOPLE = [
    ("Male", "m_001", "Hair_S_AfroFade_Helmet_LOD5"),
    ("Male", "m_002", "Hair_S_CurlyFade_Helmet_LOD5"),
    ("Female", "f_003", "Hair_S_LowPonytail_Helmet_LOD5"),
    ("Female", "f_005", "Hair_M_BobCurly_Helmet_LOD5"),
]
CELL = "AtlasSelector"  # which square of the pack's 4 by 4 skin picture a material uses
USES_CELL = "UseAtlasSelection"

ASSETS = unreal.EditorAssetLibrary
MATERIALS = unreal.MaterialEditingLibrary
SKELETAL = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)


class Failed(Exception):
    pass


def log(text):
    unreal.log(f"[VDS] faces: {text}")


def load(path):
    asset = ASSETS.load_asset(path) if ASSETS.does_asset_exist(path) else None
    if not asset:
        raise Failed(f"{path} is missing")
    return asset


def copy_of(source, name):
    """This project's own copy of a pack asset, made only if it is not there yet."""
    path = f"{OUT}/{name}"
    if ASSETS.does_asset_exist(path):
        return load(path)
    load(source)
    asset = ASSETS.duplicate_asset(source, path)
    if not asset:
        raise Failed(f"{source} could not be copied to {path}")
    return asset


def save(asset):
    if not ASSETS.save_loaded_asset(asset, only_if_is_dirty=False):
        raise Failed(f"{asset.get_path_name()} could not be saved")


def lowest_level(mesh):
    return mesh.get_editor_property("min_lod").get_editor_property("default")


def slots(mesh):
    return [(str(s.get_editor_property("material_slot_name")), s.get_editor_property("material_interface"))
            for s in mesh.get_editor_property("materials")]


def name_of(asset):
    return asset.get_name() if asset else "none"


def describe(material):
    """The skin picture settings of a material, for the log and for matching a body to a face."""
    if not isinstance(material, unreal.MaterialInstanceConstant):
        return None, None
    cell = uses = None
    if CELL in [str(n) for n in MATERIALS.get_scalar_parameter_names(material)]:
        cell = MATERIALS.get_material_instance_scalar_parameter_value(material, CELL)
    if USES_CELL in [str(n) for n in MATERIALS.get_static_switch_parameter_names(material)]:
        uses = MATERIALS.get_material_instance_static_switch_parameter_value(material, USES_CELL)
    return cell, uses


def make_face(kind, who):
    mesh = copy_of(f"{PACK}/{kind}/{who}/Face/{who}_nrw_FaceMesh", f"SK_VDS_Face_{who}")
    before = lowest_level(mesh)
    # The pack's shared level settings would put their own lowest level back at every load.
    mesh.set_editor_property("lod_settings", None)
    level = unreal.PerPlatformInt()
    level.set_editor_property("default", MIN_LOD)
    mesh.set_editor_property("min_lod", level)
    # It moves the face's muscles, which these people do not use.
    mesh.set_editor_property("post_process_anim_blueprint", None)

    levels = SKELETAL.get_lod_count(mesh)
    if levels <= MIN_LOD:
        raise Failed(f"{who}'s face has only {levels} levels of detail")
    if lowest_level(mesh) != MIN_LOD:
        raise Failed(f"{who}'s lowest level would not change")
    save(mesh)

    used = slots(mesh)
    log(f"{who}: lowest level before {before}, now {MIN_LOD}, of {levels}")
    for lod in range(MIN_LOD, levels):
        sections = [used[SKELETAL.get_lod_material_slot(mesh, lod, s)] for s in range(SKELETAL.get_num_sections(mesh, lod))]
        log(f"{who} level {lod}: {SKELETAL.get_num_verts(mesh, lod)} vertices, " + ", ".join(f"{slot}={name_of(m)}" for slot, m in sections))
    return [material for _, material in used]


def make_skin(kind, who, face_materials):
    """The pack's own body skin for this person if it has one, else the shared body skin moved to the face's square."""
    face = [describe(m) for m in face_materials if "head" in name_of(m).lower()]
    shared = slots(load(BODIES[kind]))[0][1]
    own = f"{PACK}/{kind}/{who}/Materials/M_BodySynthesized"
    parent = load(own) if ASSETS.does_asset_exist(own) else shared
    cell, uses = describe(parent)
    log(f"{who} skin: face (square, in use) {face}; body {name_of(parent)} from {'their own folder' if parent is not shared else 'the shared body'} ({cell}, {uses})")

    path = f"{OUT}/MI_VDS_Skin_{who}"
    if ASSETS.does_asset_exist(path):
        skin = load(path)
    else:
        skin = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            f"MI_VDS_Skin_{who}", OUT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        if not skin:
            raise Failed(f"{path} could not be made")
    MATERIALS.set_material_instance_parent(skin, parent)

    wanted = {c for c, used in face if c is not None and used is not False}
    if parent is shared and len(wanted) == 1 and cell is not None and uses is not False:
        MATERIALS.set_material_instance_scalar_parameter_value(skin, CELL, wanted.pop())
    elif parent is shared:
        unreal.log_warning(f"[VDS] faces: {who}'s body keeps the shared skin: compare neck and hands in a picture")
    MATERIALS.update_material_instance(skin)
    save(skin)


def main():
    failed = 0
    for kind, who, hair in PEOPLE:
        try:
            make_skin(kind, who, make_face(kind, who))
            save(copy_of(f"{PACK}/{kind}/{who}/Hair/Helmets/{hair}", f"SM_VDS_Hair_{who}"))
            log(f"{who}: done")
        except Exception as problem:  # one person's trouble must not stop the others
            failed += 1
            unreal.log_error(f"[VDS] faces: {who}: {type(problem).__name__}: {problem}")
    log(f"finished, {len(PEOPLE) - failed} made, {failed} failed")
    return failed


if __name__ == "__main__":
    main()
