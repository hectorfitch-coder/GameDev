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

## Remaining Browser Verification (Once First Wasm Export Exists)

- Open the real exported `C:\VDS-WebBuild` bundle from Cloudflare Pages in Chrome/Edge on this Snapdragon X laptop and measure load size, FPS, memory ceiling (`~4 GB`), WebGPU adapter behaviour, and multi-threaded Chaos Physics performance across 10/25/50/100 vehicles.
