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
