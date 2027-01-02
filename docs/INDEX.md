# Vehicle Destruction Sandbox — Documentation Index

**Target engine:** Unreal Engine 5.9 (locked; no engine substitution).  
**Last updated:** 1 January 2027 (`dlss-suv-test-5`; before it test build 3, `ADR-020` to `ADR-025`). Newest first; older entries below are history.

## Status Snapshot

- **Playable build:** GitHub release `test-3` (real broken parts, less bounce, ragdolls and injuries, traffic variety, pause menu). Not measured on an RTX card.
- **Not yet in a build:** twelve graphics effects with quality levels (`claude/project-thread-jynaxw`), tested on the laptop with test 5 merged in. Next: package it and check the photo sky.
- **Latest DLSS build:** [`dlss-suv-test-5`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-5): orange fire, scorch marks, medals in the menu and front airbags that deflate. Crashes on the laptop take about 6 to 28% less time per frame than in test 4. On an RTX PC it first needed a newer Visual C++ Redistributable, which the next package's launchers will check for. Next: the pause at impact and how easily the SUV breaks up.
- **Before that:** [`dlss-suv-test-4`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-4): new crash sounds and effects, endless Rush Hour traffic and a marked vehicle in Pile-Up, at about the speed of test 3. Not tried on an RTX card.
- **Earlier still:** [`dlss-suv-test-3`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-3): 16 to 24% faster in crashes on the laptop than test 2, trees, real flames, saved scenes and a speed test. Not tried on an RTX card.
- **Earlier:** the combined DLSS and destructible SUV build (`feature/dlss`) is published as [`dlss-suv-test-1`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-1). DLSS and frame generation have been seen working on an RTX 5070 Ti in the previous DLSS build. This combined build has not been tried on an RTX card yet.
- **Next:** feedback from the RTX PC, the DLSS test there, then the short cloud streaming test.

- **Own SUV and Speed Fixes (31 Dec 2026 — `ADR-018`, `ADR-019`):** on `main`; packaged build, speed test and visual check still to do.
- **City Sample World (31 Dec 2026 — `ADR-017`):** 5 wired vehicle types, 40 buildings, 29 pedestrians, seated drivers and a `-VDSAutoShowcase` screenshot run. Fab assets are local only. The size and package figures further down are from before this change.

