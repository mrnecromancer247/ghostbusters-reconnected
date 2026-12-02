# A/B run of two gbmp builds with the launcher's own arguments (dist\gbmp\user_data\logs\last_launch.txt),
# each with its own log: reports\run\bench_<Build>_<Run>.log. Compare with tools\nr\drawcost.py.
#   powershell -ExecutionPolicy Bypass -File tools\nr\bench_ab.ps1 -Build gbmp [-Run 1] [-Profile] [-NoWorker] [-Pgo] [-Gpu Intel] [-Scale 1] [-Extra "--gbmp.native_hz=30"] [-Gaps]
# Build: gbmp (dist\gbmp\GBReconnected.exe) or a copy dist\gbmp\gbmp_<Build>.exe put there for a comparison.
# -NoWorker: the draw worker off (NG2_DRAW_WORKER=0). -Profile: NG2_PROFILE=1 (its 5-s thread scan makes a
# ~50 ms frame every 5 s: compare frame times only between runs that both profile or both don't).
param([string]$Build = "gbmp", [int]$Run = 1, [switch]$Profile, [switch]$NoWorker, [switch]$Pgo, [string]$Gpu = "", [double]$Scale = 0, [string]$Extra = "", [switch]$Gaps)
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
$dist = "$root\dist\gbmp"
$exe = if ($Build -eq "gbmp") { "$dist\GBReconnected.exe" } else { "$dist\gbmp_$Build.exe" }
$log = "$root\reports\run\bench_$($Build)_$Run.log"
if (Test-Path $log) { Remove-Item $log -Confirm:$false }
$a = Get-Content "$dist\user_data\logs\last_launch.txt" | Where-Object { $_ -and $_ -notmatch '^--log\.file_name=' }
if ($Gpu) { $a = $a | ForEach-Object { $_ -replace '^--gbmp\.nr_gpu=.*', "--gbmp.nr_gpu=$Gpu" } }
if ($Scale -gt 0) { $a = $a | ForEach-Object { $_ -replace '^--gbmp\.nr_render_scale=.*', "--gbmp.nr_render_scale=$Scale" } }
$a += "--log.file_name=$log"
if ($Extra) { $a += ($Extra -split " " | Where-Object { $_ }) }  # e.g. "--gbmp.native_hz=30"
if ($Gaps) { $env:NG2_PRESENT_GAPS = "1" }  # present gaps each second (video.cpp)
if ($NoWorker) { $env:NG2_DRAW_WORKER = "0" }  # the draw worker (gbmp.nr_draw_worker, on by default)
if ($Pgo) {  # the instrumented build (step4_gbmp_pgo.bat gen): its profile, written on dist\gbmp\pgo.dump
  $env:LLVM_PROFILE_FILE = "$root\work\gbmp\pgo\gbmp-%p.profraw"
  if (Test-Path "$dist\pgo.dump") { Remove-Item "$dist\pgo.dump" -Confirm:$false }
}
if ($Profile) { $env:NG2_PROFILE = "1" }  # renderer stages, thread CPU, GPU time (video.cpp)
$p = Start-Process -FilePath $exe -ArgumentList $a -WorkingDirectory $dist -PassThru
"started $Build (pid $($p.Id)), log $log"
