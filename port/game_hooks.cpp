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
#include <ctime>
#include "os.h"
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ppu_recomp.h"

extern "C" uint8_t* vm_base;
extern "C" void ppu_dump_guest_stack(ppu_context* ctx, const char* tag);
#ifndef _WIN32
extern "C" volatile unsigned g_rsx_fkeys;    /* rsx_port.c: the SDL window's */
extern "C" volatile int g_rsx_screen_hz;
#endif
extern "C" int g_rsx_vsync;   /* rsx_d3d12_backend.c: -1 until set, then 0 off / 1 on / 2 smooth */

/* 60 fps: RPCS3 patch "60 FPS" by Brolijah (BLUS31431). The frame limiter in
 * func_006AF174 waits for last vblank + g_diva_frame_step (tools/patch_lift.py
 * puts the variable in place of the game's constant 2), and the float at
 * 0x423C8 (0.5, the per-frame time scale) becomes 1.0. RPCS3's note: some
 * effects run 2x fast and a few break; playability is not affected. The
 * 2D animation frame time (below) and the motion speed (func_0046DAC0) are
 * our own additions.
 * On by default; DIVA_60FPS=0 keeps the game's native 30 fps.
 * DIVA_FPS=120 (experimental): every constant below takes its 120 fps value
 * and the limiter waits for no vblank (step 0); the hook paces the frames at
 * 1/119.88 s itself. The vblank stays at 59.94 Hz: what the game times by
 * vblanks (some menu decorations) then sees 0 or 1 per frame -- the right
 * speed, where a 120 Hz vblank ran it 2x fast. */
int g_diva_frame_step = 2;
static volatile int s_fps_max = 30;   /* 30, 60 or 120: the rate asked for (the F1 menu sets it live) */
static int s_fps_now = 30;      /* the rate in force (the credits may lower it) */

/* The patched floats, so diva_set_fps() can change the rate for a while (the
 * credits) and back after. */
struct FpsSite { uint32_t ea; uint32_t v30, v60, v120; };
static FpsSite s_fps_sites[8]; static int s_fps_nsites = 0;
static bool s_fps_patched = false;   /* the sites found: the rate can change */
static void fps_site(uint32_t ea, uint32_t v30, uint32_t v60, uint32_t v120, const char* what)
{
    const uint8_t* p = vm_base + ea;
    const uint32_t v = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
    if (v != v30) { printf("[diva] 60 fps: unexpected bytes at 0x%X, %s left alone\n", ea, what); return; }
    s_fps_sites[s_fps_nsites++] = {ea, v30, v60, v120};
}
static float be_float(uint32_t ea)
{
    const uint8_t* p = vm_base + ea;
    const uint32_t v = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    float f; memcpy(&f, &v, 4); return f;
}
static void be_float_put(uint32_t ea, float f)
{
    uint32_t v; memcpy(&v, &f, 4);
    uint8_t* p = vm_base + ea;
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
/* The game's frame rate (0xAA3140 + 0x10C, a float: 29.97, 59.94 or 119.88)
 * is measured once at boot (func_00042400's calibration: the vblank rate x the
 * time scale at 0x423C8). The default animation clock (vtable 0x9F9F50, step
 * func_007FC194: 60 / that rate) drives the Home screen's cubes and wall, the
 * menus' 2D loops... A rate changed later (the F1 menu, the credits) left it
 * at the boot value: 60 -> 120 ran them 2x fast. Scaled with the time scale. */
static const uint32_t kGameFps = 0xAA3140 + 0x10C;
static void diva_set_fps(int fps)
{
    const float scale_was = be_float(0x423C8);
    for (int i = 0; i < s_fps_nsites; i++) {
        const uint32_t v = fps >= 120 ? s_fps_sites[i].v120 : fps >= 60 ? s_fps_sites[i].v60 : s_fps_sites[i].v30;
        uint8_t* p = vm_base + s_fps_sites[i].ea;
        p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
    }
    g_diva_frame_step = fps >= 120 ? 0 : fps >= 60 ? 1 : 2;   /* vblanks to wait (0: paced in the hook) */
    s_fps_now = fps;
    const float scale_now = be_float(0x423C8), rate = be_float(kGameFps);
    if (scale_was > 0 && scale_now != scale_was && rate > 1.0f && rate < 1000.0f)   /* 0 until calibrated */
        be_float_put(kGameFps, rate * (scale_now / scale_was));
}

/* DIVA_FPS=120 asked for (with the 60 fps patch on). */
static int diva_wants_120fps(void)
{
    const char* v = getenv("DIVA_60FPS");
    const char* f = getenv("DIVA_FPS");
    return !(v && v[0] == '0') && f && atoi(f) == 120;
}

/* 120 fps with VSync on and a screen under ~110 Hz: the frames are capped at
 * the screen's rate, and the game, which counts frames, would run slow
 * (100/120 of its speed on a 100 Hz screen). 60 then. VSync Smooth does not
 * wait for the screen, so 120 stays. */
static int diva_fps_allowed(int fps)
{
    if (fps < 120) return fps;
#ifdef _WIN32
    DEVMODEW dm = {}; dm.dmSize = sizeof dm;
    DWORD hz = EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) ? dm.dmDisplayFrequency : 0;
#else
    DWORD hz = (DWORD)g_rsx_screen_hz;        /* 0 until the window is open */
#endif
    if (const char* e = getenv("DIVA_SCREEN_HZ")) hz = (DWORD)atoi(e);   /* for testing this */
    int vsync = g_rsx_vsync;
    if (vsync < 0) { const char* e = getenv("D3D12_VSYNC"); vsync = !e ? 1 : *e == '0' ? 0 : *e == '2' ? 2 : 1; }
    if (vsync == 1 && hz > 1 && hz < 110) {
        static DWORD said = 0;
        if (said != hz) printf("[diva] 120 fps needs VSync Smooth or Off, or a 120 Hz screen (this one: %lu Hz): 60 fps\n", (unsigned long)hz);
        said = hz;
        return 60;
    }
    return 120;
}

/* Finds the patched floats; they hold their 30 fps values until
 * diva_set_fps() (the menu can switch to 60 or 120 later, even from 30). */
extern "C" void diva_apply_60fps(void)
{
    /* 0.5f -> 1.0f -> 2.0f: the scale goes with the frame rate (fps / 60). */
    fps_site(0x423C8, 0x3F000000, 0x3F800000, 0x40000000, "the time scale");
    /* 2D (AET) animations: func_0029C368 advances each object's time by
     * speed * scene fps * (1/30 s, the float at 0x29C35C, read nowhere else)
     * every game frame, so at 60 fps menus, dialogs, texts and the menu
     * backgrounds ran 2x fast. A game frame is 1/60 s now (1/120 at 120). */
    fps_site(0x29C35C, 0x3D088889, 0x3C888889, 0x3C088889, "2D animations");
    /* Character motions: speed = motion frames (authored at 60/s) per game
     * frame, 2.0 at 30 fps. Besides the reset default (func_0046DAC0 below),
     * two constant 2.0s are applied straight to the motion player through
     * func_0047A9A0: the default-speed getter func_00149268 (2.0 at 0x149264
     * x a global 1.0; used by the 0x78xxxx-0x79xxxx screens, e.g. the
     * end-of-song GREAT poses) and the call at 0x58418 (2.0 at 0x58204). Each float
     * is read at that one place only.
     * Animation clocks (0xE6FD10..0xE6FD58, {vtable, scale}, set up by
     * 0x2906A0): the default one steps by time scale x 60/fps, but the one at
     * 0xE6FD38 (getter 0x290638, step 0x7FC220; DIVA Room events, the book...)
     * multiplies by a literal 2.0 at 0x7FC218 instead -- 2x fast at 60 fps. */
    static const uint32_t k2[] = {0x149264, 0x58204, 0x7FC218};
    for (uint32_t ea : k2) fps_site(ea, 0x40000000, 0x3F800000, 0x3F000000, "motion speed");   /* 2.0f -> 1.0f -> 0.5f */
    /* The help text under the stick: 0.15 of the stick's push a frame. */
    fps_site(0x5A0190, 0x3E19999A, 0x3D99999A, 0x3D19999A, "the help text's scroll");
    s_fps_patched = true;
    const char* v = getenv("DIVA_60FPS");
    s_fps_max = (v && v[0] == '0') ? 30 : diva_fps_allowed(diva_wants_120fps() ? 120 : 60);
    diva_set_fps(s_fps_max);
    if (s_fps_max == 30) printf("[diva] 60 fps patch off (DIVA_60FPS=0)\n");
    else printf("[diva] %d fps patch on\n", s_fps_max);
}

/* The F1 menu: 30, 60 or 120 fps, live (diva_frame_rate_tick switches on the
 * game thread at its next frame). Called again when VSync changes, as 120
 * may then be allowed or not. */
extern "C" void diva_request_fps(int fps)
{
    const int f = diva_fps_allowed(fps >= 120 ? 120 : fps >= 60 ? 60 : 30);
    if (f != s_fps_max) printf("[diva] frame rate: %d fps asked\n", f);
    s_fps_max = f;
}

/* Frame limiter (0x6AF174). It waits for vblanks only; the PS3 never lets it
 * get far ahead because the RSX keeps up. Our drain can lag, and at 60 fps
 * (step 1) the game then ran two frames ahead and rewrote vertex data (the
 * final full-screen quad) before the drain had copied it: black or garbled
 * frames. With DIVA_60FPS, wait here until the emulated RSX is at most one
 * flip behind, as on hardware. Bounded so a stalled drain cannot hang the
 * game. DIVA_60FPS_SYNC=0 turns the wait off. */
/* Memory diff: snapshot main memory on three consecutive frames and report
 * every big-endian value that moved by exactly +-2 on both frames -- floats,
 * and 32-bit integers below 1e6. At 60 fps a counter still advancing by the
 * 30 fps step (two 1/60 s frames per game frame) shows up here: that is how
 * the animations that run 2x fast are found. Debug only.
 *   DIVA_RAMDIFF=<file>: run while that file exists (then deleted), to stderr.
 *   DIVA_RAMDIFF_STEP: float step to look for (default 2).
 *   F8 in the game window (see diva_f8_tick): same, into f8/marks.txt. */
static FILE* s_rd_out = nullptr;        /* where the running scan reports */
static int   s_rd_force = 0;            /* F8: start a scan now */
/* Committed guest memory to scan: main memory, the HLE heap, sys_vm, stacks
 * -- every readable committed range of the 4 GB window except RSX (VRAM). */
