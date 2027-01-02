# Architecture Decision Records (ADRs)

Append-only. Never edit existing accepted decisions; supersede them with a new ADR if needed.

## ADR-001 — Lock Target Engine to Unreal Engine 5.9 (No Silent Substitution)
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** Local workstation is Windows 11 ARM64 (`Snapdragon X`, `Adreno X1-45` 128 MB dedicated VRAM, `15.6 GB` RAM), which cannot run UE 5.9 Editor reliably.
- **Decision:** Keep **Unreal Engine 5.9** as the locked target engine. Document exact local blockers, build the UE 5.9 C++ scaffold and pure C++17 testable core immediately, and wait for Hector's sign-off on an x64 DX12 host (cloud or local) rather than switching engines.

## ADR-002 — Hybrid Rigid-Body + 3D Plastic Lattice Deformation Architecture
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** Full node-beam/soft-body simulation per vehicle conflicts with scaling toward 50–100 concurrent vehicles alongside Lumen, Nanite, and Chaos Destruction. `RigsOfRods` is GPL-3.0 (incompatible). `MallangPhysics` targets elastic skin/flesh, not plastic sheet metal. `soft-mesh` is Unity-only.
- **Decision:** Use a clean-room three-layer hybrid:
  1. **Chaos Modular Vehicles** (Cluster Unions + breakable joints) for rigid chassis physics and panel/wheel detachment.
  2. **`VDS::DeformationLattice`** (`4×3×6` plastic crumple lattice with zone stiffness, strain hardening, lateral bulge, and dirty-flagged trilinear evaluation) feeding **`RealtimeMeshComponent` (MIT Core)**.
  3. **Chaos Destruction + Niagara + MetaSounds** for shattering glass, pooled debris, and impact audio.

## ADR-003 — Strict Content Guardrail: Fictional Highways, Zero Human Injury Modelling
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** Project objective explicitly excludes human injuries/fatalities and real-world road locations.
- **Decision:** All scenarios use fictional closed-course highway presets, and `VDSCore` / `ChainReactionScorer` model strictly fictional property damage, detached components, shattered glass, debris, and chain-reaction combo multipliers.

## ADR-004 — Pixel Streaming (WebRTC) as Primary Browser Delivery Path
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** UE 5.9's experimental WebAssembly/WebGPU target requires a source-built engine and disables Lumen, Nanite, Virtual Shadow Maps, and hardware ray tracing under a `~4 GB` client memory ceiling.
- **Decision:** Adopt **Unreal Pixel Streaming (`PixelStreaming2` + MIT `EpicGames/PixelStreamingInfrastructure`)** as the primary browser deployment method to preserve visual fidelity and 100-vehicle physics scale. Keep gameplay behind the transport-agnostic `FVDSCommandEnvelope` boundary so a stripped-down Wasm/WebGPU target remains feasible later.

## ADR-005 — Engine-Independent C++17 Core for Automated Local Testing & Benchmarking
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** No UE 5.9 Editor is currently available on this ARM64 laptop, but MSVC `14.44.35207` ARM64 + Windows SDK `10.0.26100.0` are installed.
- **Decision:** Keep deformation lattice, scoring, scenario JSON serialisation, and 3-tier LOD traffic core free of `#include "CoreMinimal.h"` under `Source/VDSDeformation/{Public,Private}/Core/` so they compile and test both inside UE 5.9 and standalone via `tools/native-bench/build_and_run.ps1`.

## ADR-006 — Pivot Primary Browser Delivery to UE 5.9 Native WebAssembly + WebGPU (Supersedes ADR-004)
- **Date:** 2026-12-30
- **Status:** Accepted (supersedes ADR-004)
- **Context:** Hector requires **£0 ongoing hosting cost**, wants to **stay on Unreal Engine 5.9**, works primarily on his Snapdragon X ARM64 laptop, and can have his brother compile once on a Windows x64 PC (not every time). Pixel Streaming requires a live GPU host switched on whenever playing.
- **Decision:** Switch the primary browser deployment target to **UE 5.9 Native WebAssembly + WebGPU** (pinned **Emscripten SDK `6.0.10`**, multi-threaded Chaos Physics via `-msimd128` + COOP/COEP `SharedArrayBuffer`, Mobile/WebGPU renderer tier with DX11 default for local laptop alignment). Keep `PixelStreaming2` disabled in `.uproject` as an optional future desktop override.
- **Compile-Once, Create-Forever:**
  1. Test Launcher UE 5.9 + `emsdk 6.0.10` first once local install is approved (UE 5.9.0 Launcher builds ship `Wasm` manifests).
  2. If source compilation is needed, Hector's brother runs `tools/wasm-build/build_ue59_wasm.ps1` **once** (with `-MakeInstalledBuild` optionally exporting a reusable `C:\UE59-Installed` folder onto USB SSD).
  3. All scenario authoring (layouts, vehicles, props, weather, starting speeds) runs through runtime JSON (`VDSScenarioEditor`), allowing unlimited new crash scenarios in-browser without recompiling C++.
