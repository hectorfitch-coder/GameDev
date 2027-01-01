$ErrorActionPreference='Continue'; $ProgressPreference='SilentlyContinue'
$b='C:\vds'; $u=Get-Content "$b\urls.json" -Raw | ConvertFrom-Json
$deadline=[datetime]::Parse((Get-Content "$b\deadline.txt"),$null,'RoundtripKind')
while($true){
  if([datetime]::UtcNow -gt $deadline.ToUniversalTime()){ shutdown.exe /s /f /t 0; Start-Sleep 60 }
  $n=0; if(Test-Path "$b\n.txt"){ $n=[int](Get-Content "$b\n.txt") }
  if($n -lt $u.cmd.Count){
    $c="$b\cmd$n.ps1"; $o="$b\out$n.txt"
    curl.exe -s -f -o $c $u.cmd[$n]
    if($LASTEXITCODE -eq 0){
      Set-Content "$b\n.txt" ($n+1)
      $p=Start-Process powershell.exe -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File $c" -RedirectStandardOutput $o -RedirectStandardError "$o.err" -PassThru -WindowStyle Hidden
      if(-not $p.WaitForExit(1500000)){ Stop-Process -Id $p.Id -Force; Add-Content $o 'TIMEOUT' }
      Start-Sleep 1
      if(Test-Path "$o.err"){ Get-Content "$o.err" | Add-Content $o }
      Add-Content $o "`n[done $([datetime]::UtcNow.ToString('HH:mm:ss'))]"
      curl.exe -s -f -T $o $u.out[$n]
    }
  }
  Start-Sleep 4
}
