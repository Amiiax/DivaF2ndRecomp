"""Larger (2x) copies of the game's textures for the HD textures option.

Reads every texture set (TXP) inside rom/data.psarc's FARC archives, enlarges
the colour ones with Real-ESRGAN on the graphics card and writes them as BC3
DDS files with a full mip chain to hd_textures/<key>.dds. The port replaces a
texture the moment it uploads one whose key (rsx_d3d12_backend.c, hd_key)
names a file there. Nothing of the game leaves this PC: the copies are
made from the player's own files.

Usage: python tools/hd_textures.py [--root .] [--what ui|all] [--max 1024]
       python tools/hd_textures.py --list   (count what would be enlarged)
"""
import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import time
import urllib.request
import zipfile
import zlib
from pathlib import Path

from Crypto.Cipher import AES

UPSCALER = {
    "name": "Real-ESRGAN ncnn Vulkan 0.2.5.0",
    "url": "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip",
    "sha256": "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d",
}
TEXCONV = {
    "name": "texconv (DirectXTex may2026)",
    "url": "https://github.com/microsoft/DirectXTex/releases/download/may2026/texconv.exe",
    "sha256": "dcfdec10244e02cf5037fba089c55fb7e1326b1c8181742d77d15fa5cb5eef06",
}
MODEL = "realesr-animevideov3"   # drawn / anime art, x2
# Real-ESRGAN ncnn loses the graphics card (vkQueueSubmit failed -4, then every
# later picture of the run comes out black or noisy) on a tile under about 12
# pixels a side. Tiles are 200 pixels, and a side whose last tile would be
# under 16 is padded with copies of its edge, then cropped after.
TILE = 200
# The x2 model (realesr-animevideov3-x2) loses an RTX 4070 on its first tile,
# every time; the x4 one runs. Enlarged 4x, then brought down to 2x by texconv.
RUN_SCALE = 4
PADDED_SIDE = 16
FARC_KEY = b"project_diva.bin"
# No console window, and below normal priority: the PC stays usable meanwhile.
HIDDEN = 0x08000000 | 0x00004000 if sys.platform == "win32" else 0
# texconv compresses on the CPU at idle priority: on the graphics card (its
# default) it made YouTube stutter for the whole compression.
GENTLE = 0x08000000 | 0x00000040 if sys.platform == "win32" else 0
# Real-ESRGAN needs the graphics card: it works WORK_S, then is paused for
# REST_S, so the rest of the PC (video, browser, the game) keeps its share.
WORK_S, REST_S = 0.75, 0.25


def pause(proc, paused):
    """Suspend or resume a whole process (Windows)."""
    if sys.platform != "win32":
        return
    import ctypes
    fn = ctypes.windll.ntdll.NtSuspendProcess if paused else ctypes.windll.ntdll.NtResumeProcess
    fn(ctypes.c_void_p(int(proc._handle)))
# Capture and overlay programs (Medal, OBS, Steam, Epic) hook every Vulkan
# program as if it were a game; Medal's hook made Real-ESRGAN lose the graphics
# card on its first picture. Real-ESRGAN runs without any of them.
NO_HOOKS = dict(os.environ, VK_LOADER_LAYERS_DISABLE="~implicit~",
                DISABLE_VULKAN_MEDAL_CAPTURE_V2="1", DISABLE_VULKAN_OBS_CAPTURE="1",
                DISABLE_VK_LAYER_VALVE_steam_overlay_1="1", DISABLE_VK_LAYER_VALVE_steam_fossilize_1="1")
GPU_LOST = ("The graphics card stopped responding while enlarging (its driver was reset). "
            "Nothing more was sent to it. Restart the PC (or update the graphics driver) and try again.")

# TXP texture formats -> (DXGI format, block bytes or 0, bytes per texel)
# DXGI: 28 R8G8B8A8_UNORM, 71 BC1, 74 BC2, 77 BC3.
FORMATS = {
    2: (28, 0, 4),   # RGBA8
    6: (71, 8, 0),   # DXT1
    7: (71, 8, 0),   # DXT1a
    8: (74, 16, 0),  # DXT3
    9: (77, 16, 0),  # DXT5
}


