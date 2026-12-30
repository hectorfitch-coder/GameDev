# Handover Note

**Last updated:** 30 December 2026  
**Repository:** `c:\Users\hecto\code\vehicle-destruction-sandbox` (branch: `main`)

## Where Things Stand

- **Local UE 5.9 blockers verified and documented:** This machine (`ASUS Vivobook S 14 S3407QA`, Windows 11 ARM64, Snapdragon X, Adreno X1-45 `128 MB` dedicated VRAM, `15.6 GB` RAM) cannot run UE 5.9 Editor or build UE 5.9 from source. Storage (`495.1 GB` free `C:`) and MSVC `14.44.35207` ARM64 are fine.
- **Engine decision respected:** UE 5.9 remains locked; no alternative engine substituted.
- **What is built and working right now:**
  1. Complete UE 5.9 C++ modular scaffold (`ue5/VehicleDestructionSandbox/`) with 5 modules (`VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`), `.uproject`, DX12/SM6/Lumen/Nanite/Chaos/Replay configs, and target rules.
  2. Engine-independent C++17 simulation core (`Source/VDSDeformation/{Public,Private}/Core/`), compiled cleanly with MSVC `/W4 /WX` (**0 warnings, 0 errors**).
  3. Automated unit test runner (`tools/native-bench/test_vds_core.cpp`): **18/18 passing**.
  4. Native scale benchmark (`tools/native-bench/bench_vds_scale.cpp`): **10/25/50/100 vehicles** measured (`0.002–0.010 ms/frame` core step, `91.3–383.1 KB` core memory). Full caveats in `docs/benchmarks/initial-deformation-benchmark.md`.
  5. Zero-dependency Node.js (`v24.22.1`) browser feasibility / Pixel Streaming protocol probe (`tools/browser-feasibility/`): all HTTP/JSON/SDP-echo/400 checks passing.
- **Nothing installed, purchased, or provisioned:** No `winget`/`npm`/`pip` installs, no AWS instances launched, no paid Fab plugins bought.

## First Action Next Session

1. Read `docs/open-questions.md` and act on Hector's answer for **Option A (AWS EC2 GPU workstation)** vs **Option B (local x64 RTX workstation)**.
2. Once on an x64 DX12 UE 5.9 host, generate VS project files for `ue5/VehicleDestructionSandbox/VehicleDestructionSandbox.uproject`, fix any minor UE 5.9 point-patch plugin/API differences (`PixelStreaming2`, `BuildSettingsVersion`), integrate MIT `RealtimeMeshComponent` Core and free Fab `City Sample` / `City Sample Vehicles`, and build the first playable highway crash map.
3. Commit incremental changes to `main` and keep all 5 docs in `docs/` updated.
