# Optional DLSS test build (RTX 50-series, Windows x64)

The normal game does not use any of this.

1. Download NVIDIA's "DLSS 4.5 Plugin 8.9.1" zip for UE 5.9 from NVIDIA's developer site.
2. `pwsh tools\dlss\Setup-DLSS.ps1 -Zip <path to the zip>`
3. `pwsh tools\dlss\Build-DLSS.ps1`. Each run makes a new folder, `dist\Win64-DLSS-<date>-<time>`.
4. Run the `Play-Pileup-Lab-DLSS.bat` in that folder.

To play on another PC, copy the whole folder that holds the packaged `VehicleDestructionSandbox.exe` and the
copy of `Play-Pileup-Lab-DLSS.bat` next to it, then run that copy. Starting the exe directly leaves DLSS off.

`Speed-Test.bat`, in the same folder, measures the game on that PC in ten to fifteen minutes with nobody at the controls:
the cost of each graphics setting, then a crash into 30 cars. It opens the folder with the results and pictures to send back.

If cars are missing or look wrong, start `Play-Pileup-Lab-DLSS-Safe.bat` instead: it draws every car the older, slower way.

In game: **F8** switches DLSS, frame generation and Reflex together; **F10** asks for Neural Rendering.
The top-left card says what is really on, or why not. `-slno` on the command line turns Streamline off.

Needs the Microsoft Visual C++ Redistributable (x64) 14.50.35719 or later: https://aka.ms/vc14/vc_redist.x64.exe. The launchers
check this and say what to do if it is missing or older. They install nothing. `tools\build-check\Test-VcCheck.ps1` tests the check.

Needs Windows 10 20H1 or later, NVIDIA driver 536.99 or later, and hardware GPU scheduling on for frame
generation (which also needs the window to have focus).

**Neural Rendering does not work, on purpose.** NVIDIA has not released its runtime or published its
feature name and parameters. The HUD says it is waiting for NVIDIA's release. Do not add a
`nvngx_dlssnr.dll` from anywhere else.

Licence and shipping rules: `LICENSING.md`. Start release notes from `RELEASE-NOTES-TEMPLATE.md`.
