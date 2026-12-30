# Vehicle Destruction Sandbox — Documentation Index

**Target engine:** Unreal Engine 5.9 (locked; no engine substitution).  
**Last updated:** 30 December 2026.

## Status Snapshot

- **UE 5.9 Editor / Cook:** Blocked locally on Windows 11 ARM64 (`Snapdragon X`, `Adreno X1-45` 128 MB dedicated VRAM, `15.6 GB` RAM).
- **UE 5.9 C++ Project Scaffold:** Milestone 1 gameplay classes complete (`VDSGameMode`, `UVDSScoringSubsystem`, `UVDSDeformationComponent` + built-in `ProceduralMeshComponent`, `AVDSVehiclePawn`, `AVDSHighwayAIController`, `AVDSSpectatorPawn`, `AVDSPlayerController`, `UVDSScenarioSubsystem`, `UVDSReplaySubsystem`).
- **Post-Download Checker:** `tools/wasm-build/test_local_ue59.ps1` ready (`-CheckOnly`, `-PackageWasm`, `-LaunchEditor`).
- **LIVE IN UE 5.9.0 EDITOR (30 Dec 2026):** `VehicleDestructionSandboxEditor Win64 Development` compiled cleanly (`Result: Succeeded`) on this Snapdragon X laptop! All 5 custom C++ modules loaded headless (`478 MB` RAM) and the GUI **Unreal Editor (`-dx11`)** is open (`PID 2824`, `932 MB` RAM).
- **Wasm Export Requirement Confirmed:** UE 5.9.0 Launcher ships only `Wasm` AutomationScripts (no runtime libs) → develop locally in `-dx11` Editor, then have Hector's brother run `build_ue59_wasm.ps1` **once** (`ADR-008`) for £0 Cloudflare Pages hosting.
- **Primary Browser Target:** **UE 5.9 Native WebAssembly + WebGPU** (ADR-006, supersedes ADR-004). £0 static hosting with COOP/COEP `_headers`, pinned `emsdk 6.0.10`, Mobile/WebGPU + DX11 renderer alignment.
- **One-Time Brother Build Kit:** Ready at `tools/wasm-build/` (`build_ue59_wasm.ps1` with `-UseInstalledEngine` and `-MakeInstalledBuild`, plus `BORROWED-PC-CHECKLIST.md`).
- **Browser Readiness Probe:** COOP/COEP + Wasm SIMD128 + WebGPU probe smoke-tested (`HTTP 200`, `COOP: same-origin`, `COEP: require-corp`).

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
| [`browser-feasibility.md`](browser-feasibility.md) | UE 5.9 Native WebAssembly/WebGPU (Primary) vs Pixel Streaming & COOP/COEP probe results |
| [`../tools/wasm-build/BORROWED-PC-CHECKLIST.md`](../tools/wasm-build/BORROWED-PC-CHECKLIST.md) | "Compile Once, Create Forever" checklist for Path A (local Launcher) & Path B (brother's x64 PC) |
| [`benchmarks/initial-deformation-benchmark.md`](benchmarks/initial-deformation-benchmark.md) | Measured 10/25/50/100-vehicle native C++17 core results |

## Recommended Next Steps

1. Approve **installing Epic Games Launcher + `emsdk 6.0.10`** on this laptop to test **Path A** (Launcher UE 5.9 + `-dx11` editor + `VerifySdk -platform=Wasm`).
2. Link **`hectorfitch-coder`** to Epic Games (free, 2 mins) as insurance if **Path B** (brother compiles UE 5.9 once) is needed.
3. Keep scenarios runtime JSON-driven so unlimited new highway crashes can be authored in-browser without recompiling C++.
