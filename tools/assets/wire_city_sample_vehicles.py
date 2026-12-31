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

Extra variants (SM_VDS_Car_B, SM_VDS_SUV_B, ...) give traffic more models. The
game uses one only when its body, glass and both wheels are all present, and
otherwise shows the category's base mesh.

Safe to run again: a mesh that is already wired is left as it is. To wire one
again, delete it from /Game/VDSVehicles first.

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

MAX_TRIS = 60000  # the base meshes are 9k-46k triangles
PARTS = (("_Glass", "glass"), ("_WheelFL", "wheelFL"), ("_WheelRL", "wheelRL"))

# Extra models: (category, suffix, City Sample folder). The suffixes match GetMeshVariants() in
# VDSDestructibleVehicle.cpp. vehicle08_Trailer is left out: it is not a vehicle on its own.
VARIANTS = (
    ("Car",   "_B", "vehicle06_Car"),    # coupe
    ("Car",   "_C", "vehicle07_Car"),    # saloon
    ("Car",   "_D", "vehicle12_Car"),    # taxi
    ("Car",   "_E", "vehicle13_Car"),    # police car
    ("SUV",   "_B", "vehicle05_Car"),    # SUV
    ("SUV",   "_C", "vehicle04_Truck"),  # pick-up
    ("Van",   "_B", "vehicle01_Van"),    # minivan
    ("Lorry", "_B", "vehicle11_Truck"),  # refuse lorry
)


def city_sample_spec(folder: str):
    root = f"/Game/CitySampleVehicles/{folder}/Mesh"
    kind, number = folder.split("_")[1], folder.split("_")[0]
    veh = f"veh{kind}_{number}"
    return {
        "body":    f"{root}/SM_{veh}_No_Wheel",
        "glass":   f"{root}/SM_All_Trans_{veh}",
        "wheelFL": f"{root}/SM_Wheel_Front_L_{veh}",
        "wheelRL": f"{root}/SM_Wheel_Rear_L_{veh}",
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


def paint_slots(mesh):
    """Slots using car paint. The game repaints these with M_VDS_CarPaint at run time."""
    found = []
    for i, slot in enumerate(mesh.get_editor_property("static_materials")):
        material = slot.get_editor_property("material_interface")
        while material:
            if "carpaintnoclear" in material.get_name().lower():
                break  # the lorries' black trim keeps its own material
            if "carpaint" in material.get_name().lower():
                found.append(i)
                break
            material = material.get_editor_property("parent") if isinstance(material, unreal.MaterialInstance) else None
    return found


def duplicate_cpu_accessible_mesh(src_pkg: str, dst_pkg: str, label: str) -> str:
    """Returns "wired", "skipped" (already done) or "failed"."""
    if EDITOR_LIB.does_asset_exist(dst_pkg):
        existing = EDITOR_LIB.load_asset(dst_pkg)
        if existing and existing.get_editor_property("allow_cpu_access"):
            unreal.log(f"[VDS] Already wired {label}: {dst_pkg}")
            return "skipped"
        dup = existing  # left unfinished by an earlier run
    else:
        if not EDITOR_LIB.does_asset_exist(src_pkg):
            unreal.log_warning(f"[VDS] Source mesh missing for {label}: {src_pkg}")
            return "failed"
        dup = EDITOR_LIB.duplicate_asset(src_pkg, dst_pkg)
    if not dup:
        unreal.log_error(f"[VDS] Failed to duplicate {src_pkg} -> {dst_pkg}")
        return "failed"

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
        f"sections={n_sec}, verts={total_verts}, tris={total_tris}, paint_slots={paint_slots(dup)}, "
        f"size=({size.x:.1f},{size.y:.1f},{size.z:.1f}))"
    )
    if total_verts == 0 or total_tris == 0:
        unreal.log_error(f"[VDS] Extraction verification failed (0 verts/tris) for {dst_pkg}")
        return "failed"
    if total_tris > MAX_TRIS:
        unreal.log_warning(f"[VDS] {dst_pkg} has {total_tris} triangles; the game deforms these on the CPU.")
    return "wired"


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

    results = {"wired": [], "skipped": [], "failed": []}

    def wire(src_pkg, name, part):
        result = duplicate_cpu_accessible_mesh(src_pkg, f"{DEST_DIR}/{name}{part}", f"{name}{part}")
        results[result].append(name + part)
        return result

    for cat in categories:
        spec = CURATED_CITY_SAMPLE[cat]
        name = f"SM_VDS_{cat}"
        body_src = spec["body"] if EDITOR_LIB.does_asset_exist(spec["body"]) else None
        if not body_src and not EDITOR_LIB.does_asset_exist(f"{DEST_DIR}/{name}"):
            ad = pick_best_for_category(cat, candidates)
            body_src = str(ad.package_name) if ad else None
            if not body_src:
                unreal.log_warning(f"[VDS] No mesh match found for category '{cat}'. Procedural fallback will be used.")
                continue

        if wire(body_src or spec["body"], name, "") != "failed":
            # Wire companion glass and wheel meshes when present in City Sample Vehicles.
            for part, key in PARTS:
                if EDITOR_LIB.does_asset_exist(spec[key]) or EDITOR_LIB.does_asset_exist(f"{DEST_DIR}/{name}{part}"):
                    wire(spec[key], name, part)
        # Release intermediate UDIM virtual textures between heavy vehicles to stay within RAM limits.
        unreal.SystemLibrary.collect_garbage()

    for cat, suffix, folder in VARIANTS:
        if cat not in categories:
            continue
        spec = city_sample_spec(folder)
        missing = [src for src in spec.values() if not EDITOR_LIB.does_asset_exist(src)]
        if missing:
            unreal.log_warning(f"[VDS] Skipping variant {cat}{suffix}: missing {', '.join(missing)}")
            continue
        name = f"SM_VDS_{cat}{suffix}"
        if wire(spec["body"], name, "") != "failed":
            for part, key in PARTS:
                wire(spec[key], name, part)
        unreal.SystemLibrary.collect_garbage()

    if results["wired"] or results["skipped"]:
        ensure_cook_dir_in_default_game()
    print(f"[VDS] Wired {len(results['wired'])}: {', '.join(results['wired']) or 'nothing new'}")
    print(f"[VDS] Already done {len(results['skipped'])}: {', '.join(results['skipped']) or 'none'}")
    if results["failed"]:
        print(f"[VDS] FAILED {len(results['failed'])}: {', '.join(results['failed'])}")
    if results["wired"]:
        print("[VDS] Next: re-run BuildCookRun Win64 Development (or Play-Pileup-Lab.bat).")


if __name__ == "__main__":
    main()
