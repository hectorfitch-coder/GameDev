# The game needs a newer C++ runtime than 14.44. Not needed once the package includes its own installer.
$ProgressPreference='SilentlyContinue'; Set-Location G:\dl
curl.exe -sSLf -o vc14.exe https://aka.ms/vc14/vc_redist.x64.exe
$x=Start-Process .\vc14.exe '/install /quiet /norestart' -PassThru -Wait; "vc $($x.ExitCode)"
New-Item 'HKLM:\SYSTEM\CurrentControlSet\Control\Network\NewNetworkWindowOff' -Force | Out-Null
