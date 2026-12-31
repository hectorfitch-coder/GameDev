param(
    [string]$OutDir = "c:\Users\hecto\code\vehicle-destruction-sandbox\ue5\VehicleDestructionSandbox\Content\RawTextures",
    [string]$Resolution = "4k"
)

$ErrorActionPreference = "Stop"

$Assets = @(
    @{ Id = "asphalt_02";        Maps = @("Diffuse", "nor_dx", "Rough") },
    @{ Id = "concrete_wall_008"; Maps = @("Diffuse", "nor_dx", "Rough") },
    @{ Id = "corrugated_iron";   Maps = @("Diffuse", "nor_dx", "Rough", "Metal") },
    @{ Id = "aerial_grass_rock"; Maps = @("Diffuse", "nor_dx", "Rough") }
)

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$Headers = @{ "User-Agent" = "PileupLab-PBR-Fetcher/1.0" }

foreach ($Asset in $Assets) {
    $Id = $Asset.Id
    $ApiUrl = "https://api.polyhaven.com/files/$Id"
    Write-Host "Fetching metadata: $ApiUrl"
    $Meta = Invoke-RestMethod -Uri $ApiUrl -Headers $Headers -Method Get

    $AssetDir = Join-Path $OutDir $Id
    New-Item -ItemType Directory -Force -Path $AssetDir | Out-Null

    foreach ($Map in $Asset.Maps) {
        $MapObj = $Meta.$Map
        if (-not $MapObj) {
            Write-Warning "Map '$Map' not found for '$Id'; skipping."
            continue
        }
        $ResObj = $MapObj.$Resolution
        if (-not $ResObj) {
            Write-Warning "Resolution '$Resolution' not found for '$Id/$Map'; skipping."
            continue
        }
        $JpgInfo = $ResObj.jpg
        if (-not $JpgInfo -or -not $JpgInfo.url) {
            Write-Warning "JPG URL not found for '$Id/$Map/$Resolution'; skipping."
            continue
        }

        $FileName = "${Id}_${Map}_${Resolution}.jpg"
        $DestPath = Join-Path $AssetDir $FileName

        if ((Test-Path $DestPath) -and ((Get-Item $DestPath).Length -gt 1024)) {
            Write-Host "  [cached] $FileName ($([math]::Round((Get-Item $DestPath).Length / 1MB, 2)) MB)"
            continue
        }

        Write-Host "  Downloading $FileName ..."
        Invoke-WebRequest -Uri $JpgInfo.url -Headers $Headers -OutFile $DestPath -UseBasicParsing
        $SizeMB = [math]::Round((Get-Item $DestPath).Length / 1MB, 2)
        Write-Host "  [ok] $FileName ($SizeMB MB)"
    }
}

Write-Host "Done. Raw textures saved to $OutDir"
