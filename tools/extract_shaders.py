"""Write every shader of rom/shader_ps3.farc as the microcode the GPU is given, so
`MyGameRecomp.exe --prepare-shaders <dir>` can compile them all before the first
song (no freeze the first time a shader is met).

The archive is a SEGA FARC (flags 6: each entry AES-128-ECB encrypted, then gzip),
each entry a Cg binary (.fp fragment / .vp vertex program).
Output, one file per program:
  fp_<name>.bin : u32 LE shader-control word, then the ucode bytes as the game
                  copies them into memory.
  vp_<name>.bin : the ucode as 32-bit little-endian words, as the RSX state
                  stores the TRANSFORM_PROGRAM upload.
Usage: extract_shaders.py <shader_ps3.farc> <out dir>
"""
import os
import struct
import sys
import zlib

from Crypto.Cipher import AES

KEY = b'project_diva.bin'
GZIP = bytes([0x1F, 0x8B])
CTRL_32BIT_EXPORTS = 0x40   # CELL_GCM_SHADER_CONTROL_32_BITS_EXPORTS
CTRL_DEPTH_EXPORT = 0x0E


def entries(d):
    if d[:4] != b'FARC':
        raise SystemExit('not a FARC archive')
    end = 8 + struct.unpack('>I', d[4:8])[0]
    pos = 0x1C
    while pos < end:
        z = d.index(b'\0', pos)
        name = d[pos:z].decode()
        off, csz, size = struct.unpack('>III', d[z + 1:z + 13])
        pos = z + 13
        yield name, off, csz, size


def unpack(d, off, csz, size, aes):
    dec = aes.decrypt(d[off:off + ((csz + 15) & ~15)])
    raw = zlib.decompress(dec[:csz], 31) if dec[:2] == GZIP else dec[:size]
    if len(raw) != size:
        raise ValueError('size %d, expected %d' % (len(raw), size))
    return raw


def convert(raw, kind):
    """(ctrl, ucode) of one Cg binary program."""
    if len(raw) < 32:
        raise ValueError('empty program')
    _prof, _rev, total, _pc, _pa, prog, usz, uoff = struct.unpack('>8I', raw[:32])
    if total != len(raw) or uoff + usz > len(raw):
        raise ValueError('bad Cg binary header')
    ucode = raw[uoff:uoff + usz]
    if kind == 'fp':
        # CgBinaryFragmentProgram: ..., registerCount, outputFromH0, depthReplace (bytes 18-20)
        h0, depth = raw[prog + 19], raw[prog + 20]
        ctrl = (0 if h0 else CTRL_32BIT_EXPORTS) | (CTRL_DEPTH_EXPORT if depth else 0)
        return struct.pack('<I', ctrl) + ucode
    words = struct.unpack('>%dI' % (usz // 4), ucode[:usz & ~3])
    return struct.pack('<%dI' % len(words), *words)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    d = open(sys.argv[1], 'rb').read()
    out = sys.argv[2]
    os.makedirs(out, exist_ok=True)
    aes = AES.new(KEY, AES.MODE_ECB)
    n = {'fp': 0, 'vp': 0}
    bad = 0
    for name, off, csz, size in entries(d):
        kind = name.rsplit('.', 1)[-1]
        if kind not in n:
            continue
        try:
            blob = convert(unpack(d, off, csz, size, aes), kind)
        except ValueError as e:
            print('skipped %s: %s' % (name, e))
            bad += 1
            continue
        with open(os.path.join(out, '%s_%s.bin' % (kind, name[:-3])), 'wb') as f:
            f.write(blob)
        n[kind] += 1
    print('%d fragment and %d vertex programs, %d skipped' % (n['fp'], n['vp'], bad))
    assert n['fp'] > 0 and n['vp'] > 0, 'no shader found'


if __name__ == '__main__':
    main()
