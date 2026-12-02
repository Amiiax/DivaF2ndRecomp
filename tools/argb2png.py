"""Convert a raw A8R8G8B8 (big-endian ARGB) RSX surface dump to PNG.

Usage: python argb2png.py <in.bin> <width> <height> <pitch> <out.png>
"""
import struct
import sys
import zlib


def main():
    src, w, h, pitch, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
    data = open(src, 'rb').read()
    rows = []
    for y in range(h):
        row = bytearray(w * 4)
        line = data[y * pitch:y * pitch + w * 4]
        row[0::4] = line[1::4]  # R
        row[1::4] = line[2::4]  # G
        row[2::4] = line[3::4]  # B
        row[3::4] = b'\xff' * w  # alpha ignored so the picture is visible
        rows.append(b'\x00' + bytes(row))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) \
        + chunk(b'IDAT', zlib.compress(b''.join(rows), 6)) + chunk(b'IEND', b'')
    open(out, 'wb').write(png)


if __name__ == '__main__':
    main()
