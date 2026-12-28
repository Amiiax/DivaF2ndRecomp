/*
 * ps3recomp game project -- entry point template.
 *
 * This is the runner. It boots a lifted title through the toolkit's PPU
 * scaffold: allocate the flat guest VM, load the PPU ELF named on the command
 * line, register the lifted function table and the HLE NID handlers, start a
 * frame clock, and dispatch the entry OPD.
 *
 * The scaffold does the work; nothing below reimplements it. ppu_load_elf,
 * ppu_recomp_register, ppu_hle_init, ppu_sysprx_register, ppu_fs_register,
 * lv2_init_syscalls and ppu_run all come from the toolkit, compiled into this
 * project from PS3RECOMP_DIR (see CMakeLists.txt). What is left here is the
 * part a port owns: which backend to present through, how the frame clock is
 * paced, and whatever diagnostics the title turns out to need.
 *
 * runtime/ppu/tests/boot_main.cpp in the toolkit is the same boot in its
 * fully-instrumented form -- crash filter, hang watchdog, guest-PC sampling
 * profiler. Read it when a boot goes wrong; copy from it what the title
 * needs. It is deliberately not what a fresh project starts with.
 *
 * The one part that IS duplicated from it is the frame clock below, because a
 * port is expected to change its pacing and a shared one would be the wrong
 * shape for that. It was copied faithfully, comments and all. If a pacing bug
 * is fixed in one of the two, look at the other.
 *
 * This builds on Windows, macOS and Linux. CI builds and runs it against the
 * boot smoke title on the last two, and compile-checks it against clang-cl on
 * the first (tools/check_ppu_scaffold.py).
 */

/* The lifter's generated header, which declares ppu_context and the function
 * table. It comes first: everything below is written against that struct. */
#include "ppu_recomp.h"

/* The Win32 names -- Sleep, GetTickCount64, CreateThread, InterlockedIncrement,
 * VirtualAlloc, the scalar typedefs -- from one place. On Windows this is a
 * passthrough to <windows.h>; off Windows the toolkit's shim supplies the same
 * names over pthreads and mmap, so the call sites below are written once. */
#include "win32_compat.h"

#include "port_extension.h"   /* optional build extensions (PORT_EXTENSIONS) */

#include <atomic>
#include <filesystem>
#include <cstdlib>   /* std::atexit: libc++ declares it here only */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <locale.h>
#include "guest_arena.h"   /* the 4 GB aligned guest arena, see alloc_guest_vm */
#endif
#ifdef __ANDROID__
#include <SDL2/SDL.h>        /* its SDL_main.h renames main: the activity calls it */
#include <unistd.h>
#endif

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>   /* the main thread's run loop, see run_guest */
#include <pthread.h>
#endif

#ifdef _WIN32
/* timeBeginPeriod: <windows.h> arrives with WIN32_LEAN_AND_MEAN set, which
 * excludes the multimedia timer API, so it is asked for by name -- and after
 * windows.h, since timeapi.h uses UINT. No shim exists off Windows because
 * there is nothing to shim: the 15.6 ms default timer granularity this works
 * around is a Windows problem. */
#include <timeapi.h>
#endif

/* ---------------------------------------------------------------------------
 * What the scaffold gives this file
 * -----------------------------------------------------------------------*/
extern "C" {
uint32_t ppu_load_elf(const char* path);      /* ELF -> guest RAM, returns entry OPD */
void diva_apply_60fps(void);                  /* game_hooks.cpp */
void     ppu_recomp_register(void);           /* generated: lifted table -> address map */
void     ppu_hle_init(void);                  /* firmware import NID -> HLE handler */
void     ppu_sysprx_register(void);           /* boot-critical CRT (sys_initialize_tls, ...) */
void     ppu_fs_register(void);               /* cellFs over the real game directory */
void     lv2_init_syscalls(void);             /* the lv2 syscall table */
void     cellGame_init_from_paramsfo(const char* sfo_path);  /* libs/system/cellGame.c */
int      ppu_run(uint32_t entry_opd, uint32_t stack_top);

/* This project's own: load whatever real system PRX modules the title needs
 * into guest RAM and register their exports. stubs.cpp has the empty version
 * a game with no lifted PRX wants. */
void     ps3_load_prx_modules(void);

extern const char* ppu_vfs_root;              /* host dir the PS3 mount points map into */
void     ps3_host_quit(const char* why);      /* cellSysutil.c: REQUEST_EXITGAME, then exit 0 */

/* sys_ppu_thread.c: the main thread's stack, as sys_ppu_thread_get_stack_information
 * reports it. Left at 0 it names VM_STACK_BASE, the first created thread's stack. */
extern uint32_t g_ppu_main_stack_addr;
extern uint32_t g_ppu_main_stack_size;

/* The status the guest handed to sys_process_exit. A title that exits that way
 * never returns through ppu_run, so this is only read on the path where the
 * entry function unwound instead. */
extern int     g_sys_process_exit_called;
extern int32_t g_sys_process_exit_code;

/* Host-provided symbols the runtime and the HLE libraries link against. */
uint8_t* vm_base = nullptr;
extern uint32_t ppu_vm_size;                  /* ppu_loader.cpp: the OOB guard */

/* Guest-callback dispatch. g_ps3_guest_caller is the hook the HLE runtime
 * calls back into recompiled code through -- cellSysutil events and the GCM
 * vblank/flip handlers. ppu_guest_call does the OPD -> dispatch. */
typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);

/* The GCM half of the frame clock. */
void     cellGcmTickVBlank(void);
void     cellGcmTickFlip(void);
int      cellGcm_take_flip_pending(void);
void     cellGcm_rsx_process_fifo(void);      /* drain get -> put */
void     cellGcm_fifo_kick_wait(unsigned ms); /* idle wait, woken by a kick */
void     cellGcm_fifo_kick(void);             /* wake that wait now */
unsigned cellGcm_flip_request_count(void);
}