- **UE 5.9.0 Editor / Compile (Local ARM64):** Compiles all 5 C++ modules cleanly (`Result: Succeeded`, CL `61469031`) and runs locally via `-dx11` on `Snapdragon X` (`Adreno X1-45`, `128 MB` dedicated VRAM, `15.6 GB` RAM). Launcher builds omit Wasm runtime libraries (`ADR-008`).
- **GTA 6 / RAGE 9 Crash Pack + City Sample Auto-Wire Bridge (31 Dec 2026 — `ADR-016`):** Tyre blowouts strip rubber section 0 down to sparking bare alloy rims (`SFX_Tyre_Blowout`), spreading reflective oil/coolant puddles (`M_VDS_FluidPuddle`) cause real `60%` hydroplaning grip loss, catastrophic front wrecks ignite additive engine-bay fires (`M_VDS_Fire`, `SFX_Fire_Loop`), independent left/right headlights flicker and short-circuit on impact, hinged front doors swing on yaw velocity, glass/wheel debris uses glossy PBR overrides, and `Wire-City-Sample-Vehicles.bat` + `TryBuildBodyFromStaticMesh` auto-mounts Epic's free Fab City Sample Vehicles once added in Epic Games Launcher.
- **Real-Crash Engineering Overhaul (31 Dec 2026 — `ADR-015`):** Clean-room MIT C++ implementations of core crash techniques from **BeamNG.drive**, **Wreckfest**, **Burnout Paradise**, and **GTA 6**: `7×4×11` deformation lattice with hood/boot **V-buckling**, **roof-crush compliance**, **bare-metal paint scraping**, **hinged flopping bonnet & sagging bumpers**, wheel-arch cutouts & radiator grille, corner **camber/toe/wobble/wheel-lock** + steering pull, Pacejka-style tyre slip + **500 skid segments**, **220 bouncing sparks**, **150 smoke/steam puffs**, `M_VDS_CrackedGlass` swap + 14 glass shards, **12 breakable lamp-posts**, **10 original procedural WAVs**, **engine stall**, **collider shrink**, camera shake/FOV punch, and toggleable **Auto Impact Slow-Mo (`[K]`)**.
- **Visual Overhaul (31 Dec 2026 — 16 real PBR/VFX materials + multi-section deformation):** Replaced `/Engine/BasicShapes/BasicShapeMaterial` flat beige/white look with **16 compiled UE 5.9 `.uasset` materials** under `/Game/Materials/` backed by **4K CC0 Poly Haven textures** (`asphalt_02`, `concrete_wall_008`, `corrugated_iron`, `aerial_grass_rock`). Added multi-section `UVDSDeformationComponent::BindAllDeformableProceduralMeshSections`, removed `Template_Default` checkerboard `Floor`/`SkySphere`, split highway (6 sections), vehicles (4 body + 2 wheel sections), props & debris, balanced exposure/daytime headlights, and fixed the `1280×720` HUD top-bar overlap.
- **UE 5.9 C++ Project Scaffold:** Milestone 1 gameplay complete (`VDSGameMode`, `UVDSScoringSubsystem`, `UVDSDeformationComponent` + built-in `ProceduralMeshComponent`, `AVDSDestructibleVehicle`, `AVDSDebrisPiece`, `AVDSHighwayArena`, `AVDSSandboxHUD`, `AVDSSandboxPlayerController`, `UVDSScenarioSubsystem`, `UVDSReplaySubsystem`).
- **Post-Download Checker:** `tools/wasm-build/test_local_ue59.ps1` ready (`-CheckOnly`, `-PackageWasm`, `-LaunchEditor`).
- **MILESTONE 1 PLAYABLE ("Pileup Lab", 30 Dec 2026):** Double-click [`Play-Pileup-Lab.bat`](../Play-Pileup-Lab.bat) and press **Play (`Alt+P`)** for the procedural 600 m 4-lane highway, 5 deformable vehicle categories, AI pile-up traffic, Scenario Editor, spectator cam, weather/slow-mo, fictional property-damage HUD, JSON save/load, and Replay.
- **MAX RTX Defaults + Dual-Mode Win64 Package (`ADR-010`):**
  - `Config/DefaultEngine.ini` upgraded to **MAX UE 5.9 RTX graphics** (`DX12 SM6`, Lumen GI & Reflections Hardware Ray Tracing, Nanite, Virtual Shadow Maps, Cinematic TSR `r.AntiAliasingMethod=4`), keeping `PCD3D_SM5` for Hector's Snapdragon X `-dx11` fallback.
  - `PixelStreaming2` enabled in `VehicleDestructionSandbox.uproject`; `dist/` added to `.gitignore`.
  - Root [`Play-Pileup-Lab-Standalone.bat`](../Play-Pileup-Lab-Standalone.bat) ready for Editor-free Snapdragon X play (`-dx11`, `1280×720`, low scalability).
  - **`tools/pixel-streaming/` kit ready** for Hector's brother's confirmed **Windows x64 + NVIDIA RTX 50-series (Blackwell) + 32 GB RAM** PC (`Play-Pileup-Lab-MAX-RTX.bat`, `Start-Pixel-Streaming-Host.bat`, `PIXEL-STREAMING-GUIDE.md`, `README-FOR-BROTHER.txt`, `AGENT-DLSS5-HANDOFF.md`).
  - **Win64 Packaging Status:** **COMPLETE (`BUILD SUCCESSFUL`, `ExitCode=0`, 31 Dec 2026, GTA 6 Pack `ADR-016`).** `VehicleDestructionSandboxEditor` compiled cleanly (`17/17`, `97.17 s`) and `BuildCookRun` succeeded in `2m 35s` (`597` cooked packages, all 16 `M_VDS_*` materials in `PCD3D_SM5` + `PCD3D_SM6`, all 10 `SFX_*` WAVs); brother distribution zip rebuilt and verified at **`dist\Pileup-Lab-Win64.zip`** (**`572.7 MB`**, **`60` files**, includes all 4 helper scripts/guides at root).
