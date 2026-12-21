# Logs the "3D" engine load as Task Manager shows it, once a second, until stopped:
# per GPU (adapter LUID) the sum over all processes, and the game's own share.
param([string]$Out = "user_data\logs\gpu_3d_engine.csv")
"time,luid,total_3d_pct,game_3d_pct" | Out-File -FilePath $Out -Encoding ascii
while ($true) {
  try {
    $game = @(Get-Process -Name GBReconnected -ErrorAction SilentlyContinue | ForEach-Object { $_.Id })
    $samples = (Get-Counter "\GPU Engine(*engtype_3D)\Utilization Percentage" -ErrorAction Stop).CounterSamples
    $t = (Get-Date).ToString("HH:mm:ss")
    $samples | Where-Object { $_.InstanceName -match 'pid_(\d+)_luid_(0x[0-9a-f]+_0x[0-9a-f]+)_' } | ForEach-Object {
      [pscustomobject]@{ Pid = [int]($_.InstanceName -replace '^pid_(\d+)_.*', '$1')
                         Luid = ($_.InstanceName -replace '^pid_\d+_luid_(0x[0-9a-f]+_0x[0-9a-f]+)_.*', '$1')
                         Value = $_.CookedValue }
    } | Group-Object Luid | ForEach-Object {
      $total = ($_.Group | Measure-Object Value -Sum).Sum
      $mine = ($_.Group | Where-Object { $game -contains $_.Pid } | Measure-Object Value -Sum).Sum
      if ($total -gt 0.5) { [string]::Format([cultureinfo]::InvariantCulture, "{0},{1},{2:F1},{3:F1}", $t, $_.Name, $total, [double]$mine) | Out-File -FilePath $Out -Append -Encoding ascii }
    }
  } catch { Start-Sleep -Seconds 1 }
}
