# Make a folder that runs on the Steam Deck (or another Linux PC) through Proton.
#
#   powershell -ExecutionPolicy Bypass -File tools\Make-SteamDeck.ps1 [-Out <folder>] [-Saves]
#
# The setup cannot run there (it needs PowerShell and RPCS3 for Windows), so the
# game is built on this PC first; this gathers what the built game needs, already
# prepared: the program, your game files and DLC, the compiled shaders, and
# settings for the Deck's 1280x800 screen. -Saves also takes your saves.
# Files are hard links when -Out is on the same drive, so the folder takes almost
# no room; copying it to the Deck makes real files. Do not edit files inside it.
# The folder holds your game: it is for your own devices.
param([string] $Out = '', [switch] $Saves)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
if (-not $Out) { $Out = "$Root\out\DivaF2nd-SteamDeck" }
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out).TrimEnd('\')
foreach ($f in 'DivaF2nd.exe', 'port\build\MyGameRecomp.exe', 'game\PS3_GAME\USRDIR\EBOOT.elf') {
    if (-not (Test-Path "$Root\$f")) { Write-Host "ERROR: $f is missing: build the game on this PC first." -ForegroundColor Red; exit 1 }
}
if (Test-Path $Out) {
    # Only a folder this script made is replaced.
    if (-not (Test-Path "$Out\install-shortcut.sh")) { Write-Host "ERROR: $Out already exists: pick another folder with -Out." -ForegroundColor Red; exit 1 }
    if (Test-Path "$Out\gamedata\dev_hdd0") { Write-Host "ERROR: $Out holds saves: move or delete it yourself first." -ForegroundColor Red; exit 1 }
    Remove-Item -Recurse -Force $Out
}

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
Add-File 'DivaF2nd.exe'
Add-File 'port\build\MyGameRecomp.exe'
Get-ChildItem "$Root\port\build" -Filter *.dll -File | ForEach-Object { Add-File "port\build\$($_.Name)" }
foreach ($f in 'LICENSE', 'THIRD_PARTY_NOTICES.md') { Add-File $f }
# Proton's own shader compiler does not know everything the game's shaders use:
# Windows' one goes next to the game, for a shader the prepared cache would miss.
Copy-Item "$env:SystemRoot\System32\D3DCompiler_47.dll" "$Out\port\build\d3dcompiler_47.dll"

Write-Host 'Shaders'
Push-Location $Root
& "$Root\port\build\MyGameRecomp.exe" --prepare-shaders "$Root\shaders" | Out-Null
Pop-Location
Add-Folder 'shadercache' -Copy -Skip 'pipelines\.bin$'     # that one belongs to this PC's graphics driver
Add-Folder 'shaders'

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
if command -v steamos-add-to-steam >/dev/null; then
    steamos-add-to-steam "$PWD/DivaF2nd.exe" && echo "Added to Steam as DivaF2nd.exe."
else
    echo "In Steam: Games, Add a Non-Steam Game, Browse, and pick:"
    echo "  $PWD/DivaF2nd.exe"
fi
echo "Then, in the game's Properties, Compatibility: force the use of Proton (Experimental or the newest)."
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
[IO.File]::WriteAllText("$Out\install-shortcut.sh", $sh.Replace("`r", '') + "`n")
[IO.File]::WriteAllText("$Out\README-SteamDeck.txt", $txt.Replace("`r", '') + "`n")
$n = Get-ChildItem $Out -Recurse -File -Force | Measure-Object Length -Sum
Write-Host ("Done: {0} ({1} files, {2:n1} GB). Copy it to the Deck, then follow README-SteamDeck.txt." -f $Out, $n.Count, ($n.Sum / 1GB)) -ForegroundColor Green
