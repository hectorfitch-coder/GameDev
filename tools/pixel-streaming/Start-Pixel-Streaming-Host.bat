@echo off
setlocal
set "SCRIPT_DIR=%~dp0"
set "ROOT=%~dp0..\.."
set "GAME_EXE=%~1"

if not defined GAME_EXE if exist "%SCRIPT_DIR%VehicleDestructionSandbox.exe" set "GAME_EXE=%SCRIPT_DIR%VehicleDestructionSandbox.exe"
if not defined GAME_EXE if exist "%ROOT%\dist\Win64\VehicleDestructionSandbox.exe" set "GAME_EXE=%ROOT%\dist\Win64\VehicleDestructionSandbox.exe"
if not defined GAME_EXE if exist "%ROOT%\dist\Win64\Windows\VehicleDestructionSandbox.exe" set "GAME_EXE=%ROOT%\dist\Win64\Windows\VehicleDestructionSandbox.exe"
if not defined GAME_EXE if exist "%ROOT%\dist\Win64\WindowsNoEditor\VehicleDestructionSandbox.exe" set "GAME_EXE=%ROOT%\dist\Win64\WindowsNoEditor\VehicleDestructionSandbox.exe"

if not defined GAME_EXE goto :missing_exe
if not exist "%GAME_EXE%" goto :missing_exe

set "SIGNALLING_REL=SignallingWebServer\platform_scripts\cmd\Start_SignallingServer.ps1"
set "PS_DIR=%SCRIPT_DIR%PixelStreamingInfrastructure"
if exist "%PS_DIR%\%SIGNALLING_REL%" goto :found_ps
if exist "%ROOT%\tools\pixel-streaming\PixelStreamingInfrastructure\%SIGNALLING_REL%" set "PS_DIR=%ROOT%\tools\pixel-streaming\PixelStreamingInfrastructure"
if exist "%PS_DIR%\%SIGNALLING_REL%" goto :found_ps
if exist "%SCRIPT_DIR%..\..\..\tools\pixel-streaming\PixelStreamingInfrastructure\%SIGNALLING_REL%" set "PS_DIR=%SCRIPT_DIR%..\..\..\tools\pixel-streaming\PixelStreamingInfrastructure"

:found_ps
set "SIGNALLING=%PS_DIR%\%SIGNALLING_REL%"
if not exist "%SIGNALLING%" goto :no_signalling

set "PS_CMD=pwsh"
where pwsh >nul 2>&1
if errorlevel 1 set "PS_CMD=powershell"

echo Starting Epic Pixel Streaming Signalling Server (port 80 / streamer 8888)...
start "Pileup Lab Signalling Server" %PS_CMD% -NoExit -File "%SIGNALLING%"
timeout /t 4 /nobreak >nul
goto :launch

:no_signalling
echo [INFO] Epic PixelStreamingInfrastructure (MIT) not found next to this script or in tools\pixel-streaming\.
echo To set up on this GPU host, run:
echo   git clone https://github.com/EpicGames/PixelStreamingInfrastructure.git "%PS_DIR%"
echo   pwsh -File "%SIGNALLING%"
echo.
echo Launching Pileup Lab expecting an existing signalling server at ws://127.0.0.1:8888...

:launch
echo Launching Pileup Lab as MAX RTX Pixel Streaming host (-dx12 -RenderOffscreen)...
start "Pileup Lab Streamer" "%GAME_EXE%" -dx12 -PixelStreamingURL=ws://127.0.0.1:8888 -RenderOffscreen -ResX=1920 -ResY=1080 -AudioMixer -PixelStreamingEncoderCodec=H264 -ExecCmds="sg.ViewDistanceQuality 3, sg.AntiAliasingQuality 3, r.TSR.History.ScreenPercentage 100, sg.ShadowQuality 3, sg.GlobalIlluminationQuality 3, sg.ReflectionQuality 3, sg.PostProcessQuality 3, sg.TextureQuality 4, sg.EffectsQuality 3, sg.FoliageQuality 3, sg.ShadingQuality 3, r.ScreenPercentage 67, r.MegaLights.Enable 1, r.Lumen.HardwareRayTracing.LightingMode 0, r.MaxAnisotropy 16, r.VolumetricCloud 1, r.VolumetricFog 1, r.Streaming.PoolSize 3000"
echo.
echo Open http://localhost (or http://^<host-tailscale-ip^>) in Chrome/Edge to play!
exit /b 0

:missing_exe
echo [ERROR] Packaged VehicleDestructionSandbox.exe not found.
echo Copy this script beside VehicleDestructionSandbox.exe, run it from tools\pixel-streaming\ inside the repo, or pass the .exe path as argument 1.
pause
exit /b 1
