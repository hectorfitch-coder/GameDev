<#
.SYNOPSIS
  Packages the optional DLSS test build into a new folder, dist\Win64-DLSS-<date>-<time>, or dist\<OutputName>.
  It stops if that folder exists, so a build that was tested or released is never overwritten. The normal build is unchanged.
  It overwrites this checkout's editor binaries: rebuild normally before using it for the normal game.
#>
param(
    [string]$EngineDir = "$HOME\Epic Games\UE_5.9",
    [ValidateRange(1, 64)][int]$Jobs = 3, # compile jobs at once: each can need over 1.5 GB of memory
    [ValidatePattern('^Win64-[\w-]+$')][string]$OutputName = "Win64-DLSS-$(Get-Date -Format 'yyyyMMdd-HHmm')"
)

$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Project = Join-Path $Root 'ue5\VehicleDestructionSandbox\VehicleDestructionSandbox.uproject'
$Nvidia = Join-Path $Root 'ue5\VehicleDestructionSandbox\Plugins\NVIDIA\DLSS\DLSS.uplugin'
# Call the engine's own x64 .NET directly: on a Windows ARM PC the batch files pick the ARM one, which cannot package.
$DotNet = (Get-ChildItem (Join-Path $EngineDir 'Engine\Binaries\ThirdParty\DotNet') -Recurse -Filter dotnet.exe -ErrorAction SilentlyContinue |
    Where-Object FullName -match 'win-x64' | Select-Object -First 1).FullName
if (-not $DotNet) { throw "The engine's x64 dotnet.exe was not found under $EngineDir (pass -EngineDir)." }
$env:DOTNET_ROOT = Split-Path $DotNet
$env:DOTNET_MULTILEVEL_LOOKUP = '0'
$Ubt = Join-Path $EngineDir 'Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.dll'
$Uat = Join-Path $EngineDir 'Engine\Binaries\DotNET\AutomationTool\AutomationTool.dll'
if (-not (Test-Path -LiteralPath $Nvidia)) { throw 'NVIDIA plugins not installed. Run tools\dlss\Setup-DLSS.ps1 first.' }

# NVIDIA's logo for the credits page is kept out of Git and shipped as a loose file.
$Logo = Join-Path $Root 'ue5\VehicleDestructionSandbox\Content\NVIDIA\nvidia_logo.png'
if (-not (Test-Path -LiteralPath $Logo)) { throw "NVIDIA logo missing: $Logo (the credits page needs it)." }

# The photographed skies are too large for Git. Without them the game silently keeps its computed sky.
foreach ($Name in 'Noon', 'GoldenHour', 'Afterglow', 'Dusk', 'Midnight', 'Overcast') {
    $Sky = Join-Path $Root "ue5\VehicleDestructionSandbox\Content\Skies\MI_VDS_Sky_$Name.uasset"
    if (-not (Test-Path -LiteralPath $Sky)) { throw "Photographed skies missing: $Sky. Run tools\assets\look\build_look_assets.py, or copy Content\Skies from a checkout that has it." }
}

# The terms for players go in the top folder of the download, next to the launchers.
$Terms = Join-Path $PSScriptRoot 'PLAYER-TERMS.txt'
if (-not (Test-Path -LiteralPath $Terms)) { throw "The player terms are missing: $Terms." }

$Plugins = 'DLSS', 'StreamlineCore', 'StreamlineDLSSG', 'StreamlineReflex', 'StreamlineNGXCommon', 'VDSNeuralRendering'
$Final = Join-Path $Root "dist\$OutputName"
$Archive = "$Final.partial" # gets its real name as the last step, so a failed build never looks finished
foreach ($Path in $Final, $Archive) { if (Test-Path -LiteralPath $Path) { throw "$Path exists. Choose another -OutputName: builds are not overwritten." } }

