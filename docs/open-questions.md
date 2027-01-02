# Open Questions & Next Moves

## Active Decisions & Cloud Operations (31 Dec 2026)

- **`dlss-suv-test-5` on an RTX card:** are all cars drawn and painted, what is the frame rate driving and in a crash, and what does the speed test report?
- **Photo sky in a packaged build:** it must be checked before release. When the sky's shader text is changed at all, the photo sky is not drawn if the game runs from the project, even after more than a minute and two switches of `vds.HDRISky`. The cause is unknown. The shader in `build_look_assets.py` works on the laptop.
- **Visual C++ installer:** may it be shipped under Microsoft's licence? Until then the launchers link to it (`tools/dlss/LICENSING.md`). Their check has not been tried in a package on a PC without it.
- **Pause at impact:** single frames of 129 to 393 ms on the laptop in build 4. The cause is not known yet.
- **Graphics driver hang:** in DX11 with high graphics settings, or none saved, the laptop's driver can hang as the game starts. Build 2 does it too. Is it only this laptop?
- **Far carriageway traffic:** can it be made cheap enough to switch on again? At least five `HeroSUV` materials are not marked for instanced meshes.
- **Still seen in build 4:** the destructible SUV breaks up too easily, and its side airbags block part of the driver's view. The front ones now deflate.
- **New in build 4:** coolant patches look pale from far off, and at midnight the road between lamps is almost black.
- **M1 road, after its second run:** the shaded side of the concrete barrier is still almost black and blue (sRGB about 26, 38, 52), probably from the light, as the same concrete is grey in the sun. Plants still look sparse, even at the highest Foliage setting. The cracks show, but each looks more like a dark smudge with a tail than a crack. From above, faint stripes still repeat across the grass. The older city road's grass is still mustard yellow.
- **M1 road, a pale patch:** seen on the hard shoulder in the first run at X 20000, Y -650, Z 120. The same view in the second run, at Medium Effects, doesn't show it. The cause was never found.
- **Two-car SUV test:** it has failed since plugin 31b, and still does in 31i.
- **TSR without DLSS:** should the game switch to TAA by itself at low anti-aliasing quality? It is the default, and very slow on built-in graphics. With the optimisation work.
- **Crash tests without nitro:** `dlss-suv-test-1` has no switch for it and does not log impact speed. Unfinished destructible SUV work adds both (`-VDSNoNitro` and `vds.CrashLog 1`), and `Test-Build.ps1` uses them when a build has them.

1. **Play the GTA 6 / RAGE 9 Crash Pack right now (`ADR-016`):** Double-click `Play-Pileup-Lab-Standalone.bat` (`-dx11`, `1280×720`, **sound ON!**) and test tyre blowouts to sparking rims, oil/coolant puddles causing spin-outs, engine-bay fire, flickering headlights, swinging front doors, glossy debris, and 10 procedural crash sounds. Say yes if you want us to re-bake the live CloudFront Wasm build (`https://d1vqyslcwi8mm5.cloudfront.net/`) once you approve the feel.
2. **City Sample assets (resolved 31 Dec 2026, `ADR-017`):** added and wired. **Still open:** the wreckage screenshot and final damage summary were not reached in the last showcase run; true DX12 max graphics is untested (needs AirGPU or the RTX 50-series PC); the zip is now 3.8 GB, so choose how to send it.
3. **Playtest live browser build (currently pre-overhaul visuals):** `https://d1vqyslcwi8mm5.cloudfront.net/` (`E38R4EQ6C3T51C`, S3 `pileup-lab-web-821421640982` `eu-west-2`, Brotli `64.73 MB` wire size, `COOP`/`COEP`/`CORP` verified `200 OK`). Note: Chrome/Edge blocklists WebGPU on Qualcomm Adreno X1-45 by default (`chrome://flags/#enable-unsafe-webgpu` & `#ignore-gpu-blocklist`).
4. **AWS London GPU Quota Approvals (`CASE_OPENED` in `eu-west-2`):** Reply to AWS Support emails for Case **`179868143800636`** (`L-3819A6DF`, Spot G/VT `0`→`8` vCPUs) and Case **`179868143900226`** (`L-DB2E81BA`, On-Demand G/VT `0`→`8` vCPUs) if they asked anything.

## Resolved / Ready to Playtest & Share

