# Open Questions & Next Moves

## Resolved / Ready to Playtest & Share

1. **Win64 packaging & brother zip (Resolved 31 Dec 2026):** `BuildCookRun Win64 Development` succeeded (`ExitCode=0`, 3m0s) after removing the redundant constructor `SetMassOverrideInKg` call. `dist\Pileup-Lab-Win64.zip` is built and verified (**`538.62 MB`**, **`56` files**).
2. **Confirm ARM64 `-dx11` behaviour after MAX RTX `DefaultEngine.ini` changes:** Verify both `Play-Pileup-Lab-Standalone.bat` (`-dx11`, `1280×720`, zero Editor overhead) and `Play-Pileup-Lab.bat` (Editor with `-dx11`) start cleanly on Snapdragon X without attempting DX12 SM6 Hardware Ray Tracing.
3. **Playtest locally:** Run `Play-Pileup-Lab-Standalone.bat` or `Play-Pileup-Lab.bat` → Play (`Alt+P`), and verify driving feel, suspension stiffness, crumple depth, detached panels/wheels, AI pile-up cascade speed, and Scenario Editor placement on Snapdragon X (`-dx11`).
4. **Send brother zip:** Transfer **`dist\Pileup-Lab-Win64.zip`** (`538.62 MB`) to Hector's brother's **Windows x64 + NVIDIA RTX 50-series (Blackwell) + 32 GB RAM** PC to:
   - Smoke-test `Play-Pileup-Lab-MAX-RTX.bat` (DX12 SM6, Lumen HWRT, Nanite, VSM, Cinematic TSR).
   - Optionally install free Tailscale + Epic's MIT `PixelStreamingInfrastructure` and test 60 FPS private browser streaming via `Start-Pixel-Streaming-Host.bat`.
   - Optionally run an Antigravity agent with `AGENT-DLSS5-HANDOFF.md` to integrate **NVIDIA DLSS 5 / Streamline** (requires his NVIDIA Developer Portal login + EULA acceptance).
5. **Tell us what feels off** (e.g. steering sensitivity, vehicle speed, crumple softness, camera lag, debris count) so we tune it before swapping in realistic meshes.

## Next Polish Steps (Milestone 2)

- Add free **City Sample Vehicles** from Fab + **Poly Haven** CC0 asphalt/concrete PBR textures and HDRIs to replace Milestone 1's procedural vertex-coloured meshes (will also showcase MAX RTX Lumen HWRT and optional DLSS 5 far better than flat vertex colours).
- Source free/CC0 **bus** and **lorry** meshes.
- Add **MetaSounds** procedural engine, tyre-screech, crunch, and glass-shatter audio + **Niagara** sparks/dust/smoke bursts.
- Add highway layout presets beyond `Straightaway` (`CurvedInterchange`, `TunnelExit`, `TollPlazaMerge`).
- When ready for £0 public static browser publishing: link `hectorfitch-coder` to Epic Games (2 mins) and run `tools/wasm-build/BORROWED-PC-CHECKLIST.md` **once** on Hector's brother's x64 PC for Cloudflare Pages hosting (`ADR-006` / `ADR-008`).
