# Open Questions & Sign-Offs Needed

## Needs Hector's Action (Manual Web / Sign-In Steps)

1. **Sign in to Epic Games Launcher & install Unreal Engine 5.9:**
   - Launcher is installed at `C:\Program Files\Epic Games\Launcher\Portal\Binaries\Win64\EpicGamesLauncher.exe`.
   - Sign in interactively, install **Unreal Engine 5.9**, and add free **City Sample Vehicles** from Fab (skip the full huge City Sample map for now to keep RAM/WebGPU size lean).
2. **Link GitHub ↔ Epic Games (`hectorfitch-coder`)** *(free, 2 mins)* at [epicgames.com/account/connections](https://www.epicgames.com/account/connections) — insurance in case Path B (brother compiles UE 5.9 source once) is needed.
3. **Once UE 5.9 finishes installing:** Tell the agent to run `RunUAT.bat Turnkey -command=VerifySdk -platform=Wasm`, launch Editor with `-dx11`, and test packaging `VehicleDestructionSandbox.uproject` to WebAssembly/WebGPU.

## Technical Open Questions

- Does **UE 5.9.0 Launcher** (Installed build) pass `VerifySdk -platform=Wasm` and `BuildCookRun -platform=Wasm` using our installed `C:\emsdk` (`6.0.10`, `EMSDK_ARCH=x86_64`)?
- How smoothly does the **UE 5.9 Editor** run on Snapdragon X / Adreno X1-45 under Prism with `-dx11` and Mobile/WebGPU settings?
- Does **`TriAxis-Games/RealtimeMeshComponent` Core (MIT)** compile cleanly under Emscripten `6.0.10`?
- Source free/CC0 **bus** and **lorry** meshes to supplement `City Sample Vehicles`.
