# Pileup Lab

An original, visually realistic, physics-based vehicle destruction sandbox built in **Unreal Engine 5.9.0** (primary browser target: native WebAssembly + WebGPU). Players build fictional closed-course highway scenarios, drive cars/SUVs/vans/buses/lorries, trigger emergent chain-reaction pile-ups with permanent plastic deformation and detachable parts, and inspect fictional property-damage stats with slow-motion replays and instant reset.

> **Setting:** fictional closed-course highway environments.

> **Cloning this repository does not give you the full game.** The city, City Sample cars and people come from Fab, whose licence does not allow the raw files here, so a clone shows simple fallback cars and no city. The full game is the packaged Windows build.
>
> **To play the full game,** use the [Releases page](https://github.com/hectorfitch-coder/GameDev/releases). Agents updating a player's PC should follow [`AGENT-UPDATE.md`](AGENT-UPDATE.md).

## How to Play Milestone 1

### Option A — Local Snapdragon X Laptop (Editor, Works Right Now)

1. Double-click **[`Play-Pileup-Lab.bat`](Play-Pileup-Lab.bat)** (opens UE 5.9.0 Editor with `-dx11`).
2. Click the green **▶ Play** button (or press **`Alt + P`**).

### Option B — Local Snapdragon X Laptop (Standalone, Zero Editor Overhead)

Once the background `BuildCookRun Win64 Development` package finishes:

1. Double-click **[`Play-Pileup-Lab-Standalone.bat`](Play-Pileup-Lab-Standalone.bat)** (auto-detects `dist\Win64\Windows\VehicleDestructionSandbox.exe` or `WindowsNoEditor\`, launches `-dx11` at `1280×720` with low scalability settings).

### Option C — Brother's RTX 50-Series Rig (MAX RTX, Pixel Streaming & Optional DLSS 5)

One packaged `Win64 Development` build (`dist\Win64\Windows\`, zipped as `dist\Pileup-Lab-Win64.zip` — **pending final `BuildCookRun` completion**) targets **MAX UE 5.9 RTX graphics** by default (`DX12 SM6`, Lumen Hardware Ray Tracing, Nanite, Virtual Shadow Maps, Cinematic TSR) while retaining `SM5` (`-dx11`) for Hector's laptop:

- **Direct MAX RTX play:** Extract the zip and double-click **`Play-Pileup-Lab-MAX-RTX.bat`**.
- **60 FPS private browser streaming (£0):** Follow **[`tools/pixel-streaming/PIXEL-STREAMING-GUIDE.md`](tools/pixel-streaming/PIXEL-STREAMING-GUIDE.md)** using free Tailscale + **`tools/pixel-streaming/Start-Pixel-Streaming-Host.bat`**.
- **Optional NVIDIA DLSS 5 (Blackwell):** Open **[`tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md`](tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md)** with an Antigravity agent on the RTX 50-series PC (not bundled; gated behind NVIDIA Developer Portal login + EULA).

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
| **Traffic Speed** | `[` / `]` (kept for each layout) |
| **Number of Vehicles (staging)** | `,` / `.` (kept for each layout) |
| **Cycle Weather & Grip** | `E` (`Clear` → `Overcast` → `Rain` → `Fog`) |
| **Slow Motion** | `T` (`1.0x` → `0.5x` → `0.25x` → `0.1x`) |
| **Pause / Resume** | `P` |
| **Instant Scenario Reset** | `R` or Gamepad Start/Menu |
| **Save / Load Scene** | `F5` (staging only) / `F9` (`Saved/Scenarios/quick.json`) |
| **Record / Play Replay** | `F6` (start/stop) · `F7` (play last) |

## Repository Layout

```text
vehicle-destruction-sandbox/
├── Play-Pileup-Lab.bat                      # One-click UE 5.9.0 -dx11 Editor launcher
├── Play-Pileup-Lab-Standalone.bat           # Editor-free Snapdragon X -dx11 standalone launcher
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
    ├── pixel-streaming/                     # MAX RTX launcher, Pixel Streaming host, brother & DLSS 5 handoff
    └── wasm-build/                          # One-time brother x64 Wasm/WebGPU build kit + _headers
```

## Standalone Core Tests (Native ARM64 + WebAssembly SIMD128)

```powershell
pwsh -File tools/native-bench/build_and_run.ps1
pwsh -File tools/native-bench/build_and_run_wasm.ps1
```

## Exporting to the Browser (£0 Cloudflare Pages Hosting)

UE 5.9.0 Launcher builds omit Wasm engine runtime libraries (`ADR-008`). Once Milestone 1 feels right locally, follow [`tools/wasm-build/BORROWED-PC-CHECKLIST.md`](tools/wasm-build/BORROWED-PC-CHECKLIST.md) for the **one-time** x64 compile on Hector's brother's PC (`tools/wasm-build/build_ue59_wasm.ps1`).
