# Initial Deformation & Scale Benchmark (Native ARM64 + WebAssembly SIMD128)

Measured on **30 December 2026** against the exact same engine-independent C++17 simulation core.

- **Host:** ASUS Vivobook S 14 (`S3407QA`), Snapdragon X (`X126100`, 8 cores, ARM64), `15.6 GB` RAM, Windows 11 Home Build `26300`.
- **Scenario:** Fictional 4-lane straightaway highway, player SUV at `36 m/s` (`~130 km/h`) into slowed mixed traffic (`Car`, `SUV`, `Van`, `Bus`, `Lorry`) with concrete roadside barriers, `300` frames (`5.0 s` at `60 Hz`), `2,500` sample body vertices evaluated per dirty Tier 0 vehicle mesh.

## 1. Native MSVC ARM64 (`tools/native-bench/build_and_run.ps1`)

- **Compiler:** MSVC `14.44.35207` (`arm64`), flags `/std:c++17 /O2 /W4 /WX /EHsc` — **0 errors, 0 warnings**.
- **Unit tests:** `18 passed, 0 failed` (`vds_tests.exe`).

| Vehicles | Avg Frame (ms) | P95 Frame (ms) | Max Frame (ms) | Total Deform (ms) | Total Vert Eval (ms) | Peak Tier0 | Damaged | Detached Parts | Shattered Glass | Debris | Peak Combo | Fictional Property Damage | Est. Core Mem (KB) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 10 | 0.002 | 0.001 | 0.080 | 0.012 | 0.482 | 10 | 6 | 12 | 9 | 243 | 16 | 27335 | 91.3 |
| 25 | 0.002 | 0.001 | 0.072 | 0.009 | 0.465 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 140.0 |
| 50 | 0.004 | 0.003 | 0.102 | 0.013 | 0.552 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 221.0 |
| 100 | 0.010 | 0.011 | 0.093 | 0.011 | 0.533 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 383.1 |

## 2. WebAssembly SIMD128 (`tools/native-bench/build_and_run_wasm.ps1`)

- **Compiler:** Emscripten `em++ 6.0.10` (with `EMSDK_ARCH=x86_64`), flags `-std=c++17 -O2 -Wall -Wextra -Werror -msimd128 -sALLOW_MEMORY_GROWTH=1 -sENVIRONMENT=node` — **0 errors, 0 warnings**.
- **Runtime:** Node.js `v24.22.1` (ARM64 host).
- **Unit tests:** `18 passed, 0 failed` (`vds_tests_wasm.js`).

| Vehicles | Avg Frame (ms) | P95 Frame (ms) | Max Frame (ms) | Total Deform (ms) | Total Vert Eval (ms) | Peak Tier0 | Damaged | Detached Parts | Shattered Glass | Debris | Peak Combo | Fictional Property Damage | Est. Core Mem (KB) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 10 | 0.009 | 0.012 | 0.533 | 0.175 | 1.148 | 10 | 6 | 12 | 9 | 243 | 16 | 27335 | 90.9 |
| 25 | 0.008 | 0.006 | 0.789 | 0.032 | 1.624 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 139.1 |
| 50 | 0.009 | 0.009 | 0.124 | 0.029 | 0.842 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 219.3 |
| 100 | 0.023 | 0.035 | 0.140 | 0.038 | 0.909 | 13 | 6 | 12 | 9 | 243 | 16 | 27335 | 379.9 |

## Key Takeaways

- **Deterministic cross-platform parity:** Both Native MSVC ARM64 and WebAssembly SIMD128 produced **exact matching outcomes** across all four tiers (`Damaged: 6`, `Detached Parts: 12`, `Shattered Glass: 9`, `Debris: 243`, `Peak Combo: 16`, `Property Damage: 27335`).
- **Headroom in WebAssembly:** Even inside WebAssembly (2–4× slower than native ARM64 on tight scalar loops), **100 vehicles averaged `0.023 ms/frame` (`< 0.15%` of a 60 FPS `16.67 ms` budget)** and used only **`379.9 KB`** of core memory.
- **What is NOT yet measured:** Full UE 5.9 **Chaos Modular Vehicle** physics, **Chaos Destruction** glass/debris rigid bodies, **RealtimeMeshComponent** GPU buffer upload cost, **Niagara**, and **Mobile/WebGPU** rendering cost. Those must be profiled inside the real exported UE 5.9 build.
