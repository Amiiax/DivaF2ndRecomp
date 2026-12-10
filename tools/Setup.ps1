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
#   -InstallTools  install the missing build tools with winget
#   -NoFfmpeg      skip FFmpeg (the game runs, its movies stay black)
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
# Python's UTF-8 mode: the tools open their files without an encoding, so on
# a Japanese, Chinese or Russian Windows they wrote with the system code page
# (cp932...) and the lift died on the first '—' in a comment. Inherited by
# every Python the tools start themselves.
$env:PYTHONUTF8 = '1'
$Root = Split-Path $PSScriptRoot -Parent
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

$SevenZip = 'C:\Program Files\7-Zip\7z.exe'
$Vcvars   = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
$Py       = "$Root\ext\python\python.exe"
$Tools    = "$Root\ext\ps3recomp\tools"
$Usrdir   = "$Root\game\PS3_GAME\USRDIR"
$Elf      = "$Usrdir\EBOOT.elf"
$Rpcs3    = "$Root\ext\rpcs3\rpcs3.exe"
$Libsre   = "$Root\ext\rpcs3\dev_flash\sys\external\libsre.prx"

function Step($text) { Write-Host "`n== $text" -ForegroundColor Cyan }
function Skip($text) { Write-Host "   already done: $text" -ForegroundColor DarkGray }
function Fail($text) { Write-Host "ERROR: $text" -ForegroundColor Red; exit 1 }

