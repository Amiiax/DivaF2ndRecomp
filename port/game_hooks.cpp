/*
 * Hooks over the game's own lifted functions. tools/patch_lift.py renames each
 * hooked definition in port/recompiled/ to <name>_lifted; the functions here
 * take the original names, so direct calls and the function table reach them.
 */
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <thread>

#include "ppu_recomp.h"

extern "C" uint8_t* vm_base;
extern "C" void ppu_dump_guest_stack(ppu_context* ctx, const char* tag);

/* 60 fps: RPCS3 patch "60 FPS" by Brolijah (BLUS31431). The frame limiter in
 * func_006AF174 waits for last vblank + g_diva_frame_step (tools/patch_lift.py
 * puts the variable in place of the game's constant 2), and the float at
 * 0x423C8 (0.5, the per-frame time scale) becomes 1.0. RPCS3's note: some
 * effects run 2x fast and a few break; playability is not affected.
 * DIVA_60FPS=1 turns it on (off by default in run.cmd and DivaF2nd.exe). */
int g_diva_frame_step = 2;

extern "C" void diva_apply_60fps(void)
{
    const char* v = getenv("DIVA_60FPS");
    if (!v || v[0] == '0') return;
    g_diva_frame_step = 1;
    uint8_t* p = vm_base + 0x423C8;
    if (p[0] != 0x3F || p[1] || p[2] || p[3]) {   /* 0.5f, big-endian */
        printf("[diva] 60 fps: unexpected bytes at 0x423C8, constant left alone\n");
    } else {
        p[0] = 0x3F; p[1] = 0x80;                   /* 1.0f */
    }
    printf("[diva] 60 fps patch on\n");
}

/* Frame limiter (0x6AF174). It waits for vblanks only; the PS3 never lets it
 * get far ahead because the RSX keeps up. Our drain can lag, and at 60 fps
 * (step 1) the game then ran two frames ahead and rewrote vertex data (the
 * final full-screen quad) before the drain had copied it: black or garbled
 * frames. With DIVA_60FPS, wait here until the emulated RSX is at most one
 * flip behind, as on hardware. Bounded so a stalled drain cannot hang the
 * game. DIVA_60FPS_SYNC=0 turns the wait off. */
/* DIVA_RAMDIFF=<file>: when that file exists (checked once a frame in the
 * frame limiter), snapshot main memory on three consecutive frames and print
 * every big-endian float that moved by exactly +-STEP on both frames
 * (DIVA_RAMDIFF_STEP, default 2.0), then delete the file. At 60 fps a counter
 * still advancing by the 30 fps step (2 frames of 1/60 s) shows up here --
 * that is how the animations that run 2x fast are found. Debug only. */
