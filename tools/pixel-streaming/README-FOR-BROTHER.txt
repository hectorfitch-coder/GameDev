====================================================================
 PILEUP LAB -- Upgraded Staging & Peak UE 5.9 Build (Win64)
====================================================================

1. HOW TO PLAY (NO INSTALLS NEEDED)
-----------------------------------
- Put every download from the GitHub release in one folder and
  double-click Join-And-Extract.bat. It makes a Pileup-Lab folder.
- Double-click:  Play-Pileup-Lab-MAX-RTX.bat
  (Runs DX12 SM6 + MegaLights + Lumen HWRT + Nanite
   + Virtual Shadow Maps + Volumetric Clouds/Fog + 8K Virtual Textures
   + TSR upscaling. Settings are high, not maximum, so it runs smoothly.)

2. TWO-PHASE GAMEPLAY: STAGING TIME -> DRIVING TIME
---------------------------------------------------
The game starts frozen in STAGING TIME overlooking the highway so you
can build bigger pileups before launching the chaos!

STAGING TIME CONTROLS:
- Start Driving       : Enter  (or Tab / F1 / Gamepad Start)
- Fly Camera          : WASD + Space (up) / Ctrl (down) + Shift (fast)
- Pick Brush          : 1 Car | 2 SUV | 3 Van | 4 Bus | 5 Lorry
                        6 Launch Ramp | 7 Concrete Blockade
                        8 Hazard Drum Cluster (shockwave!)
- Place / Delete      : Left Click (place) / Right Click (remove)
- Rotate Placement    : Mouse Wheel or Q / Z (15 deg steps -- place
                        sideways 90 deg roadblocks or 180 deg oncoming!)
- Cycle Hero Vehicle  : H  (Car / SUV / Van / Bus / Lorry)
- AI Traffic Speed    : [  (slower) / ]  (faster, 36-162 km/h)
- Cycle Crash Preset  : G  (Highway 15 / Gridlock 30 / Head-On 40 /
                            Mega Convoy & Ramps 55 / Stress 100)
- Time of Day         : L  (Noon / Golden Hour / Dusk / Midnight)
- Weather & Grip      : E  (Clear / Overcast / Rain / Fog)

DRIVING TIME CONTROLS:
- Drive / Reverse     : W / S (or Arrows / Gamepad RT & LT)
- Steer               : A / D (or Arrows / Left Stick X)
- Handbrake / Drift   : Space (or Gamepad A / Cross)
- Nitro Ram Overdrive : Left Shift (smashes straight through queues!)
- Runaway Convoy Wave : N  (launches 4 heavy vehicles at 130 km/h!)
- Cycle Camera        : C  (First-Person / Third-Person / Exterior)
- Free Spectator Cam  : V  (fly around the active wreck)
- Back to Staging     : Tab / Enter / F1  (keeps your custom layout!)
- Slow Motion         : T  (1.0x / 0.5x / 0.25x / 0.1x)
- Pause / Resume      : P
- Reset (keeps setup) : R
- Save / Load JSON    : F5 / F9
- Record / Play Replay: F6 (start/stop) / F7 (play last)

3. OPTIONAL: STREAM TO HECTOR'S LAPTOP AT 60 FPS (FREE)
-------------------------------------------------------
- Both PCs install Tailscale (https://tailscale.com).
- Double-click Start-Pixel-Streaming-Host.bat (follow the printed
  command to clone Epic's MIT PixelStreamingInfrastructure once).
- Hector opens http://<your-tailscale-ip> in Chrome/Edge.

4. ABOUT NVIDIA DLSS 5 & 8K TEXTURES
------------------------------------
- HAVE ANTIGRAVITY? Just open AGENT-DLSS5-HANDOFF.md (in this folder)
  and tell your Antigravity agent:
    "Read AGENT-DLSS5-HANDOFF.md and add NVIDIA DLSS 5 to Pileup Lab."
- This build ships with UE 5.9's peak built-in RTX stack (MegaLights,
  Lumen HWRT, Volumetric Clouds/Fog, 8K VT LODs, TSR).
- NVIDIA DLSS 5 cannot be bundled automatically because it is gated
  behind an NVIDIA Developer Portal login & SDK EULA and requires an
  NVIDIA RTX 50-series (Blackwell) GPU.

Enjoy crashing stuff!
