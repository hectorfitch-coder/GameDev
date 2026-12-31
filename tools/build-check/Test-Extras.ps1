<#
.SYNOPSIS
  Runs the game's own checks in a packaged build: the layout check, one short run of each game mode and the crash effects test.
.DESCRIPTION
  Needs exclusive use of the PC. Saves the logs and summary.md in a new folder under dist\checks. Exits with 1 if anything failed.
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
    'sg.GlobalIlluminationQuality 1,sg.ReflectionQuality 1,r.ScreenPercentage 75,r.VolumetricCloud 0,r.VolumetricFog 0,r.Streaming.PoolSize 512'
$Checks = @(
    @{ Id = 'layouts'; Args = '-VDSLayoutCheck'; Pass = '\[VDSLayoutCheck\] Done: 0 of [1-9]\d* builds failed'; Show = '\[VDSLayoutCheck\] (FAIL|Done)' }
    @{ Id = 'pileup'; Args = '-VDSModeBot=pileup,tbone,human,1,1'; Pass = '\[VDSModeBot\] pileup,tbone,'; Show = '\[VDSModeBot\] pileup' }
    @{ Id = 'rushhour'; Args = '-VDSModeBot=rushhour,tbone,human,1,1'; Pass = '\[VDSModeBot\] rushhour,tbone,'; Show = '\[VDSModeBot\] rushhour' }
    @{ Id = 'roadblock'; Args = '-VDSModeBot=roadblock,sliproad,human,1,1'; Pass = '\[VDSModeBot\] roadblock,sliproad,'; Show = '\[VDSModeBot\] roadblock' }
    @{ Id = 'setpiece'; Args = '-VDSModeBot=setpiece,pileup15,human,1,1'; Pass = '\[VDSModeBot\] setpiece,pileup15,'; Show = '\[VDSModeBot\] setpiece' }
    @{ Id = 'effects'; Args = ''; Commands = ',VDS.FXTest quit'; Pass = '\[VDSFXTest\] Finished'; Show = '\[VDSFXTest\]' }
) | Where-Object { -not $Only -or $_.Id -in $Only }
$Text = @("# Extra checks: $(Split-Path $BuildDir -Leaf)", ''); $Failed = 0
foreach ($Check in $Checks) {
    $Log = "$Out\$($Check.Id).log"; $Began = Get-Date
    Start-Process $Exe -ArgumentList "$Settings $($Check.Args) -abslog=`"$Log`" -ExecCmds=`"$Low$($Check.Commands)`"" | Out-Null
    do { Start-Sleep 1; $Age = ((Get-Date) - $Began).TotalSeconds
        $Running = @(Get-Process -Name 'VehicleDestructionSandbox*' -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$BuildDir\", [StringComparison]::OrdinalIgnoreCase) })
    } while (($Running.Count -or $Age -lt 15) -and $Age -lt $TimeoutSeconds)
    $Late = $Running.Count -gt 0
    if ($Late) { $Running | Stop-Process -Force; Start-Sleep 3 }
    $Lines = if (Test-Path -LiteralPath $Log) { [IO.File]::ReadAllLines($Log) } else { @() }
    # Streamline cannot start without an NVIDIA card, so that one error is expected on other PCs.
    $Errors = @($Lines | Where-Object { $_ -match ': (Error|Fatal|Critical): |Ensure condition failed|=== Critical error' -and $_ -notmatch 'Failed to initialize Streamline' } | ForEach-Object { $_ -replace '^\[.*?\]\[.*?\]' } | Select-Object -Unique -First 10)
    $Passed = [bool]($Lines -match $Check.Pass) -and -not $Late -and -not $Errors.Count -and [bool]($Lines -match 'LogExit: Exiting')
    if (-not $Passed) { $Failed++ }
    $Text += "## $($Check.Id): $(if ($Passed) { 'passed' } else { 'FAILED' }) in $([int]$Age) s$(if ($Late) { ', closed at the time limit' })", ''
    $Text += @($Lines -match $Check.Show | ForEach-Object { "- $($_ -replace '^.*?(\[VDS)', '$1')" }) + @($Errors | ForEach-Object { "- ERROR $_" }) + ''
    $Text | Set-Content -LiteralPath "$Out\summary.md" -Encoding utf8
}
$Text; Write-Host "Results: $Out"
if ($Failed) { exit 1 }
