# Browser Deployment Feasibility

Updated on **30 December 2026** following Hector's decision to lock **UE 5.9 Native WebAssembly + WebGPU** as the primary browser target (see `ADR-006` in [`decisions.md`](decisions.md)).

## Decision: Native UE 5.9 WebAssembly + WebGPU (Primary, £0 Hosting)

| Dimension | UE 5.9 Native WebAssembly + WebGPU *(Chosen)* | Unreal Pixel Streaming (WebRTC) *(Optional)* |
|---|---|---|
| **Ongoing Hosting Cost** | **£0/month** (static files on Cloudflare Pages / Netlify) | Paid cloud GPU per hour, or someone's RTX PC kept switched on live |
| **Borrowed PC Requirement** | **Once** (or zero times if Launcher UE 5.9 + `emsdk 6.0.10` packages locally) | **Every time you play** |
| **Emscripten Toolchain** | Pinned **`emsdk 6.0.10`** (`WASM_EMSDK_ROOT`) | None |
| **Chaos Physics** | Runs locally via **multi-threaded WebAssembly (`-msimd128`)** | Runs on host GPU server |
| **Renderer Tier** | **Mobile / WebGPU** (no Nanite, VSM, or Hardware RT) | Full desktop Lumen/Nanite/RT |
| **Required HTTP Headers** | `Cross-Origin-Opener-Policy: same-origin` & `Cross-Origin-Embedder-Policy: require-corp` | Standard WebRTC signalling |
| **Plugin Rule** | **Source-included plugins only** (must compile under Emscripten) | Standard UE plugins |
| **Client Hardware** | Chrome 133+ / Edge with WebGPU enabled | Any modern browser |

## Why Cloudflare Pages Over Raw GitHub Pages

Multi-threaded Chaos Physics in UE 5.9 WebAssembly relies on `SharedArrayBuffer`, which browsers block unless the page is **cross-origin isolated**. Use [`tools/wasm-build/static-hosting/_headers`](../tools/wasm-build/static-hosting/_headers) on **Cloudflare Pages** or **Netlify** to serve:

```text
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

## Verified Local Readiness Probe (`tools/browser-feasibility/`)

A zero-dependency Node.js (`v24.22.1`) harness ([`server.mjs`](../tools/browser-feasibility/server.mjs) + [`index.html`](../tools/browser-feasibility/index.html)) was upgraded and smoke-tested on **30 December 2026**:

| Probe Check | Result |
|---|---|
| `GET /` (with Wasm SIMD128 + WebGPU + verdict UI) | `HTTP 200` |
| `Cross-Origin-Opener-Policy` response header | `same-origin` |
| `Cross-Origin-Embedder-Policy` response header | `require-corp` |
| `GET /api/wasm-readiness` | `ok: true`, `emsdkVersion: "6.0.10"` |
| `POST /api/protocol` (`replay.setSlowMo` → `0.25`) | `ok: true`, `state.timeDilation: 0.25` |

## Delivery-Independent Command Boundary

All gameplay controls remain behind `FVDSCommandEnvelope` (`Source/VDSCore/Public/VDSTypes.h`), supporting both Wasm/WebGPU UI interaction and optional Pixel Streaming:

- `scenario.load`, `scenario.reset`, `scenario.setWeather`
- `vehicle.select`, `camera.setMode` (`FirstPerson`, `ThirdPerson`, `ExteriorOrbit`, `FreeSpectator`)
- `replay.setSlowMo`, `replay.scrub`, `replay.togglePause`

## Verified WebAssembly SIMD128 Core Compilation (`em++ 6.0.10`)

The pure C++17 simulation core (`DeformationLattice`, `ChainReactionScorer`, `ScenarioModel`, `TrafficLODSimulator`) was compiled cleanly on **30 December 2026** via [`tools/native-bench/build_and_run_wasm.ps1`](../tools/native-bench/build_and_run_wasm.ps1) using pinned **Emscripten `6.0.10`** (`-std=c++17 -O2 -Wall -Wextra -Werror -msimd128`, `EMSDK_ARCH=x86_64` on ARM64 host):

- **Unit tests (`vds_tests_wasm.js`):** **`18 passed, 0 failed`**, zero compiler warnings.
- **100-vehicle core benchmark (`vds_benchmark_wasm.js`):** **`0.023 ms/frame` avg** (`0.035 ms` p95), **`379.9 KB`** memory, bit-for-bit matching native MSVC ARM64 collision/damage results. Full table in [`benchmarks/initial-deformation-benchmark.md`](benchmarks/initial-deformation-benchmark.md).

## Verified Launcher UE 5.9.0 `Wasm` Inspection (30 Dec 2026)

Inspecting `C:\Users\hecto\Epic Games\UE_5.9\Engine\Platforms\Wasm` confirmed that the **Launcher binary includes only `Binaries\DotNET\AutomationTool\AutomationScripts\net10.0\`** — there are **no** precompiled Wasm engine runtime libraries (no `Engine\Binaries\Wasm` or `.a`/`.wasm`/`.target` files). Therefore **Path B (brother's one-time source compile using `tools/wasm-build/build_ue59_wasm.ps1`)** is confirmed necessary to export the final static WebAssembly/WebGPU browser build.

## Remaining Browser Verification (Once First Wasm Export Exists)

- Open the real exported `C:\VDS-WebBuild` bundle from Cloudflare Pages in Chrome/Edge on this Snapdragon X laptop and measure load size, FPS, memory ceiling (`~4 GB`), WebGPU adapter behaviour, and multi-threaded Chaos Physics performance across 10/25/50/100 vehicles.