- **Consequences:** Static web builds host for **£0** on Cloudflare Pages / Netlify (using bundled `tools/wasm-build/static-hosting/_headers`). Nanite, VSM, and Hardware Ray Tracing are disabled on the primary WebGPU/DX11 target; optional Desktop RTX overrides remain commented in `Config/DefaultEngine.ini`. Third-party plugins must include source code for Emscripten compilation.

## ADR-007 — Built-In `UProceduralMeshComponent` as Milestone 1 Wasm-Safe Deformed Mesh Path
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** While `RealtimeMeshComponent` Core (MIT) remains our preferred high-performance deformed mesh plugin, every third-party plugin in a UE 5.9 WebAssembly/WebGPU build must compile cleanly under Emscripten `6.0.10`.
- **Decision:** Add UE 5.9's built-in `ProceduralMeshComponent` directly to `VDSDeformation` and bind `UVDSDeformationComponent::BindDeformableProceduralMesh(...)` / `ApplyLatticeToProceduralMesh()` as a zero-external-dependency Milestone 1 deformed mesh path. `RealtimeMeshComponent` Core can be swapped in or benchmarked alongside it once UE 5.9 packages cleanly.
- **Consequences:** Milestone 1 compiles and deforms meshes visibly out of the box with zero third-party plugin risk under Emscripten `6.0.10`.

