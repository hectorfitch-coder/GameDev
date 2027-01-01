# Unreal project context

Read by the `ue-*` skills. Taken from the `.uproject`, `Target.cs` and `Build.cs` files on 31 December 2026; those files win if they differ.

- **Engine:** UE 5.9 (the `ue-*` skills target 5.8, so check signatures against the 5.9 headers). C++20, `BuildSettingsVersion.V8`.
- **Project:** `ue5/VehicleDestructionSandbox/VehicleDestructionSandbox.uproject`. Target platforms: Win64 and Wasm.
- **Modules (all Runtime):** `VDSCore` (base), `VDSDeformation` (deformation and procedural mesh), `VDSVehicles` (vehicles, debris, crash effects, ragdolls), `VDSScenarioEditor` (arena, HUD, pause menu, scenarios), `VDSReplay` (replay).
- **Prefix:** `VDS`, for example `AVDSDestructibleVehicle`, `UVDSDeformationComponent`.
- **Enabled plugins:** ChaosVehiclesPlugin, ChaosModularVehicle, MassGameplay, ProceduralMeshComponent, Niagara, EnhancedInput, Metasound, PixelStreaming2, PythonScriptPlugin, ModelContextProtocol and AllToolsets (last three editor only).
- **UI:** C++ HUD and Slate, no UMG widgets.
- **Hardware:** Hector's laptop is a Snapdragon X (ARM64) running `-dx11`. The high-end target is an RTX 50-series PC on DX12.
- **Not in Git:** Fab and City Sample content. Never commit raw Fab assets; this repository is public.
- **More detail:** `docs/architecture.md`, `docs/decisions.md`, `docs/dependencies-and-licenses.md`.
