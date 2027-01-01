(Get-ScheduledTaskInfo VDS-Deadline).NextRunTime
Start-ScheduledTask VDS-game; Start-Sleep 45
Get-Process VehicleDestruction*,node -EA 0 | ft Name,Id,CPU,MainWindowTitle -Auto
Get-Content C:\vds\wilbur.log -Tail 15; Get-Content C:\vds\wilbur.err
Get-Content G:\dl\Pileup-Lab-DLSS\VehicleDestructionSandbox\Saved\Logs\VehicleDestructionSandbox.log | Select-String 'PixelStreaming|EpicRtc|Error|Streamer' | ? {$_ -notmatch 'Setting CVar'} | select -Last 20 | % { $_.Line.Substring(0,[Math]::Min(220,$_.Line.Length)) }
