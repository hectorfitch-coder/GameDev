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
