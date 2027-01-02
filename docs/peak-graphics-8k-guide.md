# Peak UE 5.9 Graphics & 8K Texture Pipeline Guide

This guide explains what is **already live in C++ & INI configs today** and the exact steps to unlock true **8K (`8192×8192`) CC0 textures**, **City Sample Vehicles**, and **NVIDIA DLSS 5** on an RTX 50-series (Blackwell) PC.

---

## 1. Already Live Right Now (Zero Extra Downloads)

Every RTX build (`Play-Pileup-Lab-MAX-RTX.bat` & `Start-Pixel-Streaming-Host.bat`) now runs with:

- **DirectX 12 SM6 + MegaLights (`r.MegaLights.Enable=1`)** — dynamic shadowed headlights & overhead highway gantry spotlights without frame-rate collapse.
- **Lumen Hardware Ray Tracing — Hit Lighting (`r.Lumen.HardwareRayTracing=True`, `LightingMode=2`)** — real multi-bounce global illumination and crisp ray-traced reflections across crumpled metal.
- **Recomputed deformed normals & tangents** (`UKismetProceduralMeshLibrary::CalculateTangentsForMesh` in `UVDSDeformationComponent`) — dents and crumples now catch sunlight, headlights, and gantry spotlights accurately instead of keeping flat box shading.
- **Finer vehicle mesh subdivision (`16×8×6`)** and **metre-scaled world UVs** across both the 600 m highway and every vehicle body/prop so real 8K PBR textures tile sharply with zero stretching.
- **Full UE 5.9 atmosphere stack:** `ASkyAtmosphere` + `AVolumetricCloud` (`m_SimpleVolumetricCloud_Inst`) + `SunLight` Atmosphere Sun + real-time capture `ASkyLight` + Volumetric `AExponentialHeightFog` (`GridPixelSize=4`, `GridSizeZ=128`) + unbound ACES `APostProcessVolume` (Bloom, Auto Exposure, Vignette, AO).
- **Time of day and weather** (chosen in the setup or pause menu): `Noon`, `Golden Hour` (default), `Dusk`, `Midnight` × `Clear`, `Overcast`, `Rain`, `Fog`.
- **8K Virtual Texturing unlocked** in `Config/DefaultEngine.ini` (`r.VirtualTextures=True`, `r.VT.MaxAnisotropy=16`, `r.MaxAnisotropy=16`, `r.Streaming.PoolSize=6144`) and `Config/DefaultDeviceProfiles.ini` (`MaxLODSize=8192` for `World*` and `Vehicle*` texture groups).
- **Laptop safety preserved:** `Play-Pileup-Lab-Standalone.bat` forces `-dx11` + `r.MegaLights.Enable 0`, `r.VolumetricCloud 0`, `r.VolumetricFog 0`, `r.Streaming.PoolSize 512` so Hector's Snapdragon X ARM64 laptop stays responsive.

---

## 2. Step 2 — Drop In Real 8K CC0 Poly Haven Textures

1. Preview the planned downloads (safe dry-run, no network):
   ```powershell
   pwsh -NoProfile -ExecutionPolicy Bypass -File tools\assets\fetch_polyhaven_8k.ps1 -DryRun
   ```
2. Download the **CC0** `8k` maps (`asphalt_02`, `concrete_wall_008`, `corrugated_iron`, plus `kloofendal_48d_partly_cloudy_puresky` 8K EXR HDRI):
   ```powershell
   pwsh -NoProfile -ExecutionPolicy Bypass -File tools\assets\fetch_polyhaven_8k.ps1 -Resolution 8k
   ```
   *(Use `-Resolution 4k` for faster downloads or lower VRAM.)*
   Files land in `ue5/VehicleDestructionSandbox/Content/Textures8K/` (keep large raw downloads out of Git or use Git LFS).
3. In **UE 5.9 Editor**, import the textures with:
   - **Virtual Texture Streaming:** `True` (critical so 8K maps stream tiles only as needed instead of exhausting VRAM).
   - **Maximum Texture Size:** `8192` (not capped at `4096`).
   - **Normal Map (`nor_dx`):** Texture Group = `WorldNormalMap`, Compression = `Normalmap (DXT5/BC5)`.
   - **Roughness / AO / Metal:** disable `sRGB` (`False`).
4. Build `M_VDS_Highway_8K` (and matching `M_VDS_Concrete_8K` / `M_VDS_Metal_8K`) multiplying world-UVs cleanly and assign to `RoadVisualMesh` / `AVDSCrashProp::VisualMesh` — because our C++ geometry already emits **metre-scaled world UVs**, the 8K asphalt grain and concrete pitting line up immediately.

---

## 3. Step 3 — Photoreal Meshes & NVIDIA DLSS 5 (Brother's RTX 50-Series Rig)

- **Free Fab `City Sample Vehicles`:** Add from Fab (`https://www.fab.com/listings/2909157b-ddfa-4cef-a925-69dc2467021f`) to swap out procedural milestone bodies with high-poly Nanite automotive paint, glass, chrome, and interiors.
- **NVIDIA DLSS 5 (3D-Guided Neural Rendering) + Multi Frame Generation + Ray Reconstruction:** Follow [AGENT-DLSS5-HANDOFF.md](../tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md) on the **Windows x64 + RTX 50-series (Blackwell) + 32 GB RAM** rig. Requires NVIDIA Developer login + EULA acceptance (proprietary binaries are never committed).
- **8K tip:** Pair `r.VirtualTextures=True` with **16 GB+ VRAM** (or drop `r.Streaming.PoolSize` to `4096` if running at `4K` + Multi Frame Generation simultaneously).