# Run a native program; stop on a non-zero exit code.
function Invoke-Native {
    param([string] $Exe, [string[]] $Arguments)
    & $Exe @Arguments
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

# RPCS3 is a GUI program: run it hidden and wait for it. --decrypt exits on its
# own; --installfw stays open afterwards (it boots the firmware to precompile
# it), so with -DoneLine we watch its log for that line and close it ourselves.
function Invoke-Rpcs3 {
    param([string] $Switch, [string] $Path, [string] $DoneLine = '')
    # Only our own hidden copy: a player's RPCS3 elsewhere is left alone.
    Get-Process rpcs3 -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $Rpcs3 } | Stop-Process -Force
    $log = "$Root\ext\rpcs3\log\RPCS3.log"
    Remove-Item $log -ErrorAction SilentlyContinue
    $p = Start-Process -FilePath $Rpcs3 -ArgumentList $Switch, "`"$Path`"" -PassThru -WindowStyle Hidden
    $deadline = (Get-Date).AddMinutes(15)
    while (-not $p.HasExited) {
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

function Get-Download {
    param([string] $Url, [string] $Out, [string] $Sha256 = '')
    if (-not (Test-Path $Out)) {
        Write-Host "   downloading $Url"
        Invoke-WebRequest -UseBasicParsing $Url -OutFile "$Out.part"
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

# ---------------------------------------------------------------------------
Step '1/10 Build tools'
$winget = @(
    @{ Id = 'Git.Git';            Test = { Get-Command git -ErrorAction SilentlyContinue } },
    @{ Id = 'Kitware.CMake';      Test = { (Test-Path 'C:\Program Files\CMake\bin\cmake.exe') -or (Get-Command cmake -ErrorAction SilentlyContinue) } },
    @{ Id = 'Ninja-build.Ninja';  Test = { (Get-Command ninja -ErrorAction SilentlyContinue) -or (Test-Path "$env:LOCALAPPDATA\Microsoft\WinGet\Links\ninja.exe") } },
    @{ Id = 'LLVM.LLVM';          Test = { Test-Path 'C:\Program Files\LLVM\bin\clang-cl.exe' } },
    @{ Id = '7zip.7zip';          Test = { Test-Path $SevenZip } },
    @{ Id = 'Microsoft.VisualStudio.2022.BuildTools'; Test = { Test-Path $Vcvars }
       Override = '--quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.22621 --includeRecommended' }
)
$missing = @($winget | Where-Object { -not (& $_.Test) })
foreach ($t in $missing) {
    if (-not $InstallTools) { Write-Host "   missing: $($t.Id)" -ForegroundColor Yellow; continue }
    Write-Host "   installing $($t.Id)"
    $wargs = @('install', '--id', $t.Id, '-e', '--silent', '--accept-package-agreements', '--accept-source-agreements')
    if ($t.Override) { $wargs += @('--override', $t.Override) }
    & winget @wargs
}
if ($missing.Count -and -not $InstallTools) {
    Fail 'install the tools above (or rerun with -InstallTools), then open a new terminal and rerun'
}
if ($missing.Count) {
    # Pick up PATH changes from the installers.
    $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
    $still = @($winget | Where-Object { -not (& $_.Test) } | ForEach-Object { $_.Id })
    if ($still.Count) { Fail "still missing after winget: $($still -join ', ') (open a new terminal and rerun)" }
}
if (-not $missing.Count) { Skip 'all tools present' }

# ---------------------------------------------------------------------------
Step '2/10 ps3recomp (pinned commit + the port''s runtime patches)'
$sdk = "$Root\ext\ps3recomp"
$patch = "$Root\patches-ps3recomp.diff"
if (-not (Test-Path "$sdk\.git")) {
    Invoke-Native git @('clone', $Ps3recompUrl, $sdk)
}
$head = (& git -C $sdk rev-parse HEAD).Trim()
if ($head -ne $Ps3recompCommit) {
    if (& git -C $sdk status --porcelain) { Fail "ext\ps3recomp has local changes and is not at $Ps3recompCommit; move it away and rerun" }
    Invoke-Native git @('-C', $sdk, 'fetch', 'origin')
    Invoke-Native git @('-C', $sdk, 'checkout', '-q', $Ps3recompCommit)
}
cmd /c "git -C `"$sdk`" apply --reverse --check --ignore-whitespace `"$patch`" >nul 2>nul"
if ($LASTEXITCODE -eq 0) {
    Skip 'patch applied'
} else {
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
    # The embeddable build only sees what its ._pth lists; site-packages is
    # where the wheels go. The tools add their own folder to sys.path.
    Set-Content "$pyDir\python312._pth" "python312.zip`r`n.`r`nLib\site-packages`r`nimport site" -Encoding ASCII
    # A wheel is a zip: unpacking it into site-packages is installing it.
    foreach ($w in $Wheels) {
        $whl = "$Root\ext\dl\$(Split-Path $w[0] -Leaf)"
        Get-Download $w[0] $whl $w[1]
        [IO.Compression.ZipFile]::ExtractToDirectory($whl, "$pyDir\Lib\site-packages")
    }
    Invoke-Py @('-c', 'import Crypto.Cipher.AES, capstone, construct, tabulate, tqdm')
    Set-Content $pyDone $PyEmbedSha256 -Encoding ASCII
    Remove-Item -Recurse -Force "$Root\ext\dl"
} else { Skip 'ext\python' }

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
    if (-not (Test-Path $Iso)) { Fail "ISO not found: $Iso" }
    New-Item -ItemType File -Force $copying | Out-Null
    if (Test-Path $Iso -PathType Container) {
        # An extracted disc: the folder holding PS3_GAME, or PS3_GAME itself.
        $src = (Resolve-Path $Iso).Path
        if (-not (Test-Path "$src\PS3_GAME") -and (Split-Path $src -Leaf) -eq 'PS3_GAME') { $src = Split-Path $src -Parent }
        if (-not (Test-Path "$src\PS3_GAME\USRDIR\EBOOT.BIN")) { Remove-Item $copying; Fail 'no PS3_GAME\USRDIR\EBOOT.BIN in that folder' }
        robocopy $src "$Root\game" /E /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { Fail "copying $src failed (robocopy exit code $LASTEXITCODE)" }
    } else {
        # An encrypted dump (Redump) is decrypted with its disc key first. Only
        # EBOOT.BIN is extracted to find out, not the whole 5 GB disc twice.
        $src = $Iso
        $dec = "$Root\game.dec.iso"
        if ($Key) {
            if (-not (Test-Path $Key -PathType Leaf)) { Remove-Item $copying; Fail "disc key not found: $Key" }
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
            $list = (Invoke-WebRequest -UseBasicParsing $FwListUrl).Content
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
if ($Force -or -not (Test-Path "$recomp\ppu_recomp.h") -or (Test-Path "$recomp.incomplete")) {
    New-Item -ItemType File -Force "$recomp.incomplete" | Out-Null
    New-Item -ItemType Directory -Force "$Root\analysis" | Out-Null
    Invoke-Py @("$Tools\ppu_loader.py", $Elf, '-o', "$Root\analysis")
    Invoke-Py @("$Tools\find_functions.py", $Elf, '--seed-json', "$Root\analysis\EBOOT.functions.json",
                '--output', "$Root\analysis\functions.json")
    if (Test-Path $recomp) { Remove-Item -Recurse -Force $recomp }
    Invoke-Py @("$Tools\ppu_lifter.py", $Elf, '--functions', "$Root\analysis\functions.json",
                '--hle-stubs', "$Root\analysis\EBOOT.imports.json", '--output', $recomp,
                # 150k-line chunks instead of the lifter's 600k: each compile job
                # peaks at about a quarter of the memory, so 8 GB machines can build.
                '--chunk-lines', '150000')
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

Write-Host "`nSetup complete. Next: build.cmd, then run.cmd" -ForegroundColor Green
