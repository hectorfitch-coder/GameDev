<#
.SYNOPSIS
  Runs the same three crashes in a packaged build and writes one results file, so that builds can be compared.
.DESCRIPTION
  Tests: destructible SUV from outside, the same from the driver's seat, and the SUV with the game's ordinary damage.
  After one start that is not counted, each runs three times (-Repeat) and the medians are compared. Each runs with nitro, and the SUV crashes also without it if the build understands -VDSNoNitro.
  The destructible SUV's contacts, crush and lost parts are recorded if the build has the vds.CrashLog setting.
  The car with ordinary damage has no such log.
  To try one setting, give -ExtraCommand and the same build's normal results as -Baseline. -Only picks the tests.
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
    [ValidateRange(1, 20)][int]$Repeat = 3,
    [int]$TimeoutSeconds = 240,
    [string]$ExtraCommand,
    [string]$ExtraSwitch, # for settings read while the level is made, such as '-dpcvars=vds.FarTraffic=0'
    [ValidateSet('suv_outside', 'suv_seat', 'ordinary')][string[]]$Only = @('suv_outside', 'suv_seat', 'ordinary'),
    [switch]$WithoutNitroOnly, # leaves out the nitro runs, and with them the ordinary car
    [switch]$ReleaseAfterHit, # lets go of the throttle 0.3 s after the first hit, to compare how many parts one crash costs
    [string]$ReadOnly
)
$ErrorActionPreference = 'Stop'
$Inv = [Globalization.CultureInfo]::InvariantCulture

# Fixed settings: changing any of these makes older results useless for comparison.
# VDS.FXAuto 0 stops the game easing effects off when slow, so builds draw the same.
# VDS.FXScale 2 does the same for builds that halve effects at Low: the game never draws more than all of them. Use -ExtraCommand 'VDS.FXAuto 1,VDS.FXScale 1' to test it as players have it.
$Settings = '-dx11 -windowed -ResX=1280 -ResY=720 -VDSAutoShowcase -unattended -nosplash' + $(if ($ReleaseAfterHit) { ' -VDSReleaseAfterHit' }) + $(if ($ExtraSwitch) { " $ExtraSwitch" })
$Commands = 'sg.ViewDistanceQuality 1,sg.AntiAliasingQuality 0,sg.ShadowQuality 0,sg.PostProcessQuality 0,sg.TextureQuality 1,' +
    'sg.EffectsQuality 0,sg.GlobalIlluminationQuality 1,sg.ReflectionQuality 1,r.ScreenPercentage 75,r.AntiAliasingMethod 2,VDS.FXAuto 0,VDS.FXScale 2,r.VolumetricCloud 0,' +
    'r.VolumetricFog 0,r.Streaming.PoolSize 512,csv.CompressionMode 0,csv.ContinuousWrites 1,' +
    'csv.FramesToBuffer 2,csv.WriteBufferSize 0,csvprofile start' # small buffers: the game closes without finishing the file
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

