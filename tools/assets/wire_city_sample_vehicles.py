"""
wire_city_sample_vehicles.py

Wires Epic's Fab City Sample Vehicles pack (or any compatible vehicle StaticMesh
pack under /Game/) into /Game/VDSVehicles/ for all 5 Pileup Lab categories
(Car, SUV, Van, Bus, Lorry):

  /Game/VDSVehicles/SM_VDS_<Category>          (opaque body shell, No_Wheel)
  /Game/VDSVehicles/SM_VDS_<Category>_Glass    (transparent windscreen/windows/lenses)
  /Game/VDSVehicles/SM_VDS_<Category>_WheelFL  (front-left wheel + arch center)
  /Game/VDSVehicles/SM_VDS_<Category>_WheelRL  (rear-left wheel + arch center)

Every wired StaticMesh gets AllowCPUAccess=True so AVDSDestructibleVehicle and
UVDSDeformationComponent can read LOD0 vertices/triangles/material slots on CPU
and crumple them in real time with the BeamNG + Wreckfest + GTA 6 crash pipeline.

All /Game/CitySampleVehicles/ and /Game/VDSVehicles/ assets remain Git-ignored
per the Fab UE-Only EULA.

Optional environment filter:
  VDS_WIRE_CATEGORIES=Car,SUV,Van   (defaults to all 5 categories)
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

# Curated best-fit mapping from Epic's City Sample Vehicles pack (all +X forward,
# Z=0 ground plane, ~20k-30k LOD0 fallback verts, full PBR/UDIM materials):
#   Car   -> vehicle03_Car   (4-door luxury sedan)
#   SUV   -> vehicle02_Car   (full-size SUV / crossover)
#   Van   -> vehicle09_Van   (delivery box van)
#   Bus   -> vehicle10_Bus   (city transit bus)
#   Lorry -> vehicle08_Truck (heavy 3-axle highway semi lorry)
CURATED_CITY_SAMPLE = {
    "Car": {
        "body":    "/Game/CitySampleVehicles/vehicle03_Car/Mesh/SM_vehCar_vehicle03_No_Wheel",
        "glass":   "/Game/CitySampleVehicles/vehicle03_Car/Mesh/SM_All_Trans_vehCar_vehicle03",
        "wheelFL": "/Game/CitySampleVehicles/vehicle03_Car/Mesh/SM_Wheel_Front_L_vehCar_vehicle03",
        "wheelRL": "/Game/CitySampleVehicles/vehicle03_Car/Mesh/SM_Wheel_Rear_L_vehCar_vehicle03",
    },
    "SUV": {
        "body":    "/Game/CitySampleVehicles/vehicle02_Car/Mesh/SM_vehCar_vehicle02_No_Wheel",
        "glass":   "/Game/CitySampleVehicles/vehicle02_Car/Mesh/SM_All_Trans_vehCar_vehicle02",
        "wheelFL": "/Game/CitySampleVehicles/vehicle02_Car/Mesh/SM_Wheel_Front_L_vehCar_vehicle02",
        "wheelRL": "/Game/CitySampleVehicles/vehicle02_Car/Mesh/SM_Wheel_Rear_L_vehCar_vehicle02",
    },
    "Van": {
        "body":    "/Game/CitySampleVehicles/vehicle09_Van/Mesh/SM_vehVan_vehicle09_No_Wheel",
        "glass":   "/Game/CitySampleVehicles/vehicle09_Van/Mesh/SM_All_Trans_vehVan_vehicle09",
        "wheelFL": "/Game/CitySampleVehicles/vehicle09_Van/Mesh/SM_Wheel_Front_L_vehVan_vehicle09",
        "wheelRL": "/Game/CitySampleVehicles/vehicle09_Van/Mesh/SM_Wheel_Rear_L_vehVan_vehicle09",
    },
    "Bus": {
        "body":    "/Game/CitySampleVehicles/vehicle10_Bus/Mesh/SM_vehBus_vehicle10_No_Wheel",
        "glass":   "/Game/CitySampleVehicles/vehicle10_Bus/Mesh/SM_vehBus_vehicle10_Trans",
        "wheelFL": "/Game/CitySampleVehicles/vehicle10_Bus/Mesh/SM_Wheel_Front_L_vehBus_vehicle10",
        "wheelRL": "/Game/CitySampleVehicles/vehicle10_Bus/Mesh/SM_Wheel_Rear_L_vehBus_vehicle10",
    },
    "Lorry": {
        "body":    "/Game/CitySampleVehicles/vehicle08_Truck/Mesh/SM_vehTruck_vehicle08_No_Wheel",
        "glass":   "/Game/CitySampleVehicles/vehicle08_Truck/Mesh/SM_All_Trans_vehTruck_vehicle08",
        "wheelFL": "/Game/CitySampleVehicles/vehicle08_Truck/Mesh/SM_Wheel_Front_L_vehTruck_vehicle08",
        "wheelRL": "/Game/CitySampleVehicles/vehicle08_Truck/Mesh/SM_Wheel_Rear_L_vehTruck_vehicle08",
    },
}

CATEGORY_KEYWORDS = {
    "Car":   ("sedan", "coupe", "sport", "hatch", "car", "taxi", "gt"),
    "SUV":   ("suv", "jeep", "4x4", "crossover", "wagon", "pickup", "vehicle02"),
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
        # Exclude standalone wheels, tyres, glass panes, brake pads, doors, props & 800k _LOD meshes.
        if any(bad in name_l for bad in (
            "sm_wheel", "tire", "tyre", "rim", "glass", "window", "door", "mirror",
            "seat", "interior", "debris", "prop", "license", "plate", "steering",
            "brake", "_trans", "all_trans", "_lod",
        )):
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
        if "no_wheel" in name_l or "body" in name_l or "chassis" in name_l:
            score += 15
        if score > best_score:
            best_score = score
            best = ad
    return best if best_score > 0 else None


def duplicate_cpu_accessible_mesh(src_pkg: str, dst_pkg: str, label: str) -> bool:
    if not EDITOR_LIB.does_asset_exist(src_pkg):
        unreal.log_warning(f"[VDS] Source mesh missing for {label}: {src_pkg}")
        return False

    if EDITOR_LIB.does_asset_exist(dst_pkg):
        EDITOR_LIB.delete_asset(dst_pkg)

    dup = EDITOR_LIB.duplicate_asset(src_pkg, dst_pkg)
    if not dup:
        unreal.log_error(f"[VDS] Failed to duplicate {src_pkg} -> {dst_pkg}")
        return False

    dup.set_editor_property("allow_cpu_access", True)
    saved = EDITOR_LIB.save_asset(dst_pkg, only_if_is_dirty=False)

    # Verify LOD0 CPU extraction succeeds and report vertex/triangle/section counts.
    n_sec = dup.get_num_sections(0)
    total_verts = 0
    total_tris = 0
    for sec_idx in range(n_sec):
        verts, tris, _, _, _ = unreal.ProceduralMeshLibrary.get_section_from_static_mesh(dup, 0, sec_idx)
        total_verts += len(verts)
        total_tris += len(tris) // 3

    bounds = dup.get_bounding_box()
    size = bounds.max - bounds.min
    unreal.log(
        f"[VDS] Wired {label}: {src_pkg} -> {dst_pkg} "
        f"(saved={saved}, AllowCPUAccess={dup.get_editor_property('allow_cpu_access')}, "
        f"sections={n_sec}, verts={total_verts}, tris={total_tris}, "
        f"size=({size.x:.1f},{size.y:.1f},{size.z:.1f}))"
    )
    if total_verts == 0 or total_tris == 0:
        unreal.log_error(f"[VDS] Extraction verification failed (0 verts/tris) for {dst_pkg}")
        return False
    return True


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
    env_cats = os.environ.get("VDS_WIRE_CATEGORIES", "").strip()
    if env_cats:
        categories = [c.strip() for c in env_cats.split(",") if c.strip() in CURATED_CITY_SAMPLE]
    else:
        categories = ["Car", "SUV", "Van", "Bus", "Lorry"]

    has_curated = any(
        EDITOR_LIB.does_asset_exist(CURATED_CITY_SAMPLE[c]["body"])
        for c in categories
    )
    candidates = [] if has_curated else find_candidate_static_meshes()

    if not has_curated and not candidates:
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
    for cat in categories:
        spec = CURATED_CITY_SAMPLE[cat]
        body_src = spec["body"] if EDITOR_LIB.does_asset_exist(spec["body"]) else None
        if not body_src:
            ad = pick_best_for_category(cat, candidates)
            body_src = str(ad.package_name) if ad else None

        if not body_src:
            unreal.log_warning(f"[VDS] No mesh match found for category '{cat}'. Procedural fallback will be used.")
            continue

        body_ok = duplicate_cpu_accessible_mesh(body_src, f"{DEST_DIR}/SM_VDS_{cat}", f"{cat}.Body")
        if not body_ok:
            continue

        # Wire companion glass and wheel meshes when present in City Sample Vehicles.
        if EDITOR_LIB.does_asset_exist(spec["glass"]):
            duplicate_cpu_accessible_mesh(spec["glass"], f"{DEST_DIR}/SM_VDS_{cat}_Glass", f"{cat}.Glass")
        if EDITOR_LIB.does_asset_exist(spec["wheelFL"]):
            duplicate_cpu_accessible_mesh(spec["wheelFL"], f"{DEST_DIR}/SM_VDS_{cat}_WheelFL", f"{cat}.WheelFL")
        if EDITOR_LIB.does_asset_exist(spec["wheelRL"]):
            duplicate_cpu_accessible_mesh(spec["wheelRL"], f"{DEST_DIR}/SM_VDS_{cat}_WheelRL", f"{cat}.WheelRL")

        wired += 1
        # Release intermediate UDIM virtual textures between heavy vehicles to stay within RAM limits.
        unreal.SystemLibrary.collect_garbage()

    if wired > 0:
        ensure_cook_dir_in_default_game()
        print(f"[VDS] SUCCESS: Wired {wired}/{len(categories)} vehicle categories into {DEST_DIR}/.")
        print("[VDS] Next: re-run BuildCookRun Win64 Development (or Play-Pileup-Lab.bat).")


if __name__ == "__main__":
    main()
