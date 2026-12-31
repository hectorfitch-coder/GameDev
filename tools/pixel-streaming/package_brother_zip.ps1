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
    @{ Source = (Join-Path $ScriptDir 'Play-Pileup-Lab-MAX-RTX.bat'); Name = 'Play-Pileup-Lab-MAX-RTX.bat' },
    @{ Source = (Join-Path $RepoRoot 'Play-Pileup-Lab-MaxGraphics.bat'); Name = 'Play-Pileup-Lab-MaxGraphics.bat' },
    @{ Source = (Join-Path $ScriptDir 'Start-Pixel-Streaming-Host.bat'); Name = 'Start-Pixel-Streaming-Host.bat' },
    @{ Source = (Join-Path $ScriptDir 'README-FOR-BROTHER.txt'); Name = 'README-FOR-BROTHER.txt' },
    @{ Source = (Join-Path $ScriptDir 'AGENT-DLSS5-HANDOFF.md'); Name = 'AGENT-DLSS5-HANDOFF.md' }
)

# 1. Validate all helper source files exist.
$MissingHelpers = @()
foreach ($Helper in $HelperFiles) {
    if (-not (Test-Path -LiteralPath $Helper.Source -PathType Leaf)) {
        $MissingHelpers += $Helper.Source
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
    foreach ($Helper in $HelperFiles) {
        $Dst = Join-Path $PlannedPackageDir $Helper.Name
        Write-Host "  $($Helper.Source) -> $Dst"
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
foreach ($Helper in $HelperFiles) {
    $Dst = Join-Path $PackageDir $Helper.Name
    Copy-Item -LiteralPath $Helper.Source -Destination $Dst -Force
    Write-Host "Copied: $($Helper.Name) -> $Dst"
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
