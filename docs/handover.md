# Handover Note — Pileup Lab

**Last updated:** 1 January 2027 (`dlss-suv-test-5`)  
**Local repo:** `c:\Users\hecto\code\vehicle-destruction-sandbox` (branch: `main`)  
**GitHub remote:** `https://github.com/hectorfitch-coder/GameDev` (public)  
**Engine:** Unreal Engine `5.9.0` (`++UE5+Release-5.9`, CL `61469031`)

## Where Things Stand

- **The M1 road runs:** merged into `claude/project-thread-d4d1ax` with the menus, traffic, gore and art style; first built in `C:\Users\hecto\code\vds-uk` (`claude/project-thread-pbo5zl`). See [uk-motorway.md](uk-motorway.md). The imported files, `Content\UKMotorway`, are in that folder only, so copy them into each folder that is built; the sources are in `C:\Users\hecto\code\uk-sources`. Second run done on 2 January 2027. Next: the faults in [open-questions.md](open-questions.md), then a packaged build.
- **Quality levels in uncooked tests:** the game ignores the project's own `GameUserSettings.ini` and reads one shared by every uncooked project, `%LOCALAPPDATA%\UnrealEngine\5.9\Saved\Config\WindowsEditor\GameUserSettings.ini`, and may save to it. Pass `-GameUserSettingsINI=<your own copy>`, and check the `Quality@` lines in the log.
- **Graphics effects, ready to package:** branch `claude/project-thread-jynaxw`, code tested at `145b888` in `C:\Users\hecto\code\vds-look`. Check the photo sky in the package before release. Use the `Content/SUV` files from `vds-dlss`: the interior files in `vds-look` are older. Do not commit the Android file server section in that folder's `DefaultEngine.ini`; it holds a security token.
- **Latest build:** [`dlss-suv-test-5`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-5), from branch `combo/build4` at `5b1ccc0`, packaged in `dist\Win64-DLSS-build4i-20270101`. Not tried on an RTX card. `dist\Win64-DLSS-build4a-20270101` is the same build with the older SUV plugin. It was packaged with the re-imported `Content/HeroSUV` files, which are still uncommitted in `vds-dlss`.
- **Next package:** `claude/project-thread-d4d1ax` holds `claude/project-thread-bdg3ae` (`199d281`), not compiled or packaged yet. It adds the players' terms, a start-up picture and corrected credits, and its launchers say what to install when Visual C++ 14.50.35719 or later is missing.
- **SUV files in `vds-dlss` are now 31i.** The plugin from test 4 and the link to `vds-suv` are kept in `dist\suv-swap-31i-20270101`. `VDSSoftBody.cpp` at `5b1ccc0` needs 31i: to go back to the older plugin, go back to `da3c28b` as well.
- **Do not use** `dist\FAULTY-do-not-use-Win64-DLSS-build3c-20270101`: its SUV shows no damage.
- **Before DX11 tests on this laptop,** put a low `GameUserSettings.ini` in the package's `Saved\Config\Windows`, or the graphics driver can hang. Compare builds by running them in turn, because the laptop's own speed drifts by about 10%.
- **Adding the next improvement:** merge one branch, package with `Build-DLSS.ps1`, then run these from `tools/build-check`: `Test-Build.ps1` with `-Baseline dist\checks\20270101-023443-build2\results.json`, `Test-Extras.ps1`, `Test-Scene.ps1` and `Test-Launchers.ps1`. They need the PC to themselves, about 22 minutes in all. Next: the pause at impact and how easily the SUV breaks up. Keep the DLSS launcher at view distance 1.
- **On this laptop** `Test-Launchers.ps1` reports the DX12 starts as failed, because DX12 logs pipeline errors here in every build. Compare them with the last build's.

