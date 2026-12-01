/*
 * Hooks over the game's own lifted functions. tools/patch_lift.py renames each
 * hooked definition in port/recompiled/ to <name>_lifted; the functions here
 * take the original names, so direct calls and the function table reach them.
 */
#include <cstdint>
#include <cstdio>

#include "ppu_recomp.h"

extern "C" uint8_t* vm_base;
extern "C" void ppu_dump_guest_stack(ppu_context* ctx, const char* tag);

static void guest_cstr(uint32_t ea, char* out, size_t cap)
{
    size_t i = 0;
    if (ea && vm_base)
        for (; i + 1 < cap && vm_base[ea + i]; i++) out[i] = (char)vm_base[ea + i];
    out[i] = 0;
}

/* Game fatal error (0x682F30): fputs(r3), fputs(r4 if non-null), fputs(suffix),
 * abort(). Its fputs output does not reach the host console, so log both
 * messages before running the original. */
void func_00682F30_lifted(ppu_context* ctx);
void func_00682F30(ppu_context* ctx)
{
    char a[256], b[256];
    guest_cstr((uint32_t)ctx->gpr[3], a, sizeof a);
    guest_cstr((uint32_t)ctx->gpr[4], b, sizeof b);
    fprintf(stderr, "[diva] FATAL from lr=0x%08llX: \"%s\" \"%s\"\n",
            (unsigned long long)ctx->lr, a, b);
    static int dumps = 0;
    if (dumps++ < 3) ppu_dump_guest_stack(ctx, "diva-fatal");
    fflush(stderr);
    func_00682F30_lifted(ctx);
}
