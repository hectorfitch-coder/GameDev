[CmdletBinding()]
param(
    [string]$UeSourceDir = "C:\UE59",
    [string]$UseInstalledEngine = "",
    [string]$EmsdkDir = "C:\emsdk",
    [string]$OutputDir = "C:\VDS-WebBuild",
    [string]$InstalledBuildDir = "C:\UE59-Installed",
    [string]$EmsdkVersion = "6.0.10",
    [switch]$SkipEngineBuild,
    [switch]$MakeInstalledBuild,
    [switch]$IncludeRmc,
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$ProjectFile = Join-Path $RepoRoot "ue5\VehicleDestructionSandbox\VehicleDestructionSandbox.uproject"
$HeadersFile = Join-Path $PSScriptRoot "static-hosting\_headers"
$EngineRoot = if ($UseInstalledEngine) { $UseInstalledEngine } else { $UeSourceDir }
$RunUat = Join-Path $EngineRoot "Engine\Build\BatchFiles\RunUAT.bat"

Write-Host "=== Vehicle Destruction Sandbox — UE 5.9 WebAssembly/WebGPU Build Kit ==="
Write-Host "Project file     : $ProjectFile"
Write-Host "Engine root      : $EngineRoot $(if ($UseInstalledEngine) { '(pre-installed/reusable)' } else { '(source build)' })"
Write-Host "Emscripten       : $EmsdkDir (pinned $EmsdkVersion)"
Write-Host "Output dir       : $OutputDir"
if ($MakeInstalledBuild) {
    Write-Host "Installed export : $InstalledBuildDir (copy home on USB SSD to avoid rebuilding UE 5.9)"
}
Write-Host "Mode             : $(if ($DryRun) { 'DRY RUN (no installs or downloads)' } else { 'LIVE BUILD' })"
Write-Host ""

# --- Pre-flight checks ---
$Arch = $env:PROCESSOR_ARCHITECTURE
$RamGb = [math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB, 1)
$DriveLetter = (Split-Path -Qualifier $EngineRoot).TrimEnd(':')
$FreeGb = 0.0
$Disk = Get-PSDrive -Name $DriveLetter -ErrorAction SilentlyContinue
if ($Disk) { $FreeGb = [math]::Round($Disk.Free / 1GB, 1) }

$VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$HasVs2022 = $false
if (Test-Path $VsWhere) {
    $VsJson = & $VsWhere -version "[17.0,18.0)" -format json 2>$null
    if ($VsJson -and $VsJson -ne "[]") { $HasVs2022 = $true }
}

$HasGit = [bool](Get-Command git -ErrorAction SilentlyContinue)

Write-Host "Pre-flight:"
Write-Host "  Architecture : $Arch $(if ($Arch -eq 'AMD64') { '[OK]' } else { '[WARN: UE 5.9 source/Installed builds require Windows x64 / AMD64]' })"
Write-Host "  RAM          : ${RamGb} GB $(if ($RamGb -ge 32) { '[OK]' } else { '[WARN: Recommend >= 32 GB RAM]' })"
Write-Host "  Free disk ($DriveLetter`:): ${FreeGb} GB $(if ($FreeGb -ge 220) { '[OK]' } else { '[WARN: Recommend >= 220 GB free SSD for source build]' })"
Write-Host "  VS 2022      : $(if ($HasVs2022) { 'Detected [OK]' } else { 'Not found [WARN]' })"
Write-Host "  Git          : $(if ($HasGit) { 'Detected [OK]' } else { 'Not found [WARN]' })"
Write-Host "  UProject     : $(if (Test-Path $ProjectFile) { 'Found [OK]' } else { 'Missing [ERROR]' })"
Write-Host "  _headers     : $(if (Test-Path $HeadersFile) { 'Found [OK]' } else { 'Missing [ERROR]' })"
Write-Host ""

if (-not (Test-Path $ProjectFile)) {
    throw "Project file not found: $ProjectFile"
}
if (-not (Test-Path $HeadersFile)) {
    throw "Static hosting _headers file not found: $HeadersFile"
}

if ($DryRun) {
    Write-Host "Planned steps (skipped because -DryRun was passed):"
    if (-not $UseInstalledEngine -and -not $SkipEngineBuild) {
        Write-Host "  1. Check GitHub access to https://github.com/EpicGames/UnrealEngine.git (branch 5.9)"
    } else {
        Write-Host "  1. [Skipped] Using existing UE 5.9 engine at $EngineRoot"
    }
    Write-Host "  2. Install & activate pinned Emscripten SDK $EmsdkVersion at $EmsdkDir; set WASM_EMSDK_ROOT"
    if (-not $UseInstalledEngine -and -not $SkipEngineBuild) {
        Write-Host "  3. Clone UE 5.9 -> $UeSourceDir, run Setup.bat, GenerateProjectFiles.bat, build UnrealEditor Win64 Development"
    } else {
        Write-Host "  3. [Skipped] Reusing UE 5.9 engine at $EngineRoot (no engine recompile)"
    }
    if ($MakeInstalledBuild) {
        Write-Host "  3b. Build reusable UE 5.9 Installed Build -> $InstalledBuildDir (BuildGraph Make Installed Build Win64)"
    }
    Write-Host "  4. Verify Wasm SDK: RunUAT.bat Turnkey -command=VerifySdk -platform=Wasm"
    if ($IncludeRmc) {
        Write-Host "  5. Clone MIT RealtimeMeshComponent Core into Plugins/RealtimeMeshComponent"
    } else {
        Write-Host "  5. [Optional] Pass -IncludeRmc to vendor MIT RealtimeMeshComponent Core"
    }
    Write-Host "  6. Package Wasm/WebGPU: RunUAT.bat BuildCookRun -project=`"$ProjectFile`" -platform=Wasm -clientconfig=Shipping -cook -build -stage -package -pak -archive -AdditionalCookerOptions=-NEVERCOOKDIR=/Game/SUV -archivedirectory=`"$OutputDir`""
    Write-Host "  7. Copy static-hosting/_headers into $OutputDir for COOP/COEP SharedArrayBuffer support"
    Write-Host ""
    Write-Host "Dry run complete — zero files modified and zero software installed."
    exit 0
}

# --- Enforce live-build prerequisites ---
if (-not $UseInstalledEngine -and -not $SkipEngineBuild -and $Arch -ne "AMD64") {
    throw "Refusing to run live UE 5.9 source build on $Arch. Run on a Windows x64 (AMD64) machine or pass -UseInstalledEngine."
}
if (-not $HasGit) { throw "Git is required." }
if (-not $HasVs2022) { throw "Visual Studio 2022 (with C++ desktop & game workloads) is required." }

# Step 1: Verify EpicGames/UnrealEngine GitHub access (source build only)
if (-not $UseInstalledEngine -and -not $SkipEngineBuild) {
    Write-Host "=== [1/7] Verifying access to EpicGames/UnrealEngine ==="
    git ls-remote --heads https://github.com/EpicGames/UnrealEngine.git 5.9 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "Cannot access EpicGames/UnrealEngine. Link your GitHub account to Epic Games first."
    }
} else {
    Write-Host "=== [1/7] Skipping GitHub source check (reusing $EngineRoot) ==="
}

