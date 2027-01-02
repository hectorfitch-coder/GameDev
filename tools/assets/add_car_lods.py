"""
add_car_lods.py

Gives the undamaged traffic cars simpler meshes for distance, made by Unreal's own mesh reduction
(StaticMeshEditorSubsystem.set_lods). Without them, a car 150 m away costs as much as one beside the player wherever
Nanite is not available, which means everything that runs in DX11.

It works on the bodies and wheels in /Game/VDSVehicles that wire_city_sample_vehicles.py made. LOD 0 keeps every
triangle, because the game copies it into a car at its first hit. A mesh that already has several levels, as the glass
does, is left as it is, so the script is safe to run again.

The meshes come from a Fab pack and are not in Git, so run this once in each project folder:
  UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript="<path>/add_car_lods.py" -unattended -nop4 -nosplash -dx11 -AllowCommandletRendering

A save changes the files that /Game/VDSVehicles points to: if that folder is a link to another project, give this one
its own copy first.

To compare in the game, vds.CarDistanceLevels 0 draws the cars in full at any distance. It is read when a car is made.

Optional environment variables:
  VDS_LOD_MESHES=SM_VDS_Car,SM_VDS_Van    only these meshes
  VDS_LOD_REMOVE=1                        take the made levels away again
"""

import os

import unreal

SOURCE_DIR = "/Game/VDSVehicles"
# Share of LOD 0's triangles, and the screen size below which the level is used. For a car of CAR_RADIUS_CM at a
# 90 degree field of view and 16:9, the screen size is about 4.6 / metres: these change at about 23, 58 and 130 m.
LEVELS = [(0.35, 0.20), (0.12, 0.08), (0.05, 0.035)]
CAR_RADIUS_CM = 260.0
# A level whose triangle count misses its target by more than this factor is made again with a corrected share.
TOLERANCE = 1.3
ATTEMPTS = 3
# After the last attempt, a mesh with a level further from its target than this is not saved.
SAVE_TOLERANCE = 1.7
MADE_TAG = "VDSCarLevels"

MESHES = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
ASSETS = unreal.EditorAssetLibrary


def is_wanted(name):
    only = [n.strip() for n in os.environ.get("VDS_LOD_MESHES", "").split(",") if n.strip()]
    if only:
        return name in only
    return name.startswith("SM_VDS_") and not name.endswith("_Glass")


def screen_scale(mesh):
    """Wheels are small on screen at any distance: scaled so that they change where their car does."""
    return min(1.0, mesh.get_bounds().sphere_radius / CAR_RADIUS_CM)


def make_levels(mesh, shares):
    scale = screen_scale(mesh)
    settings = [unreal.StaticMeshReductionSettings(1.0, 1.0)]  # applied to LOD 0: keep everything
    settings += [unreal.StaticMeshReductionSettings(share, size * scale) for share, (_, size) in zip(shares, LEVELS)]
    options = unreal.StaticMeshReductionOptions(auto_compute_lod_screen_size=False, reduction_settings=settings)
    return MESHES.set_lods(mesh, options) == len(settings)


def triangles(mesh):
    return [mesh.get_num_triangles(i) for i in range(MESHES.get_lod_count(mesh))]


def full_detail(mesh):
    """LOD 0 as the game's damage reads it: each section's triangles and vertices, in order."""
    def rounded(vectors, digits):
        return [(round(v.x, digits), round(v.y, digits), round(v.z, digits)) for v in vectors]

    found = []
    for section in range(mesh.get_num_sections(0)):
        vertices, indices, normals, uvs, tangents = unreal.ProceduralMeshLibrary.get_section_from_static_mesh(mesh, 0, section)
        found.append({
            "vertices": rounded(vertices, 2),
            "triangles": list(indices),
            "normals": rounded(normals, 2),
            "uvs": [(round(uv.x, 4), round(uv.y, 4)) for uv in uvs],
            "tangents": rounded([t.tangent_x for t in tangents], 2),
        })
    return found


