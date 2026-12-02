# While a bench run plays (tools\nr\bench_ab.ps1), every -Every seconds: the title's own profiler for
# -Seconds (tools\fps\prof.py) -> reports\run\prof_<Name>_<n>.pkl. Ends when the game exits.
# Summarize with: python -I tools\nr\phases.py reports\run\prof_<Name>_*.pkl
#   powershell -ExecutionPolicy Bypass -File tools\nr\bench_capture.ps1 -Name sse_2 [-Every 15] [-Seconds 0.5]
param([string]$Name = "run", [int]$Every = 15, [double]$Seconds = 0.5)
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
$p = Get-Process GBReconnected, gbmp_sse, gbmp_v3, gbmp_dw, gbmp -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p) { "no game running"; exit 1 }
"capturing $($p.ProcessName) pid $($p.Id)"
$n = 0
while (-not $p.HasExited) {
  Start-Sleep -Seconds $Every
  if ($p.HasExited) { break }
  $n++
  $out = "$root\reports\run\prof_$($Name)_$n"
  python -I "$root\tools\fps\prof.py" $p.Id $Seconds $out
  $p.Refresh()
}
"done: $n captures"
