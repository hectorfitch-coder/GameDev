# Open Questions & Sign-Offs Needed

## Active Step

1. **Wait for Unreal Engine 5.9 download to finish in Epic Games Launcher** (started 30 Dec 2026).
   - Once complete, run `tools/wasm-build/test_local_ue59.ps1 -PackageWasm -LaunchEditor` to verify `VerifySdk -platform=Wasm`, compile `VehicleDestructionSandboxEditor`, launch with `-dx11`, and test-package to WebAssembly/WebGPU.
   - Add free **City Sample Vehicles** from Fab (skip the full huge City Sample map initially).
2. **Optional Path B insurance (2 mins, free):** Link GitHub **`hectorfitch-coder`** at [epicgames.com/account/connections](https://www.epicgames.com/account/connections) in case your brother needs to run a one-time x64 compile.

## Technical Open Questions (Verify Immediately After Download)

- Does **UE 5.9.0 Launcher** pass `RunUAT.bat Turnkey -command=VerifySdk -platform=Wasm` and `BuildCookRun -platform=Wasm` using `C:\emsdk` (`6.0.10`, `EMSDK_ARCH=x86_64`)?
- Are there any minor UE 5.9 header/API signature tweaks needed when compiling the newly added `VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, and `VDSReplay` modules under UnrealBuildTool?
- How smoothly does the UE 5.9 Editor run under Prism with `-dx11` and Mobile/WebGPU settings on Snapdragon X / Adreno X1-45?
- Does `TriAxis-Games/RealtimeMeshComponent` Core (MIT) outperform built-in `ProceduralMeshComponent` enough on WebGPU/Emscripten `6.0.10` to adopt it later?
- Source free/CC0 **bus** and **lorry** meshes to supplement `City Sample Vehicles`.
