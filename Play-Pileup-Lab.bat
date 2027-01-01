@echo off
setlocal
set "UE_EXE=C:\Users\hecto\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%UE_EXE%" set "UE_EXE=%ProgramFiles%\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
rem DX11 is only for the ARM laptop. Other PCs use the project default, DX12.
set "RHI="
if /i "%PROCESSOR_ARCHITECTURE%"=="ARM64" set "RHI=-dx11"
set "UPROJECT=%~dp0ue5\VehicleDestructionSandbox\VehicleDestructionSandbox.uproject"

if not exist "%UE_EXE%" (
    echo [ERROR] Unreal Engine 5.9 not found at: %UE_EXE%
    pause
    exit /b 1
)

echo Launching Pileup Lab in Unreal Engine 5.9 %RHI%...
echo Once open, click the green Play button (or press Alt+P) to drive!
start "" "%UE_EXE%" "%UPROJECT%" %RHI% %*