/* ---------------------------------------------------------------------------
 * RSX present backend
 * -----------------------------------------------------------------------*/
#include "os.h"
/* D3D12 on Windows, Metal on Apple, and the null backend's headless software
 * path anywhere else -- the same selection runtime/host/host_posix.c and the
 * toolkit's boot harness make. All three expose the same three entry points,
 * so the frame clock below is backend-agnostic. */
#if defined(_WIN32)
extern "C" int  rsx_d3d12_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_d3d12_backend_present(void);
extern "C" int  rsx_d3d12_backend_pump_messages(void);
#  if defined(PS3RECOMP_RSX_VULKAN)
extern "C" int  rsx_vulkan_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_vulkan_backend_present(void);
extern "C" int  rsx_vulkan_backend_pump_messages(void);
/* DIVA_RENDERER=vulkan: the Vulkan renderer (build.cmd with DIVA_VULKAN=1), the
 * one a Linux or Android port needs. D3D12 stays the default. */
static bool use_vulkan(void)
{
    static const bool v = [] { const char* e = getenv("DIVA_RENDERER"); return e && !strcmp(e, "vulkan"); }();
    return v;
}
#  define rsx_backend_init    (use_vulkan() ? rsx_vulkan_backend_init : rsx_d3d12_backend_init)
#  define rsx_backend_present (use_vulkan() ? rsx_vulkan_backend_present : rsx_d3d12_backend_present)
#  define rsx_backend_pump    (use_vulkan() ? rsx_vulkan_backend_pump_messages : rsx_d3d12_backend_pump_messages)
#  define RSX_BACKEND_NAME    (use_vulkan() ? "Vulkan" : "D3D12")
#  else
static constexpr bool use_vulkan(void) { return false; }
#  define rsx_backend_init    rsx_d3d12_backend_init
#  define rsx_backend_present rsx_d3d12_backend_present
#  define rsx_backend_pump    rsx_d3d12_backend_pump_messages
#  define RSX_BACKEND_NAME    "D3D12"
#  endif
#elif defined(__APPLE__)
extern "C" int  rsx_metal_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_metal_backend_present(void);
extern "C" int  rsx_metal_backend_pump_messages(void);
static constexpr bool use_vulkan(void) { return false; }
#  define rsx_backend_init    rsx_metal_backend_init
#  define rsx_backend_present rsx_metal_backend_present
#  define rsx_backend_pump    rsx_metal_backend_pump_messages
#  define RSX_BACKEND_NAME    "Metal"
#elif defined(PS3RECOMP_RSX_VULKAN)
extern "C" int  rsx_vulkan_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_vulkan_backend_present(void);
extern "C" int  rsx_vulkan_backend_pump_messages(void);
static constexpr bool use_vulkan(void) { return true; }
#  define rsx_backend_init    rsx_vulkan_backend_init
#  define rsx_backend_present rsx_vulkan_backend_present
#  define rsx_backend_pump    rsx_vulkan_backend_pump_messages
#  define RSX_BACKEND_NAME    "Vulkan"
#else
extern "C" int  rsx_null_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_null_backend_present(void);
extern "C" int  rsx_null_backend_pump_messages(void);
static constexpr bool use_vulkan(void) { return false; }
#  define rsx_backend_init    rsx_null_backend_init
#  define rsx_backend_present rsx_null_backend_present
#  define rsx_backend_pump    rsx_null_backend_pump_messages
#  define RSX_BACKEND_NAME    "null (headless software)"
#endif
extern "C" void diva_options_menu_init(void);   /* options_menu.cpp: the settings, and F1 */
extern "C" void diva_mods_init(const char* root, const char* rom);   /* mods.cpp */
extern "C" void diva_backup_saves(void);   /* save_backup.cpp */
extern "C" void diva_edits_init(const char* root);   /* edit_share.cpp */
extern "C" void diva_photo_init(const char* root);   /* photo.cpp */
extern "C" void diva_photo_register(void);
extern "C" void (*g_ps3_fs_redirect)(const char* guest, char* host, size_t cap);   /* sys_fs.c */
extern "C" const char* cellSearchHostName(const char* name);   /* cellSearch.c */
/* The game lists its DLC folder (/dev_hdd0/game/NPUB31488/USRDIR/dlc) with the
 * raw sys_fs syscalls, and sys_fs.c sends every path holding "USRDIR/" to
 * <root>/USRDIR/... (a workaround for another title), where nothing is: the
 * DLC were never found. Resolve /dev_hdd0 the way the cellFs layer (ppu_fs)
 * does, <root>/<rest>, then let the mods (mods.cpp) redirect as before. */
static void (*s_mods_redirect)(const char* guest, char* host, size_t cap);
static void diva_fs_redirect(const char* guest, char* host, size_t cap)
{
    static const char* hdd0_root = getenv("PS3_HDD0_ROOT");   /* sys_fs.c maps that one itself */
    if (!hdd0_root && !strncmp(guest, "/dev_hdd0/", 10)) {
        snprintf(host, cap, "%s/%s", ppu_vfs_root, guest + 10);
        for (char* c = host; *c; c++) if (*c == '\\') *c = '/';
    }
    /* The player's own MP3 for Edit mode (cellSearch.c): music\ beside the port. */
    if (!strncmp(guest, "/dev_hdd0/music/", 16)) {
        snprintf(host, cap, "music/%s", cellSearchHostName(guest + 16));
        return;
    }
    if (s_mods_redirect) s_mods_redirect(guest, host, cap);
}

/* ---------------------------------------------------------------------------
 * Configuration
 * -----------------------------------------------------------------------*/
/* The flat VM must span every region the PS3 memory map uses, not just the
 * game image: sys_ppu_thread_create puts thread stacks at 0xD0000000, so a
 * smaller arena makes every spawned thread's stack access out of bounds. */
