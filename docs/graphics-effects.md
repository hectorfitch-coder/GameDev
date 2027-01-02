# Graphics effects and their quality levels

Twelve effects, and the setting in **Esc, Graphics** that scales each. The overall preset moves the quality rows, so it
moves every effect except the four with a row of their own.

| Effect | Setting | Low | Medium | High and above |
|---|---|---|---|---|
| Procedural noise (wear, grime, puddles) | Effects | none | coarse | full |
| Normal maps | Effects, Textures | one layer | one layer | the road gets a second, close-up layer |
| Roughness maps | Effects, Textures | map only | map and coarse noise | map and full noise |
| Ambient occlusion | Effects, Post-processing, Global illumination | none | maps and screen | maps and screen, Lumen on DX12 |
| HDRI sky | **Sky** row, Textures | sharpness follows Textures | | Photographed or Computed |
| Soft shadows | Shadows | hard (DX11), fewest samples (DX12) | as Low in DX11 | soft |
| Planar reflection (puddles) | **Puddle mirror** row: Off, Low, Medium, High | quarter size, 60 m | about a third size, 120 m | half size, 300 m |
| Subsurface scattering (skin) | Effects | none | reduced | full |
| Particles (sparks, smoke, rain, spray) | Effects | half, a quarter of the rain, no spray | three quarters, half the rain | full; all the rain at Epic |
| Volumetric light | Shadows | none | none | on, finer at Epic |
| Motion blur | **Motion blur** row, Post-processing | none | on | on |
| Colour grade | **Colour grade** row: Off, Low, Medium, High | a third | about two thirds | full |

**Puddle mirror is off by default.** It draws the scene a second time in rain. Without it, puddles use the engine's own
reflections.

**Colours** has two choices. Vibrant, the default, shows Heatwave at noon and Afterglow at golden hour in clear weather.
Natural shows both as they were before. Every value is in `VDSColourStyle.cpp`. `vds.StyleTry "Saturation=1.1 SunPitch=-8"`
tries others in the running game. Afterglow's own sky is the CC0 `belfast_sunset_puresky`. Without it, the golden hour sky is
tinted instead. Parked on the laptop, Vibrant took 1.3% longer a frame than Natural at golden hour, and about the same at noon.

**Crash effects** chooses how smoke, fire, sparks and impacts are drawn: Realistic (default), Marker, Spray Paint, or Chalk
and Tape (`vds.CrashStyle` 0 to 3). It needs `M_VDS_Drawn`, from `tools/assets/crash_fx/build_drawn_material.py`. The shapes
are in `Core/DrawnEffects.cpp`. Costs are in the changelog.

`vds.GroundLight` (0 to 4) adds the light that the sunlit ground sends up into the shade, where Lumen is off. It is 0 by
default, because it hasn't been compiled or seen in the game yet.

## What they cost

Measured at `145b888` on the laptop, DX11, uncooked, 1280 x 720 at 75% scale, effects at Epic. Average frame in ms. Use them
to compare rows only: DX12 and RTX cards haven't been measured.

| Scene | `vds.Look 0` | New look |
|---|---|---|
| Golden hour | 51.6 | 52.8 |
| Noon | 52.3 | 52.2 |
| Dusk | 57.8 | 59.5 |
| Midnight | 57.3 | 58.7 |
| Rain at dusk, mirror off | 58.5 | 60.8 |

- Rain with the mirror at Low, Medium, High: 71.5, 86.5, 111.5.
- Rain with effects, shadows and post-processing at Low, Medium, High: 45.3, 50.3, 58.4.
- `vds.Look 0` keeps the new surface materials, so their own cost isn't in this table.

## Known faults

- In uncooked runs, any edit to the sky material's shader text made the photographed sky disappear. The cause isn't known, so
  check the sky in every packaged build. `vds.HDRISky 0` goes back to the computed sky.
- In DX11, soft shadows look speckled on the barrier beside the road at dusk.

## Rules for changing them

- The road's puddles are mirrored by a camera below the road. Anything lying on the road must be one-sided, face up and
  have no bottom or end faces, or it blocks the reflection.
- A new surface layer goes through `by_quality` in `tools/assets/look/surface_nodes.py`, so that Low stays cheap.
- `Content/Skies` is not in Git (about 300 MB). In each folder a release is built from, run `Get-LookSources.ps1` and then
  `build_look_assets.py` (both in `tools/assets/look`), or copy the folder. `Build-DLSS.ps1` stops without it.
- `vds.Look 0` shows the game without the sky, light, grade and rain changes. It keeps the new surface materials.

## Where the ideas came from

Nothing was copied. Epic's [planar reflections guide](https://dev.epicgames.com/documentation/en-us/unreal-engine/planar-reflections-in-unreal-engine)
says the cost lies in the number of objects drawn and not in the picture's size, so each mirror level also shortens the
distance and simplifies models. [BeamNG's guide](https://documentation.beamng.com/modding/lighting/reflections/) keeps planar
reflections for large water and uses screen-space ones for puddles, so the mirror is optional.
[planar-reflections-unity](https://github.com/eldskald/planar-reflections-unity) (MIT) scales the same two things, size and distance.
