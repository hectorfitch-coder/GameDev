<#
Installs or updates the packaged game from its GitHub release. Works in Windows PowerShell 5.1 and later.
Each version goes in its own folder, so the old one stays playable until you delete it.
  .\Update-Pileup-Lab.ps1                         newest version, into <home>\Pileup-Lab
  .\Update-Pileup-Lab.ps1 -InstallRoot D:\Games   somewhere else
  .\Update-Pileup-Lab.ps1 -Tag test-2             one named version
  .\Update-Pileup-Lab.ps1 -CheckOnly              say what is newest, change nothing
#>
param(
  [string]$InstallRoot = (Join-Path $HOME 'Pileup-Lab'),
  [string]$Tag,
  [switch]$CheckOnly,
  [string]$Api = 'https://api.github.com/repos/hectorfitch-coder/GameDev/releases'
)
$ErrorActionPreference = 'Stop'; $ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

# These are pre-releases, so GitHub's "latest release" address does not find them: read the list instead.
$list = Invoke-RestMethod -Uri $Api -Headers @{ 'User-Agent' = 'pileup-lab-updater' }
$all = @($list | ForEach-Object { $_ } | Where-Object { -not $_.draft -and ($_.assets.name -like 'Pileup-Lab-Win64.zip.0*') })
if ($Tag) { $rel = $all | Where-Object { $_.tag_name -eq $Tag } | Select-Object -First 1 }
else { $rel = $all | Sort-Object { [datetime]$_.published_at } -Descending | Select-Object -First 1 }
if (-not $rel) { throw "No matching release found." }
if ($rel.tag_name -notmatch '^[A-Za-z0-9._-]+$') { throw "Unexpected version name." }

$dest = Join-Path $InstallRoot $rel.tag_name
$marker = Join-Path $dest 'installed-version.txt'
$currentFile = Join-Path $InstallRoot 'current-version.txt'
$current = if (Test-Path $currentFile) { (Get-Content $currentFile -TotalCount 1).Trim() } else { 'none' }
"Newest: $($rel.tag_name)   In use: $current"
if ($CheckOnly) { return }
if (Test-Path $marker) { Set-Content $currentFile $rel.tag_name; "Already installed: $dest"; return }
if (Test-Path $dest) { throw "$dest exists but is not a finished install. Look inside, then move or delete it and run this again." }
if (Get-Process VehicleDestructionSandbox* -ErrorAction SilentlyContinue) { throw 'Close the game first, then run this again.' }

$parts = @($rel.assets | Where-Object { $_.name -match '^Pileup-Lab-Win64\.zip\.\d{3}$' } | Sort-Object name)
for ($i = 0; $i -lt $parts.Count; $i++) {
  if ($parts[$i].name -ne ('Pileup-Lab-Win64.zip.{0:d3}' -f ($i + 1))) { throw 'The release is missing a part.' }
  if ($parts[$i].digest -notmatch '^sha256:[0-9a-f]{64}$') { throw "GitHub gives no checksum for $($parts[$i].name)." }
}
New-Item -ItemType Directory -Force $InstallRoot | Out-Null
$InstallRoot = (Resolve-Path $InstallRoot).ProviderPath; $dest = Join-Path $InstallRoot $rel.tag_name; $marker = Join-Path $dest 'installed-version.txt'
$bytes = ($parts | Measure-Object size -Sum).Sum
$free = ([IO.DriveInfo]::new([IO.Path]::GetPathRoot($InstallRoot))).AvailableFreeSpace
if ($free -lt $bytes * 3.7) { throw ("Needs {0:N0} GB free on this drive, and there is {1:N0} GB." -f ($bytes * 3.7 / 1GB), ($free / 1GB)) }

$dl = Join-Path $InstallRoot "download-$($rel.tag_name)"
New-Item -ItemType Directory -Force $dl | Out-Null
foreach ($p in $parts) {
  $f = Join-Path $dl $p.name; $want = $p.digest.Substring(7)
  for ($try = 1; ; $try++) {
    if ((Test-Path $f) -and (Get-Item $f).Length -eq $p.size) {
      if ((Get-FileHash $f -Algorithm SHA256).Hash -eq $want) { "OK $($p.name)"; break }
      Remove-Item $f
    }
    if ($try -gt 5) { throw "$($p.name) would not download correctly. Run this again to carry on." }
    "Downloading $($p.name) ({0:N0} MB)" -f ($p.size / 1MB)
    & "$env:SystemRoot\System32\curl.exe" -L --fail --silent --show-error --retry 3 -C - -o $f $p.browser_download_url
  }
}

'Joining and unpacking. This takes a few minutes.'
$zip = Join-Path $dl 'Pileup-Lab-Win64.zip'
$out = [IO.File]::Create($zip)
try { foreach ($p in $parts) { $in = [IO.File]::OpenRead((Join-Path $dl $p.name)); try { $in.CopyTo($out, 4MB) } finally { $in.Close() } } } finally { $out.Close() }
$tmp = Join-Path $InstallRoot "unpacking-$($rel.tag_name)"
if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
New-Item -ItemType Directory $tmp | Out-Null
& "$env:SystemRoot\System32\tar.exe" -xf $zip -C $tmp
if ($LASTEXITCODE) { throw 'Unpacking failed.' }
if (-not (Test-Path (Join-Path $tmp 'VehicleDestructionSandbox.exe'))) { throw 'The game program is missing from the download.' }

# Keep saved layouts, replays and settings from the version in use.
$old = Join-Path $InstallRoot "$current\VehicleDestructionSandbox\Saved"
if ($current -ne 'none' -and (Test-Path $old)) {
  $new = New-Item -ItemType Directory -Force (Join-Path $tmp 'VehicleDestructionSandbox\Saved')
  Get-ChildItem $old | Where-Object { $_.Name -notin 'Logs', 'Crashes' } | Copy-Item -Destination $new.FullName -Recurse -Force
  "Copied saved files from $current"
}
Move-Item $tmp $dest
Set-Content $marker $rel.tag_name; Set-Content $currentFile $rel.tag_name
Remove-Item $dl -Recurse -Force
"Installed $($rel.tag_name) in $dest"
"To play, run: $(Join-Path $dest 'Play-Pileup-Lab-MAX-RTX.bat')"
