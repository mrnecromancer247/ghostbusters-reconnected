# Start-of-match A/B runs: launches host (instance 0) and client (instance 1) with the same
# configuration and gbmp.start_trace on. Logs: reports/run/ab<Config>_<Run>_i0.log / _i1.log.
# usage: powershell -File tools\fps\startab.ps1 -Config 0..4 -Run N [-Extra "--gbmp.x=y"] [-Solo]
#   -Solo: host only (a player match can be started alone)
#   0: gbmp.decouple=false
#   1: decouple, no interpolation
#   2: decouple, camera interpolation only
#   3: decouple, object interpolation only
#   4: decouple, camera and object interpolation
param([int]$Config = 1, [int]$Run = 1, [string]$Extra = "", [switch]$Solo)
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
$cfg = @(
  "--gbmp.decouple=false --gbmp.interp_camera=false --gbmp.interp_objects=false",
  "--gbmp.decouple=true --gbmp.interp_camera=false --gbmp.interp_objects=false",
  "--gbmp.decouple=true --gbmp.interp_camera=true --gbmp.interp_objects=false",
  "--gbmp.decouple=true --gbmp.interp_camera=false --gbmp.interp_objects=true",
  "--gbmp.decouple=true --gbmp.interp_camera=true --gbmp.interp_objects=true"
)[$Config]
$common = "--gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1 --gbmp.render_fps=60 --gpu.vsync=true --gpu.guest_vblank_hz=1000 --gbmp.start_trace=true $cfg $Extra"
taskkill /IM GBReconnected.exe /F 2>$null | Out-Null; taskkill /IM gbmp.exe /F 2>$null | Out-Null
Start-Sleep 2
$name = "ab$($Config)_$($Run)"
powershell -File "$root\run_gbmp.ps1" -Name "$($name)_i0" -Instance 0 -Seconds 1800 -NoWait -X 0 -Y 40 -Extra "--gbmp.net_mode=host $common"
if ($Solo) { exit 0 }
Start-Sleep 4
powershell -File "$root\run_gbmp.ps1" -Name "$($name)_i1" -Instance 1 -Seconds 1800 -NoWait -X 960 -Y 40 -Extra "--gbmp.net_mode=join --gbmp.join=127.0.0.1:3100 $common"
