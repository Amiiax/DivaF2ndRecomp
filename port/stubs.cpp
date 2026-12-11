/*
 * ps3recomp game project -- game-specific hooks and overrides.
 *
 * main.cpp is the runner and is game-agnostic. This file is where a port puts
 * everything that is not: the PRX loading hook it must answer, overrides for
 * firmware functions the HLE library gets wrong for this title, and patches
 * over recompiled code.
 *
 * It starts out as the empty version of all of that, which is what a game with
 * no lifted PRX and no overrides needs.
 */

#include <cstdio>
#include <cstring>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

/* ---------------------------------------------------------------------------
 * PRX loading
 *
 * main.cpp calls this once, after the lifted function table is registered and
 * vm_base is live, before the game runs. A title that lifts a real system PRX
 * -- libsre, which is cellSpurs and cellSync -- loads its image into guest RAM
 * here and registers its exports. Most ports never need to: the HLE library
 * answers those modules instead.
 * -----------------------------------------------------------------------*/

#ifdef DIVA_LIBSRE
extern "C" void diva_load_libsre(void);
#endif

/* ---------------------------------------------------------------------------
 * cellResc helpers the runtime does not implement. The game calls both during
 * display setup; with them faked as CELL_OK their output structs stayed
 * unwritten and cellRescSetSrc then received a garbage source (pitch
 * 17568104, 0x0). Registered from a port-extension start hook, i.e. after
 * ppu_hle_init, so they win over any default.
 * -----------------------------------------------------------------------*/
#include "port_extension.h"

/* Big-endian guest accessors (ppu_memory.h is C11-atomics only, not C++). */
extern "C" uint8_t* vm_base;
static inline uint8_t  vm_read8(uint32_t a)  { return vm_base[a]; }
static inline uint16_t vm_read16(uint32_t a) { return (uint16_t)(vm_base[a] << 8 | vm_base[a + 1]); }
static inline uint32_t vm_read32(uint32_t a) { return (uint32_t)vm_read16(a) << 16 | vm_read16(a + 2); }
static inline void vm_write16(uint32_t a, uint16_t v) { vm_base[a] = (uint8_t)(v >> 8); vm_base[a + 1] = (uint8_t)v; }
static inline void vm_write32(uint32_t a, uint32_t v) { vm_write16(a, (uint16_t)(v >> 16)); vm_write16(a + 2, (uint16_t)v); }

extern "C" void ps3_hle_register(unsigned int nid, const char* name, void* handler);

static constexpr uint32_t kRescErrorBadArgument = 0x80210303u;  /* CELL_RESC_ERROR_BAD_ARGUMENT */

/* cellRescVideoOutResolutionId2RescBufferMode(u32 resolutionId, u32* bufferMode) */
static uint64_t diva_cellRescVideoOutResolutionId2RescBufferMode(uint64_t res_id, uint64_t out_ea,
                                                                 uint64_t, uint64_t, uint64_t,
                                                                 uint64_t, uint64_t, uint64_t)
{
    uint32_t mode;
    switch ((uint32_t)res_id) {
    case 1: mode = 0x8; break;  /* 1080 -> CELL_RESC_1920x1080 */
    case 2: mode = 0x4; break;  /* 720  -> CELL_RESC_1280x720  */
    case 4: mode = 0x1; break;  /* 480  -> CELL_RESC_720x480   */
    case 5: mode = 0x2; break;  /* 576  -> CELL_RESC_720x576   */
    default: return kRescErrorBadArgument;
    }
    if (!(uint32_t)out_ea) return kRescErrorBadArgument;
    vm_write32((uint32_t)out_ea, mode);
    return CELL_OK;
}

/* cellRescGcmSurface2RescSrc(const CellGcmSurface*, CellRescSrc*)
 *   CellGcmSurface: +0x02 colorFormat u8, +0x08 colorOffset[0], +0x18 colorPitch[0],
 *                   +0x34 width u16, +0x36 height u16
 *   CellRescSrc:    +0x0 format u32, +0x4 pitch u32, +0x8 width u16,
 *                   +0xA height u16, +0xC offset u32 */
