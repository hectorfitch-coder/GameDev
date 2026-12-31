<#
.SYNOPSIS
  Runs the same three crashes in a packaged build and writes one results file, so that builds can be compared.
.DESCRIPTION
  Tests: destructible SUV from outside, the same from the driver's seat, and the SUV with the game's ordinary damage.
  Each runs with nitro, and without it if the build understands -VDSNoNitro.
  Needs exclusive use of the PC: it stops if Unreal or the game is already running.

  Test-Build.ps1 -BuildDir dist\Win64-DLSS -Name dlss-suv-test-1
  Test-Build.ps1 -BuildDir dist\Win64-DLSS-20270101-0100 -Baseline <results.json of dlss-suv-test-1>
  Test-Build.ps1 -ReadOnly <results folder>     reads the logs again without starting the game
#>
param(
    [string]$BuildDir,
    [string]$Name,
    [string]$OutRoot = (Join-Path $PSScriptRoot '..\..\dist\checks'),
    [string]$Baseline,
    [int]$Repeat = 1,
    [int]$TimeoutSeconds = 240,
    [string]$ReadOnly
)
$ErrorActionPreference = 'Stop'
$Inv = [Globalization.CultureInfo]::InvariantCulture

# Fixed settings: changing any of these makes older results useless for comparison.
$Settings = '-dx11 -windowed -ResX=1280 -ResY=720 -VDSAutoShowcase -unattended -nosplash'
$Commands = 'sg.ViewDistanceQuality 1,sg.AntiAliasingQuality 0,sg.ShadowQuality 0,sg.PostProcessQuality 0,sg.TextureQuality 1,' +
    'sg.EffectsQuality 0,sg.GlobalIlluminationQuality 1,sg.ReflectionQuality 1,r.ScreenPercentage 75,r.VolumetricCloud 0,' +
    'r.VolumetricFog 0,r.Streaming.PoolSize 512,csv.CompressionMode 0,csv.ContinuousWrites 1,csvprofile start'
$Tests = [ordered]@{
    suv_outside = '-VDSSoftSUVTest'
    suv_seat    = '-VDSSoftSUVTest -VDSFirstPersonTest'
    ordinary    = ''
}

function Get-Stamp([string]$Line) {
    if ($Line -match '^\[(\d{4}\.\d\d\.\d\d-\d\d\.\d\d\.\d\d:\d{3})\]\[\s*(\d+)\]') {
        [pscustomobject]@{ Time = [datetime]::ParseExact($Matches[1], 'yyyy.MM.dd-HH.mm.ss:fff', $Inv); Frame = [int]$Matches[2] }
    }
}

# Frame times in ms from Unreal's CSV profiler. The game can close before the last rows are written, so the count is reported.
function Read-FrameTimes([string]$Path) {
    $Column = -1
    foreach ($Line in [IO.File]::ReadLines($Path)) {
        $Cells = $Line.Split(',')
        if ($Column -lt 0) { $Column = [Array]::IndexOf($Cells, 'FrameTime'); if ($Column -lt 0) { return }; continue }
        $Value = 0.0
        if ($Cells.Count -gt $Column -and [double]::TryParse($Cells[$Column], 'Float', $Inv, [ref]$Value) -and $Value -gt 0) { $Value }
    }
}

