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
shutdown.exe /r /f /t 20
