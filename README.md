# Vehicle Destruction Sandbox

An original, visually realistic, physics-based vehicle destruction sandbox targeting **Unreal Engine 5.9** (no engine substitution). Players build fictional closed-course highway scenarios, drive vehicles (cars, SUVs, vans, buses, lorries), trigger emergent chain-reaction collisions with permanent plastic deformation and detachable components, and review fictional property-damage results with slow-motion replays and instant reset.

> **Content guardrail:** Strictly fictional closed-course highway environments. Zero human injury or fatality modelling.

## Current Status

| Track | Status | Notes |
|---|---|---|
| **Toolchain (Local)** | **Installed** | **Epic Games Launcher** installed (`winget`, pending interactive sign-in to install UE 5.9) + **Emscripten SDK `6.0.10`** (`C:\emsdk`, `WASM_EMSDK_ROOT` & `EMSDK_ARCH=x86_64` set). |
| **UE 5.9 C++ Modular Project Scaffold** | **Ready** | `.uproject`, target rules, INI configs, and 5 C++ modules (`VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`) ready to open on an x64 DX12 UE 5.9 workstation. |
| **Engine-Independent C++17 Core** | **Built & Verified** | Hybrid 3D plastic crumple lattice, detachable parts/glass/debris, JSON scenario model, chain-reaction property-damage scorer, and 3-tier LOD simulator compiled and tested locally with MSVC 14.44 ARM64 (`/W4`). |
| **10 / 25 / 50 / 100-Vehicle Benchmark** | **Measured** | See [`docs/benchmarks/initial-deformation-benchmark.md`](docs/benchmarks/initial-deformation-benchmark.md). |
| **Browser Deployment** | **Wasm + WebGPU (Primary)** | Pivoted to £0 static hosting (UE 5.9 Wasm/WebGPU, pinned `emsdk 6.0.10`, COOP/COEP `_headers`). One-time brother-PC build kit ready (`tools/wasm-build/`). See [`docs/browser-feasibility.md`](docs/browser-feasibility.md). |

## Repository Layout

```text
vehicle-destruction-sandbox/
├── docs/
│   ├── INDEX.md                                 # Project map & status
│   ├── CHANGELOG.md                             # Running change history
│   ├── decisions.md                             # Append-only ADRs
│   ├── open-questions.md                        # Decisions & sign-offs awaiting Hector
│   ├── handover.md                              # Continuity note for next session
│   ├── environment-blockers.md                  # Exact local UE 5.9 blockers & unblock options
│   ├── dependencies-and-licenses.md             # Audited Fab/open-source components & licences
│   ├── architecture.md                          # Modular UE 5.9 + hybrid deformation architecture
│   ├── browser-feasibility.md                   # WebAssembly/WebGPU vs Pixel Streaming analysis
│   └── benchmarks/
│       └── initial-deformation-benchmark.md     # Real measured 10/25/50/100-vehicle results
├── ue5/
│   └── VehicleDestructionSandbox/
│       ├── VehicleDestructionSandbox.uproject
│       ├── Config/                              # DefaultEngine.ini, DefaultGame.ini, DefaultInput.ini
│       └── Source/
│           ├── VehicleDestructionSandbox.Target.cs
│           ├── VehicleDestructionSandboxEditor.Target.cs
│           ├── VDSCore/                         # Shared enums, telemetry, transport-agnostic commands
│           ├── VDSDeformation/                  # Pure C++17 core + UVDSDeformationComponent
│           ├── VDSVehicles/                     # Chaos vehicle pawn, cameras, highway AI controller
│           ├── VDSScenarioEditor/               # Runtime scenario editor subsystem & JSON save/load
│           └── VDSReplay/                       # Unreal Replay System wrapper, slow-mo, scrubbing
└── tools/
    ├── native-bench/                            # Standalone MSVC C++17 test & benchmark runner
    ├── browser-feasibility/                     # Zero-dependency Node.js COOP/COEP + WebGPU/SIMD probe
    └── wasm-build/                              # One-time x64 UE 5.9 Wasm/WebGPU build kit + _headers
```

## Quick Start (Current Local Machine)

### 1. Run Native C++17 & WebAssembly SIMD128 Tests and Benchmarks

```powershell
pwsh -File tools/native-bench/build_and_run.ps1
pwsh -File tools/native-bench/build_and_run_wasm.ps1
```

Requires Visual Studio 2022 Build Tools (`vcvarsall.bat arm64`) for native, and Emscripten `6.0.10` (`C:\emsdk`, `EMSDK_ARCH=x86_64` on ARM64) for WebAssembly — both already installed.

### 2. Run Browser Feasibility & Pixel Streaming Protocol Probe

```powershell
node tools/browser-feasibility/server.mjs
```

Then open `http://127.0.0.1:8787` in Chrome or Edge to inspect live WebGPU, WebAssembly, WebRTC codec, Gamepad, and Pointer Lock capabilities and test transport-agnostic UI-interaction envelopes.

## Opening / Building in Unreal Engine 5.9

### Path A — Local Laptop Test (`-dx11`, £0)
Once you approve installing Epic Games Launcher + UE 5.9 + `emsdk 6.0.10`, check whether Launcher UE 5.9 passes `VerifySdk -platform=Wasm` and packages locally:

```powershell
pwsh -File tools/wasm-build/build_ue59_wasm.ps1 -UseInstalledEngine "C:\Program Files\Epic Games\UE_5.9" -EmsdkDir C:\emsdk -OutputDir C:\VDS-WebBuild
```

### Path B — Brother's Windows x64 PC (Compile Once, Create Forever)
See [`tools/wasm-build/BORROWED-PC-CHECKLIST.md`](tools/wasm-build/BORROWED-PC-CHECKLIST.md) for the exact one-command run (supports `-MakeInstalledBuild` to copy a reusable prebuilt UE 5.9 folder home on USB SSD, plus `_headers` for £0 Cloudflare Pages hosting).