struct RdRegion { uint32_t lo, hi; size_t off; };
static std::vector<RdRegion> rd_regions(void)
{
    std::vector<RdRegion> r; size_t off = 0;
    uint64_t a = 0x10000;
    while (a < 0xFFFF0000ull) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(vm_base + a, &mi, sizeof mi)) break;
        const uint64_t base = (uint64_t)((uint8_t*)mi.BaseAddress - vm_base);
        uint64_t end = base + mi.RegionSize; if (end > 0xFFFF0000ull) end = 0xFFFF0000ull;
        const DWORD prot = mi.Protect & 0xFF;
        if (mi.State == MEM_COMMIT && (prot == PAGE_READWRITE || prot == PAGE_READONLY ||
                                       prot == PAGE_EXECUTE_READWRITE || prot == PAGE_WRITECOPY)) {
            uint64_t lo = base < a ? a : base, hi = end;
            if (lo < 0x20000000ull && hi > 0x10000000ull) {        /* cut out RSX */
                if (lo < 0x10000000ull) { r.push_back({(uint32_t)lo, 0x10000000u, off}); off += 0x10000000ull - lo; }
                lo = hi > 0x20000000ull ? 0x20000000ull : hi;
            }
            if (hi > lo) { r.push_back({(uint32_t)lo, (uint32_t)hi, off}); off += hi - lo; }
        }
        a = end;
    }
    return r;
}

static void diva_ramdiff_tick(void)
{
    static int init = 0; static char path[512]; static float step = 2.0f;
    static uint8_t* snap = nullptr; static int phase = 0; static int from_file = 0;
    static std::vector<RdRegion> regs; static std::vector<std::pair<uint32_t, size_t>> cand;
    if (!init) { init = 1; const char* e = getenv("DIVA_RAMDIFF");
                 if (e) snprintf(path, sizeof path, "%s", e);
                 const char* st = getenv("DIVA_RAMDIFF_STEP"); if (st) step = (float)atof(st); }
    auto be = [](const uint8_t* b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 |
                                            (uint32_t)b[2] << 8 | b[3]; };
    auto fl = [&](const uint8_t* b) { uint32_t v = be(b); float f; memcpy(&f, &v, 4); return f; };
    auto db = [&](const uint8_t* b) { uint64_t v = (uint64_t)be(b) << 32 | be(b + 4); double d;
                                      memcpy(&d, &v, 8); return d; };
    /* kind of move from o to n: 1 = float, 2 = int, 3 = double (8-aligned), 0 = none */
    auto moved = [&](const uint8_t* o, const uint8_t* n, uint32_t a) {
        if (!(a & 7)) {
            const double dO = db(o), dN = db(n), dt = (step >= 1.0f && step == floorf(step)) ? 0.0 : step * 2e-3;
            if (dO == dO && dN == dN && fabs(dO) < 1e9 && (dO != 0 || dN != 0) &&
                (fabs((dN - dO) - step) <= dt || fabs((dO - dN) - step) <= dt)) return 3;
        }
        const float fo = fl(o), fn = fl(n);
        const float tol = (step >= 1.0f && step == floorf(step)) ? 0.0f : step * 2e-3f;   /* fractional steps: rounding */
        if (fo == fo && fn == fn && fabsf(fo) < 1e6f &&
            (fabsf((fn - fo) - step) <= tol || fabsf((fo - fn) - step) <= tol)) return 1;
        const int32_t io = (int32_t)be(o), in = (int32_t)be(n);
        if (step >= 1.0f && io > -1000000 && io < 1000000 &&
            (in - io == (int32_t)step || io - in == (int32_t)step) && (io || in)) return 2;
        return 0;
    };
    if (phase == 0) {
        if (s_rd_force) { s_rd_force = 0; from_file = 0; }
        else {
            if (!path[0]) return;
            FILE* t = fopen(path, "r"); if (!t) return; fclose(t);
            from_file = 1; s_rd_out = stderr;
        }
        regs = rd_regions();
        size_t total = regs.empty() ? 0 : regs.back().off + (regs.back().hi - regs.back().lo);
        snap = (uint8_t*)malloc(total ? total : 1); if (!snap) return;
        for (const RdRegion& g : regs) memcpy(snap + g.off, vm_base + g.lo, g.hi - g.lo);
        phase = 1; return;
    }
    if (phase == 1) {
        cand.clear();
        for (const RdRegion& g : regs)
            for (uint32_t a = g.lo; a + 4 <= g.hi && cand.size() < (1u << 20); a += 4) {
                const size_t so = g.off + (a - g.lo);
                if (moved(snap + so, vm_base + a, a)) cand.push_back({a, so});
            }
        for (auto& c : cand) memcpy(snap + c.second, vm_base + c.first, 8);
        phase = 2; return;
    }
    FILE* o = s_rd_out ? s_rd_out : stderr;
    int out = 0;
    for (auto& c : cand) {
        const uint8_t* ov = snap + c.second; const uint8_t* nv = vm_base + c.first;
        const int k = moved(ov, nv, c.first);
        if (!k) continue;
        if (out++ < 400) {
            if (k == 3) fprintf(o, "[RAMDIFF] 0x%08X double %g -> %g\n", c.first, db(ov), db(nv));
            else if (k == 1) fprintf(o, "[RAMDIFF] 0x%08X float %g -> %g\n", c.first, fl(ov), fl(nv));
            else        fprintf(o, "[RAMDIFF] 0x%08X int %d -> %d\n", c.first, (int32_t)be(ov), (int32_t)be(nv));
        }
    }
    size_t total = 0; for (const RdRegion& g : regs) total += g.hi - g.lo;
    fprintf(o, "[RAMDIFF] %d values moved by %g twice (%zu after one frame; %zu regions, %zu MB) t=%llu\n",
            out, step, cand.size(), regs.size(), total >> 20,
            (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count());
    fflush(o);
    free(snap); snap = nullptr; cand.clear(); regs.clear(); phase = 0;
    if (from_file) remove(path);
}

/* Step scan (debug, as Age of Calamity's runtime/stepscan.c): every float of
 * guest memory that moved by the same nonzero step on two frames in a row,
 * with that step, into stepscan_<label>.txt, plus a screenshot
 * stepscan_<label>.png. Run it on one screen at 60 fps, switch the rate in
 * F1, run it again: a value whose step did not halve at 120 is an animation
 * that runs 2x fast there.
 *   DIVA_STEPSCAN=<file>: scan when that file appears; its first line is the
 *   label (deleted once read). */
#ifdef _WIN32
extern "C" void rsx_d3d12_request_screenshot(const char* path);
extern "C" void rsx_d3d12_request_dump(const char* dir, const char* prefix, int n);
#endif
#ifdef PS3RECOMP_RSX_VULKAN
extern "C" void rsx_vulkan_request_screenshot(const char* path);
#endif
/* Whichever renderer runs takes it (main.cpp, DIVA_RENDERER). */
static void request_screenshot(const char* path)
{
#ifdef _WIN32
    rsx_d3d12_request_screenshot(path);
#endif
#ifdef PS3RECOMP_RSX_VULKAN
    rsx_vulkan_request_screenshot(path);
#endif
}
static void diva_stepscan_tick(void)
{
    static int init = 0; static char path[512];
    static char label[64]; static int phase = 0;
    static std::vector<RdRegion> regs; static uint8_t* snap = nullptr;
    static std::vector<std::pair<uint32_t, float>> cand;   /* address, step */
    if (!init) { init = 1; const char* e = getenv("DIVA_STEPSCAN"); if (e) snprintf(path, sizeof path, "%s", e); }
    if (!path[0]) return;
    auto fl = [](const uint8_t* b) { const uint32_t v = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 |
                                                        (uint32_t)b[2] << 8 | b[3];
                                     float f; memcpy(&f, &v, 4); return f; };
    auto usable = [](float f) { return f == f && fabsf(f) < 1e7f; };
    if (phase == 0) {
        FILE* t = fopen(path, "r"); if (!t) return;
        label[0] = 0;
        if (!fgets(label, sizeof label, t)) label[0] = 0;
        fclose(t); remove(path);
        for (char* c = label; *c; c++) if (*c == '\r' || *c == '\n' || *c == ' ') { *c = 0; break; }
        if (!label[0]) snprintf(label, sizeof label, "scan");
        if (!strncmp(label, "fps", 3)) {   /* "fps120": switch the rate live, as the F1 menu does */
            s_fps_max = diva_fps_allowed(atoi(label + 3));
            fprintf(stderr, "[stepscan] frame rate asked: %d\n", s_fps_max);
            return;
        }
        regs = rd_regions();
        const size_t total = regs.empty() ? 0 : regs.back().off + (regs.back().hi - regs.back().lo);
        snap = (uint8_t*)malloc(total ? total : 1); if (!snap) return;
        for (const RdRegion& g : regs) memcpy(snap + g.off, vm_base + g.lo, g.hi - g.lo);
        phase = 1; return;
    }
    if (phase == 1) {   /* first step: every float that moved */
        cand.clear();
        for (const RdRegion& g : regs)
            for (uint32_t a = g.lo; a + 4 <= g.hi; a += 4) {
                const size_t so = g.off + (a - g.lo);
                const float o = fl(snap + so), n = fl(vm_base + a);
                if (!usable(o) || !usable(n) || o == n) continue;
                const float d = n - o;
                if (fabsf(d) < 1e-6f || fabsf(d) > 1e4f) continue;
                cand.push_back({a, d});
                memcpy(snap + so, vm_base + a, 4);
            }
        phase = 2; return;
    }
    /* second step: the same again (to 0.1 %) */
    char fn[128]; snprintf(fn, sizeof fn, "stepscan_%s.txt", label);
    FILE* o = fopen(fn, "w");
    size_t kept = 0;
    for (auto& c : cand) {
        size_t so = 0; bool found = false;
        for (const RdRegion& g : regs) if (c.first >= g.lo && c.first < g.hi) { so = g.off + (c.first - g.lo); found = true; break; }
        if (!found) continue;
        const float prev = fl(snap + so), now = fl(vm_base + c.first);
        if (!usable(now)) continue;
        const float d = now - prev;
        if (fabsf(d - c.second) > 1e-3f * fabsf(c.second) + 1e-7f) continue;
        if (o) fprintf(o, "%08X %.9g %.9g\n", c.first, d, now);
        kept++;
    }
    if (o) fclose(o);
    fprintf(stderr, "[stepscan] %s: %zu floats with a steady step (%zu moved once), fps %d\n",
            fn, kept, cand.size(), s_fps_now);
    char shot[128]; snprintf(shot, sizeof shot, "stepscan_%s.png", label);
    request_screenshot(shot);
    free(snap); snap = nullptr; cand.clear(); regs.clear(); phase = 0;
}

/* DIVA_WATCH=<hex address> (debug): which guest code writes that word. The
 * host page holding it gets PAGE_GUARD; each write to the word records the
 * guest lr (the return address of the writer's last call, so inside or just
 * past the writing function) and r3; one line per new (lr) to stderr. */
#ifndef _WIN32
static void diva_watch_tick(void) {}      /* guard pages and single steps: Windows only */
#else
extern "C" PPU_THREAD_LOCAL ppu_context* g_active_ctx;
static volatile uint32_t s_watch_ea = 0;
static uint8_t* s_watch_page = nullptr;
static DWORD s_watch_tls = TLS_OUT_OF_INDEXES;
static LONG CALLBACK diva_watch_veh(PEXCEPTION_POINTERS ep)
{
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code == STATUS_GUARD_PAGE_VIOLATION) {
        const ULONG_PTR addr = ep->ExceptionRecord->ExceptionInformation[1];
        if ((uint8_t*)addr < s_watch_page || (uint8_t*)addr >= s_watch_page + 4096) return EXCEPTION_CONTINUE_SEARCH;
        const uint8_t* w = vm_base + s_watch_ea;
        if (ep->ExceptionRecord->ExceptionInformation[0] == 1 && (uint8_t*)addr >= w && (uint8_t*)addr < w + 4) {
            ppu_context* c = g_active_ctx;
            static uint32_t seen[64]; static int nseen = 0;
            const uint32_t lr = c ? (uint32_t)c->lr : 0;
            bool known = false; for (int i = 0; i < nseen; i++) if (seen[i] == lr) known = true;
            if (!known && nseen < 64) {
                seen[nseen++] = lr;
                fprintf(stderr, "[watch] write to %08X: lr=%08X r3=%08X r31=%08X r30=%08X\n", s_watch_ea, lr,
                        c ? (uint32_t)c->gpr[3] : 0, c ? (uint32_t)c->gpr[31] : 0, c ? (uint32_t)c->gpr[30] : 0);
                if (c) ppu_dump_guest_stack(c, "watch"); fflush(stderr);
            }
        }
        ep->ContextRecord->EFlags |= 0x100;           /* single-step, then re-arm */
        TlsSetValue(s_watch_tls, (LPVOID)1);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (code == STATUS_SINGLE_STEP && TlsGetValue(s_watch_tls)) {
        TlsSetValue(s_watch_tls, nullptr);
        DWORD old; VirtualProtect(s_watch_page, 4096, PAGE_READWRITE | PAGE_GUARD, &old);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
static void diva_watch_tick(void)
{
    static int init = 0;
    if (init) return;
    init = 1;
    const char* e = getenv("DIVA_WATCH");
    if (!e) return;
    s_watch_ea = (uint32_t)strtoul(e, nullptr, 16);
    s_watch_page = (uint8_t*)((uintptr_t)(vm_base + s_watch_ea) & ~(uintptr_t)4095);
    s_watch_tls = TlsAlloc();
    AddVectoredExceptionHandler(1, diva_watch_veh);
    DWORD old; VirtualProtect(s_watch_page, 4096, PAGE_READWRITE | PAGE_GUARD, &old);
    fprintf(stderr, "[watch] watching %08X\n", s_watch_ea);
}
#endif

/* DIVA_ALTSCAN=<file> (debug): when the file appears ("<hex lo> <hex hi>"),
 * snapshot that range on 5 consecutive frames and print each word that
 * alternates (A B A B A, A != B): what a 30 Hz step leaves on one frame in
 * two. The file is then deleted. */
static void diva_altscan_tick(void)
{
    static int init = 0; static char path[512];
    static uint32_t lo = 0, hi = 0; static int phase = 0;
    static std::vector<uint8_t> snap[5];
    if (!init) { init = 1; const char* e = getenv("DIVA_ALTSCAN"); if (e) snprintf(path, sizeof path, "%s", e); }
    if (!path[0]) return;
    if (phase == 0) {
        FILE* f = fopen(path, "r"); if (!f) return;
        unsigned a = 0, b = 0; const int got = fscanf(f, "%x %x", &a, &b); fclose(f); remove(path);
        if (got != 2 || b <= a || b - a > 0x100000) return;
        lo = a & ~3u; hi = b;
    }
    snap[phase].assign(vm_base + lo, vm_base + hi);
    if (++phase < 5) return;
    phase = 0;
    auto w = [](const std::vector<uint8_t>& v, size_t i) { return (uint32_t)v[i] << 24 | (uint32_t)v[i + 1] << 16 | (uint32_t)v[i + 2] << 8 | v[i + 3]; };
    int n = 0;
    for (size_t i = 0; i + 4 <= snap[0].size(); i += 4) {
        const uint32_t a = w(snap[0], i), b = w(snap[1], i);
        if (a != b && w(snap[2], i) == a && w(snap[3], i) == b && w(snap[4], i) == a && n++ < 200)
            fprintf(stderr, "[altscan] %08X %08X <-> %08X\n", lo + (uint32_t)i, a, b);
    }
    fprintf(stderr, "[altscan] %d alternating words in %08X..%08X\n", n, lo, hi);
    fflush(stderr);
}

/* DIVA_PEEK=<file> (debug): when that file appears, each line "<hex address>
 * [count]" prints that many big-endian words from there to stderr (as hex and
 * float); the file is then deleted. */
static void diva_peek_tick(void)
{
    static int init = 0; static char path[512];
    if (!init) { init = 1; const char* e = getenv("DIVA_PEEK"); if (e) snprintf(path, sizeof path, "%s", e); }
    if (!path[0]) return;
    FILE* f = fopen(path, "r"); if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        char* end; const uint32_t a = (uint32_t)strtoul(line, &end, 16);
        int n = (int)strtol(end, nullptr, 0); if (n <= 0) n = 1; if (n > 64) n = 64;
        for (int i = 0; i < n; i++) {
            const uint32_t ea = a + 4u * (uint32_t)i;
            if (ea < 0x10000u || ea > 0xFFFFFFF0u) break;
            MEMORY_BASIC_INFORMATION mi;
            if (!VirtualQuery(vm_base + ea, &mi, sizeof mi) || mi.State != MEM_COMMIT) { fprintf(stderr, "[peek] %08X ?\n", ea); continue; }
            const uint8_t* p = vm_base + ea;
            const uint32_t v = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
            float fv; memcpy(&fv, &v, 4);
            fprintf(stderr, "[peek] %08X %08X %g\n", ea, v, (double)fv);
        }
    }
    fclose(f); remove(path); fflush(stderr);
}

/* F8 in the game window: mark "this animation looks wrong" for later study.
 * Appends the time and frame to f8/marks.txt (next to the game folder, i.e.
 * the working directory), saves the next 4 presented frames as
 * f8/markNN_iii.bmp and runs the memory diff above into marks.txt. */
static void request_dump(const char* dir, const char* prefix, int n)
{
#ifdef _WIN32
    rsx_d3d12_request_dump(dir, prefix, n);
#else
    (void)n;                              /* shortcut: one frame, a PNG; the burst is D3D12's */
    char to[128]; snprintf(to, sizeof to, "%s/%s.png", dir, prefix);
    request_screenshot(to);
#endif
}

/* F8 and F12, while the game has the focus. */
static bool fkey_down(int n)
{
#ifdef _WIN32
    DWORD pid = 0;
    if (HWND fg = GetForegroundWindow()) GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_F1 + n - 1) & 0x8000);
#else
    return g_rsx_fkeys >> n & 1;
#endif
}

