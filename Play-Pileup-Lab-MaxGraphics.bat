@echo off
setlocal
set "EXE_LOCAL=%~dp0VehicleDestructionSandbox.exe"
set "EXE0=%~dp0dist\Win64\VehicleDestructionSandbox.exe"
set "EXE1=%~dp0dist\Win64\Windows\VehicleDestructionSandbox.exe"
set "EXE2=%~dp0dist\Win64\WindowsNoEditor\VehicleDestructionSandbox.exe"
set "TARGET_EXE="

if exist "%EXE_LOCAL%" set "TARGET_EXE=%EXE_LOCAL%"
if not defined TARGET_EXE if exist "%EXE0%" set "TARGET_EXE=%EXE0%"
if not defined TARGET_EXE if exist "%EXE1%" set "TARGET_EXE=%EXE1%"
if not defined TARGET_EXE if exist "%EXE2%" set "TARGET_EXE=%EXE2%"

if not defined TARGET_EXE (
    echo [ERROR] Packaged Pileup Lab build not found next to this script or under dist\Win64\.
    echo Run BuildCookRun Win64 Development first to create dist\Win64\VehicleDestructionSandbox.exe.
    pause
    exit /b 1
)

echo Launching Pileup Lab MaxGraphics (DX12 SM6, Lumen HWRT, Nanite, 1920x1080)...
start "" "%TARGET_EXE%" -dx12 -ResX=1920 -ResY=1080 -ExecCmds="sg.ViewDistanceQuality 4,sg.AntiAliasingQuality 4,sg.ShadowQuality 4,sg.GlobalIlluminationQuality 4,sg.ReflectionQuality 4,sg.PostProcessQuality 4,sg.TextureQuality 4,sg.EffectsQuality 4"
exit /b 0