function Read-Run([string]$Dir, [string]$Id) {
    $R = [ordered]@{ id = $Id; status = 'no log'; avgFrameMs = $null; worstFrameMs = $null; p95FrameMs = $null; avgFps = $null
        frameSource = $null; framesMeasured = 0; speedBeforeImpactKmh = $null; impactSpeedKmh = $null; vehiclesHit = $null
        looseParts = $null; glass = $null; damageValue = $null; screenshots = 0; errors = @(); warnings = 0; nitroOff = $false }
    $R.screenshots = @(Get-ChildItem $Dir -Filter "$Id-VDS_QA_*.png" -ErrorAction SilentlyContinue).Count
    $Log = Join-Path $Dir "$Id.log"
    if (-not (Test-Path -LiteralPath $Log)) { return [pscustomobject]$R }
    $Lines = [IO.File]::ReadAllLines($Log)
    $Find = { param($Text) $Lines | Where-Object { $_.Contains($Text) } | Select-Object -First 1 }
    $Start = Get-Stamp (& $Find 'Launching Driving Time'); $End = Get-Stamp (& $Find 'Shot 4/4')
    $Done = & $Find 'All 4 shots captured'; $Exit = & $Find 'LogExit: Exiting.'
    $R.status = if ($Done -and $Exit) { 'closed normally' } elseif ($Done) { 'finished, but did not close normally' } else { 'did not finish' }
    if ((& $Find 'Shot 2/4') -match 'Speed=([\d.]+)') { $R.speedBeforeImpactKmh = [double]$Matches[1] }
    if ((& $Find '[VDSCrashTest]') -match 'ImpactKmh=([\d.]+)') { $R.impactSpeedKmh = [double]$Matches[1] }
    $R.nitroOff = [bool](& $Find '[VDSCrashTest] Nitro=off')
    if ((& $Find 'Final Damage Summary') -match 'Value=\D*([\d.]+).*VehiclesHit=(\d+) Parts=(\d+) Glass=(\d+)') {
        $R.damageValue = [double]$Matches[1]; $R.vehiclesHit = [int]$Matches[2]; $R.looseParts = [int]$Matches[3]; $R.glass = [int]$Matches[4]
    }
    # Streamline cannot start without an NVIDIA card, so that one error is expected on other PCs.
    $R.errors = @($Lines | Where-Object { $_ -match ': (Error|Fatal|Critical): |Ensure condition failed|=== Critical error' -and $_ -notmatch 'Failed to initialize Streamline' } |
        ForEach-Object { $_ -replace '^\[.*?\]\[.*?\]' } | Select-Object -Unique -First 20)
    $R.warnings = @($Lines | Where-Object { $_ -match ': Warning: ' }).Count

    if ($Start -and $End) {
        $Csv = Join-Path $Dir "$Id.csv"; $Capture = Get-Stamp (& $Find 'LogCsvProfiler: Display: Capture started')
        $Window = @()
        if ($Capture -and (Test-Path -LiteralPath $Csv)) {
            $Shots = @($Lines | Where-Object { $_ -match 'Shot [1-4]/4' } | ForEach-Object { (Get-Stamp $_).Time })
            $At = $Capture.Time; $Skip = 0
            $Window = @(foreach ($Ms in @(Read-FrameTimes $Csv)) {
                $From = $At; $At = $At.AddMilliseconds($Ms)
                # Saving a screenshot stalls the game: leave out the frame that asked for it and the two after it.
                if (@($Shots | Where-Object { $_ -ge $From -and $_ -lt $At }).Count) { $Skip = 3 }
                if ($Skip -gt 0) { $Skip--; continue }
                if ($From -ge $Start.Time -and $At -le $End.Time) { $Ms }
            })
        }
        if ($Window.Count -ge 5) {
            $Sorted = @($Window | Sort-Object); $Average = ($Window | Measure-Object -Average).Average
            $R.frameSource = 'profiler, without screenshot stalls'; $R.framesMeasured = $Window.Count
            $R.avgFrameMs = [math]::Round($Average, 1); $R.worstFrameMs = [math]::Round($Sorted[-1], 1)
            $R.p95FrameMs = [math]::Round($Sorted[[math]::Ceiling($Sorted.Count * 0.95) - 1], 1)
        } else {
            # The log counts frames to 999 and starts again.
            $Frames = ($End.Frame - $Start.Frame + 1000) % 1000
            $R.frameSource = 'log, with screenshot stalls'; $R.framesMeasured = $Frames
            if ($Frames) { $R.avgFrameMs = [math]::Round(($End.Time - $Start.Time).TotalMilliseconds / $Frames, 1) }
        }
        if ($R.avgFrameMs) { $R.avgFps = [math]::Round(1000 / $R.avgFrameMs, 1) }
    }
    [pscustomobject]$R
}

function Test-ExeHasText([string]$Path, [string]$Text) {
    $Latin = [Text.Encoding]::Latin1; $Needle = $Latin.GetString([Text.Encoding]::Unicode.GetBytes($Text))
    $Stream = [IO.File]::OpenRead($Path); $Buffer = [byte[]]::new(16MB); $Tail = ''
    try {
        while (($Read = $Stream.Read($Buffer, 0, $Buffer.Length)) -gt 0) {
            $Chunk = $Tail + $Latin.GetString($Buffer, 0, $Read)
            if ($Chunk.Contains($Needle, [StringComparison]::Ordinal)) { return $true }
            $Tail = $Chunk.Substring([math]::Max(0, $Chunk.Length - $Needle.Length))
        }
        $false
    } finally { $Stream.Dispose() }
}

