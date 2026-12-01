"""Generate the hybrid-SPURS libsre lift into port/prx_libsre/ (never committed).

Input: the user's own decrypted firmware module (RPCS3 --installfw, then
rpcs3 --decrypt dev_flash/sys/external/libsre.sprx -> libsre.prx).

Usage: python tools/gen_libsre.py <libsre.prx>
Steps: relocate (lift_prx.py) -> import stubs as HLE calls -> lift to C ->
rename functions the port overrides -> embed the image.
"""
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOOLS = ROOT / "ext" / "ps3recomp" / "tools"
WORK = ROOT / "analysis" / "libsre"
OUT = ROOT / "port" / "prx_libsre"
BASE = "0x30000000"

# libsre functions the port replaces with its own host code (see
# port/prx_libsre_load.cpp). The lifted body is kept as <name>_lifted.
OVERRIDES = [
    "libsre_func_300125D8",  # _cellSpursSendSignal -> HLE task signal
    "libsre_func_3000AF2C",  # _spurs::attach_lv2_eq -> HLE cellSpursAttachLv2EventQueue
    "libsre_func_300127CC",  # LFQueue waiter signal (spurs|wid or taskset) -> HLE task signal
]

# libsre functions wrapped with an entry/exit log (r3..r6 in, r3 out) when the
# DIVA_LIBSRE_TRACE environment variable is set at run time.
TRACE = {
    "libsre_func_30017134": "_cellSpursLFQueueInitialize",
    "libsre_func_300171B8": "_cellSpursLFQueuePushBody",
    "libsre_func_300174F8": "cellSpursLFQueueAttachLv2EventQueue",
    "libsre_func_300178D8": "cellSpursLFQueueDetachLv2EventQueue",
    "libsre_func_300030B8": "_LFQueueGetPushPointer2",
    "libsre_func_300035C8": "_LFQueueCompletePushPointer2",
    "libsre_func_3000439C": "_LFQueueSendSignals",
    "libsre_func_300127CC": "_spursLFQueueSignal",
}

TRACE_WRAPPER = """
void {fn}(ppu_context* ctx) {{
    static int on = -1;
    if (on < 0) on = getenv("DIVA_LIBSRE_TRACE") ? 1 : 0;
    if (on) fprintf(stderr, "[libsre] {label}(r3=0x%llX r4=0x%llX r5=0x%llX r6=0x%llX) lr=0x%llX\\n",
        (unsigned long long)ctx->gpr[3], (unsigned long long)ctx->gpr[4],
        (unsigned long long)ctx->gpr[5], (unsigned long long)ctx->gpr[6], (unsigned long long)ctx->lr);
    const uint32_t q = (uint32_t)ctx->gpr[3];
    if (on && q) diva_dump_line("{label} in ", q);
    {fn}_traced(ctx);
    if (on) fprintf(stderr, "[libsre] {label} -> 0x%llX\\n", (unsigned long long)ctx->gpr[3]);
    if (on && q) diva_dump_line("{label} out", q);
}}
"""

SYSCALL_SHIM = """
static void diva_libsre_syscall(ppu_context* ctx) {
    static int on = -1;
    if (on < 0) on = getenv("DIVA_LIBSRE_TRACE") ? 1 : 0;
    const unsigned long long num = ctx->gpr[11], a0 = ctx->gpr[3], a1 = ctx->gpr[4], a2 = ctx->gpr[5];
    lv2_syscall(ctx);
    if (on) fprintf(stderr, "[libsre]   sc %llu(0x%llX, 0x%llX, 0x%llX) -> 0x%llX\\n",
                    num, a0, a1, a2, (unsigned long long)ctx->gpr[3]);
}
"""

DUMP_HELPER = """
static void diva_dump_line(const char* tag, uint32_t ea) {
    ea &= ~0x7Fu;
    fprintf(stderr, "[libsre]   %s line 0x%08X:", tag, ea);
    for (int i = 0; i < 128; i++) {
        if (i % 16 == 0) fprintf(stderr, "\\n[libsre]     +%02X:", i);
        fprintf(stderr, " %02X", vm_base[ea + i]);
    }
    fprintf(stderr, "\\n");
}
"""


def run(*args):
    print("+", " ".join(str(a) for a in args))
    subprocess.run([sys.executable, *map(str, args)], check=True)


def main():
    prx = pathlib.Path(sys.argv[1])
    WORK.mkdir(parents=True, exist_ok=True)
    run(TOOLS / "lift_prx.py", prx, "--base", BASE, "--output", WORK)

    exports = json.loads((WORK / "libsre_exports.json").read_text())
    toc = exports["toc"]
    imports = json.loads((WORK / "libsre_imports.json").read_text())
    stubs = [{"library": lib, "nid": "0x%08x" % int(n, 16), "stub": "0x%x" % int(s, 16)}
             for lib, m in imports.items() for n, s in m.items()]
    (WORK / "libsre_hle_stubs.json").write_text(json.dumps(stubs, indent=1))

    if OUT.exists():
        for f in OUT.iterdir():
            f.unlink()
    run(TOOLS / "ppu_lifter.py", WORK / "libsre_image.bin", "--raw", "--base", BASE,
        "--toc", toc, "--symbol-prefix", "libsre_",
        "--header-name", "libsre_recomp.h", "--source-name", "libsre_recomp",
        "--functions", WORK / "libsre_functions.json",
        "--hle-stubs", WORK / "libsre_hle_stubs.json", "--output", OUT)

    for src in OUT.glob("libsre_recomp_*.cpp"):
        text = src.read_text()
        for name in OVERRIDES:
            # Rename only the definition; calls keep resolving to the port's override.
            text, n = re.subn(rf"^void {name}\(ppu_context\* ctx\) {{",
                              f"void {name}_lifted(ppu_context* ctx) {{", text, flags=re.M)
            if n:
                print(f"renamed definition {name} -> {name}_lifted in {src.name}")
        wrappers = []
        for fn, label in TRACE.items():
            text, n = re.subn(rf"^void {fn}\(ppu_context\* ctx\) {{",
                              f"void {fn}_traced(ppu_context* ctx) {{", text, flags=re.M)
            if n:
                wrappers.append(TRACE_WRAPPER.format(fn=fn, label=label))
                print(f"traced {fn} ({label}) in {src.name}")
        # Route libsre's own syscalls through a logging shim (active with
        # DIVA_LIBSRE_TRACE) so failures inside the lifted module are visible.
        text, nsc = re.subn(r"\blv2_syscall\(ctx\);", "diva_libsre_syscall(ctx);", text)
        print(f"wrapped {nsc} syscall sites in {src.name}")
        if wrappers:
            decls = "".join(f"void {fn}_traced(ppu_context* ctx);\n" for fn in TRACE)
            decls += SYSCALL_SHIM
            text = text.replace('#include "libsre_recomp.h"',
                                '#include "libsre_recomp.h"\n#include <stdio.h>\n#include <stdlib.h>\n'
                                + decls + DUMP_HELPER, 1)
            text += "\n" + "".join(wrappers)
        src.write_text(text)

    run(ROOT / "tools" / "embed_bin.py", WORK / "libsre_image.bin",
        OUT / "libsre_image.c", "libsre_image")


if __name__ == "__main__":
    main()