# Frame times in ms from Unreal's CSV profiler. The game can close before the last rows are written.
# The first row is the frame before the capture; after that, row 2 is the frame that began when the capture did.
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
        looseParts = $null; crushM = $null; contacts = $null; partsOff = @(); nitroInCrash = $null; softSuv = $false; glass = $null; damageValue = $null; playerDamage = $null; throttleReleased = $false; screenshots = 0; errors = @(); warnings = 0 }
    $R.screenshots = @(Get-ChildItem $Dir -Filter "$Id-VDS_QA_*.png" -ErrorAction SilentlyContinue).Count
    $Log = Join-Path $Dir "$Id.log"
    if (-not (Test-Path -LiteralPath $Log)) { return [pscustomobject]$R }
    $Lines = [IO.File]::ReadAllLines($Log)
    $Find = { param($Text) $Lines | Where-Object { $_.Contains($Text) } | Select-Object -First 1 }
    $Start = Get-Stamp (& $Find 'Launching Driving Time'); $End = Get-Stamp (& $Find 'Shot 4/4')
    $Done = & $Find 'All 4 shots captured'; $Exit = & $Find 'LogExit: Exiting.'
    $R.status = if ($Done -and $Exit) { 'closed normally' } elseif ($Done) { 'finished, but did not close normally' } else { 'did not finish' }
    $R.softSuv = [bool](& $Find 'Soft SUV test: on')
    if ((& $Find 'Shot 2/4') -match 'Speed=([\d.]+)') { $R.speedBeforeImpactKmh = [double]$Matches[1] }
    # The destructible SUV's own crash log. Its speed is from just before the contact. The road counts as a contact too.
    $Crash = @($Lines | Where-Object { $_.Contains('[SUVCrash]') })
    if ($Crash.Count) {
        $Hits = @($Crash | Where-Object { $_ -match ' hit=\S+ speed=' })
        $First = $Hits | Where-Object { $_ -match ' hit=\S*Vehicle' } | Select-Object -First 1
        if ($First -match ' speed=([\d.]+) km/h boost=(\d)') { $R.impactSpeedKmh = [double]::Parse($Matches[1], $Inv); $R.nitroInCrash = $Matches[2] -eq '1' }
        $R.contacts = $Hits.Count
        $R.crushM = ($Crash | ForEach-Object { if ($_ -match 'crush=([\d.]+) m') { [double]::Parse($Matches[1], $Inv) } } | Measure-Object -Maximum).Maximum
        $R.partsOff = @($Crash | ForEach-Object { if ($_ -match ' t=([\d.]+) part off: (\S+)') { "$($Matches[2]) at $($Matches[1]) s" + $(if ($_ -match ' at ([\d.]+) km/h, touching (.+)$') { ", $($Matches[1]) km/h, touching $($Matches[2])" }) } })
    }
    if ((& $Find 'Final Damage Summary') -match 'Value=\D*([\d.]+).*VehiclesHit=(\d+) Parts=(\d+) Glass=(\d+)') {
        $R.damageValue = [double]$Matches[1]; $R.vehiclesHit = [int]$Matches[2]; $R.looseParts = [int]$Matches[3]; $R.glass = [int]$Matches[4]
    }
    $R.throttleReleased = [bool](& $Find 'Throttle and nitro released')
    if ((& $Find 'Final Damage Summary') -match 'PlayerDamage=(-?[\d.]+)') { $R.playerDamage = [double]::Parse($Matches[1], $Inv) }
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
            $Window = @(foreach ($Ms in @(Read-FrameTimes $Csv | Select-Object -Skip 1)) {
                $From = $At; $At = $At.AddMilliseconds($Ms)
                # Saving a screenshot stalls the game: leave out the frame that asked for it and the two after it.
                if (@($Shots | Where-Object { $_ -ge $From -and $_ -lt $At }).Count) { $Skip = 3 }
                if ($Skip -gt 0) { $Skip--; continue }
                if ($From -ge $Start.Time -and $At -le $End.Time) { $Ms }
            })
        }
        # A file cut off early may lack the crash, so its rows must reach the last second of the test.
        if ($Window.Count -ge 5 -and $At -ge $End.Time.AddSeconds(-1)) {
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

# Unreal, a compile or another copy of the game. The build tools run as dotnet, so their command lines are read.
function Get-OtherWork([switch]$Quick) {
    $Found = @(Get-Process | Where-Object { $_.ProcessName -match '^(UnrealEditor|UnrealPak|ShaderCompileWorker|VehicleDestructionSandbox|(cl|link)$)' -and -not (Test-OwnGame $_) } | ForEach-Object ProcessName)
    if (-not $Quick) {
        $Found += @(Get-CimInstance Win32_Process -Filter "Name='dotnet.exe'" | Where-Object CommandLine -match 'UnrealBuildTool|AutomationTool' | ForEach-Object { 'an Unreal build' })
    }
    $Found | Select-Object -Unique
}
function Test-OwnGame($Process) {
    if (-not $BuildDir) { return $false }
    if (-not $Process.Path) { # it is starting or closing: look again
        Start-Sleep -Milliseconds 300; $Process = Get-Process -Id $Process.Id -ErrorAction SilentlyContinue
        if (-not $Process) { return $true } # gone, so it is nobody's running game
    }
    [bool]$Process.Path -and $Process.Path.StartsWith("$BuildDir\", [StringComparison]::OrdinalIgnoreCase)
}

function Get-Problems($Run) {
    if ($Run.status -ne 'closed normally') { $Run.status }
    if ($Run.errors.Count) { "$($Run.errors.Count) errors" }
    if ($Run.screenshots -ne 4) { "$($Run.screenshots) of 4 pictures" }
    if ($Run.id -like 'suv_*' -and -not $Run.softSuv) { 'not the destructible SUV' }
    if (-not $Run.vehiclesHit) { 'no vehicle was hit' }
    if ($null -ne $Run.playerDamage -and $Run.playerDamage -le 0) { "the player's car shows no damage" } # older builds do not log it
    if (-not $Run.avgFrameMs) { 'no frame time' }
    if ($CrashLog -and $Run.id -like 'suv_*' -and -not $Run.contacts) { 'crash log is empty' }
    if ($Run.id -match '-nonitro-' -and $Run.nitroInCrash) { 'nitro was on' }
    if ($Used -match '-VDSReleaseAfterHit' -and -not $Run.throttleReleased) { 'the throttle was not released' }
    if ($Run.disturbed) { "shared the PC with $($Run.disturbed)" }
}
function Get-Median($Values) {
    $Sorted = @($Values | Where-Object { $null -ne $_ } | Sort-Object); if (-not $Sorted.Count) { return }
    [math]::Round(($Sorted[[math]::Floor(($Sorted.Count - 1) / 2)] + $Sorted[[math]::Floor($Sorted.Count / 2)]) / 2, 2)
}
function Get-Group([string]$Id) { $Id -replace '-\d+$' }

function Save-Results {
    $Runs = @($Ids | ForEach-Object { $Run = Read-Run $Out $_; $Run | Add-Member disturbed $Disturbed[$_]; $Run | Add-Member problems @(Get-Problems $Run); $Run })
    [ordered]@{ name = $Name; made = $Made; build = $Build; checkout = $Checkout; settings = $Used; extraCommand = $ExtraCommand
        nitroOffSupported = $NoNitro; crashLogSupported = $CrashLog; stoppedEarly = $Stopped; runs = $Runs
    } | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath "$Out\results.json" -Encoding utf8

    $Show = { param($V) if ($null -eq $V) { 'not recorded' } else { "$V" } }
    # The crash log setting changes what is written, not how the game runs, so it does not stop a comparison.
    # The extra command is the thing being tried.
    $Plain = { param($V) $V = "$V".Replace('vds.CrashLog 1,', '') -replace ' -dpcvars=\S+'; if ($ExtraCommand) { $V.Replace("$ExtraCommand,", '') } else { $V } }
    $Text = @("# $Name", '')
    if ($ExtraCommand) { $Text += "With the extra command ``$ExtraCommand``.", '' }
    if ($Used -match ' (-dpcvars=\S+)') { $Text += "With ``$($Matches[1])``.", '' }
    if ($Stopped) { $Text += "**Stopped early:** $Stopped", '' }
    if (-not $NoNitro) { $Text += 'Without nitro: not tested, because this build has no `-VDSNoNitro` switch.', '' }
    $Text += '## Medians', '', '| Test | Runs | Average ms (range) | Worst ms | FPS | Average ms before (range) | Change |', '|---|---|---|---|---|---|---|'
    $NotCompared = 0
    foreach ($Group in $Runs | Group-Object { Get-Group $_.id }) {
        $Good = @($Group.Group | Where-Object { -not $_.problems.Count }); $Average = Get-Median $Good.avgFrameMs
        $Range = if ($Good.Count) { $M = $Good.avgFrameMs | Measure-Object -Minimum -Maximum; "$Average ($($M.Minimum) to $($M.Maximum))" } else { 'no good run' }
        $Then = '-'; $Change = '-'
        if ($Base) {
            $Old = @($Base.runs | Where-Object { (Get-Group $_.id) -eq $Group.Name -and -not $_.problems.Count }); $Was = $Old.avgFrameMs | Measure-Object -Minimum -Maximum
            $Then = if ($Old.Count) { "$(Get-Median $Old.avgFrameMs) ($($Was.Minimum) to $($Was.Maximum))" } else { 'no good run' }
            $Sources = @(@($Good.frameSource) + @($Old.frameSource) | Select-Object -Unique)
            $Change = if (-not $Good.Count -or -not $Old.Count) { 'not comparable: no good run' }
                elseif ((& $Plain $Base.settings) -ne (& $Plain $Used)) { 'not comparable: different settings' }
                elseif ($Sources.Count -ne 1) { 'not comparable: frame times from different sources' }
                elseif ($M.Minimum -le $Was.Maximum -and $Was.Minimum -le $M.Maximum) { 'no clear difference' }
                else { $Percent = [math]::Round(100 * ($Average / (Get-Median $Old.avgFrameMs) - 1), 1); "$([math]::Abs($Percent))% $(if ($Percent -gt 0) { 'slower' } else { 'faster' })" }
            if ($Change -like 'not comparable*') { $NotCompared++ }
            # A crash worth far less than before means damage is not being counted, however fast it runs.
            $Worth = Get-Median $Good.damageValue; $WorthThen = Get-Median $Old.damageValue
            if ($Worth -and $WorthThen -and $Worth -lt 0.7 * $WorthThen) { $Change += ". DAMAGE TOO LOW: $Worth against $WorthThen"; $NotCompared++ }
        }
        $Text += "| $($Group.Name) | $($Good.Count) of $($Group.Count) good | $Range | $(& $Show (Get-Median $Good.worstFrameMs)) | $(if ($Average) { [math]::Round(1000 / $Average, 1) }) | $Then | $Change |"
    }
    $Text += '', '## Each run', '', '| Run | Average ms | Worst ms | Speed before impact | Impact speed | Crush m | Hit | Loose parts | Frame times from | Problems |', '|---|---|---|---|---|---|---|---|---|---|'
    foreach ($Run in $Runs) {
        $Text += "| $($Run.id) | $(& $Show $Run.avgFrameMs) | $(& $Show $Run.worstFrameMs) | $(& $Show $Run.speedBeforeImpactKmh) | $(& $Show $Run.impactSpeedKmh) | $(& $Show $Run.crushM) | $(& $Show $Run.vehiclesHit) | $(& $Show $Run.looseParts) | $($Run.frameSource), $($Run.framesMeasured) frames | $($Run.problems -join '; ') |"
    }
    $Text | Set-Content -LiteralPath "$Out\summary.md" -Encoding utf8
    @($Runs | Where-Object { $_.problems.Count }).Count + $NotCompared
}

function Invoke-Game([string]$Folder, [string]$Id, [string]$Extra) {
    $Began = Get-Date; $Other = @()
    Start-Process $Exe -ArgumentList "$Settings $Extra -abslog=`"$Folder\$Id.log`" -ExecCmds=`"$Commands`"" | Out-Null
    do { Start-Sleep -Milliseconds 1000; $Age = ((Get-Date) - $Began).TotalSeconds
        $Running = @(Get-Process -Name 'VehicleDestructionSandbox*' -ErrorAction SilentlyContinue | Where-Object { Test-OwnGame $_ })
        $Other += @(Get-OtherWork -Quick)
    } while (($Running.Count -or $Age -lt 15) -and $Age -lt $TimeoutSeconds)
    if ($Running.Count) { Write-Warning "$Id was still running after $TimeoutSeconds s and was closed."; $Running | Stop-Process -Force; Start-Sleep 3 }
    Get-ChildItem (Join-Path $Saved 'Screenshots\Windows') -Filter 'VDS_QA_*.png' -ErrorAction SilentlyContinue |
        Where-Object LastWriteTime -ge $Began | ForEach-Object { Copy-Item -LiteralPath $_.FullName "$Folder\$Id-$($_.Name)" }
    Get-ChildItem (Join-Path $Saved 'Profiling\CSV') -Filter '*.csv' -ErrorAction SilentlyContinue |
        Where-Object LastWriteTime -ge $Began | Sort-Object LastWriteTime | Select-Object -Last 1 |
        ForEach-Object { Copy-Item -LiteralPath $_.FullName "$Folder\$Id.csv" }
    Write-Host "$Id done in $([int]((Get-Date) - $Began).TotalSeconds) s"
    (@($Other) + @(Get-OtherWork) | Select-Object -Unique) -join ', '
}

$Base = if ($Baseline) { Get-Content -LiteralPath $Baseline -Raw | ConvertFrom-Json } # first, so that a wrong path stops the script here
$Disturbed = @{}; $Stopped = $null; $Bad = 0
if ($ReadOnly) {
    $Out = (Resolve-Path -LiteralPath $ReadOnly).Path; $BuildDir = $null
    $Old = Join-Path $Out 'results.json'
    $Meta = if (Test-Path -LiteralPath $Old) { Get-Content -LiteralPath $Old -Raw | ConvertFrom-Json }
    $Ids = @(@($Meta.runs.id) + @(Get-ChildItem -LiteralPath $Out -Filter '*.log' | Sort-Object Name | ForEach-Object BaseName) | Where-Object { $_ } | Select-Object -Unique)
    if (-not $Ids.Count) { throw "$Out holds no runs." }
    if (-not $Name) { $Name = if ($Meta) { $Meta.name } else { Split-Path $Out -Leaf } }
    $Made = $Meta.made; $Build = $Meta.build; $Checkout = $Meta.checkout; $Stopped = $Meta.stoppedEarly
    $Used = if ($Meta) { $Meta.settings } else { 'unknown' }; if (-not $ExtraCommand) { $ExtraCommand = $Meta.extraCommand }
    $NoNitro = if ($Meta) { $Meta.nitroOffSupported } else { [bool]($Ids -match '-nonitro-') }
    $CrashLog = if ($Meta) { $Meta.crashLogSupported } else { $false }
    foreach ($Run in $Meta.runs) { if ($Run.disturbed) { $Disturbed[$Run.id] = $Run.disturbed } }
    $Bad = Save-Results
} else {
    if (-not $BuildDir) { throw 'Give -BuildDir, or -ReadOnly to read old results again.' }
    $BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path.TrimEnd('\')
    if ($BuildDir -like '*.partial') { throw "$BuildDir is an unfinished build." }
    if (Get-Process -Name 'VehicleDestructionSandbox*' | Where-Object { Test-OwnGame $_ }) { throw 'This build is already running.' }
    if ($Other = Get-OtherWork) { throw "The PC is in use by $($Other -join ', '). Only one at a time." }
    $Exe = Join-Path $BuildDir 'VehicleDestructionSandbox.exe'
    $Game = Join-Path $BuildDir 'VehicleDestructionSandbox\Binaries\Win64\VehicleDestructionSandbox.exe'
    $Saved = Join-Path $BuildDir 'VehicleDestructionSandbox\Saved'
    if (-not (Test-Path -LiteralPath $Exe)) { throw "$Exe was not found." }
    if (-not $Name) { $Name = Split-Path $BuildDir -Leaf }
    $NoNitro = Test-ExeHasText $Game 'VDSNoNitro'
    $CrashLog = Test-ExeHasText $Game 'vds.CrashLog'
    if ($ReleaseAfterHit -and -not (Test-ExeHasText $Game 'VDSReleaseAfterHit')) { throw 'This build has no -VDSReleaseAfterHit switch.' }
    if ($WithoutNitroOnly -and -not $NoNitro) { throw 'This build has no -VDSNoNitro switch.' }
    if ($CrashLog) { $Commands = "vds.CrashLog 1,$Commands" }
    if ($ExtraCommand) { $Commands = $Commands.Replace('csv.CompressionMode 0,', "$ExtraCommand,csv.CompressionMode 0,") }
    $Out = Join-Path $OutRoot "$(Get-Date -Format 'yyyyMMdd-HHmmss')-$Name"
    New-Item -ItemType Directory -Path "$Out\warmup" -Force | Out-Null
    $Out = (Resolve-Path -LiteralPath $Out).Path
    $Made = Get-Date -Format s; $Build = $BuildDir; $Used = "$Settings | $Commands"; $Ids = @()
    $Checkout = "$(git -C $PSScriptRoot rev-parse --short HEAD) (this checkout, not read from the build)"
    try {
        # The first start after a build is slow while Windows and the game fill their caches, so it is not counted.
        Invoke-Game "$Out\warmup" 'warmup' $Tests.suv_outside | Out-Null
        foreach ($Round in 1..$Repeat) { foreach ($Nitro in @(if (-not $WithoutNitroOnly) { $true }) + @(if ($NoNitro) { $false })) { foreach ($Test in $Tests.Keys | Where-Object { $_ -in $Only -and ($Nitro -or $_ -like 'suv_*') }) {
            if ($Other = Get-OtherWork) { throw "the PC came into use by $($Other -join ', ')" }
            $Id = "$Test-$(if ($Nitro) { 'nitro' } else { 'nonitro' })-$Round"; $Ids += $Id
            $Disturbed[$Id] = Invoke-Game $Out $Id "$($Tests[$Test]) $(if (-not $Nitro) { '-VDSNoNitro' })"
            $Bad = Save-Results
        } } }
    } catch { $Stopped = "$_" }
    $Bad = Save-Results
}
Get-Content -LiteralPath "$Out\summary.md"
Write-Host "Results: $Out\results.json"
if ($Bad -or $Stopped) { Write-Host 'NEEDS A LOOK: see Problems and Change.'; exit 1 }
