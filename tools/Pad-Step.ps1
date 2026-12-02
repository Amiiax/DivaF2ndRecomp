# One closed-loop input step for the running port: optionally press a button
# (PAD_FILE mask, see cellPad.c), wait, then capture the game window.
# Usage: .\Pad-Step.ps1 [-Mask 0x4000] [-Reports 6] [-WaitMs 2500] -Out shot.png
# Masks: START 0x0008, UP 0x0010, RIGHT 0x0020, DOWN 0x0040, LEFT 0x0080,
#        TRIANGLE 0x1000, CIRCLE 0x2000, CROSS 0x4000, SQUARE 0x8000.
param([string] $Mask = '', [int] $Reports = 6, [int] $WaitMs = 2500,
      [Parameter(Mandatory)] [string] $Out)
$root = Split-Path $PSScriptRoot -Parent
$procId = [int](Get-Content "$root\game.pid")
if (-not (Get-Process -Id $procId -ErrorAction SilentlyContinue)) { throw "game (pid $procId) is not running" }
if ($Mask) { Set-Content "$root\pad.txt" "$Mask $Reports" -Encoding ascii }
Start-Sleep -Milliseconds $WaitMs
& "$PSScriptRoot\Capture-Window.ps1" -ProcessId $procId -Out $Out
