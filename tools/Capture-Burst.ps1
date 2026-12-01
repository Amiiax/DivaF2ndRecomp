# Capture N screenshots of a process's main window client area, IntervalMs apart.
# Usage: .\Capture-Burst.ps1 -ProcessId 1234 -OutPrefix C:\tmp\shot -Count 12 -IntervalMs 40
param([Parameter(Mandatory)] [int] $ProcessId, [Parameter(Mandatory)] [string] $OutPrefix,
      [int] $Count = 12, [int] $IntervalMs = 40)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class WinCapB {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
[void][WinCapB]::SetProcessDPIAware()
$h = (Get-Process -Id $ProcessId).MainWindowHandle
[void][WinCapB]::SetForegroundWindow($h); Start-Sleep -Milliseconds 300
$r = New-Object WinCapB+RECT; [void][WinCapB]::GetClientRect($h, [ref]$r)
$pt = New-Object WinCapB+POINT; [void][WinCapB]::ClientToScreen($h, [ref]$pt)
$w = $r.R - $r.L; $hgt = $r.B - $r.T
$means = @()
for ($i = 0; $i -lt $Count; $i++) {
    $bmp = New-Object System.Drawing.Bitmap $w, $hgt
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($pt.X, $pt.Y, 0, 0, (New-Object System.Drawing.Size $w, $hgt))
    # mean brightness on a coarse grid, to spot alternating frames without viewing all of them
    $sum = 0; $n = 0
    for ($y = 8; $y -lt $hgt; $y += 48) { for ($x = 8; $x -lt $w; $x += 48) { $c = $bmp.GetPixel($x, $y); $sum += ($c.R + $c.G + $c.B) / 3; $n++ } }
    $means += [math]::Round($sum / $n, 1)
    $bmp.Save(("{0}_{1:D2}.png" -f $OutPrefix, $i), [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    Start-Sleep -Milliseconds $IntervalMs
}
"mean brightness per shot: " + ($means -join ' ')
