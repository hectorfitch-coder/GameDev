# Handover Note — Pileup Lab

**Last updated:** 31 December 2026 (**VISUAL OVERHAUL COMPLETE!** 4K CC0 Poly Haven PBR textures + 10 compiled UE 5.9 materials; `dist\Pileup-Lab-Win64.zip` = `571.87 MB`, `60` files; live pre-overhaul Wasm at `https://d1vqyslcwi8mm5.cloudfront.net/`)  
**Local repo:** `c:\Users\hecto\code\vehicle-destruction-sandbox` (branch: `main`)  
**GitHub remote:** `https://github.com/hectorfitch-coder/GameDev` (private)  
**Engine:** Unreal Engine `5.9.0` (`++UE5+Release-5.9`, CL `61469031`)

## Where Things Stand

- **Editor playable right now:** Double-click `Play-Pileup-Lab.bat` at repo root → opens UE 5.9.0 Editor (`-dx11`, lightweight `Template_Default` map) → press **Play (`Alt+P`)**.
- **All 5 UE 5.9.0 modules compile cleanly (`Result: Succeeded`):** `VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`.
- **Visual Overhaul complete (31 Dec 2026, `ADR-014`):**
  - 4K CC0 Poly Haven textures (`asphalt_02`, `concrete_wall_008`, `corrugated_iron`, `aerial_grass_rock`) in Git-ignored `Content/RawTextures/` (`tools/assets/download_4k_pbr.ps1`).
  - 10 compiled UE 5.9 PBR `.uasset` materials under `/Game/Materials/` (`tools/assets/build_pbr_materials.py`, Editor-only `PythonScriptPlugin`, `+DirectoriesToAlwaysCook` in `DefaultGame.ini`), cooked for both **`PCD3D_SM5`** and **`PCD3D_SM6`**.
  - Multi-section `UVDSDeformationComponent::BindAllDeformableProceduralMeshSections`, removed `Template_Default` checkerboard `Floor`/`SkySphere`, 6-section highway, 4-section vehicle bodies (Clear-Coat Paint, Glass, Rubber, Emissive), 2-section wheels (Rubber + Alloy), PBR props/debris, balanced sun/exposure/headlights, non-overlapping `1280×720` HUD.
- **MAX RTX + Peak UE 5.9 + 8K VT configuration (`ADR-010`, `ADR-011`):**
  - `Config/DefaultEngine.ini` + `Config/DefaultDeviceProfiles.ini` upgraded to **peak UE 5.9 RTX graphics & 8K Virtual Texturing** (`DX12 SM6`, MegaLights `r.MegaLights.Enable=1`, Lumen HWRT Hit Lighting `LightingMode=2`, Nanite `MaxPixelsPerEdge=1`, VSM `MaxPhysicalPages=8192`, `ASkyAtmosphere` + `AVolumetricCloud` + Volumetric Fog `GridPixelSize=4` + ACES PostProcess, `r.VirtualTextures=True`, `MaxLODSize=8192`, `r.MaxAnisotropy=16`, `r.Streaming.PoolSize=6144`, Cinematic TSR).
  - Snapdragon X safety overrides added to `Play-Pileup-Lab-Standalone.bat` (`-dx11`, `1280×720`, MegaLights/Clouds/Fog disabled, pool `512 MB`).
  - `tools/assets/fetch_polyhaven_8k.ps1` (`-DryRun` verified) + `docs/peak-graphics-8k-guide.md` ready for CC0 8K Poly Haven PBR textures & HDRI.
- **Win64 packaging status (COMPLETE, 31 Dec 2026, Visual Overhaul build):** `VehicleDestructionSandboxEditor` compiled cleanly (`18/18`, `57.17 s`), `BuildCookRun Win64 Development` succeeded (`ExitCode=0`, `2m 58s`, `588` cooked packages). Rebuilt brother zip **`dist\Pileup-Lab-Win64.zip`** verified (**`571.87 MB`**, **`60` files**, all 4 helper scripts/guides at root).
- **DLSS 5 status:** **NOT bundled** (proprietary NVIDIA Developer Portal licence, gated behind login + EULA, requires RTX 50-series Blackwell GPU). Integrated cleanly by Hector's brother's Antigravity agent via `tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md` (`IConsoleManager` / `F8` toggle so ARM64 builds keep zero hard link dependency).
- **Upgraded Staging → Driving features (`ADR-011`):**
  - Starts frozen in **STAGING TIME** overview (`Enter`/`Tab`/`F1` starts **DRIVING TIME**); custom vehicles & props persist across `R` and `Tab`.
  - Brushes `1–8` (`Car`/`SUV`/`Van`/`Bus`/`Lorry`, `LaunchRamp`, 3,200 kg `ConcreteBlockade`, `HazardDrumCluster` 16 m pure-physics shockwave), `Wheel`/`Q`/`Z` `15°` rotate (oncoming `180°` / roadblock `90°`), `H` hero vehicle, `[`/`]` AI speed, `G` 5 presets (`15`/`30`/`40`/`55`/`100`), `L` Time of Day (`Noon`/`GoldenHour`/`Dusk`/`Midnight`), `E` Weather (`Clear`/`Overcast`/`Rain`/`Fog`).
  - **DRIVING TIME:** `Shift` Nitro Ram Overdrive punch-through, `N` Runaway Convoy Waves (`130 km/h`), recomputed deformed normals/tangents, `16×8×6` vehicle subdivision with metre-scaled UVs, MegaLights gantry spotlights & headlights, `MaxPooledDebris=450`.
- **Standalone test suites passing:** MSVC ARM64 (`18/18`, `0.011 ms/frame` @ 100) & Emscripten `6.0.10` SIMD128 (`18/18`, `0.022 ms/frame` @ 100).

## First Action Next Session

1. **Play live in Chrome/Edge:** **`https://d1vqyslcwi8mm5.cloudfront.net/`** (UE 5.9.0 Shipping Wasm/WebGPU, Brotli `64.73 MB` wire size, `COOP`/`COEP`/`CORP` verified `200 OK`). Redeploy updates with `tools/wasm-build/deploy_cloudfront.ps1`.
2. Monitor AWS London GPU quota cases (`179868143800636` for `L-3819A6DF` Spot & `179868143900226` for `L-DB2E81BA` On-Demand; both `CASE_OPENED`).
3. Smoke-test `Play-Pileup-Lab-Standalone.bat` locally on Hector's Snapdragon X (`-dx11`, `1280×720`) and collect Staging → Driving playtest notes.
4. Send rebuilt **`dist\Pileup-Lab-Win64.zip`** (`538.8 MB`, `56` files) to Hector's brother's RTX 50-series rig if desired (`Play-Pileup-Lab-MAX-RTX.bat`, optional free Tailscale Pixel Streaming, optional `AGENT-DLSS5-HANDOFF.md`).
5. Run `tools/assets/fetch_polyhaven_8k.ps1 -Resolution 8k` (or `4k`) and import CC0 PBR maps as 8K Virtual Textures per `docs/peak-graphics-8k-guide.md`, plus free Fab **`City Sample Vehicles`**.
4. Once Milestone 1/2 is tuned, run `tools/wasm-build/build_ue59_wasm.ps1` **once** on Hector's brother's x64 PC for £0 Cloudflare Pages browser hosting (`ADR-008`).
