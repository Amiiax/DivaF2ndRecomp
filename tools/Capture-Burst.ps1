# Capture N images of a process's main window, IntervalMs apart, from the
# window's own contents (PrintWindow), never from the screen -- other windows
# on top of it are not captured.
# Usage: .\Capture-Burst.ps1 -ProcessId 1234 -OutPrefix C:\tmp\shot -Count 12 -IntervalMs 40
param([Parameter(Mandatory)] [int] $ProcessId, [Parameter(Mandatory)] [string] $OutPrefix,
      [int] $Count = 12, [int] $IntervalMs = 40)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class WinPrintB {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
[void][WinPrintB]::SetProcessDPIAware()
$h = (Get-Process -Id $ProcessId).MainWindowHandle
$r = New-Object WinPrintB+RECT; [void][WinPrintB]::GetClientRect($h, [ref]$r)
$w = $r.R - $r.L; $hgt = $r.B - $r.T
$means = @()
for ($i = 0; $i -lt $Count; $i++) {
    $bmp = New-Object System.Drawing.Bitmap $w, $hgt
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $hdc = $g.GetHdc(); [void][WinPrintB]::PrintWindow($h, $hdc, 3); $g.ReleaseHdc($hdc)
    $sum = 0; $n = 0
    for ($y = 8; $y -lt $hgt; $y += 48) { for ($x = 8; $x -lt $w; $x += 48) { $c = $bmp.GetPixel($x, $y); $sum += ($c.R + $c.G + $c.B) / 3; $n++ } }
    $means += [math]::Round($sum / $n, 1)
    $bmp.Save(("{0}_{1:D2}.png" -f $OutPrefix, $i), [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    Start-Sleep -Milliseconds $IntervalMs
}
"mean brightness per shot: " + ($means -join ' ')
