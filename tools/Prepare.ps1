# RecompLauncher's setup step: DivaF2nd.exe --prepare runs this without a window.
#
#   DivaF2nd.exe --prepare --game=<BLUS-31431 iso or folder> [--dkey=<disc key>] [--dlc=<folder>] [--install-tools]
#
# Runs tools\Setup.ps1, then build.cmd, and prints "progress <0-1> <text>" lines
# for the launcher. A wrong copy ends with "wrong-input game <reason>". When the
# build already matches this release's sources it prints "progress 1 Already
# built". Without --game it rebuilds from game\ (the copy kept by an earlier
# run). --dlc installs the DLC packages (.pkg) found in that folder
# (tools\Install-Dlc.ps1), also when the game is already built. Everything
# stays in the release folder, as with a manual build.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
# PowerShell reads [ ] in a path as a wildcard: nothing below would find its files.
if ($Root -match '[\[\]]') { [Console]::Out.WriteLine('Setup failed: the folder of the program has [ or ] in its name, which the setup cannot read: rename it, or move it to one such as C:\DivaF2ndRecomp, and start again.'); exit 1 }
# RPCS3 cannot open a file whose path has letters outside this PC's code page.
$ansi = [Text.Encoding]::Default
if ($ansi.GetString($ansi.GetBytes($Root)) -cne $Root) { [Console]::Out.WriteLine('Setup failed: the folder of the program has letters that the language of this Windows lacks (Japanese ones, for example), which a tool of the setup cannot read: rename it, or move it to one such as C:\DivaF2ndRecomp, and start again.'); exit 1 }
Set-Location $Root
# Inherited by every tool and compiler: the PC stays usable during the setup.
try { (Get-Process -Id $PID).PriorityClass = 'BelowNormal' } catch { }
# The launcher reads what the step prints as UTF-8.
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }

$Game = ''
$Dkey = ''
$Dlc  = ''
$InstallTools = $false
foreach ($a in $args) {
    if ($a -like '--game=*') { $Game = $a.Substring(7) }
    elseif ($a -like '--dkey=*') { $Dkey = $a.Substring(7) }
    elseif ($a -like '--dlc=*') { $Dlc = $a.Substring(6) }
    elseif ($a -eq '--install-tools') { $InstallTools = $true }
}

$Exe   = "$Root\port\build\MyGameRecomp.exe"
$Elf   = "$Root\game\PS3_GAME\USRDIR\EBOOT.elf"
$Stamp = "$Root\port\build\prepare.done"

function Progress([double] $f, [string] $text) {
    [Console]::Out.WriteLine(('progress {0} {1}' -f $f.ToString('0.###', [Globalization.CultureInfo]::InvariantCulture), $text))
    [Console]::Out.Flush()
}
function Say([string] $text) { [Console]::Out.WriteLine($text); [Console]::Out.Flush() }

# tools\Install-Dlc.ps1, its progress mapped onto [$from, $to] of the bar.
function Install-Dlc([double] $from, [double] $to) {
    if (-not $Dlc) { return }
    Progress $from 'Installing the DLC'
    $ErrorActionPreference = 'Continue'
    & powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$Root\tools\Install-Dlc.ps1" -Dlc $Dlc 2>&1 | ForEach-Object {
        $line = "$_"
        if ($line -match '^progress (\S+) (.*)$') {
            Progress ($from + ($to - $from) * [double]::Parse($Matches[1], [Globalization.CultureInfo]::InvariantCulture)) $Matches[2]
        } elseif ($line.Trim()) { Say $line.Trim() }
    }
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code -ne 0) { Say 'wrong-input dlc No DLC could be installed from this folder: the details say why.'; exit 1 }
}

