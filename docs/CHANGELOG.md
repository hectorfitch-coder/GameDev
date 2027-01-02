# Changelog

## 2027-01-01 — Menu screens

- The M1 has no footways, so 14 people now wait in pairs on its near hard shoulder, as if broken down (`UK::WaitingX`, off with People near the road).
- Everything but driving is now chosen in menus (`docs/menus.md`): first start, title, job board, setup, build, results, pause, options and codes to beat, all in one widget (`SVDSGameMenu`), by mouse, keys or pad. The old menu is kept for Graphics, Controls and Credits.
- The keys that changed settings are gone. `-VDSMenu=<screen>` opens one screen; `-VDSMenuShots` saves a picture of each to `Saved/MenuShots` and quits.
- Gore is saved as off, low or full, and volumes are saved where the game has them. Menus have music and sounds.
- Not yet compiled in Unreal. The native tests pass.

## Music, volume settings and the hush before impact (test 7)

- Console variables `vds.VolumeMaster`, `VolumeEffects`, `VolumeMusic` and `VolumeInterface` (0 to 1, heard squared), applied to every sound.
- `UVDSMusicSubsystem`: menu, driving and results music once `SetScreen` is called; music and the player's engine, road and wind hush just before an impact; no music over a crash. The rules are `VDS::MusicDirector`, with core tests.
- `import_crash_fx.py` imports the tracks listed in `sources/music/MUSIC.json` as streamed, looping waves. The 12 tracks are CC0 loops by Abstraction (Tallbeard Studios).

## 2026-12-30 — Initial Foundation, UE 5.9 Scaffold, Native Core Verification & Browser Feasibility

- Assessed local machine (`ASUS Vivobook S 14 S3407QA`, Windows 11 ARM64, Snapdragon X, Adreno X1-45 `128 MB` dedicated VRAM, `15.6 GB` RAM, `495.1 GB` free `C:`) against **Unreal Engine 5.9** requirements; documented exact blockers in `docs/environment-blockers.md` without substituting engines.
- Audited licences, maintenance status, and UE 5.9 compatibility for all 8 prompt-referenced repositories/assets plus paid Fab alternatives in `docs/dependencies-and-licenses.md`.
- Initialised Git repository (`main`) with UE 5.9 `.gitignore` and `README.md`.
- Built genuine UE 5.9 C++ modular scaffold under `ue5/VehicleDestructionSandbox/`: `.uproject`, DX12/SM6/Lumen/Nanite/Chaos/Replay INI configs, target rules (`Unreal5_9`, C++20), and 5 modules (`VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`).
- Implemented pure engine-independent C++17 simulation core (`DeformationMath`, `DeformationLattice`, `ChainReactionScorer`, `ScenarioModel` with self-contained JSON serialiser/parser, `TrafficLODSimulator`).
- Compiled and ran native MSVC 14.44 ARM64 (`/std:c++17 /O2 /W4 /WX`) test suite (**18 passed, 0 failed**) and **10/25/50/100-vehicle benchmark** (`docs/benchmarks/initial-deformation-benchmark.md`).
- Built and smoke-tested zero-dependency Node.js (`v24.22.1`) browser feasibility / Pixel Streaming JSON protocol probe (`tools/browser-feasibility/`), documenting findings in `docs/browser-feasibility.md`.
- Created all mandatory project docs (`INDEX.md`, `CHANGELOG.md`, `decisions.md`, `open-questions.md`, `handover.md`).

## 2026-12-30 (Pivot) — UE 5.9 Native WebAssembly + WebGPU Primary (£0 Compile-Once Workflow)

