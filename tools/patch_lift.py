"""Post-process the game's lifted sources in port/recompiled/.

Renames the definitions of the functions the port overrides to <name>_lifted,
so port/game_hooks.cpp can define <name> (called by every direct call and
registered for indirect ones through the function table) and still reach the
original body. Idempotent: run after every ppu_lifter.py run.

Usage: python tools/patch_lift.py
"""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parent.parent
RECOMP = ROOT / "port" / "recompiled"

# Keep in sync with port/game_hooks.cpp.
HOOKS = [
    "func_00682F30",  # game fatal error: fputs(msg1), fputs(msg2), abort()
    "func_0037A46C",  # movie player: pick the picture to show at a time (trace)
    "func_003772E0",  # movie clock: add a timeline entry (trace)
    "func_003776E0",  # movie clock: update from "now" (trace)
    "func_00376E44",  # movie renderer: gates for picking a picture (trace)
    "func_006AF174",  # frame limiter: 60 fps keeps the RSX at most a frame behind
    "func_0046DAC0",  # motion speed: 60 fps halves the 30 fps default (2.0)
    "func_0029BC24",  # 2D (AET) manager update (trace, DIVA_AET_TRACE)
    "func_0029C368",  # 2D (AET) time step: 60 fps skips loop ends 30 fps never shows
    "func_0047A9A0",  # motion speed set-and-apply (trace, DIVA_MOTION_TRACE)
    "func_0047A980",  # requested motion speed (trace, DIVA_MOTION_TRACE)
    "func_005CDF98",  # start-up logos: skip them (options menu)
    "func_000D03D4",  # DIVA Room birthdays: the player's date (options menu)
    "func_000964A0",  # credits Ctrl: half steps at 60 fps
    "func_00055878",  # task step (Ctrl): DIVA Room logic at 30 Hz at 60 fps
    "func_00315EC8",  # reads a picture back from the GPU (photos)
    "func_00028B50",  # live shows: the audience's beat (options menu)
    "func_0034F628",  # raw pad read: on the DIVA Room's 30 Hz frames only
    "func_000422AC",  # frame count, for the DIVA Room's countdown only
    "func_0034D308",  # held buttons: repeat delays count 30 fps frames
    "func_001C8750",  # Edit mode's timeline under the stick, at 30 Hz
    "func_001E91F0",  # Edit mode's pair of values under the stick, at 30 Hz
    "func_00181528",  # Edit mode's camera under the stick, at 30 Hz
    "func_00440630",  # star notes: the flick's speed, over 1/30 s
    "func_004425A8",  # judges a note: DIVA_TEST_AUTOPLAY plays it
    "func_002A74CC",  # 2D (AET) object creation: the depth of the clip's veil
    "func_002DA7D8",  # screen mask Ctrl: the clip's veil (options menu)
    "func_00119280",  # DIVA Room touch mode: the hand's step, scaled to the rate
]


def main():
    found = set()
    for src in sorted(RECOMP.glob("ppu_recomp_*.cpp")):
        text = src.read_text()
        changed = False
        for name in HOOKS:
            text, n = re.subn(rf"^void {name}\(ppu_context\* ctx\) {{",
                              f"void {name}_lifted(ppu_context* ctx) {{", text, flags=re.M)
            if n:
                found.add(name)
                changed = True
                print(f"{src.name}: {name} -> {name}_lifted")
        if changed:
            src.write_text(text)
    for name in HOOKS:
        if name not in found and not any(f"void {name}_lifted(" in p.read_text()
                                         for p in RECOMP.glob("ppu_recomp_*.cpp")):
            raise SystemExit(f"hook {name}: definition not found in {RECOMP}")


# 60 fps (RPCS3 patch "60 FPS" by Brolijah, BLUS31431). The frame limiter in
# func_006AF174 waits until the vblank count reaches last + 2 (4 x addic rX,rX,2
# at 0x6AF44C/0x6AF46C/0x6AF490/0x6AF4B4 after ld rX,-0x6B90(r30)). The step
# becomes g_diva_frame_step (port/game_hooks.cpp: 1 at 60 fps, 2 with DIVA_60FPS=0).
FPS_FUNC = "void func_006AF174_lifted(ppu_context* ctx) {"   # renamed by main()
FPS_DECL = "extern int g_diva_frame_step;  /* tools/patch_lift.py: 60 fps */\n"
FPS_LOAD = re.compile(r"(ctx->gpr\[(\d+)\] = vm_read64\(ctx->gpr\[30\] \+ -0x6B90\);\n"
                      r"\s*\{ uint64_t _a = ctx->gpr\[\2\]; uint64_t _r = _a \+ \(uint64_t\)\(int64_t\)\()2(\);)")


def patch_frame_step():
    for src in sorted(RECOMP.glob("ppu_recomp_*.cpp")):
        text = src.read_text()
        start = text.find(FPS_FUNC)
        if start < 0:
            continue
        if FPS_DECL in text:
            return
        end = text.find("\nvoid func_", start + 1)
        body, n = FPS_LOAD.subn(r"\1g_diva_frame_step\3", text[start:end])
        if n != 4:
            raise SystemExit(f"60 fps: expected 4 frame-limiter sites, found {n}")
        src.write_text(text[:start] + FPS_DECL + body + text[end:])
        print(f"{src.name}: func_006AF174 frame step -> g_diva_frame_step")
        return
    raise SystemExit("60 fps: func_006AF174 not found")


if __name__ == "__main__":
    main()
    patch_frame_step()
