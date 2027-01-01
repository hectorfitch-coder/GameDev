$ProgressPreference='SilentlyContinue'
"deadline $(Get-Content C:\vds\deadline.txt)"; (Get-ScheduledTask VDS-Deadline).State; (Get-ScheduledTaskInfo VDS-Deadline).NextRunTime
@'
$ProgressPreference='SilentlyContinue'; Set-Location C:\vds
curl.exe -sSLf --retry 5 -o ssh.msi https://github.com/PowerShell/Win32-OpenSSH/releases/download/10.4.0.0p1-Preview/OpenSSH-Win64-v10.4.0.0.msi
if((Get-FileHash ssh.msi).Hash -ne '788d8643464a01eb63640a2fd746f9ed23d106b5a901a35f88dc8cd40e446ac9'){ 'ssh hash wrong'; exit }
Start-Process msiexec '/i C:\vds\ssh.msi /qn' -Wait
New-Item -ItemType Directory -Force C:\ProgramData\ssh | Out-Null
Start-Service sshd; Set-Service sshd -StartupType Automatic; Start-Sleep 3; Stop-Service sshd
Set-Content C:\ProgramData\ssh\administrators_authorized_keys 'PASTE-PUBLIC-KEY-HERE' -Encoding ascii
icacls C:\ProgramData\ssh\administrators_authorized_keys /inheritance:r /grant 'Administrators:F' /grant 'SYSTEM:F' | Out-Null
$c=Get-Content C:\ProgramData\ssh\sshd_config; @('PasswordAuthentication no','KbdInteractiveAuthentication no')+$c | Set-Content C:\ProgramData\ssh\sshd_config -Encoding ascii
Start-Service sshd
New-NetFirewallRule -DisplayName vds-ssh -Direction Inbound -Protocol TCP -LocalPort 22 -Action Allow | Out-Null
New-NetFirewallRule -DisplayName vds-udp -Direction Inbound -Protocol UDP -LocalPort 1024-65535 -Action Allow | Out-Null
'ssh ready'
'@ | Set-Content C:\vds\ssh.ps1
@'
Set-Location C:\vds
curl.exe -sSLf --retry 5 -o ps.zip https://github.com/EpicGamesExt/PixelStreamingInfrastructure/archive/refs/heads/UE5.8.zip
tar.exe -xf ps.zip; Rename-Item PixelStreamingInfrastructure-UE5.8 psi
cmd /c "C:\vds\psi\SignallingWebServer\platform_scripts\cmd\setup.bat < nul"
Set-Location C:\vds\psi\SignallingWebServer
cmd /c "set PATH=C:\vds\psi\SignallingWebServer\platform_scripts\cmd\node;%PATH%&& npm run build"
"web ready $(Test-Path dist\index.js) $(Test-Path www\player.html)"
'@ | Set-Content C:\vds\web.ps1
foreach($t in 'ssh','web'){ Start-Process powershell.exe "-NoProfile -ExecutionPolicy Bypass -File C:\vds\$t.ps1" -RedirectStandardOutput C:\vds\$t.log -RedirectStandardError C:\vds\$t.err -WindowStyle Hidden }
