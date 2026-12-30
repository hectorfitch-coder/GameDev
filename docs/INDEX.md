# Vehicle Destruction Sandbox — Documentation Index

**Target engine:** Unreal Engine 5.9 (locked; no engine substitution).  
**Last updated:** 30 December 2026.

## Status Snapshot

- **UE 5.9 Editor / Cook:** Blocked locally on Windows 11 ARM64 (`Snapdragon X`, `Adreno X1-45` 128 MB dedicated VRAM, `15.6 GB` RAM).
- **UE 5.9 C++ Project Scaffold:** Complete (`VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`).
- **Engine-Independent C++17 Core:** Compiled cleanly with MSVC 14.44 ARM64 (`/W4 /WX`), **18/18 unit tests passing**, **10/25/50/100-vehicle benchmark measured**.
- **Browser Feasibility:** Pixel Streaming (WebRTC) recommended; zero-dependency Node.js loopback harness smoke-tested.

## Document Map

| File | Purpose |
|---|---|
| [`README.md`](../README.md) | Overview, repo layout, quick-start commands |
| [`CHANGELOG.md`](CHANGELOG.md) | Chronological summary of changes |
| [`decisions.md`](decisions.md) | Append-only Architecture Decision Records (ADRs) |
| [`open-questions.md`](open-questions.md) | Unresolved questions & sign-offs awaiting Hector |
| [`handover.md`](handover.md) | Next-session continuity handover |
| [`environment-blockers.md`](environment-blockers.md) | Exact local UE 5.9 hardware/software blockers & unblocking options |
| [`dependencies-and-licenses.md`](dependencies-and-licenses.md) | Audit of all 8 prompt components + paid Fab alternatives |
| [`architecture.md`](architecture.md) | 4-phase gameplay, hybrid destruction, 3-tier LOD, module graph |
| [`browser-feasibility.md`](browser-feasibility.md) | UE 5.9 Wasm/WebGPU vs Pixel Streaming comparison & probe results |
| [`benchmarks/initial-deformation-benchmark.md`](benchmarks/initial-deformation-benchmark.md) | Measured 10/25/50/100-vehicle native C++17 core results |

## Recommended Next Steps

1. Choose how to unblock **UE 5.9 x64 DX12** (`Option A`: AWS EC2 `g5.2xlarge` / `g6.2xlarge` workstation vs `Option B`: local x64 RTX PC).
2. On the x64 host: install UE 5.9, add free Fab **City Sample** & **City Sample Vehicles**, vendor **RealtimeMeshComponent** (MIT Core), and compile `VehicleDestructionSandbox.uproject`.
3. Build the first vertical-slice UE 5.9 level (fictional highway straightaway, 2 drivable vehicles, AI traffic, Chaos Modular Vehicle breakable panels, RMC mesh binding, spectator cam, reset) and re-run 10/25/50/100 benchmarks inside Unreal Insights.
4. Wire `PixelStreaming2` + `EpicGames/PixelStreamingInfrastructure` for live browser playtesting from this ARM64 laptop.
