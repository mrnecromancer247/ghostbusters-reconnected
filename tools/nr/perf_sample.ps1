# Samples a running GBReconnected.exe for N seconds: GPU utilisation and board power (nvidia-smi, once a second)
# and the process's CPU time (cores busy on average). Native renderer vs emulation comparisons.
#   powershell -ExecutionPolicy Bypass -File tools\nr\perf_sample.ps1 [-Seconds 30] [-Label name]
param([int]$Seconds = 30, [string]$Label = "")
$p = Get-Process GBReconnected, gbmp -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p) { "no GBReconnected.exe"; exit 1 }
$cpu0 = $p.TotalProcessorTime.TotalSeconds; $t0 = Get-Date
$util = @(); $power = @()
for ($i = 0; $i -lt $Seconds; $i++) {
  $line = & nvidia-smi --query-gpu=utilization.gpu,power.draw --format=csv,noheader,nounits
  $parts = $line -split ','
  $util += [double]$parts[0]; $power += [double]$parts[1]
  Start-Sleep -Seconds 1
}
$p.Refresh()
$cores = ($p.TotalProcessorTime.TotalSeconds - $cpu0) / ((Get-Date) - $t0).TotalSeconds
$u = ($util | Measure-Object -Average -Maximum); $w = ($power | Measure-Object -Average -Maximum)
"{0}: GPU {1:N0}% avg ({2:N0}% max), {3:N1} W avg ({4:N1} W max), CPU {5:N2} cores, {6} s" -f $Label, $u.Average, $u.Maximum, $w.Average, $w.Maximum, $cores, $Seconds