# --------------------------------------------------------------------------
# The key: must match hd_key() in rsx_d3d12_backend.c. CRC-32 and Adler-32 of
# the texture's level 0 as uploaded (rows of blocks for BC, rows of R,G,B,A
# texels otherwise), then its size and DXGI format.
# --------------------------------------------------------------------------
def hd_key(data, w, h, dxgi):
    return f"{zlib.crc32(data):08x}{zlib.adler32(data):08x}_{w}x{h}_{dxgi}"


# --------------------------------------------------------------------------
# Archives
# --------------------------------------------------------------------------
def psarc_files(path):
    f = open(path, "rb")
    magic, _ver, comp, toclen, esz, n, bsz, _flags = struct.unpack(">4sI4sIIIII", f.read(32))
    if magic != b"PSAR":
        raise SystemExit(f"{path} is not a PSARC archive")
    toc = f.read(toclen - 32)
    ents = []
    for i in range(n):
        e = toc[i * esz:(i + 1) * esz]
        ents.append((struct.unpack(">I", e[16:20])[0], int.from_bytes(e[20:25], "big"),
                     int.from_bytes(e[25:30], "big")))
    bw = 2 if bsz <= 0x10000 else 3 if bsz <= 0x1000000 else 4
    rest = toc[n * esz:]
    blocks = [int.from_bytes(rest[i:i + bw], "big") for i in range(0, len(rest) - bw + 1, bw)]

    def read(ent):
        blk, size, off = ent
        out = bytearray()
        f.seek(off)
        while len(out) < size:
            z = blocks[blk]
            blk += 1
            chunk = f.read(z if z else bsz)
            if z == 0 or (len(chunk) == min(bsz, size - len(out)) and chunk[:2] not in
                          (b"\x78\xda", b"\x78\x9c", b"\x78\x01", b"\x78\x5e")):
                out += chunk
            else:
                out += zlib.decompress(chunk)
        return bytes(out[:size])

    names = read(ents[0]).decode("utf-8", "replace").split("\n")
    return [(name.lstrip("/"), ent) for name, ent in zip(names, ents[1:])], read


def farc_entries(d, aes):
    """(name, bytes) of a FARC / FArC / FArc archive."""
    magic = d[:4]
    if magic not in (b"FARC", b"FArC", b"FArc"):
        return
    end = 8 + struct.unpack(">I", d[4:8])[0]
    pos = 0x1C if magic == b"FARC" else 0x0C
    while pos < end:
        z = d.index(b"\0", pos)
        name = d[pos:z].decode("ascii", "replace")
        if magic == b"FArc":
            off, size = struct.unpack(">II", d[z + 1:z + 9])
            csz, pos = size, z + 9
        else:
            off, csz, size = struct.unpack(">III", d[z + 1:z + 13])
            pos = z + 13
        try:
            if magic == b"FARC":
                raw = aes.decrypt(d[off:off + ((csz + 15) & ~15)])
                raw = zlib.decompress(raw[:csz], 31) if raw[:2] == b"\x1f\x8b" else raw[:size]
            elif magic == b"FArC":
                raw = zlib.decompress(d[off:off + csz], 31)
            else:
                raw = d[off:off + size]
        except (zlib.error, ValueError):
            continue
        yield name, raw


