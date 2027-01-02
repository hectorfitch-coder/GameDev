$ErrorActionPreference = "Stop"

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$OutDir = Join-Path $PSScriptRoot "out"
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$VcVars = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
if (-not (Test-Path $VcVars)) {
    throw "vcvarsall.bat not found at $VcVars"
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
$DrawnSrc = "`"$PSScriptRoot\test_drawn_effects.cpp`""
$TestExe = "`"$OutDir\vds_tests.exe`""
$BenchExe = "`"$OutDir\vds_benchmark.exe`""
$FeedbackExe = "`"$OutDir\vds_feedback_tests.exe`""
$HandlingSrc = "`"$PSScriptRoot\test_car_handling.cpp`""
$HandlingExe = "`"$OutDir\vds_handling_tests.exe`""
$DrawnExe = "`"$OutDir\vds_drawn_tests.exe`""

Write-Host "=== Compiling VDS C++17 Unit Tests & Scale Benchmark (MSVC ARM64 /W4 /O2) ==="
$Cmd = "`"$VcVars`" arm64 >nul && cd /d `"$OutDir`" && cl /nologo /std:c++17 /O2 /W4 /WX /EHsc /I`"$CoreInc`" $SrcArgs $TestSrc /Fe:$TestExe && cl /nologo /std:c++17 /O2 /W4 /WX /EHsc /I`"$CoreInc`" $SrcArgs $BenchSrc /Fe:$BenchExe && cl /nologo /std:c++17 /O2 /W4 /WX /EHsc /I`"$CoreInc`" $SrcArgs $FeedbackSrc /Fe:$FeedbackExe && cl /nologo /std:c++17 /O2 /W4 /WX /EHsc /I`"$CoreInc`" `"$CoreSrc\CarHandling.cpp`" $HandlingSrc /Fe:$HandlingExe && cl /nologo /std:c++17 /O2 /W4 /WX /EHsc /I`"$CoreInc`" $SrcArgs $DrawnSrc /Fe:$DrawnExe"
cmd /c $Cmd
if ($LASTEXITCODE -ne 0) {
    throw "Build failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Running Unit Tests ==="
& (Join-Path $OutDir "vds_tests.exe")
if ($LASTEXITCODE -ne 0) {
    throw "Unit tests failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Running Crash Feedback Tests ==="
& (Join-Path $OutDir "vds_feedback_tests.exe")
if ($LASTEXITCODE -ne 0) {
    throw "Crash feedback tests failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Running Car Handling Tests ==="
& (Join-Path $OutDir "vds_handling_tests.exe")
if ($LASTEXITCODE -ne 0) {
    throw "Car handling tests failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Running Drawn Effects Tests ==="
& (Join-Path $OutDir "vds_drawn_tests.exe")
if ($LASTEXITCODE -ne 0) {
    throw "Drawn effects tests failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Running 10 / 25 / 50 / 100-Vehicle Scale Benchmark ==="
& (Join-Path $OutDir "vds_benchmark.exe")
if ($LASTEXITCODE -ne 0) {
    throw "Benchmark failed with exit code $LASTEXITCODE"
}
