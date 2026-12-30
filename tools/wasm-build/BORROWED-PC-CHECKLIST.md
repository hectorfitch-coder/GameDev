# UE 5.9 WebAssembly / WebGPU Build Checklist ("Compile Once, Create Forever")

Designed so your brother only ever needs to compile **once** (or zero times if the standard Epic Launcher UE 5.9 build passes `VerifySdk -platform=Wasm` on your laptop).

---

## Path A — Try This FIRST (Zero Ask on Your Brother)

UE 5.9.0 includes `Wasm` platform manifests in standard Launcher (Installed) builds, strictly pinned to **Emscripten SDK `6.0.10`**. Once you approve installing Epic Games Launcher + `emsdk 6.0.10` on your laptop:

```powershell
pwsh -File tools\wasm-build\build_ue59_wasm.ps1 -UseInstalledEngine "C:\Program Files\Epic Games\UE_5.9" -EmsdkDir C:\emsdk -OutputDir C:\VDS-WebBuild
```

If that packages cleanly on your laptop, your brother does not need to compile anything at all.

---

## Path B — Your Brother Compiles ONCE (Fallback if Launcher/Laptop Fails)

### Before Your Brother Starts
1. **Link GitHub to Epic Games (2 mins, free):** Sign in at [epicgames.com/account/connections](https://www.epicgames.com/account/connections), link **`hectorfitch-coder`**, and accept the EpicGames GitHub invite.
2. **Brother's PC specs:** Windows 10/11 **x64** (`AMD64`), **`≥ 32 GB` RAM**, **`≥ 250 GB` free SSD**, Git, PowerShell 7 (`pwsh`), and **Visual Studio 2022** (*Desktop development with C++* + *Game development with C++*).

### One-Command Run on Your Brother's PC
```powershell
git clone <your-repo-url> C:\vds
cd C:\vds
pwsh -File tools\wasm-build\build_ue59_wasm.ps1 -DryRun
pwsh -File tools\wasm-build\build_ue59_wasm.ps1 -UeSourceDir C:\UE59 -EmsdkDir C:\emsdk -OutputDir C:\VDS-WebBuild -MakeInstalledBuild -InstalledBuildDir C:\UE59-Installed -IncludeRmc
```

What this single run gives you:
1. **`C:\VDS-WebBuild`** — the ready-to-host static WebAssembly + WebGPU game build (with `_headers` copied in).
2. **`C:\UE59-Installed`** — a **reusable prebuilt UE 5.9 Installed Build** you can copy onto a USB SSD so the engine itself never needs compiling from source again.

*(If you only want the playable browser sandbox and don't want the large Installed Build folder, omit `-MakeInstalledBuild`.)*

---

## Why You Don't Need Your Brother Every Time You Want a New Crash Scenario

Our `VDSScenarioEditor` module stores highway layouts, placed vehicles (`Car`, `SUV`, `Van`, `Bus`, `Lorry`), props, weather, and starting speeds as **runtime JSON**. Once the Wasm/WebGPU sandbox binary is exported **once**, you can create, edit, save, share, and reset unlimited crash scenarios directly in Chrome/Edge without recompiling C++.

---

## Free Static Hosting (`£0/month`)

- **Cloudflare Pages (recommended):** Upload `C:\VDS-WebBuild` directly. The bundled `static-hosting/_headers` file enables:
  - `Cross-Origin-Opener-Policy: same-origin`
  - `Cross-Origin-Embedder-Policy: require-corp`
  Both headers are **mandatory** so Chrome/Edge unlock `SharedArrayBuffer` for multi-threaded Chaos Physics in WebAssembly.
- **GitHub Pages note:** Standard GitHub Pages does not let you set custom COOP/COEP headers natively; use Cloudflare Pages or Netlify instead.

## Clean-Up on Your Brother's PC

After copying `C:\VDS-WebBuild` (and optionally `C:\UE59-Installed`) to your USB drive / cloud storage, delete `C:\UE59`, `C:\emsdk`, and `C:\vds` if he wants the disk space back.
