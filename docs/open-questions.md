# Open Questions & Next Moves

## Active Cloud Operations (31 Dec 2026)

1. **AWS Spot UE 5.9 Wasm Build (`RunId: 20261231-052432`, `i-041aeeadc137975f5`, `eu-west-2b`, `280 GB gp3`):** **Final Run 5 running with `-package` flag!** Run 4 (`20261231-035302`) passed build (`848/848` `wasm32` lowered Memory64), cook (`522` packages, WebGPU shaders), pak (`8.35 MB` + `25.53 MB` IoStore), and stage — missing only `-package` for `-archive`. Monitor via `tools/wasm-build/aws_spot_ue59_wasm.ps1 -CheckStatus -RunId 20261231-052432` (45-min check scheduled). Once `RESULT=SUCCESS`, download `Pileup-Lab-Wasm.zip` via `-Download` and deploy to **Itch.io** or **AWS S3 + CloudFront**.
2. **AWS GPU Quota Approvals (`CASE_OPENED` in `eu-west-2`):** Wait for `L-3819A6DF` (`347c72c234b0479b974257272e98fab979Hy1mKe`) and `L-DB2E81BA` (`5661e905b96b44ca8550274e3e3c447dvXAIz0mp`) to approve `0` → `8` vCPUs. Once approved, decide whether to spin up `g5.xlarge` (A10G, `$0.31/hr` Win Spot) or **`g7e.2xlarge` (RTX PRO 6000 Blackwell 96 GB, `$1.44/hr` Win Spot)** for cloud Pixel Streaming / DLSS 5.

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
