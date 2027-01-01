<#
.SYNOPSIS
  Starts a packaged build as a player would, goes to the Highway Pile-up, saves the scene with F5 and loads it with F9.
.DESCRIPTION
  Needs exclusive use of the PC, and nobody at the keyboard. Fails if the picture changes when saving (F5 once turned it
  green), if no file is saved, or if loading does not bring the same picture back. Pictures and summary.md go in a new
  folder under dist\checks.
#>
param([Parameter(Mandatory)][string]$BuildDir)
$ErrorActionPreference = 'Stop'
. $PSScriptRoot\Window.ps1
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path.TrimEnd('\')
if (Get-Process | Where-Object ProcessName -match '^(UnrealEditor|UnrealPak|ShaderCompileWorker|VehicleDestructionSandbox|(cl|link)$)') { throw 'Unreal, a compile or the game is already running.' }
$Out = (New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot "..\..\dist\checks\$(Get-Date -Format 'yyyyMMdd-HHmmss')-scene-$(Split-Path $BuildDir -Leaf)")).FullName
$Low = 'sg.ViewDistanceQuality 1,sg.AntiAliasingQuality 0,sg.ShadowQuality 0,sg.PostProcessQuality 0,sg.TextureQuality 1,sg.EffectsQuality 0,' +
    'sg.GlobalIlluminationQuality 1,sg.ReflectionQuality 1,r.ScreenPercentage 75,r.AntiAliasingMethod 2,r.VolumetricCloud 0,r.VolumetricFog 0,r.Streaming.PoolSize 512'
$Log = "$Out\scene.log"; $Saved = Join-Path $BuildDir 'VehicleDestructionSandbox\Saved\Scenarios\quick.json'; $Problems = @(); $Notes = @()
$Mine = { @(Get-Process -Name 'VehicleDestructionSandbox*' -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$BuildDir\", [StringComparison]::OrdinalIgnoreCase) }) }
$Began = Get-Date
Start-Process (Join-Path $BuildDir 'VehicleDestructionSandbox.exe') -ArgumentList "-dx11 -windowed -ResX=1280 -ResY=720 -unattended -nosplash -VDSNoMenu -abslog=`"$Log`" -ExecCmds=`"$Low`"" | Out-Null
try {
    do { Start-Sleep 1 } until (((Test-Path -LiteralPath $Log) -and (Select-String -LiteralPath $Log -SimpleMatch 'Engine is initialized' -Quiet)) -or ((Get-Date) - $Began).TotalSeconds -gt 120)
    Start-Sleep 12
    $Window = (& $Mine | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1).MainWindowHandle
    if (-not $Window) { throw 'The game window did not open.' }
    $Shot = { param($Name) if (-not (Save-Window $Window "$Out\$Name.png")) { throw "No picture: $Name." } }
    # The first start of a new package prepares its shaders for up to a minute and shows nothing until then.
    while (-not (Save-Window $Window "$Out\1-start.png") -and ((Get-Date) - $Began).TotalSeconds -lt 120) { Start-Sleep 3 }
    Start-Sleep 10; & $Shot '1-start'
    Send-Key $Window 0x47; Start-Sleep 4; Send-Key $Window 0x47; Start-Sleep 8 # G twice: T-bone, slip road, Highway Pile-up
    & $Shot '2-highway-pileup'
    Send-Key $Window 0x74; Start-Sleep 3; & $Shot '3-after-saving'
    if (-not (Test-Path -LiteralPath $Saved) -or (Get-Item -LiteralPath $Saved).LastWriteTime -lt $Began) { $Problems += 'F5 saved no file.' }
    Send-Key $Window 0x47; Start-Sleep 5; Send-Key $Window 0x4C; Start-Sleep 8; & $Shot '4-changed' # another layout and time of day
    Send-Key $Window 0x78; Start-Sleep 8; & $Shot '5-after-loading'
    Send-Key $Window 0x0D; Start-Sleep 2; & $Shot '6-driving'
    $Moved = Compare-Picture "$Out\1-start.png" "$Out\2-highway-pileup.png"; $Save = Compare-Picture "$Out\2-highway-pileup.png" "$Out\3-after-saving.png"
    $Away = Compare-Picture "$Out\3-after-saving.png" "$Out\4-changed.png"; $Load = Compare-Picture "$Out\2-highway-pileup.png" "$Out\5-after-loading.png"
    $Notes += "Picture change (0 same, 1 opposite): changing layout $Moved, saving $Save, changing layout and time $Away, loading $Load"
    if ($Moved -lt 0.01) { $Problems += 'The G key changed nothing, so the keys may not be reaching the game.' }
    if ($Save -gt 0.06) { $Problems += 'The picture changed when saving.' }
    if ($Away -lt 0.06) { $Problems += 'Changing the layout and time of day hardly changed the picture, so loading was not really tested.' }
    if ($Load -gt 0.06) { $Problems += 'Loading did not bring the same picture back.' }
} catch { $Problems += "$_" } finally {
    & $Mine | ForEach-Object { $_.CloseMainWindow() | Out-Null }; $Wait = Get-Date
    while (@(& $Mine).Count -and ((Get-Date) - $Wait).TotalSeconds -lt 20) { Start-Sleep 1 }
    & $Mine | Stop-Process -Force
}
$Text = @("# Save and load: $(Split-Path $BuildDir -Leaf) $(if ($Problems) { 'FAILED' } else { 'passed' })", '') + @($Notes + $Problems | ForEach-Object { "- $_" })
$Text | Set-Content -LiteralPath "$Out\summary.md" -Encoding utf8
$Text; Write-Host "Results: $Out"
if ($Problems) { exit 1 }