/* F12 in the game window: the next frame as a PNG in screenshots\ next to
 * settings.ini (DivaF2nd_<date>_<time>.png). DIVA_SHOT_AT=<frame>: a scripted
 * press (tests). */
static void diva_screenshot_tick(unsigned long long frames)
{
    static int was_down = 0;
    static long long at = -2;
    if (at == -2) { const char* e = getenv("DIVA_SHOT_AT"); at = e ? atoll(e) : -1; }
    const int down = fkey_down(12);
    const bool pressed = (down && !was_down) || (long long)frames == at;
    was_down = down;
    /* DIVA_SHOT_FILE=<file>: when the file appears, the next frame is saved to
     * the path it holds (hidden test runs, which nothing can photograph). */
    static const char* sf = getenv("DIVA_SHOT_FILE");
    if (sf && (frames & 7) == 0) {
        char to[MAX_PATH] = "";
        if (FILE* f = fopen(sf, "r")) {
            if (fgets(to, sizeof to, f)) to[strcspn(to, "\r\n")] = 0;
            fclose(f); remove(sf);
            if (to[0]) request_screenshot(to);
        }
    }
    if (!pressed) return;
    const std::string home = os_home() + SEP "screenshots";
    const char* dir = home.c_str();
    CreateDirectoryA(dir, nullptr);
    SYSTEMTIME t; GetLocalTime(&t);
    char path[MAX_PATH + 64];
    snprintf(path, sizeof path, "%s" SEP "DivaF2nd_%04d-%02d-%02d_%02d-%02d-%02d.png", dir,
             t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    for (int k = 2; GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES && k < 100; k++)
        snprintf(path, sizeof path, "%s" SEP "DivaF2nd_%04d-%02d-%02d_%02d-%02d-%02d_%d.png", dir,
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, k);
    request_screenshot(path);
}

static void diva_f8_tick(void)
{
    static int was_down = 0, n = 0;
    static unsigned long long frames = 0;
    frames++;
    diva_screenshot_tick(frames);
    const int down = fkey_down(8);
    static long long auto_at = -2;   /* DIVA_F8_AT=<frame>: a scripted press (tests) */
    if (auto_at == -2) { const char* e = getenv("DIVA_F8_AT"); auto_at = e ? atoll(e) : -1; }
    const int pressed = (down && !was_down) || (long long)frames == auto_at;
    was_down = down;
    /* DIVA_DUMP_FILE=<file>: when the file appears, save the next N presented
     * frames (N = its first number, default 30) as f8/dumpNN_*.bmp, then
     * delete it. For flicker hunts: PrintWindow is too slow at 60 fps. */
    { static const char* df = (const char*)1; static int nd = 0;
      if (df == (const char*)1) df = getenv("DIVA_DUMP_FILE");
      if (df && (frames & 15) == 0) {
          if (FILE* f = fopen(df, "rb")) {
              int cnt = 0; if (fscanf(f, "%d", &cnt) != 1 || cnt <= 0) cnt = 30;
              fclose(f); remove(df);
              CreateDirectoryA("f8", nullptr);
              char pf[32]; snprintf(pf, sizeof pf, "dump%02d", ++nd);
              fprintf(stderr, "[DUMP] %s: %d frames from game frame %llu\n", pf, cnt, frames);
              request_dump("f8", pf, cnt);
          } } }
    if (!pressed) return;
    CreateDirectoryA("f8", nullptr);
    if (!s_rd_out || s_rd_out == stderr) {
        s_rd_out = fopen("f8/marks.txt", "a");
        if (!s_rd_out) s_rd_out = stderr;
        else {
            time_t now = time(nullptr); char ts[64];
            strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&now));
            fprintf(s_rd_out, "==== session %s (60 fps patch %s)\n", ts,
                    s_fps_now >= 60 ? "ON" : "off");
        }
    }
    n++;
    time_t now = time(nullptr); char ts[64];
    strftime(ts, sizeof ts, "%H:%M:%S", localtime(&now));
    char prefix[32]; snprintf(prefix, sizeof prefix, "mark%02d", n);
    fprintf(s_rd_out, "[F8] mark %d at %s, game frame %llu -> f8/%s_*.bmp\n", n, ts, frames, prefix);
    fflush(s_rd_out);
    fprintf(stderr, "[F8] mark %d at %s\n", n, ts);
    request_dump("f8", prefix, 4);
    s_rd_force = 1;
}

