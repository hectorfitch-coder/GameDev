# Initial Deformation & Scale Benchmark (Standalone C++17 Core)

Measured on **30 December 2026** via `tools/native-bench/build_and_run.ps1`.

- **Host:** ASUS Vivobook S 14 (`S3407QA`), Snapdragon X (`X126100`, 8 cores, ARM64), `15.6 GB` RAM, Windows 11 Home Build `26300`.
- **Compiler:** MSVC `14.44.35207` (`arm64`), flags `/std:c++17 /O2 /W4 /WX /EHsc` — **0 errors, 0 warnings**.
- **Scenario:** Fictional 4-lane straightaway highway, player SUV at `36 m/s` (`~130 km/h`) into slowed mixed traffic (`Car`, `SUV`, `Van`, `Bus`, `Lorry`) with concrete roadside barriers, `300` frames (`5.0 s` at `60 Hz`), `2,500` sample body vertices evaluated per dirty Tier 0 vehicle mesh.
- **Unit tests:** `18 passed, 0 failed` (`vds_tests.exe`).

## Measured Results (10 / 25 / 50 / 100 Vehicles)

| Vehicles | Avg Frame (ms) | P95 Frame (ms) | Max Frame (ms) | Total Deform (ms) | Total Vert Eval (ms) | Peak Tier0 | Damaged | Detached Parts | Shattered Glass | Debris | Peak Combo | Fictional Property Damage | Est. Core Mem (KB) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 10 | 0.002 | 0.001 | 0.080 | 0.012 | 0.482 | 10 | 6 | 12 | 9 | 243 | 16 | 27335 | 91.3 |
| 25 | 0.002 | 0.001 | 0.072 | 0.009 | 0.465 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 140.0 |
| 50 | 0.004 | 0.003 | 0.102 | 0.013 | 0.552 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 221.0 |
| 100 | 0.010 | 0.011 | 0.093 | 0.011 | 0.533 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 383.1 |

## What These Numbers Prove (and What They Do Not)

- **Proves:** The hybrid `4×3×6` plastic crumple lattice solver (`0.009–0.013 ms` cumulative over 300 frames), dirty-flagged trilinear vertex evaluation (`0.465–0.552 ms` cumulative across the whole 5-second crash at `2,500` vertices per active vehicle), and memory footprint (`383.1 KB` for 100 vehicle lattices) add **negligible CPU/RAM overhead** — well under 1% of a `16.67 ms` (60 FPS) frame budget even at 100 vehicles.
- **LOD scaling works as intended:** Because traffic beyond the active impact zone stays in `Tier 1`/`Tier 2`, peak active Tier 0 vehicles plateau at `13` rather than scaling linearly to `100`. Notice that the same 6-vehicle front cascade occurred identically in all four runs because the additional vehicles cruise safely behind/downrange outside the 5-second collision envelope.
- **Does NOT yet measure:** Full Unreal Engine 5.9 **Chaos Modular Vehicle** suspension/cluster physics, **Chaos Destruction** glass/debris rigid bodies, **RealtimeMeshComponent** GPU buffer upload cost, **Niagara**, **Lumen**, or **Nanite** rendering cost. Those must be profiled inside UE 5.9 on an x64 DX12 GPU workstation once unblocked.
