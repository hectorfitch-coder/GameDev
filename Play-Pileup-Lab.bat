@echo off
setlocal
set "UE_EXE=C:\Users\hecto\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe"
set "UPROJECT=%~dp0ue5\VehicleDestructionSandbox\VehicleDestructionSandbox.uproject"

if not exist "%UE_EXE%" (
    echo [ERROR] Unreal Engine 5.9 not found at: %UE_EXE%
    pause
    exit /b 1
)

echo Launching Pileup Lab in Unreal Engine 5.9 (-dx11)...
echo Once open, click the green Play button (or press Alt+P) to drive!
start "" "%UE_EXE%" "%UPROJECT%" -dx11
