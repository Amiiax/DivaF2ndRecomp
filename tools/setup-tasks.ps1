# DivaF2nd Setup.exe's side jobs, kept out of the executable (antivirus machine
# learning flagged a setup exe that zipped files to the desktop, made shortcuts
# and killed process trees itself). Run through tools\setup-task.cmd:
#   report    DivaF2nd-report.zip on the desktop: logs\setup.log (written by the
#             setup window), the game's logs and what the PC is. Nothing of the game.
#   shortcut  "Project DIVA F 2nd" on the desktop, to DivaF2nd.exe.
#   stop PID  ends the setup step and everything it started.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }
$Desktop = [Environment]::GetFolderPath('DesktopDirectory')

function Get-Launcher {
    # build.cmd leaves DivaF2nd.exe in port\build; it has to sit at the root.
    $exe = Join-Path $Root 'DivaF2nd.exe'
    $built = Join-Path $Root 'port\build\DivaF2nd.exe'
    if (-not (Test-Path $exe) -and (Test-Path $built)) { Copy-Item $built $exe }
    $exe
}

function Get-PcInfo {
    $lines = @()
    $lines += "Windows: " + [Environment]::OSVersion.VersionString + $(if ([Environment]::Is64BitOperatingSystem) { ', 64-bit' } else { ', 32-bit' })
    try {
        $os = Get-CimInstance Win32_OperatingSystem
        $lines += "Memory: {0} MB, {1} MB free" -f [int]($os.TotalVisibleMemorySize / 1024), [int]($os.FreePhysicalMemory / 1024)
    } catch { $lines += "Memory: ($($_.Exception.Message))" }
    $lines += "CPU threads: " + [Environment]::ProcessorCount
    try {
        $d = New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($Root))
        $lines += "Free disk: {0} GB on {1}" -f [int64]($d.AvailableFreeSpace / 1GB), $d.Name
    } catch { $lines += "Free disk: ($($_.Exception.Message))" }
    $lines += "Folder: $Root"
    $lines += "Build tools ready: " + (Test-Path (Join-Path $Root 'toolchain\path.txt'))
    $lines -join "`r`n"
}

function New-Report {
    Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
    $zip = Join-Path $Desktop 'DivaF2nd-report.zip'
    if (Test-Path $zip) { Remove-Item $zip }
    $files = @('logs\setup.log', 'run.log', 'run.err', 'logs\run.log', 'settings.ini', 'port\build\CMakeFiles\CMakeConfigureLog.yaml')
    # The logs DivaF2nd.exe kept after the last crashes (newest two).
    $crashes = Join-Path $Root 'crashes'
    if (Test-Path $crashes) {
        $files += Get-ChildItem $crashes -File | Sort-Object Name | Select-Object -Last 4 | ForEach-Object { "crashes\$($_.Name)" }
    }
    $archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
    try {
        $w = New-Object IO.StreamWriter ($archive.CreateEntry('pc.txt').Open()), (New-Object Text.UTF8Encoding $false)
        $w.Write((Get-PcInfo)); $w.Dispose()
        foreach ($f in $files) {
            $path = Join-Path $Root $f
            if (-not (Test-Path $path)) { continue }
            # The game may still hold its log open.
            $src = New-Object IO.FileStream $path, 'Open', 'Read', 'ReadWrite, Delete'
            $dst = $archive.CreateEntry($f.Replace('\', '/')).Open()
            try { $src.CopyTo($dst) } finally { $dst.Dispose(); $src.Dispose() }
        }
    } finally { $archive.Dispose() }
    Start-Process explorer.exe "/select,`"$zip`""
}

function New-Shortcut {
    $exe = Get-Launcher
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path $Desktop 'Project DIVA F 2nd.lnk'))
    $link.TargetPath = $exe
    $link.WorkingDirectory = $Root
    $link.IconLocation = "$exe,0"
    $link.Description = 'Project DIVA F 2nd'
    $link.Save()
}

try {
    switch ($args[0]) {
        'report'   { New-Report }
        'shortcut' { New-Shortcut }
        'launcher' { [Console]::Out.WriteLine((Get-Launcher)) }
        'stop'     { & taskkill.exe /T /F /PID ([int]$args[1]) | Out-Null }
        default    { throw "unknown task '$($args[0])'" }
    }
} catch {
    [Console]::Out.WriteLine($_.Exception.Message)
    exit 1
}
