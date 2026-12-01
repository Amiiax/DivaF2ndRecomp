# Lists the PRX modules (and function/variable counts + NIDs) imported by a decrypted PS3 ELF.
# Usage: .\List-Ps3Imports.ps1 -Elf EBOOT.elf [-Nids]
param([Parameter(Mandatory)] [string] $Elf, [switch] $Nids)
$ErrorActionPreference = 'Stop'
$b = [IO.File]::ReadAllBytes((Resolve-Path $Elf))
function BE16($o) { [int]$b[$o] * 256 + $b[$o + 1] }
function BE32($o) { [uint32](([uint32]$b[$o] -shl 24) -bor ([uint32]$b[$o + 1] -shl 16) -bor ([uint32]$b[$o + 2] -shl 8) -bor $b[$o + 3]) }
function BE64($o) { ([uint64](BE32 $o) -shl 32) -bor (BE32 ($o + 4)) }

# Load segments to translate virtual addresses -> file offsets
$phoff = [int](BE64 32); $phnum = BE16 56; $phsz = BE16 54
$segs = @(); $prxParam = $null
for ($i = 0; $i -lt $phnum; $i++) {
    $o = $phoff + $i * $phsz
    $seg = [pscustomobject]@{ Type = BE32 $o; Off = [int64](BE64 ($o + 8)); VAddr = [int64](BE64 ($o + 16)); FileSz = [int64](BE64 ($o + 32)) }
    $segs += $seg
    if ($seg.Type -eq 0x60000002) { $prxParam = $seg }
}
function VA($va) {
    foreach ($s in $segs) { if ($s.Type -eq 1 -and $s.FileSz -gt 0 -and $va -ge $s.VAddr -and $va -lt $s.VAddr + $s.FileSz) { return [int]($s.Off + $va - $s.VAddr) } }
    throw ("VA 0x{0:X} not in any loaded segment" -f $va)
}
function CStr($va) { $o = VA $va; $e = $o; while ($b[$e] -ne 0) { $e++ }; [Text.Encoding]::ASCII.GetString($b, $o, $e - $o) }

if (-not $prxParam) { throw "No PRX_PARAM segment (0x60000002)" }
$p = [int]$prxParam.Off
if ((BE32 ($p + 4)) -ne 0x1b434cec) { throw "Bad sys_process_prx_param magic" }
$stubStart = BE32 ($p + 0x18); $stubEnd = BE32 ($p + 0x1C)

$mods = @()
for ($va = [int64]$stubStart; $va -lt $stubEnd; ) {
    $o = VA $va
    $size = $b[$o]
    $nf = BE16 ($o + 6); $nv = BE16 ($o + 8); $nt = BE16 ($o + 10)
    $name = CStr (BE32 ($o + 0x10))
    $fn = @(); $fnidVa = BE32 ($o + 0x14)
    if ($Nids -and $nf) { $fo = VA $fnidVa; for ($k = 0; $k -lt $nf; $k++) { $fn += ('0x{0:X8}' -f (BE32 ($fo + 4 * $k))) } }
    $mods += [pscustomobject]@{ Module = $name; Funcs = $nf; Vars = $nv; Tls = $nt; FuncNids = ($fn -join ' ') }
    $va += $size
}
$mods | Sort-Object Module | Format-Table Module, Funcs, Vars, Tls -AutoSize
"{0} modules, {1} imported functions, {2} imported variables" -f $mods.Count, ($mods | Measure-Object Funcs -Sum).Sum, ($mods | Measure-Object Vars -Sum).Sum
if ($Nids) { $mods | ForEach-Object { "`n[$($_.Module)]`n$($_.FuncNids)" } }
