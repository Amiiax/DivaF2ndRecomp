"""Disassemble the decrypted EBOOT.elf (PPC64 BE) with capstone.
Usage: ppcdis.py <hex addr> [count]   |   ppcdis.py -f <hex addr>  (until blr)
       ppcdis.py -x <hex addr> [len]  (hex dump)   |   ppcdis.py -r <hex target> (find bl/b/ref to target)"""
import sys, struct
from capstone import Cs, CS_ARCH_PPC, CS_MODE_64, CS_MODE_BIG_ENDIAN
ELF = r"game/PS3_GAME/USRDIR/EBOOT.elf"
data = open(ELF, 'rb').read()
phoff, = struct.unpack_from('>Q', data, 0x20); phnum, = struct.unpack_from('>H', data, 0x38)
segs = []
for i in range(phnum):
    t, f, off, va, pa, fs, ms, al = struct.unpack_from('>IIQQQQQQ', data, phoff + i * 56)
    if t == 1: segs.append((va, off, fs))
def rd(a, n):
    for va, off, fs in segs:
        if va <= a < va + fs: return data[off + a - va: off + a - va + n]
    return b'\0' * n
md = Cs(CS_ARCH_PPC, CS_MODE_64 | CS_MODE_BIG_ENDIAN)
def dis(a, n, stop=False):
    for k in range(n):
        w = rd(a, 4); ins = list(md.disasm(w, a))
        s = f"{ins[0].mnemonic} {ins[0].op_str}" if ins else f".word 0x{w.hex()}"
        print(f"{a:08X}: {s}")
        if stop and s.strip() == 'blr': return
        a += 4
a = sys.argv
if a[1] == '-f': dis(int(a[2], 16), 4000, True)
elif a[1] == '-x':
    st = int(a[2], 16); ln = int(a[3], 16) if len(a) > 3 else 0x40
    for p in range(st, st + ln, 16): print(f"{p:08X}: {rd(p,16).hex(' ')}")
elif a[1] == '-r':
    tgt = int(a[2], 16)
    for va, off, fs in segs:
        for p in range(0, fs - 3, 4):
            w, = struct.unpack_from('>I', data, off + p); op = w >> 26; ad = va + p
            if op == 18:
                li = w & 0x03FFFFFC
                if li & 0x02000000: li -= 0x04000000
                d = li if (w & 2) else ad + li
                if d == tgt: print(f"{ad:08X}: {'bl' if w & 1 else 'b'}")
            elif w == tgt and va >= 0xA20000: print(f"{ad:08X}: .long ref (data)")
else: dis(int(a[1], 16), int(a[2]) if len(a) > 2 else 40)
