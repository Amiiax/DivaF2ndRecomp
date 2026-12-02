/*
 * Port diagnostics (opt-in, environment driven).
 *
 *   DIVA_THREADDUMP=<s>[,<s>...]  after each delay (seconds from start), print
 *                                 every live guest thread's call chain.
 */
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "port_extension.h"
#include "ppu_context.h"

extern "C" {
#include "sys_ppu_thread.h"
#include "sys_mutex.h"
void ppu_dump_guest_stack(ppu_context* ctx, const char* tag);
extern ppu_context* volatile g_ppu_main_ctx;
}

static DWORD WINAPI thread_dump_proc(LPVOID arg)
{
    char spec[256];
    strncpy(spec, (const char*)arg, sizeof spec - 1);
    spec[sizeof spec - 1] = 0;
    double elapsed = 0;
    for (char* tok = strtok(spec, ","); tok; tok = strtok(nullptr, ",")) {
        const double at = atof(tok);
        if (at > elapsed) Sleep((DWORD)((at - elapsed) * 1000));
        elapsed = at;
        fprintf(stderr, "[diva] ===== thread dump at %.0fs =====\n", at);
        if (g_ppu_main_ctx) {
            ppu_context* m = g_ppu_main_ctx;
            fprintf(stderr, "[diva] main: lr=0x%08llX r3=0x%llX r4=0x%llX r31=0x%llX\n",
                    (unsigned long long)m->lr, (unsigned long long)m->gpr[3],
                    (unsigned long long)m->gpr[4], (unsigned long long)m->gpr[31]);
            ppu_dump_guest_stack(m, "dump main(ctx)");
        }
        for (int i = 1; i < PPU_THREAD_MAX; i++) {
            ppu_thread_info* t = &g_ppu_threads[i];
            if (t->state != PPU_THREAD_STATE_RUNNING) continue;
            char tag[96];
            snprintf(tag, sizeof tag, "dump tid=%d %s", i + 1, t->name);
            fprintf(stderr, "[diva] tid=%d %s lr=0x%08llX r3=0x%llX r4=0x%llX r5=0x%llX\n", i + 1, t->name,
                    (unsigned long long)t->ctx.lr, (unsigned long long)t->ctx.gpr[3],
                    (unsigned long long)t->ctx.gpr[4], (unsigned long long)t->ctx.gpr[5]);
            ppu_dump_guest_stack(&t->ctx, tag);
        }
        for (int i = 0; i < SYS_MUTEX_MAX; i++) {
            const sys_mutex_info* m = &g_sys_mutexes[i];
            if (m->active && (m->lock_count > 0 || m->waiters > 0))
                fprintf(stderr, "[diva] mutex id=%d owner=tid %llu count=%d waiters=%d recursive=%d\n",
                        i + 1, (unsigned long long)m->owner_tid, m->lock_count, m->waiters, m->recursive);
        }
        fflush(stderr);
    }
    return 0;
}

/* DIVA_FPS=1: frames presented per second (RESC flips), every 5 seconds. */
extern "C" volatile uint32_t g_resc_flip_count;
static DWORD WINAPI fps_proc(LPVOID)
{
    uint32_t last = g_resc_flip_count;
    for (int t = 5;; t += 5) {
        Sleep(5000);
        const uint32_t now = g_resc_flip_count;
        fprintf(stderr, "[diva] t=%ds fps=%.1f (flips=%u)\n", t, (now - last) / 5.0, now);
        fflush(stderr);
        last = now;
    }
}

static void diag_start(const char*)
{
    if (const char* d = getenv("DIVA_THREADDUMP"))
        CreateThread(nullptr, 0, thread_dump_proc, (LPVOID)d, 0, nullptr);
    if (getenv("DIVA_FPS"))
        CreateThread(nullptr, 0, fps_proc, nullptr, 0, nullptr);
}

static int s_diag_registered = [] {
    PortExtensionCallbacks c{};
    c.start = diag_start;
    return port_extension_register(&c);
}();
