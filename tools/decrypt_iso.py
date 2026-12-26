"""Decrypt a PS3 disc image with its disc key, as tools/Decrypt-PS3Iso.ps1 does on Windows.

    python tools/decrypt_iso.py <game.iso> <disc key .dkey> <out.iso>
"""
import re
import struct
import sys

from Crypto.Cipher import AES

SECTOR = 2048


def main(iso, key_file, out):
    text = open(key_file, encoding="ascii", errors="replace").read().strip()
    if not re.fullmatch("[0-9A-Fa-f]{32}", text):
        sys.exit("the disc key must be 32 hexadecimal characters")
    key = bytes.fromhex(text)
    with open(iso, "rb") as src, open(out, "wb") as dst:
        # Sector 0: how many plain regions, then each one's first and last sector.
        # What lies between two plain regions is encrypted, sector by sector.
        head = src.read(SECTOR)
        count = struct.unpack(">I", head[:4])[0]
        if not 0 < count <= (SECTOR - 8) // 8:
            sys.exit("this is not a PS3 disc image")
        plain = struct.unpack(f">{count * 2}I", head[8:8 + count * 8])
        src.seek(0)
        sector = 0
        while data := src.read(512 * SECTOR):
            data = bytearray(data)
            for i in range(0, len(data), SECTOR):
                if any(plain[r + 1] < sector < plain[r + 2] for r in range(0, len(plain) - 2, 2)):
                    data[i:i + SECTOR] = AES.new(key, AES.MODE_CBC, sector.to_bytes(16, "big")).decrypt(bytes(data[i:i + SECTOR]))
                sector += 1
            dst.write(data)


if __name__ == "__main__":
    main(*sys.argv[1:4])