/* Credits ("CREDIT TITLES", task object 0xDDF934, vtable 0x9F4A10): the game
 * starts them only at the end of the story (func_000CF844, func_00370F48),
 * through func_00090D38. DIVA_TEST_CREDITS=<seconds>: start them that long
 * after the first game frame, over whatever screen is up, to compare their
 * pace at 30 and 60 fps. Debug only. */
void func_00090D38(ppu_context* ctx);

/* Credits task Ctrl (vtable 0x9F4A10 slot 3, r3 = the task object). Every
 * clock of the credits counts game frames: the staff names (timed on the
 * task's frame count, obj+0x40F64), the 3D scene and the character the
 * player moves (frames x 1/30 s, position trails and particles stepped once
 * a frame -- 700+ values). At 60 fps all of it ran twice as fast as the
 * staff roll music. DIVA_CREDITS picks what is done about it:
 *   60 (default): Ctrl runs every frame and each step is halved (below).
 *      Ctrl every other frame made the character judder, and blending the
 *      state between two such steps still looked 30 fps: Ctrl draws while it
 *      steps, so what it drew never saw the blend.
 *   30: the whole game goes back to its native 30 fps while the credits
 *      run (diva_frame_rate_tick), and to 60 fps after.
 *   fast: nothing (2x fast, to compare). */
static unsigned long long s_frames = 0, s_credits_seen = 0;
static int credits_mode(void)   /* 0 fast, 30, 60 */
{
    static int m = -1;
    if (m < 0) {
        const char* e = getenv("DIVA_CREDITS");
        m = !e ? 60 : !strcmp(e, "30") ? 30 : !strcmp(e, "fast") ? 0 : 60;
    }
    return m;
}
static float credits_f(const uint8_t* p)
{
    const uint32_t v = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
    float f; memcpy(&f, &v, 4); return f;
}
static bool credits_blendable(float a, float b)
{
    auto ok = [](float x) { const float m = fabsf(x); return x == 0.0f || (m > 1e-6f && m < 1e7f); };
    if (!ok(a) || !ok(b)) return false;
    if (a * b < 0 && fabsf(a - b) > 1.0f) return false;   /* wrapped angle, flipped sign */
    return true;
}
void func_000964A0_lifted(ppu_context* ctx);
/* Mode 60: Ctrl runs every frame (so whatever it draws is fresh at 60 fps)
 * and each step is made worth half a 30 fps step. Ctrl draws the names and
 * the character while it steps, so blending its state afterwards changes
 * nothing on screen; the step itself has to be halved. After each call, in
 * the memory Ctrl moves (the task object and the scene objects at 0xDA0000):
 *  - a float that moved a little (a step of motion) keeps half its move;
 *  - the frame count (obj+0x40F64) and the scene objects' countdowns, when
 *    they moved by one, are put back every other frame (the 30 fps rate);
 *  - the wait before the next staff line (obj+0x40F60, set to N steps when a
 *    line is read) becomes 2N: holding it back instead lost a step per line,
 *    since it is set again on the very call it runs out (735 lines, 25 s);
 *  - anything else (a new line spawned, a pointer, a flag) is kept as is.
 * Measured: 261.8 s from start to end against 262.3 s at native 30 fps, the
 * names and the character move every frame, the character at the 30 fps
 * speed (DIVA_CREDITS_LOG=1 logs the run time). */
