/*
 * Hybrid SPURS: keep ps3recomp's HLE cellSpurs, but run the real (lifted)
 * libsre for the SPURS LFQueue entry points.
 *
 * Why: the FIOS file layer feeds its SPU inflate task through a SPURS LFQueue
 * created with direction ANY2ANY. Neither ps3recomp nor RPCS3 implements the
 * ANY2ANY push path in HLE (RPCS3 relies on LLE libsre), so the push was faked
 * as CELL_OK and the game waited forever for data.psarc blocks.
 *
 * The lifted sources and image come from the user's own firmware
 * (dev_flash/sys/external/libsre.sprx) and are generated locally into
 * port/prx_libsre/ -- they are never committed.
 */
#include <cstdint>
#include <cstdio>

#include "../ext/ps3recomp/runtime/prx/prx_loader.h"

extern "C" const unsigned char libsre_image[];
extern "C" const unsigned int libsre_image_size;

/* Same layout as prx_func_entry / the lifter's func_entry. */
extern "C" const prx_func_entry libsre_function_table[];
extern "C" const uint64_t libsre_function_table_count;

struct ppu_context;
extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));

static constexpr uint32_t kLibsreBase = 0x30000000u;

/* Only the LFQueue family is routed to libsre; every other cellSpurs NID stays
 * on the HLE. OPD addresses are relative to the load base. */
static const prx_export kLibsreExports[] = {
    { 0x011EE38Bu, 0x30031844u - kLibsreBase },  /* _cellSpursLFQueueInitialize */
    { 0x8A85674Du, 0x3003184Cu - kLibsreBase },  /* _cellSpursLFQueuePushBody */
    { 0x1656D49Fu, 0x3003185Cu - kLibsreBase },  /* cellSpursLFQueueAttachLv2EventQueue */
    { 0x73E06F91u, 0x30031864u - kLibsreBase },  /* cellSpursLFQueueDetachLv2EventQueue */
};

/* libsre's internal _cellSpursSendSignal (code 0x300125D8). The real one
 * signals through the SPURS kernel's own structures, which the HLE SPURS does
 * not run, so the SPU task woken by an LFQueue push never saw the signal.
 * Route it to the runtime's task signal instead. tools/gen_libsre.py renames
 * the lifted body to libsre_func_300125D8_lifted. */
#include "ppu_context.h"
extern "C" int32_t _cellSpursSendSignal(void* taskset, uint32_t taskId);

/* C++ linkage, matching the lifter's declaration in libsre_recomp.h. */
void libsre_func_300125D8(ppu_context* ctx)
{
    const uint32_t taskset = (uint32_t)ctx->gpr[3];
    const uint32_t task_id = (uint32_t)ctx->gpr[4];
    const int32_t rc = _cellSpursSendSignal((void*)(uintptr_t)taskset, task_id);
    ctx->gpr[3] = (uint64_t)(int64_t)rc;
}

/* libsre's internal _spurs::attach_lv2_eq(spurs, queue, port*, isDynamic,
 * spursCreated) at 0x3000AF2C. The real one connects the queue to the SPURS
 * kernel's SPU thread group (sys_spu_thread_group_connect_event_all_threads),
 * which does not exist under the HLE SPURS -> ESRCH, and the LFQueue attach and
 * every push after it failed. The HLE attach records the queue and hands out a
 * port the lifted SPU code can send on. */
struct CellSpurs;
extern "C" int32_t cellSpursAttachLv2EventQueue(CellSpurs* spurs, uint32_t queue, uint8_t* port,
                                                int32_t isDynamic);

void libsre_func_3000AF2C(ppu_context* ctx)
{
    const uint32_t spurs = (uint32_t)ctx->gpr[3];
    const uint32_t queue = (uint32_t)ctx->gpr[4];
    const uint32_t port_ea = (uint32_t)ctx->gpr[5];
    const int32_t is_dynamic = (int32_t)ctx->gpr[6];
    const int32_t rc = cellSpursAttachLv2EventQueue((CellSpurs*)(uintptr_t)spurs, queue,
                                                    (uint8_t*)(uintptr_t)port_ea, is_dynamic);
    fprintf(stderr, "[diva] libsre attach_lv2_eq(spurs=0x%08X queue=%u dyn=%d) -> HLE 0x%08X\n",
            spurs, queue, is_dynamic, (uint32_t)rc);
    ctx->gpr[3] = (uint64_t)(int64_t)rc;
}

/* libsre's LFQueue waiter signal at 0x300127CC (the fpSendSignal the LFQueue
 * push hands to its waiter loop). r3 = queue m_eaSignal, r4 = waiter entry.
 *   (r3 & 0xF) == 1: r3 is a SPURS instance; entry = wid << 8 | taskId, and the
 *                    real code finds the taskset through the instance's workload
 *                    table -- which the HLE SPURS does not fill for tasksets, so it
 *                    returned CELL_SPURS_TASK_ERROR_SRCH and the inflate task never
 *                    woke. The HLE puts every taskset at wid 0; Diva has one.
 *   otherwise:       r3 is the taskset; signal task (entry & 0xFF). */
extern "C" uint32_t g_ydkj_real_taskset_ea;   /* last taskset the HLE SPURS created */

void libsre_func_300127CC(ppu_context* ctx)
{
    const uint32_t ea_signal = (uint32_t)ctx->gpr[3];
    const uint32_t entry = (uint32_t)ctx->gpr[4];
    const uint32_t task_id = entry & 0xFFu;
    uint32_t taskset = ea_signal & ~0xFu;
    if ((ea_signal & 0xFu) == 1u) {
        const uint32_t wid = (entry >> 8) & 0xFFFFFFu;
        taskset = (wid == 0) ? g_ydkj_real_taskset_ea : 0;
    }
    int32_t rc = (int32_t)0x80410905;   /* CELL_SPURS_TASK_ERROR_SRCH */
    if (taskset)
        rc = _cellSpursSendSignal((void*)(uintptr_t)taskset, task_id);
    static int n = 0;
    if (n++ < 16)
        fprintf(stderr, "[diva] LFQueue signal(eaSignal=0x%08X entry=0x%X) -> taskset 0x%08X task %u rc=0x%08X\n",
                ea_signal, entry, taskset, task_id, (uint32_t)rc);
    ctx->gpr[3] = (uint64_t)(int64_t)rc;
}

static void register_fn(uint32_t addr, void (*host)(void*))
{
    ppu_register_function(addr, reinterpret_cast<void (*)(ppu_context*)>(host));
}

extern "C" void diva_load_libsre(void)
{
    prx_module m{};
    m.name = "libsre";
    m.base = kLibsreBase;
    m.image = libsre_image;
    m.image_size = libsre_image_size;
    m.funcs = libsre_function_table;
    m.func_count = libsre_function_table_count;
    m.exports = kLibsreExports;
    m.export_count = sizeof kLibsreExports / sizeof kLibsreExports[0];

    prx_load_result r = prx_load_module(&m, register_fn);
    printf("[diva] libsre LLE (LFQueue only): ok=%d funcs=%u base=0x%08X size=0x%X\n",
           r.ok, r.funcs_registered, r.base, r.image_size);
}
