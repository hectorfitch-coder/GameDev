# Dependencies & Licence Audit

Audited on **30 December 2026**. All adopted dependencies are permissively licensed (MIT / CC0) or free first-party Epic/Fab UE-Only content. **No GPL code and no paid plugins have been incorporated or purchased.**

## Prompt-Specified Components

| Component | Source | Licence | Engine Compatibility | Maintenance / Fit | Verdict |
|---|---|---|---|---|---|
| **City Sample** | [Fab `4898e707-7855-404b-af0e-a505ee690e68`](https://www.fab.com/listings/4898e707-7855-404b-af0e-a505ee690e68) | Free **Fab UE-Only** commercial licence (Personal `<$100k` / Pro `>$100k` annual revenue; no export to non-UE engines; no standalone asset redistribution). | Officially updated by Epic to **UE 5.8** (native PCG & Mass traffic). Requires verification/upgrade check in UE 5.9 on x64 host. | High quality benchmark for Mass Entity traffic, modular highways, lighting. Large download. | **Adopt (pending interactive Fab login)** — extract highway road kit & Mass traffic patterns only; keep scenario maps fictional. |
| **City Sample Vehicles** | [Fab `2909157b-ddfa-4cef-a925-69dc2467021f`](https://www.fab.com/listings/2909157b-ddfa-4cef-a925-69dc2467021f) | Free **Fab UE-Only** commercial licence (same terms as City Sample). | UE 5.x (extractable for UE 5.9 Chaos Vehicles / Modular Vehicles). | Drivable car, SUV, and van/utility base meshes. Does **not** cover full articulated buses/heavy lorries on its own. | **Adopt (pending interactive Fab login)** — supplement buses and lorries from free Fab / CC0 packs later. |
| **Realtime Mesh Component (RMC)** | [`TriAxis-Games/RealtimeMeshComponent`](https://github.com/TriAxis-Games/RealtimeMeshComponent) | **Core Edition: MIT** (Pro Edition on Fab uses Fab EULA). | Supports **UE 5.5 – 5.9**. | Active C++/BP plugin for fast runtime mesh buffer creation and partial updates — strong match for permanent lattice-driven deformation. | **Adopt Core Edition (MIT)** — integrate into `ue5/.../Plugins/` once verified on UE 5.9 x64 build. |
| **Soft Mesh** | [`JohannHotzel/soft-mesh`](https://github.com/JohannHotzel/soft-mesh) | **MIT** | **Unity only** (C# + HLSL compute shader). Not compatible with Unreal Engine directly. | Useful design reference: separates GPU elastic spring simulation (`SoftMesh`) from lightweight permanent denting + async collider update (`SoftMeshLight`). | **Reference only** — do not vendor Unity code. |
| **MallangPhysics** | [`wjsekrud/MallangPhysics`](https://github.com/wjsekrud/MallangPhysics) | **MIT** | **UE 5.6 – 5.8** (UE 5.9 compatibility not yet confirmed). | GPU soft-body plugin aimed at **elastic flesh/skin jiggle and inertia**, not plastic sheet-metal crumpling or fracture. | **Reference only** — wrong constitutive model for metal crashes; revisit only for rubber tyres/soft cargo if updated to UE 5.9. |
| **Rigs of Rods** | [`RigsOfRods/rigs-of-rods`](https://github.com/RigsOfRods/rigs-of-rods) | **GPL-3.0 (Copyleft)** | N/A (custom Ogre/C++ engine). | **INCOMPATIBLE** with Unreal Engine EULA and proprietary commercial distribution. | **DO NOT COPY OR LINK CODE.** High-level published node-beam engineering concepts only (clean-room implementation). |
| **Poly Haven** | [`polyhaven.com`](https://polyhaven.com/) | **CC0 1.0 Universal (Public Domain)** | Engine-agnostic (HDRIs, PBR textures, glTF/FBX meshes). | Actively maintained, zero attribution required, commercial safe. | **Adopt** — highway asphalt, weathered concrete Jersey barriers, signage PBR sets, HDRI skies, roadside props. |
| **Poly Haven: Fir Sapling Medium** | [`polyhaven.com/a/fir_sapling_medium`](https://polyhaven.com/a/fir_sapling_medium) | **CC0 1.0** (licence page checked 31 December 2026) | Rendered to flat pictures with Blender. | Used for the roadside fir trees (`tools/assets/scenery/`). | **Adopted** |
| **Poly Haven: M1 road surface and plants** | `asphalt_04`, `grass_medium_02`, `weed_plant_02`, `nettle_plant`, `shrub_02` at [`polyhaven.com`](https://polyhaven.com/license) | **CC0 1.0** (licence page checked 1 January 2027) | glTF and textures, imported by `tools/assets/uk_motorway`. | Not in Git. | **Adopted** |
| **Quixel Megascans: M1 road pieces** | Four listings on Fab, named in `docs/uk-motorway.md` | Free, **Fab Standard License** (pages checked 1 January 2027): may be built into the game, source files never in this repository | glTF and textures, imported by `tools/assets/uk_motorway`. | Not in Git. | **Adopted** |
| **OpenStreetMap** | [`openstreetmap.org/copyright`](https://www.openstreetmap.org/copyright) | **Open Database License 1.0** (credit needed; adapted data stays under it) | Distances in `Core/UKMotorway.cpp`. | See [`uk-motorway.md`](uk-motorway.md). | **Adopted** |
| **Poly Haven: skies** | [`qwantani_noon_puresky`](https://polyhaven.com/a/qwantani_noon_puresky), [`qwantani_late_afternoon_puresky`](https://polyhaven.com/a/qwantani_late_afternoon_puresky), [`qwantani_sunset_puresky`](https://polyhaven.com/a/qwantani_sunset_puresky), [`qwantani_night_puresky`](https://polyhaven.com/a/qwantani_night_puresky), [`overcast_soil_puresky`](https://polyhaven.com/a/overcast_soil_puresky) | **CC0 1.0** (pages checked 1 January 2027) | Imported as HDR textures. | Used for the photographed sky (`tools/assets/look/`). Kept out of Git because of their size. | **Adopted** |
| **Poly Haven: occlusion maps** | [`asphalt_02`](https://polyhaven.com/a/asphalt_02), [`concrete_wall_008`](https://polyhaven.com/a/concrete_wall_008), [`corrugated_iron`](https://polyhaven.com/a/corrugated_iron), [`aerial_grass_rock`](https://polyhaven.com/a/aerial_grass_rock) | **CC0 1.0** (pages checked 1 January 2027) | Imported as textures. | Ambient occlusion for road, concrete, steel and grass. | **Adopted** |
| **Pixel Streaming Infrastructure** | [`EpicGames/PixelStreamingInfrastructure`](https://github.com/EpicGames/PixelStreamingInfrastructure) | **MIT** | Official Epic signalling server & web frontend for UE 5.x (including UE 5.9 Pixel Streaming / PixelStreaming2). | Actively maintained by Epic Games. | **Adopt** as primary browser delivery stack. |

## Built-In Unreal Engine 5.9 Subsystems (UE EULA)

Standard Epic Games Unreal Engine EULA (5% royalty on gross game revenue above USD 1M lifetime; confirm latest terms before commercial release):

- **Chaos Vehicles** & **Chaos Modular Vehicles** (cluster unions, skeletal/modular assembly, two-way ground interaction)
- **Chaos Destruction** (Geometry Collections for glass shatter, breakable barriers, rigid debris)
- **Mass Entity** / **Mass Gameplay** (high-density background traffic promoted to Chaos physics on proximity/impact)
- **Niagara** (sparks, dust, broken glass bursts, smoke plumes, persistent debris pooling)
- **Lumen** & **Nanite** (desktop / Pixel Streaming high-fidelity lighting & geometry)
- **MetaSounds** (procedural engine/tyre/impact/glass audio)
- **Unreal Replay System** (`DemoNetDriver` recording, scrubbing, slow motion, alternate cameras)
- **Enhanced Input** (keyboard, mouse, controller bindings)
- **PixelStreaming2** (enabled in `.uproject` for WebRTC streaming from an RTX host)

## Optional External Host & Networking Integrations (NOT Bundled)

| Component | Source | Licence | Engine / Hardware Compatibility | Maintenance / Fit | Verdict |
|---|---|---|---|---|---|
| **NVIDIA DLSS 5 / Streamline UE 5.9 Plugin** | [NVIDIA Developer Portal](https://developer.nvidia.com/) (manual sign-in required) | **Proprietary NVIDIA SDK EULA** — gated behind NVIDIA Developer Portal login + EULA acceptance. **NOT bundled** in this repository or packaged zips. | Requires UE 5.9-compatible DLSS 5 / Streamline release and **NVIDIA RTX 50-series (Blackwell)** GPU for full 3D-Guided Neural Rendering / Multi Frame Generation. | Official NVIDIA plugin pack; must be kept optional (`IConsoleManager` runtime lookup / `F8` toggle) so Hector's ARM64 laptop builds cleanly without it. | **Optional external integration** — handed off via [`tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md`](../tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md) for Hector's brother's RTX 50-series rig. |
| **Tailscale** | [`tailscale.com`](https://tailscale.com/) | **Free personal tier** (external networking tool; **NOT bundled** or linked into the game build). | Cross-platform (Windows x64 & ARM64). | Zero-config private mesh VPN removing router port-forwarding for Pixel Streaming between brother's RTX host and Hector's Snapdragon laptop. | **Optional (£0 personal use)** — see [`tools/pixel-streaming/PIXEL-STREAMING-GUIDE.md`](../tools/pixel-streaming/PIXEL-STREAMING-GUIDE.md). |
| **Procedural Crash Audio & VFX (`ADR-015`)** | [`tools/assets/generate_crash_audio.py`](../tools/assets/generate_crash_audio.py) & [`build_crash_assets.py`](../tools/assets/build_crash_assets.py) | **First-party original (MIT / zero external samples)** | Engine-agnostic 44.1 kHz mono WAVs imported to UE 5.9 `USoundWave` + standard-node UE materials (`SM5`/`SM6`/`WebGPU` safe). | Clean-room DSP synthesis of light/medium/heavy metal impacts, glass shatter, tyre screech, metal scrape, engine loop, shockwave boom, tyre blowout, and fire loop (`ADR-016`); zero copyrighted game rips. | **Adopted (built-in)** — cooked under `/Game/Audio` & `/Game/Materials` (10 WAVs, 16 materials). |
| **Crash recordings** | Freesound: [Car Crash](https://freesound.org/s/237375/) by squareal; [Car Crash (with Glass)](https://freesound.org/s/592388/) by magnuswaker; [Metal Scrape](https://freesound.org/s/530075/) by magnuswaker; [Dropping sheet metal](https://freesound.org/s/587442/) by SamsterBirdies; [Scrap metal dropping / crashing](https://freesound.org/s/587443/) by SamsterBirdies; [Impact on a window](https://freesound.org/s/169601/) by felix.blume; [Glass Break](https://freesound.org/s/221528/) by unfa; [smashing glass](https://freesound.org/s/440773/) by mgamabile; [Scraping Plastic-Metal Chair over Concrete](https://freesound.org/s/104348/) by RutgerMuller; [Metal scrape 1](https://freesound.org/s/422431/) by BehanSean; [metal scrape 2](https://freesound.org/s/422437/) by BehanSean; [Nissan Maxima handbrake turn](https://freesound.org/s/71741/) by audible-edge; [Volvo 740 GLE handbrake turn](https://freesound.org/s/76806/) by audible-edge; [Chevrolet Caprice](https://freesound.org/s/391671/) by romanholtwick; [PRESSURE COOKER](https://freesound.org/s/462922/) by SamuelGremaud; [Radiator - Steam](https://freesound.org/s/413475/) by flood-mix | **CC0 1.0** on each sound's page | Taken from the site's compressed preview files, stored as 48 kHz FLAC. | Cut, layered and tuned by [`make_sounds.py`](../tools/assets/crash_fx/make_sounds.py) from [`recipes.json`](../tools/assets/crash_fx/recipes.json). Two more recordings, 505321 and 651534, are kept with the sources but not used. | **Adopted** — credited in the game although CC0 does not require it. |
| **Synthesised hot metal and stuck horn** | [`make_sounds.py`](../tools/assets/crash_fx/make_sounds.py) (`hotmetal`, `horn`) | **First-party original (MIT / zero external samples)** | Seeded synthesis, 48 kHz mono WAVs. | `HotMetal` and `HornStuck` in [`recipes.json`](../tools/assets/crash_fx/recipes.json), where recordings can replace them. | **Adopted** |
| **Smoke and fire flipbooks** | [Unity Labs Paris, free VFX image sequences](https://unity.com/blog/engine-platform/free-vfx-image-sequences-flipbooks) | **CC0** | PNG sheets, imported by [`import_crash_fx.py`](../tools/assets/crash_fx/import_crash_fx.py). | The game uses WispySmoke01 (smoke), Flame02 (fire) and Explosion00 (explosions). The other sheets, FireBall01 among them, are kept with the sources. | **Adopted** — credited in the game. |

## Paid Fab Alternatives (Evaluated — NOT Purchased)

Purchasing any paid plugin requires **explicit approval from Hector** before checkout.

| Plugin | Capabilities | Why Consider | Recommendation |
|---|---|---|---|
| **Crushform** (Fab) | Lattice-based vehicle deformation using Delta-V, WPO dents, paint scraping, detachable doors/hoods, glass shatter, multiplayer replication | Closest off-the-shelf match to our target feature set; potentially saves weeks of technical-art/shader polish. | **Defer purchase.** Benchmark our MIT/custom `VDSDeformation` + `RMC` core inside UE 5.9 first. Re-evaluate only if shader/art fidelity lags behind schedule. |
| **ADADS** (Advanced Damage & Deformation System, Fab) | Velocity-based real-time dents and "jelly" deformation for static/skeletal meshes | Broad prop/vehicle coverage. | **Skip for now** — less specialised for automotive crumple zones & detachable cluster panels. |
| **Car Deformation & Damage Plugin** (by `janidem2`, Fab) | Constraint-based mesh deformers + collision mesh updates | Offers physical collider updates alongside visual dents. | **Skip for now** — evaluate alongside Crushform only after UE 5.9 x64 vertical slice. |

## Clean-Room & Legal Hygiene Rules

1. Never copy source code, shaders, or data tables from `RigsOfRods/rigs-of-rods` (GPL-3.0).
2. Never redistribute raw Fab / City Sample assets outside a packaged Unreal Engine build.
3. Keep `docs/dependencies-and-licenses.md` updated whenever any plugin, pack, or audio asset is added.
4. No paid purchases without Hector's explicit sign-off.

## Fab Packs in Use Locally (31 Dec 2026, `ADR-017`)

City Sample Vehicles, City Sample Buildings, City Sample Crowd, Anim Starter Pack and Substrate Materials are in the local project. They are Git-ignored and must never be pushed as raw assets. They may ship only inside a packaged Unreal build.
