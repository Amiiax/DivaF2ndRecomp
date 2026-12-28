# Make the release zip: the committed sources, recomplauncher.json and a fresh
# DivaF2nd.exe at the top, nothing generated from the game.
#
# Usage (from the repository root, after build.cmd has configured port\build):
#   powershell -ExecutionPolicy Bypass -File tools\Package-Release.ps1 -Version 0.1.0-alpha
#
# Writes DivaF2ndRecomp-<version>-Windows-x64.zip in the repository root. The
# player's PC builds the game from it: DivaF2nd.exe --prepare (RecompLauncher)
# or tools\Setup.ps1 and build.cmd by hand.
param([Parameter(Mandatory = $true)] [string] $Version)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
Set-Location $Root

if (git status --porcelain --untracked-files=no) { throw 'commit your changes first: the zip is made from HEAD' }

# The launcher and the setup window are the port's own code; the game is built
# on the player's PC.
$env:Path = (Get-Content "$Root\toolchain\path.txt" -Raw -Encoding UTF8).Trim() + ";$env:Path"
cmake --build port\build --target DivaF2nd DivaF2ndSetup
if ($LASTEXITCODE -ne 0) { throw 'building DivaF2nd.exe or DivaF2nd Setup.exe failed' }

$name = "DivaF2ndRecomp-$Version-Windows-x64"
$stage = Join-Path ([IO.Path]::GetTempPath()) $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory $stage | Out-Null
git archive --format=zip -o "$stage.src.zip" HEAD
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
Expand-Archive "$stage.src.zip" -DestinationPath $stage
Remove-Item "$stage.src.zip"
Copy-Item "$Root\port\build\DivaF2nd.exe" "$stage\DivaF2nd.exe"
Copy-Item "$Root\port\build\DivaF2nd Setup.exe" "$stage\DivaF2nd Setup.exe"
if (-not (Test-Path "$stage\recomplauncher.json")) { throw 'recomplauncher.json is not committed' }

$zip = "$Root\$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
# Not Compress-Archive: Windows PowerShell 5.1 writes '\' in the entry names,
# which other unzippers read as part of the file name.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
try {
    foreach ($f in Get-ChildItem $stage -Recurse -File -Force) {
        $entry = $f.FullName.Substring($stage.Length + 1).Replace('\', '/')
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $f.FullName, $entry, 'Optimal') | Out-Null
    }
} finally { $archive.Dispose() }
Remove-Item -Recurse -Force $stage
Write-Host "Wrote $zip"
