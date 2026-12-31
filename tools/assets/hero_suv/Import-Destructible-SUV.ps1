<#
Imports the destructible (soft-body) SUV into /Game/SUV, so that "Destructible SUV" appears in the vehicle selector.
Works in Windows PowerShell 5.1 and later. Close the editor and the game first.
  .\Import-Destructible-SUV.ps1 -Source C:\path\to\vds-suv-package     the package, or its car folder
If the SUVDamage plugin is not in the project yet, the first run only copies it in: build the editor, then run this again.
Nothing is deleted. To import the car from scratch, remove Content\SUV yourself first.
#>
param(
  [Parameter(Mandatory = $true)][string]$Source,
  [string]$UnrealCmd = 'C:\Users\hecto\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
)
$ErrorActionPreference = 'Stop'

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$project = Join-Path $repo 'ue5\VehicleDestructionSandbox'
$uproject = Join-Path $project 'VehicleDestructionSandbox.uproject'
$plugin = Join-Path $project 'Plugins\SUVDamage'

$Source = (Resolve-Path $Source).Path
$car = if (Test-Path (Join-Path $Source 'SUV_manifest.json')) { $Source } else { Join-Path $Source 'car' }
foreach ($need in 'SUV_manifest.json', 'import_suv.py', 'import_damage.py', 'skinned', 'damage_textures') {
  if (-not (Test-Path (Join-Path $car $need))) { throw "$need not found in $car. Give -Source the SUV package or its car folder." }
}

if (-not (Test-Path (Join-Path $plugin 'SUVDamage.uplugin'))) {
  $from = Join-Path (Split-Path $car -Parent) 'Plugins\SUVDamage'
  if (-not (Test-Path (Join-Path $from 'SUVDamage.uplugin'))) { throw "The SUVDamage plugin is neither in the project nor at $from." }
  if (Test-Path $plugin) { throw "$plugin exists but has no SUVDamage.uplugin. Look inside, then move or delete it and run this again." }
  '=== Pileup Lab: Copying the SUVDamage plugin ==='
  New-Item -ItemType Directory -Path $plugin | Out-Null
  foreach ($item in 'Source', 'Resources', 'SUVDamage.uplugin') { Copy-Item (Join-Path $from $item) $plugin -Recurse }
  # The game needs a few added lines, such as the list of contacts. Git may have given the patch Windows line endings.
  $patch = Join-Path ([IO.Path]::GetTempPath()) 'SUVDamage-Pileup-Lab.patch'
  $text = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'SUVDamage-Pileup-Lab.patch')).Replace("`r`n", "`n")
  [IO.File]::WriteAllText($patch, $text)
  git -C $repo apply --unidiff-zero $patch
  if ($LASTEXITCODE -ne 0) { throw "The game's changes do not fit this version of the plugin. Delete $plugin, or merge SUVDamage-Pileup-Lab.patch by hand." }
  # The build rules look for the plugin, but only when they themselves have changed.
  (Get-Item (Join-Path $project 'Source\VDSVehicles\VDSVehicles.Build.cs')).LastWriteTime = Get-Date
  'Plugin copied. Now build the editor (VehicleDestructionSandboxEditor, Win64, Development), then run this script again.'
  return
}

if (-not (Test-Path $UnrealCmd)) { throw "UnrealEditor-Cmd.exe not found at $UnrealCmd. Give its place with -UnrealCmd." }
if (-not (Test-Path (Join-Path $plugin 'Binaries\Win64\UnrealEditor-SUVDamage.dll'))) {
  throw 'The SUVDamage plugin is not built yet. Build the editor (VehicleDestructionSandboxEditor, Win64, Development) first.'
}

function Invoke-ImportScript([string]$Script, [string]$Finished) {
  $log = Join-Path ([IO.Path]::GetTempPath()) ("Pileup-Lab-{0}.log" -f [IO.Path]::GetFileNameWithoutExtension($Script))
  & $UnrealCmd $uproject "-ExecutePythonScript=$Script" '-EnablePlugins=EditorScriptingUtilities' -unattended -nop4 -nosplash -dx11 -AllowCommandletRendering -stdout -FullStdOutLogOutput | Tee-Object -FilePath $log | Out-Host
  # The editor's exit code also counts unrelated errors, so go by the script's own last line.
  $last = Select-String -Path $log -Pattern $Finished | Select-Object -Last 1
  if (-not $last) { throw "$(Split-Path $Script -Leaf) did not finish. See $log" }
  $last.Line
}

$oldSource = $env:SUV_SOURCE
$env:SUV_SOURCE = $car
try {
  if (Test-Path (Join-Path $project 'Content\SUV\BP_SUV.uasset')) {
    'The car itself is already imported. Only the damage parts are made again.'
  }
  else {
    '=== Pileup Lab: Importing the destructible SUV (1 of 2) ==='
    Invoke-ImportScript (Join-Path $car 'import_suv.py') '\[SUV\] finished: '
  }
  '=== Pileup Lab: Importing its damage parts (2 of 2; compiles many shaders the first time) ==='
  $result = Invoke-ImportScript (Join-Path $car 'import_damage.py') '\[SUV\] damage import finished: '
  $result
}
finally { $env:SUV_SOURCE = $oldSource }

if (-not (Test-Path (Join-Path $project 'Content\SUV\BP_SUV_Destructible.uasset'))) { throw 'BP_SUV_Destructible was not made. Review the output above.' }
if ($result -notmatch 'problems: none') { Write-Warning 'The import reported problems. Review the output above.' }
'Done! Cook again or press Play in Play-Pileup-Lab.bat, then choose "Destructible SUV" under Your vehicle.'
