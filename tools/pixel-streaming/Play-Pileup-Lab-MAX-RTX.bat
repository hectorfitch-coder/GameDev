@echo off
setlocal
set "EXE=%~dp0VehicleDestructionSandbox.exe"

if not exist "%EXE%" (
    echo [ERROR] VehicleDestructionSandbox.exe not found next to this script.
    echo Make sure you extracted the whole Pileup-Lab-Win64.zip folder first.
    pause
    exit /b 1
)

echo Launching Pileup Lab - MAX RTX Graphics (DX12, MegaLights, Lumen HWRT Hit Lighting, Nanite, VSM, Volumetric Clouds/Fog, Cinematic TSR)...
start "" "%EXE%" -dx12 -ResX=1920 -ResY=1080 -ExecCmds="sg.ViewDistanceQuality 4, sg.AntiAliasingQuality 4, sg.ShadowQuality 4, sg.GlobalIlluminationQuality 4, sg.ReflectionQuality 4, sg.PostProcessQuality 4, sg.TextureQuality 4, sg.EffectsQuality 4, sg.FoliageQuality 4, sg.ShadingQuality 4, r.ScreenPercentage 100, r.MegaLights.Enable 1, r.Lumen.HardwareRayTracing.LightingMode 2, r.MaxAnisotropy 16, r.VolumetricCloud 1, r.VolumetricFog 1, r.Streaming.PoolSize 6144"
exit /b 0
