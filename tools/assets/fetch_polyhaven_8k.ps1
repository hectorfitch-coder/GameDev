param(
    [ValidateSet('4k', '8k')]
    [string]$Resolution = '8k',
    [switch]$DryRun
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir = $PSScriptRoot
$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $ScriptDir '..\..'))
$TargetDir = Join-Path $RepoRoot 'ue5\VehicleDestructionSandbox\Content\Textures8K'

# Curated CC0 Poly Haven assets tailored for Pileup Lab's fictional highway & steel props.
$PbrAssets = @(
    @{ Id = 'asphalt_02';         Maps = @('Diffuse', 'nor_dx', 'Rough', 'AO'); Role = 'Highway road deck' },
    @{ Id = 'concrete_wall_008';  Maps = @('Diffuse', 'nor_dx', 'Rough', 'AO'); Role = 'Jersey barriers & blockades' },
    @{ Id = 'corrugated_iron';    Maps = @('Diffuse', 'nor_dx', 'Rough', 'Metal'); Role = 'Overhead gantries & launch ramps' }
)
$HdriAsset = @{ Id = 'kloofendal_48d_partly_cloudy_puresky'; Role = 'SkyLight / Lumen reflections HDRI (EXR)' }

Write-Host "Poly Haven CC0 Asset Fetcher (Resolution: $Resolution, DryRun: $DryRun)"
Write-Host "Target folder: $TargetDir"
Write-Host ''

if ($DryRun) {
    Write-Host '[DRY RUN] Planned downloads (no network requests made):'
    foreach ($Asset in $PbrAssets) {
        Write-Host ("  - PBR  {0,-22} ({1}) maps: {2} @ {3} from https://api.polyhaven.com/files/{0}" -f $Asset.Id, $Asset.Role, ($Asset.Maps -join ', '), $Resolution)
    }
    Write-Host ("  - HDRI {0,-22} ({1}) format: exr @ {2} from https://api.polyhaven.com/files/{0}" -f $HdriAsset.Id, $HdriAsset.Role, $Resolution)
    Write-Host ''
    Write-Host 'After downloading, import into UE 5.9 with Virtual Texture Streaming enabled and MaxTextureSize=8192.'
    Write-Host 'See docs/peak-graphics-8k-guide.md for exact material setup.'
    exit 0
}

New-Item -ItemType Directory -Force -Path $TargetDir | Out-Null
$Headers = @{ 'User-Agent' = 'PileupLab-UE59-AssetFetcher/1.0 (CC0)' }

foreach ($Asset in $PbrAssets) {
    $MetaUrl = "https://api.polyhaven.com/files/$($Asset.Id)"
    Write-Host "Fetching metadata: $MetaUrl"
    $Meta = Invoke-RestMethod -Uri $MetaUrl -Headers $Headers
    $AssetDir = Join-Path $TargetDir $Asset.Id
    New-Item -ItemType Directory -Force -Path $AssetDir | Out-Null

    foreach ($MapName in $Asset.Maps) {
        $MapObj = $Meta.$MapName
        if (-not $MapObj) {
            Write-Warning "Map '$MapName' not found for $($Asset.Id), skipping."
            continue
        }
        $ResObj = $MapObj.$Resolution
        if (-not $ResObj) {
            Write-Warning "Resolution '$Resolution' not found for $($Asset.Id)/$MapName, skipping."
            continue
        }
        $FormatProp = if ($ResObj.png) { $ResObj.png } elseif ($ResObj.jpg) { $ResObj.jpg } elseif ($ResObj.exr) { $ResObj.exr } else { $null }
        if (-not $FormatProp -or -not $FormatProp.url) {
            Write-Warning "No download URL for $($Asset.Id)/$MapName/$Resolution, skipping."
            continue
        }
        $FileName = Split-Path -Leaf ([Uri]$FormatProp.url).AbsolutePath
        $OutFile = Join-Path $AssetDir $FileName
        Write-Host "  Downloading $FileName -> $OutFile"
        Invoke-WebRequest -Uri $FormatProp.url -OutFile $OutFile -Headers $Headers
    }
}

$HdriMetaUrl = "https://api.polyhaven.com/files/$($HdriAsset.Id)"
Write-Host "Fetching HDRI metadata: $HdriMetaUrl"
$HdriMeta = Invoke-RestMethod -Uri $HdriMetaUrl -Headers $Headers
$HdriRes = $HdriMeta.hdri.$Resolution.exr
if ($HdriRes -and $HdriRes.url) {
    $HdriFile = Split-Path -Leaf ([Uri]$HdriRes.url).AbsolutePath
    $HdriOut = Join-Path $TargetDir $HdriFile
    Write-Host "  Downloading $HdriFile -> $HdriOut"
    Invoke-WebRequest -Uri $HdriRes.url -OutFile $HdriOut -Headers $Headers
} else {
    Write-Warning "HDRI URL not found for $($HdriAsset.Id) @ $Resolution."
}

Write-Host ''
Write-Host 'Done! Next: open UE 5.9 Editor and follow docs/peak-graphics-8k-guide.md to import as 8K Virtual Textures.'
exit 0
