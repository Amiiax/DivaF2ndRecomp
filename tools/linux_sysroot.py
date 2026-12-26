"""Debian 12 development files (headers and libraries) to build the Linux version from Windows.

    python tools/linux_sysroot.py [<folder>]        default: ext/linux-sysroot, about 440 MB

Used by port/cmake/linux-cross.cmake. Every package is checked against the SHA-256 of
Debian's index, itself read over HTTPS. Symbolic links become copies: Windows only lets an
administrator create them.
"""
import concurrent.futures
import hashlib
import io
import lzma
import pathlib
import posixpath
import re
import shutil
import sys
import tarfile
import urllib.request

MIRROR = "https://deb.debian.org/debian/"
WANTED = ["libc6-dev", "libstdc++-12-dev", "libgcc-12-dev", "libsdl2-dev", "libpango1.0-dev", "libgcc-s1"]
# Programs and services the libraries depend on, of no use to link against.
SKIP = re.compile(r"^(debconf|dpkg|tar|perl|python3|install-info|gcc|cpp|binutils|libc-bin|libc-l10n|locales|init"
                  r"|systemd|udev|adduser|sensible|ucf|media-types|libllvm|mesa|libgl1-mesa-dri|dbus|pkg)")
KEEP = re.compile(r"(usr/(include|lib|share/pkgconfig)|lib|lib64)(/|$)")


def get(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "sysroot/1"}), timeout=60).read()


def packages():
    index = lzma.decompress(get(MIRROR + "dists/bookworm/main/binary-amd64/Packages.xz")).decode()
    known = {}
    for entry in index.split("\n\n"):
        fields = dict(re.findall(r"^(Package|Filename|SHA256|Depends): (.*)$", entry, re.M))
        if fields:
            known[fields["Package"]] = fields
    todo, chosen = list(WANTED), {}
    while todo:
        name = todo.pop()
        if name in chosen or name not in known or (name not in WANTED and SKIP.match(name)):
            continue
        chosen[name] = known[name]
        todo += [re.split(r"[ (:|]", d.strip())[0] for d in known[name].get("Depends", "").split(",")]
    return chosen.values()


def fetch(package):
    data = get(MIRROR + package["Filename"])
    if hashlib.sha256(data).hexdigest() != package["SHA256"]:
        sys.exit(f"{package['Package']}: wrong SHA-256")
    return data


def unpack(deb, out, links):
    """A .deb is an ar archive; its files are in the member data.tar.*"""
    at = 8
    while at < len(deb):
        name, size = deb[at:at + 16].decode().strip(" /"), int(deb[at + 48:at + 58])
        body = deb[at + 60:at + 60 + size]
        at += 60 + size + (size & 1)
        if not name.startswith("data.tar"):
            continue
        tar = tarfile.open(fileobj=io.BytesIO(body))
        for m in tar:
            path = posixpath.normpath(m.name)
            if not KEEP.match(path) or "/gconv/" in path or ":" in path:   # also drops ../
                continue
            if m.issym():
                target = m.linkname if m.linkname.startswith("/") else posixpath.join(posixpath.dirname(path), m.linkname)
                links[path] = posixpath.normpath(target.lstrip("/"))
            elif m.islnk():
                links[path] = posixpath.normpath(m.linkname)
            elif m.isfile():
                (out / path).parent.mkdir(parents=True, exist_ok=True)
                (out / path).write_bytes(tar.extractfile(m).read())


def copy_links(out, links):
    for _ in range(6):   # links to links
        for path, target in list(links.items()):
            src, dst = out / target, out / path
            if src.is_file():
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(src, dst)
            elif src.is_dir():
                if not dst.exists():
                    shutil.copytree(src, dst)
            else:
                continue
            del links[path]


if __name__ == "__main__":
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).parent.parent / "ext/linux-sysroot"
    chosen, links = list(packages()), {}
    print(len(chosen), "packages")
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        for deb in pool.map(fetch, chosen):
            unpack(deb, out, links)
    copy_links(out, links)
    (out / "usr/bin").mkdir(parents=True, exist_ok=True)   # SDL2's CMake files want the folder to exist
    for needed in ("usr/include/SDL2/SDL.h", "usr/lib/x86_64-linux-gnu/libSDL2.so",
                   "usr/include/pango-1.0/pango/pangocairo.h", "usr/lib/x86_64-linux-gnu/libc.so"):
        if not (out / needed).is_file():
            sys.exit(f"{needed} is missing")
    print("ready:", out)
