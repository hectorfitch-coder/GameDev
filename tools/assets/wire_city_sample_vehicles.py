"""
wire_city_sample_vehicles.py

Scans /Game/ for imported Fab City Sample Vehicles (or any other free vehicle
StaticMesh assets), duplicates the best match for each of the 5 Pileup Lab
categories into /Game/VDSVehicles/SM_VDS_<Category>, enables AllowCPUAccess
so UVDSDeformationComponent can read & crumple every vertex in real time, and
saves the assets locally (Git-ignored per Fab UE-Only EULA).

If no vehicle meshes are imported yet, prints clear 3-step Epic Games Launcher
instructions and exits cleanly with code 0.
"""

import os
import unreal

EDITOR_LIB = unreal.EditorAssetLibrary
REGISTRY = unreal.AssetRegistryHelpers.get_asset_registry()
DEST_DIR = "/Game/VDSVehicles"

SKIP_PREFIXES = (
    "/Game/Materials",
    "/Game/Textures",
    "/Game/Audio",
    "/Game/VDSVehicles",
)

CATEGORY_KEYWORDS = {
    "Car":   ("sedan", "coupe", "sport", "hatch", "car", "taxi", "gt"),
    "SUV":   ("suv", "jeep", "4x4", "crossover", "wagon", "pickup"),
    "Van":   ("van", "utility", "delivery", "panel"),
    "Bus":   ("bus", "coach", "shuttle", "transit"),
    "Lorry": ("lorry", "semi", "truck", "trailer", "cargo", "freight", "heavy"),
}

ALL_KEYWORDS = tuple(kw for kws in CATEGORY_KEYWORDS.values() for kw in kws) + ("veh",)


def find_candidate_static_meshes():
    ar_filter = unreal.ARFilter(
        package_paths=["/Game"],
        recursive_paths=True,
        class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "StaticMesh")],
    )
    assets = REGISTRY.get_assets(ar_filter)
    candidates = []
    for ad in assets:
        pkg = str(ad.package_name)
        if any(pkg.startswith(p) for p in SKIP_PREFIXES):
            continue
        name_l = str(ad.asset_name).lower()
        pkg_l = pkg.lower()
        # Exclude standalone wheels, tyres, glass panes, doors, interiors & props.
        if any(bad in name_l for bad in ("wheel", "tire", "tyre", "rim", "glass", "window", "door", "mirror", "seat", "interior", "debris", "prop", "license", "plate", "steering")):
            continue
        if any(kw in name_l or kw in pkg_l for kw in ALL_KEYWORDS):
            candidates.append(ad)
    return candidates


def pick_best_for_category(category: str, candidates):
    keywords = CATEGORY_KEYWORDS[category]
    best = None
    best_score = -1
    for ad in candidates:
        name_l = str(ad.asset_name).lower()
        pkg_l = str(ad.package_name).lower()
        score = 0
        for idx, kw in enumerate(keywords):
            if kw in name_l:
                score += 20 - idx
            elif kw in pkg_l:
                score += 8 - min(idx, 5)
        if "body" in name_l or "chassis" in name_l or "sm_veh" in name_l:
            score += 10
        if "lod" in name_l and "lod0" not in name_l:
            score -= 20
        if score > best_score:
            best_score = score
            best = ad
    return best if best_score > 0 else None


def ensure_cook_dir_in_default_game():
    proj_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    ini_path = os.path.join(proj_dir, "Config", "DefaultGame.ini")
    if not os.path.isfile(ini_path):
        return
    with open(ini_path, "r", encoding="utf-8") as f:
        text = f.read()
    entry = '+DirectoriesToAlwaysCook=(Path="/Game/VDSVehicles")'
    if entry not in text:
        with open(ini_path, "a", encoding="utf-8") as f:
            if not text.endswith("\n"):
                f.write("\n")
            f.write(entry + "\n")
        unreal.log(f"[VDS] Added {entry} to Config/DefaultGame.ini")


def main():
    candidates = find_candidate_static_meshes()
    unreal.log(f"[VDS] Found {len(candidates)} candidate vehicle StaticMesh asset(s) under /Game/.")

    if not candidates:
        print("=" * 72)
        print("NO CITY SAMPLE / FAB VEHICLE MESHES FOUND IN /Game/ YET")
        print("=" * 72)
        print("1. Open Epic Games Launcher -> Fab tab -> search 'City Sample Vehicles'")
        print("   (https://www.fab.com/listings/2909157b-ddfa-4cef-a925-69dc2467021f)")
        print("2. Click 'Add to My Library' (free) -> 'Add to Project' -> select")
        print("   VehicleDestructionSandbox (ue5\\VehicleDestructionSandbox).")
        print("3. Re-run Wire-City-Sample-Vehicles.bat to auto-wire & cook them!")
        print("=" * 72)
        return

    if not EDITOR_LIB.does_directory_exist(DEST_DIR):
        EDITOR_LIB.make_directory(DEST_DIR)

    wired = 0
    for cat in ("Car", "SUV", "Van", "Bus", "Lorry"):
        ad = pick_best_for_category(cat, candidates)
        if not ad:
            unreal.log_warning(f"[VDS] No mesh match found for category '{cat}'. Procedural fallback will be used.")
            continue
        src_path = str(ad.package_name) + "." + str(ad.asset_name)
        dst_path = f"{DEST_DIR}/SM_VDS_{cat}"
        if EDITOR_LIB.does_asset_exist(dst_path):
            EDITOR_LIB.delete_asset(dst_path)
        dup = EDITOR_LIB.duplicate_asset(src_path, dst_path)
        if not dup:
            unreal.log_error(f"[VDS] Failed to duplicate {src_path} -> {dst_path}")
            continue
        dup.set_editor_property("allow_cpu_access", True)
        ok = EDITOR_LIB.save_asset(dst_path, only_if_is_dirty=False)
        unreal.log(f"[VDS] Wired {cat}: {src_path} -> {dst_path} (AllowCPUAccess=True, saved={ok})")
        wired += 1

    if wired > 0:
        ensure_cook_dir_in_default_game()
        print(f"[VDS] SUCCESS: Wired {wired}/5 vehicle categories into {DEST_DIR}/.")
        print("[VDS] Next: re-run BuildCookRun Win64 Development (or Play-Pileup-Lab.bat).")


if __name__ == "__main__":
    main()
