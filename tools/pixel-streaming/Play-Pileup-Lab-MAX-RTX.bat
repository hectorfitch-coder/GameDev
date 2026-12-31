@echo off
setlocal
set "EXE=%~dp0VehicleDestructionSandbox.exe"

if not exist "%EXE%" (
    echo [ERROR] VehicleDestructionSandbox.exe not found next to this script.
    echo Make sure you extracted the whole Pileup-Lab-Win64.zip folder first.
    pause
    exit /b 1
)

echo Launching Pileup Lab - MAX RTX Graphics (DX12, MegaLights, Lumen HWRT, Nanite, VSM, Volumetric Clouds/Fog, TSR upscaling)...
start "" "%EXE%" -dx12 -ResX=1920 -ResY=1080 -ExecCmds="sg.ViewDistanceQuality 3, sg.AntiAliasingQuality 3, r.TSR.History.ScreenPercentage 100, sg.ShadowQuality 3, sg.GlobalIlluminationQuality 3, sg.ReflectionQuality 3, sg.PostProcessQuality 3, sg.TextureQuality 4, sg.EffectsQuality 3, sg.FoliageQuality 3, sg.ShadingQuality 3, r.ScreenPercentage 67, r.MegaLights.Enable 1, r.Lumen.HardwareRayTracing.LightingMode 0, r.MaxAnisotropy 16, r.VolumetricCloud 1, r.VolumetricFog 1, r.Streaming.PoolSize 3000"
exit /b 0
