# Browser Deployment Feasibility

Evaluated on **30 December 2026** for delivering the Vehicle Destruction Sandbox playable in a web browser without installing a local game client.

## Comparison: Native UE 5.9 Wasm/WebGPU vs Pixel Streaming (WebRTC)

| Dimension | UE 5.9 Native WebAssembly + WebGPU | Unreal Pixel Streaming over WebRTC |
|---|---|---|
| **Maturity in UE 5.9** | **Experimental** (first native browser return since UE 4.24 HTML5 retired). | **Production-mature** (`EpicGames/PixelStreamingInfrastructure`, MIT). |
| **Build Requirement** | **Source-built UE 5.9** + Emscripten + C++ project (cannot use Launcher binary). | Standard UE 5.9 binary + `PixelStreaming2` plugin. |
| **Lumen GI / Reflections** | **Not supported** (modified mobile deferred tier). | **Full support** (rendered on host GPU). |
| **Nanite & VSM** | **Not supported.** | **Full support.** |
| **Hardware Ray Tracing** | **Not supported.** | **Full support.** |
| **Chaos Vehicles + Destruction + 100-Vehicle Scale** | Constrained by single-device WebAssembly CPU & `~4 GB` browser memory budget. | **Full fidelity** on dedicated server GPU (`g5`/`g6` RTX-class). |
| **Client Hardware Requirement** | Modern desktop/mobile GPU with WebGPU enabled. | **Any modern browser** (including this Snapdragon X ARM64 laptop). |
| **Hosting Cost** | Cheap static CDN (high upfront R&D cost). | Dedicated GPU instance per active session (higher running cost; idle-stop supported). |
| **Recommendation** | **Secondary future target** (low-spec sandbox slice once Epic matures WebGPU). | **PRIMARY delivery path** to preserve graphical fidelity, Chaos destruction, and scale. |

## Delivery-Independent Architecture

Both delivery paths communicate with gameplay strictly through `FVDSCommandEnvelope` (`Source/VDSCore/Public/VDSTypes.h`), mirroring Epic Pixel Streaming's `emitUIInteraction` JSON envelope:

- `scenario.load`
- `scenario.reset`
- `scenario.setWeather`
- `vehicle.select`
- `camera.setMode` (`FirstPerson`, `ThirdPerson`, `ExteriorOrbit`, `FreeSpectator`)
- `replay.setSlowMo`
- `replay.scrub`
- `replay.togglePause`

## Verified Local Feasibility Probe (`tools/browser-feasibility/`)

A zero-dependency Node.js (`v24.22.1`) harness ([`server.mjs`](../tools/browser-feasibility/server.mjs) + [`index.html`](../tools/browser-feasibility/index.html)) was built and smoke-tested on **30 December 2026**:

| Probe Check | Result |
|---|---|
| `GET /` capability & WebGPU/WebRTC UI page | `HTTP 200` |
| `GET /api/health` | `ok: true`, `node: v24.22.1`, `arch: arm64` |
| `POST /api/protocol` (`camera.setMode` → `FreeSpectator`) | `ok: true`, wrapped as `pixelStreamingEnvelope.type = "uiInteraction"` |
| `POST /api/webrtc/sdp-echo` (31-byte SDP offer loopback) | `ok: true`, `sdpBytes: 31` |
| `POST /api/protocol` (invalid command rejection) | `HTTP 400` |

> **What remains to test on an x64 GPU host:** Live `UE 5.9 PixelStreaming2` NVENC H.264/AV1 stream + Epic `PixelStreamingInfrastructure` signalling server + browser latency/input/gamepad round-trip.
