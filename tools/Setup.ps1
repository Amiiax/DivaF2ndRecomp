# Set up everything build.cmd needs, from your own game disc and Sony's firmware.
#
# Usage (from the repository root, in PowerShell):
#   powershell -ExecutionPolicy Bypass -File tools\Setup.ps1 -Iso <BLUS31431.iso> [-Key <disc.dkey>] [-InstallTools] [-NoFfmpeg] [-Force]
#
#   -Iso           dump of the BLUS-31431 disc (.iso), or its extracted folder (the
#                  one holding PS3_GAME); not needed once game\ exists.
#   -Key           the disc key (.dkey, 32 hex characters) of an encrypted dump, such as
#                  a Redump ISO; the ISO is then decrypted on the way (tools\Decrypt-PS3Iso.ps1).
#                  Ignored when the ISO is already decrypted.
#   -InstallTools  ignored (the build tools are always private, see step 1); kept for older launchers
#   -NoFfmpeg     skip FFmpeg (the game runs, its movies stay black)
#   -Force         redo the lift steps even if their output already exists
#
# Every step is skipped when its output is already there, so the script can be
# rerun after a failure. Nothing it downloads or generates is committed.
param(
    [string] $Iso = '',
    [string] $Key = '',
    [switch] $InstallTools,
    [switch] $NoFfmpeg,
    [switch] $Force
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
# Inherited by every tool started from here: the PC stays usable during the setup.
try { (Get-Process -Id $PID).PriorityClass = 'BelowNormal' } catch { }
# Python's UTF-8 mode: the tools open their files without an encoding, so on
# a Japanese, Chinese or Russian Windows they wrote with the system code page
# (cp932...) and the lift died on the first '—' in a comment. Inherited by
# every Python the tools start themselves.
$env:PYTHONUTF8 = '1'
# Settings of other development tools on this PC, which ours would obey.
'PYTHONHOME', 'PYTHONPATH', 'PYTHONSTARTUP', 'GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE' | ForEach-Object { Remove-Item "Env:$_" -ErrorAction SilentlyContinue }
$Root = Split-Path $PSScriptRoot -Parent
# PowerShell reads [ ] in a path as a wildcard: nothing below would find its files.
if ($Root -match '[\[\]]') { Write-Host 'ERROR: the folder of the program has [ or ] in its name, which the setup cannot read: rename it, or move it to one such as C:\DivaF2ndRecomp, and start again' -ForegroundColor Red; exit 1 }
# RPCS3 cannot open a file whose path has letters outside this PC's code page.
$ansi = [Text.Encoding]::Default
if ($ansi.GetString($ansi.GetBytes($Root)) -cne $Root) { Write-Host 'ERROR: the folder of the program has letters that the language of this Windows lacks (Japanese ones, for example), which a tool of the setup cannot read: rename it, or move it to one such as C:\DivaF2ndRecomp, and start again' -ForegroundColor Red; exit 1 }
Set-Location $Root

# Pinned versions (the ones the port was developed and tested with).
$Ps3recompUrl    = 'https://github.com/sp00nznet/ps3recomp'
$Ps3recompCommit = 'e85647a33ce5f9391788f0e3f52ab395a7fe6a89'
$Rpcs3Url        = 'https://github.com/RPCS3/rpcs3-binaries-win/releases/download/build-26c0f450b42c28a9fe745fdfe8ff4246543a36c5/rpcs3-v0.0.44-20683-26c0f450_win64_msvc.7z'
$Rpcs3Sha256     = '063b656739e9997bb2b7f6aaa61c2eaead9106d2542b09dfaaa091506872a14c'
$FfmpegUrl       = 'https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-10-31-12-59/ffmpeg-n9.0.2-39-g7adfbe40dc-win64-lgpl-shared-9.0.zip'
$FfmpegSha256    = 'e907b01fa4783913151237e37df2a10fa97d99a1598a021bf59d4ae62ffed4c0'
# A private Python (the official embeddable build) and the wheels ps3recomp's
# tools need, in ext\python: whatever Python the PC has, or none, does not matter.
$PyEmbedUrl      = 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip'
$PyEmbedSha256   = '4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3'
$Wheels = @(
    @('https://files.pythonhosted.org/packages/8c/b1/f4b32febb3a88f73744deb4b5c8187e5e5ed5a24fd4ee54d965ccbc569cf/pycryptodome-3.24.1-cp37-abi3-win_amd64.whl', 'c00aa444033bac0379413728e92223c7e2f2b5b85fb3e9284fee19239b6ad8a4'),
    @('https://files.pythonhosted.org/packages/50/e6/6f06fdb6a9ed32b2f7cd9c036b92d5324112c3ef7080f2c71efc367d40dd/capstone-5.0.9-py3-none-win_amd64.whl', '732cedbbb56d42e723f14d7af6387f1454194a820b4b96b56d1e53f865ef85d0'),
    @('https://files.pythonhosted.org/packages/b2/fb/08b3f4bf05da99aba8ffea52a558758def16e8516bc75ca94ff73587e7d3/construct-2.10.70-py3-none-any.whl', 'c80be81ef595a1a821ec69dc16099550ed22197615f4320b57cc9ce2a672cb30'),
    @('https://files.pythonhosted.org/packages/99/55/db07de81b5c630da5cbf5c7df646580ca26dfaefa593667fc6f2fe016d2e/tabulate-0.10.0-py3-none-any.whl', 'f0b0622e567335c8fabaaa659f1b33bcb6ddfe2e496071b743aa113f8774f2d3'),
    @('https://files.pythonhosted.org/packages/a7/03/921a3d3c75785aca9ebfbfcabfbc3a1be12e2ab5265deb026d55a5a3f83e/tqdm-4.70.1-py3-none-any.whl', 'c293e525e6fef9c20e8728fd4612df02a0aa31bb5fe91ecd93e123b1b7bffa73'),
    @('https://files.pythonhosted.org/packages/d1/d6/3965ed04c63042e047cb6a3e6ed1a63a35087b6a609aa3a15ed8ac56c221/colorama-0.4.6-py2.py3-none-any.whl', '4f1d9991f5acc0ca119f9d443620b77f9d6b33703e51011c16baf57afb285fc6')
)
$Sdl2Url         = 'https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10-win32-x64.zip'
$Sdl2Sha256      = '6cf9706eefd0a4a06dc764007934d428afaf029fabdd408a9e646048c91e18fb'
$FwListUrl       = 'http://fus01.ps3.update.playstation.net/update/ps3/list/us/ps3-updatelist.txt'

# The build tools, private to this folder as in WondersBeyond / PokePark 2: each one is
# downloaded once into toolchain\<Folder>, checked by SHA-256 and marked with a .ready
# file holding that hash. Nothing is installed on Windows, nothing asks for admin rights,
# and deleting toolchain\ removes them. LLVM-MinGW is clang with the MinGW-w64 headers and
# libraries (Direct3D 12 included), so Visual Studio is not needed. Path: what goes on PATH.
$Toolchain = @(
    @{ Name = '7-Zip 26.06 (unpacker)'; Folder = '7zr'; Exe = '7zr.exe'; Kind = 'single'; Path = '7zr'; MB = 1
       Url = 'https://github.com/ip7z/7zip/releases/download/26.06/7zr.exe'
       Sha256 = 'e80db2dad715a6c5adabe292d31ed54e11f4e9b99ca349827b50573b175891bc' },
    @{ Name = '7-Zip 26.06'; Folder = '7zip'; Exe = '7z.exe'; Kind = '7z'; Path = '7zip'; MB = 2
       Url = 'https://github.com/ip7z/7zip/releases/download/26.06/7z2606-x64.exe'
       Sha256 = '9b697f65ecc2d9b0152f5ee96d72dde522a7827690349d9307935dacf40f42ec' },
    @{ Name = 'Git 2.56.1 (MinGit)'; Folder = 'git'; Exe = 'git.exe'; Kind = 'zip'; Path = 'git\cmd'; MB = 40
       Url = 'https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.1/MinGit-2.56.1-64-bit.zip'
       Sha256 = '4a92850b6e917da4fd010669b614b55dccf5b0ec333a534cc4be4700dfefdafd' },
    @{ Name = 'CMake 4.4.3'; Folder = 'cmake'; Exe = 'cmake.exe'; Kind = 'zip'; Path = 'cmake\cmake-4.4.3-windows-x86_64\bin'; MB = 50
       Url = 'https://github.com/Kitware/CMake/releases/download/v4.4.3/cmake-4.4.3-windows-x86_64.zip'
       Sha256 = '4d52ebab7193a698651639ed80d8d04fd903358843572cf44c7fd234cb7c26ab' },
    @{ Name = 'Ninja 1.13.2'; Folder = 'ninja'; Exe = 'ninja.exe'; Kind = 'zip'; Path = 'ninja'; MB = 1
       Url = 'https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip'
       Sha256 = '07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65' },
    @{ Name = 'LLVM-MinGW 20261117 (clang 23)'; Folder = 'llvm-mingw'; Exe = 'clang.exe'; Kind = 'zip'; Path = 'llvm-mingw\llvm-mingw-20261117-ucrt-x86_64\bin'; MB = 190
       Url = 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261117/llvm-mingw-20261117-ucrt-x86_64.zip'
       Sha256 = '4d002e330a0f703625aa5ccbc37e96f8f824413e163bfc7336774aabd2c3a412' }
)
$ToolDir  = "$Root\toolchain"
$SevenZip = "$ToolDir\7zip\7z.exe"
$Py      = "$Root\ext\python\python.exe"
$Tools    = "$Root\ext\ps3recomp\tools"
$Usrdir   = "$Root\game\PS3_GAME\USRDIR"
$Elf      = "$Usrdir\EBOOT.elf"
$Rpcs3    = "$Root\ext\rpcs3\rpcs3.exe"
$Libsre   = "$Root\ext\rpcs3\dev_flash\sys\external\libsre.prx"

function Step($text) { Write-Host "`n== $text" -ForegroundColor Cyan }
function Skip($text) { Write-Host "   already done: $text" -ForegroundColor DarkGray }
function Fail($text) { Write-Host "ERROR: $text" -ForegroundColor Red; exit 1 }

# Windows did not start a program: what it says, and what to do about it.
function Get-RefusedText([string] $Exe, [Exception] $Why) {
    while ($Why.InnerException) { $Why = $Why.InnerException }
    "Windows did not let $(Split-Path $Exe -Leaf) start ($($Why.Message.Trim())). An antivirus or Smart App Control (Windows Security, App & browser control) may be blocking it: allow this folder there, and start again"
}

# Run a native program; stop on a non-zero exit code.
function Invoke-Native {
    param([string] $Exe, [string[]] $Arguments)
    try { & $Exe @Arguments } catch { Fail (Get-RefusedText $Exe $_.Exception) }
    if ($LASTEXITCODE -ne 0) { Fail "$(Split-Path $Exe -Leaf) $($Arguments -join ' ') exited with $LASTEXITCODE" }
}
function Invoke-Py { param([string[]] $Arguments) Invoke-Native $Py $Arguments }

# RPCS3 keeps its log open for writing: read it with shared access.
function Test-LogLine {
    param([string] $Log, [string] $Line)
    try {
        $fs = [IO.File]::Open($Log, 'Open', 'Read', 'ReadWrite, Delete')
        try { return (New-Object IO.StreamReader($fs)).ReadToEnd().Contains($Line) } finally { $fs.Dispose() }
    } catch { return $false }
}

# --installfw with a path always asks "Install firmware: <path>?" (no setting
# turns it off, and the headless mode refuses to install): the box showed up on
# the player's screen and the setup waited for an answer. Press its Yes button
# through UI Automation, which needs neither the focus nor the mouse.
$script:FwConfirmed = $false
function Confirm-Rpcs3Firmware([int] $ProcessId) {
    if ($script:FwConfirmed) { return }   # once: the box is still found while it closes
    try {
        Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
        $A = [Windows.Automation.AutomationElement]
        $cond = New-Object Windows.Automation.AndCondition (
            (New-Object Windows.Automation.PropertyCondition ($A::ProcessIdProperty, $ProcessId)),
            (New-Object Windows.Automation.PropertyCondition ($A::NameProperty, 'RPCS3 Firmware Installer')))
        $dlg = $A::RootElement.FindFirst([Windows.Automation.TreeScope]::Children, $cond)
        if (-not $dlg) { return }
        $buttons = $dlg.FindAll([Windows.Automation.TreeScope]::Descendants,
            (New-Object Windows.Automation.PropertyCondition ($A::ControlTypeProperty, [Windows.Automation.ControlType]::Button)))
        foreach ($b in $buttons) {
            if ($b.Current.Name -match '^&?Yes$') {
                $b.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
                $script:FwConfirmed = $true
                Write-Host '   confirmed the firmware install'
                return
            }
        }
    } catch { }
}

# RPCS3 says in a box, hidden too, why it cannot install the firmware: its text, or ''.
function Get-Rpcs3FirmwareError([int] $ProcessId) {
    try {
        $A = [Windows.Automation.AutomationElement]
        $box = $A::RootElement.FindFirst([Windows.Automation.TreeScope]::Children, (New-Object Windows.Automation.AndCondition (
            (New-Object Windows.Automation.PropertyCondition ($A::ProcessIdProperty, $ProcessId)),
            (New-Object Windows.Automation.PropertyCondition ($A::NameProperty, 'Firmware Installation Failed')))))
        if (-not $box) { return '' }
        $text = $box.FindFirst([Windows.Automation.TreeScope]::Descendants,
            (New-Object Windows.Automation.PropertyCondition ($A::ControlTypeProperty, [Windows.Automation.ControlType]::Text)))
        if ($text) { return $text.Current.Name } else { return 'Firmware installation failed' }
    } catch { return '' }
}

# RPCS3 is a GUI program: run it hidden and wait for it. --decrypt exits on its
# own; --installfw stays open afterwards (it boots the firmware to precompile
# it), so with -DoneLine we watch its log for that line and close it ourselves.
function Invoke-Rpcs3 {
    param([string] $Switch, [string] $Path, [string] $DoneLine = '')
    # Only our own hidden copy: a player's RPCS3 elsewhere is left alone.
    Get-Process rpcs3 -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $Rpcs3 } | Stop-Process -Force
    # A fresh RPCS3 shows its Welcome dialog before doing anything: hidden, nobody
    # can close it and --installfw waited forever. Turn it off (and the PUP
    # "Success" box) in its GUI settings (rpcs3qt/gui_settings.h) first.
    $gui = "$Root\ext\rpcs3\GuiConfigs\CurrentSettings.ini"
    if (-not (Test-Path $gui) -or -not (Select-String -Path $gui -Pattern '^infoBoxEnabledWelcome=false' -Quiet)) {
        New-Item -ItemType Directory -Force (Split-Path $gui) | Out-Null
        $ini = if (Test-Path $gui) { (Get-Content $gui -Raw) -replace '(?m)^infoBox(EnabledWelcome|EnabledInstallPUP)=.*\r?\n', '' } else { '' }
        $keys = "infoBoxEnabledWelcome=false`r`ninfoBoxEnabledInstallPUP=false`r`n"
        if ($ini -match '(?m)^\[main_window\]\r?\n') { $ini = $ini -replace '(?m)^\[main_window\]\r?\n', "[main_window]`r`n$keys" }
        else { $ini += "`r`n[main_window]`r`n$keys" }
        Set-Content $gui $ini -Encoding ASCII -NoNewline
    }
    $log = "$Root\ext\rpcs3\log\RPCS3.log"
    Remove-Item $log -ErrorAction SilentlyContinue
    # On its very first run RPCS3 writes no log when this folder is missing: with an
    # EBOOT.elf from an earlier setup, that run is --installfw and the wait never ended.
    New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
    try { $p = Start-Process -FilePath $Rpcs3 -ArgumentList $Switch, "`"$Path`"" -PassThru -WindowStyle Hidden }
    catch { Fail (Get-RefusedText $Rpcs3 $_.Exception) }
    $deadline = (Get-Date).AddMinutes(15)
    while (-not $p.HasExited) {
        if ($Switch -eq '--installfw') {
            Confirm-Rpcs3Firmware $p.Id
            $why = Get-Rpcs3FirmwareError $p.Id
            if ($why) {
                Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
                Remove-Item $Path   # damaged: the next run downloads it again
                Fail "RPCS3 could not install the PS3 firmware ($why). Its file was removed: start again to download a new one"
            }
        }
        if ($DoneLine -and (Test-LogLine $log $DoneLine)) {
            Start-Sleep -Seconds 2
            Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
            return
        }
        if ((Get-Date) -gt $deadline) { Stop-Process -Id $p.Id -Force; Fail "rpcs3 $Switch timed out (log: ext\rpcs3\log\RPCS3.log)" }
        Start-Sleep -Seconds 2
    }
    # Seen in testing: RPCS3 aborts at startup (0xC0000409) when it lives under a
    # very long path; the same build works from a short one.
    if ($p.ExitCode -ne 0) {
        Fail ("rpcs3 $Switch failed (exit code $($p.ExitCode), log: ext\rpcs3\log\RPCS3.log). " +
              'If the repository sits in a deep folder, move it to a short path such as C:\DivaF2ndRecomp, delete ext\rpcs3 and rerun.')
    }
}

# curl.exe ships with Windows 10 and 11: resumes and retries, and is much faster than
# Invoke-WebRequest. When it cannot, Windows' own downloader (BITS): it goes through the
# proxy set in Windows, which curl does not know.
function Invoke-Curl {
    param([string] $Url, [string] $Part, [string] $Name)
    $code = 0
    foreach ($pause in 0, 10, 30) {
        if ($pause) { Write-Host "   the download stopped (curl exit code $code), trying again in $pause s"; Start-Sleep -Seconds $pause }
        try {
            & "$env:SystemRoot\System32\curl.exe" -fsSL --connect-timeout 30 --speed-limit 1000 --speed-time 60 --retry 3 --retry-all-errors -C - -o $Part $Url
            $code = $LASTEXITCODE
        } catch { $code = -1 }
        if ($code -eq 0) { return }
        if ($code -in 22, 33, 36) { Remove-Item $Part -ErrorAction SilentlyContinue }   # refused, or cannot go on from there
        if ($code -in -1, 5, 35, 51, 58, 60, 77, 91) { break }                         # the same each time: a proxy, a certificate
    }
    Remove-Item $Part -ErrorAction SilentlyContinue
    Write-Host "   curl cannot (exit code $code): trying Windows' own downloader"
    try { Start-BitsTransfer -Source $Url -Destination $Part -ErrorAction Stop }
    catch {
        Remove-Item $Part -ErrorAction SilentlyContinue
        $hint = if ($code -in 35, 51, 60, 77, 91) { "check the date of this PC, and an antivirus that inspects connections" } else { 'check the internet connection' }
        Fail "downloading $Name failed (curl exit code $code; $($_.Exception.Message.Trim())): $hint, and start again"
    }
}

function Get-Download {
    param([string] $Url, [string] $Out, [string] $Sha256 = '')
    if (-not (Test-Path $Out)) {
        Write-Host "   downloading $Url"
        Invoke-Curl $Url "$Out.part" (Split-Path $Out -Leaf)
        Move-Item "$Out.part" $Out
    }
    if ($Sha256) {
        $got = (Get-FileHash $Out -Algorithm SHA256).Hash
        if ($got -ine $Sha256) { Remove-Item $Out; Fail "$(Split-Path $Out -Leaf): SHA-256 mismatch ($got), download it again" }
    }
}

# The first bytes of a file, without reading the whole of it (EBOOT.BIN is tens of MB).
function Get-Magic {
    param([string] $Path)
    $fs = [IO.File]::OpenRead($Path)
    try { $b = New-Object byte[] 3; [void]$fs.Read($b, 0, 3); return [Text.Encoding]::ASCII.GetString($b) } finally { $fs.Dispose() }
}

# Started from inside the zip, or unpacked in a temporary folder: RPCS3 refuses to run
# there, in an error box that nobody sees (it is hidden), and Windows empties it anyway.
foreach ($t in [IO.Path]::GetTempPath(), "$env:LOCALAPPDATA\Temp") {
    if ("$Root\".StartsWith($t.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
        Fail 'this is a temporary folder: unpack the whole zip somewhere else, such as C:\DivaF2ndRecomp, and start again from there'
    }
}

# Where it goes. What is there already needs no room.
if ($Root.StartsWith('\\')) { Fail 'the folder of the program is on the network: unpack the zip on a disk of this PC, such as C:\DivaF2ndRecomp, and start again' }
if ($Root.Length -gt 100) { Fail "the folder of the program has too long a path ($($Root.Length) letters, 100 at most): move it to one such as C:\DivaF2ndRecomp, and start again" }
$drive = New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($Root))
if ($Iso -and -not (Test-Path "$Usrdir\EBOOT.BIN") -and (Test-Path -LiteralPath $Iso -PathType Leaf)) {
    # A dump cut short: the disc says its own size, in sectors of 2048 bytes.
    $fs = [IO.File]::OpenRead($Iso)
    try { $b = New-Object byte[] 88; $fs.Position = 32768; [void]$fs.Read($b, 0, 88); $has = $fs.Length } finally { $fs.Dispose() }
    $full = [long][BitConverter]::ToUInt32($b, 80) * 2048
    if ([Text.Encoding]::ASCII.GetString($b, 1, 5) -eq 'CD001' -and $has -lt $full) {
        Fail ('ISO not complete ({0:N1} GB of {1:N1} GB): copy it, or dump the disc, again' -f ($has / 1GB), ($full / 1GB))
    }
}
if ($drive.DriveFormat -like 'FAT*') { Fail "the disk $($drive.Name) is in FAT32, which cannot hold files as large as the game's: unpack the zip on another disk, and start again" }
$need = 0
if (-not (Test-Path "$Usrdir\EBOOT.BIN") -or (Test-Path "$Root\game.incomplete")) { $need += 9 + $(if ($Key) { 5 }) }   # the disc, and what the game installs from it at its first start
if (-not (Test-Path $Rpcs3)) { $need += 2 }
if (-not (Test-Path "$ToolDir\path.txt")) { $need += 2 }
if (-not (Test-Path "$Root\port\build\MyGameRecomp.exe")) { $need += 2 }
$free = [math]::Floor($drive.AvailableFreeSpace / 1GB)
if ($free -lt $need) { Fail "not enough room on $($drive.Name): $need GB are needed, $free GB are free. Make room, or move this folder to another disk, and start again" }

# ---------------------------------------------------------------------------
Step '1/10 Build tools (private copy in toolchain\)'
$downloads = "$Root\downloads"
Add-Type -AssemblyName System.IO.Compression.FileSystem
foreach ($t in $Toolchain) {
    $folder = "$ToolDir\$($t.Folder)"
    if ((Test-Path "$folder\.ready") -and (Get-Content "$folder\.ready" -Raw).Trim() -eq $t.Sha256 -and (Test-Path "$ToolDir\$($t.Path)\$($t.Exe)")) { Skip $t.Name; continue }
    New-Item -ItemType Directory -Force $downloads | Out-Null
    $file = "$downloads\$(Split-Path $t.Url -Leaf)"
    if (-not ((Test-Path $file) -and (Get-FileHash $file -Algorithm SHA256).Hash -ieq $t.Sha256)) {
        Write-Host "   downloading $($t.Name) ($($t.MB) MB)"
        Invoke-Curl $t.Url "$file.part" $t.Name
        if ((Get-FileHash "$file.part" -Algorithm SHA256).Hash -ine $t.Sha256) { Remove-Item "$file.part"; Fail "$($t.Name): SHA-256 mismatch, rerun to download it again" }
        Move-Item -Force "$file.part" $file
    }
    if (Test-Path $folder) { Remove-Item -Recurse -Force $folder }
    New-Item -ItemType Directory -Force $folder | Out-Null
    switch ($t.Kind) {
        'single' { Copy-Item $file $folder }
        'zip'    { [IO.Compression.ZipFile]::ExtractToDirectory($file, $folder) }
        # The 7-Zip installer is itself a 7z archive: the console 7zr.exe unpacks it, nothing runs.
        '7z'     { Invoke-Native "$ToolDir\7zr\7zr.exe" @('x', $file, "-o$folder", '-y') | Out-Null }
    }
    Set-Content "$folder\.ready" $t.Sha256 -Encoding ASCII
    Remove-Item $file
    Write-Host "   $($t.Name) ready"
}
if (Test-Path $downloads) { Remove-Item -Recurse -Force $downloads -ErrorAction SilentlyContinue }
# build.cmd reads the same PATH from here, so the versions live in this table only.
$toolPath = ($Toolchain | ForEach-Object { "$ToolDir\$($_.Path)" }) -join ';'
[IO.File]::WriteAllText("$ToolDir\path.txt", $toolPath + "`r`n")   # UTF-8 without a mark, as build.cmd reads it
$env:Path = "$toolPath;$env:Path"
# They start: an antivirus can take one away, or stop it, long after the download.
foreach ($t in $Toolchain) {
    $exe = "$ToolDir\$($t.Path)\$($t.Exe)"
    if (-not (Test-Path $exe)) { Fail "$($t.Exe) is gone from $ToolDir\$($t.Path): an antivirus may have removed it. Allow this folder there, and start again" }
    try { & $exe $(if ($t.Exe -like '7z*') { 'i' } else { '--version' }) | Out-Null } catch { Fail (Get-RefusedText $exe $_.Exception) }
}

# ---------------------------------------------------------------------------
Step '2/10 ps3recomp (pinned commit + the port''s runtime patches)'
$sdk = "$Root\ext\ps3recomp"
$patch = "$Root\patches-ps3recomp.diff"
# A download cut short leaves a .git without a commit in it.
if ((Test-Path "$sdk\.git") -and -not (Get-ChildItem "$sdk\.git\packed-refs", "$sdk\.git\refs\heads" -Recurse -File -ErrorAction SilentlyContinue)) { Remove-Item -Recurse -Force $sdk }
Remove-Item "$sdk\.git\index.lock" -ErrorAction SilentlyContinue      # left by a git stopped half-way
if (-not (Test-Path "$sdk\.git")) {
    foreach ($tls in 'openssl', 'schannel', 'schannel') {      # git's own certificates, then those of Windows
        & git -c "http.sslBackend=$tls" clone $Ps3recompUrl $sdk
        if ($LASTEXITCODE -eq 0) { break }
        Write-Host '   the download stopped, trying again in 10 s'
        Start-Sleep -Seconds 10
    }
    if (-not (Test-Path "$sdk\.git")) { Fail "downloading ps3recomp failed: check the internet connection (GitHub), and start again" }
}
cmd /c "git -C `"$sdk`" apply --reverse --check --ignore-whitespace `"$patch`" >nul 2>nul"
$patched = $LASTEXITCODE -eq 0
if ($patched -and (& git -C $sdk rev-parse HEAD).Trim() -eq $Ps3recompCommit) {
    Skip 'patch applied'
} else {
    # An update: the earlier release's patch is in the way. Put aside, not deleted.
    if (& git -C $sdk status --porcelain) {
        Invoke-Native git @('-C', $sdk, '-c', 'user.name=setup', '-c', 'user.email=setup@localhost', 'stash', 'push', '-q', '-u', '-m', 'before an update of the port')
        Write-Host '   earlier changes put aside (git stash)'
    }
    if ((& git -C $sdk rev-parse HEAD).Trim() -ne $Ps3recompCommit) {
        Invoke-Native git @('-C', $sdk, 'fetch', 'origin')
        Invoke-Native git @('-C', $sdk, 'checkout', '-q', $Ps3recompCommit)
    }
    Invoke-Native git @('-C', $sdk, 'apply', '--ignore-whitespace', $patch)
    Write-Host '   patch applied'
}

# ---------------------------------------------------------------------------
Step '3/10 Python (private copy in ext\python)'
$pyDir = "$Root\ext\python"
$pyDone = "$pyDir\ready.txt"
if (-not (Test-Path $pyDone) -or (Get-Content $pyDone -Raw).Trim() -ne $PyEmbedSha256) {
    if (Test-Path $pyDir) { Remove-Item -Recurse -Force $pyDir }
    New-Item -ItemType Directory -Force "$Root\ext\dl" | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = "$Root\ext\dl\python-embed.zip"
    Get-Download $PyEmbedUrl $zip $PyEmbedSha256
    [IO.Compression.ZipFile]::ExtractToDirectory($zip, $pyDir)
    # A wheel is a zip: unpacking it into site-packages is installing it.
    foreach ($w in $Wheels) {
        $whl = "$Root\ext\dl\$(Split-Path $w[0] -Leaf)"
        Get-Download $w[0] $whl $w[1]
        [IO.Compression.ZipFile]::ExtractToDirectory($whl, "$pyDir\Lib\site-packages")
    }
    Set-Content $pyDone $PyEmbedSha256 -Encoding ASCII
    Remove-Item -Recurse -Force "$Root\ext\dl"
} else { Skip 'ext\python' }
# The embeddable build only sees what its ._pth lists, NOT the running script's
# own folder: ps3recomp's tools import their neighbours (build_spu_workloads.py
# -> spu_program_pipeline), so both tool folders are listed. Paths are relative
# to the ._pth. Written every run, so an older ext\python gets it too.
Set-Content "$pyDir\python312._pth" "python312.zip`r`n.`r`nLib\site-packages`r`n..\ps3recomp\tools`r`n..\..\tools`r`nimport site" -Encoding ASCII
Invoke-Py @('-c', 'import Crypto.Cipher.AES, capstone, construct, tabulate, tqdm, spu_program_pipeline')

# ---------------------------------------------------------------------------
Step '4/10 Game files (game\)'
# Marks a copy in progress, so one that was cut short is done again.
$copying = "$Root\game.incomplete"
if ((Test-Path $copying) -and (Test-Path "$Root\game")) { Remove-Item -Recurse -Force "$Root\game" }
# An encrypted copy left by an earlier run without its key: extract it again.
if ($Key -and $Iso -and (Test-Path "$Usrdir\EBOOT.BIN") -and (Get-Magic "$Usrdir\EBOOT.BIN") -ne 'SCE') {
    Remove-Item -Recurse -Force "$Root\game"
}
if (-not (Test-Path "$Usrdir\EBOOT.BIN")) {
    if (-not $Iso) { Fail 'game\ is empty: pass -Iso <your BLUS-31431 dump>' }
    # -LiteralPath: dump folders are often named like "BLUS31431-[Project DIVA F 2nd]",
    # and PowerShell reads [ ] in a plain path as a wildcard.
    if (-not (Test-Path -LiteralPath $Iso)) { Fail "ISO not found: $Iso" }
    New-Item -ItemType File -Force $copying | Out-Null
    if (Test-Path -LiteralPath $Iso -PathType Container) {
        # An extracted disc: the folder holding PS3_GAME, or PS3_GAME itself.
        $src = [IO.Path]::GetFullPath($Iso).TrimEnd('\')
        if (-not (Test-Path -LiteralPath "$src\PS3_GAME") -and [IO.Path]::GetFileName($src) -eq 'PS3_GAME') { $src = [IO.Path]::GetDirectoryName($src) }
        if (-not (Test-Path -LiteralPath "$src\PS3_GAME\USRDIR\EBOOT.BIN")) { Remove-Item $copying; Fail 'no PS3_GAME\USRDIR\EBOOT.BIN in that folder' }
        robocopy $src "$Root\game" /E /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { Fail "copying $src failed (robocopy exit code $LASTEXITCODE)" }
    } else {
        # An encrypted dump (Redump) is decrypted with its disc key first. Only
        # EBOOT.BIN is extracted to find out, not the whole 5 GB disc twice.
        $src = $Iso
        $dec = "$Root\game.dec.iso"
        if ($Key) {
            if (-not (Test-Path -LiteralPath $Key -PathType Leaf)) { Remove-Item $copying; Fail "disc key not found: $Key" }
            $probe = "$Root\game.probe"
            if (Test-Path $probe) { Remove-Item -Recurse -Force $probe }
            & $SevenZip x $Iso "-o$probe" 'PS3_GAME\USRDIR\EBOOT.BIN' -y | Out-Null
            $probeEboot = "$probe\PS3_GAME\USRDIR\EBOOT.BIN"
            $encrypted = (Test-Path $probeEboot) -and (Get-Magic $probeEboot) -ne 'SCE'
            Remove-Item -Recurse -Force $probe -ErrorAction SilentlyContinue
            if ($encrypted) {
                Write-Host '   the ISO is encrypted: decrypting it with its disc key'
                try {
                    & "$PSScriptRoot\Decrypt-PS3Iso.ps1" -Iso $Iso -Key $Key -Out $dec | ForEach-Object { Write-Host "   $_" }
                } catch { Remove-Item $dec -ErrorAction SilentlyContinue; Fail "decrypting the ISO failed: $($_.Exception.Message)" }
                $src = $dec
            }
        }
        # 7-Zip reports a harmless "Headers Error" on PS3 discs (exit code 2);
        # a real failure shows as a missing EBOOT.BIN just below.
        & $SevenZip x $src "-o$Root\game" -y | Out-Null
        if ($src -eq $dec) { Remove-Item $dec }
    }
    Remove-Item $copying
    if (-not (Test-Path "$Usrdir\EBOOT.BIN")) { Fail 'no PS3_GAME\USRDIR\EBOOT.BIN in the ISO' }
    $sfo = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$Root\game\PS3_GAME\PARAM.SFO"))
    if ($sfo -notmatch 'BLUS31431') { Write-Host '   warning: this is not BLUS-31431; the port only supports that release' -ForegroundColor Yellow }
} else { Skip 'game\' }
$magic = Get-Magic "$Usrdir\EBOOT.BIN"
if ($magic -ne 'SCE') {
    if ($Key) { Remove-Item -Recurse -Force "$Root\game"; Fail 'EBOOT.BIN is still disc-encrypted: the disc key does not match this ISO' }
    Fail 'EBOOT.BIN is still disc-encrypted: rerun with -Key <the disc''s .dkey>'
}

# ---------------------------------------------------------------------------
Step '5/10 RPCS3 (used as a tool only: decrypts EBOOT.BIN and libsre)'
if (-not (Test-Path $Rpcs3)) {
    $archive = "$Root\ext\rpcs3.7z"
    New-Item -ItemType Directory -Force "$Root\ext" | Out-Null
    Get-Download $Rpcs3Url $archive
    $got = (Get-FileHash $archive -Algorithm SHA256).Hash
    if ($got -ine $Rpcs3Sha256) { Remove-Item $archive; Fail "rpcs3.7z SHA-256 mismatch ($got)" }
    Invoke-Native $SevenZip @('x', $archive, "-o$Root\ext\rpcs3", '-y')
} else { Skip 'ext\rpcs3' }

# ---------------------------------------------------------------------------
Step '6/10 Decrypt EBOOT.BIN'
if (-not (Test-Path $Elf)) {
    Invoke-Rpcs3 '--decrypt' "$Usrdir\EBOOT.BIN"
    if (-not (Test-Path $Elf)) { Fail 'rpcs3 --decrypt wrote no EBOOT.elf' }
} else { Skip 'EBOOT.elf' }

# ---------------------------------------------------------------------------
Step '7/10 Firmware libsre (from Sony''s official PS3 system update)'
if (-not (Test-Path $Libsre)) {
    $sprx = "$Root\ext\rpcs3\dev_flash\sys\external\libsre.sprx"
    if (-not (Test-Path $sprx)) {
        $pup = "$Root\ext\PS3UPDAT.PUP"
        if (-not (Test-Path $pup)) {
            $listFile = "$Root\ext\ps3-updatelist.txt"
            Invoke-Curl $FwListUrl $listFile "Sony's list of system updates"
            $list = Get-Content $listFile -Raw
            Remove-Item $listFile
            if ($list -notmatch 'CDN=(http[^;]+/PS3UPDAT\.PUP)') { Fail "no PS3UPDAT.PUP link in $FwListUrl" }
            Get-Download $Matches[1] $pup
        }
        Invoke-Rpcs3 '--installfw' $pup 'Successfully installed PS3 firmware'
        if (-not (Test-Path $sprx)) { Fail 'rpcs3 --installfw did not install libsre.sprx' }
    }
    Invoke-Rpcs3 '--decrypt' $sprx
    if (-not (Test-Path $Libsre)) { Fail 'rpcs3 --decrypt wrote no libsre.prx' }
} else { Skip 'libsre.prx' }

# ---------------------------------------------------------------------------
Step '8/10 Lift the game''s PPU code (port\recompiled, ~200 MB of C++)'
$recomp = "$Root\port\recompiled"
# .chunk-lines marks a lift made with the 50k-line chunks: a lift from an older
# release (600k-line, ~40 MB files) is redone, or build.cmd's parallel jobs,
# sized for the small chunks, would run out of memory on it.
$chunkMark = "$recomp\.chunk-lines"
$chunkOk = (Test-Path $chunkMark) -and (Get-Content $chunkMark -Raw).Trim() -eq '50000'
if ($Force -or -not $chunkOk -or -not (Test-Path "$recomp\ppu_recomp.h") -or (Test-Path "$recomp.incomplete")) {
    New-Item -ItemType File -Force "$recomp.incomplete" | Out-Null
    New-Item -ItemType Directory -Force "$Root\analysis" | Out-Null
    Invoke-Py @("$Tools\ppu_loader.py", $Elf, '-o', "$Root\analysis")
    Invoke-Py @("$Tools\find_functions.py", $Elf, '--seed-json', "$Root\analysis\EBOOT.functions.json",
                '--output', "$Root\analysis\functions.json")
    if (Test-Path $recomp) { Remove-Item -Recurse -Force $recomp }
    Invoke-Py @("$Tools\ppu_lifter.py", $Elf, '--functions', "$Root\analysis\functions.json",
                '--hle-stubs', "$Root\analysis\EBOOT.imports.json", '--output', $recomp,
                # 50k-line chunks (about 3 MB, as in Age of Calamity) instead of the
                # lifter's 600k: small files spread over every core and each compile
                # job stays small, so the build is fast and 8 GB machines can build.
                '--chunk-lines', '50000')
    Set-Content $chunkMark '50000' -Encoding ASCII
    Remove-Item "$recomp.incomplete"
} else { Skip 'port\recompiled' }
# Idempotent: renames the functions port\game_hooks.cpp overrides.
Invoke-Py @("$Root\tools\patch_lift.py")

# ---------------------------------------------------------------------------
Step '9/10 Lift the game''s SPU programs (port\spu)'
$spu = "$Root\port\spu"
if ($Force -or -not (Test-Path "$spu\spu_workloads.c") -or (Test-Path "$spu.incomplete")) {
    New-Item -ItemType File -Force "$spu.incomplete" | Out-Null
    if (Test-Path $spu) { Remove-Item -Recurse -Force $spu }
    # Both images keep data words in their text range; the port's ps3recomp
    # patch lets the lift tolerate them behind this switch.
    $env:SPU_ALLOW_DATA_WORDS = '1'
    Invoke-Py @("$Tools\build_spu_workloads.py", '--input', $Elf, '--lifted', $spu,
                '--out', "$spu\spu_workloads.c", '--constructor')
    Remove-Item Env:SPU_ALLOW_DATA_WORDS
    Remove-Item "$spu.incomplete"
} else { Skip 'port\spu' }

# ---------------------------------------------------------------------------
Step '10/10 Lift libsre (port\prx_libsre) and FFmpeg'
$sre = "$Root\port\prx_libsre"
if ($Force -or -not (Test-Path "$sre\libsre_image.c") -or (Test-Path "$sre.incomplete")) {
    New-Item -ItemType File -Force "$sre.incomplete" | Out-Null
    if (Test-Path $sre) { Remove-Item -Recurse -Force $sre }
    Invoke-Py @("$Root\tools\gen_libsre.py", $Libsre)
    Remove-Item "$sre.incomplete"
} else { Skip 'port\prx_libsre' }

if ($NoFfmpeg) {
    Write-Host '   FFmpeg skipped (-NoFfmpeg): movies will stay black'
} elseif (-not (Test-Path "$Root\ext\ffmpeg\include\libavcodec")) {
    $zip = "$Root\ext\ffmpeg.zip"
    Get-Download $FfmpegUrl $zip $FfmpegSha256
    $tmp = "$Root\ext\ffmpeg.tmp"
    if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
    Invoke-Native $SevenZip @('x', $zip, "-o$tmp", '-y')
    $inner = Get-ChildItem $tmp -Directory | Select-Object -First 1
    if (Test-Path "$Root\ext\ffmpeg") { Remove-Item -Recurse -Force "$Root\ext\ffmpeg" }
    Move-Item $inner.FullName "$Root\ext\ffmpeg"
    Remove-Item -Recurse -Force $tmp
    Remove-Item $zip
} else { Skip 'ext\ffmpeg' }

# SDL2: PlayStation (DualShock 4, DualSense) and other non-XInput pads.
if (-not (Test-Path "$Root\ext\sdl2\SDL2.dll")) {
    $zip = "$Root\ext\sdl2.zip"
    Get-Download $Sdl2Url $zip
    $got = (Get-FileHash $zip -Algorithm SHA256).Hash
    if ($got -ine $Sdl2Sha256) { Remove-Item $zip; Fail "SDL2 zip SHA-256 mismatch ($got)" }
    Expand-Archive $zip -DestinationPath "$Root\ext\sdl2" -Force
    Remove-Item $zip
} else { Skip 'ext\sdl2' }

# The game's shaders, as the GPU is given them (shaders\): the game compiles them all
# into its shader cache once (tools\Prepare.ps1 at setup, else on its first start),
# so no song freezes the first time it meets one.
if ($Force -or -not (Test-Path "$Root\shaders\vp_*.bin")) {
    if (Test-Path "$Root\shaders") { Remove-Item -Recurse -Force "$Root\shaders" }
    Invoke-Py @("$Root\tools\extract_shaders.py", "$Root\game\PS3_GAME\USRDIR\rom\shader_ps3.farc", "$Root\shaders")
} else { Skip 'shaders' }

Write-Host "`nSetup complete. Next: build.cmd, then run.cmd" -ForegroundColor Green
