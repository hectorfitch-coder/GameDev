@echo off
setlocal
set "EXE_LOCAL=%~dp0VehicleDestructionSandbox.exe"
set "EXE0=%~dp0dist\Win64-DLSS\VehicleDestructionSandbox.exe"
set "EXE1=%~dp0dist\Win64-DLSS\Windows\VehicleDestructionSandbox.exe"
set "EXE2=%~dp0dist\Win64-DLSS\WindowsNoEditor\VehicleDestructionSandbox.exe"
set "TARGET_EXE="

if exist "%EXE_LOCAL%" set "TARGET_EXE=%EXE_LOCAL%"
if not defined TARGET_EXE if exist "%EXE0%" set "TARGET_EXE=%EXE0%"
if not defined TARGET_EXE if exist "%EXE1%" set "TARGET_EXE=%EXE1%"
if not defined TARGET_EXE if exist "%EXE2%" set "TARGET_EXE=%EXE2%"

if not defined TARGET_EXE (
    echo [ERROR] Packaged Pileup Lab build not found next to this script or under dist\Win64-DLSS\.
    echo Run tools\dlss\Setup-DLSS.ps1 and then tools\dlss\Build-DLSS.ps1 first.
    pause
    exit /b 1
)

rem The game's start-up exe closes without this Visual C++ version or later. Say so in plain words first. This only reads the registry.
set "REG_EXE=%SystemRoot%\System32\reg.exe"
set "VC_KEY=HKLM\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64"
set /a VC_Major=0, VC_Minor=0, VC_Bld=0
for %%N in (Major Minor Bld) do for /f "tokens=3" %%V in ('%REG_EXE% query "%VC_KEY%" /v %%N /reg:64 2^>nul') do set /a "VC_%%N=%%V" 2>nul
set /a "VC_NUMBER=VC_Major*10000000+VC_Minor*100000+VC_Bld"
if %VC_NUMBER% GEQ 145035719 goto :launch
set "VC_FOUND=%VC_Major%.%VC_Minor%.%VC_Bld%"
if %VC_NUMBER% GTR 0 goto :needs_vc
set "VC_FOUND=none"
set "REG_WORKS="
for /f "tokens=3" %%V in ('%REG_EXE% query "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion" /v ProgramFilesDir /reg:64 2^>nul') do set "REG_WORKS=1"
if defined REG_WORKS goto :needs_vc
echo [WARNING] Could not check the Microsoft Visual C++ version, so starting anyway.
echo If the game says a component is required, install it from https://aka.ms/vc14/vc_redist.x64.exe
goto :launch

:needs_vc
echo.
echo Pileup Lab needs a newer Microsoft Visual C++ Redistributable, x64, before it can start.
echo   Needed: 14.50.35719 or later
echo   Found:  %VC_FOUND%
echo Get it from Microsoft: https://aka.ms/vc14/vc_redist.x64.exe
echo Install it, then start the game again.
echo.
pause
exit /b 1

:launch
echo Launching Pileup Lab DLSS test build (DX12, RTX card needed; F8 DLSS, F10 NR)...
start "" "%TARGET_EXE%" -dx12 -ResX=1920 -ResY=1080 -ExecCmds="sg.ViewDistanceQuality 1, sg.AntiAliasingQuality 3, r.TSR.History.ScreenPercentage 100, sg.ShadowQuality 2, sg.GlobalIlluminationQuality 2, sg.ReflectionQuality 2, sg.PostProcessQuality 3, sg.TextureQuality 4, sg.EffectsQuality 3, sg.FoliageQuality 3, sg.ShadingQuality 3, r.ScreenPercentage 67, r.Lumen.HardwareRayTracing.LightingMode 0, r.MaxAnisotropy 16, r.VolumetricCloud 1, r.VolumetricFog 1, r.VolumetricFog.GridPixelSize 16, r.VolumetricFog.GridSizeZ 64, r.Streaming.PoolSize 3000, r.NGX.DLSS.Enable 1, r.Streamline.DLSSG.Enable 2, r.Streamline.DLSSG.CheckStatusPerFrame 0, t.Streamline.Reflex.Enable 1, r.DLSS5.Enable 0" %*
exit /b 0
