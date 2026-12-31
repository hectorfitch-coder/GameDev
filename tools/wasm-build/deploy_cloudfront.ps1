[CmdletBinding()]
param(
    [string]$Profile = "claude-agent",
    [string]$Region = "eu-west-2",
    [string]$Bucket = "pileup-lab-web-821421640982",
    [string]$AccountId = "821421640982",
    [string]$ZipPath = "",
    [switch]$SkipWait,
    [switch]$SkipUpload,
    [switch]$DryRun
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$ScriptDir = $PSScriptRoot
$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $ScriptDir "..\.."))
if (-not $ZipPath) {
    $ZipPath = Join-Path $RepoRoot "dist\Wasm\Pileup-Lab-Wasm.zip"
}
$ExtractDir = Join-Path $RepoRoot "dist\Wasm\extracted"
$OacName = "pileup-lab-web-oac"
$RhpName = "PileupLab-COOP-COEP"
$DistComment = "Pileup Lab UE 5.9 Wasm/WebGPU"
$CachingOptimizedPolicyId = "658327ea-f89d-4fab-a63d-7e88639e58f6"
$Utf8NoBom = [System.Text.UTF8Encoding]::new($false)

if (-not (Test-Path -LiteralPath $ZipPath -PathType Leaf)) {
    throw "Wasm zip not found at: $ZipPath"
}

function Get-ContentType([string]$RelPath) {
    switch ([System.IO.Path]::GetExtension($RelPath).ToLowerInvariant()) {
        ".html" { return "text/html; charset=utf-8" }
        ".js"   { return "application/javascript; charset=utf-8" }
        ".mjs"  { return "application/javascript; charset=utf-8" }
        ".css"  { return "text/css; charset=utf-8" }
        ".json" { return "application/json; charset=utf-8" }
        ".wasm" { return "application/wasm" }
        ".svg"  { return "image/svg+xml" }
        ".png"  { return "image/png" }
        ".ico"  { return "image/x-icon" }
        ".txt"  { return "text/plain; charset=utf-8" }
        ".ini"  { return "text/plain; charset=utf-8" }
        default { return "application/octet-stream" }
    }
}

$NoCacheFiles = @(
    "index.html",
    "sw.js",
    "wasm-manifest.json",
    "wasm-cache.json",
    "wasm-tiers.json"
)

if ($DryRun) {
    Write-Host "[DRY RUN] Would deploy $ZipPath -> s3://$Bucket ($Region) + CloudFront ($DistComment)"
    exit 0
}

