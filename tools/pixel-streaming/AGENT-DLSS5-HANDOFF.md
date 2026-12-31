# Antigravity Agent Handoff — Add NVIDIA DLSS 5 to Pileup Lab (UE 5.9.0)

> **Instructions for the Antigravity agent on Hector's brother's Windows x64 RTX PC:**  
> Read this entire file before making changes. Follow each step cleanly and verify every build.

> **Superseded on 31 December 2026. Do not follow this page.** To update the game, follow `AGENT-UPDATE.md` in the
> root of the repository. DLSS is being built separately and will come as its own release.

## Project Context

- **Game:** **Pileup Lab** (fictional highway-style physics-based vehicle destruction sandbox)
- **Repository:** `https://github.com/hectorfitch-coder/GameDev` (public, branch `main`)
- **UE Project:** `ue5/VehicleDestructionSandbox/VehicleDestructionSandbox.uproject`
- **Engine:** **Unreal Engine 5.9.0** (`++UE5+Release-5.9`, CL `61469031`)
- **Confirmed Target Host:** **Windows x64 (`AMD64`) + NVIDIA RTX 50-series (Blackwell) + 32 GB RAM** — full hardware support for **DLSS 5 (3D-Guided Neural Rendering)**, Multi Frame Generation, Ray Reconstruction, MAX RTX Lumen HWRT/Nanite/VSM, NVENC Pixel Streaming, and UE 5.9 Wasm/WebGPU compilation.
- **Current Graphics State (`Config/DefaultEngine.ini` + `Config/DefaultDeviceProfiles.ini`):** Already configured for **peak UE 5.9 RTX graphics & 8K Virtual Texturing** — `DX12 SM6`, **MegaLights (`r.MegaLights.Enable=1`)**, **Lumen HWRT Hit Lighting (`LightingMode=2`)**, Nanite (`MaxPixelsPerEdge=1`), Virtual Shadow Maps (`MaxPhysicalPages=8192`), `ASkyAtmosphere` + `AVolumetricCloud` + Volumetric Fog (`GridPixelSize=4`) + ACES PostProcess, `r.VirtualTextures=True` + `MaxLODSize=8192` + `r.MaxAnisotropy=16`, and Cinematic TSR (`r.AntiAliasingMethod=4`), while keeping `SM5` (`-dx11`) so Hector's Snapdragon X ARM64 laptop fallback continues to work.
- **8K Texture Pipeline:** Run `tools\assets\fetch_polyhaven_8k.ps1 -Resolution 8k` and follow `docs/peak-graphics-8k-guide.md` to import CC0 8K Poly Haven PBR maps + HDRI into UE 5.9 as Virtual Textures (our procedural highway & vehicles already generate metre-scaled world UVs and recomputed deformed normals/tangents).
- **Pixel Streaming:** `PixelStreaming2` plugin is enabled in `.uproject`.

## Step 1 — Pre-Flight Hardware & Environment Check

Run a quick shell check first:

```powershell
nvidia-smi
Get-CimInstance Win32_VideoController | Select-Object Name, DriverVersion
Get-ItemProperty "HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds" -ErrorAction SilentlyContinue
```

- **Confirm exact RTX 50-series GPU model & driver:** This rig is confirmed **Blackwell (RTX 50-series)** with `32 GB` RAM, so target full **DLSS 5 (3D-Guided Neural Rendering) + Multi Frame Generation + Ray Reconstruction + Super Resolution**. Still inspect `nvidia-smi` to log the exact model & driver version and confirm the latest Game Ready / Studio driver is installed.
- Confirm **Unreal Engine 5.9.0** is installed on this PC and the latest NVIDIA Game Ready / Studio driver is installed.

## Step 2 — Obtain Official NVIDIA DLSS 5 / Streamline Plugin (User Action)

NVIDIA gates DLSS / Streamline Unreal Engine plugins behind **NVIDIA Developer login + SDK EULA**. Do **not** attempt to bypass login or scrape gated downloads.