def differences(before, after):
    """Which parts of LOD 0 changed, and how many values, for the log."""
    if len(before) != len(after):
        return [f"{len(before)} sections became {len(after)}"]
    found = []
    for section, (old, new) in enumerate(zip(before, after)):
        for part in old:
            changed = abs(len(old[part]) - len(new[part])) + sum(a != b for a, b in zip(old[part], new[part]))
            if changed:
                found.append(f"section {section}: {changed} of {len(old[part])} {part}")
    return found


def add_levels(mesh):
    """Returns "made" or "failed". Saves only what came out right."""
    name = mesh.get_name()
    full = mesh.get_num_triangles(0)
    before = full_detail(mesh)
    # The game reads LOD 0 in main memory at a car's first hit, so it must never be streamed out.
    mesh.set_editor_property("never_stream", True)
    wanted = [full * share for share, _ in LEVELS]
    shares = [share for share, _ in LEVELS]
    # The reduction need not hit the share asked for, so the counts are measured, not assumed.
    for _ in range(ATTEMPTS):
        if not make_levels(mesh, shares):
            unreal.log_error(f"[VDS] {name}: Unreal made no levels")
            break
        counts = triangles(mesh)
        if len(counts) != len(LEVELS) + 1:
            unreal.log_error(f"[VDS] {name}: expected {len(LEVELS) + 1} levels, got {len(counts)}")
            break
        ratios = [count / want for count, want in zip(counts[1:], wanted)]
        if all(1.0 / TOLERANCE <= ratio <= TOLERANCE for ratio in ratios):
            break
        shares = [min(1.0, share / max(ratio, 1e-6)) for share, ratio in zip(shares, ratios)]

    counts = triangles(mesh)
    changes = differences(before, full_detail(mesh)) if before else ["nothing could be read"]
    on_target = len(counts) == len(LEVELS) + 1 and all(
        want / SAVE_TOLERANCE <= count <= want * SAVE_TOLERANCE for count, want in zip(counts[1:], wanted))
    if changes or not on_target:
        unreal.log_error(f"[VDS] {name}: NOT SAVED, triangles {counts}, wanted {[full] + [round(w) for w in wanted]}, changes to LOD 0: {changes or 'none'}")
        return "failed"

    ASSETS.set_metadata_tag(mesh, MADE_TAG, "1")
    if not ASSETS.save_loaded_asset(mesh, only_if_is_dirty=False):
        unreal.log_error(f"[VDS] {name}: could not be saved")
        return "failed"
    sizes = [round(size, 4) for size in MESHES.get_lod_screen_sizes(mesh)]
    unreal.log(f"[VDS] {name}: triangles {counts}, screen sizes {sizes}, sections {[mesh.get_num_sections(i) for i in range(len(counts))]}")
    return "made"


def remove_levels(mesh):
    mesh.set_editor_property("never_stream", False)
    ASSETS.remove_metadata_tag(mesh, MADE_TAG)
    if not MESHES.remove_lods(mesh) or not ASSETS.save_loaded_asset(mesh, only_if_is_dirty=False):
        return "failed"
    return "removed"


def main():
    remove = os.environ.get("VDS_LOD_REMOVE") == "1"
    results = {"made": [], "removed": [], "skipped": [], "failed": []}
    for path in sorted(ASSETS.list_assets(SOURCE_DIR, recursive=False)):
        name = path.split(".")[-1]
        if not is_wanted(name):
            continue
        mesh = ASSETS.load_asset(path)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        has_levels = MESHES.get_lod_count(mesh) > 1
        if remove:
            result = remove_levels(mesh) if has_levels and ASSETS.get_metadata_tag(mesh, MADE_TAG) == "1" else "skipped"
        else:
            result = "skipped" if has_levels else add_levels(mesh)
        results[result].append(name)
    for result, names in results.items():
        unreal.log(f"[VDS] Car LODs {result}: {len(names)} {', '.join(names)}")
    if results["failed"] or not any(results.values()):
        raise RuntimeError("Car LODs: not every mesh was done, see the log")


main()
