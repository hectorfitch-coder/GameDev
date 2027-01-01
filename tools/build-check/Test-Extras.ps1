<#
.SYNOPSIS
  Runs the game's own checks in a packaged build: the layout check, one short run of each game mode, frame times 1.5 km along the road and looking back at the city, the crash effects test at normal and quarter effects, and a crash for its sound.
.DESCRIPTION
  Needs exclusive use of the PC. Saves the logs and summary.md in a new folder under dist\checks, with the
  effects pictures, sound recordings (WAV) and their logs in its for-sounds folder, one folder a test.
  Pictures of each game mode in play are taken from the game's own window. The game plays its sound aloud. Exits with 1 if anything failed.
#>
param([Parameter(Mandatory)][string]$BuildDir, [int]$TimeoutSeconds = 420, [string[]]$Only)
$ErrorActionPreference = 'Stop'
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path.TrimEnd('\')
if ($BuildDir -like '*.partial') { throw "$BuildDir is an unfinished build." }
if (Get-Process | Where-Object ProcessName -match '^(UnrealEditor|UnrealPak|ShaderCompileWorker|VehicleDestructionSandbox|(cl|link)$)') { throw 'Unreal, a compile or the game is already running.' }
$Exe = Join-Path $BuildDir 'VehicleDestructionSandbox.exe'
$Out = Join-Path $PSScriptRoot "..\..\dist\checks\$(Get-Date -Format 'yyyyMMdd-HHmmss')-extras-$(Split-Path $BuildDir -Leaf)"
$Out = (New-Item -ItemType Directory -Path $Out).FullName
$Settings = '-dx11 -windowed -ResX=1280 -ResY=720 -unattended -nosplash'
$Low = 'sg.ViewDistanceQuality 1,sg.AntiAliasingQuality 0,sg.ShadowQuality 0,sg.PostProcessQuality 0,sg.TextureQuality 1,sg.EffectsQuality 0,' +
    'sg.GlobalIlluminationQuality 1,sg.ReflectionQuality 1,r.ScreenPercentage 75,r.AntiAliasingMethod 2,r.VolumetricCloud 0,r.VolumetricFog 0,r.Streaming.PoolSize 512'
$Heard = '-ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0' # the test window is often in the background
$Checks = @(
    @{ Id = 'layouts'; Args = '-VDSLayoutCheck'; Pass = '\[VDSLayoutCheck\] Done: 0 of [1-9]\d* builds failed'; Show = '\[VDSLayoutCheck\] (FAIL|Done)' }
    @{ Id = 'pileup'; Pictures = 6; Args = '-VDSModeBot=pileup,tbone,human,1,1'; Pass = '\[VDSModeBot\] pileup,tbone,'; Show = '\[VDSModeBot\] pileup' }
    @{ Id = 'rushhour'; Pictures = 6; Args = '-VDSModeBot=rushhour,tbone,human,1,1'; Pass = '\[VDSModeBot\] rushhour,tbone,'; Show = '\[VDSModeBot\] rushhour' }
    @{ Id = 'roadblock'; Pictures = 6; Args = '-VDSModeBot=roadblock,sliproad,human,1,1'; Pass = '\[VDSModeBot\] roadblock,sliproad,'; Show = '\[VDSModeBot\] roadblock' }
    @{ Id = 'setpiece'; Pictures = 6; Args = '-VDSModeBot=setpiece,pileup15,human,1,1'; Pass = '\[VDSModeBot\] setpiece,pileup15,'; Show = '\[VDSModeBot\] setpiece' }
    # The city is built before -ExecCmds runs, so its detail is set on the launch line. The game closes itself after the last frame.
    foreach ($Detail in 2, 1, 0) {
        @{ Id = "far-road-city$Detail"; Args = "-ini:Engine:[ConsoleVariables]:vds.CityDetail=$Detail"; Csv = $true
            Commands = ",r.VSync 0,t.MaxFPS 0,BugItGo 150000 900 900 -10 5 0,csv.CompressionMode 0,csvprofile exitoncompletion,csvprofile frames=$(if ($Detail -eq 2) { 160 } else { 1500 })"
            Pass = $(if ($Detail) { "City detail ${Detail}:" } else { 'BugItGo to' }); Show = 'City detail|BugItGo to' }
    }
    # 700 m along, looking back at the city, at each view distance quality.
    foreach ($Far in 3, 2, 1) {
        @{ Id = "city-view$Far"; Args = '-ini:Engine:[ConsoleVariables]:vds.CityDetail=1'; Csv = $true
            Commands = ",r.VSync 0,t.MaxFPS 0,sg.ViewDistanceQuality $Far,BugItGo 70000 900 900 -5 180 0,csv.CompressionMode 0,csvprofile exitoncompletion,csvprofile frames=$(if ($Far -eq 3) { 160 } else { 600 })"
            Pass = 'City detail 1:'; Show = 'City detail|BugItGo to' }
    }
    @{ Id = 'effects'; Args = $Heard; Commands = ',t.MaxFPS 60,VDS.RecordAudio 28.5 fx_test,VDS.FXTest quit'; Wav = 'fx_test'; Pass = '\[VDSFXTest\] Finished'; Show = '\[VDSFXTest\]' }
    @{ Id = 'effects-quarter'; Args = $Heard; Commands = ',VDS.FXScale 0.25,t.MaxFPS 60,VDS.RecordAudio 28.5 fx_quarter,VDS.FXTest quit'; Wav = 'fx_quarter'; Pass = '\[VDSFXTest\] Finished'; Show = '\[VDSFXTest\]' }
    # Longer than the run: the game saves what it has recorded when it closes.
    @{ Id = 'crash-sound'; Args = "$Heard -VDSAutoShowcase -VDSSoftSUVTest"; Commands = ',t.MaxFPS 60,VDS.RecordAudio 20 crash_test'; Wav = 'crash_test'; Hears = 'Shot 3/4'; Pass = 'All 4 shots captured'; Show = 'Final Damage Summary' }
) | Where-Object { -not $Only -or $_.Id -in $Only }
# The loudest of a spread of 16-bit samples, from 0 to 1.
function Get-Peak([string]$Path) {
    $Bytes = [IO.File]::ReadAllBytes($Path); $Peak = 0
    for ($i = 44; $i -lt $Bytes.Length - 1; $i += 34) { $Peak = [math]::Max($Peak, [math]::Abs([int][BitConverter]::ToInt16($Bytes, $i))) }
    [math]::Round($Peak / 32768, 3)
}

# Saves a picture of one window only, even when others cover it. Returns $false if it is blank or there is no window.
function Save-Window([IntPtr]$Window, [string]$Path) {
    Add-Type -AssemblyName System.Drawing
    if (-not ('VDSWindow' -as [type])) {
        Add-Type 'using System; using System.Runtime.InteropServices; public static class VDSWindow {
            public struct Rect { public int Left, Top, Right, Bottom; }
            [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr w, out Rect r);
            [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr w, IntPtr dc, uint flags);
            [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c); }'
    }
    [VDSWindow]::SetThreadDpiAwarenessContext([IntPtr]-4) | Out-Null # real pixels on a scaled screen
    $Rect = [VDSWindow+Rect]::new()
    if (-not [VDSWindow]::GetClientRect($Window, [ref]$Rect) -or $Rect.Right -lt 100 -or $Rect.Bottom -lt 100) { return $false }
    $Picture = [Drawing.Bitmap]::new($Rect.Right, $Rect.Bottom); $Graphics = [Drawing.Graphics]::FromImage($Picture); $Dc = $Graphics.GetHdc()
    $Ok = [VDSWindow]::PrintWindow($Window, $Dc, 3) # 3: the inside of the window, including what the graphics card drew
    $Graphics.ReleaseHdc($Dc); $Graphics.Dispose()
    $Light = 0.0; foreach ($X in 1..19) { foreach ($Y in 1..19) { $Light = [math]::Max($Light, [double]$Picture.GetPixel($Rect.Right * $X / 20, $Rect.Bottom * $Y / 20).GetBrightness()) } }
    if ($Ok -and $Light -gt 0.05) { $Picture.Save($Path) } else { $Ok = $false }
    $Picture.Dispose(); $Ok
}