# Step 2: Install pinned Emscripten SDK 6.0.10
Write-Host "=== [2/7] Setting up Emscripten SDK $EmsdkVersion at $EmsdkDir ==="
if (-not (Test-Path (Join-Path $EmsdkDir "emsdk.bat"))) {
    git clone https://github.com/emscripten-core/emsdk.git $EmsdkDir
    if ($LASTEXITCODE -ne 0) { throw "Failed to clone emsdk." }
}
Push-Location $EmsdkDir
try {
    & .\emsdk.bat install $EmsdkVersion
    if ($LASTEXITCODE -ne 0) { throw "emsdk install $EmsdkVersion failed." }
    & .\emsdk.bat activate $EmsdkVersion --permanent
    if ($LASTEXITCODE -ne 0) { throw "emsdk activate $EmsdkVersion failed." }
} finally {
    Pop-Location
}
$env:WASM_EMSDK_ROOT = $EmsdkDir
[Environment]::SetEnvironmentVariable("WASM_EMSDK_ROOT", $EmsdkDir, "User")

# Step 3: Clone & build UE 5.9 source (unless reusing pre-installed/brother-built engine)
if (-not $UseInstalledEngine -and -not $SkipEngineBuild) {
    Write-Host "=== [3/7] Cloning & building Unreal Engine 5.9 source at $UeSourceDir ==="
    if (-not (Test-Path (Join-Path $UeSourceDir "Setup.bat"))) {
        git clone --depth 1 --branch 5.9 https://github.com/EpicGames/UnrealEngine.git $UeSourceDir
        if ($LASTEXITCODE -ne 0) { throw "Failed to clone Unreal Engine 5.9." }
    }
    Push-Location $UeSourceDir
    try {
        & .\Setup.bat
        if ($LASTEXITCODE -ne 0) { throw "Setup.bat failed." }
        & .\GenerateProjectFiles.bat
        if ($LASTEXITCODE -ne 0) { throw "GenerateProjectFiles.bat failed." }
        $BuildBat = Join-Path $UeSourceDir "Engine\Build\BatchFiles\Build.bat"
        & $BuildBat UnrealEditor Win64 Development -WaitMutex -FromMsBuild
        if ($LASTEXITCODE -ne 0) { throw "UnrealEditor Win64 Development build failed." }
    } finally {
        Pop-Location
    }
} else {
    Write-Host "=== [3/7] Skipping engine build (reusing $EngineRoot) ==="
}

