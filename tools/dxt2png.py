"""Decode a raw RSX texture dump (DXT1 / DXT5, linear block order) to PNG.

Usage: python dxt2png.py <in.bin> <width> <height> <dxt1|dxt5> <out.png>
Pure Python (no PIL): writes an RGBA PNG with zlib. DXT blocks are stored
little-endian on RSX, same as on PC.
"""
import struct
import sys
import zlib


def c565(v):
    r = (v >> 11) & 31
    g = (v >> 5) & 63
    b = v & 31
    return (r * 255 // 31, g * 255 // 63, b * 255 // 31)


def color_block(blk, rgba, x0, y0, w, dxt1):
    c0, c1, bits = struct.unpack_from('<HHI', blk, 0)
    a, b = c565(c0), c565(c1)
    if c0 > c1 or not dxt1:
        pal = [a + (255,), b + (255,),
               tuple((2 * a[i] + b[i]) // 3 for i in range(3)) + (255,),
               tuple((a[i] + 2 * b[i]) // 3 for i in range(3)) + (255,)]
    else:
        pal = [a + (255,), b + (255,),
               tuple((a[i] + b[i]) // 2 for i in range(3)) + (255,), (0, 0, 0, 0)]
    for py in range(4):
        for px in range(4):
            i = (bits >> (2 * (py * 4 + px))) & 3
            o = ((y0 + py) * w + x0 + px) * 4
            rgba[o:o + 4] = bytes(pal[i])


def alpha_block(blk, rgba, x0, y0, w):
    a0, a1 = blk[0], blk[1]
    bits = int.from_bytes(blk[2:8], 'little')
    if a0 > a1:
        pal = [a0, a1] + [((6 - i) * a0 + (i + 1) * a1) // 7 for i in range(6)]
    else:
        pal = [a0, a1] + [((4 - i) * a0 + (i + 1) * a1) // 5 for i in range(4)] + [0, 255]
    for py in range(4):
        for px in range(4):
            i = (bits >> (3 * (py * 4 + px))) & 7
            rgba[((y0 + py) * w + x0 + px) * 4 + 3] = pal[i]


def main():
    src, w, h, kind, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], sys.argv[5]
    data = open(src, 'rb').read()
    dxt1 = kind == 'dxt1'
    bs = 8 if dxt1 else 16
    rgba = bytearray(w * h * 4)
    k = 0
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            blk = data[k:k + bs]
            k += bs
            if len(blk) < bs:
                break
            if dxt1:
                color_block(blk, rgba, bx, by, w, True)
            else:
                color_block(blk[8:], rgba, bx, by, w, False)
                alpha_block(blk, rgba, bx, by, w)
    raw = b''.join(b'\x00' + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) \
        + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b'')
    open(out, 'wb').write(png)


if __name__ == '__main__':
    main()
