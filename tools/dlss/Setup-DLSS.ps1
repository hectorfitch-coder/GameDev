<#
.SYNOPSIS
  Extracts only what the DLSS test build needs from NVIDIA's Unreal plugin zip into the
  git-ignored folder ue5\VehicleDestructionSandbox\Plugins\NVIDIA. Safe to run again.
.EXAMPLE
  pwsh tools\dlss\Setup-DLSS.ps1 -Zip "$HOME\Downloads\2026.11.24_UE5.9_Preview2_DLSS4.5Plugin_v8.9.1_Beta.zip"
#>
param([Parameter(Mandatory)][string]$Zip)

$ErrorActionPreference = 'Stop'
$ExpectedSha256 = '774182b2abacb536db1e46b3b272919bf77bd4dd65d2c2c2a1142a5bdab41576'
$Plugins = 'DLSS', 'StreamlineCore', 'StreamlineDLSSG', 'StreamlineReflex', 'StreamlineNGXCommon'
$Dlls = @(
    'DLSS/Binaries/ThirdParty/Win64/nvngx_dlss.dll'
    'DLSS/Binaries/ThirdParty/Win64/nvngx_dlssd.dll'
) + @('sl.interposer', 'sl.common', 'sl.reflex', 'sl.pcl', 'sl.dlss_g', 'nvngx_dlssg', 'sl.deepdvc', 'nvngx_deepdvc' |
    ForEach-Object { "StreamlineCore/Binaries/ThirdParty/Win64/$_.dll" })

$Project = Join-Path $PSScriptRoot '..\..\ue5\VehicleDestructionSandbox'
$Dest = [IO.Path]::GetFullPath((Join-Path $Project 'Plugins\NVIDIA'))

$Zip = (Resolve-Path -LiteralPath $Zip).Path
$Actual = (Get-FileHash -LiteralPath $Zip -Algorithm SHA256).Hash
if ($Actual -ne $ExpectedSha256) {
    throw "This is not the expected NVIDIA plugin zip (SHA-256 $Actual). Expected $ExpectedSha256."
}

function Test-Wanted([string]$Relative) {
    $plugin, $rest = $Relative -split '/', 2
    if ($Plugins -notcontains $plugin -or -not $rest) { return $false }
    if ($Relative.Contains('..')) { return $false }
    if ($Dlls -contains $Relative) { return $true }
    if ($rest -eq "$plugin.uplugin") { return $true }
    if ($rest -notmatch '^(Source|Shaders|Config|Content|Resources)/') { return $false }
    # No binaries from the source tree, apart from the x64 NGX import libraries.
    if ($rest -match '\.(dll|exe|pdb|reg)$') { return $false }
    if ($rest -match '\.lib$') { return $rest -match '^Source/ThirdParty/NGX/Lib/x64/nvsdk_ngx_[ds](_dbg)?\.lib$' }
    return $true
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
$Staging = Join-Path ([IO.Path]::GetTempPath()) "vds-dlss-$([guid]::NewGuid().ToString('N'))"
$Archive = [IO.Compression.ZipFile]::OpenRead($Zip)
try {
    foreach ($Entry in $Archive.Entries) {
        if (-not $Entry.FullName.StartsWith('Plugins/') -or $Entry.FullName.EndsWith('/')) { continue }
        $Relative = $Entry.FullName.Substring('Plugins/'.Length)
        if (-not (Test-Wanted $Relative)) { continue }
        $Target = Join-Path $Staging $Relative
        New-Item -ItemType Directory -Force (Split-Path $Target) | Out-Null
        [IO.Compression.ZipFileExtensions]::ExtractToFile($Entry, $Target, $true)
    }

    foreach ($Dll in $Dlls) {
        $Path = Join-Path $Staging $Dll
        if (-not (Test-Path -LiteralPath $Path)) { throw "Missing from the zip: $Dll" }
        $Signature = Get-AuthenticodeSignature -LiteralPath $Path
        if ($Signature.Status -ne 'Valid' -or $Signature.SignerCertificate.Subject -notmatch 'O=NVIDIA Corporation(,|$)') {
            throw "$Dll is not validly signed by NVIDIA Corporation (status $($Signature.Status)). Nothing was installed."
        }
    }

    New-Item -ItemType Directory -Force $Dest | Out-Null
    foreach ($Plugin in $Plugins) {
        Copy-Item -LiteralPath (Join-Path $Staging $Plugin) -Destination $Dest -Recurse -Force
    }
}
finally {
    $Archive.Dispose()
    if (Test-Path -LiteralPath $Staging) { Remove-Item -LiteralPath $Staging -Recurse -Force }
}

Write-Host "NVIDIA plugins installed in $Dest (git-ignored; do not commit). Next: tools\dlss\Build-DLSS.ps1"