#define VM_SIZE       0x100010000ull   /* the full 32-bit guest space + a 64K guard */
#define STACK_TOP     0x0FF00000u      /* main-thread stack, below the 0x10000000 segment */
#define STACK_SIZE    0x00100000u      /* what the main thread is told it has */
#define WINDOW_WIDTH  1280
#define WINDOW_HEIGHT 720

/* ---------------------------------------------------------------------------
 * Frame clock
 * -----------------------------------------------------------------------*/
/* On real hardware the RSX raises a vblank interrupt about 60 times a second
 * and that is what drives the game's frame loop. With no RSX it is synthesized
 * here: a host thread calls cellGcmTickVBlank/TickFlip, which invoke the
 * handlers the guest registered, and drains the GCM FIFO. Without this the
 * title initialises, registers its handlers and then waits forever.
 *
 * The ticks are driven off real elapsed time rather than off how long present()
 * took. A hidden or occluded window makes present block hard, and pacing the
 * ticks behind it paces the whole game behind it. */
static volatile LONG g_frames_presented = 0;

/* Frames handed to the backend at a guest FLIP boundary -- one per frame the
 * guest actually finished. The presents made before the guest's first flip, so
 * a fresh window is not left blank through a long boot, carry no guest frame
 * and are deliberately not counted. */
extern "C" unsigned ppu_boot_frames_presented(void)
{
    return (unsigned)g_frames_presented;
}

static void present_guest_frame(void)
{
    rsx_backend_present();
    /* This thread increments and guest threads read, so interlocked rather
     * than a volatile ++, which on arm64 is neither atomic nor a fence. */
    InterlockedIncrement(&g_frames_presented);
}

/* The vblank clock on a thread of its own. frame_clock below also drains the
 * FIFO and presents, and a long drain held the ticks back: on
 * Paradichlorobenzene's final zoom-out (~11 ms of drain a frame, up to 36)
 * vblanks fired 6-10 ms late on average and up to 60 ms, and the game's
 * vblank-paced 60 fps limiter missed slots (48-55 fps). The two ticks only
 * bump counters under their own locks and mark the guest callbacks pending;
 * frame_clock keeps the presents and the drain, woken by the kick.
 * PS3_VBLANK_THREAD=0 puts the ticks back in frame_clock. */
extern "C" volatile int g_ps3_paused;   /* cellAudio.c; set by options_menu */
static double g_vblank_period_ms = 1000.0 / 59.94;
volatile int g_diva_walker_idle;   /* frame_clock waits for work (game_hooks.cpp) */
static int vblank_thread_on(void)
{
    static int v = -1;
    if (v < 0) { const char* e = getenv("PS3_VBLANK_THREAD"); v = !(e && e[0] == '0'); }
    return v;
}
static DWORD WINAPI vblank_clock(LPVOID)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    LARGE_INTEGER qpf; QueryPerformanceFrequency(&qpf);
    auto now_ms = [&]() { LARGE_INTEGER c; QueryPerformanceCounter(&c);
                          return (double)c.QuadPart * 1000.0 / (double)qpf.QuadPart; };
    double next_tick = now_ms() + g_vblank_period_ms;
    for (;;) {
        /* Paused (options menu, window in the background): no vblank, so the
         * game's vblank-paced main loop waits; cellAudio stops with it. */
        if (g_ps3_paused) { Sleep(5); next_tick = now_ms() + g_vblank_period_ms; continue; }
        double left = next_tick - now_ms();
        if (left > 1.5) Sleep((DWORD)(left - 1.0));
        while (now_ms() < next_tick) YieldProcessor();
        static int perf = -1;
        if (perf < 0) perf = getenv("PERF") ? 1 : 0;
        if (perf) {
            static double mx = 0, tot = 0; static unsigned n = 0, late2 = 0;
            const double l = now_ms() - next_tick;
            tot += l; if (l > mx) mx = l; if (l > 2.0) late2++;
            if (++n == 120) {
                fprintf(stderr, "[vblank] tick late avg %.2f ms max %.1f ms, %u/120 > 2 ms (own thread)\n", tot / 120, mx, late2);
                mx = tot = 0; n = late2 = 0;
            }
        }
        cellGcmTickVBlank();
        cellGcmTickFlip();
        cellGcm_fifo_kick();     /* frame_clock: present / drain now */
        next_tick += g_vblank_period_ms;
        const double now = now_ms();
        if (now - next_tick > 100.0) next_tick = now + g_vblank_period_ms;   /* suspended: resync */
    }
    return 0;
}

#ifdef _WIN32
const wchar_t* diva_tr(const wchar_t* en);   /* settings.cpp */
extern "C" int g_rsx_d3d12_software;
static DWORD WINAPI graphics_problem(LPVOID)
{
    const char* hidden = getenv("PS3_WINDOW_HIDDEN");
    std::wstring t = diva_tr(L"This PC's graphics card is not working with Direct3D 12. Install its latest driver (AMD, Intel or NVIDIA): without it, the game has no picture or is very slow.");
    if (!strcmp(RSX_BACKEND_NAME, "Vulkan"))
        if (const size_t at = t.find(L"Direct3D 12"); at != t.npos) t.replace(at, 11, L"Vulkan");
    if (!(hidden && *hidden == '1')) MessageBoxW(NULL, t.c_str(), L"Project DIVA F 2nd", MB_ICONWARNING | MB_SETFOREGROUND);
    return 0;
}
#endif

