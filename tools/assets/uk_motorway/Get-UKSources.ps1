<#
.SYNOPSIS
  Downloads the CC0 Poly Haven textures and plants that build_uk_motorway.py imports. About 25 MB.
.DESCRIPTION
  Files go outside the repository. Files already there are kept. Stops if Poly Haven lacks one.
#>
param([Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'
$Headers = @{ 'User-Agent' = 'PBR-Asset-Fetcher/1.0' }
$Sources = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'sources.json') | ConvertFrom-Json

function Get-Files($Id) {
    Invoke-RestMethod -Uri "https://api.polyhaven.com/files/$Id" -Headers $Headers
}
function Save-File($Url, $File) {
    if (-not $Url) { throw "Poly Haven has no file for $File." }
    if ((Test-Path -LiteralPath $File) -and (Get-Item -LiteralPath $File).Length -gt 1024) { Write-Host "  [kept] $File"; return }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $File) | Out-Null
    Invoke-WebRequest -Uri $Url -Headers $Headers -OutFile "$File.part" -UseBasicParsing
    Move-Item -LiteralPath "$File.part" -Destination $File -Force
    Write-Host ("  [ok] {0} ({1:n1} MB)" -f $File, ((Get-Item -LiteralPath $File).Length / 1MB))
}

foreach ($Texture in $Sources.textures) {
    $Files = Get-Files $Texture.id
    foreach ($Map in $Texture.maps.PSObject.Properties) {
        Save-File $Files.($Map.Value).($Texture.size).jpg.url (Join-Path $OutDir "$($Texture.name)_$($Map.Name).jpg")
    }
}
foreach ($Plant in $Sources.plants) {
    $Files = Get-Files $Plant.id
    $Model = $Files.gltf.'1k'.gltf
    Save-File $Model.url (Join-Path $OutDir "$($Plant.id)/$($Plant.id).gltf")
    Save-File $Model.include."$($Plant.id).bin".url (Join-Path $OutDir "$($Plant.id)/$($Plant.id).bin")
    $Maps = @{ Colour = 'Diffuse'; Alpha = 'Alpha'; Normal = 'nor_dx'; ARM = 'arm' }
    if ($Plant.dry) { $Maps.Dry = 'dry_diff' }
    foreach ($Map in $Maps.GetEnumerator()) {
        Save-File $Files.($Map.Value).'1k'.jpg.url (Join-Path $OutDir "T_UK_$($Plant.name)_$($Map.Key).jpg")
    }
}