# What the build is made from: this release's own files. A new release with
# other sources builds again; the same one does not.
function Get-SourceFiles {
    @('build.cmd', 'patches-ps3recomp.diff') | ForEach-Object { Get-Item "$Root\$_" }
    Get-ChildItem "$Root\tools", "$Root\port", "$Root\port\launcher", "$Root\port\cmake", "$Root\lang" -File
}
function Get-SourceHash {
    $files = Get-SourceFiles
    $sha = [Security.Cryptography.SHA256]::Create()
    foreach ($f in ($files | Sort-Object FullName)) {
        $name = [Text.Encoding]::UTF8.GetBytes($f.FullName.Substring($Root.Length))
        $sha.TransformBlock($name, 0, $name.Length, $null, 0) | Out-Null
        $bytes = [IO.File]::ReadAllBytes($f.FullName)
        $sha.TransformBlock($bytes, 0, $bytes.Length, $null, 0) | Out-Null
    }
    $sha.TransformFinalBlock([byte[]]::new(0), 0, 0) | Out-Null
    return ([BitConverter]::ToString($sha.Hash) -replace '-', '')
}

Progress 0 'Checking the build'
$hash = Get-SourceHash
if ((Test-Path $Stamp) -and (Test-Path $Exe) -and (Test-Path $Elf) -and
    ((Get-Content $Stamp -Raw).Trim() -eq $hash)) {
    Install-Dlc 0.99 0.995
    Progress 1 'Already built'
    exit 0
}
# From here the build is not finished until the stamp is written again.
if (Test-Path $Stamp) {
    # An update: the zip's files carry the release's date, which can be older than
    # what was compiled here, and Ninja would then keep the old release's objects.
    Get-SourceFiles | ForEach-Object { $_.LastWriteTime = Get-Date }
    Remove-Item $Stamp
}

if (Get-Process MyGameRecomp -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $Exe }) {
    Say 'Setup failed: the game is open. Close it, then start again.'
    exit 1
}
# Smart App Control (Windows 11): it may stop the tools, or the game, as nobody signed them.
$sac = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy' -ErrorAction SilentlyContinue).VerifiedAndReputablePolicyState
if ($sac -eq 1) { Say 'Note: Smart App Control is on in Windows. It can block the game, which is made on this PC: if so, turn it off (Windows Security, App & browser control).' }

# A run that was cancelled leaves its helpers behind: RPCS3 (run hidden by
# Setup.ps1) and half-downloaded files.
Get-Process rpcs3 -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -like "$Root\*" } | Stop-Process -Force -ErrorAction SilentlyContinue
Get-ChildItem "$Root\ext" -Filter *.part -File -ErrorAction SilentlyContinue | Remove-Item -Force

if (-not $Game -and -not (Test-Path "$Root\game\PS3_GAME\USRDIR\EBOOT.BIN")) {
    Say 'wrong-input game Pick your BLUS-31431 disc image (.iso) or its extracted folder.'
    exit 1
}

# ---------------------------------------------------------------------------
# 1. Setup.ps1: tools, game files, lifting (0 to 0.5).
$setupArgs = @('-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', "$Root\tools\Setup.ps1")
if ($Game) { $setupArgs += @('-Iso', $Game) }
if ($Dkey) { $setupArgs += @('-Key', $Dkey) }
if ($InstallTools) { $setupArgs += '-InstallTools' }

