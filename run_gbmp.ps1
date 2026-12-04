# Run GBReconnected.exe windowed with a file log, wait up to $Seconds, then stop it.
# usage: powershell -File run_gbmp.ps1 -Name run01 [-Seconds 90] [-Instance 0] [-X 40 -Y 40]
#        [-UserRoot path] [-NoWait] [-Extra "--kernel.headless=true ..."]
# Instance N: --gbmp.instance=N, own user root (work\user_inst<N>, seeded once from the profile in
# which the DISCLAIMER dialog was already answered), window moved to X/Y (SDK has no window
# position setting; moved from outside with SetWindowPos once the window exists).
param([string]$Name = "run01", [int]$Seconds = 90, [int]$Instance = 0, [int]$X = -1, [int]$Y = -1,
      [string]$UserRoot = "", [switch]$NoWait, [string]$Extra = "", [string]$Exe = "")
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
if (-not $Exe) { $Exe = "$root\work\gbmp\out\build\win-amd64-sdk\Release\GBReconnected.exe" }  # -Exe: another copy (e.g. one without dlc\)
$logd = "$root\reports\run"
New-Item -ItemType Directory -Force $logd | Out-Null
$log  = "$logd\$Name.log"
if (Test-Path $log) { Remove-Item $log -Confirm:$false }

if (-not $UserRoot) { $UserRoot = "$root\work\user_inst$Instance" }
if (-not (Test-Path $UserRoot)) {
  $seed = "$root\work\gbmp\out\build\win-amd64-sdk\Release\user"
  New-Item -ItemType Directory -Force $UserRoot | Out-Null
  if (Test-Path "$seed\494707F4") { Copy-Item -Recurse "$seed\494707F4" $UserRoot }
  "seeded $UserRoot"
}
if ($X -lt 0) { $X = 40 + 660 * $Instance }
if ($Y -lt 0) { $Y = 40 + 60 * $Instance }

$args = @(
  "--game_data_root=$root\work\game",
  "--metadata_root=$root\work\gbmp\metadata",
  "--app.user_root=$UserRoot",
  "--gbmp.instance=$Instance",
  "--ui.fullscreen=false", "--ui.window_width=1280", "--ui.window_height=720",
  "--log.file_name=$log",
  "--log.console=false",
  "--log.level=info",
  "--log.categories.xam=debug",
  "--log.categories.kernel=debug",
  "--log.categories.filesystem=debug",
  "--log.categories.title=debug",
  "--log.categories.core=debug"
) + ($Extra -split ' ' | Where-Object { $_ })
$p = Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory (Split-Path $exe) -PassThru
"pid=$($p.Id) instance=$Instance user_root=$UserRoot"

Add-Type @"
using System; using System.Runtime.InteropServices;
public static class GbWin {
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
}
"@
$t0 = Get-Date
while (((Get-Date) - $t0).TotalSeconds -lt 30) {
  $p.Refresh()
  if ($p.HasExited) { break }
  if ($p.MainWindowHandle -ne 0) {
    [GbWin]::SetWindowPos($p.MainWindowHandle, [IntPtr]::Zero, $X, $Y, 0, 0, 0x0001 -bor 0x0004) | Out-Null  # NOSIZE|NOZORDER
    "window moved to $X,$Y"
    break
  }
  Start-Sleep -Milliseconds 250
}
if ($NoWait) { return }
$exited = $p.WaitForExit($Seconds * 1000)
if (-not $exited) { Stop-Process -Id $p.Id -Force; "killed after $Seconds s" } else { "exited code=$($p.ExitCode)" }
if (Test-Path $log) { "log lines: " + (Get-Content $log | Measure-Object -Line).Lines } else { "no log file" }
