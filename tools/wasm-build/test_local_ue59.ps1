[CmdletBinding()]
param(
    [string]$EngineDir = "",
    [string]$EmsdkDir = "C:\emsdk",
    [string]$OutputDir = "C:\VDS-WebBuild",
    [switch]$CheckOnly,
    [switch]$PackageWasm,
    [switch]$LaunchEditor
)

$ErrorActionPreference = "Stop"

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$ProjectFile = Join-Path $RepoRoot "ue5\VehicleDestructionSandbox\VehicleDestructionSandbox.uproject"
$HeadersFile = Join-Path $PSScriptRoot "static-hosting\_headers"

# Auto-detect UE 5.9 install path if not passed explicitly.
if (-not $EngineDir) {
    $DefaultPath = "C:\Program Files\Epic Games\UE_5.9"
    $RegPath = (Get-ItemProperty "HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9" -ErrorAction SilentlyContinue).InstalledDirectory
    if (Test-Path $DefaultPath) {
        $EngineDir = $DefaultPath
    } elseif ($RegPath -and (Test-Path $RegPath)) {
        $EngineDir = $RegPath
    }
}

$RunUat = if ($EngineDir) { Join-Path $EngineDir "Engine\Build\BatchFiles\RunUAT.bat" } else { "" }
$BuildBat = if ($EngineDir) { Join-Path $EngineDir "Engine\Build\BatchFiles\Build.bat" } else { "" }
$EditorExe = if ($EngineDir) { Join-Path $EngineDir "Engine\Binaries\Win64\UnrealEditor.exe" } else { "" }

Write-Host "=== Vehicle Destruction Sandbox — Local UE 5.9 Check & Build ==="
Write-Host "Project file : $ProjectFile"
Write-Host "UE 5.9 dir   : $(if ($EngineDir) { $EngineDir } else { 'NOT FOUND YET (still downloading?)' })"
Write-Host "RunUAT       : $(if ($RunUat -and (Test-Path $RunUat)) { 'Found [OK]' } else { 'Missing' })"
Write-Host "WASM_EMSDK   : $([Environment]::GetEnvironmentVariable('WASM_EMSDK_ROOT', 'User'))"
Write-Host "EMSDK_ARCH   : $([Environment]::GetEnvironmentVariable('EMSDK_ARCH', 'User'))"
Write-Host "emsdk folder : $(if (Test-Path (Join-Path $EmsdkDir 'emsdk_env.bat')) { 'Found [OK]' } else { 'Missing' })"
Write-Host ""

if ($CheckOnly) {
    if ($RunUat -and (Test-Path $RunUat)) {
        Write-Host "READY — UE 5.9 appears installed. Re-run without -CheckOnly to verify Wasm SDK & build."
    } else {
        Write-Host "WAITING — UE 5.9 download/install is not complete yet."
    }
    exit 0
}

if (-not ($RunUat -and (Test-Path $RunUat))) {
    throw "UE 5.9 not found. Wait for Epic Games Launcher download to finish or pass -EngineDir."
}

$env:WASM_EMSDK_ROOT = $EmsdkDir
$env:EMSDK_ARCH = "x86_64"

Write-Host "=== [1/4] Verifying Wasm SDK via Turnkey ==="
& $RunUat Turnkey -command=VerifySdk -platform=Wasm
if ($LASTEXITCODE -ne 0) {
    Write-Warning "Turnkey VerifySdk -platform=Wasm exited $LASTEXITCODE (inspect output above)."
}

Write-Host "=== [2/4] Building VehicleDestructionSandboxEditor Win64 Development ==="
& $BuildBat VehicleDestructionSandboxEditor Win64 Development -Project="$ProjectFile" -WaitMutex -FromMsBuild
if ($LASTEXITCODE -ne 0) {
    throw "Editor build failed with exit code $LASTEXITCODE"
}

if ($PackageWasm) {
    Write-Host "=== [3/4] Packaging for Wasm/WebGPU -> $OutputDir ==="
    New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
    & $RunUat BuildCookRun `
        -project="$ProjectFile" `
        -noP4 `
        -platform=Wasm `
        -clientconfig=Development `
        -cook -build -stage -pak -archive `
        -archivedirectory="$OutputDir"
    if ($LASTEXITCODE -ne 0) {
        throw "BuildCookRun -platform=Wasm failed with exit code $LASTEXITCODE"
    }
    Copy-Item -Force -Path $HeadersFile -Destination (Join-Path $OutputDir "_headers")
    Write-Host "Packaged static build + _headers at $OutputDir"
}

if ($LaunchEditor) {
    Write-Host "=== [4/4] Launching UE 5.9 Editor with -dx11 ==="
    Start-Process -FilePath $EditorExe -ArgumentList "`"$ProjectFile`" -dx11"
}
