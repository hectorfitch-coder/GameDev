# Pileup Lab

An original, visually realistic, physics-based vehicle destruction sandbox built in **Unreal Engine 5.9.0** (primary browser target: native WebAssembly + WebGPU). Players build fictional closed-course highway scenarios, drive cars/SUVs/vans/buses/lorries, trigger emergent chain-reaction pile-ups with permanent plastic deformation and detachable parts, and inspect fictional property-damage stats with slow-motion replays and instant reset.

> **Content guardrail:** Strictly fictional closed-course highway environments. Zero human injury or fatality modelling.

## How to Play Milestone 1 (Right Now)

1. Double-click **[`Play-Pileup-Lab.bat`](Play-Pileup-Lab.bat)** (opens UE 5.9.0 Editor with `-dx11`).
2. Click the green **▶ Play** button (or press **`Alt + P`**).

### Controls

| Action | Keyboard / Mouse / Gamepad |
|---|---|
| **Drive / Reverse** | `W` / `S` or Arrow Up/Down or Gamepad RT / LT |
| **Steer** | `A` / `D` or Arrow Left/Right or Left Stick X |
| **Handbrake / Drift** | `Space` or Gamepad Face Bottom |
| **Boost / Spectator Sprint** | `Left Shift` or Left Stick Press |
| **Camera Orbit / Look** | Mouse move |
| **Cycle Vehicle Camera** | `C` (1P / 3P / Exterior) or Gamepad Y/Triangle |
| **Toggle Free Spectator Cam** | `V` or Gamepad B/Circle |
| **Toggle Scenario Editor** | `Tab` (`1–5`: Car/SUV/Van/Bus/Lorry · `LMB`: place · `RMB`: delete) |
| **Traffic Scale Preset** | `G` (`10` → `25` → `50` vehicles) |
| **Cycle Weather & Grip** | `E` (`Clear` → `Overcast` → `Rain` → `Fog`) |
| **Slow Motion** | `T` (`1.0x` → `0.5x` → `0.25x` → `0.1x`) |
| **Pause / Resume** | `P` |
| **Instant Scenario Reset** | `R` or Gamepad Start/Menu |
| **Save / Load Scenario JSON** | `F5` / `F9` (`Saved/Scenarios/quick.json`) |
| **Record / Play Replay** | `F6` (start/stop) · `F7` (play last) |

## Repository Layout

```text
vehicle-destruction-sandbox/
├── Play-Pileup-Lab.bat                      # One-click UE 5.9.0 -dx11 Editor launcher
├── docs/                                    # Architecture, ADRs, licences, blockers, benchmarks
├── ue5/VehicleDestructionSandbox/           # Compiled UE 5.9.0 C++ project (5 modules)
│   └── Source/
│       ├── VDSCore/                         # Phase coordinator, enums, command envelopes
│       ├── VDSDeformation/                  # Pure C++17 lattice core + scoring + ProcMesh wrapper
│       ├── VDSVehicles/                     # AVDSDestructibleVehicle, AVDSDebrisPiece, AI, spectator
│       ├── VDSScenarioEditor/               # AVDSHighwayArena, HUD, controller, GameMode, JSON I/O
│       └── VDSReplay/                       # Unreal Replay System (DemoNetDriver) wrapper
└── tools/
    ├── native-bench/                        # Standalone MSVC ARM64 & Emscripten 6.0.10 Wasm tests
    ├── browser-feasibility/                 # Zero-dependency Node.js COOP/COEP + WebGPU/SIMD probe
    └── wasm-build/                          # One-time brother x64 Wasm/WebGPU build kit + _headers
```

## Standalone Core Tests (Native ARM64 + WebAssembly SIMD128)

```powershell
pwsh -File tools/native-bench/build_and_run.ps1
pwsh -File tools/native-bench/build_and_run_wasm.ps1
```

## Exporting to the Browser (£0 Cloudflare Pages Hosting)

UE 5.9.0 Launcher builds omit Wasm engine runtime libraries (`ADR-008`). Once Milestone 1 feels right locally, follow [`tools/wasm-build/BORROWED-PC-CHECKLIST.md`](tools/wasm-build/BORROWED-PC-CHECKLIST.md) for the **one-time** x64 compile on Hector's brother's PC (`tools/wasm-build/build_ue59_wasm.ps1`).
