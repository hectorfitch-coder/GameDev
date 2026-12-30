# Open Questions & Sign-Offs Needed

## Needs Hector's Decision

1. **Install Epic Games Launcher + `emsdk 6.0.10` locally on this laptop? (Path A — try first, £0)**
   - Tests whether UE 5.9.0 Launcher's built-in `Wasm` manifests can package directly (avoiding asking your brother for an engine compile) and lets us test running the Editor with **`-dx11`** (Mobile/WebGPU renderer defaults).
   - *Explicit yes required before installing anything.*
2. **Link GitHub ↔ Epic Games (`hectorfitch-coder`)?** *(Free, 2 mins)*
   - Needed only if Path B (your brother compiles UE 5.9 from source once) is required.
3. **If Path B is needed — export reusable Installed Build?**
   - Pass `-MakeInstalledBuild` on your brother's PC so you can copy `C:\UE59-Installed` home on a USB SSD and never ask him to rebuild the engine again.
4. **Paid Deformation Plugin Budget (Deferred):** Keep **£0** free/MIT (`VDSDeformation` + `RealtimeMeshComponent` Core) unless a later UE 5.9 vertical slice shows art/shader gaps worth paying for (e.g. `Crushform`).

## Technical Open Questions

- Does **UE 5.9.0 Launcher** (Installed build) pass `RunUAT.bat Turnkey -command=VerifySdk -platform=Wasm` + `BuildCookRun -platform=Wasm` cleanly with pinned `emsdk 6.0.10`?
- How smoothly does the **UE 5.9 Editor** run on Snapdragon X / Adreno X1-45 under Prism with `-dx11` and Mobile/WebGPU settings?
- Does **`TriAxis-Games/RealtimeMeshComponent` Core (MIT)** compile cleanly under Emscripten `6.0.10`? (All Wasm plugins must include source code.)
- What is the final packaged Wasm/WebGPU download size and FPS on Chrome/Edge (remembering the `~4 GB` client memory ceiling and keeping `City Sample` usage lean)?
- Source free/CC0 **bus** and **lorry** meshes to supplement `City Sample Vehicles`.
