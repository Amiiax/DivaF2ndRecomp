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


if __name__ == "__main__":
    main()
