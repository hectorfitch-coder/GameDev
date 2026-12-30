# Environment Blockers — Unreal Engine 5.9

Measured on **30 December 2026** against the active workstation (`ASUS Vivobook S 14 S3407QA_S3407QA`).

> **Policy:** Do **not** silently substitute another game engine. Unreal Engine 5.9 remains the locked target engine. This document records the exact hardware, software, and licensing blockers preventing UE 5.9 installation and execution on this machine.

## Local Hardware vs UE 5.9 Requirements

| Check | Local Machine | UE 5.9 Minimum / Recommended | Status |
|---|---|---|---|
| **OS & Architecture** | Windows 11 Home, Build `26300`, **ARM64** | Windows 10 22H2 / Windows 11 **x64** (Editor) | **BLOCKER** — Epic does not ship a native Windows ARM64 Unreal Editor. x64 Editor under Prism emulation is unsupported and unstable. |
| **CPU** | Qualcomm Snapdragon X (`X126100`), 8 logical cores (ARM64) | Quad-core x64 `≥ 2.5 GHz`; 12–16 cores recommended for C++ / shader compilation | **BLOCKER** — Emulated x64 shader compilation and full engine source builds (required for UE 5.9 Wasm/WebGPU) are unviable. |
| **GPU & VRAM** | Qualcomm Adreno X1-45 (`128 MB` dedicated, `7991 MB` shared, DX12 FL `12_1`, WDDM 3.1) | DirectX 12 GPU with **`≥ 8 GB` dedicated VRAM**; RTX 2000+ / RX 6000+ / Arc A-series+ for Lumen, Nanite, VSM | **BLOCKER** — Below minimum VRAM and missing desktop SM6 / hardware ray tracing / NVENC-AMF encoder required for Pixel Streaming. |
| **System RAM** | `15.6 GB` unified memory (shared with GPU) | `32 GB` RAM minimum | **BLOCKER** — Insufficient for UE 5.9 Editor + Chaos + shader workers + Lumen/Nanite (especially source builds). |
| **Storage** | `C:` `495.1 GB` free · `G:` `470.3 GB` free | `~100–250 GB` (binary + Fab City Sample) | **PASS** — Storage is ample. |
| **MSVC Toolchain** | VS 2022 Build Tools `17.14.47` (`MSVC 14.44.35207`, `Hostarm64\arm64`, `Hostarm64\x64`, `Hostx64`, `Hostx86`) + Windows SDK `10.0.26100.0` | VS 2022 + Windows SDK | **PASS** — Sufficient to compile & test standalone C++17 core modules now. |
| **Other Tools** | Git `2.56.0`, .NET SDK `9.0.321`, Node.js `v24.22.1`, Python `3.14.10`, Winget `1.30.320`, Chrome & Edge installed | Optional tooling | **PASS** — WSL2 Ubuntu stopped; Docker not installed. |
| **Epic Games Launcher / UE** | **Launcher installed** (`C:\Program Files\Epic Games\Launcher\Portal\Binaries\Win64\EpicGamesLauncher.exe`, `winget` exit 0 on 30 Dec 2026); UE 5.9 pending interactive sign-in & install | Required for binary UE 5.9 & Fab library downloads | **READY FOR SIGN-IN** — Hector needs to sign in interactively and install UE 5.9. |
| **Emscripten SDK `6.0.10`** | **Installed & verified** at `C:\emsdk` (`WASM_EMSDK_ROOT=C:\emsdk`, `EMSDK_ARCH=x86_64` for ARM64 host prebuilt x64 binaries) | Required for UE 5.9 `Wasm` target | **PASS** — Compiled & ran VDS C++17 core as WebAssembly SIMD128 (`18/18` passed, 0 warnings). |
| **GitHub ↔ Epic Link** | `hectorfitch-coder` cannot resolve `EpicGames/UnrealEngine` (GraphQL 404/no access) | Required for **UE 5.9 source builds** (mandatory for experimental Wasm/WebGPU) | **BLOCKER** (source builds only) — Requires manual Epic/GitHub account linking. |
| **AWS CLI** | Configured (`arn:aws:iam::821421640982:user/blotter-app`) | Optional for cloud GPU workstation / Pixel Streaming host | **INFO** — Cloud EC2 provisioning is NOT performed without explicit budget sign-off. |

## Why Local Engine Substitution Was Rejected

The specification mandates Unreal Engine 5.9 (Chaos Vehicles, Chaos Modular Vehicles, Chaos Destruction, Mass Entity, Niagara, Lumen, Nanite, MetaSounds, Unreal Replay System) and forbids silently substituting another engine. Instead, this repository delivers:

1. A genuine, modular **UE 5.9 C++ project scaffold** ready to open on an x64 DX12 workstation.
2. An **engine-independent C++17 simulation & deformation core** compiled and benchmarked natively with the installed MSVC 14.44 ARM64 toolchain.
3. A zero-dependency **Node.js browser feasibility harness** validating the Pixel Streaming / WebRTC / WebGPU contract.

## Unblocking Options (£0 Two-Machine Workflow — Updated 30 Dec 2026)

Per **ADR-006**, the project now targets **UE 5.9 Native WebAssembly + WebGPU** (£0 static hosting) instead of live GPU streaming:

| Path | Details | Cost | Enables |
|---|---|---|---|
| **Path A — Local Launcher + `emsdk 6.0.10` Test (Try First)** | With Hector's explicit yes, install Epic Games Launcher + UE 5.9 + `emsdk 6.0.10` on this laptop and run with **`-dx11`** (Mobile/WebGPU renderer defaults, Lumen/Nanite/VSM off). Test whether Launcher UE 5.9's built-in `Wasm` manifests pass `VerifySdk -platform=Wasm`. | **£0** | Fast verification of whether Hector's brother is even needed for engine builds. *(Warning: x64 Editor under Prism + Adreno X1-45 `128 MB` dedicated VRAM remains unsupported and may be slow/unstable.)* |
| **Path B — Brother Compiles ONCE (Fallback)** | Link `hectorfitch-coder` to Epic Games (free, 2 min) and run [`tools/wasm-build/build_ue59_wasm.ps1`](../tools/wasm-build/build_ue59_wasm.ps1) once on his brother's Windows x64 PC (`≥ 32 GB` RAM, `≥ 250 GB` free SSD, VS 2022). Optionally pass `-MakeInstalledBuild` to copy a reusable `C:\UE59-Installed` folder home on USB SSD. | **£0** | Static WebAssembly/WebGPU build hosted free forever on Cloudflare Pages, plus unlimited new highway scenarios via runtime JSON without recompiling C++. |
| **Optional — Cloud x64 GPU Workstation** | AWS EC2 `g5.2xlarge` / `g6.2xlarge` (only if Hector ever changes his mind on £0 budget and wants desktop Lumen/Nanite/Pixel Streaming). | Paid (~USD 1–1.50/hr) | Not planned under current £0 constraint. |

> **Rule:** Nothing will be installed on this laptop (Epic Games Launcher, UE 5.9, `emsdk 6.0.10`) without Hector's explicit yes.
