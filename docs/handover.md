# Handover Note

**Last updated:** 30 December 2026 (after Path A toolchain install & Wasm SIMD128 verification)  
**Repository:** `c:\Users\hecto\code\vehicle-destruction-sandbox` (branch: `main`)

## Where Things Stand

- **Installed & verified on this laptop:**
  - **Epic Games Launcher:** `C:\Program Files\Epic Games\Launcher\Portal\Binaries\Win64\EpicGamesLauncher.exe` (`winget`, exit 0). Pending Hector's interactive sign-in & UE 5.9 download.
  - **Emscripten SDK `6.0.10`:** `C:\emsdk` with user env vars `WASM_EMSDK_ROOT=C:\emsdk` and `EMSDK_ARCH=x86_64` (needed on ARM64 host so `emsdk_env.bat` exposes `em++`).
- **Verified simulation core (Native ARM64 + WebAssembly SIMD128):**
  - `tools/native-bench/build_and_run.ps1`: **0 warnings**, `18/18` passed, `100` vehicles `0.010 ms/frame` avg.
  - `tools/native-bench/build_and_run_wasm.ps1`: **0 warnings** (`em++ 6.0.10 -msimd128 -Werror`), `18/18` passed, `100` vehicles `0.023 ms/frame` avg, `379.9 KB` mem — **exact deterministic parity with native ARM64**.
- **Browser probe:** `tools/browser-feasibility/` verified (`HTTP 200`, `COOP: same-origin`, `COEP: require-corp`, Wasm SIMD128 check).
- **One-time brother build kit:** Ready at `tools/wasm-build/` as fallback (`BORROWED-PC-CHECKLIST.md`, `build_ue59_wasm.ps1`).

## First Action Next Session

1. Confirm Hector has signed into Epic Games Launcher and installed **Unreal Engine 5.9** (+ free **City Sample Vehicles**).
2. Run `C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\RunUAT.bat Turnkey -command=VerifySdk -platform=Wasm` (with `EMSDK_ARCH=x86_64`).
3. Generate VS project files / build `VehicleDestructionSandbox`, launch with `-dx11`, and test `BuildCookRun -platform=Wasm` locally (falling back to brother's PC only if Launcher/ARM64 blocks it).
