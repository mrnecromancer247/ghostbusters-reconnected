# While a bench run plays (tools\nr\bench_ab.ps1), every -Every seconds: the stack sampler on the game's main
# thread for -Seconds at -Hz (tools\fps\sampler.py, symbols from the build's gbmp.map) ->
# reports\run\samp_<Name>_<n>.txt. Ends when the game exits.
#   powershell -ExecutionPolicy Bypass -File tools\nr\bench_sample.ps1 -Name dw_3 [-Every 20] [-Seconds 5] [-Hz 500]
param([string]$Name = "run", [int]$Every = 20, [double]$Seconds = 5, [int]$Hz = 500)
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
$map = "$root\work\gbmp\out\build\win-amd64-sdk\gbmp.map"
$p = Get-Process GBReconnected, gbmp -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p) { "no game running"; exit 1 }
"sampling pid $($p.Id)"
$n = 0
while (-not $p.HasExited) {
  Start-Sleep -Seconds $Every
  if ($p.HasExited) { break }
  $n++
  python -I "$root\tools\fps\sampler.py" $p.Id $map $Seconds $Hz "main" > "$root\reports\run\samp_$($Name)_$n.txt" 2>&1
  $p.Refresh()
}
"done: $n samples"
