"""Resolve unnamed import NIDs by hashing every identifier found in RPCS3's module sources.

Usage: python resolve_nids.py <prx_stubs.txt> <rpcs3 Modules dir> [more dirs...]
Prints "module  NID  name" for each nid_0x... line it can resolve.
"""
import hashlib
import pathlib
import re
import sys

SUFFIX = bytes([0x67, 0x59, 0x65, 0x99, 0x04, 0x25, 0x04, 0x90,
                0x56, 0x64, 0x27, 0x49, 0x94, 0x89, 0x74, 0x1A])


def nid(name: str) -> int:
    return int.from_bytes(hashlib.sha1(name.encode() + SUFFIX).digest()[:4], "little")


def main() -> None:
    stubs = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace")
    wanted = {}
    module = "?"
    for line in stubs.splitlines():
        m = re.match(r"\[(\S+)\]", line.strip())
        if m:
            module = m.group(1)
            continue
        m = re.search(r"0x([0-9A-Fa-f]{8})\s+nid_0x", line)
        if m:
            wanted[int(m.group(1), 16)] = module

    names = set()
    for d in sys.argv[2:]:
        for f in pathlib.Path(d).rglob("*.[ch]*"):
            names.update(re.findall(r"\b[A-Za-z_][A-Za-z0-9_]{3,}\b", f.read_text(encoding="utf-8", errors="replace")))

    table = {nid(n): n for n in names}
    found = 0
    for v, mod in sorted(wanted.items(), key=lambda kv: kv[1]):
        name = table.get(v)
        if name:
            found += 1
        print(f"{mod:22} 0x{v:08X}  {name or '-'}")
    print(f"resolved {found}/{len(wanted)}")


if __name__ == "__main__":
    main()
