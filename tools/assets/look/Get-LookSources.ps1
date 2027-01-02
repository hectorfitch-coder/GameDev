<#
.SYNOPSIS
  Downloads the CC0 Poly Haven skies and ambient occlusion maps that build_look_assets.py imports.
.DESCRIPTION
  Files go outside the repository. Files already there are kept. Stops if Poly Haven has no such asset.
#>
param([Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'
$Headers = @{ 'User-Agent' = 'PBR-Asset-Fetcher/1.0' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

# Name in the game, Poly Haven asset, size of the picture that is drawn.
$Skies = @(
    @{ Name = 'Noon';       Id = 'qwantani_noon_puresky';           Size = '4k' },
    @{ Name = 'GoldenHour'; Id = 'qwantani_late_afternoon_puresky'; Size = '4k' },
    @{ Name = 'Dusk';       Id = 'qwantani_sunset_puresky';         Size = '4k' },
    @{ Name = 'Afterglow';  Id = 'belfast_sunset_puresky';          Size = '4k' },
    @{ Name = 'Midnight';   Id = 'qwantani_night_puresky';          Size = '4k' },
    @{ Name = 'Overcast';   Id = 'overcast_soil_puresky';           Size = '2k' }
)
$Occlusion = @('asphalt_02', 'concrete_wall_008', 'corrugated_iron', 'aerial_grass_rock')

function Save-File($Url, $File) {
    if ((Test-Path -LiteralPath $File) -and (Get-Item -LiteralPath $File).Length -gt 1024) { Write-Host "  [kept] $File"; return }
    Invoke-WebRequest -Uri $Url -Headers $Headers -OutFile "$File.part" -UseBasicParsing
    Move-Item -LiteralPath "$File.part" -Destination $File -Force
    Write-Host ("  [ok] {0} ({1:n1} MB)" -f $File, ((Get-Item -LiteralPath $File).Length / 1MB))
}

foreach ($Sky in $Skies) {
    $Files = (Invoke-RestMethod -Uri "https://api.polyhaven.com/files/$($Sky.Id)" -Headers $Headers).hdri
    if (-not $Files) { throw "Poly Haven has no sky called $($Sky.Id)." }
    Save-File $Files.($Sky.Size).exr.url (Join-Path $OutDir "T_Sky_$($Sky.Name).exr")
    Save-File $Files.'1k'.hdr.url (Join-Path $OutDir "$($Sky.Name)_1k.hdr") # only measured, not imported
}
foreach ($Id in $Occlusion) {
    $Files = Invoke-RestMethod -Uri "https://api.polyhaven.com/files/$Id" -Headers $Headers
    if (-not $Files.AO) { throw "Poly Haven has no ambient occlusion map for $Id." }
    Save-File $Files.AO.'2k'.jpg.url (Join-Path $OutDir "${Id}_AO.jpg")
}