# The .uproject leaves these plugins off. UnrealBuildTool reads -EnablePlugin, the cooker reads -EnablePlugins.
# -ubtargs reaches only the game target, so build the editor (the cooker) with the plugins first,
# then stop BuildCookRun rebuilding it without them (-nocompileeditor).
# Do not use BuildCookRun's own -EnablePlugins: UE 5.9 drops its closing quote, and the cooker then waits on a hidden
# "Missing Plugin" window.
# The SUV damage plugin is not in Git and gets swapped by hand. Swapped files can carry old dates, which the compiler takes for
# unchanged, and a game built from two versions of it runs but shows no damage. So its contents decide, not the dates.
$Suv = Join-Path $Root 'ue5\VehicleDestructionSandbox\Plugins\SUVDamage'; $SuvUser = Join-Path $Root 'ue5\VehicleDestructionSandbox\Source\VDSVehicles\Private\VDSSoftBody.cpp'
$SuvMark = Join-Path $Root 'ue5\VehicleDestructionSandbox\Intermediate\SUVDamage.sha256'; $SuvHash = 'no plugin'; $SuvRebuild = $false
if (Test-Path -LiteralPath "$Suv\Source") {
    $SuvFiles = @(Get-ChildItem -LiteralPath "$Suv\Source" -Recurse -File | Sort-Object FullName) + @(Get-Item "$Suv\*.uplugin")
    $List = ($SuvFiles | ForEach-Object { "$($_.FullName.Substring($Suv.Length)) $((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash)" }) -join "`n"
    $SuvHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($List)))
    $Last = if (Test-Path -LiteralPath $SuvMark) { (Get-Content -LiteralPath $SuvMark -Raw).Trim() }
    if ($Last -ne $SuvHash) {
        $SuvRebuild = $true; $Now = Get-Date
        foreach ($File in $SuvFiles + @(Get-Item -LiteralPath $SuvUser)) { $File.LastWriteTime = $Now }
        Write-Host 'The SUV damage plugin differs from the last build: compiling it and VDSSoftBody.cpp again.'
    }
}
New-Item -ItemType Directory -Force (Split-Path $SuvMark) | Out-Null
'unfinished' | Set-Content -LiteralPath $SuvMark # so that a build that stops halfway is not trusted by the next
function Assert-SuvCompiled([string[]]$Lines, [string]$Which) {
    if (-not $SuvRebuild) { return }
    foreach ($Need in 'VDSSoftBody\.cpp', '(SUVDamageComponent|Module\.SUVDamage(\.\d+_of_\d+)?)\.cpp') {
        if (-not ($Lines -match "Compile \[x64\] $Need")) { throw "The $Which build did not compile $Need again, so it may mix two versions of the SUV damage plugin." }
    }
}

Push-Location $EngineDir
& $DotNet $Ubt VehicleDestructionSandboxEditor Win64 Development "-Project=$Project" -WaitMutex -FromMsBuild -NoUBA "-MaxParallelActions=$Jobs" "-EnablePlugin=$($Plugins -join '+')" | Tee-Object -Variable EditorLines
if ($LASTEXITCODE -ne 0) { throw "Editor build failed ($LASTEXITCODE)." }
Assert-SuvCompiled $EditorLines 'editor'

& $DotNet $Uat BuildCookRun "-project=$Project" -noP4 -platform=Win64 -clientconfig=Development `
    -cook -build -nocompileeditor -stage -pak -archive -map=/Engine/Maps/Templates/Template_Default -unattended -utf8output `
    "-stagingdirectory=$(Join-Path $Root 'dist\Staged-DLSS')" "-archivedirectory=$Archive" `
    "-ubtargs=-NoUBA -MaxParallelActions=$Jobs -EnablePlugin=$($Plugins -join '+')" `
    "-AdditionalCookerOptions=-EnablePlugins=$($Plugins -join ',')" | Tee-Object -Variable GameLines
if ($LASTEXITCODE -ne 0) { throw "BuildCookRun failed ($LASTEXITCODE)." }
Assert-SuvCompiled $GameLines 'game'
$SuvHash | Set-Content -LiteralPath $SuvMark
Pop-Location