static DWORD WINAPI frame_clock(LPVOID)
{
    const char* title = getenv("PS3_TITLE");
    if (!title || !*title) title = "Project Diva F2nd";

    int rsx_ok = (rsx_backend_init(WINDOW_WIDTH, WINDOW_HEIGHT, title) == 0);
    fprintf(stderr, "[rsx] %s backend init %s\n", RSX_BACKEND_NAME,
            rsx_ok ? "OK -- window open" : "FAILED");
#ifdef _WIN32
    if (!rsx_ok) { graphics_problem(nullptr); TerminateProcess(GetCurrentProcess(), 1); }
    if (g_rsx_d3d12_software) CreateThread(NULL, 0, graphics_problem, NULL, 0, NULL);   /* it runs, at a few images a second */
#else
    if (!rsx_ok) _Exit(1);       /* it went on without any picture */
#endif

    unsigned  last_flip = 0;
    /* The tick clock is QueryPerformanceCounter, in milliseconds. It used to
     * be GetTickCount64, which timeBeginPeriod does not refine: it moves in
     * ~15.6 ms steps, so the 16 ms ticks came late, then two at once, and a
     * 30 fps title waiting for two vblanks showed frames of 16, 33 and 47 ms
     * (the user saw drops "to 20 fps" while the average stayed at 31). The
     * period is the PS3's 59.94 Hz, not 16 ms (62.5 Hz). PS3_VBLANK_HZ
     * overrides it. */
    LARGE_INTEGER qpf; QueryPerformanceFrequency(&qpf);
    auto now_ms = [&]() { LARGE_INTEGER c; QueryPerformanceCounter(&c);
                          return (double)c.QuadPart * 1000.0 / (double)qpf.QuadPart; };
    double period = 1000.0 / 59.94;
    if (const char* hz = getenv("PS3_VBLANK_HZ")) { double h = atof(hz); if (h > 1.0) period = 1000.0 / h; }
    double next_tick = now_ms();
    const int own_vblank = vblank_thread_on();
    if (own_vblank) {
        g_vblank_period_ms = period;
        CreateThread(nullptr, 0, vblank_clock, nullptr, 0, nullptr);
        fprintf(stderr, "[rsx] vblank clock on its own thread\n");
    }

    for (;;) {
        /* Wait on the FIFO kick event, not a flat Sleep(4): the runtime
         * signals it when the guest needs the walker now (a dry fence queue,
         * a ring recycle, and, opted in, an SPU write of put). Nothing kicks:
         * the same 4 ms. GCM_FIFO_KICK=0 restores the plain sleep. */
        {   /* wake for the next tick, not up to 4 ms after it */
            double left = next_tick - now_ms();
            unsigned ms = left <= 0.0 ? 0u : left >= 4.0 ? 4u : (unsigned)left;
            g_diva_walker_idle = 1;
            if (ms) cellGcm_fifo_kick_wait(ms);
            g_diva_walker_idle = 0;
            while (now_ms() < next_tick && next_tick - now_ms() < 1.0) YieldProcessor();
        }
        double now = now_ms();

        /* PERF=1: how late the vblank ticks fire (this thread also drains
         * the FIFO and presents, so a long drain delays them), per 120 ticks. */
        static int perf = -1;
        if (perf < 0) perf = getenv("PERF") ? 1 : 0;
        if (perf && !own_vblank && now >= next_tick) {
            static double mx = 0, tot = 0; static unsigned n = 0, late2 = 0;
            const double l = now - next_tick;
            tot += l; if (l > mx) mx = l; if (l > 2.0) late2++;
            if (++n == 120) {
                fprintf(stderr, "[vblank] tick late avg %.2f ms max %.1f ms, %u/120 > 2 ms\n", tot / 120, mx, late2);
                mx = tot = 0; n = late2 = 0;
            }
        }
        /* Late ticks are made up for only where they are the game's vblanks. With
         * a thread of their own, a drain per late tick on a slow GPU made
         * the next round later still: the window went 30 s without an event. */
        const int make_up = own_vblank ? 1 : 240;
        int fired = 0;
        while (now >= next_tick && fired < make_up) {
            if (!own_vblank) {
                cellGcmTickVBlank();
                cellGcmTickFlip();
            }
            /* Present a pending flip BEFORE draining any further. The flip
             * fires at a get==put frame boundary on the guest thread, so the
             * batch held right now is exactly the completed frame; presenting
             * after the drain races the guest's next-frame writes and shows a
             * mixed one. */
            if (rsx_ok && cellGcm_take_flip_pending()) {
                present_guest_frame();
                last_flip = cellGcm_flip_request_count();
            }
            /* Drain the FIFO every tick. This is what writes the RSX sync-fence
             * labels the game's per-frame logic blocks on, so it has to keep
             * advancing at 60 Hz even while present() throttles. */
            if (rsx_ok) cellGcm_rsx_process_fifo();
            next_tick += period;         /* 59.94 Hz */
            fired++;
        }
        if (fired >= make_up && next_tick < now) next_tick = now;   /* fell too far behind -- resync */
        if (auto poll = port_extension()->frame_poll) poll();

        /* Drain at the outer cadence too, not only on the 16 ms tick: titles
         * fence every render pass on a label the drain writes, and one wave of
         * those at 16 ms apiece paces the guest into single-figure frame rates.
         * The real RSX writes them in microseconds. */
        if (rsx_ok) {
            if (cellGcm_take_flip_pending()) {
                present_guest_frame();
                last_flip = cellGcm_flip_request_count();
            }
            cellGcm_rsx_process_fifo();

            if (rsx_backend_pump() != 0) {
                rsx_ok = 0;              /* window closed */
                /* ...so quit, as the console's Quit Game does, instead of
                 * leaving the game running with no window. */
                ps3_host_quit("window closed");
                continue;
            }
            /* Present on a guest flip. A present on a fixed clock can catch the
             * drain mid-frame and flash a partial one. Before the first flip
             * present freely, so the window is not blank during boot. */
            unsigned fc = cellGcm_flip_request_count();
            if (fc != last_flip) {
                present_guest_frame();
                last_flip = fc;
                if (use_vulkan()) cellGcm_take_flip_pending();   /* shown: not once more before the next drain */
            } else if (fc == 0) {
                rsx_backend_present();
            }
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * VFS root
 * -----------------------------------------------------------------------*/
/* Derive the directory holding PS3_GAME from the EBOOT path
 * <root>/PS3_GAME/USRDIR/EBOOT.elf -> <root>. $PS3_VFS_ROOT overrides. */
static char s_vfs_root[1024];

static void derive_vfs_root(const char* eboot)
{
    const char* env = getenv("PS3_VFS_ROOT");
    if (env && *env) { ppu_vfs_root = env; return; }

    strncpy(s_vfs_root, eboot, sizeof s_vfs_root - 1);
    for (char* p = s_vfs_root; *p; p++) if (*p == '\\') *p = '/';
    /* strip EBOOT.elf, USRDIR and PS3_GAME */
    for (int i = 0; i < 3; i++) { char* s = strrchr(s_vfs_root, '/'); if (s) *s = 0; }
    if (!s_vfs_root[0]) strcpy(s_vfs_root, ".");
    ppu_vfs_root = s_vfs_root;
}

/* ---------------------------------------------------------------------------
 * Guest VM
 * -----------------------------------------------------------------------*/
#ifdef _WIN32
/* Demand-paging for the flat VM: reserve the whole 4 GB guest space, which
 * costs no commit, and commit each 64 KB page on first access. Every 32-bit
 * guest offset is then valid, so a garbage guest pointer reads zero instead of
 * killing the process. Faults outside the arena fall through untouched. */
static LONG WINAPI vm_commit_veh(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        ULONG_PTR fault = ep->ExceptionRecord->ExceptionInformation[1];
        uintptr_t base  = (uintptr_t)vm_base;
        if (vm_base && fault >= base && fault < base + VM_SIZE) {
            void* page = (void*)(fault & ~(uintptr_t)0xFFFF);
            if (VirtualAlloc(page, 0x10000, MEM_COMMIT, PAGE_READWRITE))
                return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

#ifdef _WIN32
/* Safety limits. Running the port took the user's laptop down twice (hard
 * power-off, Kernel-Power 41 with no bugcheck -- thermal/power, not a crash
 * the OS could report). Put the process in a job object so a runaway port
 * dies alone instead of taking the machine with it:
 *   PS3_CPU_CAP=<percent of the whole machine>  default: 50, raised so the game
 *                                               keeps 4 logical CPUs (no cap on 4 or fewer); 0 = no cap
 *   PS3_MEM_CAP_MB=<committed MB>               default 6144, 0 = no cap
 * The process runs at normal priority (see below). */
static int env_int(const char* name, int def)
{
    const char* e = getenv(name);
    return (e && *e) ? atoi(e) : def;
}

static void apply_safety_limits(void)
{
    /* Below normal priority. Normal (PS3_PRIORITY=normal) made the sound
     * crackle everywhere on the user's laptop: the guest threads then ran
     * into the hard CPU cap below, and the cap stalls the whole process,
     * audio thread included. */
    { const char* pr = getenv("PS3_PRIORITY");
      SetPriorityClass(GetCurrentProcess(), (pr && !strcmp(pr, "normal"))
                       ? NORMAL_PRIORITY_CLASS : BELOW_NORMAL_PRIORITY_CLASS); }
    /* 50 % of an 8-thread PC is 4 threads, of a 4-thread PC only 2: the hard
     * cap then stalls the whole process (audio included) on the PCs that can
     * least afford it. So the default keeps at least 4 logical CPUs.
     * shortcut: 4 is an estimate of what the game's busy threads need; measure
     * on a 4-thread PC and adjust. */
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const int ncpu = si.dwNumberOfProcessors > 0 ? (int)si.dwNumberOfProcessors : 1;
    int def_cpu = (400 + ncpu - 1) / ncpu;
    if (def_cpu < 50) def_cpu = 50;
    if (def_cpu >= 100) def_cpu = 0;   /* 4 threads or fewer: no CPU cap (the memory cap stays) */
    const int cpu = env_int("PS3_CPU_CAP", def_cpu);
    const int mem = env_int("PS3_MEM_CAP_MB", 6144);
    if (cpu <= 0 && mem <= 0) return;
    HANDLE job = CreateJobObjectA(NULL, NULL);
    if (!job) return;
    if (mem > 0) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        li.ProcessMemoryLimit = (SIZE_T)mem << 20;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    if (cpu > 0 && cpu < 100) {
        JOBOBJECT_CPU_RATE_CONTROL_INFORMATION cr = {};
        cr.ControlFlags = JOB_OBJECT_CPU_RATE_CONTROL_ENABLE | JOB_OBJECT_CPU_RATE_CONTROL_HARD_CAP;
        cr.CpuRate = (DWORD)cpu * 100;   /* in 1/100 of a percent */
        SetInformationJobObject(job, JobObjectCpuRateControlInformation, &cr, sizeof cr);
    }
    if (AssignProcessToJobObject(job, GetCurrentProcess()))
        printf("[safety] job limits: cpu=%d%% mem=%dMB (PS3_CPU_CAP / PS3_MEM_CAP_MB)\n", cpu, mem);
    else
        printf("[safety] could not apply job limits (err %lu)\n", GetLastError());
}
#endif

static bool alloc_guest_vm(void)
{
#ifdef _WIN32
    AddVectoredExceptionHandler(1, vm_commit_veh);
    vm_base = (uint8_t*)VirtualAlloc(NULL, VM_SIZE, MEM_RESERVE, PAGE_READWRITE);
    ppu_vm_size = 0;              /* the whole space is backed; no OOB guard needed */
#else
    /* No vectored exception handlers off Windows, so the arena is mapped up
     * front and lazily backed by the OS: only pages the title touches cost
     * anything. It spans the whole 32-bit space plus the guard, as on Windows.
     * It used to stop below 0xE0000000, but the raw SPU windows (local store
     * and problem-state registers, runtime/spu/spu_raw.c) live from there up.
     * Every load and store a title made into one was reported as an
     * out-of-bounds access and dropped, so a raw SPU was never loaded or
     * started, and sys_raw_spu_create, which clears the registers through
     * vm_base directly, wrote past the end of the mapping. With the whole
     * space backed, ppu_vm_size 0 also gives the loader's bounds check the
     * one-compare fast path Windows already has.
     *
     * mmap, not calloc: vm_commit() hands vm_base + addr to mprotect, which
     * takes page-aligned addresses only. glibc serves an allocation this big
     * from its own mmap chunk and returns a pointer 16 bytes past the page
     * start, so every commit failed with EINVAL and sys_memory_allocate
     * answered ENOMEM to every call. And 4 GB aligned, not merely page
     * aligned: the HLE recovers guest addresses by truncating host pointers
     * to 32 bits, as vm_init() guarantees for the toolkit's own arena (see
     * guest_arena.h). */
    vm_base = guest_arena_map(VM_SIZE);
    ppu_vm_size = 0;              /* the whole space is backed; no OOB guard needed */
    if (vm_base && ((uintptr_t)vm_base & 0xFFFFFFFFu)) {
        fprintf(stderr, "guest arena at %p is not 4 GB aligned\n", (void*)vm_base);
        guest_arena_unmap(vm_base, VM_SIZE);
        vm_base = nullptr;
    }
#endif
    return vm_base != nullptr;
}

/* ---------------------------------------------------------------------------
 * Main
 * -----------------------------------------------------------------------*/
static void harness_guest_caller(uint32_t opd, uint64_t a0, uint64_t a1,
                                 uint64_t a2, uint64_t a3, uint64_t a4,
                                 uint64_t a5, uint64_t a6, uint64_t a7)
{
    ppu_guest_call(opd, a0, a1, a2, a3, a4, a5, a6, a7);
}

/* ---------------------------------------------------------------------------
 * Running the guest
 * -----------------------------------------------------------------------*/
#if defined(__APPLE__)
/* AppKit only runs on the process's main thread. The Metal backend creates
 * its window and pumps its events with dispatch_sync onto the main queue
 * when it is called from any other thread, as it is from the frame clock.
 * With the guest on the main thread nothing ever serviced that queue: the
 * frame clock blocked in its first rsx_backend_init, no vblank or flip was
 * ever delivered and the FIFO never drained. A title that waits for a flip
 * hangs there. So the guest runs on a thread of its own, with the same
 * 256 MB host stack every guest thread gets (sys_ppu_thread.c), and the
 * main thread turns the run loop until ppu_run returns. Headless runs never
 * touch the main queue, which is why CI does not see the difference. */
struct guest_run { uint32_t entry, stack_top; int rc; volatile int done; };

static void* guest_thread(void* arg)
{
    guest_run* g = (guest_run*)arg;
    g->rc = ppu_run(g->entry, g->stack_top);
    __atomic_store_n(&g->done, 1, __ATOMIC_RELEASE);
    CFRunLoopStop(CFRunLoopGetMain());
    return nullptr;
}

static int run_guest(uint32_t entry, uint32_t stack_top)
{
    static guest_run g;
    g.entry = entry; g.stack_top = stack_top; g.rc = 0; g.done = 0;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256u * 1024u * 1024u);
    pthread_t th;
    int err = pthread_create(&th, &attr, guest_thread, &g);
    pthread_attr_destroy(&attr);
    if (err != 0) {
        fprintf(stderr, "[boot] could not start the guest thread (%d)\n", err);
        return -1;
    }
    /* Short slices: CFRunLoopStop only ends a run that is already going. */
    while (!__atomic_load_n(&g.done, __ATOMIC_ACQUIRE))
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
    pthread_join(th, nullptr);
    return g.rc;
}
#elif defined(__ANDROID__)
/* main runs on a Java thread, whose stack is 1 MB: the guest gets one like its other threads'. */
static int run_guest(uint32_t entry, uint32_t stack_top)
{
    static uint32_t g[2] = { entry, stack_top };
    HANDLE t = CreateThread(NULL, 256u * 1024 * 1024, [](LPVOID) -> DWORD { return (DWORD)ppu_run(g[0], g[1]); }, NULL, 0, NULL);
    if (!t) { fprintf(stderr, "[boot] could not start the guest thread\n"); return -1; }
    WaitForSingleObject(t, INFINITE);
    DWORD rc = 0;
    GetExitCodeThread(t, &rc);
    return (int)rc;
}
#else
static int run_guest(uint32_t entry, uint32_t stack_top) { return ppu_run(entry, stack_top); }
#endif

/* Registered with atexit when an extension has a stop callback; the flag keeps
 * it to one call even if exit is reached twice. */
static void port_extension_stop_once(void)
{
    static std::atomic<bool> stopped{false};
    if (stopped.exchange(true)) return;
    if (auto stop = port_extension()->stop) stop();
}

#ifdef _WIN32
extern "C" int rsx_d3d12_prepare_shaders(const char* dir, int once);
#endif
extern "C" int rsx_spirv_prepare_shaders(const char* dir, int once);
static int prepare_shaders(const char* dir, int once)
{
#if defined(PS3RECOMP_RSX_VULKAN)
    if (use_vulkan()) return rsx_spirv_prepare_shaders(dir, once);
#endif
#ifdef _WIN32
    return rsx_d3d12_prepare_shaders(dir, once);
#else
    (void)dir; (void)once;
    return 0;                 /* the null renderer has none */
#endif
}

#ifdef _WIN32
extern "C" int rsx_d3d12_prepare_percent(void);
static LRESULT CALLBACK wait_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_CLOSE) TerminateProcess(GetCurrentProcess(), 0);   /* the next start goes on from here */
    return DefWindowProcW(w, m, wp, lp);
}
/* Says that the preparation is going on: with an empty cache it takes a minute
 * or more, before the game has a window. Stays until that one is there, so
 * that Windows opens it in front. u: event set when the preparation is over. */
static DWORD WINAPI wait_message(LPVOID u)
{
    HANDLE done = (HANDLE)u;
    if (WaitForSingleObject(done, 700) != WAIT_TIMEOUT) return 0;
    WNDCLASSW wc = {};
    wc.lpfnWndProc = wait_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"DivaF2ndWait";
    RegisterClassW(&wc);
    NONCLIENTMETRICSW nm = { sizeof nm };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof nm, &nm, 0);
    const int line = nm.lfMessageFont.lfHeight < 0 ? -nm.lfMessageFont.lfHeight : 12;   /* follows the screen's scaling */
    const int W = 36 * line, H = 10 * line;
    HWND w = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Project DIVA F 2nd", WS_CAPTION | WS_SYSMENU,
                             (GetSystemMetrics(SM_CXSCREEN) - W) / 2, (GetSystemMetrics(SM_CYSCREEN) - H) / 2, W, H,
                             NULL, NULL, wc.hInstance, NULL);
    if (!w) return 0;
    RECT r = {}; GetClientRect(w, &r);
    HWND text = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_CENTER | SS_NOPREFIX,
                                line, line, r.right - 2 * line, r.bottom - line, w, NULL, wc.hInstance, NULL);
    SendMessageW(text, WM_SETFONT, (WPARAM)CreateFontIndirectW(&nm.lfMessageFont), 0);
    ShowWindow(w, SW_SHOWNORMAL);
    for (int shown = -1, late = 0; late < 40; ) {        /* 10 s after the end at most */
        const int pc = rsx_d3d12_prepare_percent();
        if (pc != shown)
            SetWindowTextW(text, (std::wstring(diva_tr(L"Preparing the shaders, only this once. The game starts right after."))
                                  + L"\n\n" + std::to_wstring(shown = pc) + L" %").c_str());
        if (MsgWaitForMultipleObjects(0, NULL, FALSE, 250, QS_ALLINPUT) == WAIT_TIMEOUT && WaitForSingleObject(done, 0) == WAIT_OBJECT_0) late++;
        for (MSG m; PeekMessageW(&m, NULL, 0, 0, PM_REMOVE); ) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (late && !EnumWindows([](HWND o, LPARAM mine) -> BOOL {
                DWORD pid = 0; GetWindowThreadProcessId(o, &pid);
                return pid != GetCurrentProcessId() || o == (HWND)mine || !IsWindowVisible(o); }, (LPARAM)w)) break;
    }
    DestroyWindow(w);
    return 0;
}
static void prepare_shaders_at_start(const char* dir)
{
    const char* hidden = getenv("PS3_WINDOW_HIDDEN");
    HANDLE done = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (HANDLE t = done && !(hidden && *hidden == '1') ? CreateThread(NULL, 0, wait_message, done, 0, NULL) : NULL) CloseHandle(t);
    prepare_shaders(dir, 1);
    if (done) SetEvent(done);
}
#endif

