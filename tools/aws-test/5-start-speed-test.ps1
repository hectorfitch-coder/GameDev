# a picture of the signed-in desktop, taken from inside that desktop
@'
Add-Type -AssemblyName System.Windows.Forms,System.Drawing
$s=[System.Windows.Forms.Screen]::AllScreens; $s | Out-String | Set-Content C:\vds\screens.txt
$r=[System.Windows.Forms.SystemInformation]::VirtualScreen
$m=New-Object Drawing.Bitmap $r.Width,$r.Height; $g=[Drawing.Graphics]::FromImage($m); $g.CopyFromScreen($r.Location,[Drawing.Point]::Empty,$r.Size); $m.Save('C:\vds\desk.png')
'@ | Set-Content C:\vds\desk.ps1
@'
DisplaySwitch.exe /internal; Start-Sleep 3; Set-DisplayResolution -Width 1920 -Height 1080 -Force; Get-Process explorer | Stop-Process -Force
Start-Sleep 3
Set-Location G:\dl\Pileup-Lab-DLSS
$args0=Get-Content C:\vds\runargs.txt
Start-Process cmd.exe "/c $args0" -WorkingDirectory G:\dl\Pileup-Lab-DLSS
'@ | Set-Content C:\vds\game.ps1
$pr=New-ScheduledTaskPrincipal -UserId "$env:COMPUTERNAME\Administrator" -LogonType Interactive -RunLevel Highest
foreach($t in 'desk','game'){ Register-ScheduledTask "VDS-$t" -Force -Principal $pr -Settings (New-ScheduledTaskSettingsSet -ExecutionTimeLimit 0) -Action (New-ScheduledTaskAction -Execute powershell.exe -Argument "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File C:\vds\$t.ps1") | Out-Null }
'Play-Pileup-Lab-DLSS.bat -VDSSpeedTest -VDSSpeedTestShot -unattended -log' | Set-Content C:\vds\runargs.txt
Start-ScheduledTask VDS-game; Start-Sleep 45
Start-ScheduledTask VDS-desk; Start-Sleep 5
Get-Content C:\vds\screens.txt
Get-Process VehicleDestruction* | ft Name,Id,CPU,WS,SessionId
nvidia-smi.exe
Get-ChildItem G:\dl\Pileup-Lab-DLSS\VehicleDestructionSandbox\Saved -Recurse -File | ft FullName,Length -Auto
$u=Get-Content C:\vds\urls.json -Raw|ConvertFrom-Json
curl.exe -s -f -T C:\vds\desk.png $u.file[0]; "upload $LASTEXITCODE"
