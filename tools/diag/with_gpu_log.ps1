# Runs a program and writes the NVIDIA card's state once a second until it ends (only the logger started here is stopped).
# usage: with_gpu_log.ps1 <out.csv> <program> [arguments]
$csv = $args[0]; $exe = $args[1]; $rest = @($args | Select-Object -Skip 2)
$query = 'timestamp,clocks.gr,utilization.gpu,power.draw,temperature.gpu,clocks_event_reasons.active'
$log = Start-Process nvidia-smi -WindowStyle Hidden -PassThru -ArgumentList "--query-gpu=$query --format=csv,noheader,nounits -l 1" -RedirectStandardOutput $csv
try {
  $exe = (Resolve-Path $exe).Path
  if ($rest.Count) { Start-Process $exe -ArgumentList $rest -Wait } else { Start-Process $exe -Wait }
} finally {
  Stop-Process -Id $log.Id -Force -ErrorAction SilentlyContinue
}