1. **Staging → Driving, Bigger Crashes & Peak UE 5.9 + 8K VT rebuild (Resolved 31 Dec 2026):** `VehicleDestructionSandboxEditor` compiled (25/25, `ExitCode=0`), `BuildCookRun` succeeded (`ExitCode=0`, `4m2s`), native + Wasm SIMD128 suites both passed `18/18`, and `dist\Pileup-Lab-Win64.zip` is rebuilt and verified (**`538.8 MB`**, **`56` files**).
2. **Download real 8K CC0 Poly Haven textures?** Ask Hector whether to run `tools\assets\fetch_polyhaven_8k.ps1 -Resolution 8k` now (or `-Resolution 4k` to save disk/VRAM on the laptop).
3. **Confirm ARM64 `-dx11` behaviour with updated launchers:** Verify `Play-Pileup-Lab-Standalone.bat` (`-dx11`, `1280×720`, `r.MegaLights.Enable 0`, `r.VolumetricCloud 0`, `r.VolumetricFog 0`, `r.Streaming.PoolSize 512`) runs smoothly on Snapdragon X.
4. **Send rebuilt brother zip:** Transfer **`dist\Pileup-Lab-Win64.zip`** (`538.8 MB`) to Hector's brother's **Windows x64 + NVIDIA RTX 50-series (Blackwell) + 32 GB RAM** PC to test `Play-Pileup-Lab-MAX-RTX.bat` (MegaLights, Lumen HWRT Hit Lighting, Volumetric Clouds/Fog, 8K VT LODs, Staging → Driving), optional Tailscale Pixel Streaming, and optional `AGENT-DLSS5-HANDOFF.md` DLSS 5 integration.
5. **Playtest feedback:** Check steering sensitivity, Nitro Ram punch-through feel, Hazard Drum Cluster shockwave radius, and Launch Ramp angle.

## Next Polish Steps (Milestone 2)

- Add free **City Sample Vehicles** from Fab + **Poly Haven** CC0 asphalt/concrete PBR textures and HDRIs to replace Milestone 1's procedural vertex-coloured meshes (will also showcase MAX RTX Lumen HWRT and optional DLSS 5 far better than flat vertex colours).
- Source free/CC0 **bus** and **lorry** meshes.
- Add **MetaSounds** procedural engine, tyre-screech, crunch, and glass-shatter audio + **Niagara** sparks/dust/smoke bursts.
- Add highway layout presets beyond `Straightaway` (`CurvedInterchange`, `TunnelExit`, `TollPlazaMerge`).
- When ready for £0 public static browser publishing: link `hectorfitch-coder` to Epic Games (2 mins) and run `tools/wasm-build/BORROWED-PC-CHECKLIST.md` **once** on Hector's brother's x64 PC for Cloudflare Pages hosting (`ADR-006` / `ADR-008`).

## Open After the Speed Fixes (31 Dec 2026)

- Is the game smooth on the RTX 50-series PC? Only that PC can show it.
- Does NVIDIA's 8.9.1 beta plugin build and run on UE 5.9.0? DLSS 5 Neural Rendering has no public release, and the community plugins do not support packaged games.

- **Cloud streaming test (31 December 2026).** The owner agreed to a short Amazon GameLift Streams test in London of the normal
  build, after `test-3` is published: `gen6n_ultra_win2022`, minimum capacity 0, maximum 1, at most one hour (about $2), then
  delete it all. Open: does an Unreal 5.9 build run there, when AWS lists support up to 5.6? No DLSS in a streamed build.
  AirGPU and an AWS build machine were looked at and not chosen: DLSS is built on the laptop after `test-3`.

- **Destructible SUV:** should its model files (about 150 MB) and plugin source be put in the public repository? Kept out for now.
- **Test build 3 on an RTX card:** frame rate, which graphics card, and any faults. Waiting for feedback from the owner's brother.
- **A cloud Windows PC with a GPU:** EC2 GPU limits are 0. Amazon WorkSpaces allows one `Graphics.g6.2xlarge` (L4, 8 vCPUs, 32 GB) in
  London now: $25 a month plus $2.93 an hour with AutoStop (31 December 2026, before tax). It needs a directory first. Not created.
- **DLSS test (decided 31 December 2026):** the owner's brother tests a private copy on his RTX PC. Nothing is to be created on AWS, so
  the WorkSpaces PC is not set up and the GameLift Streams test above is on hold until the owner asks for it again.
- **Destructible SUV on an RTX card:** frame rate in a crash, and whether its break-up is too heavy. Not tested there.
- **Is the destructible SUV's break-up realistic?** The crash test holds nitro throughout, and the ram shove in `TryNitroRam` can add speed to what it hits. The laptop runs at 4-5 fps, while the crush solver handles at most 0.05 s a frame. Repeat it on an RTX card without nitro, and log impact speed, crush depth and each part as it comes off.