# Seconds from the first line matching $From to the first matching $To, or nothing if either is missing.
function Get-Gap([string[]]$Lines, [string]$From, [string]$To) {
    $Times = foreach ($Pattern in $From, $To) {
        $Line = $Lines | Where-Object { $_ -match '^\[\d{4}\.' -and $_ -match $Pattern } | Select-Object -First 1
        if ($Line) { [datetime]::ParseExact($Line.Substring(1, 23), 'yyyy.MM.dd-HH.mm.ss:fff', [Globalization.CultureInfo]::InvariantCulture) }
    }
    if (@($Times).Count -eq 2) { ($Times[1] - $Times[0]).TotalSeconds }
}

$Text = @("# Extra checks: $(Split-Path $BuildDir -Leaf)", ''); $Failed = 0
foreach ($Check in $Checks) {
    $Log = "$Out\$($Check.Id).log"; $Began = Get-Date
    $Taken = 0; $Next = 0
    Start-Process $Exe -ArgumentList "$Settings $($Check.Args) -abslog=`"$Log`" -ExecCmds=`"$Low$($Check.Commands)`"" | Out-Null
    do { Start-Sleep 1; $Age = ((Get-Date) - $Began).TotalSeconds
        $Running = @(Get-Process -Name 'VehicleDestructionSandbox*' -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$BuildDir\", [StringComparison]::OrdinalIgnoreCase) })
        # Every 7 seconds from when the engine is ready, up to the number asked for.
        if ($Check.Pictures -gt $Taken -and $Running.Count -and $Age -ge $Next) {
            if ($Next -or ((Test-Path -LiteralPath $Log) -and (Select-String -LiteralPath $Log -SimpleMatch 'Engine is initialized' -Quiet))) {
                $Window = ($Running | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1).MainWindowHandle
                if ($Next -and $Window -and (Save-Window $Window "$Out\$($Check.Id)-$($Taken + 1).png")) { $Taken++ }
                $Next = $Age + 7
            }
        }
    } while (($Running.Count -or $Age -lt 15) -and $Age -lt $TimeoutSeconds)
    $Late = $Running.Count -gt 0
    if ($Late) { $Running | Stop-Process -Force; Start-Sleep 3 }
    $Lines = if (Test-Path -LiteralPath $Log) { [IO.File]::ReadAllLines($Log) } else { @() }
    # Streamline cannot start without an NVIDIA card, so that one error is expected on other PCs.
    $Errors = @($Lines | Where-Object { $_ -match ': (Error|Fatal|Critical): |Ensure condition failed|=== Critical error' -and $_ -notmatch 'Failed to initialize Streamline' } | ForEach-Object { $_ -replace '^\[.*?\]\[.*?\]' } | Select-Object -Unique -First 10)
    $Sound = $null
    if ($Check.Wav) {
        $Folder = (New-Item -ItemType Directory -Force "$Out\for-sounds\$($Check.Id)").FullName
        if (Test-Path -LiteralPath $Log) { Copy-Item -LiteralPath $Log $Folder }
        $New = @(Get-ChildItem (Join-Path $BuildDir 'VehicleDestructionSandbox\Saved') -Recurse -File -Include 'VDS_FX_*.png', '*.wav' -ErrorAction SilentlyContinue | Where-Object LastWriteTime -ge $Began)
        $New | ForEach-Object { Copy-Item -LiteralPath $_.FullName $Folder }
        $Wav = $New | Where-Object Name -like "$($Check.Wav)*.wav" | Select-Object -First 1
        $Sound = if ($Wav) { $Peak = Get-Peak $Wav.FullName; "$($Wav.Name): $([math]::Round($Wav.Length / 1MB, 1)) MB, loudest sample $Peak$(if (-not $Peak) { ', SILENT' })" } else { 'NO RECORDING' }
        if ($Check.Hears) {
            $Gap = Get-Gap $Lines $Check.Hears 'VDS audio: recorded'
            $Sound += if ($null -eq $Gap) { ', CRASH NOT HEARD: no impact or end of recording in the log' }
                elseif ($Gap -lt 1) { ", CRASH NOT HEARD: recording ended $([math]::Round($Gap, 1)) s after the impact picture" }
                else { ", runs $([math]::Round($Gap, 1)) s past the impact picture" }
        }
    }
    $Frames = $null
    if ($Check.Csv) {
        $File = Get-ChildItem (Join-Path $BuildDir 'VehicleDestructionSandbox\Saved\Profiling\CSV') -Filter '*.csv' -ErrorAction SilentlyContinue | Where-Object LastWriteTime -ge $Began | Select-Object -Last 1
        $Frames = 'NO FRAME TIMES'
        if ($File) {
            Copy-Item -LiteralPath $File.FullName "$Out\$($Check.Id).csv"
            $Rows = @([IO.File]::ReadAllLines($File.FullName)); $Head = ($Rows | Where-Object { $_ -match '(^|,)FrameTime(,|$)' } | Select-Object -Last 1) -split ','
            $T = [Array]::IndexOf($Head, 'FrameTime'); $D = [Array]::IndexOf($Head, 'RHI/DrawCalls'); $Inv = [Globalization.CultureInfo]::InvariantCulture; $V = 0.0
            $Data = @($Rows | ForEach-Object { , ($_ -split ',') } | Where-Object { $_.Count -gt $T -and [double]::TryParse($_[$T], 'Float', $Inv, [ref]$V) -and $V -gt 0 })
            # The first half holds loading and warm-up. Draw calls show whether the camera really was out on the far road.
            $Late2 = @($Data | Select-Object -Skip ([int]($Data.Count / 2)))
            if ($Late2.Count -ge 20) {
                $Ms = @($Late2 | ForEach-Object { [double]::Parse($_[$T], $Inv) } | Sort-Object); $Mean = ($Ms | Measure-Object -Average).Average
                $Calls = if ($D -ge 0) { [int]($Late2 | Where-Object { $_.Count -gt $D -and $_[$D] } | ForEach-Object { [double]::Parse($_[$D], $Inv) } | Measure-Object -Average).Average }
                $Frames = "Frame time: average $([math]::Round($Mean, 1)) ms ($([math]::Round(1000 / $Mean, 1)) fps), middle $([math]::Round($Ms[[int]($Ms.Count / 2)], 1)) ms, worst $([math]::Round($Ms[-1], 1)) ms, $($Ms.Count) frames, $Calls draw calls"
            }
        }
    }
    $Passed = (-not $Check.Pictures -or $Taken) -and $Frames -ne 'NO FRAME TIMES' -and $Sound -notmatch 'SILENT|NO RECORDING|NOT HEARD' -and [bool]($Lines -match $Check.Pass) -and -not $Late -and -not $Errors.Count -and [bool]($Lines -match 'LogExit: Exiting')
    if (-not $Passed) { $Failed++ }
    $Text += "## $($Check.Id): $(if ($Passed) { 'passed' } else { 'FAILED' }) in $([int]$Age) s$(if ($Late) { ', closed at the time limit' })", ''
    if ($Sound) { $Text += "- Sound: $Sound" }
    if ($Frames) { $Text += "- $Frames" }
    if ($Check.Pictures) { $Text += "- Pictures: $Taken" }
    $Text += @($Lines -match $Check.Show | ForEach-Object { "- $($_ -replace '^\[.*?\]\[.*?\]')" }) + @($Errors | ForEach-Object { "- ERROR $_" }) + ''
    $Text | Set-Content -LiteralPath "$Out\summary.md" -Encoding utf8
}
$Text; Write-Host "Results: $Out"
if ($Failed) { exit 1 }
