====================================================================
 PILEUP LAB — Milestone 1 (Unreal Engine 5.9.0, Win64)
====================================================================

1. HOW TO PLAY (NO INSTALLS NEEDED)
-----------------------------------
- Extract the whole zip folder somewhere on your PC.
- Double-click:  Play-Pileup-Lab-MAX-RTX.bat
  (Runs DX12 SM6 + Lumen Hardware Ray Tracing + Virtual Shadow Maps
   + Nanite + Cinematic TSR at max scalability.)

2. CONTROLS
-----------
- Drive / Reverse     : W / S (or Arrows / Gamepad RT & LT)
- Steer               : A / D (or Arrows / Left Stick X)
- Handbrake / Drift   : Space (or Gamepad A / Cross)
- Boost / Sprint      : Left Shift (or Left Stick Press)
- Camera Orbit / Look : Mouse move
- Cycle Camera        : C  (First-Person / Third-Person / Exterior)
- Free Spectator Cam  : V  (WASD + Q/Z + Shift)
- Scenario Editor     : Tab  (1-5 pick Car/SUV/Van/Bus/Lorry,
                              LMB place, RMB delete)
- Traffic Scale       : G  (10 / 25 / 50 vehicles)
- Weather & Grip      : E  (Clear / Overcast / Rain / Fog)
- Slow Motion         : T  (1.0x / 0.5x / 0.25x / 0.1x)
- Pause / Resume      : P
- Instant Reset       : R
- Save / Load JSON    : F5 / F9
- Record / Play Replay: F6 (start/stop) / F7 (play last)

3. OPTIONAL: STREAM TO HECTOR'S LAPTOP AT 60 FPS (FREE)
-------------------------------------------------------
- Both PCs install Tailscale (https://tailscale.com).
- Double-click Start-Pixel-Streaming-Host.bat (follow the printed
  command to clone Epic's MIT PixelStreamingInfrastructure once).
- Hector opens http://<your-tailscale-ip> in Chrome/Edge.

4. ABOUT NVIDIA DLSS 5 (3D-GUIDED NEURAL RENDERING)
---------------------------------------------------
- HAVE ANTIGRAVITY? Just open AGENT-DLSS5-HANDOFF.md (in this folder)
  and tell your Antigravity agent:
    "Read AGENT-DLSS5-HANDOFF.md and add NVIDIA DLSS 5 to Pileup Lab."
- This build ships with UE 5.9's built-in MAX RTX stack + Cinematic TSR.
- NVIDIA DLSS 5 cannot be bundled automatically because it is gated
  behind an NVIDIA Developer Portal login & SDK EULA and requires an
  NVIDIA RTX 50-series (Blackwell) GPU.

Enjoy crashing stuff! (Zero human injury modelling — fictional property damage only.)