# Licence texts and notices travel with the build (see tools\dlss\LICENSING.md).
$Exe = Get-ChildItem -LiteralPath $Archive -Recurse -Filter 'VehicleDestructionSandbox.exe' | Select-Object -First 1
if (-not $Exe) { throw "Packaged executable not found under $Archive." }
$Licences = Join-Path $Exe.DirectoryName 'Licences'
New-Item -ItemType Directory -Force $Licences | Out-Null
$NeuralPlugin = Join-Path $Root 'ue5\VehicleDestructionSandbox\Plugins\VDSNeuralRendering'
Copy-Item (Join-Path $Root 'ue5\VehicleDestructionSandbox\Plugins\NVIDIA\DLSS\Source\ThirdParty\NGX\LICENSE.txt') (Join-Path $Licences 'NVIDIA-DLSS-LICENSE.txt') -Force
Copy-Item (Join-Path $PSScriptRoot 'THIRD-PARTY-NOTICES.txt') $Licences -Force
Copy-Item (Join-Path $NeuralPlugin 'LICENSE') (Join-Path $Licences 'DLSS5ForUE5-MIT-LICENSE.txt') -Force
Copy-Item (Join-Path $NeuralPlugin 'NOTICE.md') (Join-Path $Licences 'DLSS5ForUE5-NOTICE.md') -Force
Copy-Item (Join-Path $Root 'ue5\VehicleDestructionSandbox\Content\UI\Fonts\OFL.txt') (Join-Path $Licences 'BarlowCondensed-OFL.txt') -Force

$PackedTerms = Join-Path $Exe.DirectoryName 'PLAYER-TERMS.txt'
Copy-Item -LiteralPath $Terms $PackedTerms -Force
if (-not (Test-Path -LiteralPath $PackedTerms) -or (Get-Item -LiteralPath $PackedTerms).Length -eq 0) { throw "The player terms are not in the package: $PackedTerms." }

$Paks = Get-ChildItem -LiteralPath $Archive -Recurse -Directory -Filter 'Paks' |
    Where-Object { $_.Parent.Parent.Name -eq 'VehicleDestructionSandbox' } | Select-Object -First 1
if (-not $Paks) { throw "Packaged Content\Paks not found under $Archive." }
$LogoDir = Join-Path $Paks.Parent.FullName 'NVIDIA'
New-Item -ItemType Directory -Force $LogoDir | Out-Null
Copy-Item -LiteralPath $Logo $LogoDir -Force
if (-not (Test-Path -LiteralPath (Join-Path $LogoDir 'nvidia_logo.png'))) { throw "NVIDIA logo was not staged into $LogoDir." }

# The start-up picture. It holds NVIDIA's logo, so it is made here from that file and is not in Git or in the normal build.
$Splash = Join-Path $Paks.Parent.FullName 'Splash\Splash.bmp'
& (Join-Path $PSScriptRoot 'Make-Splash.ps1') -Logo $Logo -Out $Splash
if (-not (Test-Path -LiteralPath $Splash) -or (Get-Item -LiteralPath $Splash).Length -lt 2MB) { throw "The start-up picture is not in the package: $Splash." }

# The launchers and the speed test go next to the exe, so a copy of that folder starts on another PC.
Copy-Item (Join-Path $Root 'Play-Pileup-Lab-DLSS.bat'), (Join-Path $Root 'Play-Pileup-Lab-DLSS-Safe.bat'), (Join-Path $Root 'Speed-Test.bat') $Exe.DirectoryName -Force

$Forbidden = Get-ChildItem -LiteralPath $Archive -Recurse -Filter 'nvngx_dlssnr.dll'
if ($Forbidden) { throw "nvngx_dlssnr.dll must not be in the build: $($Forbidden.FullName -join ', ')" }
$Launcher = $Exe.DirectoryName.Replace($Archive, $Final)
# Windows can hold new files for a moment (virus scan, indexing), so try for up to two minutes.
foreach ($Try in 1..24) {
    try { Rename-Item -LiteralPath $Archive -NewName $OutputName -ErrorAction Stop; break }
    catch { if ($Try -eq 24) { throw }; Start-Sleep 5 }
}
Write-Host "DLSS build: $Final. Start it with the Play-Pileup-Lab-DLSS.bat in $Launcher."
