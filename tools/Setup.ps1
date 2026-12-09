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
$Root = Split-Path $PSScriptRoot -Parent
Set-Location $Root

# Pinned versions (the ones the port was developed and tested with).
$Ps3recompUrl    = 'https://github.com/sp00nznet/ps3recomp'
$Ps3recompCommit = 'e85647a33ce5f9391788f0e3f52ab395a7fe6a89'
$Rpcs3Url        = 'https://github.com/RPCS3/rpcs3-binaries-win/releases/download/build-26c0f450b42c28a9fe745fdfe8ff4246543a36c5/rpcs3-v0.0.44-20683-26c0f450_win64_msvc.7z'
$Rpcs3Sha256     = '063b656739e9997bb2b7f6aaa61c2eaead9106d2542b09dfaaa091506872a14c'
$FfmpegUrl       = 'https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-10-31-12-59/ffmpeg-n9.0.2-39-g7adfbe40dc-win64-lgpl-shared-9.0.zip'
$Sdl2Url         = 'https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10-win32-x64.zip'
$Sdl2Sha256      = '6cf9706eefd0a4a06dc764007934d428afaf029fabdd408a9e646048c91e18fb'
$FwListUrl       = 'http://fus01.ps3.update.playstation.net/update/ps3/list/us/ps3-updatelist.txt'

$SevenZip = 'C:\Program Files\7-Zip\7z.exe'
$Vcvars   = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
$Py       = "$Root\.venv\Scripts\python.exe"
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
    Get-Process rpcs3 -ErrorAction SilentlyContinue | Stop-Process -Force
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
    param([string] $Url, [string] $Out)
    if (Test-Path $Out) { return }
    Write-Host "   downloading $Url"
    Invoke-WebRequest -UseBasicParsing $Url -OutFile "$Out.part"
    Move-Item "$Out.part" $Out
}

# ---------------------------------------------------------------------------
Step '1/10 Build tools'
$winget = @(
    @{ Id = 'Git.Git';            Test = { Get-Command git -ErrorAction SilentlyContinue } },
    @{ Id = 'Python.Python.3.12'; Test = { (Get-Command py -ErrorAction SilentlyContinue) -or (Test-Path "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe") } },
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
Step '3/10 Python environment'
if (-not (Test-Path $Py)) {
    $base = "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe"
    if (Test-Path $base) { Invoke-Native $base @('-m', 'venv', "$Root\.venv") }
    else { Invoke-Native py @('-3.12', '-m', 'venv', "$Root\.venv") }
    Invoke-Py @('-m', 'pip', 'install', '-q', '-r', "$sdk\requirements.txt")
} else { Skip '.venv' }

# ---------------------------------------------------------------------------
Step '4/10 Game files (game\)'
# Marks a copy in progress, so one that was cut short is done again.
$copying = "$Root\game.incomplete"
if ((Test-Path $copying) -and (Test-Path "$Root\game")) { Remove-Item -Recurse -Force "$Root\game" }
# An encrypted copy left by an earlier run without its key: extract it again.
if ($Key -and $Iso -and (Test-Path "$Usrdir\EBOOT.BIN") -and
    [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$Usrdir\EBOOT.BIN")[0..2]) -ne 'SCE') {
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
        # 7-Zip reports a harmless "Headers Error" on PS3 discs (exit code 2).
        & $SevenZip x $Iso "-o$Root\game" -y | Out-Null
        # An encrypted dump (Redump): decrypt it with its disc key, then extract that.
        $eboot = "$Usrdir\EBOOT.BIN"
        if ($Key -and (Test-Path $eboot) -and
            [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($eboot)[0..2]) -ne 'SCE') {
            if (-not (Test-Path $Key -PathType Leaf)) { Fail "disc key not found: $Key" }
            Write-Host '   the ISO is encrypted: decrypting it with its disc key'
            Remove-Item -Recurse -Force "$Root\game"
            $dec = "$Root\game.dec.iso"
            try {
                & "$PSScriptRoot\Decrypt-PS3Iso.ps1" -Iso $Iso -Key $Key -Out $dec | ForEach-Object { Write-Host "   $_" }
            } catch { Remove-Item $dec -ErrorAction SilentlyContinue; Fail "decrypting the ISO failed: $($_.Exception.Message)" }
            & $SevenZip x $dec "-o$Root\game" -y | Out-Null
            Remove-Item $dec
        }
    }
    Remove-Item $copying
    if (-not (Test-Path "$Usrdir\EBOOT.BIN")) { Fail 'no PS3_GAME\USRDIR\EBOOT.BIN in the ISO' }
    $sfo = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$Root\game\PS3_GAME\PARAM.SFO"))
    if ($sfo -notmatch 'BLUS31431') { Write-Host '   warning: this is not BLUS-31431; the port only supports that release' -ForegroundColor Yellow }
} else { Skip 'game\' }
$magic = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$Usrdir\EBOOT.BIN")[0..2])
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
                '--hle-stubs', "$Root\analysis\EBOOT.imports.json", '--output', $recomp)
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
    Get-Download $FfmpegUrl $zip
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