/* What this game needs from the Vulkan renderer: the guest's own programs,
 * draws in batches (one submission per draw is 10 times slower) and its
 * compiled shaders kept on disk, beside D3D12's. Values already in the
 * environment stay. */
static void vulkan_defaults(void)
{
    std::error_code ignored;
    std::filesystem::create_directories("shadercache/spirv", ignored);
    static const char* const v[][2] = { { "PS3RECOMP_VK_GUEST_PROGRAMS", "1" }, { "VK_DRAW_BATCH", "1" },
                                        { "PS3RECOMP_SPIRV_CACHE", "shadercache/spirv" } };
    for (auto& e : v)
        if (!getenv(e[0])) _putenv_s(e[0], e[1]);
}

int main(int argc, char** argv)
{
#ifdef __ANDROID__
    std::error_code made;
    std::filesystem::create_directories(os_exe_dir(), made);   /* paths go through it: <there>/../.. */
    /* The system drops what is printed: it goes to a file beside the settings. */
    if (freopen((os_home() + "/run.log").c_str(), "w", stdout)) { setvbuf(stdout, nullptr, _IOLBF, 4096); dup2(fileno(stdout), 2); }
    /* For tests: an app has no command line, so variables come from env.txt, one NAME=VALUE a line. */
    if (FILE* f = fopen((os_home() + "/env.txt").c_str(), "r")) {
        for (char l[512]; fgets(l, sizeof l, f);) {
            l[strcspn(l, "\r\n")] = 0;
            if (char* v = strchr(l, '=')) { *v = 0; setenv(l, v + 1, 1); }
        }
        fclose(f);
    }
#endif
    /* tools/Prepare.ps1: compile the shaders tools/extract_shaders.py wrote into the cache. */
#ifndef _WIN32
    /* The game's folder is the working directory, as DivaF2nd.exe does it; no
     * argument: the game installed there. */
    setlocale(LC_CTYPE, "C.UTF-8");
    std::error_code moved;
    if (argc < 2) std::filesystem::current_path(os_home(), moved);
    static char eboot[] = "game/PS3_GAME/USRDIR/EBOOT.elf";
    static char* const alone[] = { argv[0], eboot, nullptr };
    if (argc < 2) { argv = (char**)alone; argc = 2; }
#endif
    /* As on the PS3, a new thread of higher priority runs until it waits before
     * its creator goes on. The game's sound counts on it: its thread writes the
     * key the creator registers next. Late, it left the whole session without
     * sound and every song standing still at its start. */
    if (!getenv("PS3_PRIO_START")) _putenv_s("PS3_PRIO_START", "1");
    if (use_vulkan()) vulkan_defaults();
    if (argc == 3 && !strcmp(argv[1], "--prepare-shaders"))
        return prepare_shaders(argv[2], 0) < 0 ? 1 : 0;
    if (argc < 2) {
        printf("usage: %s <PPU ELF>\n", argv[0]);
        return 2;
    }
    if (getenv("DIVA_TEST_CRASH")) {   /* tests the launcher's crash message */
        fprintf(stderr, "[test] DIVA_TEST_CRASH: crashing on purpose\n");
        fflush(stderr);
        *(volatile int*)(uintptr_t)8 = 0;
    }

#ifdef _WIN32
#pragma comment(lib, "winmm.lib")
    /* 1 ms timer resolution. The default granularity is about 15.6 ms, which
     * inflates every shorter wait the title makes and throttles the whole
     * thing. POSIX timers are already fine-grained. */
    timeBeginPeriod(1);
    setvbuf(stdout, NULL, _IONBF, 0);   /* unbuffered: do not lose prints on a kill */
    apply_safety_limits();
    /* No text input anywhere in the game: keep the IME and the Text Services
     * Framework out of every thread, before any window exists. TSF failed fast
     * once inside CoreMessaging.dll (0xE0464645), on the F1 menu's thread:
     * its windows belong to that thread but are owned by the game window. */
    if (HMODULE imm = LoadLibraryW(L"imm32.dll"))
        if (auto off = (BOOL (WINAPI*)(DWORD))(void*)GetProcAddress(imm, "ImmDisableIME"))
            printf("[main] IME and text services off: %s\n", off((DWORD)-1) ? "yes" : "no");
    diva_options_menu_init();
    /* Shaders not prepared yet in this cache (RecompLauncher's own folder, a
     * cleared cache, a new build): compile them now, once, so no song freezes.
     * Vulkan does it in the background. */
    { char d[MAX_PATH]; DWORD n = GetModuleFileNameA(NULL, d, MAX_PATH);
      if (n && n < MAX_PATH - 20) { *strrchr(d, '\\') = 0; strcat(d, "\\..\\..\\shaders");
                                    prepare_shaders_at_start(d); } }
#else
    diva_options_menu_init();
    prepare_shaders((os_exe_dir() + "/../../shaders").c_str(), 1);   /* once, so no song freezes */
#endif

    printf("=== ps3recomp game runner ===\n");

    /* Build extensions (port_extension.h): null unless one is registered. */
    if (auto prepare = port_extension()->prepare) prepare(argv[1]);

    if (!alloc_guest_vm()) {
        fprintf(stderr, "ERROR: could not allocate the guest address space\n");
        return 3;                /* DivaF2nd.exe says so: it takes 1 for a kill */
    }

    uint32_t entry = ppu_load_elf(argv[1]);
    if (!entry) {
        fprintf(stderr, "ERROR: could not load %s\n", argv[1]);
#ifdef __ANDROID__
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "DIVA F 2nd", ("The game's files are not on this device yet. Connect it to the PC "
            "and run tools\\Make-Android.ps1 -Install, or copy the folders \"game\" and \"shaders\" of the PC version to:\n\n" + os_home()).c_str(), nullptr);
#endif
        return 3;
    }

    diva_apply_60fps();      /* game_hooks.cpp, DIVA_60FPS */

    derive_vfs_root(argv[1]);
    printf("[boot] VFS root: %s\n", ppu_vfs_root);
    {   /* mods\ next to settings.ini (mods.cpp) */
        const std::string home = os_home();
        const char* root = home.c_str();
        char rom[1100];
        snprintf(rom, sizeof rom, "%s" SEP "PS3_GAME" SEP "USRDIR" SEP "rom", ppu_vfs_root);
        for (char* c = rom; *c; c++) if (*c == '/') *c = *SEP;
        diva_mods_init(root, rom);
        s_mods_redirect = g_ps3_fs_redirect;
        g_ps3_fs_redirect = diva_fs_redirect;
        diva_backup_saves();
        diva_edits_init(root);
        diva_photo_init(root);
    }
    {   /* Title id, category and version from PARAM.SFO. Without it cellGame
         * reported the placeholder BLES00000, so the game looked for its
         * install data under BLES00000_CACHE and showed "Installed game data
         * has been corrupted" on every boot. */
        char sfo[1100];
        snprintf(sfo, sizeof sfo, "%s/PS3_GAME/PARAM.SFO", ppu_vfs_root);
        cellGame_init_from_paramsfo(sfo);
    }

    ppu_recomp_register();   /* lifted function table -> address map */
    ps3_load_prx_modules();  /* this game's lifted system PRX, if it has any */
    ppu_hle_init();          /* firmware import NID -> HLE handlers */
    ppu_sysprx_register();   /* boot-critical CRT */
    ppu_fs_register();       /* cellFs over the game directory */
    diva_photo_register();   /* the photo libraries the runtime does not have */
    lv2_init_syscalls();     /* the lv2 syscall table */
