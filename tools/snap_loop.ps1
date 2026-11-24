# Periodically snapshot the windows of the given processes until they exit or time runs out.
# usage: snap_loop.ps1 -Pids "123 456" -Prefix run15 [-Every 15] [-Minutes 20]
param([string]$Pids, [string]$Prefix, [int]$Every = 15, [int]$Minutes = 20)
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
$dir = "$root\reports\run\$Prefix`_snaps"
New-Item -ItemType Directory -Force $dir | Out-Null
$list = $Pids.Trim().Split(' ') | ForEach-Object { [int]$_ }
$t0 = Get-Date
while (((Get-Date) - $t0).TotalMinutes -lt $Minutes) {
  $alive = 0
  $stamp = (Get-Date -Format HHmmss)
  for ($i = 0; $i -lt $list.Count; $i++) {
    if (Get-Process -Id $list[$i] -ErrorAction SilentlyContinue) {
      $alive++
      powershell -NoProfile -ExecutionPolicy Bypass -File "$root\tools\snap_window.ps1" -ProcId $list[$i] -Out "$dir\$stamp`_i$i.png" | Out-Null
    }
  }
  if ($alive -eq 0) { break }
  Start-Sleep $Every
}
"snap loop done: " + (Get-ChildItem $dir).Count + " files"
