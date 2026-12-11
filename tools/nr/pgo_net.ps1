# Two instances of a gbmp build on this PC for a network match (instance 0 with the launcher's arguments,
# instance 1 with its own profile dist\gbmp\user_inst1, ports +10), windows side by side. Logs:
# reports\run\<Name>_i0.log / _i1.log. -Pgo: the instrumented build's profiles (work\gbmp\pgo\gbmp-<pid>.profraw,
# written when dist\gbmp\pgo.dump appears).
# -Build1: instance 1 (the right window) from another build; -Root1: its profile folder (app.user_root). -Scale: gbmp.nr_render_scale of both (0: the launcher's); -Gpu1: gbmp.nr_gpu of instance 1 (e.g. Intel).
#   powershell -ExecutionPolicy Bypass -File tools\nr\pgo_net.ps1 [-Build pgogen] [-Name net_pgo] [-Pgo] [-Scale 1] [-Gpu1 Intel]
param([string]$Build = "pgogen", [string]$Name = "net_pgo", [switch]$Pgo, [double]$Scale = 0, [string]$Gpu1 = "", [string]$Extra = "", [string]$Build1 = "", [string]$Root1 = "", [string]$Extra1 = "")
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
$dist = "$root\dist\gbmp"
function Get-GbExe([string]$b) { if ($b -eq "gbmp") { "$dist\GBReconnected.exe" } else { "$dist\gbmp_$b.exe" } }
$exe = Get-GbExe $Build
if ($Pgo) {
  $env:LLVM_PROFILE_FILE = "$root\work\gbmp\pgo\gbmp-%p.profraw"
  if (Test-Path "$dist\pgo.dump") { Remove-Item "$dist\pgo.dump" -Confirm:$false }
}
$base = Get-Content "$dist\user_data\logs\last_launch.txt" | Where-Object { $_ -and $_ -notmatch '^--log\.file_name=' }
# Always for test runs, in place of the launcher's own values (a repeated flag does not override the first):
# no vibration, no keyboard / mouse capture, no decouple.
$fixed = @{ "hid.vibration" = "false"; "gbmp.keyboard" = "false"; "gbmp.decouple" = "false" }
$base = $base | Where-Object { $n = ($_ -replace '^--([^=]+)=.*', '$1'); -not $fixed.ContainsKey($n) }
$base += ($fixed.GetEnumerator() | ForEach-Object { "--$($_.Key)=$($_.Value)" })
# -Extra flags replace the launcher's values of the same names.
$extraNames = @($Extra -split " " | Where-Object { $_ -match '^--[^=]+=' } | ForEach-Object { $_ -replace '^--([^=]+)=.*', '$1' })
$base = $base | Where-Object { $n = ($_ -replace '^--([^=]+)=.*', '$1'); $extraNames -notcontains $n }
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class GbWin2 {
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
}
"@
$procs = @()
foreach ($i in 0, 1) {
  $a = $base
  if ($i -eq 1) {
    $a = $a | ForEach-Object {
      $_ -replace '^--gbmp\.instance=.*', '--gbmp.instance=1' `
         -replace '^--gbmp\.xuid=.*', '--gbmp.xuid=0x00098AEC2836F1E0' `
         -replace '^--gbmp\.gamertag=.*', '--gbmp.gamertag=maxwell247b' `
         -replace '^--app\.user_root=.*', "--app.user_root=$dist\user_inst1"
    }
  }
  if ($Scale -gt 0) { $a = $a | ForEach-Object { $_ -replace '^--gbmp\.nr_render_scale=.*', "--gbmp.nr_render_scale=$Scale" } }
  if ($i -eq 1 -and $Root1) { $a = $a | ForEach-Object { $_ -replace '^--app.user_root=.*', "--app.user_root=$Root1" } }
  if ($i -eq 1 -and $Gpu1) { $a = $a | ForEach-Object { $_ -replace '^--gbmp\.nr_gpu=.*', "--gbmp.nr_gpu=$Gpu1" } }
  $log = "$root\reports\run\$($Name)_i$i.log"
  if (Test-Path $log) { Remove-Item $log -Confirm:$false }
  $a += "--log.file_name=$log"
  if ($Extra) { $a += ($Extra -split " " | Where-Object { $_ }) }
  # -Extra1: instance 1 only, replacing its values of the same names (e.g. the emulated GPU next to a native one).
  if ($i -eq 1 -and $Extra1) {
    $names1 = @($Extra1 -split " " | Where-Object { $_ -match '^--[^=]+=' } | ForEach-Object { $_ -replace '^--([^=]+)=.*', '$1' })
    $a = @($a | Where-Object { $n = ($_ -replace '^--([^=]+)=.*', '$1'); $names1 -notcontains $n }) + ($Extra1 -split " " | Where-Object { $_ })
  }
  $e = if ($i -eq 1 -and $Build1) { Get-GbExe $Build1 } else { $exe }
  $p = Start-Process -FilePath $e -ArgumentList $a -WorkingDirectory $dist -PassThru
  "instance $i pid $($p.Id), log $log"
  $procs += $p
  Start-Sleep -Seconds 3
}
foreach ($i in 0, 1) {
  $p = $procs[$i]
  for ($t = 0; $t -lt 60; $t++) {
    $p.Refresh()
    if ($p.MainWindowHandle -ne 0) {
      [GbWin2]::SetWindowPos($p.MainWindowHandle, [IntPtr]::Zero, 10 + 960 * $i, 40, 0, 0, 0x0001 -bor 0x0004) | Out-Null
      break
    }
    Start-Sleep -Milliseconds 500
  }
}
