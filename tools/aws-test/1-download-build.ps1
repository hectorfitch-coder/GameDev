$ProgressPreference='SilentlyContinue'; $u=Get-Content C:\vds\urls.json -Raw|ConvertFrom-Json
"deadline $(Get-Content C:\vds\deadline.txt)"; (Get-ScheduledTask VDS-Deadline).State
$d=Get-Disk | Where-Object PartitionStyle -eq 'RAW' | Sort-Object Size -Desc | Select-Object -First 1
if($d){ Initialize-Disk $d.Number -PartitionStyle GPT; New-Partition -DiskNumber $d.Number -UseMaximumSize -DriveLetter G | Format-Volume -FileSystem NTFS -Confirm:$false | Out-Null }
Get-Volume | ft DriveLetter,Size,SizeRemaining
New-Item -ItemType Directory -Force G:\dl | Out-Null; Set-Location G:\dl
$r='https://github.com/hectorfitch-coder/GameDev/releases/download/dlss-suv-test-5'
$jobs=@(); foreach($f in 'Pileup-Lab-DLSS-Win64.zip.001','Pileup-Lab-DLSS-Win64.zip.002','Pileup-Lab-DLSS-Win64.zip.003','Join-And-Extract.bat'){ $jobs+=Start-Process curl.exe "-sSLf --retry 5 -o $f $r/$f" -PassThru -WindowStyle Hidden }
$jobs+=Start-Process curl.exe "-sSf --retry 5 -o driver.exe `"$($u.driver)`"" -PassThru -WindowStyle Hidden
Install-WindowsFeature Server-Media-Foundation | ft Success,RestartNeeded
$jobs | Wait-Process
Get-ChildItem | ft Name,Length
Get-AuthenticodeSignature .\driver.exe | ft Status,@{n='s';e={$_.SignerCertificate.Subject}}
$env:VDS_NOPAUSE='1'; cmd /c Join-And-Extract.bat
Get-ChildItem G:\dl\Pileup-Lab-DLSS -Recurse -Depth 1 | ft FullName