$errorLine = ''
$tail = New-Object System.Collections.Generic.List[string]
$ErrorActionPreference = 'Continue'
& powershell.exe @setupArgs 2>&1 | ForEach-Object {
    $line = "$_"
    $tail.Add($line); if ($tail.Count -gt 8) { $tail.RemoveAt(0) }
    if ($line -match '^== (\d+)/(\d+) (.*)$') {
        Progress (0.5 * ([int]$Matches[1] - 1) / [int]$Matches[2]) $Matches[3]
    } elseif ($line -match '^ERROR: (.*)$') {
        $errorLine = $Matches[1]
    } elseif ($line.Trim()) {
        Say $line.Trim()
    }
}
$setupCode = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($setupCode -ne 0) {
    # The player's copy: say so on its row, and forget what came from it.
    if ($errorLine -match 'disc-encrypted|disc key|decrypting the ISO') {
        if (Test-Path "$Root\game") { Remove-Item -Recurse -Force "$Root\game" }
        if ($errorLine -match 'does not match') {
            Say 'wrong-input dkey This disc key does not match your disc image. Pick the .dkey that came with this dump.'
        } elseif ($errorLine -match 'disc key|decrypting the ISO') {
            Say "wrong-input dkey $errorLine. Pick the disc's .dkey (a file of 32 hex characters)."
        } else {
            Say 'wrong-input dkey This disc image is encrypted. Pick its disc key (.dkey) too.'
        }
        exit 1
    }
    if ($errorLine -match '^(ISO not found|ISO not complete|no PS3_GAME|game\\ is empty)') {
        Say "wrong-input game $errorLine. Pick your BLUS-31431 disc image (.iso) or its extracted folder."
        exit 1
    }
    if ($errorLine) { Say "Setup failed: $errorLine" } else { Say "Setup failed (exit code $setupCode)." }
    exit 1
}

# ---------------------------------------------------------------------------
# 2. build.cmd: compile the port (0.5 to 1).
Progress 0.5 'Compiling the game'
$env:DIVA_KEEP_LAUNCHER = '1'    # build.cmd: leave the running DivaF2nd.exe alone
$ErrorActionPreference = 'Continue'
foreach ($try in 1, 2) {
    $last = -1.0
    $began = $null
    $locked = $false
    & cmd.exe /c "chcp 65001 >nul & `"$Root\build.cmd`" Release" 2>&1 | ForEach-Object {
        $line = "$_"
        $tail.Add($line); if ($tail.Count -gt 8) { $tail.RemoveAt(0) }
        if ($line -match 'permission denied|access is denied|being used by another process') { $locked = $true }
        if ($line -match '^\[(\d+)/(\d+)\]') {
            $f = [int]$Matches[1] / [double][int]$Matches[2]
            if (-not $began) { $began = Get-Date; $first = $f }
            if ($f - $last -ge 0.01) {
                $last = $f
                $left = ''
                $spent = ((Get-Date) - $began).TotalMinutes
                if ($spent -gt 1 -and $f - $first -gt 0.03) { $left = ', about {0:0} min left' -f [math]::Max(1, $spent * (1 - $f) / ($f - $first)) }
                Progress (0.5 + 0.49 * $f) ("Compiling the game ({0} of {1} files{2})" -f $Matches[1], $Matches[2], $left)
            }
        }
    }
    $buildCode = $LASTEXITCODE
    if ($buildCode -eq 0 -or -not $locked -or $try -eq 2) { break }
    Say 'A file is held by another program (an antivirus, often): trying again in 10 s.'
    Start-Sleep -Seconds 10
}
$ErrorActionPreference = 'Stop'
if ($buildCode -ne 0 -or -not (Test-Path $Exe)) {
    foreach ($l in $tail) { if ($l.Trim()) { Say $l.Trim() } }
    Say "The build failed (exit code $buildCode). The lines above say why."
    if ($locked) { Say 'Another program holds its files: allow this folder in the antivirus, and start again.' }
    exit 1
}

# 3. Compile every shader into the cache the game uses (shadercache\ next to it), so
# no song freezes on its first one. A failure only costs those freezes back.
Progress 0.99 'Preparing the shaders'
Push-Location $Root
$ErrorActionPreference = 'Continue'
$refused = ''
try { & $Exe --prepare-shaders "$Root\shaders" 2>&1 | ForEach-Object { Say "$_" } } catch { $refused = $_.Exception.Message }
$ErrorActionPreference = 'Stop'
Pop-Location
if ($refused) {
    Say "Setup failed: the game is built, but Windows did not let it start ($refused). An antivirus or Smart App Control (Windows Security, App & browser control) may be blocking it: allow this folder there, and start again."
    exit 1
}

Install-Dlc 0.99 0.995
Set-Content -Path $Stamp -Value $hash -Encoding ASCII
Progress 1 'Ready to play'
exit 0
