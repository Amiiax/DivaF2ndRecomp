# Make a folder that runs on the Steam Deck (or another Linux PC).
#
#   powershell -ExecutionPolicy Bypass -File tools\Make-SteamDeck.ps1 [-Native] [-Out <folder>] [-Saves]
#
# Without -Native, the Windows version, to run through Proton. With it, the Linux
# version (experimental), built here first with tools of its own in ext\ (about
# 1 GB, and 20 minutes the first time); Linux from 2022 on, Vulkan, no Proton.
#
# The setup cannot run there (it needs PowerShell and RPCS3 for Windows), so the
# game is built on this PC first; this gathers what the built game needs, already
# prepared: the program, your game files and DLC, the compiled shaders, and
# settings for the Deck's 1280x800 screen. -Saves also takes your saves.
# Files are hard links when -Out is on the same drive, so the folder takes almost
# no room; copying it to the Deck makes real files. Do not edit files inside it.
# The folder holds your game: it is for your own devices.
param([string] $Out = '', [switch] $Saves, [switch] $Native)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
if (-not $Out) { $Out = "$Root\out\DivaF2nd-$(if ($Native) { 'Linux' } else { 'SteamDeck' })" }
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out).TrimEnd('\')
$needs = if ($Native) { 'toolchain\path.txt', 'ext\python\python.exe', 'port\recompiled\ppu_recomp.h' } else { 'DivaF2nd.exe', 'port\build\MyGameRecomp.exe' }
foreach ($f in @($needs) + 'game\PS3_GAME\USRDIR\EBOOT.elf') {
    if (-not (Test-Path "$Root\$f")) { Write-Host "ERROR: $f is missing: build the game on this PC first." -ForegroundColor Red; exit 1 }
}
if (Test-Path $Out) {
    # Only a folder this script made is replaced.
    if (-not (Test-Path "$Out\install-shortcut.sh")) { Write-Host "ERROR: $Out already exists: pick another folder with -Out." -ForegroundColor Red; exit 1 }
    if (Test-Path "$Out\gamedata\dev_hdd0") { Write-Host "ERROR: $Out holds saves: move or delete it yourself first." -ForegroundColor Red; exit 1 }
    Remove-Item -Recurse -Force $Out
}

function Invoke-Tool([string] $Exe, [string[]] $Arguments) {
    $ErrorActionPreference = 'Continue'   # a warning on stderr is not a failure
    & $Exe @Arguments
    if ($LASTEXITCODE) { Write-Host "ERROR: $(Split-Path $Exe -Leaf) failed (exit code $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
}
function Build-Linux {
    $env:PATH = (Get-Content "$Root\toolchain\path.txt" -Raw -Encoding UTF8).Trim() + ";$Root\ext\python;$env:PATH"
    $sys = "$Root\ext\linux-sysroot"; $vk = "$Root\ext\vulkan"; $ff = "$Root\ext\ffmpeg-linux"; $b = "$Root\port\build-linux"
    Invoke-Tool powershell @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "$PSScriptRoot\Get-Vulkan.ps1", '-SourcesOnly')
    if (-not (Test-Path "$sys\.ready")) {
        Invoke-Tool python @("$PSScriptRoot\linux_sysroot.py"); Set-Content "$sys\.ready" '' }
    if (-not (Test-Path "$ff\.ready")) {
        # The same file as in tools/setup-linux.sh.
        New-Item -ItemType Directory -Force $ff | Out-Null
        Invoke-Tool "$env:SystemRoot\System32\curl.exe" @('-fsSL', '--retry', '3', '-o', "$ff\f.tar.xz",
            'https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-10-31-12-59/ffmpeg-n9.0.2-39-g7adfbe40dc-linux64-lgpl-shared-9.0.tar.xz')
        if ((Get-FileHash "$ff\f.tar.xz").Hash -ine '5a58e2dffad4835ee3418939f2676d6898489f8e047299f5f62ee0da3f8dd5dc') { throw 'FFmpeg is not the expected file: run this again' }
        Invoke-Tool 7z @('x', "$ff\f.tar.xz", "-o$ff", '-y')
        Invoke-Tool 7z @('x', "$ff\f.tar", "-o$ff\x", '-y', '*\include\*', '*\lib\libavcodec.so.*.*.*', '*\lib\libavutil.so.*.*.*', '*\lib\libswresample.so.*.*.*')
        # The game asks for libavcodec.so.63: a link in the archive, the file itself here.
        foreach ($l in Get-ChildItem "$ff\x\*\lib\*.so.*" -File) { Move-Item $l.FullName "$ff\$($l.Name -replace '(\.so\.\d+)\..*', '$1')" -Force }
        Move-Item "$ff\x\*\include" $ff -Force
        Remove-Item -Recurse -Force "$ff\x", "$ff\f.tar", "$ff\f.tar.xz"
        Set-Content "$ff\.ready" '' }
    # One compiler per 3 GB of free memory: some files of the game need that much.
    $free = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 3MB
    $jobs = if ($env:BUILD_JOBS) { $env:BUILD_JOBS } else { [string][math]::Max(1, [math]::Min([math]::Floor($free), [Environment]::ProcessorCount - 4)) }
    $cross = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_TOOLCHAIN_FILE=$Root\port\cmake\linux-cross.cmake")
    if (-not (Test-Path "$vk\glslang-install-linux\lib\cmake\glslang\glslang-config.cmake")) {
        Invoke-Tool cmake ((@('-S', "$vk\glslang", '-B', "$vk\glslang-build-linux") + $cross + @("-DCMAKE_INSTALL_PREFIX=$vk\glslang-install-linux", '-DBUILD_SHARED_LIBS=OFF',
            '-DENABLE_HLSL=ON', '-DENABLE_OPT=ON', '-DGLSLANG_TESTS=OFF', '-DENABLE_GLSLANG_BINARIES=OFF', '-DSPIRV_SKIP_TESTS=ON', '-DSPIRV_SKIP_EXECUTABLES=ON')) -replace '\\', '/')
        Invoke-Tool cmake @('--build', "$vk\glslang-build-linux", '-j', $jobs, '--target', 'install')
        Remove-Item -Recurse -Force "$vk\glslang-build-linux" }
    Invoke-Tool cmake ((@('-S', "$Root\port", '-B', $b) + $cross + @("-DPython3_EXECUTABLE=$Root\ext\python\python.exe", '-DPS3RECOMP_FFMPEG_RUNTIME=ON',
        "-DPS3RECOMP_FFMPEG_INCLUDE_DIR=$ff\include", "-Dglslang_DIR=$vk\glslang-install-linux\lib\cmake\glslang", "-DCMAKE_FIND_ROOT_PATH=$vk\glslang-install-linux;$sys")) -replace '\\', '/')
    Invoke-Tool cmake @('--build', $b, '-j', $jobs, '--target', 'MyGameRecomp')
}
if ($Native) { Write-Host 'The Linux version'; Build-Linux }

$canLink = (Split-Path $Out -Qualifier) -ieq (Split-Path $Root -Qualifier)
# Files the game never writes: linked. The others (settings, saves, caches) are copied.
function Add-File([string] $rel, [switch] $Copy) {
    $dst = "$Out\$rel"
    [IO.Directory]::CreateDirectory((Split-Path $dst)) | Out-Null
    if ($canLink -and -not $Copy) {
        New-Item -ItemType HardLink -Path $dst -Target "$Root\$rel" -ErrorAction SilentlyContinue | Out-Null
        if (Test-Path -LiteralPath $dst) { return }
    }
    Copy-Item -LiteralPath "$Root\$rel" $dst
}
function Add-Folder([string] $rel, [switch] $Copy, [string] $Skip = '') {
    if (-not (Test-Path "$Root\$rel")) { return }
    foreach ($f in Get-ChildItem "$Root\$rel" -Recurse -File -Force) {
        $r = $f.FullName.Substring($Root.Length + 1)
        if ($Skip -and $r -match $Skip) { continue }
        Add-File $r -Copy:$Copy
    }
}

Write-Host 'Program'
foreach ($f in 'LICENSE', 'THIRD_PARTY_NOTICES.md') { Add-File $f }
if ($Native) {
    New-Item -ItemType Directory -Force "$Out\port\build" | Out-Null
    Copy-Item "$Root\port\build-linux\MyGameRecomp", "$Root\ext\ffmpeg-linux\lib*.so.*" "$Out\port\build"
} else {
    Add-File 'DivaF2nd.exe'
    Add-File 'port\build\MyGameRecomp.exe'
    Get-ChildItem "$Root\port\build" -Filter *.dll -File | ForEach-Object { Add-File "port\build\$($_.Name)" }
    # Proton's own shader compiler does not know everything the game's shaders use:
    # Windows' one goes next to the game, for a shader the prepared cache would miss.
    Copy-Item "$env:SystemRoot\System32\D3DCompiler_47.dll" "$Out\port\build\d3dcompiler_47.dll"

    Write-Host 'Shaders'
    Push-Location $Root
    & "$Root\port\build\MyGameRecomp.exe" --prepare-shaders "$Root\shaders" | Out-Null
    Pop-Location
    Add-Folder 'shadercache' -Copy -Skip 'pipelines\.bin$'     # that one belongs to this PC's graphics driver
}
if ($Native -and -not (Test-Path "$Root\shaders")) {           # the Linux version prepares them during its first start
    Invoke-Tool python @("$PSScriptRoot\extract_shaders.py", "$Root\game\PS3_GAME\USRDIR\rom\shader_ps3.farc", "$Out\shaders")
} else { Add-Folder 'shaders' }

Write-Host 'Game files and DLC'
Add-Folder 'game' -Skip '^game\\PS3_UPDATE\\'
Add-Folder 'hd_textures'
Add-Folder 'mods' -Skip '\\\.cache\\data\.'
Add-Folder 'music'
Add-Folder 'edits' -Copy
Add-Folder 'photos' -Copy
if ($Saves) { Add-Folder 'gamedata' -Copy -Skip '^gamedata\\backups\\' }

# The player's own settings, then what the Deck needs: 1280x800, 60 Hz, Xbox icons.
$ini = "$Out\settings.ini"
if (Test-Path "$Root\settings.ini") { Copy-Item "$Root\settings.ini" $ini }
if (Test-Path "$Root\keys.ini") { Copy-Item "$Root\keys.ini" "$Out\keys.ini" }
$deck = [ordered]@{ Fps = 60; Fullscreen = 1; WindowSize = '1280x720'; RenderResolution = 0; Stretch = 0; ButtonIcons = 2; PauseInBackground = 0 }
$kept = @(if (Test-Path $ini) { Get-Content $ini | Where-Object { $_ -notmatch '^\s*\[Options\]' -and $_ -notmatch "^($($deck.Keys -join '|'))=" } })
$new = @('[Options]') + @($deck.Keys | ForEach-Object { "$_=$($deck[$_])" }) + $kept
[IO.File]::WriteAllLines($ini, $new, [Text.Encoding]::ASCII)

$sh = @'
#!/bin/bash
# Adds the game to Steam. Run it once on the Steam Deck, in Desktop Mode.
cd "$(dirname "$(readlink -f "$0")")" || exit 1
chmod +x DivaF2nd.exe
if command -v steamos-add-to-steam >/dev/null && steamos-add-to-steam "$PWD/DivaF2nd.exe"; then
    echo "Added to Steam as DivaF2nd.exe."
else
    echo "In Steam: Games, Add a Non-Steam Game, Browse, and pick:"
    echo "  $PWD/DivaF2nd.exe"
fi
echo "Then, in the game's Properties, Compatibility: force the use of Proton (Experimental or the newest)."
'@
$run = @'
#!/bin/bash
# Starts the game.
cd "$(dirname "$(readlink -f "$0")")" || exit 1
exec port/build/MyGameRecomp >run.log 2>&1
'@
$txt = @'
Hatsune Miku: Project DIVA F 2nd on the Steam Deck

1. Copy this whole folder to the Deck (USB drive, SD card or network), for
   example to /home/deck/Games. An SD card formatted by the Deck works too.
2. In Desktop Mode, open a terminal in the folder and run:  bash install-shortcut.sh
3. In Steam, open the game's Properties, then Compatibility, and force the use of
   Proton (Experimental, or the newest version).
4. Start it. The first start is longer: Proton prepares its own files.

F1 on a keyboard, or Select on the controller, opens the options.
If it does not start, look at run.log and run.err in this folder.
DLC: install it on the PC before making this folder, not on the Deck.
This folder holds your own copy of the game: do not share it.
'@
if ($Native) {
    [IO.File]::WriteAllText("$Out\DivaF2nd.sh", $run.Replace("`r", '') + "`n")
    $sh = ($sh -replace '(?m)^echo "Then,.*', '').TrimEnd().Replace('DivaF2nd.exe', 'DivaF2nd.sh').Replace('chmod +x ', 'chmod +x port/build/MyGameRecomp ')
    $txt = @'
Hatsune Miku: Project DIVA F 2nd on the Steam Deck (Linux version, experimental)

1. Copy this whole folder to the Deck or the Linux PC (USB drive, SD card or
   network), for example to /home/deck/Games.
2. In Desktop Mode, open a terminal in the folder and run:  bash install-shortcut.sh
3. Start it from Steam, or with ./DivaF2nd.sh. No Proton: if Steam forces it for
   every game, turn it off in this game's Properties, Compatibility.
4. During the first minute or two the game prepares its shaders: a song started
   right away may stutter, once.

F1 on a keyboard, or Select on the controller, opens the options.
If it does not start, look at run.log in this folder. A PC needs SDL2 and Pango
(packages libsdl2 and pango, already there on the Deck).
This folder holds your own copy of the game: do not share it.
'@
}
[IO.File]::WriteAllText("$Out\install-shortcut.sh", $sh.Replace("`r", '') + "`n")
[IO.File]::WriteAllText("$Out\README-SteamDeck.txt", $txt.Replace("`r", '') + "`n")
$n = Get-ChildItem $Out -Recurse -File -Force | Measure-Object Length -Sum
Write-Host ("Done: {0} ({1} files, {2:n1} GB). Copy it to the Deck, then follow README-SteamDeck.txt." -f $Out, $n.Count, ($n.Sum / 1GB)) -ForegroundColor Green