Write-Host "=== 1. Ensure private S3 bucket ($Bucket, $Region) ==="
$prevEAP = $ErrorActionPreference
$ErrorActionPreference = "Continue"
aws s3api head-bucket --bucket $Bucket --profile $Profile --region $Region 2>$null
$bucketMissing = ($LASTEXITCODE -ne 0)
$ErrorActionPreference = $prevEAP
if ($bucketMissing) {
    aws s3api create-bucket --bucket $Bucket --region $Region --create-bucket-configuration LocationConstraint=$Region --profile $Profile | Out-Null
}
aws s3api put-public-access-block --bucket $Bucket --profile $Profile --region $Region `
    --public-access-block-configuration "BlockPublicAcls=true,IgnorePublicAcls=true,BlockPublicPolicy=true,RestrictPublicBuckets=true" | Out-Null

if (-not $SkipUpload) {
    Write-Host "=== 2. Extract $ZipPath ==="
    if (Test-Path -LiteralPath $ExtractDir) {
        Remove-Item -LiteralPath $ExtractDir -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path $ExtractDir | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::ExtractToDirectory($ZipPath, $ExtractDir)

    Write-Host "=== 3. Upload canonical keys with exact MIME + Brotli transport encoding ==="
    $AllFiles = Get-ChildItem -LiteralPath $ExtractDir -Recurse -File | Sort-Object FullName
    $UploadCount = 0
    $BrotliCount = 0
    $TotalWireBytes = 0L

    foreach ($File in $AllFiles) {
        $Rel = $File.FullName.Substring($ExtractDir.Length).TrimStart('\', '/').Replace('\', '/')
        if ($Rel -eq "_headers" -or $Rel.EndsWith(".br")) {
            continue
        }
        $BrCandidate = "$($File.FullName).br"
        $HasBr = Test-Path -LiteralPath $BrCandidate -PathType Leaf
        $SrcPath = if ($HasBr) { $BrCandidate } else { $File.FullName }
        $ContentType = Get-ContentType $Rel
        $CacheControl = if ($NoCacheFiles -contains $Rel) { "no-cache" } else { "public, max-age=86400" }

        $PutArgs = @(
            "s3api", "put-object",
            "--profile", $Profile,
            "--region", $Region,
            "--bucket", $Bucket,
            "--key", $Rel,
            "--body", $SrcPath,
            "--content-type", $ContentType,
            "--cache-control", $CacheControl
        )
        if ($HasBr) {
            $PutArgs += @("--content-encoding", "br")
            $BrotliCount++
        }
        & aws @PutArgs | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "Failed to upload $Rel"
        }
        $Size = (Get-Item -LiteralPath $SrcPath).Length
        $TotalWireBytes += $Size
        $UploadCount++
        Write-Host ("  [{0}] {1} ({2:N2} MB, {3}{4})" -f $UploadCount, $Rel, ($Size / 1MB), $ContentType, $(if ($HasBr) { ", br" } else { "" }))
    }
    Write-Host ("Uploaded {0} objects ({1} Brotli pre-compressed, {2:N2} MB total wire size)" -f $UploadCount, $BrotliCount, ($TotalWireBytes / 1MB))
} else {
    Write-Host "=== 2-3. Skipping S3 extract/upload (-SkipUpload) ==="
}

Write-Host "=== 4. Ensure CloudFront Origin Access Control ($OacName) ==="
$OacRaw = (aws cloudfront list-origin-access-controls --profile $Profile --output json | Out-String).Trim()
$OacId = $null
if ($OacRaw) {
    $OacJson = $OacRaw | ConvertFrom-Json
    if ($OacJson -and $OacJson.PSObject.Properties["OriginAccessControlList"] -and $OacJson.OriginAccessControlList.PSObject.Properties["Items"] -and $OacJson.OriginAccessControlList.Items) {
        $Match = $OacJson.OriginAccessControlList.Items | Where-Object { $_.Name -eq $OacName } | Select-Object -First 1
        if ($Match) { $OacId = $Match.Id }
    }
}
if (-not $OacId) {
    $OacCfg = @{
        Name = $OacName
        Description = "OAC for Pileup Lab private S3 bucket ($Bucket)"
        SigningProtocol = "sigv4"
        SigningBehavior = "always"
        OriginAccessControlOriginType = "s3"
    } | ConvertTo-Json -Depth 5
    $OacFile = Join-Path $env:TEMP "pileup_oac.json"
    [System.IO.File]::WriteAllText($OacFile, $OacCfg, $Utf8NoBom)
    $OacId = aws cloudfront create-origin-access-control --profile $Profile --origin-access-control-config "file://$OacFile" --query "OriginAccessControl.Id" --output text
    Remove-Item $OacFile -Force
}
Write-Host "OAC_ID=$OacId"

Write-Host "=== 5. Ensure CloudFront Response Headers Policy ($RhpName) ==="
$RhpRaw = (aws cloudfront list-response-headers-policies --profile $Profile --type custom --output json | Out-String).Trim()
$RhpId = $null
if ($RhpRaw) {
    $RhpJson = $RhpRaw | ConvertFrom-Json
    if ($RhpJson -and $RhpJson.PSObject.Properties["ResponseHeadersPolicyList"] -and $RhpJson.ResponseHeadersPolicyList.PSObject.Properties["Items"] -and $RhpJson.ResponseHeadersPolicyList.Items) {
        $Match = $RhpJson.ResponseHeadersPolicyList.Items | Where-Object { $_.ResponseHeadersPolicy.ResponseHeadersPolicyConfig.Name -eq $RhpName } | Select-Object -First 1
        if ($Match) { $RhpId = $Match.ResponseHeadersPolicy.Id }
    }
}
if (-not $RhpId) {
    $RhpCfg = @{
        Name = $RhpName
        Comment = "COOP/COEP/CORP isolation for UE 5.9 Wasm SharedArrayBuffer + WebGPU"
        SecurityHeadersConfig = @{
            ContentTypeOptions = @{ Override = $true }
            StrictTransportSecurity = @{
                Override = $true
                AccessControlMaxAgeSec = 31536000
                IncludeSubdomains = $true
            }
            ReferrerPolicy = @{
                Override = $true
                ReferrerPolicy = "strict-origin-when-cross-origin"
            }
        }
        CustomHeadersConfig = @{
            Quantity = 3
            Items = @(
                @{ Header = "Cross-Origin-Opener-Policy"; Value = "same-origin"; Override = $true },
                @{ Header = "Cross-Origin-Embedder-Policy"; Value = "require-corp"; Override = $true },
                @{ Header = "Cross-Origin-Resource-Policy"; Value = "same-origin"; Override = $true }
            )
        }
    } | ConvertTo-Json -Depth 10
    $RhpFile = Join-Path $env:TEMP "pileup_rhp.json"
    [System.IO.File]::WriteAllText($RhpFile, $RhpCfg, $Utf8NoBom)
    $RhpId = aws cloudfront create-response-headers-policy --profile $Profile --response-headers-policy-config "file://$RhpFile" --query "ResponseHeadersPolicy.Id" --output text
    Remove-Item $RhpFile -Force
}
Write-Host "RHP_ID=$RhpId"

Write-Host "=== 6. Ensure CloudFront Distribution ($DistComment) ==="
$DistRaw = (aws cloudfront list-distributions --profile $Profile --output json | Out-String).Trim()
$DistId = $null
$DistDomain = $null
if ($DistRaw) {
    $DistJson = $DistRaw | ConvertFrom-Json
    if ($DistJson -and $DistJson.PSObject.Properties["DistributionList"] -and $DistJson.DistributionList.PSObject.Properties["Items"] -and $DistJson.DistributionList.Items) {
        $Match = $DistJson.DistributionList.Items | Where-Object { $_.Comment -eq $DistComment } | Select-Object -First 1
        if ($Match) {
            $DistId = $Match.Id
            $DistDomain = $Match.DomainName
        }
    }
}
if (-not $DistId) {
    $OriginId = "S3-$Bucket"
    $OriginDomain = "$Bucket.s3.$Region.amazonaws.com"
    $CallerRef = "pileup-lab-web-" + (Get-Date).ToUniversalTime().ToString("yyyyMMddHHmmss")
    $DistCfg = @{
        CallerReference = $CallerRef
        Comment = $DistComment
        Enabled = $true
        DefaultRootObject = "index.html"
        PriceClass = "PriceClass_100"
        HttpVersion = "http2and3"
        IsIPV6Enabled = $true
        Origins = @{
            Quantity = 1
            Items = @(
                @{
                    Id = $OriginId
                    DomainName = $OriginDomain
                    OriginAccessControlId = $OacId
                    S3OriginConfig = @{ OriginAccessIdentity = "" }
                }
            )
        }
        DefaultCacheBehavior = @{
            TargetOriginId = $OriginId
            ViewerProtocolPolicy = "redirect-to-https"
            AllowedMethods = @{
                Quantity = 3
                Items = @("GET", "HEAD", "OPTIONS")
                CachedMethods = @{
                    Quantity = 2
                    Items = @("GET", "HEAD")
                }
            }
            Compress = $true
            CachePolicyId = $CachingOptimizedPolicyId
            ResponseHeadersPolicyId = $RhpId
        }
    } | ConvertTo-Json -Depth 12
    $DistFile = Join-Path $env:TEMP "pileup_dist.json"
    [System.IO.File]::WriteAllText($DistFile, $DistCfg, $Utf8NoBom)
    $Created = aws cloudfront create-distribution --profile $Profile --distribution-config "file://$DistFile" --output json | ConvertFrom-Json
    Remove-Item $DistFile -Force
    $DistId = $Created.Distribution.Id
    $DistDomain = $Created.Distribution.DomainName
}
Write-Host "DIST_ID=$DistId"
Write-Host "DIST_DOMAIN=$DistDomain"
Write-Host "LIVE_URL=https://$DistDomain/"

Write-Host "=== 7. Attach least-privilege S3 bucket policy (AWS:SourceArn) ==="
$PolicyJson = @{
    Version = "2012-10-17"
    Statement = @(
        @{
            Sid = "AllowCloudFrontServicePrincipalReadOnly"
            Effect = "Allow"
            Principal = @{ Service = "cloudfront.amazonaws.com" }
            Action = "s3:GetObject"
            Resource = "arn:aws:s3:::$Bucket/*"
            Condition = @{
                StringEquals = @{
                    "AWS:SourceArn" = "arn:aws:cloudfront::${AccountId}:distribution/$DistId"
                }
            }
        }
    )
} | ConvertTo-Json -Depth 8
$PolicyFile = Join-Path $env:TEMP "pileup_bucket_policy.json"
[System.IO.File]::WriteAllText($PolicyFile, $PolicyJson, $Utf8NoBom)
aws s3api put-bucket-policy --bucket $Bucket --profile $Profile --region $Region --policy "file://$PolicyFile" | Out-Null
Remove-Item $PolicyFile -Force

if (-not $SkipWait) {
    Write-Host "=== 8. Waiting for CloudFront distribution $DistId to deploy... ==="
    aws cloudfront wait distribution-deployed --profile $Profile --id $DistId
    Write-Host "CLOUDFRONT_DEPLOYED=true"
}

Write-Host "=== DONE ==="
Write-Host "URL: https://$DistDomain/"