static void diva_ramdiff_tick(void)
{
    static int init = 0; static char path[512]; static float step = 2.0f;
    static uint8_t* snap = nullptr; static int phase = 0;
    static uint32_t* cand = nullptr; static size_t ncand = 0;
    const uint32_t lo = 0x00010000u, hi = 0x10010000u;
    if (!init) { init = 1; const char* e = getenv("DIVA_RAMDIFF");
                 if (e) snprintf(path, sizeof path, "%s", e);
                 const char* st = getenv("DIVA_RAMDIFF_STEP"); if (st) step = (float)atof(st); }
    if (!path[0]) return;
    auto rd = [](const uint8_t* b) { uint32_t v = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 |
                                     (uint32_t)b[2] << 8 | b[3]; float f; memcpy(&f, &v, 4); return f; };
    if (phase == 0) {
        FILE* t = fopen(path, "r"); if (!t) return; fclose(t);
        snap = (uint8_t*)malloc(hi - lo); if (!snap) return;
        memcpy(snap, vm_base + lo, hi - lo); phase = 1; return;
    }
    if (phase == 1) {
        size_t cap = 1 << 20; cand = (uint32_t*)malloc(cap * 4); ncand = 0;
        for (uint32_t a = lo; a < hi; a += 4) {
            const float o = rd(snap + (a - lo)), n = rd(vm_base + a);
            if (o == o && n == n && fabsf(o) < 1e6f && (n - o == step || o - n == step) && ncand < cap)
                cand[ncand++] = a;
        }
        for (size_t i = 0; i < ncand; i++) memcpy(snap + (cand[i] - lo), vm_base + cand[i], 4);
        phase = 2; return;
    }
    int out = 0;
    for (size_t i = 0; i < ncand; i++) {
        const uint32_t a = cand[i];
        const float o = rd(snap + (a - lo)), n = rd(vm_base + a);
        if (n - o == step || o - n == step) {
            if (out++ < 400) fprintf(stderr, "[RAMDIFF] 0x%08X %g -> %g%c", a, o, n, 10);
        }
    }
    fprintf(stderr, "[RAMDIFF] %d floats moved by %g twice (%zu after one frame) t=%llu%c", out, step, ncand,
            (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count(), 10);
    free(snap); snap = nullptr; free(cand); cand = nullptr; phase = 0;
    remove(path);
}

extern "C" uint32_t cellGcm_fifo_flips_behind(void);
void func_006AF174_lifted(ppu_context* ctx);
void func_006AF174(ppu_context* ctx)
{
    static int sync = -1;
    if (sync < 0) { const char* e = getenv("DIVA_60FPS_SYNC"); sync = !(e && e[0] == '0'); }
    if (sync && g_diva_frame_step == 1) {
        auto t0 = std::chrono::steady_clock::now();
        while (cellGcm_fifo_flips_behind() > 1) {
            if (std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(250)) {
                static unsigned n = 0;
                if (n++ < 8) fprintf(stderr, "[diva] 60 fps: RSX still %u flips behind after 250 ms\n",
                                     cellGcm_fifo_flips_behind());
                break;
            }
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    }
    diva_ramdiff_tick();
    func_006AF174_lifted(ctx);
}

/* 60 fps: motion playback speed. Each motion object (character animation)
 * advances its frame by a speed at obj+0x36C, taken from a requested speed at
 * obj+0x374 when one is set (func_0046DAC0, once a frame, then func_0046DB9C
 * adds it). Motions are authored at 60 frames a second. The PV sets the speed
 * from the measured frame rate (60/59.94 at 60 fps), but the reset
 * (func_0044C6D0) defaults it to 2.0 -- two motion frames per 30 fps game
 * frame -- and screens such as the results keep that default: Miku moved at
 * double speed there at 60 fps. At 60 fps an exact +-2.0 can only be that
 * 30 fps constant; halve it here, before anything reads it. */
static void be32_halve_two(uint32_t ea)
{
    uint8_t* p = vm_base + ea;
    if ((p[0] == 0x40 || p[0] == 0xC0) && !p[1] && !p[2] && !p[3]) {   /* +-2.0f */
        p[0] = (uint8_t)(p[0] == 0x40 ? 0x3F : 0xBF); p[1] = 0x80;       /* +-1.0f */
    }
}
void func_0046DAC0_lifted(ppu_context* ctx);
void func_0046DAC0(ppu_context* ctx)
{
    if (g_diva_frame_step == 1) {
        const uint32_t obj = (uint32_t)ctx->gpr[3];
        be32_halve_two(obj + 0x36C);
        be32_halve_two(obj + 0x374);
    }
    func_0046DAC0_lifted(ctx);
}

static void guest_cstr(uint32_t ea, char* out, size_t cap)
{
    size_t i = 0;
    if (ea && vm_base)
        for (; i + 1 < cap && vm_base[ea + i]; i++) out[i] = (char)vm_base[ea + i];
    out[i] = 0;
}

/* Movie player (0x37A46C): choose the picture to display for time r5
 * (obj r3). DIVA_MOVIE_TRACE=1 logs callers, time and result. */
void func_0037A46C_lifted(ppu_context* ctx);
void func_0037A46C(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) on = getenv("DIVA_MOVIE_TRACE") ? 1 : 0;
    static unsigned n = 0;
    const unsigned long long lr = ctx->lr, r4 = ctx->gpr[4], r5 = ctx->gpr[5];
    const uint32_t obj = (uint32_t)ctx->gpr[3];
    func_0037A46C_lifted(ctx);
    if (on && (n < 40 || n % 300 == 0)) {
        auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                          (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
        fprintf(stderr, "[movie] #%u pick(obj=0x%08X r4=0x%llX time=0x%llX) lr=0x%llX -> r3=0x%llX"
                        " | 264=%u 260=%u 25c=%u 284=%u 278=%u 28c=%u 1a0=0x%X 16c=%u 168=%u 17c=%u\n",
                n, obj, r4, r5, lr, (unsigned long long)ctx->gpr[3],
                rd(obj + 0x264), rd(obj + 0x260), rd(obj + 0x25c), rd(obj + 0x284), rd(obj + 0x278),
                rd(obj + 0x28c), rd(obj + 0x1a0), rd(obj + 0x16c), rd(obj + 0x168), rd(obj + 0x17c));
    }
    n++;
}

/* Movie clock (DIVA_MOVIE_TRACE=1). 0x3772E0 adds a timeline entry
 * {value, type, time}; 0x3776E0(obj, now) sets obj+0x6C from the entries
 * whose time has passed. */
static int movie_trace_on(void)
{
    static int on = -1;
    if (on < 0) on = getenv("DIVA_MOVIE_TRACE") ? 1 : 0;
    return on;
}

void func_003772E0_lifted(ppu_context* ctx);
void func_003772E0(ppu_context* ctx)
{
    static unsigned n = 0;
    if (movie_trace_on() && n++ < 60)
        fprintf(stderr, "[movie] add-entry(obj=0x%08llX r4=0x%llX r5=0x%llX r6=0x%llX) lr=0x%llX\n",
                (unsigned long long)ctx->gpr[3], (unsigned long long)ctx->gpr[4],
                (unsigned long long)ctx->gpr[5], (unsigned long long)ctx->gpr[6],
                (unsigned long long)ctx->lr);
    func_003772E0_lifted(ctx);
}

void func_003776E0_lifted(ppu_context* ctx);
void func_003776E0(ppu_context* ctx)
{
    static unsigned n = 0;
    const uint32_t obj = (uint32_t)ctx->gpr[3];
    const unsigned long long now = ctx->gpr[4], lr = ctx->lr;
    func_003776E0_lifted(ctx);
    if (movie_trace_on() && (n < 20 || n % 300 == 0)) {
        auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                          (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
        fprintf(stderr, "[movie] clock #%u (obj=0x%08X now=%llu) lr=0x%llX -> 6c=%u 70=%u table=[0x%X,0x%X)\n",
                n, obj, now, lr, rd(obj + 0x6c), rd(obj + 0x70), rd(obj + 0x78), rd(obj + 0x7c));
    }
    n++;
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

/* Movie renderer (0x376E44, task ctrl 0x377A70 on obj = 0xEC7E70). Picks a
 * picture only when the player state (obj+0x3C, from player vtable[2]) is 1 or
 * 2 and at least 16.67 ms (in ns) separate obj+0x58 (now) and obj+0x60 (prev).
 * The opening's pictures all carry frame tag 0 (opening.avc has no SEI frame
 * numbers) and the clock value obj+0x6C stays 0, so they match -- if the movie
 * stays black, one of these gates is closed. DIVA_MOVIE_TRACE=1. */
void func_00376E44_lifted(ppu_context* ctx);
void func_00376E44(ppu_context* ctx)
{
    static unsigned n = 0;
    const uint32_t obj = (uint32_t)ctx->gpr[3];
    func_00376E44_lifted(ctx);
    if (movie_trace_on() && (n < 40 || n % 300 == 0)) {
        auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                          (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
        auto rd64 = [&](uint32_t a) { return (unsigned long long)rd(a) << 32 | rd(a + 4); };
        fprintf(stderr, "[movie] render #%u (obj=0x%08X) player=0x%X state=%d now=%llu prev=%llu"
                        " 6c=%u picked=%u shown=%u\n",
                n, obj, rd(obj + 0x40), (int)rd(obj + 0x3c), rd64(obj + 0x58), rd64(obj + 0x60),
                rd(obj + 0x6c), vm_base[obj + 0x85], vm_base[obj + 0x84]);
    }
    n++;
}
