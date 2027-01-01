$e=(Get-Date).AddMinutes(13)
while((Get-Process VehicleDestruction* -EA SilentlyContinue) -and (Get-Date) -lt $e){ Start-Sleep 3 }
"left running: $((Get-Process VehicleDestruction* -EA SilentlyContinue).Count)"; Get-Process VehicleDestruction* -EA SilentlyContinue | Stop-Process -Force; Start-Sleep 2
$s='G:\dl\Pileup-Lab-DLSS\VehicleDestructionSandbox\Saved'
Get-ChildItem $s -Recurse -File | ft @{n='f';e={$_.FullName.Replace($s,'')}},Length -Auto
Get-ChildItem "$s\SpeedTest\*.txt" | sort LastWriteTime | select -Last 1 | Get-Content
Get-Content C:\vds\runargs.txt
Remove-Item C:\vds\r.zip -EA SilentlyContinue
Get-ChildItem $s -Directory | ? Name -in 'SpeedTest','Logs','Screenshots','Crashes' | Compress-Archive -DestinationPath C:\vds\r.zip
$u=Get-Content C:\vds\urls.json -Raw|ConvertFrom-Json
curl.exe -s -f -T C:\vds\r.zip $u.file[5]; "upload $LASTEXITCODE"
Move-Item $s "G:\run5"