$GameProcess = 'VehicleDestructionSandbox*'
if ($ReadOnly) {
    $Out = (Resolve-Path -LiteralPath $ReadOnly).Path
    $Old = Join-Path $Out 'results.json'
    $Meta = if (Test-Path -LiteralPath $Old) { Get-Content -LiteralPath $Old -Raw | ConvertFrom-Json } else { $null }
    if (-not $Name) { $Name = if ($Meta) { $Meta.name } else { Split-Path $Out -Leaf } }
    $Ids = @(Get-ChildItem -LiteralPath $Out -Filter '*.log' | Sort-Object Name | ForEach-Object BaseName)
    $NoNitro = if ($Meta) { $Meta.nitroOffSupported } else { $null }
} else {
    if (-not $BuildDir) { throw 'Give -BuildDir, or -ReadOnly to read old results again.' }
    if (Get-Process | Where-Object ProcessName -match '^(UnrealEditor|UnrealPak|ShaderCompileWorker|VehicleDestructionSandbox|(cl|link)$)') { throw 'Unreal, a compile or the game is already running. Only one at a time.' }
    $BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path
    $Exe = Join-Path $BuildDir 'VehicleDestructionSandbox.exe'
    $Game = Join-Path $BuildDir 'VehicleDestructionSandbox\Binaries\Win64\VehicleDestructionSandbox.exe'
    $Saved = Join-Path $BuildDir 'VehicleDestructionSandbox\Saved'
    if (-not $Name) { $Name = Split-Path $BuildDir -Leaf }
    $Out = Join-Path $OutRoot "$(Get-Date -Format 'yyyyMMdd-HHmmss')-$Name"
    New-Item -ItemType Directory -Path $Out -Force | Out-Null
    $Out = (Resolve-Path -LiteralPath $Out).Path
    $NoNitro = Test-ExeHasText $Game 'VDSNoNitro'
    $Ids = @()
    foreach ($Round in 1..$Repeat) { foreach ($Nitro in @($true) + @(if ($NoNitro) { $false })) { foreach ($Test in $Tests.Keys) {
        $Id = "$Test-$(if ($Nitro) { 'nitro' } else { 'nonitro' })-$Round"; $Ids += $Id
        $Began = Get-Date
        $Extra = "$($Tests[$Test]) $(if (-not $Nitro) { '-VDSNoNitro' })"
        Start-Process $Exe -ArgumentList "$Settings $Extra -abslog=`"$Out\$Id.log`" -ExecCmds=`"$Commands`"" | Out-Null
        do { Start-Sleep -Milliseconds 1000; $Age = ((Get-Date) - $Began).TotalSeconds
            $Running = Get-Process -Name $GameProcess -ErrorAction SilentlyContinue | Where-Object StartTime -ge $Began
        } while (($Running -or $Age -lt 15) -and $Age -lt $TimeoutSeconds)
        if ($Running) { Write-Warning "$Id was still running after $TimeoutSeconds s and was closed."; $Running | Stop-Process -Force; Start-Sleep 3 }
        Get-ChildItem (Join-Path $Saved 'Screenshots\Windows') -Filter 'VDS_QA_*.png' -ErrorAction SilentlyContinue |
            Where-Object LastWriteTime -ge $Began | ForEach-Object { Copy-Item -LiteralPath $_.FullName "$Out\$Id-$($_.Name)" }
        Get-ChildItem (Join-Path $Saved 'Profiling\CSV') -Filter '*.csv' -ErrorAction SilentlyContinue |
            Where-Object LastWriteTime -ge $Began | Sort-Object LastWriteTime | Select-Object -Last 1 |
            ForEach-Object { Copy-Item -LiteralPath $_.FullName "$Out\$Id.csv" }
        Write-Host "$Id done in $([int]((Get-Date) - $Began).TotalSeconds) s"
    } } }
}

$Results = [ordered]@{
    name = $Name; made = if ($ReadOnly -and $Meta) { $Meta.made } else { Get-Date -Format s }
    build = if ($ReadOnly) { $Meta.build } else { $BuildDir }
    commit = if ($ReadOnly) { $Meta.commit } else { "$(git -C $PSScriptRoot rev-parse --short HEAD) (of this checkout, not read from the build)" }
    settings = "$Settings | $Commands"; nitroOffSupported = $NoNitro
    runs = @($Ids | ForEach-Object { Read-Run $Out $_ })
}
$Results | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath "$Out\results.json" -Encoding utf8

$Before = @{}
if ($Baseline) { (Get-Content -LiteralPath $Baseline -Raw | ConvertFrom-Json).runs | ForEach-Object { $Before[$_.id] = $_ } }
$Text = @("# $Name", '')
if (-not $NoNitro) { $Text += 'Without nitro: not tested, because this build has no `-VDSNoNitro` switch.', '' }
$Text += '| Test | Result | Average ms | Worst ms | FPS | FPS before | Speed before impact | Impact speed | Hit | Loose parts | Errors | Pictures |', '|---|---|---|---|---|---|---|---|---|---|---|---|'
foreach ($Run in $Results.runs) {
    $Show = { param($V) if ($null -eq $V) { 'not recorded' } else { "$V" } }
    $Text += "| $($Run.id) | $($Run.status) | $(& $Show $Run.avgFrameMs) | $(& $Show $Run.worstFrameMs) | $(& $Show $Run.avgFps) | $(if ($Before[$Run.id]) { & $Show $Before[$Run.id].avgFps } else { '-' }) | $(& $Show $Run.speedBeforeImpactKmh) | $(& $Show $Run.impactSpeedKmh) | $(& $Show $Run.vehiclesHit) | $(& $Show $Run.looseParts) | $($Run.errors.Count) | $($Run.screenshots) |"
}
$Text += '', 'Frame times came from:'; $Text += $Results.runs | ForEach-Object { "- $($_.id): $($_.frameSource) ($($_.framesMeasured) frames)" }
$Text | Set-Content -LiteralPath "$Out\summary.md" -Encoding utf8
$Text
Write-Host "Results: $Out\results.json"
$Failed = @($Results.runs | Where-Object { $_.status -ne 'closed normally' -or $_.errors.Count -or $_.screenshots -ne 4 })
if ($Failed.Count) { Write-Host "NEEDS A LOOK: $($Failed.id -join ', ')"; exit 1 }
