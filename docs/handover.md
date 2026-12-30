# Handover Note

**Last updated:** 30 December 2026 (after pivot to UE 5.9 WebAssembly + WebGPU)  
**Repository:** `c:\Users\hecto\code\vehicle-destruction-sandbox` (branch: `main`)

## Where Things Stand

- **Target engine & browser delivery:** **Unreal Engine 5.9** locked (`ADR-001`); primary browser target pivoted to **UE 5.9 Native WebAssembly + WebGPU** (`ADR-006`, superseding `ADR-004`) for **£0 static hosting** (Cloudflare Pages / Netlify with COOP/COEP `_headers`).
- **"Compile Once, Create Forever" plan for Hector's brother:**
  1. **Path A (try first locally, once install is approved):** Epic Launcher UE 5.9.0 ships `Wasm` manifests pinned to **`emsdk 6.0.10`** — test whether it packages locally before asking Hector's brother.
  2. **Path B (brother compiles ONCE):** Run `tools/wasm-build/build_ue59_wasm.ps1` (supports `-MakeInstalledBuild` to export reusable `C:\UE59-Installed` onto USB SSD). All crash scenarios run from runtime JSON (`VDSScenarioEditor`), so new scenarios never need C++ recompilation.
- **Verified right now (zero software installed):**
  - `VehicleDestructionSandbox.uproject` (`["Win64", "Wasm"]`, `PixelStreaming2` disabled) & `Config/DefaultEngine.ini` (Mobile/WebGPU + DX11 laptop defaults; Desktop RTX override commented).
  - `tools/wasm-build/build_ue59_wasm.ps1 -DryRun` & `-MakeInstalledBuild -IncludeRmc -DryRun` → exit 0, zero side effects.
  - `tools/browser-feasibility/server.mjs` smoke test → `HTTP 200`, `COOP: same-origin`, `COEP: require-corp`, `/api/wasm-readiness` (`emsdkVersion: "6.0.10"`), `/api/protocol` (`ok: true`).
  - `tools/native-bench/out/vds_tests.exe` → `18 passed, 0 failed`.

## First Action Next Session

1. Read `docs/open-questions.md`. If Hector says **yes** to installing Epic Games Launcher + `emsdk 6.0.10` locally, run Path A and test `-dx11` Editor + `VerifySdk -platform=Wasm`.
2. If Path A fails on ARM64/Launcher, follow `tools/wasm-build/BORROWED-PC-CHECKLIST.md` for Path B (brother compiles once).
3. Update all 5 docs in `docs/` and commit cleanly to `main`.
