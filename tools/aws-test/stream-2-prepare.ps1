$ProgressPreference='SilentlyContinue'; Set-Location G:\dl
$p=Start-Process .\driver.exe '-s -noreboot -clean' -PassThru -Wait; "driver exit $($p.ExitCode)"
reg add "HKLM\SYSTEM\CurrentControlSet\Services\nvlddmkm\Global" /v vGamingMarketplace /t REG_DWORD /d 2 /f
curl.exe -sSf -o C:\Users\Public\Documents\GridSwCert.txt https://nvidia-gaming.s3.amazonaws.com/GridSwCert-Archive/GridSwCert_2026_03_02.cert; "cert $LASTEXITCODE"
reg add "HKLM\SYSTEM\CurrentControlSet\Control\GraphicsDrivers" /v HwSchMode /t REG_DWORD /d 2 /f
Get-ChildItem G:\dl\Pileup-Lab-DLSS -Recurse -Filter *Prereq* | % FullName
$q=Get-ChildItem G:\dl\Pileup-Lab-DLSS -Recurse -Filter UEPrereqSetup_x64.exe | Select -First 1
if($q){ $x=Start-Process $q.FullName '/quiet /norestart' -PassThru -Wait; "prereq $($x.ExitCode)" }
Set-Service Audiosrv -StartupType Automatic
# a throwaway password, made here and never shown, so Windows can sign itself in
$pw=-join((1..24)|%{[char](Get-Random -InputObject (48..57+65..90+97..122))})+'!aA1'
net user Administrator $pw | Out-Null
$w='HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon'
Set-ItemProperty $w AutoAdminLogon '1'; Set-ItemProperty $w DefaultUserName 'Administrator'; Set-ItemProperty $w DefaultPassword $pw; Set-ItemProperty $w DefaultDomainName $env:COMPUTERNAME
reg add "HKLM\SOFTWARE\Policies\Microsoft\Windows\Personalization" /v NoLockScreen /t REG_DWORD /d 1 /f
reg add "HKLM\SOFTWARE\Microsoft\ServerManager" /v DoNotOpenServerManagerAtLogon /t REG_DWORD /d 1 /f
powercfg /change monitor-timeout-ac 0
Get-PnpDevice -Class Display | ft Status,FriendlyName,InstanceId -Auto

$ProgressPreference='SilentlyContinue'; Set-Location G:\dl
curl.exe -sSLf -o vc14.exe https://aka.ms/vc14/vc_redist.x64.exe
$x=Start-Process .\vc14.exe '/install /quiet /norestart' -PassThru -Wait; "vc $($x.ExitCode)"
New-Item 'HKLM:\SYSTEM\CurrentControlSet\Control\Network\NewNetworkWindowOff' -Force | Out-Null
$b='G:\dl\Pileup-Lab-DLSS'
(Get-Content "$b\Play-Pileup-Lab-DLSS.bat" -Raw).Replace('r.Streamline.DLSSG.Enable 2','r.Streamline.DLSSG.Enable 0') | Set-Content "$b\Play-Stream.bat" -Encoding ascii
@'
DisplaySwitch.exe /internal; Start-Sleep 3; Set-DisplayResolution -Width 1920 -Height 1080 -Force; Start-Sleep 2
Start-Process C:\vds\psi\SignallingWebServer\platform_scripts\cmd\node\node.exe 'dist\index.js --serve --http_root www --player_port 8080 --streamer_port 8888 --log_folder C:\vds\wlogs --peer_options_file C:\vds\peer.json' -WorkingDirectory C:\vds\psi\SignallingWebServer -WindowStyle Hidden -RedirectStandardOutput C:\vds\wilbur.log -RedirectStandardError C:\vds\wilbur.err
Start-Sleep 4
Start-Process cmd.exe '/c Play-Stream.bat -PixelStreamingConnectionURL=ws://127.0.0.1:8888 -PixelStreamingURL=ws://127.0.0.1:8888 -PixelStreamingEncoderCodec=H264 -AudioMixer -log' -WorkingDirectory G:\dl\Pileup-Lab-DLSS
'@ | Set-Content C:\vds\game.ps1
$pr=New-ScheduledTaskPrincipal -UserId "$env:COMPUTERNAME\Administrator" -LogonType Interactive -RunLevel Highest
Register-ScheduledTask VDS-game -Force -Principal $pr -Settings (New-ScheduledTaskSettingsSet -ExecutionTimeLimit 0) -Action (New-ScheduledTaskAction -Execute powershell.exe -Argument "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File C:\vds\game.ps1") | Out-Null
'prepared'
