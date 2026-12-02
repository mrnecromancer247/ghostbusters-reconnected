# Frame pacing measurement run (reports/smooth30.md): one solo host instance with the pacing log,
# the pacing A/B cycle and a screenshot every 10 s. Play a player match; close the game to finish.
# usage: powershell -File tools\smooth30.ps1 -Run m1 [-Driver d3d12|vulkan] [-Scale 1|2] [-Latency 0..3]
#        [-Seconds 30] [-Modes "<gbmp.pacing_ab spec>"] [-Extra "..."]
# Output: reports/run/s30_<Run>.log, s30_<Run>_pacing.csv, s30_<Run>_snaps/*.png
# Report: python -I tools/pacing.py reports/run/s30_<Run>_pacing.csv
param([string]$Run = "m1", [string]$Driver = "d3d12", [int]$Scale = 1, [int]$Latency = 0,
      [int]$Seconds = 30, [string]$Modes = "", [string]$Extra = "")
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
if (-not $Modes) {
  $Modes = "gpu.vsync=true,gpu.vblank_source=timer;" +
           "gpu.vsync=true,gpu.vblank_source=display,gpu.vblank_display_offset_ms=0;" +
           "gpu.vsync=true,gpu.vblank_source=display,gpu.vblank_display_offset_ms=4;" +
           "gpu.vsync=false,gpu.vblank_source=timer"
}
$name = "s30_$Run"
$csv = "$root\reports\run\$($name)_pacing.csv"
$args = "--kernel.headless=true --gbmp.net_mode=host --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1 " +
        "--gpu.driver=$Driver --gpu.resolution_scale_x=$Scale --gpu.resolution_scale_y=$Scale " +
        "--gpu.max_frame_latency=$Latency --gpu.pacing_log=$csv " +
        "--gbmp.pacing_ab=$Modes --gbmp.pacing_ab_seconds=$Seconds $Extra"
taskkill /IM GBReconnected.exe /F 2>$null | Out-Null; taskkill /IM gbmp.exe /F 2>$null | Out-Null
Start-Sleep 1
$out = powershell -File "$root\run_gbmp.ps1" -Name $name -Instance 0 -Seconds 3600 -NoWait -X 0 -Y 40 -Extra $args
$out
$procId = ($out | Select-String -Pattern 'pid=(\d+)').Matches[0].Groups[1].Value
Start-Process powershell -WindowStyle Hidden -ArgumentList @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
  "$root\tools\snap_loop.ps1", "-Pids", "$procId", "-Prefix", $name, "-Every", "10", "-Minutes", "30")
"snap loop started for pid $procId"
