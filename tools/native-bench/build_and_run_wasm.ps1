$ErrorActionPreference = "Stop"

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$OutDir = Join-Path $PSScriptRoot "out"
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$EmsdkDir = if ($env:WASM_EMSDK_ROOT) { $env:WASM_EMSDK_ROOT } else { "C:\emsdk" }
$EmsdkEnv = Join-Path $EmsdkDir "emsdk_env.bat"
if (-not (Test-Path $EmsdkEnv)) {
    throw "emsdk_env.bat not found at $EmsdkEnv. Install Emscripten 6.0.10 first."
}

$CoreInc = Join-Path $RepoRoot "ue5\VehicleDestructionSandbox\Source\VDSDeformation\Public"
$CoreSrc = Join-Path $RepoRoot "ue5\VehicleDestructionSandbox\Source\VDSDeformation\Private\Core"

$Sources = @(
    "$CoreSrc\DeformationLattice.cpp",
    "$CoreSrc\ChainReactionScorer.cpp",
    "$CoreSrc\BotAim.cpp",
    "$CoreSrc\CarHandling.cpp",
    "$CoreSrc\ChallengeRules.cpp",
    "$CoreSrc\DriveFeed.cpp",
    "$CoreSrc\JobRules.cpp",
    "$CoreSrc\MenuFlow.cpp",
    "$CoreSrc\TrafficLayout.cpp",
    "$CoreSrc\Scenery.cpp",
    "$CoreSrc\UKMotorway.cpp",
    "$CoreSrc\ScenarioModel.cpp",
    "$CoreSrc\FarTraffic.cpp",
    "$CoreSrc\TrafficFeed.cpp",
    "$CoreSrc\TrafficFlow.cpp",
    "$CoreSrc\TrafficLODSimulator.cpp",
    "$CoreSrc\VehicleParts.cpp"
    "$CoreSrc\InjuryModel.cpp"
    "$CoreSrc\CrashFeedback.cpp"
    "$CoreSrc\DrawnEffects.cpp"
)

$SrcArgs = ($Sources | ForEach-Object { "`"$_`"" }) -join " "
$TestSrc = "`"$PSScriptRoot\test_vds_core.cpp`""
$BenchSrc = "`"$PSScriptRoot\bench_vds_scale.cpp`""
$FeedbackSrc = "`"$PSScriptRoot\test_crash_feedback.cpp`""
$TestOut = "`"$OutDir\vds_tests_wasm.js`""
$BenchOut = "`"$OutDir\vds_benchmark_wasm.js`""
$FeedbackOut = "`"$OutDir\vds_feedback_tests_wasm.js`""

$Flags = "-std=c++17 -O2 -Wall -Wextra -Werror -msimd128 -sALLOW_MEMORY_GROWTH=1 -sENVIRONMENT=node"

Write-Host "=== Compiling VDS C++17 Core to WebAssembly (em++ -msimd128 -Werror) ==="
$Cmd = "set EMSDK_ARCH=x86_64&& call `"$EmsdkEnv`" >nul && em++ $Flags -I`"$CoreInc`" $SrcArgs $TestSrc -o $TestOut && em++ $Flags -I`"$CoreInc`" $SrcArgs $BenchSrc -o $BenchOut && em++ $Flags -I`"$CoreInc`" $SrcArgs $FeedbackSrc -o $FeedbackOut"
cmd /c $Cmd
if ($LASTEXITCODE -ne 0) {
    throw "em++ build failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Running WebAssembly Unit Tests (Node.js) ==="
node (Join-Path $OutDir "vds_tests_wasm.js")
if ($LASTEXITCODE -ne 0) {
    throw "Wasm unit tests failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Running WebAssembly Crash Feedback Tests (Node.js) ==="
node (Join-Path $OutDir "vds_feedback_tests_wasm.js")
if ($LASTEXITCODE -ne 0) {
    throw "Wasm crash feedback tests failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Running WebAssembly 10 / 25 / 50 / 100-Vehicle Scale Benchmark ==="
node (Join-Path $OutDir "vds_benchmark_wasm.js")
if ($LASTEXITCODE -ne 0) {
    throw "Wasm benchmark failed with exit code $LASTEXITCODE"
}
