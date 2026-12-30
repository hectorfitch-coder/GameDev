# Open Questions & Next Actions

## Current Step (UE 5.9.0 Editor Is Live!)

1. **Add free `City Sample Vehicles` from Fab** inside Epic Games Launcher → add to `VehicleDestructionSandbox` (or migrate only the car/SUV/van meshes you want).
2. **Build the Milestone 1 highway level inside the open UE 5.9.0 `-dx11` Editor:**
   - Fictional 4-lane closed-course highway straightaway with concrete Jersey barriers (`Poly Haven` CC0 asphalt/concrete PBR).
   - 2+ drivable vehicles (`AVDSVehiclePawn` + `UVDSDeformationComponent` + Chaos Vehicles).
   - AI traffic (`AVDSHighwayAIController`) + spectator cam (`AVDSPlayerController` / `AVDSSpectatorPawn`) + instant reset (`AVDSGameMode` + `UVDSScenarioSubsystem`).
3. **When Milestone 1 is playable locally:** Link **`hectorfitch-coder`** at [epicgames.com/account/connections](https://www.epicgames.com/account/connections) and have your brother run `tools/wasm-build/BORROWED-PC-CHECKLIST.md` **once** to export the static WebAssembly/WebGPU build for **£0 Cloudflare Pages hosting**.

## Technical Open Questions

- Does `UnrealEditor.exe -dx11` stay responsive on Snapdragon X / Adreno X1-45 once vehicles, Chaos physics, and textures are loaded in a real level?
- Source free/CC0 **bus** and **lorry** meshes to supplement `City Sample Vehicles`.
- Verify `RealtimeMeshComponent` Core (MIT) vs built-in `ProceduralMeshComponent` performance in the final Wasm/WebGPU browser build.