- **Combined DLSS and destructible SUV build (31 December 2026):** built from `bbfab7d`, crash-tested and split into release parts in `dist\release-dlss-suv`. Published as [`dlss-suv-test-1`](https://github.com/hectorfitch-coder/GameDev/releases/tag/dlss-suv-test-1). DLSS and frame generation have been seen working on an RTX 5070 Ti in the previous DLSS build. This combined build has not been tried on an RTX card yet. The local `dlss-test-1` package is now `dist\Win64-DLSS-test-1-20261231`.

- **`test-3` is published** (31 December 2026) and the owner's brother is testing it on his RTX PC.
- **Agreed next (owner, 31 December 2026):** finish the DLSS version, then the destructible SUV, then loop improvements without being
  asked: pick the most useful item, build, run the crash tests, push, repeat. His brother's feedback goes first when it arrives.
  Candidates: lag (convoy spawn hitch, 70,000-triangle CPU-deformed glass on the refuse lorry, lighter SUV versions), part cut lines on
  City Sample models, slip-road start, menu settings and controller checks. No AWS spending, and no DLSS release before its RTX test.

- **Current state:** `main` is the code of release `test-3`, packaged in `dist\Win64-parts`. Items below this list are older history.
- **Git worktrees** beside the repo: `vds-dlss` (`feature/dlss`) and `vds-suv` (`feature/destructible-suv`). Their Fab content folders are
  junctions to this repo's `Content`: remove the junctions before deleting a worktree, or the originals could go with it.
- **DLSS:** `tools/dlss/Setup-DLSS.ps1`, then `Build-DLSS.ps1`, in `vds-dlss`. Needs an RTX test before publishing.
- **Destructible SUV:** package copied to `C:/Users/hecto/code/vds-suv-package`. Read its `HANDOVER_PILEUP_LAB.md`.
- **Unreal builds:** one at a time on this laptop. Editor and cook runs add a token to `DefaultEngine.ini`; restore that file before committing.

- **IN PROGRESS (`ADR-018`, `ADR-019`):** Hector's own SUV and a round of speed fixes are on `main`. The packaged build with both is being made in `dist\Win64-new`. Still to check: how the SUV looks and crashes, that sleeping wrecks react when hit, and speed before and after.
- **Why a clone looks worse:** GitHub has no Fab files (licence), so it shows simple fallback cars and no city. The full game is the packaged build, to be shared as a GitHub release in parts under 2 GB (`dist\release`, not published yet).
- **DLSS:** NVIDIA's 8.9.1 beta plugin for UE 5.9 Preview 2 is downloaded, not installed. It must be rebuilt for 5.9.0 and stay out of Git.

- **Latest (`ADR-017`):** City Sample cars, buildings and pedestrians, plus seated drivers, are in. They need the local Fab packs, which are not in Git. Older zip sizes and "add City Sample" steps below are out of date.
- **Not checked yet:** the wreckage screenshot, and DX12 max graphics (`Play-Pileup-Lab-MaxGraphics.bat`) on an RTX machine.

- **Play right now:** Double-click `Play-Pileup-Lab-Standalone.bat` (`-dx11`, `1280×720`, **sound ON!**).
- **GTA 6 / RAGE 9 Pack (`ADR-016`):** Tyre blowouts down to sparking bare alloy rims (`SFX_Tyre_Blowout`), spreading reflective oil/coolant puddles with real `60%` hydroplaning grip loss (`M_VDS_FluidPuddle`), engine-bay fire (`M_VDS_Fire`, `SFX_Fire_Loop`), independent flickering/dead headlights, hinged swinging front doors, glossy light-catching debris (`M_VDS_CrackedGlass`, `M_VDS_Alloy`), HUD alerts (`ON FIRE!`, `TYRE BLOWN`, `OIL LEAK`).
- **City Sample Vehicles Auto-Wire Bridge READY:** Once Hector adds free **City Sample Vehicles** (`https://www.fab.com/listings/2909157b-ddfa-4cef-a925-69dc2467021f`) in Epic Games Launcher → **Add to Project (`VehicleDestructionSandbox`)**, run `Wire-City-Sample-Vehicles.bat` to auto-extract CPU-accessible meshes into Git-ignored `/Game/VDSVehicles/SM_VDS_<Category>`. `AVDSDestructibleVehicle::TryBuildBodyFromStaticMesh` auto-mounts and deforms them seamlessly.
- **All 5 UE 5.9.0 modules compile cleanly (`Result: Succeeded`):** `VDSCore`, `VDSDeformation`, `VDSVehicles`, `VDSScenarioEditor`, `VDSReplay`.
- **Win64 packaging status (COMPLETE, 31 Dec 2026, `ADR-016`):** `VehicleDestructionSandboxEditor` compiled cleanly (`17/17`, `97.17 s`), `BuildCookRun Win64 Development` succeeded (`ExitCode=0`, `2m 35s`, `597` packages, 16 `M_VDS_*` materials in `SM5`+`SM6`, 10 `SFX_*` WAVs). Rebuilt brother zip **`dist\Pileup-Lab-Win64.zip`** verified (**`572.7 MB`**, **`60` files**).
- **Standalone test suites passing:** MSVC ARM64 (`21/21`, `0.011 ms/frame` @ 100) & Emscripten `6.0.10` SIMD128 (`21/21`, `0.023 ms/frame` @ 100).

## First Action Next Session

1. **Play live in Chrome/Edge:** **`https://d1vqyslcwi8mm5.cloudfront.net/`** (UE 5.9.0 Shipping Wasm/WebGPU, Brotli `64.73 MB` wire size, `COOP`/`COEP`/`CORP` verified `200 OK`). Redeploy updates with `tools/wasm-build/deploy_cloudfront.ps1`.
2. Monitor AWS London GPU quota cases (`179868143800636` for `L-3819A6DF` Spot & `179868143900226` for `L-DB2E81BA` On-Demand; both `CASE_OPENED`).
3. Smoke-test `Play-Pileup-Lab-Standalone.bat` locally on Hector's Snapdragon X (`-dx11`, `1280×720`) and collect Staging → Driving playtest notes.
4. Send rebuilt **`dist\Pileup-Lab-Win64.zip`** (`538.8 MB`, `56` files) to Hector's brother's RTX 50-series rig if desired (`Play-Pileup-Lab-MAX-RTX.bat`, optional free Tailscale Pixel Streaming, optional `AGENT-DLSS5-HANDOFF.md`).
5. Run `tools/assets/fetch_polyhaven_8k.ps1 -Resolution 8k` (or `4k`) and import CC0 PBR maps as 8K Virtual Textures per `docs/peak-graphics-8k-guide.md`, plus free Fab **`City Sample Vehicles`**.
4. Once Milestone 1/2 is tuned, run `tools/wasm-build/build_ue59_wasm.ps1` **once** on Hector's brother's x64 PC for £0 Cloudflare Pages browser hosting (`ADR-008`).
