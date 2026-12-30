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
