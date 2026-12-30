# Open Questions & Sign-Offs Needed

## Needs Hector's Decision

1. **How should we unblock Unreal Engine 5.9 Editor & cooking?**
   - **Option A (Recommended):** Provision an on-demand **AWS EC2 `g5.2xlarge` or `g6.2xlarge`** Windows x64 GPU workstation (`24 GB` VRAM, `32 GB` RAM, `300 GB` gp3 EBS) with NICE DCV / Parsec, stopped when idle. *(Requires explicit cloud spend approval.)*
   - **Option B:** Use an existing local Windows x64 RTX workstation (`≥ 32 GB` RAM, `≥ 8 GB` dedicated VRAM).
2. **Epic Games & Fab Access:** Install Epic Games Launcher (on the chosen x64 host) and interactively sign in to download free **City Sample** and **City Sample Vehicles**?
3. **GitHub ↔ Epic Source Link:** Link `hectorfitch-coder` to Epic Games (for `EpicGames/UnrealEngine` access)? *(Only required if we want to test experimental UE 5.9 native WebAssembly/WebGPU source builds.)*
4. **Paid Deformation Plugin Budget (Deferred):** After benchmarking our MIT `VDSDeformation` + `RealtimeMeshComponent` slice inside UE 5.9, would you consider approving **Crushform** on Fab if it substantially accelerates art/WPO polish? *(Not recommended until the free slice is tested.)*

## Technical Open Questions (Verify on x64 UE 5.9 Host)

- Confirm whether Epic's UE 5.9 binary enables `PixelStreaming2` vs legacy `PixelStreaming` plugin name in `.uproject`.
- Confirm **City Sample** (officially updated to UE 5.8) opens cleanly in UE 5.9 without PCG/Mass migration fixes.
- Confirm **`TriAxis-Games/RealtimeMeshComponent`** Core Edition branch/tag matching UE 5.9 (`5.9` vs `main`).
- Source free/CC0 **bus** and **lorry** skeletal/modular meshes to supplement `City Sample Vehicles` (which primarily covers cars/SUVs/vans).
- Profile full UE 5.9 frame budget (Chaos Modular Vehicles + RMC buffer upload + Chaos Destruction + Niagara + Lumen/Nanite) across **10 / 25 / 50 / 100 vehicles** in Unreal Insights.
