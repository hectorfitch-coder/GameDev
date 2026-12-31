# Handover Note — Pileup Lab

**Last updated:** 31 December 2026 (Win64 standalone build succeeded & `dist\Pileup-Lab-Win64.zip` verified at `538.62 MB`, `56` files)  
**Local repo:** `c:\Users\hecto\code\vehicle-destruction-sandbox` (branch: `main`)  
**GitHub remote:** `https://github.com/hectorfitch-coder/GameDev` (private)  
**Engine:** Unreal Engine `5.9.0` (`++UE5+Release-5.9`, CL `61469031`)

## Where Things Stand

- **Editor playable right now:** Double-click `Play-Pileup-Lab.bat` at repo root → opens UE 5.9.0 Editor (`-dx11`, lightweight `Template_Default` map) → press **Play (`Alt+P`)**.
- **All 5 UE 5.9.0 modules compile cleanly (`Result: Succeeded`):** `VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`.
- **MAX RTX + dual-mode configuration (`ADR-010`):**
  - `Config/DefaultEngine.ini` upgraded to **MAX UE 5.9 RTX defaults** (`DX12 SM6`, Lumen GI & Reflections Hardware Ray Tracing, Nanite, Virtual Shadow Maps, `r.RayTracing=True`, Cinematic TSR `r.AntiAliasingMethod=4`), while retaining `PCD3D_SM5` for Hector's Snapdragon X ARM64 `-dx11` fallback.
  - `PixelStreaming2` enabled in `VehicleDestructionSandbox.uproject`; `dist/` added to `.gitignore`.
  - Root `Play-Pileup-Lab-Standalone.bat` ready for Editor-free Snapdragon X play (`-dx11`, `1280×720`, low scalability).
  - `tools/pixel-streaming/` kit ready for Hector's brother's confirmed **Windows x64 + NVIDIA RTX 50-series (Blackwell) + 32 GB RAM** PC: `Play-Pileup-Lab-MAX-RTX.bat`, `Start-Pixel-Streaming-Host.bat`, `PIXEL-STREAMING-GUIDE.md`, `README-FOR-BROTHER.txt`, and `AGENT-DLSS5-HANDOFF.md`.
- **Win64 packaging status (COMPLETE, 31 Dec 2026):** `BuildCookRun Win64 Development` (`-iterativecooking -ubtargs="-NoUBA"`) succeeded (`ExitCode=0`, `3m0s`) after removing the redundant `SetMassOverrideInKg` call from `AVDSDestructibleVehicle`'s constructor. `VehicleDestructionSandbox.exe` sits directly under `dist\Win64\` (flat UE 5.9 `-archive` layout; launcher scripts updated to match). Brother zip **`dist\Pileup-Lab-Win64.zip`** built and verified (**`538.62 MB`**, **`56` files**, all 4 helper scripts/guides at root).
- **DLSS 5 status:** **NOT bundled** (proprietary NVIDIA Developer Portal licence, gated behind login + EULA, requires RTX 50-series Blackwell GPU). Integrated cleanly by Hector's brother's Antigravity agent via `tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md` (`IConsoleManager` / `F8` toggle so ARM64 builds keep zero hard link dependency).
- **Milestone 1 features included:**
  - Fictional 600 m 4-lane highway arena with Jersey barriers, gantries, destructible barrels, and live weather (`Clear`/`Overcast`/`Rain`/`Fog` + road grip).
  - 5 sculpted deformable vehicle categories (`Car`, `SUV`, `Van`, `Bus`, `Lorry`), 4-corner raycast suspension, detachable bumpers/bonnets/doors/wheels + shattering glass shards, AI traffic yielding to Chaos physics on hit.
  - Scenario Editor (`Tab`, `1–5`, LMB place, RMB delete), `10/25/50` presets (`G`), 1P/3P/Exterior cameras (`C`), free spectator (`V`), slow-mo (`T`), pause (`P`), instant reset (`R`), JSON save/load (`F5/F9`), Replay (`F6/F7`), and live fictional property-damage Canvas HUD.
- **Standalone test suites passing:** MSVC ARM64 (`18/18`) & Emscripten `6.0.10` SIMD128 (`18/18`).

## First Action Next Session

1. Smoke-test `Play-Pileup-Lab-Standalone.bat` locally on Hector's Snapdragon X (`-dx11`, `1280×720`) and collect playtest notes (handling, crumple intensity, FPS).
2. Send **`dist\Pileup-Lab-Win64.zip`** (`538.62 MB`, `56` files) to Hector's brother's RTX 50-series rig (`Play-Pileup-Lab-MAX-RTX.bat`, optional free Tailscale Pixel Streaming, optional `AGENT-DLSS5-HANDOFF.md`).
3. Import free Fab **`City Sample Vehicles`** + **Poly Haven** CC0 textures to upgrade visual fidelity, add **Niagara** sparks/dust and **MetaSounds** impact audio.
4. Once Milestone 1/2 is tuned, run `tools/wasm-build/build_ue59_wasm.ps1` **once** on Hector's brother's x64 PC for £0 Cloudflare Pages browser hosting (`ADR-008`).
