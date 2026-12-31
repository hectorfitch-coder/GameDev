@echo off
setlocal
set "UE_CMD=C:\Users\hecto\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "UPROJECT=%~dp0ue5\VehicleDestructionSandbox\VehicleDestructionSandbox.uproject"
set "SCRIPT=%~dp0tools\assets\wire_city_sample_vehicles.py"

if not exist "%UE_CMD%" (
    echo ERROR: UnrealEditor-Cmd.exe not found at "%UE_CMD%"
    pause
    exit /b 1
)

echo === Pileup Lab: Auto-Wiring City Sample / Fab Vehicle Meshes ===
"%UE_CMD%" "%UPROJECT%" -ExecutePythonScript="%SCRIPT%" -unattended -nop4 -nosplash -dx11 -AllowCommandletRendering -stdout -FullStdOutLogOutput
echo.
if errorlevel 1 (
    echo Wire script reported an error. Review output above.
) else (
    echo Done! If meshes were wired, tell Antigravity "cook" or press Play in Play-Pileup-Lab.bat.
)
pause