def textures(blob):
    """Level 0 of every 2D texture of every TXP set in blob:
    (w, h, txp format, data, big-endian). Sprite sets are big-endian (b"\x03PXT"),
    object texture sets (.txd) little-endian (b"TXP\x03")."""
    for magic, e in ((b"\x03PXT", ">"), (b"TXP\x03", "<")):
        tex, mip = (b"\x04PXT", b"\x02PXT") if e == ">" else (b"TXP\x04", b"TXP\x02")
        at = blob.find(magic)
        while at >= 0:
            try:
                count = struct.unpack(e + "I", blob[at + 4:at + 8])[0]
                for i in range(count if 0 < count < 4096 else 0):
                    t = at + struct.unpack(e + "I", blob[at + 12 + 4 * i:at + 16 + 4 * i])[0]
                    if blob[t:t + 4] != tex:
                        continue
                    info = struct.unpack(e + "I", blob[t + 8:t + 12])[0]
                    if (info >> 8) & 0xFF != 1:      # array size: 6 = cube map, left out
                        continue
                    m = t + struct.unpack(e + "I", blob[t + 12:t + 16])[0]
                    if blob[m:m + 4] != mip:
                        continue
                    w, h, fmt, _idx, size = struct.unpack(e + "5I", blob[m + 4:m + 24])
                    yield w, h, fmt, blob[m + 24:m + 24 + size], e == ">"
            except (struct.error, IndexError):
                pass
            at = blob.find(magic, at + 4)


def upload_bytes(w, h, fmt, data, big):
    """The level-0 bytes as the port uploads them, or None if unsupported.
    Big-endian sets store RGBA8 texels as A,R,G,B; the port uploads R,G,B,A."""
    spec = FORMATS.get(fmt)
    if not spec:
        return None
    dxgi, block, bpp = spec
    need = ((w + 3) // 4) * ((h + 3) // 4) * block if block else w * h * bpp
    if len(data) < need:
        return None
    data = data[:need]
    if bpp == 4 and big:
        rgba = bytearray(need)
        for j in range(4):
            rgba[j::4] = data[(j + 1) % 4::4]
        data = bytes(rgba)
    return dxgi, data


def collect(root, what, largest):
    """{key: (w, h, dxgi, bytes, source name)} of the textures to enlarge."""
    files, read = psarc_files(root / "game" / "PS3_GAME" / "USRDIR" / "rom" / "data.psarc")
    aes = AES.new(FARC_KEY, AES.MODE_ECB)
    found = {}
    for name, ent in files:
        if not name.endswith(".farc"):
            continue
        base = os.path.basename(name)
        if what == "ui" and not base.startswith("spr_"):
            continue
        for inner, raw in farc_entries(read(ent), aes):
            for w, h, fmt, data, big in textures(raw):
                if w < 8 or h < 8 or max(w, h) > largest:
                    continue
                up = upload_bytes(w, h, fmt, data, big)
                if not up:
                    continue
                dxgi, payload = up
                found.setdefault(hd_key(payload, w, h, dxgi), (w, h, dxgi, payload, f"{base}/{inner}"))
    return found


# --------------------------------------------------------------------------
# PNG (texconv writes RGBA PNG; Real-ESRGAN reads and writes PNG)
# --------------------------------------------------------------------------
CHANNELS = {0: 1, 2: 3, 4: 2, 6: 4}


def png_rows(path):
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG file")
    at, header, packed = 8, None, []
    while at < len(data):
        length, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + length]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            packed.append(body)
        elif kind == b"IEND":
            break
        at += 12 + length
    if not header or header[2] != 8 or header[3] not in CHANNELS or header[6] != 0:
        raise ValueError("unsupported PNG layout")
    return header[0], header[1], CHANNELS[header[3]], zlib.decompress(b"".join(packed))


def is_blank(path):
    try:
        w, h, ch, raw = png_rows(path)
    except (OSError, ValueError, zlib.error):
        return True
    stride = w * ch + 1
    return not any(raw[r * stride + 1:(r + 1) * stride].strip(b"\0") for r in range(h))


