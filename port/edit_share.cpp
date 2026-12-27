/* Edit Data sharing: the edits\ folder beside the port.
 *   edits\*.divaedit   dropped there by the player: put in a free Edit slot when
 *                      the game lists its Edits, then moved to edits\_installed
 *                      (edits\_failed when it is not a sound Edit).
 *   edits\my edits\    a copy of every Edit the player saves, ready to share.
 * A .divaedit is the Edit's own SECURE.BIN, byte for byte: big-endian words
 * 0x64, 0x14062614 (format), CRC-32 of what follows offset 16, that size. It
 * holds neither the slot nor the music (an MP3 is found again by its title). */
#include "os.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <vector>
#include "../../libs/system/ps3_psf.h"   /* from runtime/ppu, on the include path */

namespace fs = std::filesystem;
typedef std::vector<unsigned char> Bytes;

extern "C" void (*g_ps3_savedata_hook)(const char* name, int saved);   /* cellSaveData.c */
extern "C" int (*g_ps3_savedata_pick)(int op, const char* list, int count, const char* new_name, const char* focus);
/* options_menu.cpp: shows the rows, returns the one chosen or -1; -2 when there is no menu. */
int diva_menu_pick(const wchar_t* title, const std::vector<std::wstring>& rows, int focus);
const wchar_t* diva_tr(const wchar_t* en);   /* options_menu.cpp */

static const char  PREFIX[] = "NPUB31488_EDIT";
static const int   SLOTS = 80;                 /* EDIT00..EDIT79 */
static const size_t MAX_SIZE = 16 + 0x40000;   /* the game's own limit */

static fs::path s_edits, s_saves;
static std::mutex s_lock;

static unsigned be32(const Bytes& b, size_t o)
{
    return (unsigned)b[o] << 24 | (unsigned)b[o + 1] << 16 | (unsigned)b[o + 2] << 8 | b[o + 3];
}

static unsigned crc32(const unsigned char* p, size_t n)
{
    unsigned c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}

/* Why the file is not an Edit, or nullptr when it is one. */
static const char* edit_fault(const Bytes& b)
{
    if (b.size() < 16 + 0x628 || b.size() > MAX_SIZE) return "wrong size";
    if (be32(b, 0) != 0x64 || be32(b, 4) != 0x14062614) return "not an Edit of this game";
    if (be32(b, 12) != b.size() - 16) return "incomplete";
    if (be32(b, 8) != crc32(b.data() + 16, b.size() - 16)) return "damaged";
    return nullptr;
}

static bool read_file(const fs::path& p, Bytes& b)
{
    b.clear();
    std::error_code ec;
    const auto n = fs::file_size(p, ec);
    if (ec || n > MAX_SIZE) return !ec;      /* too big: left empty, refused by edit_fault */
    FILE* f = os_fopen(p, "rb");
    if (!f) return false;                    /* still being copied: next time */
    b.resize((size_t)n);
    const bool ok = fread(b.data(), 1, b.size(), f) == b.size();
    fclose(f);
    return ok;
}

