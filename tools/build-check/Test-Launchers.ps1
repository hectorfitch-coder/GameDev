<#
.SYNOPSIS
  Starts a packaged DLSS build with each of its own launchers, runs the shortest speed test, and compares parked traffic drawn the new and old way.
.DESCRIPTION
  Needs exclusive use of the PC. The launchers ask for high settings on DX12, so on a PC without an RTX card this only shows
  that the game starts, takes its settings and writes the speed test's report. Results go in a new folder under dist\checks.
#>
param([Parameter(Mandatory)][string]$BuildDir, [int]$StartSeconds = 75, [int]$SpeedTestSeconds = 600, [string[]]$Only)
$ErrorActionPreference = 'Stop'
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path.TrimEnd('\')
if (Get-Process | Where-Object ProcessName -match '^(UnrealEditor|UnrealPak|ShaderCompileWorker|VehicleDestructionSandbox|(cl|link)$)') { throw 'Unreal, a compile or the game is already running.' }
$Out = (New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot "..\..\dist\checks\$(Get-Date -Format 'yyyyMMdd-HHmmss')-launchers-$(Split-Path $BuildDir -Leaf)")).FullName
$SavedDir = Join-Path $BuildDir 'VehicleDestructionSandbox\Saved'; $Text = @("# Launchers: $(Split-Path $BuildDir -Leaf)", ''); $Failed = 0
$Low = 'sg.ViewDistanceQuality 1,sg.AntiAliasingQuality 0,sg.ShadowQuality 0,sg.PostProcessQuality 0,sg.TextureQuality 1,sg.EffectsQuality 0,' +
    'sg.GlobalIlluminationQuality 1,sg.ReflectionQuality 1,r.ScreenPercentage 75,r.AntiAliasingMethod 2,r.VolumetricCloud 0,r.VolumetricFog 0,r.Streaming.PoolSize 512'
$Mine = { @(Get-Process -Name 'VehicleDestructionSandbox*' -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$BuildDir\", [StringComparison]::OrdinalIgnoreCase) }) }
# Runs one start. Needs = text the log must hold. Until = seconds to let it run; a speed test closes itself.
$Runs = @(
    @{ Id = 'dlss'; Bat = 'Play-Pileup-Lab-DLSS.bat'; Args = ''; Seconds = $StartSeconds; Needs = @('sg.ViewDistanceQuality 1', 'Engine is initialized') }
    @{ Id = 'dlss-safe'; Bat = 'Play-Pileup-Lab-DLSS-Safe.bat'; Args = ''; Seconds = $StartSeconds; Needs = @('-VDSOldCars', 'Engine is initialized') }
    @{ Id = 'speed-test-starts'; Bat = 'Speed-Test.bat'; Args = ''; Seconds = $StartSeconds; Needs = @('-VDSSpeedTest -VDSSpeedTestShot', 'Engine is initialized') }
    @{ Id = 'speed-test-short'; Bat = 'Play-Pileup-Lab-DLSS.bat'; Args = '-VDSSpeedTest -VDSSpeedTestShot -VDSSpeedTestRows=0'; Seconds = $SpeedTestSeconds; Report = $true; Needs = @('Engine is initialized', 'LogExit: Exiting') }
    # Rows 1 and 16 draw parked cars the new way, row 15 the old way. The rest is the same.
    foreach ($Round in 1..3) { @{ Id = "parked-traffic-$Round"; Args = "-dx11 -windowed -ResX=1280 -ResY=720 -unattended -nosplash -VDSSpeedTest -VDSSpeedTestShot -VDSSpeedTestKeepSettings -VDSSpeedTestRows=1,15,16 -ExecCmds=`"$Low`""; Seconds = 240; Report = $true; Needs = @('Engine is initialized', 'LogExit: Exiting') } }
) | Where-Object { -not $Only -or $_.Id -in $Only }
foreach ($Run in $Runs) {
    $Began = Get-Date; $Ready = $null
    if ($Run.Bat) { Start-Process cmd.exe -ArgumentList "/c `"`"$BuildDir\$($Run.Bat)`" $($Run.Args) < nul`"" -WorkingDirectory $BuildDir -WindowStyle Hidden | Out-Null }
    else { Start-Process (Join-Path $BuildDir 'VehicleDestructionSandbox.exe') -ArgumentList $Run.Args | Out-Null }
    do { Start-Sleep 1; $Age = ((Get-Date) - $Began).TotalSeconds; $Running = & $Mine } while (($Running.Count -or $Age -lt 15) -and $Age -lt $Run.Seconds)
    $Early = -not $Running.Count -and -not $Run.Report
    if ($Running.Count) {
        $Running | ForEach-Object { $_.CloseMainWindow() | Out-Null }; $Wait = Get-Date
        while (@(& $Mine).Count -and ((Get-Date) - $Wait).TotalSeconds -lt 30) { Start-Sleep 1 }
        & $Mine | Stop-Process -Force; Start-Sleep 2
    }
    $Source = Get-ChildItem "$SavedDir\Logs" -Filter '*.log' -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $Began -and $_.Name -notmatch 'backup' } | Sort-Object LastWriteTime | Select-Object -Last 1
    $Lines = @(); if ($Source) { Copy-Item -LiteralPath $Source.FullName "$Out\$($Run.Id).log"; $Lines = [IO.File]::ReadAllLines("$Out\$($Run.Id).log") }
    $Missing = @($Run.Needs | Where-Object { $Need = $_; -not ($Lines | Where-Object { $_.Contains($Need) } | Select-Object -First 1) })
    $Errors = @($Lines | Where-Object { $_ -match ': (Error|Fatal|Critical): |Ensure condition failed|=== Critical error' -and $_ -notmatch 'Failed to initialize Streamline' } | ForEach-Object { $_ -replace '^\[.*?\]\[.*?\]' } | Select-Object -Unique -First 10)
    $Files = @(); if ($Run.Report) { $Files = @(Get-ChildItem "$SavedDir\SpeedTest" -File -ErrorAction SilentlyContinue | Where-Object LastWriteTime -ge $Began); $Files | ForEach-Object { Copy-Item -LiteralPath $_.FullName "$Out\$($Run.Id)-$($_.Name)" } }
    $NoReport = $Run.Report -and -not ($Files | Where-Object Extension -eq '.txt' | Where-Object { (Get-Content -LiteralPath $_.FullName -Raw) -notmatch 'Not finished|Stopped early' })
    $Passed = -not $Missing.Count -and -not $Errors.Count -and -not $Early -and -not $NoReport; if (-not $Passed) { $Failed++ }
    $Text += "## $($Run.Id): $(if ($Passed) { 'passed' } else { 'FAILED' }) in $([int]$Age) s", ''
    if ($Early) { $Text += '- The game closed by itself.' }
    if ($NoReport) { $Text += '- No finished speed test report was written.' }
    $Text += @($Missing | ForEach-Object { "- Not in the log: $_" }) + @($Errors | ForEach-Object { "- ERROR $_" })
    if ($Files) { $Text += "- Files: $($Files.Name -join ', ')", ''; $Files | Where-Object Extension -eq '.txt' | ForEach-Object { $Text += '```', (Get-Content -LiteralPath $_.FullName -Raw).TrimEnd(), '```' } }
    $Text += ''; $Text | Set-Content -LiteralPath "$Out\summary.md" -Encoding utf8
}
$Text; Write-Host "Results: $Out"
if ($Failed) { exit 1 }
