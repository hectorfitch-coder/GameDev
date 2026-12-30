# Vehicle Destruction Sandbox

An original, visually realistic, physics-based vehicle destruction sandbox targeting **Unreal Engine 5.9** (no engine substitution). Players build fictional closed-course highway scenarios, drive vehicles (cars, SUVs, vans, buses, lorries), trigger emergent chain-reaction collisions with permanent plastic deformation and detachable components, and review fictional property-damage results with slow-motion replays and instant reset.

> **Content guardrail:** Strictly fictional closed-course highway environments. Zero human injury or fatality modelling.

## Current Status

| Track | Status | Notes |
|---|---|---|
| **Unreal Engine 5.9 Editor & Cook** | **Blocked locally** | Host PC is Windows 11 ARM64 (`Snapdragon X`, `Adreno X1-45` 128 MB dedicated VRAM, `15.6 GB` RAM). See [`docs/environment-blockers.md`](docs/environment-blockers.md). |
| **UE 5.9 C++ Modular Project Scaffold** | **Ready** | `.uproject`, target rules, INI configs, and 5 C++ modules (`VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`) ready to open on an x64 DX12 UE 5.9 workstation. |
| **Engine-Independent C++17 Core** | **Built & Verified** | Hybrid 3D plastic crumple lattice, detachable parts/glass/debris, JSON scenario model, chain-reaction property-damage scorer, and 3-tier LOD simulator compiled and tested locally with MSVC 14.44 ARM64 (`/W4`). |
| **10 / 25 / 50 / 100-Vehicle Benchmark** | **Measured** | See [`docs/benchmarks/initial-deformation-benchmark.md`](docs/benchmarks/initial-deformation-benchmark.md). |
| **Browser Deployment Feasibility** | **Harness Ready** | Pixel Streaming (WebRTC) recommended over experimental Wasm/WebGPU; probe harness verified via Node.js. See [`docs/browser-feasibility.md`](docs/browser-feasibility.md). |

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
    └── browser-feasibility/                     # Zero-dependency Node.js WebRTC/WebGPU probe
```

## Quick Start (Current Local Machine)

### 1. Run Native C++17 Unit Tests & 10/25/50/100-Vehicle Benchmarks

```powershell
pwsh -File tools/native-bench/build_and_run.ps1
```

Requires Visual Studio 2022 Build Tools (`vcvarsall.bat arm64`) and Windows SDK `10.0.26100.0` (already installed).

### 2. Run Browser Feasibility & Pixel Streaming Protocol Probe

```powershell
node tools/browser-feasibility/server.mjs
```

Then open `http://127.0.0.1:8787` in Chrome or Edge to inspect live WebGPU, WebAssembly, WebRTC codec, Gamepad, and Pointer Lock capabilities and test transport-agnostic UI-interaction envelopes.

## Opening in Unreal Engine 5.9 (x64 DX12 Workstation)

1. Provision or switch to a Windows 10/11 **x64** host with `≥ 32 GB` RAM and an SM6/DX12 Ultimate GPU (`≥ 8 GB` dedicated VRAM, e.g. RTX 2000+ / RX 6000+ / Arc A-series+).
2. Install **Unreal Engine 5.9** via Epic Games Launcher (or link GitHub to Epic Games if building from source for experimental WebAssembly/WebGPU).
3. Clone `TriAxis-Games/RealtimeMeshComponent` (MIT Core edition) into `ue5/VehicleDestructionSandbox/Plugins/RealtimeMeshComponent/` and enable it once verified on the host.
4. Add free Fab assets **City Sample** and **City Sample Vehicles** interactively via Epic Launcher/Fab.
5. Right-click `ue5/VehicleDestructionSandbox/VehicleDestructionSandbox.uproject` → **Generate Visual Studio project files**, build `VehicleDestructionSandboxEditor Win64 Development`, and open the Editor.
