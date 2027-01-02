<#
.SYNOPSIS
  Tries the launchers' Visual C++ check against made-up registry answers. It starts no game and reads no real registry values.
.DESCRIPTION
  Works on copies of the .bat files, with reg.exe replaced by a stand-in and the line that starts the game by an echo.
#>
$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Dir = (New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) "vds vc check $([guid]::NewGuid().ToString('N').Substring(0, 8))")).FullName
$Main = Get-Content -Raw -LiteralPath (Join-Path $Root 'Play-Pileup-Lab-DLSS.bat')
foreach ($Need in '%SystemRoot%\System32\reg.exe', 'start "" "%TARGET_EXE%"') { if (-not $Main.Contains($Need)) { throw "Play-Pileup-Lab-DLSS.bat no longer holds: $Need" } }
# The stand-in has no spaces in its path, as the real one.
$Fake = Join-Path $env:SystemDrive "\Users\Public\vds-fake-reg-$PID.cmd"
$Main.Replace('%SystemRoot%\System32\reg.exe', $Fake).Replace('start "" "%TARGET_EXE%"', 'echo STARTED') | Set-Content -NoNewline -LiteralPath "$Dir\Play-Pileup-Lab-DLSS.bat"
Copy-Item (Join-Path $Root 'Play-Pileup-Lab-DLSS-Safe.bat'), (Join-Path $Root 'Speed-Test.bat') $Dir
'not a program' | Set-Content "$Dir\VehicleDestructionSandbox.exe"
# Answers like reg.exe: %3 is the key, %5 the value name.
@'
@echo off
if "%VDS_FAKE%"=="unreadable" exit /b 1
echo %~2| findstr /i "CurrentVersion" >nul && (echo     ProgramFilesDir    REG_SZ    C:\Files& exit /b 0)
if "%VDS_FAKE%"=="missing" exit /b 1
for /f "tokens=1-3 delims=." %%A in ("%VDS_FAKE%") do (
  if /i "%~4"=="Major" echo     Major    REG_DWORD    %%A
  if /i "%~4"=="Minor" echo     Minor    REG_DWORD    %%B
  if /i "%~4"=="Bld" echo     Bld    REG_DWORD    %%C
)
'@ | Set-Content -LiteralPath $Fake
$Failed = 0
try {
    $Cases = @(
        @{ Fake = 'missing'; Starts = $false; Says = 'Found:  none' }
        @{ Fake = '0xe.0x2c.0x8988'; Starts = $false; Says = 'Found:  14.44.35208' }
        @{ Fake = '0xe.0x32.0x8b86'; Starts = $false; Says = 'Found:  14.50.35718' }
        @{ Fake = '0xe.0x32.0x8b87'; Starts = $true }
        @{ Fake = '0xe.0x34.0x1'; Starts = $true }
        @{ Fake = '0xf.0x0.0x0'; Starts = $true }
        @{ Fake = '0xd.0x63.0xffff'; Starts = $false; Says = 'Found:  13.99.65535' }
        @{ Fake = 'unreadable'; Starts = $true; Says = '[WARNING]' }
    )
    foreach ($Bat in 'Play-Pileup-Lab-DLSS.bat', 'Play-Pileup-Lab-DLSS-Safe.bat', 'Speed-Test.bat') {
        foreach ($Case in $Cases) {
            $env:VDS_FAKE = $Case.Fake
            # Started as Test-Launchers.ps1 does, with no keyboard: a pause must not hang it.
            $Info = [Diagnostics.ProcessStartInfo]::new('cmd.exe', "/c `"`"$Dir\$Bat`"  < nul`""); $Info.RedirectStandardOutput = $true; $Info.UseShellExecute = $false
            $Run = [Diagnostics.Process]::Start($Info); $Read = $Run.StandardOutput.ReadToEndAsync()
            $Ended = $Run.WaitForExit(20000); if (-not $Ended) { $Run.Kill($true) }
            $Said = $Read.Result; $Started = $Said.Contains('STARTED')
            $Good = $Ended -and $Started -eq $Case.Starts -and (-not $Case.Says -or $Said.Contains($Case.Says)) -and ($Run.ExitCode -eq 0) -eq $Case.Starts
            if (-not $Case.Starts) { $Good = $Good -and $Said.Contains('https://aka.ms/vc14/vc_redist.x64.exe') -and $Said.Contains('Needed: 14.50.35719') }
            if (-not $Good) { $Failed++ }
            "$(if ($Good) { 'passed' } else { 'FAILED' })  $Bat  $($Case.Fake)  $(if (-not $Ended) { 'hung' } elseif ($Started) { 'started' } else { 'stopped with the message' })"
            if (-not $Good) { $Said }
        }
    }
} finally { Remove-Item -LiteralPath $Fake; $env:VDS_FAKE = $null }
if ($Failed) { Write-Host "$Failed failed"; exit 1 }
