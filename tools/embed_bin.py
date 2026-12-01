"""Embed a binary file as a C byte array.

Usage: python embed_bin.py <input.bin> <output.c> <symbol>
Defines `const unsigned char <symbol>[]` and `const unsigned int <symbol>_size`.
"""
import pathlib
import sys

src, dst, sym = sys.argv[1], sys.argv[2], sys.argv[3]
data = pathlib.Path(src).read_bytes()
lines = [f"/* Generated from {pathlib.Path(src).name} by tools/embed_bin.py -- do not commit. */",
         f"const unsigned char {sym}[{len(data)}] = {{"]
for i in range(0, len(data), 16):
    lines.append("  " + ",".join(f"0x{b:02X}" for b in data[i:i + 16]) + ",")
lines.append("};")
lines.append(f"const unsigned int {sym}_size = {len(data)}u;")
pathlib.Path(dst).write_text("\n".join(lines) + "\n")
print(f"{dst}: {len(data)} bytes as {sym}")
