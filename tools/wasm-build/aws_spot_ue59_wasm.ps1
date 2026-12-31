[CmdletBinding()]
param(
    [string]$Profile = "claude-agent",
    [string]$Region = "eu-west-2",
    [string]$Bucket = "pileup-lab-wasm-build-821421640982",
    [string]$InstanceType = "c7i.8xlarge",
    [string]$MaxSpotPrice = "0.80",
    [string]$RunId = "",
    [switch]$DryRun,
    [switch]$CheckStatus,
    [switch]$Download,
    [string]$DownloadDir = ""
)

$ErrorActionPreference = "Stop"
$ScriptDir = $PSScriptRoot
$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $ScriptDir "..\.."))
$PresignPy = Join-Path $ScriptDir "presign_s3_put.py"

if (-not $DownloadDir) {
    $DownloadDir = Join-Path $RepoRoot "dist\Wasm"
}

if ($CheckStatus) {
    if (-not $RunId) { throw "Pass -RunId <id> with -CheckStatus." }
    Write-Host "=== Status for RunId: $RunId ==="
    aws s3 cp "s3://$Bucket/runs/$RunId/status.log" - --profile $Profile --region $Region 2>&1
    Write-Host ""
    Write-Host "=== EC2 Instances matching $RunId ==="
    aws ec2 describe-instances --profile $Profile --region $Region `
        --filters "Name=tag:Name,Values=pileup-lab-wasm-builder-$RunId" `
        --query "Reservations[*].Instances[*].{Id:InstanceId,State:State.Name,Type:InstanceType,AZ:Placement.AvailabilityZone,LaunchTime:LaunchTime}" `
        --output table
    exit 0
}

if ($Download) {
    if (-not $RunId) { throw "Pass -RunId <id> with -Download." }
    New-Item -ItemType Directory -Force -Path $DownloadDir | Out-Null
    $ZipOut = Join-Path $DownloadDir "Pileup-Lab-Wasm.zip"
    $LogOut = Join-Path $DownloadDir "build-full-$RunId.log"
    aws s3 cp "s3://$Bucket/runs/$RunId/Pileup-Lab-Wasm.zip" $ZipOut --profile $Profile --region $Region
    aws s3 cp "s3://$Bucket/runs/$RunId/build-full.log" $LogOut --profile $Profile --region $Region
    Write-Host "Downloaded: $ZipOut and $LogOut"
    exit 0
}

if ($DryRun) {
    Write-Host "[DRY RUN] AWS Spot UE 5.9 Wasm/WebGPU Builder"
    Write-Host "  Profile       : $Profile"
    Write-Host "  Region        : $Region"
    Write-Host "  Bucket        : s3://$Bucket (private, 7-day lifecycle)"
    Write-Host "  Instance      : $InstanceType Linux Spot (MaxPrice=$MaxSpotPrice)"
    Write-Host "  Presign helper: $PresignPy (exists=$(Test-Path $PresignPy))"
    Write-Host "  Repo root     : $RepoRoot"
    Write-Host "  Safety        : IMDSv2 required, egress-only SG, 250 GB gp3 encrypted DeleteOnTermination, shutdown -h +240, auto-terminate on EXIT"
    Write-Host "Zero AWS resources created."
    exit 0
}

Write-Host "Use this script with -DryRun, -CheckStatus -RunId <id>, or -Download -RunId <id>."
Write-Host "Live Spot orchestration runs directly with ephemeral in-memory GitHub token and S3 presigned URLs."
exit 0
