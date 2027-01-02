# DLSS test build: what ships, what is credited

Based on the `LICENSE.txt` in NVIDIA's plugin zip (dated 14 March 2024) and the older, separate RTX SDKs
EULA. Follow the stricter term where they differ. This is a reading of them, not legal advice; read them
before giving the build to anyone.

## Ship

- The built game.
- `Play-Pileup-Lab-DLSS.bat`, next to the exe (added by `Build-DLSS.ps1`).
- Exactly these NVIDIA DLLs:
  - `DLSS/Binaries/ThirdParty/Win64/`: `nvngx_dlss.dll`, `nvngx_dlssd.dll`
  - `StreamlineCore/Binaries/ThirdParty/Win64/`: `sl.interposer.dll`, `sl.common.dll`, `sl.reflex.dll`,
    `sl.pcl.dll`, `sl.dlss_g.dll`, `nvngx_dlssg.dll`, `sl.deepdvc.dll`, `nvngx_deepdvc.dll`
- `VehicleDestructionSandbox/Content/NVIDIA/nvidia_logo.png` (added by `Build-DLSS.ps1`, DLSS build only).
- `VehicleDestructionSandbox/Content/Splash/Splash.bmp`, the start-up picture with the same logo (made by `Make-Splash.ps1`, DLSS build only).
- `PLAYER-TERMS.txt`, next to the exe (added by `Build-DLSS.ps1`): the terms for players.
- `Licences/` (added by `Build-DLSS.ps1`): NVIDIA's licence text, `THIRD-PARTY-NOTICES.txt`,
  the DLSS5ForUE5 MIT licence and notice, and the Barlow Condensed font's licence.

## Do not ship or commit

Plugin source, `.lib` files, development (watermarked) DLLs, `.pdb` files, NVIDIA documents, and any
`nvngx_dlssnr.dll`. NVIDIA plugin files never go into Git: the repository is public.

Microsoft's Visual C++ installer (`vc_redist.x64.exe`) is left out too, because its licence isn't settled: Microsoft limits sharing it
to licensed Visual Studio users, under its terms (https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files).
The launchers and release notes link to Microsoft's download instead. Once the licence is settled, add `-prereqs` after `-stage` in
`Build-DLSS.ps1`. The package then holds the installer, and the game's start-up exe offers to run it. `2d3a220` has that version, with
checks that the installer is in the package. Then also let the launcher go on to the exe when the version is too old.

## Credit and conditions

- Attribute the DLSS/NGX SDK and show NVIDIA's marks in the credits, on the splash screen and in any about box.
  The DLSS build does this on its start-up picture and the pause menu's Credits page. It has no about box.
- NVIDIA must approve each use of its marks. On 1 January 2027 the owner confirmed NVIDIA's approval.
- The logo file, and the start-up picture made from it, are kept out of Git. Do not publish a DLSS build until the credits page shows it and the
  build has been tested.
- If modified NVIDIA source is ever distributed, it must carry:
  "This software contains source code provided by NVIDIA Corporation."
- Whoever gets the download must be bound by terms at least as protective of NVIDIA as its licence.
  Do not imply endorsement, and do not put NVIDIA's files under an open-source licence.
- Before a commercial release, notify NVIDIA: https://developer.nvidia.com/sw-notification
- Cloud or Pixel Streaming with DLSS is allowed only on NVIDIA vGPU software: keep DLSS out of the
  streaming build.
- DLSS may be updated over the air; both plugins allow this by default.
