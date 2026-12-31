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

echo Launching Pileup Lab DLSS test build (DX12, RTX card needed; F8 DLSS, F10 NR)...
start "" "%TARGET_EXE%" -dx12 -ResX=1920 -ResY=1080 -ExecCmds="sg.ViewDistanceQuality 3, sg.AntiAliasingQuality 3, r.TSR.History.ScreenPercentage 100, sg.ShadowQuality 2, sg.GlobalIlluminationQuality 2, sg.ReflectionQuality 2, sg.PostProcessQuality 3, sg.TextureQuality 4, sg.EffectsQuality 3, sg.FoliageQuality 3, sg.ShadingQuality 3, r.ScreenPercentage 67, r.MegaLights.Enable 1, r.Lumen.HardwareRayTracing.LightingMode 0, r.MaxAnisotropy 16, r.VolumetricCloud 1, r.VolumetricFog 1, r.VolumetricFog.GridPixelSize 16, r.VolumetricFog.GridSizeZ 64, r.Streaming.PoolSize 3000, r.NGX.DLSS.Enable 1, r.Streamline.DLSSG.Enable 2, r.Streamline.DLSSG.CheckStatusPerFrame 0, t.Streamline.Reflex.Enable 1, r.DLSS5.Enable 0" %*
exit /b 0
