# Installs the player's own DLC packages for the port.
#
#   Install-Dlc.ps1 -Dlc <folder or .pkg file> [-Inbox]
#
# Every .pkg under the folder (sub-folders too) whose content id is
# Project DIVA F 2nd's DLC (NPUB31488, the id the US disc reads its DLC from)
# is installed with RPCS3 (ext\rpcs3, used as a tool by Setup.ps1) into its
# dev_hdd0, then copied to game\game\NPUB31488, which the port reads as
# /dev_hdd0/game/NPUB31488. The game finds the DLC there by itself on its
# next start. .rap license files are not needed: the game only checks that
# each DLC's chkboot.edat can be opened.
#
# Prints "progress <0-1> <text>" lines like Prepare.ps1; exit code 1 when
# nothing could be installed.
#
# -Inbox (DivaF2nd.exe, for its dlc folder): each package is then moved to
# <folder>\_installed or <folder>\_failed, so it is handled once; what is said
# also goes to <folder>\install.log, and any failure gives exit code 1.
param([Parameter(Mandatory)] [string] $Dlc, [switch] $Inbox)
$ErrorActionPreference = 'Stop'
$Root  = Split-Path $PSScriptRoot -Parent
$Rpcs3 = "$Root\ext\rpcs3\rpcs3.exe"
$From  = "$Root\ext\rpcs3\dev_hdd0\game\NPUB31488"
$To    = "$Root\game\game\NPUB31488"

function Say([string] $text) {
    if ($Inbox) {
        $text = $text -replace '^progress \S+ ', ''
        Add-Content -LiteralPath "$Dlc\install.log" -Value "$(Get-Date -Format s) $text" -Encoding UTF8
    }
    [Console]::Out.WriteLine($text); [Console]::Out.Flush()
}
function Move-Handled($pkg, [string] $sub) {
    if (-not $Inbox) { return }
    [void][IO.Directory]::CreateDirectory("$Dlc\$sub")
    # .NET: Move-Item reads [ ] in a destination as a wildcard.
    $dest = "$Dlc\$sub\$($pkg.Name)"
    if ([IO.File]::Exists($dest)) { [IO.File]::Delete($dest) }   # the same package, dropped again
    [IO.File]::Move($pkg.FullName, $dest)
}

if (-not (Test-Path -LiteralPath $Rpcs3)) { Say 'The DLC are installed with RPCS3 (ext\rpcs3), which is missing: run the full setup first.'; exit 1 }
if (-not (Test-Path -LiteralPath $Dlc)) { Say "DLC folder not found: $Dlc"; exit 1 }

$pkgs = if ((Get-Item -LiteralPath $Dlc).PSIsContainer) {
            Get-ChildItem -LiteralPath $Dlc -Recurse -File -Filter *.pkg |
                Where-Object { -not $Inbox -or $_.FullName -notmatch '\\_(installed|failed)\\' }
        } else { Get-Item -LiteralPath $Dlc }
$ours = @(); $good = @(); $bad = 0
foreach ($p in $pkgs) {
    # PKG header: magic 7F 'PKG' at 0, content id (36 ASCII bytes) at 0x30.
    $fs = [IO.File]::OpenRead($p.FullName)
    try { $h = New-Object byte[] 0x60; [void]$fs.Read($h, 0, $h.Length) } finally { $fs.Close() }
    $cid = [Text.Encoding]::ASCII.GetString($h, 0x30, 36)
    if ($h[0] -eq 0x7F -and [Text.Encoding]::ASCII.GetString($h, 1, 3) -eq 'PKG' -and $cid -match '^\w{6}-NPUB31488_') { $ours += $p }
    else { Say "skipped (not a Project DIVA F 2nd DLC): $($p.Name)"; $bad++; Move-Handled $p '_failed' }
}
if (-not $ours) { Say "No Project DIVA F 2nd DLC package (.pkg) in $Dlc"; exit 1 }

# RPCS3 is a GUI program: hidden, and only our own copy is touched.
Get-Process rpcs3 -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $Rpcs3 } | Stop-Process -Force
$log = "$Root\ext\rpcs3\log\RPCS3.log"
$done = 0
for ($i = 0; $i -lt $ours.Count; $i++) {
    $p = $ours[$i]
    Say ('progress {0} Installing DLC {1} of {2}' -f ($i / $ours.Count).ToString('0.###', [Globalization.CultureInfo]::InvariantCulture), ($i + 1), $ours.Count)
    Remove-Item -LiteralPath $log -ErrorAction SilentlyContinue
    $proc = Start-Process -FilePath $Rpcs3 -ArgumentList '--headless', '--installpkg', "`"$($p.FullName)`"" -PassThru -WindowStyle Hidden
    if (-not $proc.WaitForExit(300000)) { Stop-Process -Id $proc.Id -Force; Say "RPCS3 timed out on $($p.Name)"; $bad++; Move-Handled $p '_failed'; continue }
    $ok = (Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -SimpleMatch 'Successfully installed' -Quiet)
    if ($ok) { $done++; $good += $p; Say "installed: $($p.Name)" } else { Say "RPCS3 could not install $($p.Name) (log: ext\rpcs3\log\RPCS3.log)"; $bad++; Move-Handled $p '_failed' }
}
if (-not $done -or -not (Test-Path -LiteralPath "$From\USRDIR\dlc")) { Say 'No DLC could be installed.'; exit 1 }

[void][IO.Directory]::CreateDirectory($To)
& robocopy.exe $From $To /E /NJH /NJS /NFL /NDL /NP | Out-Null
if ($LASTEXITCODE -ge 8) { Say "Copying the DLC to game\game\NPUB31488 failed (robocopy $LASTEXITCODE)"; exit 1 }
foreach ($p in $good) { Move-Handled $p '_installed' }
$n = @(Get-ChildItem -LiteralPath "$To\USRDIR\dlc" -Directory).Count
Say "progress 1 $n DLC installed"
if ($Inbox -and $bad) { exit 1 }
exit 0