- **Decision (`ADR-006`, supersedes `ADR-004`):** Locked **UE 5.9 Native WebAssembly + WebGPU** as primary browser delivery for £0 static hosting; kept `PixelStreaming2` disabled as optional override.
- Updated `VehicleDestructionSandbox.uproject` (`TargetPlatforms`: `["Win64", "Wasm"]`, `PixelStreaming2`: `false`) and `Config/DefaultEngine.ini` (Mobile/WebGPU + DX11 laptop-friendly defaults; commented Desktop RTX Lumen/Nanite preset preserved).
- Added one-time build kit under `tools/wasm-build/`: `build_ue59_wasm.ps1` (pinned Emscripten `6.0.10`, `-UseInstalledEngine`, `-MakeInstalledBuild`, `-IncludeRmc`, `-DryRun`), `static-hosting/_headers` (COOP/COEP for Cloudflare Pages/Netlify), and `BORROWED-PC-CHECKLIST.md` ("Compile Once, Create Forever").
- Upgraded `tools/browser-feasibility/` (`server.mjs` + `index.html`) with COOP/COEP headers, `/api/wasm-readiness`, WebAssembly SIMD128 validation, and live readiness verdict banner.
- Verified `build_ue59_wasm.ps1 -DryRun` & `-MakeInstalledBuild -IncludeRmc -DryRun` (exit 0), browser probe (`HTTP 200`, `COOP: same-origin`, `COEP: require-corp`, `emsdk: 6.0.10`), and native `vds_tests.exe` (`18 passed, 0 failed`).
- Zero software installed on this laptop (awaiting Hector's explicit yes for Epic Games Launcher + `emsdk 6.0.10`).

## 2026-12-30 (Path A Toolchain Install & WebAssembly SIMD128 Verification)

- **Installed Epic Games Launcher** via `winget` (`WINGET_EXIT=0`, `C:\Program Files\Epic Games\Launcher\Portal\Binaries\Win64\EpicGamesLauncher.exe`).
- **Installed & activated pinned Emscripten SDK `6.0.10`** at `C:\emsdk` using `EMSDK_ARCH=x86_64` (upstream precompiled Windows x64 binaries running via Prism on ARM64); persisted `WASM_EMSDK_ROOT=C:\emsdk` and `EMSDK_ARCH=x86_64` user env vars.
- Added `tools/native-bench/build_and_run_wasm.ps1` and verified clean compile under `em++ 6.0.10 -std=c++17 -O2 -Wall -Wextra -Werror -msimd128` (**0 warnings, 0 errors**).
- Verified **`vds_tests_wasm.js`: `18 passed, 0 failed`** and measured **10/25/50/100-vehicle WebAssembly SIMD128 benchmarks** (`0.008–0.023 ms/frame` avg, `90.9–379.9 KB` mem, exact parity with native ARM64). Updated `docs/benchmarks/initial-deformation-benchmark.md`.

## 2026-12-30 (Milestone 1 UE 5.9 C++ Gameplay Completion While UE 5.9 Downloads)

- Added `EVDSGamePhase` and `AVDSGameMode` (`VDSCore`) coordinating the 4 gameplay phases (`ScenarioSetup`, `Driving`, `PhysicsSimulation`, `ResultsAndReplay`) without circular module dependencies; set as `GlobalDefaultGameMode` in `Config/DefaultEngine.ini`.
- Added `UVDSScoringSubsystem` (`VDSDeformation`) wrapping `VDS::ChainReactionScorer` (fictional property damage only; zero human injury fields).
- Added built-in `ProceduralMeshComponent` support to `UVDSDeformationComponent` (`ADR-007`) for zero-dependency Wasm-safe real-time vertex deformation, forwarding impact damage straight into `UVDSScoringSubsystem`.
- Added `AVDSHighwayAIController` (lane-keeping PID via `ChaosWheeledVehicleMovementComponent`, yields immediately to Chaos physics on collision), `AVDSSpectatorPawn`, and `AVDSPlayerController` (driving/spectator toggle, camera cycling, instant reset, transport-agnostic `ExecuteCommandEnvelope` router).
- Added `tools/wasm-build/test_local_ue59.ps1` (`-CheckOnly`, `-PackageWasm`, `-LaunchEditor`) and verified `-CheckOnly` (exit 0).
- Re-verified native MSVC ARM64 (`18/18` passed) and Emscripten `6.0.10` Wasm SIMD128 (`18/18` passed).

## 2026-12-30 (Real UE 5.9.0 Compile, Module Load & Live `-dx11` Editor Launch!)

- Located **UE 5.9.0** (`++UE5+Release-5.9`, CL `61469031`) at `C:\Users\hecto\Epic Games\UE_5.9`.
- Installed **`.NET 10 SDK` (`10.0.405` ARM64)** and **`.NET Framework 4.8.1 Developer Pack`** (`NetFxSDK`) via `winget`.
- Fixed `.uproject` (removed non-plugin `MassEntity`, enabled built-in `ProceduralMeshComponent`), upgraded both `.Target.cs` files to `BuildSettingsVersion.V8`, added `VDS_CORE_API` DLL export macro to pure C++17 core headers (keeping them 100% engine-independent), and updated `test_local_ue59.ps1` to run UBT/UAT through UE's bundled `win-x64` `.NET 10` on ARM64 (avoiding `blake3_dotnet.dll` mismatch).
- **Compiled `VehicleDestructionSandboxEditor Win64 Development` cleanly (`Result: Succeeded`, 17/17 link actions)** against real UE 5.9.0.
- **Re-verified** both native MSVC ARM64 (`18/18` passed) and Emscripten `6.0.10` Wasm SIMD128 (`18/18` passed) after `VDS_CORE_API` edits.
- **Verified headless boot (`UnrealEditor-Cmd.exe`):** all 5 modules (`VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`) loaded cleanly, asset registry built (`9,085` assets, `120.2 MiB`), `478 MB` RAM.
- **Launched live GUI Editor (`UnrealEditor.exe -dx11`):** running cleanly (`PID 2824`, `932 MB` RAM, title `Unreal Editor - VehicleDestructionSandbox`).
- Confirmed UE 5.9.0 Launcher `Engine\Platforms\Wasm` contains only `AutomationScripts\net10.0\` (no Wasm runtime libs) → recorded `ADR-008` (local `-dx11` development + brother's one-time x64 source build for browser export).

## 2026-12-30 (Pileup Lab Milestone 1 Playable Build & GitHub Push)

- **Official game title adopted (`ADR-009`):** **Pileup Lab** (`DefaultGame.ini`, `.uproject` description, HUD, `README.md`, Obsidian).
- Implemented self-contained procedural Milestone 1 prototype in UE 5.9.0 C++:
  - `VDSVehicles`: `AVDSDebrisPiece` (detached bumpers, bonnets, doors, wheels, glass shards, roadside barrels) and `AVDSDestructibleVehicle` (5 sculpted silhouettes: Car/SUV/Van/Bus/Lorry; 4-corner raycast spring-damper suspension & traction; bound to `UVDSDeformationComponent` for live permanent crumpling; 1P/3P/Exterior cameras; highway AI that yields on collision).
  - `VDSScenarioEditor`: `AVDSHighwayArena` (600 m 4-lane closed-course highway, Jersey barriers, gantries, destructible barrels, live weather lighting/fog/grip, 10/25/50 fleet presets, pooled debris cap), `AVDSSandboxHUD` (live speed/damage/mode/property-damage Canvas UI), `AVDSSandboxPlayerController` (full KB/mouse/gamepad + Scenario Editor + slow-mo/pause/reset + JSON save/load + Replay), and `AVDSSandboxGameMode`.
- Switched startup map from heavy `OpenWorld` to lightweight `/Engine/Maps/Templates/Template_Default`.
- Added one-click root launcher [`Play-Pileup-Lab.bat`](../Play-Pileup-Lab.bat).
- **Compiled cleanly against UE 5.9.0 (`Result: Succeeded`, final incremental link `17.45 s`).** Fixed 3 minor Unreal C++ issues (`SpectatorPawn` shadow, `FRandRange(float)` overload ambiguity, `Player` shadow).
- Wired `origin` to private GitHub repo `https://github.com/hectorfitch-coder/GameDev.git` and pushed `main`.

## 2026-12-30 (MAX RTX Defaults, Dual-Mode Standalone Package, Pixel Streaming & DLSS 5 Handoff)

- **Decision (`ADR-010`):** Adopted dual-mode Win64 packaging with MAX UE 5.9 RTX defaults, retained `-dx11` / `SM5` fallback for Snapdragon X ARM64, re-enabled `PixelStreaming2` for optional private streaming, and documented the Antigravity DLSS 5 handoff for Hector's brother's confirmed **Windows x64 + NVIDIA RTX 50-series (Blackwell) + 32 GB RAM** PC.
- Upgraded `ue5/VehicleDestructionSandbox/Config/DefaultEngine.ini` to **MAX UE 5.9 RTX graphics defaults**: `DefaultGraphicsRHI_DX12`, `PCD3D_SM6`, `r.DynamicGlobalIlluminationMethod=1`, `r.ReflectionMethod=1`, `r.Lumen.HardwareRayTracing=True`, `r.Lumen.Reflections.HardwareRayTracing=True`, `r.Nanite=True`, `r.Shadow.Virtual.Enable=1`, `r.RayTracing=True`, and Cinematic TSR (`r.AntiAliasingMethod=4`), while keeping `PCD3D_SM5` so `-dx11` fallback still works.
- Enabled **`PixelStreaming2`** in `ue5/VehicleDestructionSandbox/VehicleDestructionSandbox.uproject` and added `dist/` to `.gitignore`.
- Added root **[`Play-Pileup-Lab-Standalone.bat`](../Play-Pileup-Lab-Standalone.bat)** for Editor-free Snapdragon X play (`-dx11`, `1280×720`, low scalability).
- Added **`tools/pixel-streaming/` kit**: `Play-Pileup-Lab-MAX-RTX.bat`, `Start-Pixel-Streaming-Host.bat`, `PIXEL-STREAMING-GUIDE.md`, `README-FOR-BROTHER.txt`, and `AGENT-DLSS5-HANDOFF.md` (tailored for RTX 50-series Blackwell; dynamic `IConsoleManager` / `F8` toggle design keeps zero hard C++ link dependency on ARM64).
- Started background **`BuildCookRun Win64 Development`** packaging with **`-ubtargs="-NoUBA"`** to bypass an ARM64 Prism `rc.exe` hook crash under UBA.
- Updated `docs/dependencies-and-licenses.md` with optional unbundled entries for **NVIDIA DLSS 5 / Streamline UE 5.9 plugin** (proprietary Developer Portal licence, gated behind login + EULA) and free **Tailscale** for private Pixel Streaming.

## 2026-12-31 (Cheaper towers, windowed boxes, batch bot runs and first medals; not compiled in Unreal yet)

- City detail 1 draws tower parts down to about 5 pixels (at least 120 m) and walls to 500 m, the same at every view distance setting.
- `tools/unreal/import_scenery.py` also makes `M_VDS_Facade` from a picture by `tools/assets/scenery/make_facade.py`; the far-off tower boxes use it, their windows lit from dusk.
- `-VDSModeBot` takes several groups separated by semicolons, for headless fixed-step runs; the command is in `docs/game-modes.md`.
- Medals are provisional figures from one to three runs each.
- Head-On: lane 0 comes up from behind the player, so that a crash has traffic running into it.
- City detail 1 builds no tower of over 6,000 pieces.
- Sky light is three times as strong at golden hour and twice at noon; `vds.SkyFill` multiplies that.
- The grass on the hills is four times as large and turned, so that it no longer shows a grid.
- Tower walls are dropped as whole components that reach past where the box takes over, so tall towers keep their upper floors.
- A touch involves the player only once they have driven, or their car had moved 3 m before anything struck it: a parked car wins nothing.
- A scene save that cannot be moved into place is kept and `F9` loads it. A traffic key saves only the value it changes.

## 2026-12-31 — CDO Cook Fix, Verified Standalone Win64 Build & Brother Distribution Zip

- Fixed the single cook error (`FBodyInstance::GetSimplePhysicalMaterial : GEngine not initialized!`) by removing the redundant `ChassisBox->SetMassOverrideInKg(NAME_None, 1450.0f, true);` call from `AVDSDestructibleVehicle`'s constructor in `Source/VDSVehicles/Private/VDSDestructibleVehicle.cpp` (`ConfigureVehicle()` already applies the real category mass safely inside `BeginPlay()`).
- Re-ran **`BuildCookRun Win64 Development`** (`-cook -iterativecooking -build -stage -pak -archive -ubtargs="-NoUBA"`) — **`BUILD SUCCESSFUL`**, **`ExitCode=0`**, completed in **3m0s**. Packaged `VehicleDestructionSandbox.exe` directly under `dist\Win64\`.
- Updated `tools/pixel-streaming/package_brother_zip.ps1`, `Play-Pileup-Lab-Standalone.bat`, and `tools/pixel-streaming/Start-Pixel-Streaming-Host.bat` to match UE 5.9's flat `dist\Win64\` `-archive` layout (retaining `Windows\` and `WindowsNoEditor\` as fallbacks); verified CRLF/ASCII cleanliness (`LF_ONLY=0`, `NON_ASCII=0`).
- Built and verified **`dist\Pileup-Lab-Win64.zip`**: **`538.62 MB`**, **`56` files** (`56` entries), containing `VehicleDestructionSandbox.exe`, `Play-Pileup-Lab-MAX-RTX.bat`, `Start-Pixel-Streaming-Host.bat`, `README-FOR-BROTHER.txt`, and `AGENT-DLSS5-HANDOFF.md` at the archive root.

## 2026-12-31 (Staging → Driving Upgrade, Bigger Crash Systems & Peak UE 5.9 + 8K VT Pipeline)

- **Decision (`ADR-011`):** Adopted Staging Time → Driving Time gameplay loop with persistent custom layouts, kinetic crash props, MegaLights / Lumen HWRT Hit Lighting / full atmosphere stack, and 8K Virtual Texturing pipeline (`MaxLODSize=8192`).
- **Core Enums (`VDSCore/Public/VDSTypes.h`):** Appended `EVDSCrashPropType`, `EVDSStagingBrush`, `EVDSCrashPreset`, and `EVDSTimeOfDay` without touching pure C++17 core tests.
- **Deformed Normals & Tangents (`VDSDeformation`):** Cached triangles, UVs, rest normals, and rest tangents in `UVDSDeformationComponent`; recomputes deformed surface normals & tangents via `UKismetProceduralMeshLibrary::CalculateTangentsForMesh` so crumpled metal catches Lumen HWRT lighting accurately.
- **Bigger Crash Props (`VDSVehicles`):** Added `AVDSCrashProp` (`LaunchRamp` with sloped complex collision, 3,200 kg moveable `ConcreteBlockade`, and `HazardDrumCluster` triggering pure-physics 16 m kinetic shockwaves launching & crumpling nearby vehicles/debris; zero human injury modelling).
- **Vehicle Upgrades (`AVDSDestructibleVehicle`):** Added `bStagingFrozen` / `SetStagingFrozen`, heading-aware AI (oncoming `180°` & parked `90°` sideways roadblocks), Nitro Ram Overdrive (`2.15×` accel + heavy punch-through impulse), 7 glass shatter shards, finer `16×8×6` subdivision with metre-scaled world UVs, and **MegaLights** `USpotLightComponent` headlights.
- **Arena, Staging Presets & Atmosphere (`AVDSHighwayArena`):** Added persistent `StagedVehicles`/`StagedProps`, 5 curated big-crash presets (`HighwayPileup15`, `RushHourGridlock30`, `OncomingHeadOn40`, `MegaConvoyRamps55`, `StressPileup100`), `StartDrivingPhase()`, `CycleHeroVehicleCategory()`, `AdjustTrafficSpeedMps()`, `SpawnRunawayConvoyWave()` (`N` key), `MaxPooledDebris=450`, metre-scaled road UVs, `ASkyAtmosphere`, `AVolumetricCloud` (`m_SimpleVolumetricCloud_Inst`), real-time `ASkyLight`, Volumetric `AExponentialHeightFog`, unbound ACES `APostProcessVolume`, 10 gantry MegaLights spotlights, and `TimeOfDay` cycling (`Noon`/`GoldenHour`/`Dusk`/`Midnight`).
- **Controller, GameMode & HUD:** Launches straight into **STAGING TIME** frozen overview; `Enter`/`Tab`/`F1` starts **DRIVING TIME**; `1–8` brushes, `Wheel`/`Q`/`Z` `15°` rotate, `H` hero vehicle, `[`/`]` AI speed, `G` 5 presets, `L` time of day, `N` runaway wave, `R` resets preserving custom staged setup; bold top-centre Phase Banner + context-aware bottom keybind bar.
- **Peak UE 5.9 & 8K Pipeline:** Enabled MegaLights (`r.MegaLights.Enable=1`), Lumen HWRT Hit Lighting (`LightingMode=2`), Volumetric Clouds/Fog, `r.VirtualTextures=True`, `MaxAnisotropy=16`, `r.Streaming.PoolSize=6144`, `Nanite.MaxPixelsPerEdge=1`, `VSM MaxPhysicalPages=8192` in `DefaultEngine.ini`, plus `DefaultDeviceProfiles.ini` (`MaxLODSize=8192`). Kept Snapdragon X `-dx11` safety overrides in `Play-Pileup-Lab-Standalone.bat`. Added `tools/assets/fetch_polyhaven_8k.ps1` (`-DryRun` verified) and `docs/peak-graphics-8k-guide.md`. Updated `README-FOR-BROTHER.txt` & `AGENT-DLSS5-HANDOFF.md`.
- **Verification & Repackaging:**
  - `fetch_polyhaven_8k.ps1 -DryRun`: exit `0`.
  - Native MSVC ARM64 (`vds_tests.exe`): **`18 passed, 0 failed`** (`0.010 ms/frame` @ 100 vehicles).
  - Emscripten `6.0.10` Wasm SIMD128 (`vds_tests_wasm.js`): **`18 passed, 0 failed`** (`0.021 ms/frame` @ 100 vehicles, exact deterministic parity).
  - All 3 `.bat` launchers verified pure ASCII + CRLF (`LF_ONLY=0`, `NON_ASCII=0`).
  - `VehicleDestructionSandboxEditor Win64 Development -NoUBA`: **25/25 actions, `Result: Succeeded` (`ExitCode=0`, 183.11 s)**.
  - `BuildCookRun Win64 Development -iterativecooking -ubtargs="-NoUBA"`: **`BUILD SUCCESSFUL`, `ExitCode=0` (`4m2s`)**.
  - Rebuilt & verified **`dist\Pileup-Lab-Win64.zip`**: **`538.8 MB`**, **`56` files** (re-stripped auto-appended `[AndroidFileServerRuntimeSettings]` `SecurityToken` from `DefaultEngine.ini`).

## 2026-12-31 (AWS Cloud Zero-Brother Path: GPU Quota Requests + Live `c7i.8xlarge` Spot UE 5.9 Wasm Build)

- **Decision (`ADR-012`):** Moved UE 5.9 Wasm/WebGPU compilation off brother's PC onto a one-off, self-terminating **AWS EC2 `c7i.8xlarge` Linux Spot** instance in `eu-west-2`, and submitted free GPU quota increases (`0` → `8` vCPUs) to unlock AWS virtual GPUs (`g5` / `g6` / **`g7e` RTX PRO 6000 Blackwell**).
- **Verified Epic Games ↔ GitHub access:** `EpicGames/UnrealEngine` branch `5.9` (`7db6902dcb96f9b7ae805b2f3a5df2eb951d36af`) accessible via `hectorfitch-coder`.
- **Submitted free AWS GPU Service Quota increases (`eu-west-2`, `account 821421640982`):**
  - `L-3819A6DF` (`All G and VT Spot Instance Requests`, `0` → `8` vCPUs): ID `347c72c234b0479b974257272e98fab979Hy1mKe` (`PENDING`).
  - `L-DB2E81BA` (`Running On-Demand G and VT instances`, `0` → `8` vCPUs): ID `5661e905b96b44ca8550274e3e3c447dvXAIz0mp` (`PENDING`).
- **Confirmed live AWS London GPU offerings:** `g5.xlarge` (NVIDIA A10G 24 GB, `$0.31/hr` Windows Spot), `g6.xlarge` (NVIDIA L4 24 GB, `$0.53/hr` Linux / `$1.10/hr` Windows Spot), and **`g7e.2xlarge` (NVIDIA RTX PRO 6000 Blackwell Server Edition 96 GB GDDR7, `$1.44/hr` Windows Spot in `eu-west-2a`!)**.
- **Added Wasm build kit (`dd91967`):** `Config/Wasm/WasmEngine.ini` (disables Lumen/Nanite/MegaLights/VSM/VT/Volumetric clouds for WebGPU/Mobile Forward), `tools/wasm-build/presign_s3_put.py` (zero-dependency SigV4 GET/PUT presigner), and `tools/wasm-build/aws_spot_ue59_wasm.ps1` (`-DryRun`, `-CheckStatus`, `-Download`).
- **Provisioned hardened AWS build infrastructure (`eu-west-2`):**
  - Private S3 bucket `pileup-lab-wasm-build-821421640982` (all public access blocked, 7-day auto-expiry lifecycle, SigV4 presigned PUT smoke test passed).
  - Egress-only Security Group `sg-074327fac0ac69633` (`Inbound: []`).
- **Launched self-terminating `c7i.8xlarge` Spot builder (`RunId: 20261231-014551`):**
  - Instance **`i-0ff79d92a810caae9`** in **`eu-west-2b`** (`32 vCPUs`, `64 GB RAM`, `250 GB gp3` encrypted `DeleteOnTermination=true`, IMDSv2 required, `MaxPrice=0.80`, `shutdown -h +240`, `InstanceInitiatedShutdownBehavior=terminate`).
  - Confirmed boot (`PHASE:SYSTEM_DEPS`, `2.0G/242G` disk, `1.1Gi/61Gi` RAM) and **immediately deleted `s3://pileup-lab-wasm-build-821421640982/tmp/20261231-014551/bootstrap.sh`** so zero GitHub tokens remain in S3.
  - Scheduled automatic 20-minute status check-in.

## 2026-12-31 (SUCCESS — UE 5.9 Shipping WebAssembly + WebGPU Build Complete!)

- **AWS Spot Run 5 (`RunId: 20261231-052432`, `i-041aeeadc137975f5`, `eu-west-2b`, `c7i.8xlarge`) SUCCEEDED (`PHASE:DONE RESULT=SUCCESS exit=0`)** and auto-terminated cleanly at `06:49:51Z` (`85 mins` ≈ `$0.78` / `~62p`). Total across all runs (Runs 1–5) ≈ `~$2.45` (`~£1.95`).
- **Root fixes applied across Runs 1–5 (`5f1013d`):**
  1. Kept `shred -u /tmp/bootstrap.sh` strictly inside `EXIT` trap (avoiding non-root permission error & lazy bash EOF).
  2. Installed Ubuntu 24.04 headless GTK3/ATK/X11/Vulkan runtime libs (`libatk1.0-0t64`, `libgtk-3-0t64`, etc.) + `brotli zstd` so `UnrealEditor-Cmd` loads `libUnrealEditor-MainFrame.so` cleanly (`MainFrame deps OK`).
  3. Added required **`-package`** flag to `BuildCookRun` (both in Run 5 and committed to `tools/wasm-build/build_ue59_wasm.ps1`).
- **Downloaded & verified local artifact:** **`dist\Wasm\Pileup-Lab-Wasm.zip`** (**`109.95 MB`**, `115,293,724` bytes, **`55` files**):
  - `index.html`, `_headers` (COOP/COEP), `sw.js`, `wasm-play.js`, `wasm-compat.js`.
  - `VehicleDestructionSandbox-Wasm-Shipping.wasm` (`143.71 MB` raw / **`26.47 MB` Brotli `.wasm.br`** — lowered 32-bit Memory64, runs in all Chromium browsers).
  - `VehicleDestructionSandbox-Wasm.ucas` (`25.53 MB`), `VehicleDestructionSandbox-Wasm.pak` (`8.88 MB`), `SF_WEBGPU_ES3_1_DEFERRED` WebGPU shaders (+ `.br` pre-compressed).
- **Hosting note:** Largest file (`26.47 MB` `.wasm.br` / `143.71 MB` `.wasm`) exceeds Cloudflare Pages' `25 MiB` per-file limit → host permanently for £0 on **Itch.io** (built-in `SharedArrayBuffer` toggle, up to 1 GB) or **AWS S3 + CloudFront** (always-free 1 TB/mo egress).
- **GPU quotas (`eu-west-2`):** `L-3819A6DF` & `L-DB2E81BA` remain `CASE_OPENED`.

## 2026-12-31 (LIVE ONLINE — Pileup Lab UE 5.9.0 WebAssembly + WebGPU on AWS CloudFront!)

- **Added reusable deploy script:** `tools/wasm-build/deploy_cloudfront.ps1` (`-SkipUpload`, `-SkipWait`, `-DryRun`).
- **Deployed `dist\Wasm\Pileup-Lab-Wasm.zip` live to AWS London (`eu-west-2`) S3 + CloudFront (`PriceClass_100`, HTTP/2 & HTTP/3):**
  - **Live HTTPS URL:** **`https://d1vqyslcwi8mm5.cloudfront.net/`**
  - **Private S3 bucket:** `pileup-lab-web-821421640982` (`eu-west-2`, public access blocked, least-privilege OAC bucket policy with `AWS:SourceArn`).
  - **Uploaded:** `32` objects (`22` Brotli pre-compressed with `Content-Encoding: br`, **`64.73 MB` total wire size**).
  - **CloudFront OAC:** `E3TZY1EBRK23PU`, **Response Headers Policy:** `PileupLab-COOP-COEP` (`ebcc0fe2-3ea2-4e5d-ad4b-1984e81df174`), **Distribution:** `E38R4EQ6C3T51C`.
- **Live smoke test verified (`curl.exe -sI -H "Accept-Encoding: br"`):**
  - `/` → `HTTP/1.1 200 OK`, `text/html; charset=utf-8`, `Content-Encoding: br` (`11,727` B), `COOP: same-origin`, `COEP: require-corp`, `CORP: same-origin`, `HSTS`.
  - `/VehicleDestructionSandbox/Binaries/Wasm/VehicleDestructionSandbox-Wasm-Shipping.wasm` → `200 OK`, `application/wasm`, `Content-Encoding: br` (`27,760,347` B / `26.47 MB`), `COOP/COEP/CORP`.
  - `/wasm-manifest.json` & `/wasm-cache.json` → `200 OK`, `application/json; charset=utf-8`, `no-cache`, `COOP/COEP/CORP`.
- **Pre-flight checked:** `0` running EC2 instances; London (`eu-west-2`) GPU quotas `L-3819A6DF` (Case `179868143800636`) & `L-DB2E81BA` (Case `179868143900226`) still `CASE_OPENED` (`Value: 0.0`).

## 2026-12-31 (Visual Overhaul — 4K CC0 Poly Haven PBR Textures, 10 Real UE 5.9 Materials, Multi-Section Deformation & HUD Fix)

- **Root-cause fix for flat beige/white look (`ADR-014`):** `/Engine/BasicShapes/BasicShapeMaterial` ignored vertex colours, `Template_Default`'s `Floor` brown checkerboard clipped through at `Z=0`, daytime lighting/exposure was washed out (`SunIntensity=5.4`, `AutoExposureBias=+0.15`, headlights on), and top HUD cards overlapped at `1280×720`.
- **Automated CC0 PBR pipeline:** Added `tools/assets/download_4k_pbr.ps1` (downloads 4K JPG `Diffuse`, `nor_dx`, `Rough`, plus `Metal` on `corrugated_iron` for `asphalt_02`, `concrete_wall_008`, `corrugated_iron`, `aerial_grass_rock` into Git-ignored `Content/RawTextures/`) and `tools/assets/build_pbr_materials.py` (enabled Editor-only `PythonScriptPlugin` in `.uproject`; added `+DirectoriesToAlwaysCook` for `/Game/Materials` and `/Game/Textures` in `DefaultGame.ini`).
- **Generated 10 compiled UE 5.9 PBR `.uasset` materials (`-dx11 -AllowCommandletRendering`, `ExitCode=0`):** `M_VDS_Asphalt`, `M_VDS_Concrete`, `M_VDS_Steel`, `M_VDS_Grass`, `M_VDS_CarPaint` (`MSM_ClearCoat` + `VertexColor`), `M_VDS_CarGlass` (glossy dark tinted), `M_VDS_Rubber`, `M_VDS_Alloy`, `M_VDS_Emissive` (`8×` emissive headlights/taillights), `M_VDS_VertexColorPBR`. Largest texture `.uasset`: `17.00 MB` (in-game `max_texture_size=2048`).
- **Multi-section deformation:** Added `BindAllDeformableProceduralMeshSections` to `UVDSDeformationComponent` so every material section on a vehicle body deforms seamlessly with recomputed normals/tangents and resets cleanly.
- **Multi-section world, vehicle, prop, debris & HUD upgrades:**
  - `AVDSHighwayArena`: destroys `Template_Default` `Floor`/`SkySphere` actors; splits `RoadVisualMesh` into 6 PBR sections (grass verges/berms, weathered asphalt deck, yellow/white lane lines, concrete Jersey barriers, steel gantries, green motorway signs with white borders); balances exposure (`-0.35`), bloom (`0.35`), vignette (`0.22`), sun (`Noon=3.2`, `GoldenHour=2.6`, `Dusk=1.1`, `Midnight=0.22`), and keeps headlights OFF during `Noon`/`GoldenHour` Clear/Overcast.
  - `AVDSDestructibleVehicle`: splits `BodyMesh` into 4 PBR sections (Clear-Coat Paint, Glass, Rubber, Emissive) bound via `BindAllDeformableProceduralMeshSections`, and `WheelMeshes` into 2 sections (Rubber tyre + Alloy rim).
  - `AVDSCrashProp` & `AVDSDebrisPiece`: assigned `M_VDS_Steel`/`M_VDS_Concrete`/`M_VDS_VertexColorPBR` with graceful `BasicShapeMaterial` fallbacks.
  - `AVDSSandboxHUD`: resized top-left/top-right cards (`w=295`) and top-centre banner (`w<=520`, `ClipX-660`) for clean non-overlapping gaps at `1280×720`.
- **Verification:**
  - Native MSVC ARM64 tests: **`18 passed, 0 failed`** (`0.011 ms/frame` @ 100).
  - Emscripten `6.0.10` Wasm SIMD128 tests: **`18 passed, 0 failed`** (`0.022 ms/frame` @ 100).
  - `VehicleDestructionSandboxEditor Win64 Development -NoUBA`: **`Result: Succeeded`** (`18/18` actions, `57.17 s`).
  - `BuildCookRun Win64 Development` (`-cook -allmaps -build -stage -pak -archive`): **`BUILD SUCCESSFUL`**, **`ExitCode=0`** (`2m 58s`); verified all 10 `M_VDS_*` shader maps compiled for both **`PCD3D_SM5`** and **`PCD3D_SM6`** (`588` cooked packages).
  - Reverted UE 5.9 auto-appended `[AndroidFileServerEditor.AndroidFileServerRuntimeSettings]` token block from `Config/DefaultEngine.ini`.
  - Rebuilt **`dist\Pileup-Lab-Win64.zip`**: **`571.87 MB`**, **`60` files**.

## 2026-12-31 (Real-Crash Engineering Overhaul — `ADR-015`, Clean-Room Techniques from BeamNG, Wreckfest, Burnout & GTA V)

- **Original procedural crash audio (8 WAVs, zero copyright/pip deps):** Added `tools/assets/generate_crash_audio.py` (stdlib Python DSP) producing `SFX_Crash_Light`, `SFX_Crash_Medium`, `SFX_Crash_Heavy`, `SFX_Glass_Shatter`, `SFX_Tyre_Screech` (loop), `SFX_Metal_Scrape` (loop), `SFX_Engine_Loop` (loop), and `SFX_Shockwave_Boom` (`0.04–0.16 MB` `.uasset`). Added `tools/assets/build_crash_assets.py` importing all 8 WAVs into `/Game/Audio/` (`+DirectoriesToAlwaysCook` in `DefaultGame.ini`, `Content/RawAudio/` ignored in `.gitignore`) and compiling 4 new standard-node VFX/glass materials (`M_VDS_Spark`, `M_VDS_Smoke`, `M_VDS_SkidMark`, `M_VDS_CrackedGlass`) safe on `SM5`, `SM6`, and `WebGPU`.
- **BeamNG/Wreckfest deformation upgrades (`VDSDeformation`):** Raised UE lattice to `7×4×11` (`308` nodes); added progressive hood/boot **V-buckling** on longitudinal crush, **roof-crush compliance** on rollover hits, trilinear `EvaluateVertexStrain` for **bare-metal/primer paint scraping**, `GetPartStressRatio` / `GetBonnetStressRatio` / `GetPartStressRatioByName`, `GetFrontDamageRatio`, and `ComputeDeformedBoundsMeters` for real **collider shrink**. Added 3 new pure C++17 unit tests.
- **Pooled VFX, skid marks & throttled audio (`UVDSCrashFXSubsystem`):** New world subsystem + `AVDSCrashFXActor` rendering capped `220` gravity-bouncing sparks, `150` camera-facing smoke/steam/tyre-smoke puffs, `500` persistent asphalt skid segments, and globally throttled (`0.055 s`) 3D crash/glass/shockwave audio.
- **Multi-part vehicles, mechanical damage, breakable poles & cinematic impact:**
  - `AVDSDestructibleVehicle`: dedicated hinged flopping `BonnetMesh`, sagging/detachable `FrontBumperMesh`/`RearBumperMesh`, wheel-arch cutouts + flared fenders + dark radiator grille, `M_VDS_CrackedGlass` swap + 14 glass shards, corner **camber/toe/wobble/wheel-lock** + steering pull bias, Pacejka-style tyre slip curve + skid marks + tyre smoke + screech audio, flipped/rim-scrape sparks + scrape audio, radiator steam → dark smoke → **engine stall** + engine loop audio, real collider shrink, camera shake + FOV punch, and `OnHeavyImpact` delegate.
  - `AVDSCrashProp` & `AVDSHighwayArena`: shockwave sound + 40 sparks + smoke burst on `HazardDrumCluster`; 12 **breakable steel highway lamp-posts** snapping into dynamic physics on hit; `ClearAllFX()` wired on reset.
  - `AVDSSandboxPlayerController` & `AVDSSandboxHUD`: **`[K]`** toggles **Auto Impact Slow-Mo** (`0.30×` easing over `0.95 s` real-time on `DeltaV > 15 m/s`, `8 s` cooldown); HUD displays Engine status (`OK`/`STEAMING`/`SMOKING`/`STALLED`), `AXLE BENT`, and `Auto Slow-Mo [K]`.
- **Verification:**
  - Native MSVC ARM64 tests: **`21 passed, 0 failed`** (`0.010 ms/frame` @ 100).
  - Emscripten `6.0.10` Wasm SIMD128 tests: **`21 passed, 0 failed`** (`0.022 ms/frame` @ 100, zero warnings under `-Werror`).
  - `VehicleDestructionSandboxEditor Win64 Development -NoUBA`: **`Result: Succeeded`** (`23/23` actions, `69.52 s`).
  - `BuildCookRun Win64 Development`: **`BUILD SUCCESSFUL`**, **`ExitCode=0`** (`2m 59s`, `593` packages); verified all 4 new `M_VDS_*` materials compiled for `PCD3D_SM5` + `PCD3D_SM6` and all 8 `SFX_*` WAVs in `FinalCopyWin64_UFSFiles.txt`.
  - Reverted UE 5.9 auto-appended `AndroidFileServerRuntimeSettings` token block from `DefaultEngine.ini`.
  - Rebuilt **`dist\Pileup-Lab-Win64.zip`**: **`572.51 MB`**, **`60` files**.

## 2026-12-31 (GTA 6 / RAGE 9 Crash Realism Pack & City Sample Vehicles Bridge — `ADR-016`)

- **2 new procedural audio WAVs & 2 new VFX materials:** Added `SFX_Tyre_Blowout` (`0.04 MB`), `SFX_Fire_Loop` (`0.15 MB`), `M_VDS_FluidPuddle` (`0.01 MB`, glossy reflective translucent radial mask), and `M_VDS_Fire` (`0.01 MB`, additive unlit flame tongues) — total **10 original WAVs & 16 compiled UE 5.9 materials** (`SM5`/`SM6`/`WebGPU` safe).
- **GTA 6 / RAGE 9 vehicle destruction mechanics (`VDSCrashFXSubsystem`, `VDSDestructibleVehicle`, `VDSDebrisPiece`, `VDSSandboxHUD`):**
  - **Tyre blowouts down to sparking bare alloy rims** (`WheelDamage >= 0.48` strips rubber section 0, exposes silver alloy rim section 1, cuts grip 55%, plays `SFX_Tyre_Blowout`, grinds sparks + `SFX_Metal_Scrape`).
  - **Spreading reflective oil/coolant puddles with real hydroplaning** (`MaxPuddles = 180` ring buffer; wheels on puddles lose `60%` lateral & drive grip).
  - **Catastrophic engine-bay fire** (`EngineHealth <= 0.12 && DeltaV > 9 m/s` ignites `MaxFire = 110` additive rising flame tongues, thick black smoke, and `SFX_Fire_Loop`).
  - **Independent flickering / dead headlights** (left/right electrical short-circuit damage on front impacts).
  - **Hinged swinging front doors** (`LeftDoorMesh`/`RightDoorMesh`, swing on yaw velocity when `DoorFrontLeft`/`DoorFrontRight` stress `>= 0.40`, detach on break).
  - **Glossy reflective debris** (`ApplyMaterialOverride`: `M_VDS_CrackedGlass` shards, `M_VDS_Alloy`/`M_VDS_Rubber` wheels).
  - HUD updated to display `ON FIRE!`, `TYRE BLOWN`, and `OIL LEAK`.
- **City Sample Vehicles Auto-Wire Bridge (ready for Hector's Epic Games download):**
  - Git-ignored Fab EULA asset paths (`ue5/*/Content/Vehicles/`, `CitySampleVehicles/`, `VDSVehicles/`, `Fab/`).
  - Added `tools/assets/wire_city_sample_vehicles.py` + `Wire-City-Sample-Vehicles.bat` and `AVDSDestructibleVehicle::TryBuildBodyFromStaticMesh` (auto-mounts CPU-accessible `/Game/VDSVehicles/SM_VDS_<Category>` meshes into our multi-section deformation pipeline, falling back cleanly to procedural bodies until downloaded).
- **Verification:**
  - Native MSVC ARM64 **`21/21`** (`0.011 ms/frame` @ 100) & Emscripten `6.0.10` Wasm SIMD128 **`21/21`** (`0.023 ms/frame` @ 100, `-Werror` clean).
  - `VehicleDestructionSandboxEditor Win64 Development -NoUBA`: **`Result: Succeeded`** (`17/17`, `97.17 s`).
  - `BuildCookRun Win64 Development`: **`BUILD SUCCESSFUL`**, **`ExitCode=0`** (`2m 35s`, `597` packages); verified `M_VDS_FluidPuddle`, `M_VDS_Fire` (`PCD3D_SM5` + `PCD3D_SM6`) and `SFX_Tyre_Blowout`, `SFX_Fire_Loop` in `FinalCopyWin64_UFSFiles.txt`.
  - Reverted UE 5.9 auto-appended `AndroidFileServerRuntimeSettings` token block from `DefaultEngine.ini`.
  - Rebuilt **`dist\Pileup-Lab-Win64.zip`**: **`572.7 MB`**, **`60` files**.

## 2026-12-31 (City Sample World, Pedestrians, Drivers & Visual QA — `ADR-017`)

- **City Sample vehicles wired:** all 5 categories (body, glass, front and rear wheels: 20 meshes) through a curated mapping in `wire_city_sample_vehicles.py`.
- **City world:** new `wire_city_world.py`, `VDSWorldManifest.h` and `AVDSUrbanPedestrian`; `AVDSHighwayArena` places 40 City Sample buildings and 29 pedestrians. New materials: `M_VDS_LampGlow`, `M_VDS_Sidewalk`, `M_VDS_SkinTone`; `M_VDS_Asphalt` updated.
- **Seated drivers:** new `VDSDriverHelper`.
- **Fixes:** frame-0 crash in the packaged build on `SM_VDS_Car_Glass`; asset-loading stalls when driving starts (sounds and materials now preload); driver's head through the SUV roof; pedestrian hair; overhanging building canopies; HUD text overflow; ramp and blockade restyled.
- **QA:** new `-VDSAutoShowcase` run that takes screenshots by itself. New `Play-Pileup-Lab-MaxGraphics.bat` (DX12, 1080p, top settings).
- **Verification (from Antigravity's logs, not re-run when this entry was written):** Game and Editor targets compiled. The last showcase run logged no crashes or errors and took 3 of 4 screenshots; it hit its 180 s limit before the wreckage shot and the final damage summary. The full cook succeeded before the last code fixes; the updated `.exe` was then copied into `dist\Win64` without a recook.
- **Zip:** `dist\Pileup-Lab-Win64.zip` rebuilt: `3808.58 MB`, `74` files (was `572.7 MB`).
- Raw Fab assets stay local and Git-ignored.

## 2026-12-31 (Own SUV & Speed Fixes — `ADR-018`, `ADR-019`)

- **Own SUV:** Hector's SUV is imported to `/Game/HeroSUV` and replaces the City Sample SUV. `-VDSNoHeroSUV` turns it off for tests.
- **Speed:** cheaper crash damage, sleeping wrecks, fewer glass shards, and no hidden cameras or off-screen animation. Lighter lights, ground marks, physics and launcher settings. `DefaultDeviceProfiles.ini` was overriding the reflection setting; fixed.
- **Launchers:** `Play-Pileup-Lab.bat` uses DX11 only on ARM PCs.
- **Fixes:** each vehicle type now uses its own size and weight for damage; the docs now say the GitHub repo is public.
- **Checked so far:** the SUV and the first speed fixes compiled. The later speed fixes, speed figures and the SUV's look are not checked yet.

- **Rule removed (`ADR-020`):** the "no human injury or fatality modelling" guardrail is gone from the docs. The game itself is unchanged.

- **Cars no longer explode at the start (compiled, not play-tested):** vehicles start at their own ride height (lorries used to start about 50 cm inside the road) with clear gaps, damage thresholds scale with weight, and suspension stays stable at low frame rates.
- The download joiner handles any number of parts.
- **Review fixes (compiled, native tests pass, not play-tested):** the crush model now uses each vehicle's real body size, so lorries and buses dent properly; hits are no longer counted twice; vehicles start exactly at rest height; sideways lorries, ramps and drums start clear of traffic and near their planned spots; the streaming launcher uses the lighter graphics settings.
- **Ramp and drum fixes (compiled, not play-tested):** cars now drive up launch ramps instead of crashing into the front edge (solid wedge collision, slippery surface, suspension that follows slopes). Traffic no longer drives into the explosive drums in the first seconds.
- **Ramp and drum test (packaged build):** the SUV drove up and off the launch ramp at 135 km/h undamaged, and no traffic was damaged before the player arrived. That run flew over the traffic, so crash damage was not exercised.
- **Highway and junction (compiled, not play-tested):** open motorway setting with hard shoulders and grass banks, plus two start layouts: Junction T-Bone (new default) and Slip-Road Merge.
- **Junction test (packaged build):** the SUV left the side road at 84 km/h and hit crossing traffic side-on; 3 vehicles damaged, no early explosions, no crash or graphics error. Frame rate on an RTX card is still unmeasured.
- **Downloads:** packaged games are published as GitHub releases (`test-1`, then `test-2` with the ramp, drum, denting and junction changes).

- **People, injuries and dismemberment merged (compiles; not yet tested in game).** People struck by vehicles, debris or
  blasts ragdoll, with injuries worked out from published crash-test limits. `vds.Gore 0/1` switches blood and lost limbs.
  `vds.RoadPeople` sets where people stand: 0 pavements and bridges, 1 also hard shoulders (default), 2 also crossing
  the road. `-VDSPersonTest` puts one person in the path of the car for the automated test.
- **Update instructions for a player's agent.** `AGENT-UPDATE.md` says which files are the game, and
  `tools/update/Update-Pileup-Lab.ps1` installs the newest release, checks it and keeps saved files. Tested against a small
  local stand-in release, not yet with a full 4 GB download. `AGENT-DLSS5-HANDOFF.md` is superseded.
- **Ragdoll build tested in a packaged game.** The person placed in the car's path was struck, injured and counted, and both
  automated crash runs ended cleanly. The injury panel and bottom key bar run off the screen at 1280x720.

## 2026-12-31 (Test Build 3: Real Parts, Pause Menu, Traffic Variety, Clear Glass)

- **Broken parts** are cut from the vehicle's own crumpled body in its own paint, and leave a hole. Wheels use the real wheel.
- **Bounce:** no restitution, implicit suspension damping, gentler separation of overlapping bodies and smaller blast lift.
- **Traffic:** eight more models (car B to E, SUV B and C, van B, lorry B), picked at random with real colours.
- **Glass:** `M_VDS_CrackedGlass` is translucent, so the first-person view stays clear after a crash.
- **Pause menu:** Esc, P or controller Start. Restart, game setup, graphics, controls, quit. View/Back switches staging and driving.
- **On-screen text** wraps and sizes to fit; checked at 1280x720.
- **Tests on the packaged build (laptop, DX11, low settings):** third-person and first-person crash runs both exited cleanly with
  3 vehicles hit and 34 to 35 parts. The menu opened, moved to Controls and closed by keyboard. Native tests 53 of 53. DX12, an
  RTX card, a controller and changing graphics settings were not tested.
- **DLSS packaging script** calls the engine's x64 .NET directly, because the batch files pick the ARM one on this laptop.

## 2026-12-31 — Frame rate: shared car meshes, speed test, lighter DLSS launch settings

- Undamaged cars are drawn from one shared mesh per model and get their own copy only when first hit (`vds.IntactMeshes 0` switches it off to compare). `tools/assets/build_pbr_materials.py car-paint` rebuilds the paint material they need.
- `Speed-Test.bat` (`-VDSSpeedTest`) measures the cost of each graphics setting on the PC it runs on and writes `Saved/SpeedTest`.
- The DLSS launcher starts global illumination, reflections, shadows, fog and view distance at High. Epic's Lumen guide gives High for 60 frames a second and Epic for 30: https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-performance-guide-for-unreal-engine
- Removed `r.MegaLights.Enable`: UE 5.9 has no such setting, so MegaLights was never on. The real ones are `r.MegaLights.Allowed` and `r.MegaLights.EnableForProject`; the speed test measures it switched on.

## 2026-12-31 — Combined DLSS and destructible SUV build

- Packaged commit `bbfab7d` into `dist\Win64-DLSS` with `Build-DLSS.ps1`. An earlier run was cut off while writing the package; the rerun succeeded.
- Crash tests in the packaged game on the laptop (DX11, low settings): destructible SUV from outside, from the driver's seat, and the ordinary-damage SUV. All three drove, crashed and closed cleanly.
- Release parts are in `dist\release-dlss-suv` (checksums in `dist\release-dlss-suv-sha256.json`, notes in `dist\release-dlss-suv-notes.md`). All 67 files matched the package after joining and unpacking.
- The package holds no `SecurityToken` from `DefaultEngine.ini`, no plugin source and no SUV source models.
- Published as the pre-release [`dlss-suv-test-1`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-1). GitHub's size and SHA-256 for every part match the originals, and the files download without signing in.
- DLSS and frame generation have been seen working on an RTX 5070 Ti in the previous DLSS build. This combined build has not been tried on an RTX card yet.

## 2026-12-31 — Repeatable build check

- `tools/build-check/Test-Build.ps1` runs the same three crashes in a packaged build and saves frame times, speed, loose parts, errors and screenshots to one results file. It makes three runs of each and compares medians. Use `-Baseline` to compare with an earlier build. Tested on saved logs, made-up profiles and a stand-in program; not yet run against the game.
- `tools/dlss/Build-DLSS.ps1` now packages into a new dated folder and stops if the folder exists. The folder ends in `.partial` until the build is complete.

## 2026-12-31 (Layout Rules and Per-Layout Traffic Settings; not compiled in Unreal yet)

- **Rules:** layouts are now set out by `Core/TrafficLayout`, plain C++17, and checked against the rules in `docs/highways.md`.
- **Fixed:** ramps in oncoming lanes face the traffic that reaches them; props are spawned at their exact place, not lifted by
  Unreal; a jackknifed convoy lorry no longer reaches into the oncoming lane.
- **Speed and number of vehicles** are chosen for each layout and kept: pause menu, `[` `]`, and `,` `.` in staging. Speed is now the
  real speed of the fastest traffic, so the standard speeds differ from before by up to 3 km/h. Medals and best scores count only at
  the standard settings.
- **Placing:** objects go on the road under the aim, facing as that lane drives; a taken place is refused.
- **`-VDSLayoutCheck`** builds every layout, checks what was spawned and exits.

## 2026-12-31 (6 km Highways; not compiled in Unreal yet)

- The road is 6 km long with a second carriageway for traffic towards -X, concrete barriers across both ends, and the original 600 m where it was.
- One mesh for each 600 m stretch; seams, railing posts and marker posts stop drawing at a distance.
- Footbridges and gantries repeat along the road, lamps stand every 44 m on both outer sides, and the ten spotlights follow the camera.
- Contraflow layouts have a solid yellow line between the directions and a works barrier across the far carriageway.
- Undamaged traffic reaching an end goes back to the start of its lane when the player is far away, and otherwise stops.
- Objects can be placed on either carriageway, and `-VDSLayoutCheck` tries a ramp in all eight lanes.
- City groups further along the road, and the end towers moved beyond both ends.

## 2026-12-31 (Highway review fixes; not compiled in Unreal yet)

- Old vehicles are collected after about 100 have been destroyed, and `-VDSLayoutCheck` collects between builds, so rebuilds no longer run out of memory.
- In staging, the traffic keys rebuild once they have been quiet for 0.3 s.
- Set Piece traffic stands still until your car is involved, so it cannot set off your chain.
- The runaway wave uses only the lanes driving your way and looks for a clear place in every layout.
- Traffic stopped at an end of the road goes on once it may go back to the start of its lane.
- Rebuilds keep clear of turned objects, and placing refuses places taken by roadside posts and barrels.
- An object placed past the end of the side road faces the road it lands on.
- Lamp posts and barrels stand next to the barriers.
- The drums of the contraflow layouts stand on the hard shoulders, at least 6 m from ramps.
- Roadblock counts an escape only for a vehicle that was still short of the junction at the first wreck, or has gone round the loop since.

## 2026-12-31 (Road ends, involvement and scoring; not compiled in Unreal yet)

- Traffic that has to stop at an end of the road queues up instead of running into the one ahead, and the junction loop takes it before it gets there.
- Damage to your own car alone no longer releases held traffic or lets crashes score: you must touch a vehicle, a drum or something you placed.
- Roadblock allows eight escapes, counted from 6 s after the first wreck, with a countdown. Both numbers are first guesses.
- Pile-Up pays £25,000 for each vehicle first wrecked within 2 s of your blast. A first guess.
- Changing the vehicle number, your vehicle or road people while driving in Set Piece goes back to staging.
- The Set Piece bot places its pieces beyond the traffic by the player's rules, and stops with an error if one is refused.
- Saved choices no longer affect any test run.

## 2026-12-31 (Cheaper Rendering in the Arena; not compiled or measured in Unreal yet)

- Road seams, posts, marker posts and lane paint cast no shadows and stay out of ray tracing and indirect lighting. Paint has its own meshes.
- Lamp columns are hierarchical instances, fading from 350 m and gone at 400 m.
- The two spotlights nearest the camera cast shadows; lights stop drawing at 250 m and move only to a new column.
- Skyline buildings are Static once placed, with no ticking.
- The sky light is still captured continuously, which Unreal spreads over frames; `vds.RealTimeSky 0` captures only on a weather or time change.
- The runaway wave arrives a vehicle every third frame, and distant vehicles are ruled out early in contact and path checks.
- `vds.CityDetail` (default 1) stops drawing small tower parts at a distance, puts plain boxes beyond, drops most tower shadows and never spawns the further groups or the end towers, which are plain boxes even close to; 2 is the city as before.
- The gantry boards name invented places, with distances in km and the exit on the driver's left.

## 2026-12-31 (Scenery)

- Low rolling hills, 15 to 60 m, run along both sides of the whole road from 240 m out, hiding the sea horizon.
- The ornate city lamps stand only along the original stretch. Elsewhere plain columns, drawn with the road's small parts, with no shadows or collision, to 300 m.
- `vds.SkyFill` (default 1) multiplies the sky light at noon and golden hour, applied as soon as it is changed.
- Up to 1,200 trees in clumps on the bank tops and lower hill slopes, once `tools/unreal/import_scenery.py` has made their meshes from pictures with alpha. Without them there are none.

## 2027-01-01 (Combined build 1, published as `dlss-suv-test-2`)

- Merged the crash sounds and effects (`ee6426c`) and the game modes, longer road and cheaper city (`fc812d8`), packaged them and published [`dlss-suv-test-2`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-2), tagged at `000d89d`.
- Laptop crash tests (DX11, low settings, TAA, DLSS off, middle of 3 runs), SUV test 1 then this build: SUV from outside 58.1 and 54.7 ms, SUV from the seat 48.6 and 44.7 ms, ordinary car 53.5 and 56.2 ms. Mostly within the variation between runs, and the scenery changed.
- All 21 layouts, one run of each game mode, and the effects and sound tests passed. Not tried on an RTX card.
- The DLSS launcher starts at view distance 1. Looking at the city took 429, 258 and 185 ms at 3, 2 and 1 (with TSR).
- `Test-Extras.ps1` runs the layout, game mode, far road, city view, effects and sound checks. Both check scripts now use TAA, as the laptop launcher does: TSR alone took 148 of 153 ms a frame on the laptop.
- `Build-DLSS.ps1` retries its last rename, which Windows refused once.

## 2026-12-31 (Saved scenes, one score and clear junction mouths)

- `F5` in staging saves the mode, layout, traffic speed and number, player vehicle, time of day, weather and every placed object; `F9` restores them under the usual placement rules and Set Piece budget. A missing or damaged file changes nothing. Test runs do not save.
- In the modes the top-right panel is titled DAMAGE and no longer shows a second score.
- People keep 3 m clear of the mouths of the side road and slip road.

## 2027-01-01 (Dimmer building windows)

- The lit windows of the towers and far-off boxes are much dimmer at every time of day. The towers' brightness is now set in stops, so `vds.WindowGlow` changes them too.

## 2027-01-01 (Towers in their places)

- Each tower is measured once its meshes are ready. The first of each kind was not, so its stand-in box could reach over the road.
- Stand-in boxes start to show 475 m from their middle at every view distance setting. Before, some covered the real towers close to.
- The layout check fails if a tower or its box reaches over the road.
- Unreal's own test keys are off: `F5` and `F9` only save and load the scene.

## 2027-01-01 (Combined build 2, published as `dlss-suv-test-3`)

- Merged sounds and flames (`1747cb2`), game modes, trees and tower fixes (`042873a`) and the speed work (`9b42ef7`), packaged them and published [`dlss-suv-test-3`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-3), tagged at `f414b5e`.
- Laptop crash tests (DX11, low settings, TAA, DLSS off, `VDS.FXAuto 0`, middle of 3 runs), test 2 then this build: SUV from outside 54.5 and 46.0 ms, SUV from the seat 48.2 and 36.5 ms, ordinary car 55.8 and 45.7 ms. The slowest single frames are still about 170 to 340 ms.
- Thirty parked vehicles: 60.6 ms a frame drawn the old way, 44.1 ms the new way.
- All 21 layouts, one run of each mode, effects, sound, and saving and loading passed. The three launchers start. Not tried on an RTX card, and the full speed test has not been run.
- On DX12 this laptop draws no scenery and logs 46 pipeline errors, the same ones as test 2.
- `Test-Scene.ps1` saves and loads a scene with the real keys. `Test-Launchers.ps1` starts each launcher and times parked traffic. `Test-Extras.ps1` takes pictures of each mode.

## 2027-01-01 (Crash Sounds and Effects)

- **Sound:** 70 new sounds from CC0 Freesound recordings and synthesis, built by `tools/assets/crash_fx`. Crashes are layered, fall off with distance and share a limited number of voices. Concrete, bending metal, wind, traffic and far crashes have their own sounds. Passing cars shift in pitch as they go by and are heard on their tyres. After a crash, steam hisses, hot metal ticks and now and then a horn sticks. The engine, road and wind come up over 0.4 s instead of starting with a click. A limiter keeps the whole mix from distorting.
- **Effects:** smoke, flames and explosions use CC0 Unity Labs flipbooks. Sparks, fragments and marks use fixed buffers, and at most 150 loose pieces move at once. Far effects are thinned.
- **Feel:** hits shake every camera and rumble the gamepad by their force. The view widens a little with speed.
- **After a crash:** fragments stay on the road until the scene is reset, wrecks steam and smoke less after a while, and dragging metal sparks where it touches the ground. Sliding traffic near the camera smokes. Explosions leave a scorch mark, small fires and a rising column of smoke, and a car burning where it stands scorches the road under it. Oil and coolant lie as ragged wet patches that reflect the sky and lamps (`M_VDS_WetPatch`).
- **Settings and tests:** `VDS.FXScale` (0.25 to 1) sets how many effects are drawn, and `VDS.FXAuto` eases them off when the game is slow. `VDS.FXTest [quit] [record]` shows, pictures and times every effect and can record its sound, and `VDS.RecordAudio <seconds> <name>` records the sound.
- **Checked on the laptop (DX11, low settings):** the effects test, a showcase crash and recorded play ran without errors or clipping. Effects cost 0.06 to 0.44 ms a frame, and puddles nothing measurable. Not checked: DX12, an RTX card, puddles from a real leak, and whether steam is loud enough beside the engine.

## 2027-01-01 (Traffic on the far carriageway; not compiled in Unreal yet)

- In the four layouts without a contraflow, cars now pass the other way on the far carriageway. They are scenery: they never count as vehicles, score or start a crash.
- They keep their distance, stop short of anything in their lane, turn solid beside a vehicle that has crossed over, and have lamps at dusk and midnight.
- `vds.FarTraffic` sets how many (at most 60; off by default, because 40 cost about 550 draw calls a frame) from the next layout build.
- They are drawn with the shared meshes of undamaged traffic. Without those there is no far traffic.

## 2027-01-01 (A marked vehicle in Pile-Up; not compiled in Unreal yet)

- **Marked vehicle:** one vehicle in each Pile-Up run is marked, and wrecking it adds 40% of the layout's bronze score to the nearest £5,000. It is out of the player's own lane where it can be, and each restart marks another.
- **HUD:** a pointer and distance over the marked vehicle, an arrow at the screen's edge when it is out of view, and lines in the mode panel and results.
- **Test drives:** new `aim` driver that goes after the marked vehicle, through gaps and round what is in the way (`Core/BotAim`), and a `target` field at the end of each result line. `fit_medals.py` fits to `aim` runs where there are any and adds the check "Aiming pays".
- Medal limits are unchanged.

## 2027-01-01 (Sounds in the modes, tower fronts and shade; not compiled in Unreal yet)

- The modes have sounds: the last five seconds of a countdown, a blast earned, the marked vehicle wrecked, and the result.
- The far-off towers' wall repeats every 32 windows, not 8. Lit windows come in runs along a floor and are about a third dimmer over all, and by day no longer make a chequered pattern.
- Shade by day is less blue.
- During a run the left panel shows only speed, damage, the engine and DLSS, and the key bar goes after 12 seconds. The menu lists the keys.
- Rush Hour no longer runs out of traffic: more keeps coming after the player, and old wrecks out of view make room for it.

## 2027-01-01 (Combined build 3, published as `dlss-suv-test-4`)

- Merged the new crash sounds and effects, the game mode work and the speed work into combined build 2, packaged them and published [`dlss-suv-test-4`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-4), tagged at `11f23ef`.
- Laptop crash tests (DX11, low settings, TAA, DLSS off), in turn with build 2: SUV from outside 44.3 and 41.8 ms (build 2: 45.9 and 44.5), SUV from the seat 32.2 ms (33.3), ordinary car 43.4 ms (42.4). That is about the same speed. The slowest single frames were 179 to 392 ms.
- Cars on the far carriageway slowed the SUV crash by about 4.5 ms a frame, so `vds.FarTraffic` is off by default.
- Parked traffic (3 of 3), Rush Hour and both play launchers passed on the published package. Layouts, the other modes, effects, sound, and saving and loading passed on an earlier package of this build only. Not tried on an RTX card.
- **A faulty package was caught before release:** the destructible SUV showed no damage, because one file had been compiled against another version of the SUV plugin. `Build-DLSS.ps1` now compares the plugin's contents with the last build, compiles it again when they differ, and stops if the log does not show it.
- `Test-Build.ps1` now fails a crash where the player's car shows no damage, or where the damage value is more than 30% below the baseline's.

## 2027-01-01 (Medals in the menu, a goal line, and cheaper towers)

- The Game setup page shows the mode's goal, your best score, the next medal and the medals you have won. The goal also shows on screen before a run.
- Roadside drums stand upright; they lay on their sides before. Footways and bridge decks are concrete.
- A test driver for Rush Hour that goes after traffic and takes a fresh car when it can.
- `vds.CityTrim` (default 3), on DirectX 11 only, leaves out tower walls that face away from the road and draws the second row of towers as plain boxes. Parked at the T-Bone start on a laptop, shadows off: 32.1 ms without, 30.7 with the first part, 26 to 27 with both. `vds.CityTrim 1` brings the second row back.
- Compiled, and all 21 layouts passed, at `60e5d93`; the last change to the towers compiled and passed them again at `566a65b`, with the second row still in full by default. Not tried on an RTX card.

## 2027-01-01 (Combined build 4, published as `dlss-suv-test-5`)

- Merged the newest sound and effects work (`1de0cc9`) and game mode work (`b0f9cdc`) into combined build 3, with SUV plugin 31i, and published [`dlss-suv-test-5`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-5), tagged at `5b1ccc0`.
- **Airbags:** the destructible SUV's front airbags deflate after a crash. The side curtain ones still block part of the view.
- **Laptop crash tests** (DX11, low settings, TAA, DLSS off), two of each, in turn with build 3. Average frame, build 3 then build 4: SUV outside with nitro 46.0 and 38.6 ms, without 39.7 and 33.5; SUV seat with nitro 37.2 and 34.8, without 38.7 and 32.8; ordinary car 52.0 and 37.5. The slowest single frames were 129 to 393 ms.
- **31i against the plugin in build 3,** ten crashes each: 33 parts lost against 32, and frame times level. Ten are too few to rule out a small difference.
- All 21 layouts, the four modes, saving and loading, effects with sound, a crash recording, parked traffic (3 of 3) and both play launchers passed on the published package. Not tried on an RTX card.
- New tests: `-VDSReleaseAfterHit` lets go of the throttle 0.3 s after the first damage (`Test-Build.ps1 -ReleaseAfterHit`), and each lost part's log line names the vehicles touching it.

## 2027-01-01 (Twelve graphics effects with quality levels)

- **Sky:** photographed skies for noon, golden hour, dusk, midnight and overcast weather (Poly Haven, CC0), lined up with the game's sun. The computed sky can still be chosen.
- **Surfaces:** procedural wear and grime, occlusion maps, a close-up layer on the road, puddles when it rains, and skin that scatters light.
- **Light and picture:** softer shadows, light beams in the air, a colour grade for each time of day and weather, and adjustable motion blur.
- **Rain:** falling drops, splashes, tyre spray and an optional mirror for puddles.
- **Quality levels:** every effect follows a row in the graphics menu: see [graphics-effects.md](graphics-effects.md).
- **First measurements** on the laptop (DX11, so without Lumen), before the quality levels: 1 to 3 ms a frame for everything but the mirror, which took rain from 58.6 to 113.9 ms. It is off by default. Not tried on an RTX card.

## 2027-01-01 (Twelve graphics effects: laptop test with test 5 merged in)

- Tested at `145b888` on the laptop (DX11, 1280 x 720 at 75%), run from the project, not packaged. SUV plugin 31i.
- New look against old, average frame: golden hour 52.8 / 51.6 ms, noon 52.2 / 52.3, dusk 59.5 / 57.8, midnight 58.7 / 57.3, rain at dusk 60.8 / 58.5.
- Rain with effects High 58.4 ms, Medium 50.3, Low 45.3. Puddle mirror High 111.5 ms, Medium 86.5, Low 71.5; it is off by default.
- Dusk and midnight skies tuned, and the dusk sun keeps its height. Near-road brightness is within 20% of the old look at golden hour, noon and dusk, and slightly over at midnight (27 against 22).
- All 21 road layouts pass. The Motion blur, Colour grade, Sky and Puddle mirror rows step, save and reset.

## 2027-01-01 (Motorway traffic that keeps coming; not compiled in Unreal yet)

- In free play on Highway Pile-up and Rush-Hour Gridlock, traffic keeps coming past the player. It keeps its distance, changes lane round a crash, and queues when the road is blocked. About one in seven brakes too late and joins the crash. The lower the View distance setting, the fewer come.
- Vehicles far behind are used again, so the number on the road hardly grows. `vds.HighwayTraffic 0` switches it off.
- `-VDSTrafficTest=<layout>,<driver>,<seconds>` measures it, without and with, in turn.
- Rush Hour's own traffic is unchanged: old and new planner agree on 300,000 random situations.

## 2027-01-01 (Crash effects drawn in marker, spray paint or chalk)

- **Crash effects** in the Graphics menu (`vds.CrashStyle`, saved as `CrashStyle`): Realistic (default), Marker, Spray Paint, Chalk and Tape. Marker and Spray Paint replace smoke, fire, explosions and sparks. Chalk and Tape replaces only the sparks, and outlines wrecks at rest with how far they slid. All three add impact bursts labelled with the change of speed. Blood stays realistic.
- The shapes are an engine-free core (`Core/DrawnEffects`, 16 tests). `UVDSDrawnFX` draws them as one mesh with one material, `M_VDS_Drawn`, built by `tools/assets/crash_fx/build_drawn_material.py`. Without that material the effects stay realistic.
- Seen in the game on 2 January (DX11, laptop) at `03e3f3a`. In the same crash the game thread took up to 0.20 ms more than Realistic, and whole frames 3.2% at most, which is about the size of the noise.
- Since then: bursts move towards the camera, as Niagara's Camera Offset does, so the road no longer cuts them off. Explosions are clusters of separate puffs that turn from fire to soot. The speed has a dark edge and stands above the burst. Chalk outlines appear while wrecks still creep, follow them, go when the wreck is removed, and leave out the player's own car. Seen in the game at 5b82e6e.
- Seen in the game at a79fc20: explosions stand on the ground, one number at a time (the hardest hit's) on a dark plate, smoke thins out near the camera, chalk outlines round wrecks, and an engine fire and a side hit from the driver's seat. Spray paint added 0.11 ms to the game thread. `-VDSSpeedTestView=driver`, `fire` or `side` with `-VDSSpeedTestStyles` shows the crash from there.
- Known: some wrecks are outlined again every 1 to 5 seconds. The code does this only for one that has moved 50 cm or turned 8 degrees since, so they are not at rest. The log now says which.
- Not yet compiled or seen: less purple in Afterglow's shade, and chalk corners over a barrier laid at road height.

## 2027-01-01 (More gore, on three levels)

- `vds.Gore`: 0 no blood, 1 blood (still the default), 2 more of it, and limbs come off, more easily than before. The same blow does the same injury at every level, though at 2 a body that has lost a limb can fall differently. Options in the menus offers all three.
- Bursts of drops that land and leave marks, ground marks from a sheet of 16 shapes, stains on cars, walls, clothing and drivers, tyre prints through pools, spurting stumps, bleeding limbs, some movement after landing, and a body-hit sound.
- Strikes also throw clots that leave large marks, a person held up on a car or barrier bleeds onto the road below, and pools spread fast at first. Stains on cars are larger at Full.
- Stains no longer stretch into bars over an edge, such as the top of a barrier, and pools mirror less of the sky, which made them look purple at dusk.
- A body held up by a car falls when that car moves away. Before, it stayed in the air.
- Flames fade out close to the camera, and the light of a fire dims, because it casts no shadow and would light the dashboard through the bodywork.
- `VDS.GoreTest [quit]` shows the shapes, both levels, two people struck and two stains on the car, with pictures and frame times, and the pool nearest to each person from above. It then times one view with gore off and full in turn, for the game thread, render thread and card.
- Blood stains are a fixed set made before play and used again, and the cut ends of limbs are loaded beforehand, so a hit makes no material and loads nothing.
- Sparks are fewer and thinner. A square hit throws 5 at most instead of up to 48, a fast slide up to 18, and metal that scrapes the road still throws the most. They fly along the way the metal slid, and stay hair-thin close to the camera.
- Native core tests, the importer test and the sound test pass. The C++ has not been compiled or run in Unreal. Run `import_crash_fx.py` in the editor to make the new sound, texture and materials.

## 2027-01-02 (The M1 road: first run on the laptop)

- Compiled at `2916138` and imported every Poly Haven and Fab piece. Run from the project in DX11 at 1280 x 720, 75%, TAA; not packaged, and not tried on an RTX card.
- **Import fixes:** meshes now go straight into `Content/UKMotorway`, not into folders of their own, and `split_gltf.py` handles models stored at any angle, such as Poly Haven's shrubs.
- **Layout check:** 21 of 21 pass with `vds.UKMotorway` at 1 and at 0.
- **Speed,** parked view along the road at Low settings, in turn twice: M1 16.2 and 16.2 ms a frame with 627 draw calls, older city road 44.4 and 44.4 ms with 921.
- The M1 is drawn at both ends and in the middle. Switching to 0 in the running game and restarting the layout brings the city road back whole.
- Faults seen are in [open-questions.md](open-questions.md).

## 2027-01-02 (The M1 road: second run, with the new grass, concrete and cracks)

- Compiled at `328d307` and imported again in full, with `M_UK_Grass_Ground`, `M_UK_Concrete` and `T_UK_Crack_Opacity`. DX11, 1280 x 720, 75%, TAA, every quality level at Low. Not packaged, and not tried on an RTX card.
- **Fixed:** the grass and hills are green (about 82, 104, 52 in sRGB; they were 138, 115, 24), concrete in the sun is grey, and the cracks show at Low Effects. What is left is in [open-questions.md](open-questions.md).
- **Layout check:** 21 of 21 pass with `vds.UKMotorway` at 1 and at 0.
- **Speed, one run each, average (worst) ms a frame and draw calls:** 30 cars standing: M1 19.0 (29), 1312 calls; older city road 44.7 (75), 1974. Crash into them: M1 26.9 (174), 1529; city road 33.4 (158), 1933. About a minute of Rush Hour at the T-junction with the `human` test driver, seed 3: M1 29.5 (215), 823; city road 29.9 (349), 1014. The crashes and drives don't play out the same each time.
- **Correction to the first run:** its "Low" speed figures were not at Low. View distance, global illumination, reflections, textures, effects and shading were at Medium, and foliage at its highest, from a settings file that uncooked projects share. See [handover.md](handover.md).

## 2027-01-01 (Launchers check the Visual C++ version; not packaged yet)

- `dlss-suv-test-5` did not start on a fresh Windows PC with an RTX card: it needs the Microsoft Visual C++ Redistributable 14.50.35719 or later. Version 14.44 was too old and 14.52 worked.
- `Play-Pileup-Lab-DLSS.bat` now checks the version first. If it is missing or older, it says what is needed, what it found and where to get it, then waits for a key. The Safe launcher and `Speed-Test.bat` use the same check. If the version can't be read, it warns and starts the game.
- `Test-VcCheck.ps1` tries the check on made-up versions. Microsoft's installer is not in the package, because its licence isn't settled.
- `tools/dlss/RELEASE-NOTES-TEMPLATE.md` holds the lasting parts of the release notes.
- The `dlss-suv-test-5` release page now gives the requirement and Microsoft's link. Its files are unchanged.

## 2027-01-01 (Terms for players; not packaged yet)

- `PLAYER-TERMS.txt` goes in the top folder of the DLSS download. `Build-DLSS.ps1` stops if it is missing. The release notes template refers to it.
- The Unreal Engine credit uses Epic's exact wording with the year 2027, in the game and in `THIRD-PARTY-NOTICES.txt`. The credits no longer list Substrate Materials, which the game does not contain. The game needs compiling for this.
- The DLSS build gets a start-up picture with the game's name, NVIDIA's logo and a short notice. `tools/dlss/Make-Splash.ps1` draws it during packaging, which stops if it is missing.
- `docs/dependencies-and-licenses.md` lists the MetaHuman parts.
