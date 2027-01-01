"boot $((Get-CimInstance Win32_OperatingSystem).LastBootUpTime) now $(Get-Date)"
Get-PnpDevice -Class Display -Status OK | Where-Object FriendlyName -like 'Microsoft Basic*' | Disable-PnpDevice -Confirm:$false
Start-Sleep 5
quser
Get-PnpDevice -Class Display,Monitor -Status OK | ft FriendlyName -Auto
nvidia-smi.exe -q | Select-String 'Product Name|License Status'
Get-CimInstance Win32_VideoController | fl Name,CurrentHorizontalResolution,CurrentVerticalResolution