## ADR-008 — Local ARM64 UE 5.9.0 Editor Development + One-Time x64 Source Build for Wasm Export
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** Contrary to older UE 5.x warnings, **Unreal Engine 5.9.0 (`++UE5+Release-5.9`, CL `61469031`)** compiles all 5 C++ modules (`BuildSettingsVersion.V8`, bundled `win-x64` `.NET 10` for `blake3_dotnet.dll`, `NetFxSDK 4.8.1`), loads cleanly headless (`478 MB` RAM), and launches the GUI Editor with **`-dx11`** (`932 MB` RAM) on this Snapdragon X ARM64 laptop. However, inspecting `C:\Users\hecto\Epic Games\UE_5.9\Engine\Platforms\Wasm` confirmed that the Launcher build ships only `AutomationScripts\net10.0\` — no precompiled Wasm engine runtime libraries.
- **Decision:** Develop, iterate, test, and build Milestone 1 maps/Blueprints/vehicles **directly inside the local UE 5.9.0 `-dx11` Editor on Hector's laptop (£0)**. When Milestone 1 is ready to publish to the browser, Hector's brother runs **`tools/wasm-build/build_ue59_wasm.ps1` once** on a Windows x64 PC to compile UE 5.9 source and export `C:\VDS-WebBuild` (plus optional `C:\UE59-Installed`) for **£0 Cloudflare Pages hosting**.
- **Consequences:** Unblocks hands-on UE 5.9 development immediately at £0 while keeping the brother's involvement to a single final compile once Milestone 1 gameplay is ready.

## ADR-009 — Official Title "Pileup Lab" & Self-Contained Procedural Milestone 1 Sandbox
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** Hector named the game **Pileup Lab** and wanted an immediately playable Milestone 1 prototype built in UE 5.9.0 with zero manual Blueprint/asset setup (Fab `City Sample Vehicles` not yet imported into `Content/`).
- **Decision:** Keep existing `.uproject` / `VDS*` C++ module names stable to avoid churn, rebrand display metadata (`DefaultGame.ini`, `.uproject` description, HUD, `README.md`, Obsidian) to **Pileup Lab**, and implement Milestone 1 completely in procedural C++ (`AVDSDestructibleVehicle`, `AVDSDebrisPiece`, `AVDSHighwayArena`, `AVDSSandboxHUD`, `AVDSSandboxPlayerController`, `AVDSSandboxGameMode`) using `UProceduralMeshComponent` bound directly to `UVDSDeformationComponent`.
- **Consequences:** Milestone 1 is 100% self-contained and playable immediately via `Play-Pileup-Lab.bat` → Play (`Alt+P`), and Fab `City Sample Vehicles` / Poly Haven PBR textures can replace the procedural geometry incrementally without rewriting physics, deformation, editor, scoring, or replay code.

## ADR-010 — Dual-Mode Win64 Package: MAX RTX Defaults + `-dx11` Fallback + Pixel Streaming & Antigravity DLSS 5 Handoff
- **Date:** 2026-12-30
- **Status:** Accepted
- **Context:** Hector wants to play **Pileup Lab** locally on his low-spec Snapdragon X ARM64 laptop with zero Editor overhead while sending a single packaged Win64 build to his brother's confirmed **Windows x64 + NVIDIA RTX 50-series (Blackwell) + 32 GB RAM** PC to run at maximum UE 5.9 RTX quality, optionally stream back at 60 FPS for £0, and optionally add **NVIDIA DLSS 5 (3D-Guided Neural Rendering)** via an Antigravity agent.
- **Decision:**
  1. **Dual-mode renderer defaults (`Config/DefaultEngine.ini`):** Default to **MAX UE 5.9 RTX graphics** (`DefaultGraphicsRHI_DX12`, `PCD3D_SM6`, Lumen GI & Reflections with Hardware Ray Tracing, Nanite, Virtual Shadow Maps, `r.RayTracing=True`, Cinematic TSR `r.AntiAliasingMethod=4`) while retaining `PCD3D_SM5` so `-dx11` fallback continues to work cleanly on Snapdragon X ARM64.
  2. **Two launchers, one packaged build:** Provide `Play-Pileup-Lab-Standalone.bat` (`-dx11`, `1280×720`, low scalability, Editor-free) for Hector's laptop and `tools/pixel-streaming/Play-Pileup-Lab-MAX-RTX.bat` (`-dx12`, `1920×1080`, scalability `4`) for the RTX 50-series PC. Ignore `dist/` in Git.
  3. **Re-enable `PixelStreaming2` for optional £0 private streaming:** Enable `PixelStreaming2` in `VehicleDestructionSandbox.uproject` and ship `tools/pixel-streaming/` (`Start-Pixel-Streaming-Host.bat`, `PIXEL-STREAMING-GUIDE.md`, `README-FOR-BROTHER.txt`) supporting optional free Tailscale + MIT `EpicGames/PixelStreamingInfrastructure` (or managed cloud hosts). `ADR-006`/`ADR-008` (UE 5.9 Native WebAssembly + WebGPU for £0 static browser hosting) remain intact for public static web publishing.
  4. **DLSS 5 handoff without bundling or hard C++ coupling:** Because NVIDIA DLSS 5 / Streamline UE 5.9 plugins are gated behind NVIDIA Developer Portal login + proprietary EULA and require an RTX 50-series Blackwell GPU, do **not** bundle them. Hand off integration via `tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md` using dynamic `IConsoleManager` lookup (`F8` toggle) so the C++ modules still compile identically on Hector's ARM64 laptop without the plugin installed.
  5. **ARM64 packaging workaround:** Pass `-ubtargs="-NoUBA"` to `BuildCookRun Win64 Development` when packaging on Windows 11 ARM64 to bypass a Prism `rc.exe` hook crash under Unreal Build Accelerator (UBA).
- **Consequences:** A single Win64 package serves both machines cleanly (low-spec local fallback and MAX RTX / streaming host) with zero paid infrastructure, zero EULA/licensing violations, and clean separation of optional Blackwell-only DLSS 5 integration.


## ADR-011 — Two-Phase Staging → Driving Loop, Kinetic Crash Props & Peak UE 5.9 + 8K Virtual Texturing Pipeline
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Hector asked to upgrade **Pileup Lab** with dedicated staging time before driving time, larger emergent chain-reaction crashes, and peak UE 5.9 visuals including true 8K texture readiness — without breaking his low-spec Snapdragon X `-dx11` fallback or existing pure C++17 tests.
- **Decision:**
  1. **Staging Time → Driving Time loop:** Start each session frozen in an elevated Staging overview (`EVDSGamePhase::ScenarioSetup`) backed by persistent `StagedVehicles`/`StagedProps` arrays so `R` and `Tab`/`Enter` restore the player's exact custom setup. Support 5 curated big-crash presets (`15`–`100` vehicles), `15°` rotation (for sideways roadblocks and oncoming `180°` lanes), hero class cycling (`H`), adjustable AI speed (`[`/`]`), and `Runaway Convoy Waves` (`N`).
  2. **Bigger emergent crashes (property damage only):** Add `AVDSCrashProp` (`LaunchRamp` with sloped complex collision, `ConcreteBlockade` 3,200 kg, and `HazardDrumCluster` pure-physics 16 m kinetic shockwave), plus Nitro Ram Overdrive punch-through (`Shift`). Keep zero human injury/fatality modelling.
  3. **Peak UE 5.9 rendering & 8K VT configs:** Recompute deformed normals/tangents via `UKismetProceduralMeshLibrary::CalculateTangentsForMesh`, emit metre-scaled world UVs on highway/vehicles/props (`16×8×6` vehicle subdivision), spawn `ASkyAtmosphere` + `AVolumetricCloud` + real-time `ASkyLight` + Volumetric `AExponentialHeightFog` + ACES `APostProcessVolume` + MegaLights gantry spotlights & vehicle headlights, and unlock `r.MegaLights.Enable=1`, `LightingMode=2` Lumen HWRT Hit Lighting, `r.VirtualTextures=True`, and `MaxLODSize=8192` in `Config/DefaultDeviceProfiles.ini` while explicitly overriding heavy features off in `Play-Pileup-Lab-Standalone.bat`.
  4. **Unbundled CC0 8K texture fetcher:** Ship `tools/assets/fetch_polyhaven_8k.ps1` (`-DryRun` + `-Resolution 8k`) and `docs/peak-graphics-8k-guide.md` rather than committing multi-gigabyte raw textures into Git.
- **Consequences:** Immediate jump in gameplay loop depth, crash scale, and RTX visual fidelity inside the single `538.8 MB` Win64 package, with clean zero-bloat onboarding for real 8K CC0 Poly Haven maps, Fab `City Sample Vehicles`, and optional RTX 50-series DLSS 5.


## ADR-012 — Self-Terminating AWS Spot (`c7i.8xlarge`) UE 5.9 Wasm Build & Free GPU Quota Request (`eu-west-2`)
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Hector asked to get **Pileup Lab** online without relying on his brother's PC to compile, and explicitly approved both (a) launching a one-off AWS Spot CPU compile for UE 5.9 WebAssembly/WebGPU (`ADR-006`) and (b) requesting free AWS GPU quotas (`0` → `8` vCPUs) to unlock cloud GPU Pixel Streaming up to **NVIDIA RTX PRO 6000 Blackwell (`g7e.2xlarge`)**.
- **Decision:**
  1. **Zero-IAM-role architecture:** Because `claude-agent` carries `PowerUserAccess` + `IAMReadOnlyAccess` (cannot create IAM roles), authenticate the Spot VM to private S3 bucket `pileup-lab-wasm-build-821421640982` using SigV4 pre-signed GET/PUT URLs generated locally (`tools/wasm-build/presign_s3_put.py`), with zero secrets in Git or EC2 UserData. Delete the temporary S3 bootstrap script immediately upon first `status.log` heartbeat and shred askpass/bootstrap files on the VM right after cloning.
  2. **Hardened self-terminating Spot VM:** Enforce IMDSv2 (`HttpTokens=required`), egress-only SG (`sg-074327fac0ac69633`), encrypted `250 GB gp3` (`DeleteOnTermination=true`), `InstanceInitiatedShutdownBehavior=terminate`, `EXIT` trap log/status upload + shutdown, and 4-hour hard kill switch (`shutdown -h +240`).
  3. **Wasm renderer isolation:** Keep desktop MAX RTX defaults untouched in `DefaultEngine.ini` and isolate WebGPU/Mobile Forward overrides in `Config/Wasm/WasmEngine.ini`.
  4. **Free AWS GPU quota unlock:** Submit `L-3819A6DF` (Spot G/VT) and `L-DB2E81BA` (On-Demand G/VT) increases to `8` vCPUs in `eu-west-2`, covering `g5.xlarge` (A10G), `g6.xlarge` (L4), and `g7e.2xlarge` (RTX PRO 6000 Blackwell 96 GB GDDR7).
- **Consequences:** Completely removes dependence on Hector's brother's PC for both Wasm browser compilation (~£0.70–£1.00 once, then £0 static hosting) and future Blackwell cloud GPU Pixel Streaming / DLSS 5 experimentation.


## ADR-013 — Permanent Wasm/WebGPU Hosting Target (Itch.io or AWS S3 + CloudFront) After Shipping Build Verified
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Run 5 (`20261231-052432`) produced the verified UE 5.9.0 Shipping WebAssembly + WebGPU package (`dist\Wasm\Pileup-Lab-Wasm.zip`, `109.95 MB`, `55` files). Because `VehicleDestructionSandbox-Wasm-Shipping.wasm` is `143.71 MB` raw (`26.47 MB` Brotli `.wasm.br`) and `.ucas` is `25.53 MB`, the package exceeds Cloudflare Pages' `25 MiB` per-file limit.
- **Decision:** Keep `_headers` bundled for COOP/COEP compatibility, and target **Itch.io** (built-in `SharedArrayBuffer` toggle, free up to 1 GB) or **AWS S3 + CloudFront** (always-free 1 TB/mo transfer, serving `.br` with `Content-Encoding: br` and COOP/COEP response headers policy) for permanent zero-cost public browser hosting instead of Cloudflare Pages.
- **Consequences:** Full UE 5.9 Shipping WebGPU build (`wasm32` lowered Memory64) can be played online at £0/mo without splitting files or involving Hector's brother's PC.

## ADR-014 — Multi-Section PBR Materials via UE 5.9 Editor Python & Poly Haven CC0 Textures
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Hector tested `Play-Pileup-Lab-Standalone.bat` (`-dx11`, `PCD3D_SM5`) and reported `"looks bad"`. Screenshot inspection confirmed four root causes: (1) `/Engine/BasicShapes/BasicShapeMaterial` ignores vertex colours, turning every mesh flat beige/white; (2) `Template_Default.umap`'s built-in `Floor` brown checkerboard clips through the highway at `Z=0`; (3) overexposed daytime lighting (`SunIntensity=5.4`, `AutoExposureBias=+0.15`, daytime headlights); (4) HUD top-left card overlapped the top-centre banner at `1280×720`.
- **Decision:** Download 4K CC0 Poly Haven PBR textures (`asphalt_02`, `concrete_wall_008`, `corrugated_iron`, `aerial_grass_rock`) into Git-ignored `Content/RawTextures/`, import them into `/Game/Textures/` (`max_texture_size=2048` in-game while keeping 4K sources on disk), and generate 10 real compiled PBR `.uasset` materials under `/Game/Materials/` using UE 5.9's `PythonScriptPlugin` (`TargetAllowList: ["Editor"]`). Add `BindAllDeformableProceduralMeshSections` to `UVDSDeformationComponent` so multi-material vehicle sections (Clear-Coat Paint, Tinted Glass, Matte Rubber, Emissive Lights) deform seamlessly with zero cracks. Destroy `Template_Default` `Floor`/`SkySphere` actors at runtime, rebalance sun/exposure/headlights, and widen HUD gaps for `1280×720`.
- **Consequences:** Every surface now renders real PBR normal/roughness/metallic/clear-coat/emissive shading in both `PCD3D_SM5` (Snapdragon X `-dx11`) and `PCD3D_SM6` (RTX 50-series DX12) with zero GPL or proprietary asset contamination. CloudFront Wasm build will be re-baked only after Hector approves the new local visuals.

## ADR-015 — Real-Crash Engineering Overhaul (Clean-Room Techniques from BeamNG, Wreckfest, Burnout & GTA V)
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Hector said `"It's also just not realistic enough. I want the crashes to be real. See what you can steal from other games that are real."` Legally we cannot rip copyrighted game assets or copy GPL-3.0 code (`RigsOfRods`), so we engineered clean-room MIT C++ implementations of the core crash-realism techniques that make **BeamNG.drive**, **Wreckfest**, **Burnout Paradise**, and **GTA V** feel visceral and physical.
- **Decision:**
  1. **Offline procedural crash audio (8 WAVs, zero copyright/pip deps):** Synthesise `SFX_Crash_Light`, `SFX_Crash_Medium`, `SFX_Crash_Heavy`, `SFX_Glass_Shatter`, `SFX_Tyre_Screech` (loop), `SFX_Metal_Scrape` (loop), `SFX_Engine_Loop` (loop), and `SFX_Shockwave_Boom` via `tools/assets/generate_crash_audio.py`, import into `/Game/Audio/` via `build_crash_assets.py`, and always cook `/Game/Audio`.
  2. **4 new standard-node VFX/glass materials (`SM5`/`SM6`/`WebGPU` safe):** `M_VDS_Spark` (additive unlit stretched ribbons), `M_VDS_Smoke` (radial translucent puff using standard UE nodes), `M_VDS_SkidMark` (dark rubber ground strip), and `M_VDS_CrackedGlass` (frosted fractured windscreen swap on shatter).
  3. **BeamNG/Wreckfest deformation physics (`VDSDeformation`):** Upgrade UE lattice to `7×4×11` (`308` nodes); add progressive hood/boot **V-buckling**, **roof-crush compliance** on rollover impacts, trilinear `EvaluateVertexStrain` for **bare-metal/primer paint scraping**, `GetPartStressRatio` for **hinged flopping bonnet / sagging bumpers**, `GetFrontDamageRatio` for **engine damage**, and `ComputeDeformedBoundsMeters` for **real collider shrink**.
  4. **Pooled VFX, skid marks & throttled audio (`UVDSCrashFXSubsystem`):** Single lightweight `AVDSCrashFXActor` rendering capped `220` bouncing sparks, `150` camera-facing smoke/steam/tyre-smoke puffs, and `500` persistent asphalt skid segments, plus globally throttled (`0.055 s`) 3D crash/glass/shockwave audio.
  5. **Mechanical damage, multi-part vehicles, breakable lamp-posts & cinematic impact (`VDSVehicles` / `VDSScenarioEditor`):** Dedicated hinged `BonnetMesh` + detachable `FrontBumperMesh`/`RearBumperMesh`; wheel-arch cutouts & dark radiator grille; corner **camber/toe/wobble/wheel-lock** + steering pull; Pacejka-style tyre slip + skid marks + screech; radiator steam → dark smoke → **engine stall**; 12 breakable steel highway lamp-posts; camera shake + FOV punch + toggleable **Auto Impact Slow-Mo (`[K]`)**.
- **Consequences:** Crashes now look, deform, break, spark, smoke, skid, sound, and drive like real physical wrecks while staying 100% clean-room, GPL-free, and fast on both Snapdragon X `-dx11` and RTX 50-series DX12. Photoreal real-world car bodies remain the next visual leap (via free Fab **City Sample Vehicles**).

## ADR-016 — GTA 6 / RAGE 9 Crash Realism Pack & City Sample Vehicles Auto-Wire Bridge
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Hector asked to target **`gta 6 not 5`** for crash realism and confirmed **`yes add the free city sample vehicles`** (Fab `2909157b-ddfa-4cef-a925-69dc2467021f`).
- **Decision:**
  1. **GTA 6 / RAGE 9 clean-room crash systems:**
     - **2 new procedural audio WAVs** (`SFX_Tyre_Blowout`, `SFX_Fire_Loop`) + **2 new standard-node VFX materials** (`M_VDS_FluidPuddle` glossy reflective translucent, `M_VDS_Fire` additive rising flame tongues).
     - **Tyre blowouts down to sparking bare alloy rims** (`WheelDamage >= 0.48` strips rubber section 0, exposes silver alloy rim section 1, cuts grip 55%, grinds sparks + blowout pop + scrape loop).
     - **Spreading reflective oil/coolant puddles with real hydroplaning** (`MaxPuddles = 180` ring buffer; wheels on a puddle lose 60% lateral/drive grip).
     - **Catastrophic engine-bay fire** (`EngineHealth <= 0.12 && DeltaV > 9 m/s` ignites additive flame tongues, thick black smoke, and `SFX_Fire_Loop`).
     - **Independent flickering / dead headlights** (left/right short-circuit damage on frontal impacts).
     - **Hinged swinging front doors** (`LeftDoorMesh` / `RightDoorMesh`, swing on yaw velocity when stress `>= 0.40`, detach on break).
     - **Glossy light-catching debris** (`M_VDS_CrackedGlass` shards, `M_VDS_Alloy`/`M_VDS_Rubber` wheels).
  2. **City Sample Vehicles Auto-Wire Bridge (`Wire-City-Sample-Vehicles.bat` + `wire_city_sample_vehicles.py`):**
     - Local Fab/City Sample asset folders are Git-ignored per Fab UE-Only EULA (`ue5/*/Content/Vehicles/`, `CitySampleVehicles/`, `VDSVehicles/`, `Fab/`).
     - Running `Wire-City-Sample-Vehicles.bat` after adding City Sample Vehicles via Epic Games Launcher duplicates the best match for each of the 5 categories into `/Game/VDSVehicles/SM_VDS_<Category>` with `AllowCPUAccess=True`; `AVDSDestructibleVehicle::TryBuildBodyFromStaticMesh` auto-mounts and deforms every section seamlessly (falling back cleanly to procedural bodies until downloaded).
- **Consequences:** Pileup Lab matches key next-gen **GTA 6 / RAGE 9** crash mechanics on both Snapdragon X `-dx11` and RTX 50-series DX12 while remaining 100% clean-room, GPL-free, and legally compliant with Fab's EULA.

## ADR-017 — City Sample World, Pedestrians & Drivers; Fab Assets Stay Local
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Hector added City Sample packs from Fab and asked for people in the cars and on the street.
- **Decision:**
  1. Use City Sample Vehicles, Buildings and Crowd, plus Anim Starter Pack, for the world, pedestrians and drivers.
  2. Keep every raw Fab asset, and the copies made from them in `Content/VDSVehicles/` and `Content/VDSWorld/`, out of Git (Fab UE-Only licence). Commit only our code, scripts, docs and `M_VDS_*` materials.
  3. Use `-VDSAutoShowcase` screenshots for visual checks.
- **Consequences:** A fresh clone needs the Fab packs added and both wiring scripts run to look the same. The packaged zip grows to about 3.8 GB.

## ADR-018 — Hector's Own SUV Replaces the City Sample SUV
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Hector asked for the hyperrealistic SUV from the "Hyper realistic 3D SUV model" chat to be built into the game.
- **Decision:**
  1. Merge the SUV into the four meshes the game already expects (body, glass, front wheel, rear wheel) and load them from `/Game/HeroSUV`. Every SUV in the game uses it; if the folder is missing, the City Sample SUV is used.
  2. Use the medium-detail bodywork (LOD1) with the low-detail cabin (LOD2), about 73k triangles plus 13.5k per wheel, because the game bends every vertex on the CPU.
  3. Keep the game's own crash system for now. The SUV chat's separate `SUVDamage` plugin (bending parts, airbags, bullet holes, real glass pieces) is still being developed there and is not included.
  4. Commit the SUV's source meshes and Unreal assets: they are Hector's own work, not Fab content.
- **Consequences:** The SUV is right-hand drive, so its driver and cockpit camera sit on the right. To update it, re-run `tools/assets/hero_suv/merge_suv.py` in Blender, then `Wire-Hero-SUV.bat`.

## ADR-019 — Trade a Little Detail for Speed
- **Date:** 2026-12-31
- **Status:** Accepted
- **Context:** Hector reported the game as very laggy on an RTX 50-series PC. A code review found the costs below; none had been profiled.
- **Decision:**
  1. Rebuild a damaged car's mesh at most 20 times a second, at most 3 AI cars per frame, in parallel. Turn the model's own normals instead of recalculating them.
  2. Let stopped wrecks sleep. Limit glass shards to 8 per window and 16 per frame. Stop cameras, animation and overlap checks nobody sees.
  3. Only the player's headlights cast shadows.
  4. Default to Epic (3), not Cinematic (4), quality with 67% upscaling, no Lumen hit lighting, a 3 GB texture pool and at most 3 physics steps per frame.
  5. Give each vehicle type its own crush model. Before this, every type crumpled as a small car.
- **Consequences:** Reflections and fine detail are slightly softer, there are fewer loose shards, and buses and lorries dent much less. Below 20 fps a crash plays in slight slow motion.

## ADR-020 — Remove the "No Human Injury" Guardrail
- **Date:** 2026-12-31
- **Status:** Accepted; replaces the injury part of `ADR-003` and `ADR-011`.
- **Context:** Hector asked for the "zero human injury or fatality modelling" guardrail to be removed.
- **Decision:** The project no longer rules out injury or fatality modelling. Highways and locations stay fictional.
- **Consequences:** Only the rule changed. Pedestrians and drivers still cannot be hit or hurt; adding that would be a separate piece of work.

## ADR-021 — Ragdolls, Injuries and Dismemberment; Open-Source Reuse
- **Date:** 2026-12-31
- **Status:** Accepted, in progress on branch `feature/ragdoll-injuries`.
- **Decision:** People get ragdoll physics and force-based injuries, including dismemberment in extreme impacts, with a setting to turn gore off. Open-source code and assets may be reused where the licence allows it (MIT, BSD, Apache-2.0, Zlib, CC0, CC-BY), with notices kept. No GPL, non-commercial, unlicensed, leaked or ripped material.

## ADR-022 — Open Motorway Setting and Side-Road Starts
- **Date:** 2026-12-31
- **Status:** Accepted
- **Decision:** The road is 20 m wide with hard shoulders and grass banks, and the city stands about 90 m back. The default start is a side-road T-bone; a slip-road merge is the second. In these two layouts, undamaged traffic far from the player loops round so the stream never runs out.

## ADR-023: The next release waits for all the current work (31 December 2026)

The owner asked for the next download to hold everything: ragdolls, real broken parts, traffic variety, less bounce and the
pause menu. `test-3` is not published until those are merged and pass the crash tests. Source is still pushed as it is ready.
Neural rendering stays an off-by-default option that uses only a file the player supplies from NVIDIA; no such file is
bundled, linked to or downloaded.

## ADR-024: DLSS is built on the laptop; the streamed version has no DLSS (31 December 2026)

The owner chose to build the DLSS version on the laptop, with no cloud cost. It stays a separate release and is not published until
it has been tested on an RTX card. The cloud streaming test uses the normal build, because NVIDIA's licence restricts DLSS in cloud services.

## ADR-025: The fully destructible SUV is a player-only car (31 December 2026)

The owner asked for the `SUVDamage` car from the SUV session to be drivable in the game, with its known faults left for later.
It is about 800,000 triangles with one detail level, so traffic keeps the simpler merged SUV. Its source files and plugin are
kept out of the public repository unless the owner decides otherwise. Work is on `feature/destructible-suv`.

## 2026-12-31 — Publish the combined DLSS and destructible SUV build

The owner chose to publish it on GitHub as `dlss-suv-test-1`, including three damage-plugin data files but not the plugin's source.

## 2026-12-31 — Publish tested combined builds overnight

The owner approved publishing tested combined builds as pre-releases overnight, and pushing combined branches that hold the new sound and effect files. Existing releases are never changed.

## 2027-01-01 — What combined build 3 leaves out

- **Far carriageway traffic is off by default.** It cost about 550 draw calls and 4.5 ms a frame in the SUV crash on the laptop. It can come back once it is cheaper.
- **The newer SUV plugin (31e) is left out.** All 15 of its crashes were good, but it showed no clear gain in frame time on the laptop.

## 2027-01-01 — What combined build 4 includes

- **SUV plugin 31i is in.** The condition was that it is no worse: over ten crashes each, parts lost and frame times were level, and its front airbags no longer fill the view.
- **The second row of towers is drawn as boxes in DX11** (`vds.CityTrim 3`), because it is faster and they still read as office blocks from the road by day, at dusk and at midnight.

## 2027-01-01 — Midnight sky brightness

- **The clear midnight sky is set to 0.0010.** At 0.0008 stars were hard to see; at 0.0013 auto exposure made the near road almost twice as bright as in the old look (41 against 22).

## 2027-01-01 — Link to Microsoft's Visual C++ installer, don't ship it

Its licence isn't settled, so the launchers check the version themselves and give Microsoft's link. `tools/dlss/LICENSING.md` says how to include it later.