static bool write_file(const fs::path& p, const void* d, size_t n)
{
    FILE* f = os_fopen(p, "wb");
    if (!f) return false;
    const bool ok = fwrite(d, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

static fs::path slot_dir(int i)
{
    char n[32]; snprintf(n, sizeof n, "%s%02d", PREFIX, i);
    return s_saves / n;
}

/* Move without ever replacing a file: "name (2).divaedit"... */
static void move_to(const fs::path& from, const fs::path& dir)
{
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::path to = dir / from.filename();
    for (int i = 2; fs::exists(to, ec) && i < 1000; i++)
        to = dir / (from.stem().wstring() + L" (" + std::to_wstring(i) + L")" + from.extension().wstring());
    if (!os_move(from, to, false)) printf("[edits] could not move %ls\n", from.wstring().c_str());
}

static std::vector<fs::path> edit_files(const fs::path& dir)
{
    std::vector<fs::path> v;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && !_wcsicmp(it->path().extension().wstring().c_str(), L".divaedit")) v.push_back(it->path());
    return v;
}

/* DETAIL of the save, line by line as the game writes it (0x1D3F0, 0x4A8634):
 * Edit Play reads the creator, the BPM and the stars there, not in the Edit. */
static std::string edit_detail(const Bytes& b)
{
    wchar_t name[20] = L"";                    /* UTF-16 at 0xD2, 19 characters at most */
    for (int i = 0; i < 19; i++) name[i] = (wchar_t)(b[0xD2 + 2 * i] << 8 | b[0xD3 + 2 * i]);
    for (wchar_t* c = name; *c; c++) if (*c < 32) *c = L' ';
    const std::string creator = os_utf8(name);
    const unsigned w = be32(b, 0x1C);
    float bpm; memcpy(&bpm, &w, 4);
    if (!(bpm >= 1 && bpm < 1000)) bpm = 120;
    const int half_stars = b[0x2C] <= 20 ? b[0x2C] : 0;
    char d[160];
    int n = snprintf(d, sizeof d, "Edit Data\n%s\n\nBPM:%d\n", creator.c_str(), (int)bpm);
    if (b[0x2D]) snprintf(d + n, sizeof d - n, "VIDEO_ONLY");
    else snprintf(d + n, sizeof d - n, "Difficulty:%d.%d", half_stars / 2, half_stars % 2 * 5);
    return d;
}

/* The save folder is made complete beside the saves, then renamed into place. */
static bool install(const Bytes& b, const fs::path& dst, const fs::path& file)
{
    const fs::path tmp = s_saves.parent_path() / "edit_import.tmp";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    std::wstring name = file.stem().wstring();             /* "Edit 04 - Title" (export_one): the slot was the sender's */
    if (name.size() > 10 && !name.compare(0, 5, L"Edit ") && iswdigit(name[5]) && iswdigit(name[6]) && !name.compare(7, 3, L" - ")) name.erase(0, 10);
    const std::string title = os_utf8(name.c_str());
    unsigned char sfo[4096];
    const size_t n = ps3_psf_build(sfo, sizeof sfo, dst.filename().string().c_str(),
                                   "Hatsune Miku: Project DIVA F 2nd", title.c_str(), edit_detail(b).c_str(), 0, "");
    if (n && write_file(tmp / "SECURE.BIN", b.data(), b.size()) && write_file(tmp / "PARAM.PFD", "SECURE.BIN\n", 11) &&
        write_file(tmp / "PARAM.SFO", sfo, n)) {
        fs::rename(tmp, dst, ec);
        if (!ec) return true;
    }
    fs::remove_all(tmp, ec);
    return false;
}

static void import_all(void)
{
    const auto files = edit_files(s_edits);
    if (files.empty()) return;
    std::set<unsigned> have;
    std::vector<int> free_slots;
    std::error_code ec;
    for (int i = 0; i < SLOTS; i++) {
        Bytes b;
        if (!fs::exists(slot_dir(i), ec)) free_slots.push_back(i);
        else if (read_file(slot_dir(i) / "SECURE.BIN", b) && !edit_fault(b)) have.insert(be32(b, 8));
    }
    size_t next = 0;
    for (const auto& f : files) {
        Bytes b;
        if (!read_file(f, b)) continue;
        if (const char* why = edit_fault(b)) {
            printf("[edits] %ls refused: %s\n", f.filename().wstring().c_str(), why);
            move_to(f, s_edits / "_failed");
            continue;
        }
        if (!have.count(be32(b, 8))) {
            if (next == free_slots.size()) { printf("[edits] all %d Edit slots are used: %ls waits\n", SLOTS, f.filename().wstring().c_str()); continue; }
            const fs::path dst = slot_dir(free_slots[next]);
            if (!install(b, dst, f)) { printf("[edits] could not install %ls\n", f.filename().wstring().c_str()); continue; }
            next++;
            have.insert(be32(b, 8));
            printf("[edits] %ls -> %ls\n", f.filename().wstring().c_str(), dst.filename().wstring().c_str());
        }
        move_to(f, s_edits / "_installed");
    }
}

/* SUB_TITLE of a save this port wrote: the Edit's name. */
static std::wstring save_title(const fs::path& dir)
{
    Bytes b;
    if (!read_file(dir / "PARAM.SFO", b) || b.size() < 20) return L"";
    const size_t keys = ps3_psf_get32(&b[8]), data = ps3_psf_get32(&b[12]), n = ps3_psf_get32(&b[16]);
    b.push_back(0);
    for (size_t i = 0; i < n && 20 + 16 * (i + 1) < b.size(); i++) {
        const unsigned char* e = &b[20 + 16 * i];
        const size_t k = keys + ps3_psf_get16(e), d = data + ps3_psf_get32(e + 12);
        if (k < b.size() && d < b.size() && !strcmp((const char*)&b[k], "SUB_TITLE")) return os_wide((const char*)&b[d]);
    }
    return L"";
}

static void export_one(const fs::path& dir)
{
    Bytes b, old;
    if (!read_file(dir / "SECURE.BIN", b) || edit_fault(b)) return;
    /* Someone else's Edit, as received: not one of the player's. */
    for (const auto& f : edit_files(s_edits / "_installed"))
        if (read_file(f, old) && old == b) return;
    std::wstring t = save_title(dir);
    for (wchar_t& c : t) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L'_';
    if (t.size() > 80) t.resize(80);
    const std::wstring slot = dir.filename().wstring().substr(sizeof PREFIX - 1);
    const fs::path out = s_edits / L"my edits";
    std::error_code ec;
    fs::create_directories(out, ec);
    const fs::path to = out / (L"Edit " + slot + (t.empty() ? L"" : L" - " + t) + L".divaedit");
    if (read_file(to, old) && old == b) return;
    fs::path part = to; part += L".part";
    if (write_file(part, b.data(), b.size()) && os_move(part, to, true))
        printf("[edits] saved a copy: %ls\n", to.filename().wstring().c_str());
    else { fs::remove(part, ec); printf("[edits] could not write %ls\n", to.wstring().c_str()); }
}

/* cellSaveData: before the game's saves are listed (name = the folders' prefix),
 * and after one was written (name = its folder). Only a listing of every Edit
 * imports: the game then learns at once which slots are taken. */
static void on_savedata(const char* name, int saved)
{
    if (strncmp(name, PREFIX, sizeof PREFIX - 1)) return;
    const bool all = !name[sizeof PREFIX - 1];
    if (saved == all) return;
    std::lock_guard<std::mutex> g(s_lock);
    if (saved) export_one(s_saves / name);
    else import_all();
}

bool g_edit_open;      /* the editor is on screen (game_hooks.cpp) */

/* The console's "choose a save" screen, for the Edits: op 0 load, 1 save, 2 delete.
 * Other saves (one per player) keep the runtime's choice: -2. */
static int pick_edit(int op, const char* list, int count, const char* new_name, const char* focus)
{
    if (strncmp(count ? list : new_name, PREFIX, sizeof PREFIX - 1)) return -2;
    std::vector<std::wstring> rows, names;
    int at = 0;
    const int first = *new_name ? 1 : 0;      /* the free slot comes first */
    if (first) rows.push_back(std::wstring(diva_tr(L"New Edit (slot ")) + os_wide(new_name + sizeof PREFIX - 1) + L")");
    for (int i = 0; i < count; i++) {
        const char* n = list + 48 * i;
        if (strnlen(n, 32) < sizeof PREFIX - 1 || strnlen(n, 32) == 32) return -2;
        const std::wstring t = save_title(s_saves / n);
        names.push_back(os_wide(n + sizeof PREFIX - 1) + L" - " + (t.empty() ? diva_tr(L"(no name)") : t));
        rows.push_back(std::wstring(op == 1 ? diva_tr(L"Replace ") : L"") + names.back());
        if (!strcmp(n, focus)) at = first + i;
    }
    if (first && !g_edit_open) at = 0;        /* "Duplicate an Edit": the game points at the original */
    for (;;) {
        const int r = diva_menu_pick(diva_tr(op == 0 ? L"LOAD AN EDIT" : op == 1 ? L"SAVE THE EDIT" : L"DELETE AN EDIT"), rows, at);
        if (r < 0) return r;
        if (r < first) return count;
        const int i = r - first;
        if (op == 0 || (op == 1 && !strcmp(list + 48 * i, focus))) return i;   /* its own slot: no question */
        const int sure = diva_menu_pick(diva_tr(op == 1 ? L"REPLACE THIS EDIT?" : L"DELETE THIS EDIT?"),
                                        { diva_tr(L"No, go back"), diva_tr(op == 1 ? L"Yes, replace " : L"Yes, delete ") + names[i] }, 0);
        if (sure == 1) return i;
        at = r;
    }
}

extern "C" void diva_edits_init(const char* root)
{
    const char* env = getenv("PS3_GAMEDATA_ROOT");
    s_saves = ((env && *env) ? fs::path(env) : fs::path("gamedata")) / "dev_hdd0" / "home" / "00000001" / "savedata";
    s_edits = fs::path(root) / "edits";
    std::error_code ec;
    fs::create_directories(s_edits, ec);
    for (int i = 0; i < SLOTS; i++) if (fs::exists(slot_dir(i), ec)) export_one(slot_dir(i));
    g_ps3_savedata_hook = on_savedata;
    g_ps3_savedata_pick = pick_edit;
}
