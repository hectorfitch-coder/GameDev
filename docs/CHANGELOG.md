# Changelog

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
