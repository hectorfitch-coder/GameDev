# The M1 road

The game's road dressed as a real British motorway: the M1 past Redbourn, Hertfordshire, between junctions 8 and 10. It
is on by default. **Scenery** on the Graphics page (`vds.UKMotorway 0`) brings back the older city road from the next layout build or restart.

**Credit, which every build and its download page must show:** Map data © OpenStreetMap contributors, available under the
[Open Database License](https://www.openstreetmap.org/copyright).

## What is real and what is not

| Part | Source |
|---|---|
| Distances along the road of the 4 overbridges, the gantries and the junctions | OpenStreetMap, 1 January 2027 |
| What the blue signs say | Destination tags in OpenStreetMap |
| Lane lines, edge lines and studs | Sizes and colours from [Traffic Signs Manual chapter 5](https://assets.publishing.service.gov.uk/media/5c4ace6ded915d38a0611abc/traffic-signs-manual-chapter-05.pdf), tables 2-2 and 2-5, figure 2-3 |
| Lamp posts | Really in the central reserve, 41 to 48 m apart. Here every 44 m, not each surveyed post |
| Bridges | Drawn square to the road, all of one design |
| Slip roads and the junction layout | The game's own, not those of junction 9 |
| Heights, banks, fences and plants | Invented |

## Where things are

- `Core/UKMotorway.h`: the rules for what stands where, tested in `tools/native-bench/test_vds_core.cpp`.
- `VDSMotorwayDressing.cpp`: draws it. The Foliage setting chooses how many plants are shown; `vds.VergePlants` multiplies that.
  Oil stains and cracks are shown from Medium Effects up.
- `tools/assets/uk_motorway`: the road surface, paint and plants. Run `Get-UKSources.ps1`, then `build_uk_motorway.py`, once in
  each folder a release is built from. Give it a second folder holding the Fab zips below, or the road has Poly Haven's
  surface, no stains or cracks, and a plainer steel barrier. Git ignores the result, `Content/UKMotorway`. Without it the
  road keeps its older surface and has no plants.

After any change, run the layout check with `vds.UKMotorway` at 0 and at 1.

## Licences

- The places in `Core/UKMotorway.cpp` are adapted from OpenStreetMap, so they stay under the Open Database License. The rest of
  the code and the art do not.
- Poly Haven files are CC0. They are listed in `tools/assets/uk_motorway/sources.json`.
- Fab files may be built into the game but never put in this repository. The [Fab licence](https://www.fab.com/eula) also says
  that players must be told not to take them out of the game, so the download page needs a line saying so.

### Fab files

All by Quixel Megascans, price Free, Fab Standard License, AI use allowed, downloaded 1 January 2027. Take the format named.

| Piece | Used for | Zip |
|---|---|---|
| [Asphalt Road](https://www.fab.com/listings/fc52e5d3-8c95-4e0e-af45-0763cbd3ffd9) | Road surface | `asphalt_road_tiggcjdo_2k.zip` (textures, 2K) |
| [Large Oil Stain](https://www.fab.com/listings/8845f17c-0a46-4d74-9474-099956172ebb) | Stains in the lanes | `large_oil_stain_seqlq3d_2k.zip` (textures, 2K) |
| [Road Crack](https://www.fab.com/listings/58ea4b71-bb82-447c-a873-8ff962d114c9) | Cracks in the lanes | `road_crack_sfisjpg_2k.zip` (textures, 2K) |
| [Wild Grass](https://www.fab.com/listings/50d9a417-73ed-4132-9421-6be3d4f7432e) | Long grass on the verges, among Poly Haven's | `wild_grass_vlkhcbxia_ue_mid.zip` (glTF, medium) |
| [Modular Metal Guardrail Kit](https://www.fab.com/listings/e9c477ce-b9e7-47c0-946a-d6a9b9b7ac4f) | Steel barriers beside the hard shoulders, made 1.2 times taller | `modular_metal_guardrail_kit_uh5gcflfa_gltf_high.zip` (glTF, high) |
