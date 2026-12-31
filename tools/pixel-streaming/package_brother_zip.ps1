param(
    [switch]$DryRun
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir = $PSScriptRoot
$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $ScriptDir '..\..'))
$DistDir = Join-Path $RepoRoot 'dist'
$ZipPath = Join-Path $DistDir 'Pileup-Lab-Win64.zip'

$CandidateDirs = @(
    (Join-Path $DistDir 'Win64'),
    (Join-Path $DistDir 'Win64\Windows'),
    (Join-Path $DistDir 'Win64\WindowsNoEditor')
)

$HelperFiles = @(
    'Play-Pileup-Lab-MAX-RTX.bat',
    'Start-Pixel-Streaming-Host.bat',
    'README-FOR-BROTHER.txt',
    'AGENT-DLSS5-HANDOFF.md'
)

# 1. Validate all 4 helper source files exist.
$MissingHelpers = @()
foreach ($FileName in $HelperFiles) {
    $SourcePath = Join-Path $ScriptDir $FileName
    if (-not (Test-Path -LiteralPath $SourcePath -PathType Leaf)) {
        $MissingHelpers += $SourcePath
    }
}
if ($MissingHelpers.Count -gt 0) {
    Write-Error ("Missing required helper file(s):`n  " + ($MissingHelpers -join "`n  "))
    exit 1
}

# 2. Auto-locate packaged folder containing VehicleDestructionSandbox.exe.
$PackageDir = $null
foreach ($Candidate in $CandidateDirs) {
    $CandidateExe = Join-Path $Candidate 'VehicleDestructionSandbox.exe'
    if (Test-Path -LiteralPath $CandidateExe -PathType Leaf) {
        $PackageDir = $Candidate
        break
    }
}

$PlannedPackageDir = if ($PackageDir) { $PackageDir } else { $CandidateDirs[0] }
$ExePath = Join-Path $PlannedPackageDir 'VehicleDestructionSandbox.exe'
$ExeExists = Test-Path -LiteralPath $ExePath -PathType Leaf

if ($DryRun) {
    Write-Host '[DRY RUN] No files or folders in dist\ will be modified.'
    Write-Host "Repo root        : $RepoRoot"
    Write-Host "Package folder   : $PlannedPackageDir (exists=$([bool]$PackageDir))"
    Write-Host "Game executable  : $ExePath (exists=$ExeExists)"
    Write-Host 'Planned helper copies:'
    foreach ($FileName in $HelperFiles) {
        $Src = Join-Path $ScriptDir $FileName
        $Dst = Join-Path $PlannedPackageDir $FileName
        Write-Host "  $Src -> $Dst"
    }
    Write-Host "Planned zip path : $ZipPath"
    exit 0
}

# 3. Verify VehicleDestructionSandbox.exe exists before touching dist\.
if (-not $PackageDir) {
    Write-Error ("Packaged folder not found. Checked:`n  " + ($CandidateDirs -join "`n  "))
    exit 1
}
if (-not $ExeExists) {
    Write-Error "VehicleDestructionSandbox.exe not found at: $ExePath"
    exit 1
}

# 4. Copy helper files into the packaged folder root.
foreach ($FileName in $HelperFiles) {
    $Src = Join-Path $ScriptDir $FileName
    $Dst = Join-Path $PackageDir $FileName
    Copy-Item -LiteralPath $Src -Destination $Dst -Force
    Write-Host "Copied: $FileName -> $Dst"
}

# 5. Create zip archive, replacing any existing zip cleanly.
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (Test-Path -LiteralPath $ZipPath -PathType Leaf) {
    Remove-Item -LiteralPath $ZipPath -Force
}

[System.IO.Compression.ZipFile]::CreateFromDirectory(
    $PackageDir,
    $ZipPath,
    [System.IO.Compression.CompressionLevel]::Optimal,
    $false
)

# 6. Print exact zip path, size in MB, and file count.
$ZipItem = Get-Item -LiteralPath $ZipPath
$ZipSizeMB = [Math]::Round($ZipItem.Length / 1MB, 2)
$Archive = [System.IO.Compression.ZipFile]::OpenRead($ZipPath)
try {
    $FileCount = @($Archive.Entries | Where-Object { $_.FullName -notmatch '/$' }).Count
} finally {
    $Archive.Dispose()
}

Write-Host ''
Write-Host "Zip created : $($ZipItem.FullName)"
Write-Host "Size (MB)   : $ZipSizeMB"
Write-Host "File count  : $FileCount"
exit 0
