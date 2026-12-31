@echo off
setlocal
set "EXE0=%~dp0dist\Win64\VehicleDestructionSandbox.exe"
set "EXE1=%~dp0dist\Win64\Windows\VehicleDestructionSandbox.exe"
set "EXE2=%~dp0dist\Win64\WindowsNoEditor\VehicleDestructionSandbox.exe"
set "TARGET_EXE="

if exist "%EXE0%" set "TARGET_EXE=%EXE0%"
if not defined TARGET_EXE if exist "%EXE1%" set "TARGET_EXE=%EXE1%"
if not defined TARGET_EXE if exist "%EXE2%" set "TARGET_EXE=%EXE2%"

if not defined TARGET_EXE (
    echo [ERROR] Packaged Pileup Lab build not found under dist\Win64\.
    echo Run BuildCookRun Win64 Development first to create dist\Win64\VehicleDestructionSandbox.exe.
    pause
    exit /b 1
)

echo Launching Pileup Lab Standalone (Editor-free, low-spec -dx11 for Snapdragon X)...
start "" "%TARGET_EXE%" -dx11 -Windowed -ResX=1280 -ResY=720 -ExecCmds="sg.ViewDistanceQuality 1, sg.AntiAliasingQuality 0, sg.ShadowQuality 0, sg.PostProcessQuality 0, sg.TextureQuality 1, sg.EffectsQuality 0, r.ScreenPercentage 75, r.MegaLights.Enable 0, r.VolumetricCloud 0, r.VolumetricFog 0, r.Streaming.PoolSize 512, sg.GlobalIlluminationQuality 1, sg.ReflectionQuality 1, sg.ShadingQuality 1, r.AntiAliasingMethod 2, r.MaxAnisotropy 4, r.VT.MaxAnisotropy 4"
exit /b 0
