# Handover Note

**Last updated:** 30 December 2026 (UE 5.9.0 compiled cleanly & live `-dx11` Editor running!)  
**Repository:** `c:\Users\hecto\code\vehicle-destruction-sandbox` (branch: `main`)

## Where Things Stand

- **Unreal Engine 5.9.0 (`++UE5+Release-5.9`, CL `61469031`)** installed at `C:\Users\hecto\Epic Games\UE_5.9`.
- **Toolchain complete on this laptop:** Epic Games Launcher, `emsdk 6.0.10` (`C:\emsdk`, `WASM_EMSDK_ROOT`, `EMSDK_ARCH=x86_64`), `.NET 10 SDK 10.0.405` (ARM64), `.NET Framework 4.8.1 Developer Pack`, VS 2022 Build Tools `14.44`.
- **All 5 custom C++ modules compiled & loaded in real UE 5.9.0 (`Result: Succeeded`):** `VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`.
- **Live GUI Editor verified running (`-dx11`):** `PID 2824`, `932 MB` RAM, title `Unreal Editor - VehicleDestructionSandbox`.
- **Both standalone test suites passing:** MSVC ARM64 (`18/18`) and Emscripten `6.0.10` SIMD128 (`18/18`).
- **Confirmed Launcher Wasm status:** `Engine\Platforms\Wasm` contains only `AutomationScripts\net10.0\` — no Wasm runtime libs. Per `ADR-008`, develop locally in `-dx11` Editor, then have Hector's brother run `tools/wasm-build/build_ue59_wasm.ps1` **once** for the browser export.

## First Action Next Session

1. Import free **`City Sample Vehicles`** (or placeholder boxy car/SUV/van/bus/lorry meshes) + Poly Haven CC0 asphalt/barrier textures into `ue5/VehicleDestructionSandbox/Content/`.
2. Create the fictional highway testbed map (`/Game/Maps/HighwayTestbed`) and set up Blueprint subclasses of `AVDSGameMode`, `AVDSPlayerController`, `AVDSVehiclePawn`, and `AVDSHighwayAIController`.
3. Play-test in Editor (`-dx11`), verify visible crumpling + detached parts + spectator camera + reset, then hand `BORROWED-PC-CHECKLIST.md` to Hector's brother for the single Wasm/WebGPU export.
