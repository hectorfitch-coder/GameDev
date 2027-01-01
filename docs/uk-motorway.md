# The M1 road

The game's road dressed as a real British motorway: the M1 past Redbourn, Hertfordshire, between junctions 8 and 10. It
is on by default. `vds.UKMotorway 0` brings back the older city road from the next layout build or restart.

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
- `tools/assets/uk_motorway`: the road surface, paint and plants. Run `Get-UKSources.ps1`, then `build_uk_motorway.py`, once in
  each folder a release is built from. Git ignores the result, `Content/UKMotorway`. Without it the road keeps its older
  surface and has no plants.

After any change, run the layout check with `vds.UKMotorway` at 0 and at 1.

## Licences

- The places in `Core/UKMotorway.cpp` are adapted from OpenStreetMap, so they stay under the Open Database License. The rest of
  the code and the art do not.
- Poly Haven files are CC0. They are listed in `tools/assets/uk_motorway/sources.json`.
- Fab files may be built into the game but never put in this repository. The [Fab licence](https://www.fab.com/eula) also says
  that players must be told not to take them out of the game, so the download page needs a line saying so.