static uint64_t diva_cellRescGcmSurface2RescSrc(uint64_t surf_ea, uint64_t src_ea,
                                                uint64_t, uint64_t, uint64_t,
                                                uint64_t, uint64_t, uint64_t)
{
    const uint32_t s = (uint32_t)surf_ea, d = (uint32_t)src_ea;
    if (!s || !d) return kRescErrorBadArgument;
    const uint32_t format = vm_read8(s + 0x02);
    const uint32_t offset = vm_read32(s + 0x08);
    const uint32_t pitch  = vm_read32(s + 0x18);
    const uint16_t width  = vm_read16(s + 0x34);
    const uint16_t height = vm_read16(s + 0x36);
    vm_write32(d + 0x0, format);
    vm_write32(d + 0x4, pitch);
    vm_write16(d + 0x8, width);
    vm_write16(d + 0xA, height);
    vm_write32(d + 0xC, offset);
    static int logged = 0;   /* called every frame: the first few only */
    if (logged < 4 && ++logged)
        printf("[diva] cellRescGcmSurface2RescSrc: fmt=%u %ux%u pitch=%u offset=0x%X\n",
               format, width, height, pitch, offset);
    return CELL_OK;
}

static void diva_register_hle(const char*)
{
    ps3_hle_register(0xD1CA0503u, "cellRescVideoOutResolutionId2RescBufferMode",
                     (void*)diva_cellRescVideoOutResolutionId2RescBufferMode);
    ps3_hle_register(0x01220224u, "cellRescGcmSurface2RescSrc",
                     (void*)diva_cellRescGcmSurface2RescSrc);
}

static int s_diva_hle_registered = [] {
    PortExtensionCallbacks c{};
    c.start = diva_register_hle;
    return port_extension_register(&c);
}();

extern "C" void ps3_load_prx_modules(void)
{
#ifdef DIVA_LIBSRE
    diva_load_libsre();
#endif
}

/* ---------------------------------------------------------------------------
 * Example: Override a specific NID
 *
 * The module system resolves function imports by NID.  To replace a default
 * HLE stub with custom logic, register your function at init time.
 * -----------------------------------------------------------------------*/

/*
 * Example: override cellGcmSetFlipMode (NID 0xA53D12AE) to force vsync.
 *
 *   static void my_cellGcmSetFlipMode(u32 mode)
 *   {
 *       printf("[hook] cellGcmSetFlipMode: forcing VSYNC (was %u)\n", mode);
 *       // Force vsync regardless of what the game requested
 *       cellGcmSetFlipMode(CELL_GCM_DISPLAY_VSYNC);
 *   }
 *
 * Then in your init code:
 *
 *   ps3::modules::override_nid(0xA53D12AE,
 *       reinterpret_cast<void*>(my_cellGcmSetFlipMode));
 */

/* ---------------------------------------------------------------------------
 * Example: Hook into module loading
 *
 * You can intercept cellSysmoduleLoadModule to perform custom actions
 * when a particular module is loaded.
 * -----------------------------------------------------------------------*/

/*
 *   static s32 my_loadmodule_hook(u16 id)
 *   {
 *       printf("[hook] Module 0x%04X loaded\n", id);
 *
 *       if (id == CELL_SYSMODULE_AUDIO) {
 *           // Perform custom audio backend initialization
 *           init_my_audio_backend();
 *       }
 *
 *       // Call the original implementation
 *       return cellSysmoduleLoadModule(id);
 *   }
 */

/* ---------------------------------------------------------------------------
 * Game-specific patches
 *
 * Sometimes you need to patch recompiled code at specific addresses.
 * Use the patch system to modify behavior without editing generated code.
 * -----------------------------------------------------------------------*/

/*
 *   // Skip an integrity check at guest address 0x00812FA0
 *   ps3::patches::nop_range(0x00812FA0, 0x00812FB0);
 *
 *   // Replace a function call with a direct return
 *   ps3::patches::force_return(0x009A1000, 0);  // return 0
 */
