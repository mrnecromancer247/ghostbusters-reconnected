# Captures a screen region of the gbmp window as fast as it can for a few seconds and reports how much
# each capture differs from the one before: with a still camera, something animating at 30 fps over a
# 60 fps picture changes every second capture (a "x . x . x" pattern), at 60 fps every capture.
#   powershell -ExecutionPolicy Bypass -File tools\nr\motion_probe.ps1 [-Seconds 2] [-Size 400] [-Out dir]
# -Out also saves the captures as PNG (to look at frame by frame).
param([double]$Seconds = 2, [int]$Size = 400, [string]$Out = "")
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @"
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
using System.Collections.Generic; using System.Diagnostics;
public static class Probe {
  [StructLayout(LayoutKind.Sequential)] public struct R { public int l,t,r,b; }
  [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out R r);
  [StructLayout(LayoutKind.Sequential)] public struct PT { public int x,y; }
  [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref PT p);
  public static string Run(IntPtr hwnd, double seconds, int size, string outDir) {
    R r; GetClientRect(hwnd, out r); PT p = new PT(); ClientToScreen(hwnd, ref p);
    int w = Math.Min(size, r.r), h = Math.Min(size, r.b);
    int x0 = p.x + (r.r - w) / 2, y0 = p.y + (r.b - h) / 2;
    var frames = new List<Bitmap>(); var times = new List<double>(); var sw = Stopwatch.StartNew();
    while (sw.Elapsed.TotalSeconds < seconds) {
      var b = new Bitmap(w, h, PixelFormat.Format32bppArgb);
      using (var g = Graphics.FromImage(b)) g.CopyFromScreen(x0, y0, 0, 0, new Size(w, h));
      frames.Add(b); times.Add(sw.Elapsed.TotalMilliseconds);
    }
    var sb = new System.Text.StringBuilder();
    sb.AppendFormat("{0} captures in {1:F2} s ({2:F1}/s), region {3}x{4}\n", frames.Count, seconds, frames.Count / seconds, w, h);
    byte[] prev = null; int i = 0; int changed = 0, same = 0; var pattern = new System.Text.StringBuilder();
    foreach (var b in frames) {
      var d = b.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
      var cur = new byte[d.Stride * h]; Marshal.Copy(d.Scan0, cur, 0, cur.Length); b.UnlockBits(d);
      if (prev != null) {
        long diff = 0; for (int k = 0; k < cur.Length; k += 4) diff += Math.Abs(cur[k] - prev[k]) + Math.Abs(cur[k+1] - prev[k+1]) + Math.Abs(cur[k+2] - prev[k+2]);
        double per = diff / (double)(w * h);
        if (per < 0.05) { same++; pattern.Append('.'); } else { changed++; pattern.Append('x'); }
      }
      if (outDir.Length > 0) b.Save(System.IO.Path.Combine(outDir, string.Format("cap{0:D3}.png", i)), ImageFormat.Png);
      prev = cur; i++;
    }
    sb.AppendFormat("changed {0}, identical {1}: {2}\n", changed, same, pattern.ToString());
    return sb.ToString();
  }
}
"@
$p = Get-Process GBReconnected, gbmp -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $p) { "no gbmp window"; exit 1 }
if ($Out) { New-Item -ItemType Directory -Force $Out | Out-Null }
[Probe]::Run($p.MainWindowHandle, $Seconds, $Size, $Out)