# Step 3b: Optional reusable Installed Build so the brother only compiles UE 5.9 ONCE
if (-not (Test-Path $RunUat)) { throw "RunUAT.bat not found at $RunUat" }
if ($MakeInstalledBuild) {
    Write-Host "=== [3b/7] Creating reusable UE 5.9 Installed Build at $InstalledBuildDir ==="
    & $RunUat BuildGraph `
        -target="Make Installed Build Win64" `
        -script=Engine/Build/InstalledEngineBuild.xml `
        -set:HostPlatformOnly=true `
        -set:WithDDC=false `
        -set:SignExecutables=false `
        -set:GameConfigurations=Development\;Shipping `
        -set:BuiltDirectory="$InstalledBuildDir"
    if ($LASTEXITCODE -ne 0) { throw "Make Installed Build failed." }
    Write-Host "Reusable Installed Build ready at: $InstalledBuildDir"
    Write-Host "Copy this folder to an external SSD and pass -UseInstalledEngine `"$InstalledBuildDir`" next time!"
}

# Step 4: Verify Wasm SDK
Write-Host "=== [4/7] Verifying Wasm SDK via Turnkey ==="
& $RunUat Turnkey -command=VerifySdk -platform=Wasm
if ($LASTEXITCODE -ne 0) { throw "Turnkey Wasm SDK verification failed." }

# Step 5: Optionally vendor MIT RealtimeMeshComponent Core
if ($IncludeRmc) {
    $RmcDir = Join-Path $RepoRoot "ue5\VehicleDestructionSandbox\Plugins\RealtimeMeshComponent"
    Write-Host "=== [5/7] Vendoring MIT RealtimeMeshComponent Core ==="
    if (-not (Test-Path $RmcDir)) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $RmcDir) | Out-Null
        git clone --depth 1 https://github.com/TriAxis-Games/RealtimeMeshComponent.git $RmcDir
        if ($LASTEXITCODE -ne 0) { throw "Failed to clone RealtimeMeshComponent." }
    }
} else {
    Write-Host "=== [5/7] Skipping optional RealtimeMeshComponent clone ==="
}

# Step 6: Cook & package for Wasm/WebGPU
Write-Host "=== [6/7] Packaging VehicleDestructionSandbox for Wasm/WebGPU ==="
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
# The web build has no SUVDamage plugin, so the destructible SUV must stay out of its cook.
& $RunUat BuildCookRun `
    -project="$ProjectFile" `
    -noP4 `
    -platform=Wasm `
    -clientconfig=Shipping `
    -cook -build -stage -package -pak -archive `
    "-AdditionalCookerOptions=-NEVERCOOKDIR=/Game/SUV" `
    -archivedirectory="$OutputDir"
if ($LASTEXITCODE -ne 0) { throw "BuildCookRun for Wasm failed." }

# Step 7: Copy COOP/COEP _headers for static hosting (Cloudflare Pages / Netlify)
Write-Host "=== [7/7] Copying static hosting _headers into $OutputDir ==="
Copy-Item -Force -Path $HeadersFile -Destination (Join-Path $OutputDir "_headers")

Write-Host ""
Write-Host "Done! Static WebAssembly/WebGPU output ready at: $OutputDir"
Write-Host "Host on Cloudflare Pages / Netlify (uses _headers automatically for COOP/COEP SharedArrayBuffer)."