#ifdef _WIN32
    { extern void ps3_sampler_start(void); ps3_sampler_start(); }  /* PS3_SAMPLE=<ms>: CPU profile */
#endif

    /* Install the guest-callback hook, then start the frame clock. It no-ops
     * until the title registers its vblank and flip handlers during init. */
    g_ps3_guest_caller = harness_guest_caller;
    if (auto start = port_extension()->start) start(argv[1]);
    /* stop runs once at process exit, whichever path ends the run. */
    if (port_extension()->stop) std::atexit(port_extension_stop_once);
    CreateThread(NULL, 4u * 1024 * 1024, frame_clock, NULL, 0, NULL);

    printf("\n[boot] dispatching entry OPD 0x%08X (stack top 0x%08X)\n\n",
           entry, STACK_TOP);

    /* A title that reads its own stack bounds (to find data its parent left
     * below the top, say) gets the stack it really runs on. */
    g_ppu_main_stack_addr = STACK_TOP - STACK_SIZE;
    g_ppu_main_stack_size = STACK_SIZE;

    int rc = run_guest(entry, STACK_TOP);
    printf("\n[boot] ppu_run returned %d (entry function unwound)\n", rc);

    /* A title that called sys_process_exit never reaches this line: that path
     * ends in the host exit(). Getting here means the entry function returned
     * instead, so hand back the status the guest published if it published
     * one. Returning a hardcoded 0 would report success for a run that never
     * got anywhere. */
    return g_sys_process_exit_called ? (int)g_sys_process_exit_code : 0;
}