struct CreditsRange { uint32_t lo, size; };
static uint32_t credits_rd(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void credits_wr(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void credits_halve(uint8_t* o, const uint8_t* a, uint32_t size, bool odd, uint32_t obj)
{
    for (uint32_t i = 0; i < size; i += 4) {
        if (!memcmp(a + i, o + i, 4)) continue;
        const uint32_t u0 = credits_rd(a + i), u1 = credits_rd(o + i);
        const int32_t di = (int32_t)(u1 - u0);
        const uint32_t ea = (uint32_t)(o + i - vm_base);
        if (ea == obj + 0x40F60) {                       /* the wait before the next line */
            if ((int32_t)u1 > (int32_t)u0 + 1 && (int32_t)u1 > 0) credits_wr(o + i, u1 * 2);
            continue;
        }
        const bool counter = ea == obj + 0x40F64 || (ea >= 0xDA0000u && ea < 0xDB0000u);
        if (counter && (di == 1 || di == -1)) {
            if (odd) credits_wr(o + i, u0);
            continue;
        }
        const float x = credits_f(a + i), y = credits_f(o + i);
        if (!credits_blendable(x, y) || x == 0.0f || y == 0.0f) continue;
        if (fabsf(y - x) > 0.25f * fmaxf(fabsf(x), fabsf(y))) continue;   /* a jump, not a step */
        const float h = x + 0.5f * (y - x); uint32_t v; memcpy(&v, &h, 4);
        credits_wr(o + i, v);
    }
}
static void credits_step(ppu_context* ctx)
{
    s_credits_seen = s_frames;
    if (credits_mode() != 60 || s_fps_now != 60) { func_000964A0_lifted(ctx); return; }
    const uint32_t obj = (uint32_t)ctx->gpr[3];
    const CreditsRange rs[] = { {obj, 0x41000}, {0xDA0000, 0x10000} };
    enum { N = sizeof rs / sizeof *rs };
    static uint8_t* snap[N];
    for (int i = 0; i < N; i++)
        if (!snap[i] && !(snap[i] = (uint8_t*)malloc(0x41000))) { func_000964A0_lifted(ctx); return; }
    static bool odd = false;
    odd = !odd;
    for (int i = 0; i < N; i++) memcpy(snap[i], vm_base + rs[i].lo, rs[i].size);
    func_000964A0_lifted(ctx);
    if (ctx->gpr[3] & 1) return;     /* over */
    for (int i = 0; i < N; i++) credits_halve(vm_base + rs[i].lo, snap[i], rs[i].size, odd, obj);
}
/* A picture read back from the GPU (Photo Studio, Live Studio photos): r4 x r5. */
extern "C" void rsx_port_guest_read(uint32_t w, uint32_t h);
void func_00315EC8_lifted(ppu_context* ctx);
void func_00315EC8(ppu_context* ctx)
{
    rsx_port_guest_read((uint32_t)ctx->gpr[4], (uint32_t)ctx->gpr[5]);
    func_00315EC8_lifted(ctx);
    rsx_port_guest_read(0, 0);
}

/* Live shows, once per beat: after 4 beats without the right stick the audience
 * goes still with its lights off. func_000289D0(this, 1) is what the stick calls. */
extern "C" volatile int g_diva_live_cheer = 1;
void func_000289D0(ppu_context* ctx);
void func_00028B50_lifted(ppu_context* ctx);
void func_00028B50(ppu_context* ctx)
{
    if (g_diva_live_cheer) {
        const uint64_t self = ctx->gpr[3];
        ctx->gpr[4] = 1;
        func_000289D0(ctx);
        ctx->gpr[3] = self;
        vm_write32(self + 0x38, 0);                /* beats since the last wave */
    }
    func_00028B50_lifted(ctx);
}

void func_000964A0(ppu_context* ctx)
{
    static unsigned long long t0 = 0, last = 0;
    const unsigned long long now = GetTickCount64();
    if (!t0 || s_frames - last > 4) t0 = now;
    last = s_frames;
    credits_step(ctx);
    if ((ctx->gpr[3] & 1) && getenv("DIVA_CREDITS_LOG")) {
        fprintf(stderr, "[credits] over after %.1f s\n", (now - t0) / 1000.0);
        t0 = 0;
    }
}

/* The game's task list: manager at *0xA2F794, its +4 the head of a circular
 * list (node +0 next, +8 task); a task's name is a char[32] at +0x22
 * (func_00054DA4). Read on the game thread between frames, when the game
 * itself is not changing it.
 * DIVA Room: its clocks, the "touch" mini-game (the heart gauge, the dodges),
 * the other mini-games and the gift / drink animations count game frames --
 * at 60 fps all of it ran 2x fast or skipped steps. While any DIVA_ROOM* or
 * MINIGAME* task runs, the room's tasks step at 30 Hz (func_00055878 below),
 * the mini-games at the game's native 30 fps, or
 * with DIVA_ROOM_FPS=30 the whole game goes back to its native 30 fps.
 * DIVA_TASK_TRACE=1 logs each task started or ended. */
static bool task_name_slow(const char* n)
{
    return !strncmp(n, "DIVA_ROOM", 9) || strstr(n, "MINIGAME") != nullptr;
}
static bool task_name_minigame(const char* n);
static bool s_minigame_active = false;
extern "C" void diva_options_select_to_game(int to_game);   /* options_menu.cpp */
extern bool g_edit_open;                                    /* edit_share.cpp */
static bool diva_room_running(void)
{
    static int trace = -1;
    if (trace < 0) trace = getenv("DIVA_TASK_TRACE") ? 1 : 0;
    auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                      (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
    auto ok = [](uint32_t a) { return a >= 0x10000u && a < 0xC0000000u; };
    const uint32_t mgr = rd(0xA2F794);
    if (!ok(mgr)) return false;
    const uint32_t head = rd(mgr + 4);
    if (!ok(head)) return false;
    bool slow = false, mini = false, edit = false, editor = false;
    static std::vector<uint32_t> seen; std::vector<uint32_t> now;
    uint32_t node = rd(head);
    for (int i = 0; i < 1024 && ok(node) && node != head; i++, node = rd(node)) {
        const uint32_t task = rd(node + 8);
        if (!ok(task)) continue;
        char name[33]; memcpy(name, vm_base + task + 0x22, 32); name[32] = 0;
        if (task_name_slow(name)) slow = true;
        if (task_name_minigame(name)) mini = true;
        /* "EDIT HOME", "EDIT_MAIN"..., and Edit mode's own song list */
        if (!strncmp(name, "EDIT", 4) || !strcmp(name, "SELECT SONG DATA")) edit = true;
        if (!strcmp(name, "EDIT_MAIN")) editor = true;
        if (trace) {
            now.push_back(task);
            bool known = false; for (uint32_t t : seen) if (t == task) { known = true; break; }
            if (!known) fprintf(stderr, "[task] + 0x%08X %s\n", task, name);
        }
    }
    if (trace) {
        for (uint32_t t : seen) {
            bool still = false; for (uint32_t u : now) if (u == t) { still = true; break; }
            if (!still) fprintf(stderr, "[task] - 0x%08X\n", t);
        }
        seen.swap(now);
    }
    s_minigame_active = mini;
    diva_options_select_to_game(edit);
    g_edit_open = editor;
    return slow;
}

/* DIVA_ROOM_FPS: 30 = the whole game at 30 fps in the DIVA Room (the safe
 * fallback); unset = 60, with the room's logic at 30 Hz (below). */
static int room_fps_mode(void)
{
    static int m = -1;
    if (m < 0) { const char* e = getenv("DIVA_ROOM_FPS"); m = (e && atoi(e) == 30) ? 30 : 60; }
    return m;
}

/* Task step (0x55878, r3 = the task): while the task runs (+0x10 == 1) it
 * calls Init (vtable +0x08) until it returns true, then Ctrl (+0x0C) once a
 * game frame until it returns true, then Dest (+0x10). Drawing is a separate
 * pass (+0x14, func_00055F90). Above 30 fps, the tasks that time the room's
 * characters get their Ctrl on one frame in fps/30: their scripts, walks,
 * gift and drink events count Ctrl calls, as on the PS3 at 30 fps. The
 * drawing, the characters' motions (ROB_* tasks) and the rest of the room
 * keep the full rate.
 * Only those tasks: the menus at 30 Hz made the kitchen timer's reels
 * (DIVA_ROOM_MENU) and the happiness gauge (DIVA_ROOM_2D) shake a pixel every
 * frame, and with the menus at 60 Hz but the room's manager (or the free
 * mode, DIVA_ROOM_FREE) at 30 Hz a
 * choice made in a menu (a one-frame request) was never seen. The gadgets
 * stay at 60 Hz too: the kitchen timer counts real seconds either way, and
 * at 30 Hz leaving its screen hung.
 * The buttons: the game's "pressed" flags last one game frame, and a press
 * that came on a skipped frame was lost (2 in 3). So the pad is read
 * (func_0034F628 below) on the frames where the room steps only: a press
 * reaches every task on such a frame.
 * DIVA_ROOM_SKIP=0 turns it off (2x fast, to compare);
 * DIVA_ROOM_THROTTLE=<name,...> replaces the list of tasks stepped at 30 Hz;
 * DIVA_ROOM_POLL_LEAD=1 reads the pad one frame before the room's step
 * instead of on it. */
static bool room_throttled(const char* n)
{
    static char list[1024]; static int init = 0;
    if (!init) {
        init = 1;
        const char* e = getenv("DIVA_ROOM_THROTTLE");
        snprintf(list, sizeof list, ",%s,", e ? e :
                 "DIVA_ROOM_CHARACTER,DIVA_ROOM_EVENT,DIVA_ROOM_ONEGAI,DIVA_ROOM_COMM");
    }
    char k[40]; snprintf(k, sizeof k, ",%s,", n);
    return strstr(list, k) != nullptr;
}
/* The mini-games: the whole game at 30 fps. */
static bool task_name_minigame(const char* n)
{
    return strstr(n, "MINIGAME") != nullptr || !strcmp(n, "DIVA_ROOM_GAME");
}
static bool s_room_active = false;
static int room_skip_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("DIVA_ROOM_SKIP"); on = !(e && e[0] == '0'); }
    return on;
}
/* The room steps on frames where s_frames % div == 0. */
static bool room_throttling(int* div)
{
    *div = s_fps_now / 30;
    return room_skip_on() && s_room_active && *div >= 2;
}
/* The touch mode's hand (0x119280, r3 = the pointer, through 0x119C90): shows
 * it for this frame and moves it (+0x64, +0x68) by stick x constant, a step
 * made for 30 fps. Above, the same step scaled down. */
static unsigned s_hand_beat = 0;   /* the last room frame that moved the hand */
void func_00119C90(ppu_context* ctx);
void func_00119280_lifted(ppu_context* ctx);
void func_00119280(ppu_context* ctx)
{
    const uint32_t xy = (uint32_t)ctx->gpr[3] + 0x64;
    int div;
    if (room_throttling(&div) && s_frames % (unsigned)div == 0) s_hand_beat = s_frames;
    const float x = be_float(xy), y = be_float(xy + 4);
    func_00119280_lifted(ctx);
    if (s_fps_now <= 30) return;
    const float k = 30.0f / s_fps_now;
    be_float_put(xy, x + (be_float(xy) - x) * k);
    be_float_put(xy + 4, y + (be_float(xy + 4) - y) * k);
}
void func_00055878_lifted(ppu_context* ctx);
void func_00055878(ppu_context* ctx)
{
    int div;
    if (room_throttling(&div) && s_frames % (unsigned)div != 0) {
        const uint32_t task = (uint32_t)ctx->gpr[3];
        auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                          (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
        if (task >= 0x10000u && task < 0xC0000000u && rd(task + 0x10) == 1 && rd(task + 0xC) == 2) {
            char name[33]; memcpy(name, vm_base + task + 0x22, 32); name[32] = 0;
            /* Touch mode waits for what its menu answers, on one frame: every
             * frame while the menu is open (DIVA_ROOM_MENU +0x78) and just after. */
            static unsigned menu = 0;
            const bool comm = !strcmp(name, "DIVA_ROOM_COMM");
            if (comm && vm_base[0xE2EA38 + 0x78]) menu = s_frames;
            if (room_throttled(name) && !(comm && menu && s_frames - menu < 4)) {   /* the 30 Hz beat: no Ctrl this frame */
                /* ...but the touch mode's hand, which its Ctrl moves and shows
                 * one frame at a time: it blinked at 30 Hz without this. */
                if (comm && s_frames - s_hand_beat < (unsigned)div) {
                    const ppu_context saved = *ctx;
                    func_00119C90(ctx);
                    *ctx = saved;
                }
                return;
            }
        }
    }
    func_00055878_lifted(ctx);
}
/* Raw pad read (0x34F628, from the input manager 0x35127C once a frame):
 * skipped on the frames the room does not step, so the buttons stay as last
 * read and the "pressed" edges fall on the room's frames. */
void func_0034F628_lifted(ppu_context* ctx);
void func_0034F628(ppu_context* ctx)
{
    int div;
    if (room_throttling(&div)) {
        static int lead = -1;
        if (lead < 0) { const char* e = getenv("DIVA_ROOM_POLL_LEAD"); lead = e && e[0] == '1'; }
        if ((s_frames + (unsigned)lead) % (unsigned)div != 0) return;
    }
    func_0034F628_lifted(ctx);
}

/* The game's frame count (0x422AC). One reader, the DIVA Room's countdown in
 * half minutes (0x1448FC): one less when count % 900 == 0, 30 s at 30 fps. It
 * is called every frame or on the room's frames only, so: 0 once every 900
 * frames at 30 fps, else 1. */
void func_000422AC(ppu_context* ctx)
{
    static unsigned last = 0;
    const unsigned beat = s_frames / (unsigned)(s_fps_now > 30 ? s_fps_now / 30 : 1);
    ctx->gpr[3] = beat % 900 != 0 || beat == last;
    if (!ctx->gpr[3]) last = beat;
}

/* Held buttons and sticks (0x34D308, r5 = the step): the delay before the
 * repeat, its interval and the double press window count game frames at 30
 * fps, so above that lists and Edit mode's timeline scrolled 2x fast. The
 * step is 1 on one frame in fps/30, 0 on the others. */
void func_0034D308_lifted(ppu_context* ctx);
void func_0034D308(ppu_context* ctx)
{
    const int div = s_fps_now / 30;
    if (div >= 2 && s_frames % (unsigned)div != 0) ctx->gpr[5] = 0;
    func_0034D308_lifted(ctx);
}

/* Edit mode's own stick controls: a fixed step at each call, one call a
 * frame, so 2x fast at 60 fps. They act on one frame in fps/30; the others
 * give the last answer again (whether the stick took the frame), which the
 * callers use to skip the buttons. */
static void edit_stick(ppu_context* ctx, void (*step)(ppu_context*), uint64_t* answer)
{
    const int div = s_fps_now / 30;
    if (div >= 2 && s_frames % (unsigned)div != 0) { ctx->gpr[3] = *answer; return; }
    step(ctx);
    *answer = ctx->gpr[3];
}
void func_001C8750_lifted(ppu_context* ctx);   /* the timeline: 1 or 3 frames; 1 = stick at rest */
void func_001C8750(ppu_context* ctx) { static uint64_t a = 1; edit_stick(ctx, func_001C8750_lifted, &a); }
void func_001E91F0_lifted(ppu_context* ctx);   /* a pair of values; 0 = stick at rest */
void func_001E91F0(ppu_context* ctx) { static uint64_t a = 0; edit_stick(ctx, func_001E91F0_lifted, &a); }
void func_00181528_lifted(ppu_context* ctx);   /* the camera; 0 = stick at rest */
void func_00181528(ppu_context* ctx) { static uint64_t a = 0; edit_stick(ctx, func_00181528_lifted, &a); }

/* Star notes (0x440630, r3 = the stick reader, r4 = 0 or 1, the stick): a flick
 * is a move of more than 60, 30 or 5 (the sensitivity option) since the last
 * frame, a frame being 1/30 s. At 60 fps a move half as fast was no flick any
 * more: the position compared with (+0x88, x y) is the one of 1/30 s ago. */
void func_00440630_lifted(ppu_context* ctx);
void func_00440630(ppu_context* ctx)
{
    static uint64_t was[2][4];       /* the last positions, by frame */
    static unsigned n[2];
    const unsigned stick = ctx->gpr[4] & 1, div = s_fps_now >= 120 ? 4 : s_fps_now / 30;
    const uint32_t reader = (uint32_t)ctx->gpr[3], last = reader + 0x88 + 8 * stick;
    if (vm_read16(reader) & 2) {     /* it has a last position */
        was[stick][n[stick]++ % 4] = vm_read64(last);
        if (div > 1 && n[stick] >= div) vm_write64(last, was[stick][(n[stick] - div) % 4]);
    } else n[stick] = 0;
    func_00440630_lifted(ctx);
}

/* DIVA_TEST_AUTOPLAY=1: plays the notes at their exact time, to test what follows a
 * cleared song without a player. Debug only. func_004425A8 judges one note, every
 * frame (r3 = the game, r4 = the note): the pad's bits and the flicks it reads are
 * set for this call only. Note +0x14 kind, +0x18 seconds left, +0xA0 being held,
 * +0xA4 seconds left to hold; pad (+0xC) +0x1A down, +0x1C pressed, +0x1E released. */
void func_004425A8_lifted(ppu_context* ctx);
void func_004425A8(ppu_context* ctx)
{
    static const bool autoplay = getenv("DIVA_TEST_AUTOPLAY") != nullptr;
    const uint32_t game = (uint32_t)ctx->gpr[3], note = (uint32_t)ctx->gpr[4];
    if (!autoplay || !note) { func_004425A8_lifted(ctx); return; }
    const uint32_t pad = vm_read32(game + 0xC), kind = vm_read32(note + 0x14);
    const uint64_t was = vm_read64(pad + 0x18);
    const uint32_t flick = vm_read32(game + 0x2EB4);
    const uint16_t held = vm_read8(note + 0xA0) ? vm_read16(note + 0x84) : 0;
    uint16_t press = 0;
    uint32_t dir = 0;
    if (!held && credits_f(vm_base + note + 0x18) <= 0) {
        if (kind == 0x18) press = 4;                                     /* any button */
        else if (kind <= 7) press = (uint16_t)(0x44 << (kind & 3));      /* a shape and its arrow */
        else if (kind <= 11 || (kind >= 0x19 && kind <= 0x1C)) press = (uint16_t)(4 << (kind <= 11 ? kind - 8 : kind - 0x19));
        else dir = kind == 14 ? 3 : 1;                                   /* stars; 14: both sticks */
    }
    vm_write16(pad + 0x1A, press | held);
    vm_write16(pad + 0x1C, press);
    vm_write16(pad + 0x1E, held && credits_f(vm_base + note + 0xA4) <= 0 ? held : 0);
    vm_write32(game + 0x2EB4, dir);
    func_004425A8_lifted(ctx);
    vm_write64(pad + 0x18, was);
    const int judged = (int)ctx->gpr[3];                                 /* 0 COOL ... 8 missed, 9 not yet */
    if (judged >= 1 && judged <= 8)
        fprintf(stderr, "[autoplay] kind %u: %d, %.3f s left, held %x, pressed %x\n", kind, judged, credits_f(vm_base + note + 0x18), held, press);
    vm_write32(game + 0x2EB4, flick);
}

static void diva_frame_rate_tick(void)
{
    s_frames++;
    if (!s_fps_patched) return;
    const bool room60 = room_fps_mode() == 60;
    /* The credits run at 30 fps (DIVA_CREDITS=30) or at 60 with each step
     * halved (the default; at 120 fps the game drops to 60 for them). */
    const bool credits = s_credits_seen && s_frames - s_credits_seen < 4;
    s_room_active = diva_room_running();
    const bool room = s_room_active && (!room60 || s_minigame_active);
    const int mode = credits_mode();
    int want = s_fps_max;
    if (room) want = 30;
    else if (credits && mode == 30) want = 30;
    else if (credits && mode == 60 && want > 60) want = 60;
    if (want == s_fps_now) return;
    diva_set_fps(want);
    printf("[diva] %s: %d fps\n", room ? "DIVA Room" : credits ? "credits" : "frame rate now", want);
}

static void diva_test_credits_tick(ppu_context* ctx)
{
    static long long at = -2, t0 = 0;
    if (at == -2) { const char* e = getenv("DIVA_TEST_CREDITS"); at = e ? atoll(e) * 1000 : -1; t0 = (long long)GetTickCount64(); }
    if (at < 0 || (long long)GetTickCount64() - t0 < at) return;
    at = -1;
    fprintf(stderr, "[diva] DIVA_TEST_CREDITS: starting the credits\n");
    ppu_context saved = *ctx;
    ctx->lr = 0;
    func_00090D38(ctx);
    *ctx = saved;
}

extern "C" uint32_t cellGcm_fifo_flips_behind(void);
extern "C" void cellGcm_fifo_kick(void);
extern "C" uint32_t cellGcm_fifo_at(void);
extern volatile int g_diva_walker_idle;   /* main.cpp: the thread that draws waits for work */
void func_006AF174_lifted(ppu_context* ctx);
void diva_unlock_tick(void);   /* unlock_all.cpp */

/* A song's clock (0xF5B538: flags, +4 the time) follows its music when bit 8
 * is set. Seen once, never again: it stood still for ever after a few seconds
 * of song, the game going on around it. Say what the music player was doing. */
static void song_watch()
{
    static uint32_t last; static unsigned long long moved; static bool said;
    auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 | (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
    const unsigned long long now = GetTickCount64();
    const uint32_t t = rd(0xF5B53C);
    if ((vm_base[0xF5B539] & 0xE) != 0xA || t != last) { last = t; moved = now; said = false; return; }   /* 2 runs, 4 paused, 8 follows the music */
    if (said || now - moved < 3000) return;
    said = true;
    const uint32_t player = 0xF5B450, slot = rd(player + 0x60), box = slot ? rd(slot) : 0, ogg = box ? rd(box) : 0;
    fprintf(stderr, "[diva] the song's clock stands still at %.3f s: player %08X", be_float(0xF5B53C), rd(player));
    if (ogg) fprintf(stderr, " ogg state %u, asked %u, paused %u, read %u, decoded %u of %u, end %u, time %08X%08X",
                     rd(ogg + 0xBC), rd(ogg + 0xC0), rd(ogg + 0xF8), rd(ogg + 0x58), rd(ogg + 0x5C), rd(ogg + 0x50), rd(ogg + 0x48), rd(ogg + 0xF0), rd(ogg + 0xF4));
    fprintf(stderr, "\n");
    fflush(stderr);
}
void func_006AF174(ppu_context* ctx)
{
    static int sync = -1;
    if (sync < 0) { const char* e = getenv("DIVA_60FPS_SYNC"); sync = !(e && e[0] == '0'); }
    if (sync && s_fps_now >= 60) {
        auto t0 = std::chrono::steady_clock::now();
        /* Wake the walker first: it otherwise idles up to 4 ms before it
         * reaches the flip this wait is for, every frame. */
        if (cellGcm_fifo_flips_behind() > 1) cellGcm_fifo_kick();
        /* Give up only when it stands still: a frame can take a slow GPU more
         * than 250 ms, and a game that goes on writes over commands not drawn
         * yet (seen with Mesa's software renderer: garbage jumps and draws). */
        auto moved = t0;
        uint32_t at = cellGcm_fifo_at();
        while (cellGcm_fifo_flips_behind() > 1) {
            const auto now = std::chrono::steady_clock::now();
            if (at != cellGcm_fifo_at()) { at = cellGcm_fifo_at(); moved = now; }
            if (now - moved > std::chrono::milliseconds(g_diva_walker_idle ? 250 : 10000)) {
                static unsigned n = 0;
                if (n++ < 8) fprintf(stderr, "[diva] 60 fps: RSX still %u flips behind and not moving\n",
                                     cellGcm_fifo_flips_behind());
                break;
            }
            cellGcm_fifo_kick();   /* it may have gone back to idle since */
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        /* PERF=1: how long the guest waited here, per 120 frames. */
        static int perf = -1;
        if (perf < 0) perf = getenv("PERF") ? 1 : 0;
        if (perf) {
            static double tot = 0, mx = 0; static unsigned n = 0, waits = 0;
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            tot += ms; if (ms > mx) mx = ms; if (ms > 1.0) waits++;
            if (++n == 120) {
                fprintf(stderr, "[diva] 60 fps sync: %u/120 frames waited >1 ms, %.1f ms total, max %.1f ms\n",
                        waits, tot, mx);
                tot = mx = 0; n = waits = 0;
            }
        }
    }
    diva_f8_tick();
    diva_ramdiff_tick();
    diva_stepscan_tick();
    diva_peek_tick();
    diva_watch_tick();
    diva_altscan_tick();
    diva_test_credits_tick(ctx);
    diva_unlock_tick();
    song_watch();
    diva_frame_rate_tick();
    if (s_fps_now >= 120) {
        /* 120 fps: the limiter waits for no vblank (step 0); one frame every
         * 1/119.88 s from here. Sleep(1) (1 ms timer resolution) while more
         * than 1.5 ms remain, then yield; a gap over 50 ms (a load) restarts
         * the beat instead of rushing frames to catch up. */
        using clk = std::chrono::steady_clock;
        static clk::time_point next{};
        const auto period = std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(1001.0 / 120000.0));
        clk::time_point now = clk::now();
        if (next == clk::time_point{} || now - next > std::chrono::milliseconds(50) || next - now > std::chrono::milliseconds(50))
            next = now;
        while (now < next) {
            if (next - now > std::chrono::microseconds(1500)) Sleep(1); else SwitchToThread();
            now = clk::now();
        }
        next += period;
    }
    /* PERF=1: per 120 frames, the game's own work between two limiter calls
     * vs the time the limiter itself (vblank pacing) holds the frame. */
    static int perf2 = -1;
    if (perf2 < 0) perf2 = getenv("PERF") ? 1 : 0;
    /* HITCH_MS=<n>: log each game frame whose own work took longer than n ms. */
    static double hitch = -1;
    if (hitch < 0) { const char* e = getenv("HITCH_MS"); hitch = e ? atof(e) : 0; }
    if (!perf2 && hitch <= 0) { func_006AF174_lifted(ctx); return; }
    using clk = std::chrono::steady_clock;
    static clk::time_point prev_exit; static bool have = false;
    static double work = 0, lim = 0, wmax = 0; static unsigned n = 0, over = 0;
    const clk::time_point t1 = clk::now();
    if (have) { const double w = std::chrono::duration<double, std::milli>(t1 - prev_exit).count();
                work += w; if (w > wmax) wmax = w; if (w > 16.0) over++;
                if (hitch > 0 && w > hitch) {
                    static clk::time_point t0 = t1;
                    SYSTEMTIME st; GetLocalTime(&st);
                    fprintf(stderr, "[HITCH] game %02u:%02u:%02u.%03u t=%.0f ms work %.1f ms\n",
                            st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                            std::chrono::duration<double, std::milli>(t1 - t0).count(), w);
                } }
    func_006AF174_lifted(ctx);
    prev_exit = clk::now(); have = true;
    lim += std::chrono::duration<double, std::milli>(prev_exit - t1).count();
    if (++n == 120 && perf2) {
        fprintf(stderr, "[diva] frame split: work %.1f ms avg (max %.1f, %u/120 > 16 ms) | limiter %.1f ms avg\n",
                work / 120, wmax, over, lim / 120);
        work = lim = wmax = 0; n = over = 0;
    }
}

/* 60 fps: motion playback speed. Each motion object (character animation)
 * advances its frame by a speed at obj+0x36C, taken from a requested speed at
 * obj+0x374 when one is set (func_0046DAC0, once a frame, then func_0046DB9C
 * adds it). Motions are authored at 60 frames a second. The PV sets the speed
 * from the measured frame rate (60/59.94 at 60 fps), but the reset
 * (func_0044C6D0) defaults it to 2.0 -- two motion frames per 30 fps game
 * frame -- and screens such as the results keep that default: Miku moved at
 * double speed there at 60 fps. At 60 fps an exact +-2.0 can only be that
 * 30 fps constant; scale it here (60 / fps), before anything reads it.
 * The value written is remembered per field, so when the rate changes (the
 * credits drop 120 -> 60 or 60 -> 30) an object already set up gets the new
 * rate's value instead of keeping the old one. */
static std::unordered_map<uint32_t, int> s_motion_fps;   /* field -> rate its default was scaled for */
static void motion_default(uint32_t ea, int fps)
{
    uint8_t* p = vm_base + ea;
    const uint32_t raw = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
    float v; memcpy(&v, &raw, 4);
    auto it = s_motion_fps.find(ea);
    int from;
    if (std::fabs(v) == 2.0f) from = 30;               /* the game's (re)set 30 fps default */
    else if (it != s_motion_fps.end() && std::fabs(v) == 60.0f / (float)it->second) from = it->second;
    else {                                              /* the game's own speed */
        if (it != s_motion_fps.end()) s_motion_fps.erase(it);
        return;
    }
    if (from == fps) return;
    const float nv = (v < 0 ? -60.0f : 60.0f) / (float)fps;
    uint32_t w; memcpy(&w, &nv, 4);
    p[0] = (uint8_t)(w >> 24); p[1] = (uint8_t)(w >> 16); p[2] = (uint8_t)(w >> 8); p[3] = (uint8_t)w;
    if (fps == 30) s_motion_fps.erase(ea); else s_motion_fps[ea] = fps;
}
/* A speed is per game frame: after a live rate change (the F1 menu) a motion
 * already playing kept the old rate's speed (60 -> 120: Miku at Home 2x
 * fast). Each object's rate is remembered and its speeds scaled on a change. */
static void be_float_scale(uint32_t ea, float k)
{
    const float f = be_float(ea);
    if (f == f && f != 0.0f && fabsf(f) < 1000.0f) be_float_put(ea, f * k);
}
void func_0046DAC0_lifted(ppu_context* ctx);
void func_0046DAC0(ppu_context* ctx)
{
    static std::mutex m;
    const uint32_t obj = (uint32_t)ctx->gpr[3];
    {
        std::lock_guard<std::mutex> lock(m);
        /* Only an object stepped on the last frames: one met again later
         * (the same address reused for a new character) has its speed set
         * for the rate in force and is left alone. A field still holding a
         * scaled 30 fps default is left to motion_default (scaled once). */
        struct Seen { int rate; unsigned long long frame; };
        static std::unordered_map<uint32_t, Seen> rate_of;
        Seen& seen = rate_of[obj];
        int& was = seen.rate;
        if (s_frames - seen.frame > 4) was = 0;
        seen.frame = s_frames;
        if (was && was != s_fps_now) {
            const float k = (float)was / (float)s_fps_now;
            for (uint32_t ea : { obj + 0x36C, obj + 0x374 }) {
                auto it = s_motion_fps.find(ea);
                const float v = std::fabs(be_float(ea));
                if (v == 2.0f || (it != s_motion_fps.end() && v == 60.0f / (float)it->second)) continue;
                be_float_scale(ea, k);
            }
            static int said = 0;
            if (getenv("DIVA_MOTION_TRACE") && said++ < 40)
                fprintf(stderr, "[motion] obj=0x%08X %d -> %d fps: speed %g, asked %g\n", obj, was, s_fps_now,
                        be_float(obj + 0x36C), be_float(obj + 0x374));
        }
        was = s_fps_now;
        motion_default(obj + 0x36C, s_fps_now);
        motion_default(obj + 0x374, s_fps_now);
    }
    func_0046DAC0_lifted(ctx);
    /* DIVA_ROOM_MOTION_TRACE=1: each speed change of a motion object while a
     * DIVA Room task runs, with the caller (debug). */
    static int rtrace = -1;
    if (rtrace < 0) rtrace = getenv("DIVA_ROOM_MOTION_TRACE") ? 1 : 0;
    if (rtrace && s_room_active) {
        static std::unordered_map<uint32_t, uint32_t> last;
        static unsigned lines = 0;
        const uint32_t sp = (uint32_t)vm_base[obj + 0x36C] << 24 | (uint32_t)vm_base[obj + 0x36D] << 16 |
                            (uint32_t)vm_base[obj + 0x36E] << 8 | vm_base[obj + 0x36F];
        auto it = last.find(obj);
        if ((it == last.end() || it->second != sp) && lines++ < 400) {
            fprintf(stderr, "[rmotion] f=%llu fps=%d obj=0x%08X speed %g asked %g\n", s_frames, s_fps_now, obj,
                    be_float(obj + 0x36C), be_float(obj + 0x374));
            fflush(stderr);
        }
        last[obj] = sp;
    }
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
    auto rdq = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                       (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
    const uint32_t q_before = on ? rdq(obj + 0x264) : 0;
    func_0037A46C_lifted(ctx);
    /* DIVA_MOVIE_TRACE=2: one line a second -- pick calls, pictures shown,
     * pictures dropped late (queue shrank without a pick), queue depth and the
     * time asked for. */
    if (on && getenv("DIVA_MOVIE_TRACE")[0] == '2') {
        static unsigned long long t0 = 0; static unsigned calls = 0, shown = 0, dropped = 0, qmax = 0, empty = 0;
        const uint32_t q_after = rdq(obj + 0x264);
        calls++; if (ctx->gpr[3] == 1 && rdq(obj + 0x268)) shown++;
        if (q_before > q_after) dropped += q_before - q_after - ((ctx->gpr[3] == 1 && rdq(obj + 0x268)) ? 1 : 0);
        if (q_before > qmax) qmax = q_before;
        if (!q_before) empty++;
        const unsigned long long t = GetTickCount64();
        if (!t0) t0 = t;
        if (t - t0 >= 1000) {
            fprintf(stderr, "[movie2] t=%llu calls=%u shown=%u dropped=%u qmax=%u empty=%u time=%llu\n",
                    t, calls, shown, dropped, qmax, empty, r5);
            t0 = t; calls = shown = dropped = qmax = empty = 0;
        }
    }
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
/* 60 fps: the gate is "16.67 ms since the previous game frame" (obj+0x58 now,
 * obj+0x60 prev, set by the clock update 0x3776E0), so the player takes a new
 * picture every game frame (or skips one when vblank jitter makes a frame
 * 16.4 ms). A movie without a timeline (the opening: ~30 pictures a second,
 * 2787 for 91 s of music) then ran up to 2x fast. For those, drive the gate
 * from our own 29.97 Hz clock: open it (prev = now - 20 ms) when a picture is
 * due, give a 8 ms margin for jitter, close it (prev = now) otherwise. The
 * texture keeps the last picture and the post step (0x377D24) only releases
 * what was picked.
 * PV movies (Decorator's pv_739.avc is the whole stage background) need it
 * too. Their "now" is the song's audio position, which moves in 5.33 ms audio
 * blocks: 16.0 ms (3 blocks) on most 60 fps frames, 21.3 ms on the others, so
 * the 16.67 ms gate opened only ~10 times a second. Three picture buffers at
 * 10 picks a second fell behind the 29.97 Hz movie from the first second;
 * every picture then arrived with a frame tag older than the timeline and was
 * dropped, and the background stayed on the last picture shown (the opening
 * sky) for the rest of the song. The timeline tags (obj+0x6C, one per ~2 s
 * segment) still decide which pictures match; this only restores the 30 picks
 * a second the game makes at 30 fps. DIVA_MOVIE_PACE_PV=0: old behaviour. */
static uint64_t be64_at(uint32_t ea)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = v << 8 | vm_base[ea + i];
    return v;
}
static void be64_put(uint32_t ea, uint64_t v)
{
    for (int i = 7; i >= 0; i--) { vm_base[ea + i] = (uint8_t)v; v >>= 8; }
}

void func_00376E44(ppu_context* ctx)
{
    static unsigned n = 0;
    const uint32_t obj = (uint32_t)ctx->gpr[3];
    static int pace_pv = -1;
    if (pace_pv < 0) { const char* e = getenv("DIVA_MOVIE_PACE_PV"); pace_pv = !(e && e[0] == '0'); }
    const bool paced = s_fps_now >= 60 &&
        (pace_pv || be64_at(obj + 0x78) >> 32 == (be64_at(obj + 0x78) & 0xFFFFFFFFu));
    if (paced) {
        const uint64_t ms = 1000000, period = 33366667;   /* ns; 1001/30000 s */
        static uint64_t due = 0;
        const uint64_t now = be64_at(obj + 0x58), prev = be64_at(obj + 0x60);
        if (!due || now + 200 * ms < due || now > due + 200 * ms) due = now;   /* (re)start */
        const bool open = now + 8 * ms >= due && now >= 20 * ms;
        be64_put(obj + 0x60, open ? now - 20 * ms : now);
        func_00376E44_lifted(ctx);
        if (be64_at(obj + 0x58) == now) be64_put(obj + 0x60, prev);
        if (open && vm_base[obj + 0x85]) due += period;
    } else {
        func_00376E44_lifted(ctx);
    }
    if (movie_trace_on() && (n < 40 || n % 300 == 0)) {
        auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                          (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
        auto rd64 = [&](uint32_t a) { return (unsigned long long)rd(a) << 32 | rd(a + 4); };
        fprintf(stderr, "[movie] render #%u (obj=0x%08X) player=0x%X state=%d now=%llu prev=%llu"
                        " 6c=%u picked=%u shown=%u paced=%d table=[0x%X,0x%X)\n",
                n, obj, rd(obj + 0x40), (int)rd(obj + 0x3c), rd64(obj + 0x58), rd64(obj + 0x60),
                rd(obj + 0x6c), vm_base[obj + 0x85], vm_base[obj + 0x84], (int)paced,
                rd(obj + 0x78), rd(obj + 0x7c));
    }
    n++;
}

/* 2D (AET) manager update (0x29BC24, r3 = manager). Its std::map at +0x60
 * (node: left +0, parent +4, right +8, nil flag +0x1F1) holds the AET
 * objects at node+0xC; each is drawn at its time node+0x84 (obj+0x78).
 * DIVA_AET_TRACE=1: log the first objects' time every 30 calls. */
void func_0029BC24_lifted(ppu_context* ctx);
void func_0029BC24(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) on = getenv("DIVA_AET_TRACE") ? 1 : 0;
    const uint32_t mgr = (uint32_t)ctx->gpr[3];
    func_0029BC24_lifted(ctx);
    if (!on) return;
    static unsigned n = 0;
    /* DIVA_AET_TRACE=2: every call, every object, with the time-step fields
     * (obj = node+0xC: +0x14 loop start, +0x18 end, +0x1C flags, +0x74 t). */
    static int all = -1;
    if (all < 0) { const char* e = getenv("DIVA_AET_TRACE"); all = e && atoi(e) == 2; }
    if (!all && n++ % 30) return;
    if (all) n++;
    auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                      (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
    auto rf = [&](uint32_t a) { uint32_t v = rd(a); float f; memcpy(&f, &v, 4); return f; };
    const uint32_t head = rd(mgr + 0x60);
    uint32_t node = rd(head);
    fprintf(stderr, "[aetmgr] #%u mgr=0x%08X:", n, mgr);
    for (int i = 0; i < (all ? 200 : 6) && node && node != head && !vm_base[node + 0x1F1]; i++) {
        if (all) fprintf(stderr, " [%X t=%g/%g s=%g e=%g f=%X]", node, rf(node + 0x80), rf(node + 0x84),
                         rf(node + 0x20), rf(node + 0x24), rd(node + 0x28));
        else fprintf(stderr, " [0x%08X t=%g]", node, rf(node + 0x84));
        uint32_t r = rd(node + 8);                       /* in-order successor */
        if (!vm_base[r + 0x1F1]) { while (!vm_base[rd(r) + 0x1F1]) r = rd(r); node = r; }
        else { uint32_t p = rd(node + 4); while (p != head && node == rd(p + 8)) { node = p; p = rd(p + 4); } node = p; }
    }
    fprintf(stderr, "\n");
}

/* 2D (AET) object time step (0x29C368, r3 = object: +0x14 loop start, +0x18
 * end, +0x1C flags, +0x74 time). AET data runs at 60 frames/s: at 30 fps the
 * time steps by 2 from the loop start and wraps once it passes the end, so
 * with an odd (end - start) the end frame itself is never shown. At 60 fps
 * (step 1) it is, and for some loops that frame is empty: the in-game
 * difficulty label (loop 65..80) vanished one frame in 16. At 60 fps a loop
 * that lands exactly on a frame the 30 fps game never reaches wraps there. */
void func_0029C368_lifted(ppu_context* ctx);
void func_0029C368(ppu_context* ctx)
{
    const uint32_t obj = (uint32_t)ctx->gpr[3];
    func_0029C368_lifted(ctx);
    if (s_fps_now < 60) return;
    auto rd = [](uint32_t a) { return (uint32_t)vm_base[a] << 24 | (uint32_t)vm_base[a + 1] << 16 |
                                      (uint32_t)vm_base[a + 2] << 8 | vm_base[a + 3]; };
    auto rf = [&](uint32_t a) { uint32_t v = rd(a); float f; memcpy(&f, &v, 4); return f; };
    const uint32_t flags = rd(obj + 0x1C);
    if (!(flags & 0x10000u) || (flags & 0x4u)) return;          /* not looping / paused */
    const float s = rf(obj + 0x14), e = rf(obj + 0x18), t = rf(obj + 0x74);
    if (std::fmod(e - s, 2.0f) != 1.0f) return;                 /* end reachable at 30 fps */
    const bool reverse = (flags & 0x2u) != 0;
    if (t != (reverse ? s : e)) return;
    float w = reverse ? e : s; uint32_t v; memcpy(&v, &w, 4);
    vm_base[obj + 0x74] = (uint8_t)(v >> 24); vm_base[obj + 0x75] = (uint8_t)(v >> 16);
    vm_base[obj + 0x76] = (uint8_t)(v >> 8);  vm_base[obj + 0x77] = (uint8_t)v;
}

/* Motion speed set-and-apply (0x47A9A0, r3 = motion object, f1 = speed).
 * DIVA_MOTION_TRACE=1: log the speed and the caller. */
void func_0047A9A0_lifted(ppu_context* ctx);
void func_0047A9A0(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) on = getenv("DIVA_MOTION_TRACE") ? 1 : 0;
    static unsigned n = 0;
    if (on && n++ < 200)
        fprintf(stderr, "[motion] set speed %g obj=0x%08llX lr=0x%llX\n", ctx->fpr[1],
                (unsigned long long)ctx->gpr[3], (unsigned long long)ctx->lr);
    func_0047A9A0_lifted(ctx);
}

/* Requested motion speed (0x47A980, r3 = motion object, f1 = speed; applied
 * by func_0046DAC0 next frame). DIVA_MOTION_TRACE=1: log speed and caller. */
void func_0047A980_lifted(ppu_context* ctx);
void func_0047A980(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) on = getenv("DIVA_MOTION_TRACE") ? 1 : 0;
    static unsigned n = 0;
    if (on && n++ < 300)
        fprintf(stderr, "[motion] request speed %g obj=0x%08llX lr=0x%llX\n", ctx->fpr[1],
                (unsigned long long)ctx->gpr[3], (unsigned long long)ctx->lr);
    func_0047A980_lifted(ctx);
}

/* ------------------------------------------------------------------------
 * Start-up logos ("Presented by SEGA", Crypton). func_005CDF98 steps the
 * logo screen, state at +0x60: 0-1 load, 2-9 the two logos (timers at +0x58,
 * the AET at +0x2C), 10 last logo done -> func_0060AF44 starts what follows,
 * 11-13 wait and fade, 14 done. With the option on, a logo state jumps to
 * the end of 10 (the logos are not shown, the rest runs as usual).
 * DIVA_LOGO_TRACE=1 prints each state change.
 * ---------------------------------------------------------------------- */
static uint32_t be32(uint32_t ea)
{
    const uint8_t* p = vm_base + ea;
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void be32_put(uint32_t ea, uint32_t v)
{
    uint8_t* p = vm_base + ea;
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

extern "C" volatile int g_diva_skip_logos = 0;
void func_0060AF44(ppu_context* ctx);
void func_005CDF98_lifted(ppu_context* ctx);
void func_005CDF98(ppu_context* ctx)
{
    static int trace = -1;
    if (trace < 0) trace = getenv("DIVA_LOGO_TRACE") ? 1 : 0;
    const uint32_t obj = (uint32_t)ctx->gpr[3];
    const uint32_t st = be32(obj + 0x60);
    if (g_diva_skip_logos && st >= 2 && st <= 9) {
        if (trace) fprintf(stderr, "[logo] skip from state %u\n", st);
        const uint64_t lr = ctx->lr;
        func_001556BC(ctx);
        ctx->gpr[3] = be32(0x9BE0D0);
        ctx->lr = lr; func_0060AF44(ctx);
        be32_put(obj + 0x60, 11);
        ctx->lr = lr;
        return;
    }
    func_005CDF98_lifted(ctx);
    const uint32_t st2 = be32(obj + 0x60);
    if (trace && st2 != st) fprintf(stderr, "[logo] state %u -> %u at %llu ms\n", st, st2, (unsigned long long)GetTickCount64());
}

/* ------------------------------------------------------------------------
 * Player's birthday. func_000D03D4 (DIVA Room entry) compares today's MMDD
 * with the characters' birthdays and the player's (u32 at 0xFFCB18 in the
 * profile; the game leaves it at 101 = Jan 1 and has no screen to set it).
 * g_diva_birthday (options menu, MMDD, 0 = leave it) is written there first.
 * ---------------------------------------------------------------------- */
extern "C" volatile int g_diva_birthday = 0;
void func_000D03D4_lifted(ppu_context* ctx);
void func_000D03D4(ppu_context* ctx)
{
    const int b = g_diva_birthday;
    if (b >= 101 && b <= 1231) be32_put(0xFFCB18, (uint32_t)b);
    func_000D03D4_lifted(ctx);
}
