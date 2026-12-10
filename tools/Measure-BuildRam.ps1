# Measure the memory a build takes: runs build.cmd and samples, every second,
# the memory the compiler and linker processes use together. Prints the peak,
# which is the number the README's "Memory" line is about.
#
# Usage (from the repository root, after tools\Setup.ps1):
#   powershell -ExecutionPolicy Bypass -File tools\Measure-BuildRam.ps1 [-Jobs 1] [-Clean]
#
#   -Jobs   BUILD_JOBS for this build (default: what build.cmd picks)
#   -Clean  delete port\build first, so every file is compiled
param([int] $Jobs = 0, [switch] $Clean)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
if ($Clean -and (Test-Path "$Root\port\build")) { Remove-Item -Recurse -Force "$Root\port\build" }
if ($Jobs -gt 0) { $env:BUILD_JOBS = "$Jobs" }

# cmd /c strips the outer pair of quotes when the line holds several: one extra pair around it all.
$build = Start-Process cmd.exe -ArgumentList '/c', "`"`"$Root\build.cmd`" > `"$Root\build.log`" 2>&1`"" -PassThru -WindowStyle Hidden
$peak = 0; $peakAt = ''; $start = Get-Date
while (-not $build.HasExited) {
    # LLVM-MinGW's clang.exe is a small wrapper: the compiler is its child (clang-NN, ld.lld...).
    $procs = @(Get-Process | Where-Object { $_.Name -match '^(clang|lld|ld\.lld|link)' })
    $sum = ($procs | Measure-Object WorkingSet64 -Sum).Sum
    if ($sum -gt $peak) { $peak = $sum; $peakAt = '{0:mm\:ss}, {1} process(es)' -f ((Get-Date) - $start), $procs.Count }
    $free = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory * 1KB
    Write-Host ("`r{0:mm\:ss}  compilers {1,6:N1} GB  peak {2,6:N1} GB  free {3,6:N1} GB" -f ((Get-Date) - $start), ($sum / 1GB), ($peak / 1GB), ($free / 1GB)) -NoNewline
    Start-Sleep -Seconds 1
}
Write-Host ''
Write-Host ("Build exit code {0} after {1:hh\:mm\:ss} (log: build.log)" -f $build.ExitCode, ((Get-Date) - $start))
Write-Host ("Peak memory of the compilers: {0:N1} GB at {1}" -f ($peak / 1GB), $peakAt) -ForegroundColor Green
