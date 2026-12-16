# Decrypts a PS3 Blu-ray ISO dumped from your own disc, using that disc's key (.dkey: 32 hex chars).
# Usage: .\Decrypt-PS3Iso.ps1 -Iso game.iso -Key game.dkey -Out game.dec.iso [-D1]
param(
    [Parameter(Mandatory)] [string] $Iso,
    [Parameter(Mandatory)] [string] $Key,
    [Parameter(Mandatory)] [string] $Out,
    [switch] $D1   # the key file holds data1 (must be converted), not the final disc key
)
$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Security.Cryptography;

public static class Ps3IsoDecryptor
{
    const int Sector = 2048;

    static uint BE32(byte[] b, int o) { return (uint)(b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]); }

    public static string Run(string isoPath, byte[] key, string outPath)
    {
        using (var input = new FileStream(isoPath, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20))
        using (var output = new FileStream(outPath, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20))
        using (var aes = Aes.Create())
        {
            aes.Mode = CipherMode.CBC;
            aes.Padding = PaddingMode.None;
            aes.Key = key;

            // Sector 0 holds the region table: count, then (start, end) pairs.
            // Regions alternate plain / encrypted, starting with plain.
            var header = new byte[Sector];
            input.Read(header, 0, Sector);
            input.Position = 0;
            uint plainCount = BE32(header, 0);
            int regions = (int)(plainCount * 2 - 1);
            var starts = new uint[regions];
            var ends = new uint[regions];
            for (int i = 0; i < regions; i++)
            {
                // Plain regions: start/end stored at 8 + i*4 pairs; encrypted regions sit between them.
                starts[i] = BE32(header, 8 + i * 4);
                ends[i] = BE32(header, 12 + i * 4);
            }

            long totalSectors = input.Length / Sector;
            var buf = new byte[Sector];
            var iv = new byte[16];
            long encrypted = 0;
            for (long s = 0; s < totalSectors; s++)
            {
                int n = input.Read(buf, 0, Sector);
                if (n != Sector) throw new IOException("Short read at sector " + s);

                bool isEncrypted = false;
                for (int r = 1; r < regions; r += 2)
                {
                    // encrypted region r spans (end of plain r-1) + 1 .. (start of plain r+1) - 1
                    if (s > ends[r - 1] && s < starts[r + 1]) { isEncrypted = true; break; }
                }

                if (isEncrypted)
                {
                    Array.Clear(iv, 0, 16);
                    iv[12] = (byte)(s >> 24); iv[13] = (byte)(s >> 16); iv[14] = (byte)(s >> 8); iv[15] = (byte)s;
                    using (var dec = aes.CreateDecryptor(key, iv))
                        dec.TransformBlock(buf, 0, Sector, buf, 0);
                    encrypted++;
                }
                output.Write(buf, 0, Sector);
            }
            return string.Format("{0} sectors, {1} decrypted, {2} plain regions", totalSectors, encrypted, plainCount);
        }
    }
}
'@

$hex = (Get-Content -Raw -LiteralPath $Key).Trim()
if ($hex -notmatch '^[0-9A-Fa-f]{32}$') { throw "Key must be 32 hex characters" }
$keyBytes = [byte[]]::new(16)
for ($i = 0; $i -lt 16; $i++) { $keyBytes[$i] = [Convert]::ToByte($hex.Substring($i * 2, 2), 16) }

if ($D1) {
    # data1 -> disc key: AES-128-CBC encrypt with fixed key/IV (same as PS3Dec "d1" mode, src/PS3Dec.c:265-266)
    $kD1 = [byte[]](0x38,0x0b,0xcf,0x0b,0x53,0x45,0x5b,0x3c,0x78,0x17,0xab,0x4f,0xa3,0xba,0x90,0xed)
    $ivD1 = [byte[]](0x69,0x47,0x47,0x72,0xaf,0x6f,0xda,0xb3,0x42,0x74,0x3a,0xef,0xaa,0x18,0x62,0x87)
    $a = [Security.Cryptography.Aes]::Create(); $a.Mode = 'CBC'; $a.Padding = 'None'
    $keyBytes = $a.CreateEncryptor($kD1, $ivD1).TransformFinalBlock($keyBytes, 0, 16)
    "Derived disc key from data1"
}

$sw = [Diagnostics.Stopwatch]::StartNew()
$result = [Ps3IsoDecryptor]::Run((Resolve-Path -LiteralPath $Iso).Path, $keyBytes, [IO.Path]::GetFullPath($Out))
"$result in $([int]$sw.Elapsed.TotalSeconds)s"
