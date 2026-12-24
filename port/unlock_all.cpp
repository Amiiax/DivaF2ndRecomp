/* "Unlock everything" (F1 menu, Game tab): songs on every difficulty, modules,
 * customization items, skins, DIVA Room themes, furniture, items and gifts,
 * Art Gallery pictures.
 *
 * The change is made in the save the game holds in memory, on the game's own
 * thread; the game writes it (and its checksum) the next time it saves. Before
 * that, the save files are copied to gamedata\backups\before_unlock_<date>,
 * which the automatic backups never remove. What exists, and the ids, come
 * from the game's own unlock_list.ull. High scores stay; back in the Home menu the game
 * gives the titles for complete collections itself. */
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <vector>

extern "C" uint8_t* vm_base;
bool diva_read_ull(std::vector<uint8_t>& out);   /* mods.cpp */

static const uint32_t SAVE = 0xFD4B88;           /* the save as the game holds it (func_0049DF78) */
static std::atomic<int> s_state{0};              /* 0 idle, 1 asked, 2 done, -1 no save loaded, -2 failed */

/* The format word at +4 comes from the save file: 0 until one is loaded, but
 * also set in the first seconds, before the dates that follow it. */
static bool loaded(void) { return vm_base[SAVE + 7] != 0 && vm_base[SAVE + 8] != 0; }

static bool backup(void)
{
    namespace fs = std::filesystem;
    const wchar_t* env = _wgetenv(L"PS3_GAMEDATA_ROOT");
    const fs::path root = env && *env ? fs::path(env) : fs::path(L"gamedata");
    const fs::path src = root / "dev_hdd0" / "home" / "00000001" / "savedata";
    SYSTEMTIME t; GetLocalTime(&t);
    char name[64];
    snprintf(name, sizeof name, "before_unlock_%04d-%02d-%02d_%02d-%02d-%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::error_code ec;
    if (!fs::is_directory(src, ec)) return false;
    fs::create_directories(root / "backups", ec);
    ec.clear();
    fs::copy(src, root / "backups" / name, fs::copy_options::recursive, ec);
    printf("[unlock] save copied to backups\\%s: %s\n", name, ec ? ec.message().c_str() : "ok");
    return !ec;
}

/* unlock_list.ull: "ULLC", then at 0x40 {count, offset} per kind (big-endian);
 * an entry starts with its id, its first condition is at 0x10. */
static int unlock(uint8_t* save, const std::vector<uint8_t>& ull)
{
    static const struct { int section, entry; uint32_t table; int max, size; } kinds[] = {
        { 0,  96, 0x383A8, 340, 8 },   /* modules */
        { 2,  96, 0x390C8, 512, 8 },   /* customization items */
        { 8, 104, 0x38E48,  80, 8 },   /* skins */
        { 4,  96, 0x0DCF4,  64, 5 },   /* room themes */
        { 5,  96, 0x0DE34, 256, 5 },   /* furniture */
        { 6, 120, 0x0E334, 512, 5 },   /* room items */
        { 7, 104, 0x0ED34, 256, 5 },   /* gifts */
    };
    auto u32 = [&](size_t o) { return o + 4 <= ull.size() ? (uint32_t)ull[o] << 24 | ull[o + 1] << 16 | ull[o + 2] << 8 | ull[o + 3] : ~0u; };
    if (ull.size() < 0xD0 || u32(0) != 0x554C4C43) return -1;
    int n = 0;
    for (const auto& k : kinds) {
        const uint32_t count = u32(0x40 + k.section * 8), at = u32(0x44 + k.section * 8);
        if (count > 1024) return -1;
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t id = u32((size_t)at + i * k.entry);
            if (id >= (uint32_t)k.max || u32((size_t)at + i * k.entry + 0x10) == ~0u) continue;   /* -1: never given by the game */
            uint8_t* r = save + k.table + id * k.size;
            uint8_t& flags = k.size == 8 ? r[4] : r[2];   /* 4 owned (room: shown), 8 in the shop (room: owned) */
            if (k.size == 5 && !r[0] && !r[1]) { r[0] = 1; n++; }  /* how many in stock, how many placed */
            else if (k.size == 8 && !(flags & 4)) n++;
            flags |= 1 | 4 | 8;
        }
    }
    for (int i = 0; i < 100; i++) {                       /* songs: four difficulties each */
        uint8_t* r = save + 0xF330 + i * 0x3DC;
        const int pv = r[0x3D0] << 8 | r[0x3D1];
        if (!((pv >= 701 && pv <= 740) || pv >= 755)) continue;   /* the rest: tutorials, AR only */
        for (int d = 0; d < 4; d++) {
            uint8_t& status = r[0x73 + d * 0xE0];
            if (!(status & 1)) { status |= 1; n++; }
        }
    }
    for (int i = 0; i < 212; i++) {                       /* Art Gallery: ids 0-1, 1000, 2000-2005, 3000-3040... (func_004A8434) */
        uint8_t& pic = save[0x280E0 + i];
        if (pic && (pic & 6) != 6) { pic |= 6; n++; }   /* 0: no such picture */
    }
    return n;
}

/* F1 menu: ask, and what to say about it. */
void diva_unlock_all(void) { s_state = 1; }
int  diva_unlock_state(void) { return s_state; }

/* Every frame, on the game's thread (func_006AF174). */
void diva_unlock_tick(void)
{
    static bool test = getenv("DIVA_TEST_UNLOCK") != nullptr;
    if (test && loaded()) { test = false; s_state = 1; }
    if (s_state != 1) return;
    uint8_t* save = vm_base + SAVE;
    std::vector<uint8_t> ull;
    if (!loaded()) { s_state = -1; return; }
    if (!backup() || !diva_read_ull(ull)) { s_state = -2; return; }
    const int n = unlock(save, ull);
    printf("[unlock] %d thing(s) unlocked\n", n);
    s_state = n < 0 ? -2 : 2;
}