- **LIVE IN BROWSER (£0/mo always-free tier, `ADR-012`, `ADR-013`):** **[`https://d1vqyslcwi8mm5.cloudfront.net/`](https://d1vqyslcwi8mm5.cloudfront.net/)** — UE 5.9.0 Shipping WebAssembly + WebGPU served from private S3 `pileup-lab-web-821421640982` (`eu-west-2` London) + CloudFront (`E38R4EQ6C3T51C`, Brotli pre-compressed `64.73 MB` wire size, `.wasm` = `26.47 MB`, `COOP`/`COEP`/`CORP` verified `200 OK`). Redeploy anytime via `tools/wasm-build/deploy_cloudfront.ps1`.
- **AWS Virtual GPU Quotas (`eu-west-2`, `PENDING`):** `L-3819A6DF` (Spot G/VT `0`→`8` vCPUs, ID `347c72c234b0479b974257272e98fab979Hy1mKe`) & `L-DB2E81BA` (On-Demand G/VT `0`→`8` vCPUs, ID `5661e905b96b44ca8550274e3e3c447dvXAIz0mp`) — unlocks `g5.xlarge` (`$0.31/hr`), `g6.xlarge`, and **`g7e.2xlarge` (RTX PRO 6000 Blackwell 96 GB GDDR7, `$1.44/hr` Windows Spot)**.
- **Peak UE 5.9 + 8K Texture Pipeline (`ADR-011`):** MegaLights, Lumen HWRT Hit Lighting (`LightingMode=2`), deformed normal/tangent recomputation, `16×8×6` vehicles with metre-scaled world UVs, `ASkyAtmosphere` + `AVolumetricCloud` + Volumetric Fog + ACES PostProcess + gantry spotlights + headlights, and `MaxLODSize=8192` Virtual Texturing live now. See [`docs/peak-graphics-8k-guide.md`](peak-graphics-8k-guide.md) and `tools/assets/fetch_polyhaven_8k.ps1`.
- **GitHub Remote:** `https://github.com/hectorfitch-coder/GameDev` (**public**, `main`).
- **Primary Browser Target (£0 Static Hosting):** **UE 5.9 Native WebAssembly + WebGPU** (`ADR-006`, `ADR-008`). £0 static hosting with COOP/COEP `_headers`, pinned `emsdk 6.0.10`. Complemented by optional zero-cost private **Pixel Streaming** (`ADR-010`) from the RTX 50-series rig.
- **One-Time Brother Wasm Build Kit:** Ready at `tools/wasm-build/` (`build_ue59_wasm.ps1` with `-UseInstalledEngine` and `-MakeInstalledBuild`, plus `BORROWED-PC-CHECKLIST.md`).
- **Browser Readiness Probe:** COOP/COEP + Wasm SIMD128 + WebGPU probe smoke-tested (`HTTP 200`, `COOP: same-origin`, `COEP: require-corp`).

## Document Map

| File | Purpose |
|---|---|
| [`README.md`](../README.md) | Overview, repo layout, play options, quick-start commands |
| [`CHANGELOG.md`](CHANGELOG.md) | Chronological summary of changes |
| [`decisions.md`](decisions.md) | Append-only Architecture Decision Records (`ADR-001`–`ADR-025`) |
| [`open-questions.md`](open-questions.md) | Unresolved questions & sign-offs awaiting Hector |
| [`handover.md`](handover.md) | Next-session continuity handover |
| [`environment-blockers.md`](environment-blockers.md) | Exact local UE 5.9 hardware/software blockers & unblocking options |
| [`dependencies-and-licenses.md`](dependencies-and-licenses.md) | Audit of all 8 prompt components, optional DLSS 5 / Tailscale, paid Fab alternatives |
| [`architecture.md`](architecture.md) | 4-phase gameplay, hybrid destruction, 3-tier LOD, module graph |
| [`browser-feasibility.md`](browser-feasibility.md) | UE 5.9 Native WebAssembly/WebGPU (Primary) vs Pixel Streaming & COOP/COEP probe results |
| [`../tools/pixel-streaming/PIXEL-STREAMING-GUIDE.md`](../tools/pixel-streaming/PIXEL-STREAMING-GUIDE.md) | Free Tailscale + brother RTX PC streaming & managed cloud host guide |
| [`../tools/pixel-streaming/README-FOR-BROTHER.txt`](../tools/pixel-streaming/README-FOR-BROTHER.txt) | Plain-text extract-and-play guide shipped inside the brother zip |
| [`../tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md`](../tools/pixel-streaming/AGENT-DLSS5-HANDOFF.md) | Antigravity handoff for optional NVIDIA DLSS 5 on RTX 50-series (Blackwell) |
| [`../tools/wasm-build/BORROWED-PC-CHECKLIST.md`](../tools/wasm-build/BORROWED-PC-CHECKLIST.md) | "Compile Once, Create Forever" checklist for Path A (local Launcher) & Path B (brother's x64 PC) |
| [`uk-motorway.md`](uk-motorway.md) | The M1 road: what is real, where its parts are, licences |
| [`peak-graphics-8k-guide.md`](peak-graphics-8k-guide.md) | Peak UE 5.9 RTX + 8K CC0 Poly Haven Virtual Texture & DLSS 5 pipeline guide |
| [`benchmarks/initial-deformation-benchmark.md`](benchmarks/initial-deformation-benchmark.md) | Measured 10/25/50/100-vehicle native C++17 core results |

## Recommended Next Steps

1. **Play live now:** Open **[`https://d1vqyslcwi8mm5.cloudfront.net/`](https://d1vqyslcwi8mm5.cloudfront.net/)** in Chrome or Edge (WebGPU required) and send feedback on Staging → Driving, handling, crumple feel, and browser FPS!
2. Monitor AWS London GPU quota cases (`179868143800636` / `179868143900226`, `CASE_OPENED`) for optional `g7e.2xlarge` Blackwell cloud Pixel Streaming.
3. Smoke-test **[`Play-Pileup-Lab-Standalone.bat`](../Play-Pileup-Lab-Standalone.bat)** locally and send **`dist\Pileup-Lab-Win64.zip`** (`538.8 MB`) to Hector's brother if desired for MAX RTX / DLSS 5 testing.
4. Run `tools/assets/fetch_polyhaven_8k.ps1 -Resolution 8k` (or `-Resolution 4k`) when ready to import real 8K CC0 PBR asphalt/concrete/iron maps + EXR HDRI per [`peak-graphics-8k-guide.md`](peak-graphics-8k-guide.md).
