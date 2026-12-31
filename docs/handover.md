# Handover Note — Pileup Lab

**Last updated:** 31 December 2026 (**REAL-CRASH OVERHAUL `ADR-015`!** Buckling, flopping bonnet, axle damage, sparks/smoke/skids, 8 WAVs, breakable poles, camera shake + Auto Slow-Mo; `dist\Pileup-Lab-Win64.zip` = `572.51 MB`, `60` files)  
**Local repo:** `c:\Users\hecto\code\vehicle-destruction-sandbox` (branch: `main`)  
**GitHub remote:** `https://github.com/hectorfitch-coder/GameDev` (private)  
**Engine:** Unreal Engine `5.9.0` (`++UE5+Release-5.9`, CL `61469031`)

## Where Things Stand

- **Editor playable right now:** Double-click `Play-Pileup-Lab.bat` at repo root → opens UE 5.9.0 Editor (`-dx11`, lightweight `Template_Default` map) → press **Play (`Alt+P`)**.
- **All 5 UE 5.9.0 modules compile cleanly (`Result: Succeeded`):** `VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`.
- **Real-Crash Engineering Overhaul complete (31 Dec 2026, `ADR-015`):**
  - 8 original procedural crash/engine/screech WAVs (`tools/assets/generate_crash_audio.py`, `/Game/Audio/`) + 4 new standard-node VFX/glass materials (`M_VDS_Spark`, `M_VDS_Smoke`, `M_VDS_SkidMark`, `M_VDS_CrackedGlass`).
  - `7×4×11` deformation lattice with hood/boot **V-buckling**, **roof-crush compliance**, **bare-metal paint scraping**, **hinged flopping bonnet & sagging bumpers**, **real collider shrink**, `UVDSCrashFXSubsystem` (220 sparks, 150 smoke puffs, 500 skid segments, throttled 3D audio), corner **camber/toe/wobble/wheel-lock** + steering pull, Pacejka-style tyre slip, **engine steam/smoke/stall**, **12 breakable highway lamp-posts**, camera shake/FOV punch, and toggleable **Auto Impact Slow-Mo (`[K]`)**.
- **Visual Overhaul complete (31 Dec 2026, `ADR-014`):**
  - 4K CC0 Poly Haven textures (`asphalt_02`, `concrete_wall_008`, `corrugated_iron`, `aerial_grass_rock`) in Git-ignored `Content/RawTextures/` (`tools/assets/download_4k_pbr.ps1`).
  - 14 compiled UE 5.9 PBR/VFX `.uasset` materials under `/Game/Materials/` (`SM5` + `SM6`).
  - Multi-section `UVDSDeformationComponent::BindAllDeformableProceduralMeshSections`, removed `Template_Default` checkerboard `Floor`/`SkySphere`, 6-section highway, 4-section vehicle bodies (Clear-Coat Paint, Glass/CrackedGlass, Rubber, Emissive), 2-section wheels (Rubber + Alloy), PBR props/debris, balanced sun/exposure/headlights, non-overlapping `1280×720` HUD.
- **Win64 packaging status (COMPLETE, 31 Dec 2026, `ADR-015`):** `VehicleDestructionSandboxEditor` compiled cleanly (`23/23`, `69.52 s`), `BuildCookRun Win64 Development` succeeded (`ExitCode=0`, `2m 59s`, `593` cooked packages). Rebuilt brother zip **`dist\Pileup-Lab-Win64.zip`** verified (**`572.51 MB`**, **`60` files**, all 4 helper scripts/guides at root).
- **Standalone test suites passing:** MSVC ARM64 (`21/21`, `0.010 ms/frame` @ 100) & Emscripten `6.0.10` SIMD128 (`21/21`, `0.022 ms/frame` @ 100).

## First Action Next Session

1. **Play live in Chrome/Edge:** **`https://d1vqyslcwi8mm5.cloudfront.net/`** (UE 5.9.0 Shipping Wasm/WebGPU, Brotli `64.73 MB` wire size, `COOP`/`COEP`/`CORP` verified `200 OK`). Redeploy updates with `tools/wasm-build/deploy_cloudfront.ps1`.
2. Monitor AWS London GPU quota cases (`179868143800636` for `L-3819A6DF` Spot & `179868143900226` for `L-DB2E81BA` On-Demand; both `CASE_OPENED`).
3. Smoke-test `Play-Pileup-Lab-Standalone.bat` locally on Hector's Snapdragon X (`-dx11`, `1280×720`) and collect Staging → Driving playtest notes.
4. Send rebuilt **`dist\Pileup-Lab-Win64.zip`** (`538.8 MB`, `56` files) to Hector's brother's RTX 50-series rig if desired (`Play-Pileup-Lab-MAX-RTX.bat`, optional free Tailscale Pixel Streaming, optional `AGENT-DLSS5-HANDOFF.md`).
5. Run `tools/assets/fetch_polyhaven_8k.ps1 -Resolution 8k` (or `4k`) and import CC0 PBR maps as 8K Virtual Textures per `docs/peak-graphics-8k-guide.md`, plus free Fab **`City Sample Vehicles`**.
4. Once Milestone 1/2 is tuned, run `tools/wasm-build/build_ue59_wasm.ps1` **once** on Hector's brother's x64 PC for £0 Cloudflare Pages browser hosting (`ADR-008`).
