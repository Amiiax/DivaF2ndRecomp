# Hide a set of draw records (DIVA_HIDE_FILE=hide.txt), then capture a crop
# of the game window. Usage: .\Hide-Probe.ps1 -Hide "28-36" -Out probe.png [-Crop 440,60,400,600]
param([string] $Hide = '', [Parameter(Mandatory)] [string] $Out, [int[]] $Crop = @(440, 60, 400, 600))
$root = Split-Path $PSScriptRoot -Parent
Set-Content "$root\hide.txt" $Hide -Encoding ascii
Start-Sleep -Milliseconds 1500
$tmp = "$Out.full.png"
& "$PSScriptRoot\Pad-Step.ps1" -WaitMs 100 -Out $tmp | Out-Null
Add-Type -AssemblyName System.Drawing
$b = [System.Drawing.Image]::FromFile($tmp)
$src = New-Object System.Drawing.Rectangle $Crop[0], $Crop[1], $Crop[2], $Crop[3]
$c = New-Object System.Drawing.Bitmap ($Crop[2]), ($Crop[3])
$g = [System.Drawing.Graphics]::FromImage($c)
$g.DrawImage($b, (New-Object System.Drawing.Rectangle 0, 0, $Crop[2], $Crop[3]), $src, 'Pixel')
$c.Save($Out); $g.Dispose(); $c.Dispose(); $b.Dispose(); Remove-Item $tmp
"hide=[$Hide] -> $Out"
