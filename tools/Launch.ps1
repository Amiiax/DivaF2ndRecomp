# Launch the port in the background with run.cmd's settings, a PAD_FILE for
# tools/Pad-Step.ps1 and any extra environment variables (-Env @{K='V'}).
# Writes the pid to game.pid. Logs: run.log / run.err.
param([hashtable] $Env = @{}, [string] $PadScript = '')
$root = Split-Path $PSScriptRoot -Parent
Get-Process MyGameRecomp -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500
Set-Content "$root\pad.txt" '' -Encoding ascii
$vars = @{ PS3_LWCOND_BLOCKING = '1'; PS3_AUDIO_EVEN_PACE = '1'; PS3_VFS_ROOT = "$root\game";
           PAD_FILE = "$root\pad.txt"; CULL_OFF = '1'; PAD_KEYMAP_FILE = "$root\keys.ini" }
if ($PadScript) { $vars['PAD_SCRIPT'] = $PadScript }
foreach ($k in $Env.Keys) { $vars[$k] = $Env[$k] }
foreach ($k in $vars.Keys) { Set-Item "Env:$k" $vars[$k] }
$p = Start-Process -FilePath "$root\port\build\MyGameRecomp.exe" `
        -ArgumentList "`"$root\game\PS3_GAME\USRDIR\EBOOT.elf`"" -WorkingDirectory $root `
        -RedirectStandardOutput "$root\run.log" -RedirectStandardError "$root\run.err" -PassThru
foreach ($k in $vars.Keys) { Remove-Item "Env:$k" }
$p.Id | Set-Content "$root\game.pid"
"started pid $($p.Id)"