Ask the user to:
1. Sign in at [https://developer.nvidia.com/](https://developer.nvidia.com/).
2. Download the official **NVIDIA DLSS / Streamline plugin for Unreal Engine 5.9** (or latest UE 5.9-compatible DLSS 5 / Streamline beta package).
3. Tell you the extracted folder path.

## Step 3 — Integrate Cleanly Without Breaking Hector's ARM64 Laptop

1. **Install plugin(s):** Copy the extracted NVIDIA plugin folder(s) (e.g. `DLSS`, `Streamline`, `StreamlineCore`, `DLSSMoviePipelineSupport`, etc.) into:
   ```text
   ue5/VehicleDestructionSandbox/Plugins/
   ```
   - **Git hygiene:** Check file sizes before committing! Do not commit files >100 MB without Git LFS; if binaries are large, add `ue5/VehicleDestructionSandbox/Plugins/DLSS*/` (and/or `Streamline*/`) to `.gitignore` and document the install step in `docs/dependencies-and-licenses.md`.
2. **Enable plugin(s) safely:** Enable the exact `.uplugin` names shipped in the downloaded NVIDIA pack inside `ue5/VehicleDestructionSandbox/VehicleDestructionSandbox.uproject`. Mark them `"Optional": true` or document clearly so Hector's laptop isn't hard-blocked if he opens the project without the plugin.
3. **Configure `Config/DefaultEngine.ini`:**
   - Apply the exact DLSS 5 / Streamline / Ray Reconstruction / Multi Frame Generation CVars documented in the downloaded plugin's README (never invent undocumented CVars).
   - Keep `r.AntiAliasingMethod=4` (TSR) and `+D3D11TargetedShaderFormats=PCD3D_SM5` intact so non-RTX / `-dx11` systems fall back gracefully.
4. **Add clean runtime toggle (zero hard C++ link dependency):**
   - In `ue5/VehicleDestructionSandbox/Source/VDSScenarioEditor/Private/VDSSandboxPlayerController.cpp`, bind **`F8`** to cycle upscaler/DLSS modes via `IConsoleManager::Get().FindConsoleVariable(...)` (not direct DLSS headers!), so the C++ modules still compile identically on Hector's ARM64 laptop even without the NVIDIA plugin installed.
   - In `AVDSSandboxHUD.cpp`, display the active upscaler/DLSS mode in the top-left status card.
   - Optionally add a DLSS 5 / MAX-RTX quality preset inside `Play-Pileup-Lab-MAX-RTX.bat`.

## Step 4 — Build, Verify & Package

1. Compile Editor & verify zero errors:
   ```powershell
   & "<UE_5.9>\Engine\Build\BatchFiles\Build.bat" VehicleDestructionSandboxEditor Win64 Development -Project="$PWD\ue5\VehicleDestructionSandbox\VehicleDestructionSandbox.uproject" -WaitMutex
   ```
2. Package standalone `Win64 Development`:
   ```powershell
   & "<UE_5.9>\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun `
       -project="$PWD\ue5\VehicleDestructionSandbox\VehicleDestructionSandbox.uproject" `
       -noP4 -platform=Win64 -clientconfig=Development `
       -cook -build -stage -pak -archive -archivedirectory="$PWD\dist\Win64" `
       -map=/Engine/Maps/Templates/Template_Default -unattended -utf8output
   ```
3. Launch `dist\Win64\Windows\VehicleDestructionSandbox.exe -dx12 -ResX=1920 -ResY=1080` and verify in `Saved/Logs/` that **DLSS / Streamline initialised cleanly** (and that toggling `F8` works without crashing).
4. **Optional — Stream to Hector at 60 FPS (£0):** Run `tools\pixel-streaming\Start-Pixel-Streaming-Host.bat` with Tailscale so Hector can play the MAX RTX + DLSS 5 build in Chrome/Edge on his Snapdragon laptop (see `tools\pixel-streaming\PIXEL-STREAMING-GUIDE.md`).

## Guardrails (Do Not Break)

- Do **not** remove `SM5` / `-dx11` fallback compatibility.
- Do **not** break pure C++17 standalone tests (`tools/native-bench/build_and_run.ps1` must still pass `18/18`).
- Record what you changed and the exact NVIDIA plugin version/licence in `docs/dependencies-and-licenses.md`, `docs/CHANGELOG.md`, `docs/decisions.md` (append a new ADR — never edit existing ADRs), `docs/open-questions.md`, `docs/INDEX.md`, and `docs/handover.md`.
- Note: **Pileup Lab**'s current vehicles & highway are procedural C++ meshes — upgrading to Fab `City Sample Vehicles` + Poly Haven CC0 PBR textures will show off DLSS 5 dramatically better than flat vertex colours!
