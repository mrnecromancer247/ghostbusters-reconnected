# Live GPU monitor, once a second: Afterburner-style load (NVIDIA driver), Task Manager-style 3D load,
# clocks, power, and from the game log (diagnostic run only) the GPU's real ms per frame and fps.
# Put next to GBReconnected.exe.
$host.UI.RawUI.WindowTitle = "GPU monitor"
$log = Join-Path $PSScriptRoot "user_data\logs\GBReconnected.log"
$inv = [cultureinfo]::InvariantCulture
"{0,-8} {1,9} {2,8} {3,9} {4,9} {5,8} {6,9} {7,6}" -f "time", "NV load", "TM 3D", "GPU ms", "core MHz", "mem MHz", "power W", "fps"
while ($true) {
  $nv = (nvidia-smi --query-gpu=utilization.gpu,clocks.gr,clocks.mem,power.draw --format=csv,noheader,nounits) -split ',\s*'
  $tm = 0.0
  try {
    $game = @(Get-Process -Name GBReconnected -ErrorAction SilentlyContinue | ForEach-Object { $_.Id })
    (Get-Counter "\GPU Engine(*engtype_3D)\Utilization Percentage" -ErrorAction Stop).CounterSamples |
      Where-Object { $_.InstanceName -match '^pid_(\d+)_' -and $game -contains [int]$Matches[1] -and $_.CookedValue -lt 1000 } |
      ForEach-Object { $tm += $_.CookedValue }
  } catch {}
  $gms = "-"; $fps = "-"
  if (Test-Path $log) {
    $tail = Get-Content $log -Tail 150
    $g = $tail | Select-String 'video: GPU ([\d.]+) ms a frame' | Select-Object -Last 1
    if ($g) { $gms = $g.Matches[0].Groups[1].Value }
    $f = $tail | Select-String 'gbmp-frame: draw ([\d.]+) fps' | Select-Object -Last 1
    if ($f) { $fps = $f.Matches[0].Groups[1].Value }
  }
  [string]::Format($inv, "{0,-8} {1,8}% {2,7:F0}% {3,9} {4,9} {5,8} {6,9} {7,6}",
    (Get-Date -Format HH:mm:ss), $nv[0], $tm, $gms, $nv[1], $nv[2], $nv[3], $fps)
}