def read_png(path):
    """(w, h, RGBA bytes)."""
    w, h, ch, raw = png_rows(path)
    stride = w * ch
    px = bytearray(stride * h)
    prev = bytearray(stride)
    for r in range(h):
        kind = raw[r * (stride + 1)]
        line = bytearray(raw[r * (stride + 1) + 1:(r + 1) * (stride + 1)])
        if kind == 1:
            for i in range(ch, stride):
                line[i] = (line[i] + line[i - ch]) & 255
        elif kind == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif kind == 3:
            for i in range(stride):
                line[i] = (line[i] + ((line[i - ch] if i >= ch else 0) + prev[i]) // 2) & 255
        elif kind == 4:
            for i in range(stride):
                a = line[i - ch] if i >= ch else 0
                b = prev[i]
                c = prev[i - ch] if i >= ch else 0
                g = a + b - c
                pa, pb, pc = abs(g - a), abs(g - b), abs(g - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        px[r * stride:(r + 1) * stride] = line
        prev = line
    if ch == 4:
        return w, h, px
    n = w * h
    out = bytearray(n * 4)
    if ch == 3:
        out[0::4], out[1::4], out[2::4] = px[0::3], px[1::3], px[2::3]
        out[3::4] = b"\xff" * n
    elif ch == 2:
        out[0::4] = out[1::4] = out[2::4] = px[0::2]
        out[3::4] = px[1::2]
    else:
        out[0::4] = out[1::4] = out[2::4] = px
        out[3::4] = b"\xff" * n
    return w, h, out


def write_png(path, w, h, rgba):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rows = b"".join(b"\0" + rgba[r * w * 4:(r + 1) * w * 4] for r in range(h))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def safe_side(side):
    rest = side % TILE
    return side if rest == 0 or rest >= PADDED_SIDE else side + PADDED_SIDE - rest


def key_size(key):
    w, h = key.split("_")[1].split("x")
    return int(w), int(h)


def pad_png(path):
    """Pad a picture whose last tile would be too small. True if padded."""
    w, h = key_size(path.stem)
    W, H = safe_side(w), safe_side(h)
    if (W, H) == (w, h):
        return False
    _, _, px = read_png(path)
    rows = []
    for r in range(h):
        line = px[r * w * 4:(r + 1) * w * 4]
        rows.append(line + line[-4:] * (W - w))
    rows += [rows[-1]] * (H - h)
    write_png(path, W, H, b"".join(rows))
    return True


def crop_png(path, w, h):
    W, H, px = read_png(path)
    write_png(path, w, h, b"".join(px[r * W * 4:r * W * 4 + w * 4] for r in range(h)))


# --------------------------------------------------------------------------
# DDS
# --------------------------------------------------------------------------
def write_dds(path, w, h, dxgi, data):
    """A DX10 DDS holding one level."""
    block = dxgi in (71, 74, 77)
    pitch = ((w + 3) // 4) * (8 if dxgi == 71 else 16) if block else w * 4
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | (0x80000 if block else 0x8)
    head = struct.pack("<4sIIIIIII44x", b"DDS ", 124, flags, h, w, pitch, 0, 1)
    pf = struct.pack("<II4s20x", 32, 0x4, b"DX10")
    caps = struct.pack("<IIII4x", 0x1000, 0, 0, 0)
    dx10 = struct.pack("<IIIII", dxgi, 3, 0, 1, 0)
    path.write_bytes(head + pf + caps + dx10 + bytes(data))


# --------------------------------------------------------------------------
# Tools
# --------------------------------------------------------------------------
def fetch(spec, folder, exe, unzip):
    marker = folder / ".ready"
    try:
        if marker.read_text() == spec["sha256"] and (folder / exe).is_file():
            return folder / exe
    except OSError:
        pass
    folder.mkdir(parents=True, exist_ok=True)
    target = folder / ("download.zip" if unzip else exe)
    print(f"Downloading {spec['name']}...", flush=True)
    with urllib.request.urlopen(spec["url"], timeout=60) as r, open(target, "wb") as f:
        shutil.copyfileobj(r, f)
    digest = hashlib.sha256(target.read_bytes()).hexdigest()
    if digest != spec["sha256"]:
        target.unlink()
        raise SystemExit(f"{spec['name']} did not download correctly (checksum {digest}). Try again.")
    if unzip:
        with zipfile.ZipFile(target) as z:
            for name in z.namelist():
                if name.endswith((".exe", ".dll")) or name.startswith("models/"):
                    z.extract(name, folder)
        target.unlink()
    marker.write_text(spec["sha256"])
    return folder / exe


def run(cmd, cwd=None, log=None):
    r = subprocess.run([str(c) for c in cmd], cwd=cwd, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, creationflags=HIDDEN)
    if log is not None:
        log.write(r.stdout.decode("utf-8", "replace"))
    return r.returncode


def step(stage, done, total):
    """A line the game's F1 menu reads to show the progress."""
    print(f"@progress {stage} {done} {total}", flush=True)


def watch(proc, count, stage, total, lost=lambda: False, gentle=False):
    shown = -1
    while proc.poll() is None:
        if lost():
            proc.kill()
            proc.wait()
            raise SystemExit(GPU_LOST)
        made = count()
        if made != shown:
            print(f"{made}/{total}", flush=True)
            step(stage, made, total)
            shown = made
        if gentle:
            time.sleep(WORK_S)
            pause(proc, True)
            time.sleep(REST_S)
            pause(proc, False)
        else:
            time.sleep(0.5)
    if lost():
        raise SystemExit(GPU_LOST)
    step(stage, total, total)


def enlarge(esr, src, dst, count, stage, total, work):
    """Real-ESRGAN on a file or a folder. A lost device ("vkQueueSubmit failed
    -4", "vkWaitForFences failed -4") stops everything at once: the tool used
    to go on, and the driver was reset for every picture left, freezing the PC."""
    errors = work / "esr.log"
    with open(errors, "w", encoding="utf-8") as err:
        proc = subprocess.Popen([str(esr), "-i", str(src), "-o", str(dst), "-n", MODEL, "-s", str(RUN_SCALE),
                                 "-t", str(TILE), "-j", "1:1:1", "-f", "png"],
                                cwd=esr.parent, stdout=subprocess.DEVNULL, stderr=err,
                                creationflags=HIDDEN, env=NO_HOOKS)

        def lost():
            try:
                return "failed -4" in errors.read_text(encoding="utf-8", errors="replace")
            except OSError:
                return False
        watch(proc, count, stage, total, lost, gentle=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--root", default=".", help="the port's folder (holding game\\ and hd_textures\\)")
    ap.add_argument("--what", choices=("ui", "all"), default="all",
                    help="ui: the 2D sprites (menus, notes, text) only; all: also the 3D textures")
    ap.add_argument("--max", type=int, default=1024, help="largest side enlarged (default 1024 -> 2048)")
    ap.add_argument("--list", action="store_true", help="only count the textures")
    ap.add_argument("--again", action="store_true", help="also redo textures already enlarged")
    ap.add_argument("--only", help="a file of keys (or a folder of <key>.dds, as PS3_HD_DUMP writes): only those")
    o = ap.parse_args()
    root = Path(o.root).resolve()
    out = root / "hd_textures"
    t0 = time.time()
    print("Reading the game's textures...", flush=True)
    step("reading", 0, 0)
    found = collect(root, o.what, o.max)
    if o.only:
        src = Path(o.only)
        keys = ({f.stem for f in src.glob("*.dds")} if src.is_dir()
                else {l.split()[0] for l in src.read_text().splitlines() if l.strip()})
        found = {k: v for k, v in found.items() if k in keys}
    done = {p.stem for p in out.glob("*.dds")} if out.is_dir() and not o.again else set()
    todo = {k: v for k, v in found.items() if k not in done}
    print(f"{len(found)} textures ({len(found) - len(todo)} already enlarged), "
          f"read in {time.time() - t0:.0f} s.", flush=True)
    if o.list or not todo:
        return 0
    if sys.platform != "win32":
        raise SystemExit("This tool only runs on Windows.")
    step("downloading", 0, 0)
    esr = fetch(UPSCALER, root / "toolchain" / "realesrgan", "realesrgan-ncnn-vulkan.exe", True)
    texconv = fetch(TEXCONV, root / "toolchain" / "texconv", "texconv.exe", False)
    out.mkdir(exist_ok=True)
    already = sum(1 for k in todo if (out / f"{k}.dds").is_file())
    work = root / "hd_textures.work"
    shutil.rmtree(work, ignore_errors=True)
    src, png, big = work / "src", work / "png", work / "big"
    for d in (src, png, big):
        d.mkdir(parents=True)
    log = open(work / "log.txt", "w", encoding="utf-8")
    try:
        for k, (w, h, dxgi, data, _name) in todo.items():
            write_dds(src / f"{k}.dds", w, h, dxgi, data)
        print(f"Decoding {len(todo)} textures...", flush=True)
        step("decoding", 0, len(todo))
        # texconv expands the wildcard itself (a file list would overflow the command line).
        run([texconv, "-nologo", "-y", "-ft", "png", "-f", "R8G8B8A8_UNORM", "-o", png,
             "-r", str(src / "*.dds")], log=log)
        shutil.rmtree(src, ignore_errors=True)
        padded = set()
        for f in list(png.glob("*.png")):
            if is_blank(f):              # fully transparent: nothing to enlarge
                f.unlink()
            elif pad_png(f):
                padded.add(f.stem)
        n = len(list(png.glob("*.png")))
        print(f"Enlarging {n} textures 2x with {MODEL} on the graphics card...", flush=True)
        enlarge(esr, png, big, lambda: sum(1 for _ in big.glob("*.png")), "enlarging", n, work)
        # A picture that came out empty is redone on its own (one bad tile spoils the rest of a run).
        redo = [f for f in png.glob("*.png") if is_blank(big / f.name)]
        if redo:
            print(f"Redoing {len(redo)} textures that came out empty...", flush=True)
            for i, f in enumerate(redo):
                step("redoing", i, len(redo))
                enlarge(esr, f, big / f.name, lambda: i, "redoing", len(redo), work)
                if is_blank(big / f.name):
                    (big / f.name).unlink(missing_ok=True)
        # Sorted by size: texconv brings each group from 4x down to 2x while it compresses.
        for f in list(big.glob("*.png")):
            w, h = key_size(f.stem)
            if f.stem in padded:
                crop_png(f, w * RUN_SCALE, h * RUN_SCALE)
            group = big / f"{w}x{h}"
            group.mkdir(exist_ok=True)
            f.replace(group / f.name)
        m = sum(1 for _ in big.rglob("*.png"))
        print(f"Compressing {m} textures (BC3, mipmaps)...", flush=True)
        for group in sorted(p for p in big.iterdir() if p.is_dir()):
            w, h = (int(v) for v in group.name.split("x"))
            # --ignore-srgb: Real-ESRGAN's PNG files are marked sRGB, and texconv
            # turned them to linear for the UNORM target (198 -> 144, 24 -> 2):
            # the title logo came out dark blue and maroon instead of cyan and grey.
            # -sepalpha: the resize and the mips otherwise drop the colour of
            # texels whose alpha is 0, and the game's sprites keep colour there
            # (the logo atlas: its letters came out hollow).
            proc = subprocess.Popen([str(texconv), "-nologo", "-y", "--ignore-srgb", "-sepalpha",
                                     "-nogpu", "-dx10", "-f", "BC3_UNORM", "-m", "0",
                                     "-w", str(w * 2), "-h", str(h * 2), "-if", "BOX", "-o", str(out),
                                     str(group / "*.png")], stdout=log, stderr=subprocess.STDOUT,
                                    creationflags=GENTLE)
            watch(proc, lambda: sum(1 for k in todo if (out / f"{k}.dds").is_file()) - already, "compressing", m)
        made = sum(1 for k in todo if (out / f"{k}.dds").is_file())
    finally:
        log.close()
    shutil.rmtree(work, ignore_errors=True)
    print(f"{made} larger textures in {out} ({time.time() - t0:.0f} s). "
          "Turn on 'HD textures' in the F1 menu and start the game again.", flush=True)
    return 0 if made else 1


if __name__ == "__main__":
    sys.exit(main())
