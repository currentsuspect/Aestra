# Clicks the workspace tabs of a finished Windows build with a real mouse at a display scale (Settings > Display >
# Scale) and fails when a click does not reach them. Beta report, 26 Dec 2026: at 125 % Windows took clicks on
# Timeline and Arsenal as dragging the title bar, so nobody could leave Audition. A 100 % runner never shows that.
#   windows_click_check.ps1 -App <folder with Aestra.exe> -Scale 125 -Out <folder for screenshots>
param([Parameter(Mandatory)][string]$App, [int]$Scale = 125, [string]$Out = "click-check")
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path; $App = (Resolve-Path $App).Path
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices;
public static class U {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int x, int y, uint d, UIntPtr e);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
  [DllImport("user32.dll")] static extern int GetDisplayConfigBufferSizes(uint f, out uint p, out uint m);
  [DllImport("user32.dll")] static extern int QueryDisplayConfig(uint f, ref uint p, byte[] pa, ref uint m, byte[] ma, IntPtr z);
  [DllImport("user32.dll")] static extern int DisplayConfigGetDeviceInfo(byte[] b);
  [DllImport("user32.dll")] static extern int DisplayConfigSetDeviceInfo(byte[] b);
  // The call Settings itself makes. A path entry is 72 bytes and starts with the source's adapter id and id (12 bytes).
  public static int SetScale(int percent) {
    uint p, m; int r = GetDisplayConfigBufferSizes(2, out p, out m); if (r != 0) return r;
    var pa = new byte[p * 72]; var ma = new byte[m * 64];
    r = QueryDisplayConfig(2, ref p, pa, ref m, ma, IntPtr.Zero); if (r != 0) return r;
    var g = new byte[32]; BitConverter.GetBytes(-3).CopyTo(g, 0); BitConverter.GetBytes(32).CopyTo(g, 4); Array.Copy(pa, 0, g, 8, 12);
    r = DisplayConfigGetDeviceInfo(g); if (r != 0) return r;
    int[] steps = {100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500};
    var s = new byte[24]; BitConverter.GetBytes(-4).CopyTo(s, 0); BitConverter.GetBytes(24).CopyTo(s, 4); Array.Copy(pa, 0, s, 8, 12);
    BitConverter.GetBytes(Array.IndexOf(steps, percent) + BitConverter.ToInt32(g, 20)).CopyTo(s, 20);
    return DisplayConfigSetDeviceInfo(s);
  }
}
"@
[void][U]::SetProcessDpiAwarenessContext([IntPtr](-4))
try { Set-DisplayResolution -Width 1920 -Height 1080 -Force } catch { "resolution stays: $_" }
Start-Sleep 2
if (($rc = [U]::SetScale($Scale)) -ne 0) { throw "could not set the display scale ($rc)" }
Start-Sleep 3

$script:n = 0; $script:last = $null; $failures = @()
# A screenshot, and how much of the window's upper half changed since the one before (0..1, sampled every 16 px).
function Shot([string]$what) {
  $script:n++
  $w = [U]::GetSystemMetrics(0); $h = [U]::GetSystemMetrics(1)
  $bmp = New-Object System.Drawing.Bitmap $w, $h; $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen(0, 0, 0, 0, (New-Object System.Drawing.Size $w, $h)); $bmp.Save("$Out\{0:D2}-$what.png" -f $script:n)
  $now = for ($y = 40; $y -lt $h / 2; $y += 16) { for ($x = 0; $x -lt $w; $x += 16) { $bmp.GetPixel($x, $y).ToArgb() } }
  $g.Dispose(); $bmp.Dispose()
  $changed = 0; if ($script:last) { for ($i = 0; $i -lt $now.Count; $i++) { if ($now[$i] -ne $script:last[$i]) { $changed++ } } }
  $script:last = $now
  return $changed / $now.Count
}
function Click([int]$x, [int]$y) {
  [void][U]::SetCursorPos($x - 4, $y); Start-Sleep -Milliseconds 150; [void][U]::SetCursorPos($x, $y); Start-Sleep -Milliseconds 250
  [U]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 90; [U]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep 2
}
function Hit([int]$x, [int]$y) { [U]::SendMessage($h, 0x84, [IntPtr]::Zero, [IntPtr](($y -shl 16) -bor ($x -band 0xffff))).ToInt32() }

$env:GALLIUM_DRIVER = "llvmpipe"
$a = Start-Process "$App\Aestra.exe" -WorkingDirectory $App -PassThru
try {
  for ($i = 0; $i -lt 40 -and $a.MainWindowHandle -eq [IntPtr]::Zero; $i++) { Start-Sleep 1; $a.Refresh() }
  Start-Sleep 15; $a.Refresh(); $h = $a.MainWindowHandle
  [void][U]::SetForegroundWindow($h); [void][U]::ShowWindow($h, 3); Start-Sleep 3
  $dpi = [U]::GetDpiForWindow($h)
  if ($dpi -ne 96 * $Scale / 100) { throw "the window is at $dpi dpi, not at $Scale %" }
  $r = New-Object U+RECT; [void][U]::GetWindowRect($h, [ref]$r)
  $cx = [int](($r.L + $r.R) / 2); $cy = [int](($r.T + $r.B) / 2)
  [void](Shot "opened")
  Click ($cx - 12) ($cy + 69); Click ($cx + 160) ($cy + 130)   # the welcome: "Skip, set me up with the usual", then "Start"
  [void](Shot "welcomed")
  foreach ($step in @(@(2, "audition"), @(1, "timeline"), @(2, "audition"), @(0, "arsenal"), @(1, "timeline"))) {
    $x = $cx + ($step[0] - 1) * 103; $y = $r.T + 16
    $hit = Hit $x $y; Click $x $y; $changed = Shot $step[1]
    "{0,-9} at {1},{2}: Windows says {3}, {4:P0} of the view changed" -f $step[1], $x, $y, $(if ($hit -eq 1) { "control" } elseif ($hit -eq 2) { "TITLE BAR" } else { $hit }), $changed
    if ($hit -ne 1) { $failures += "$($step[1]): the click goes to the title bar" }
    if ($changed -lt 0.02) { $failures += "$($step[1]): nothing changed on screen" }
  }
  # Close, maximize, minimize: 34 px wide, 38 px apart, from 8 px off the right edge.
  foreach ($i in 0..2) { if ((Hit ($r.R - 25 - 38 * $i) ($r.T + 16)) -ne 1) { $failures += "window button $i from the right goes to the title bar" } }
  if ($a.HasExited) { $failures += "Aestra stopped by itself" }
} finally {
  if (-not $a.HasExited) { Stop-Process -Id $a.Id -Force }
  Get-ChildItem "$env:LOCALAPPDATA\Aestra\logs" -Filter "aestra-*.log" -ErrorAction SilentlyContinue | Copy-Item -Destination $Out
}
if ($failures) { $failures | ForEach-Object { "::error::at $Scale %: $_" }; exit 1 }
"Every tab and window button gets its clicks at $Scale %."
