/* Save backups: on every start, before the game can write anything, a copy of
 * the save folder (gamedata\dev_hdd0\home\00000001\savedata, or under
 * PS3_GAMEDATA_ROOT -- the same place cellSaveData.c uses) goes to
 * gamedata\backups\savedata_<date>_<time>\. Only when the saves changed since
 * the last copy (sizes and dates of every file, in backups\last.sig), and only
 * the newest DIVA_SAVE_BACKUPS copies are kept (default 5; 0 = no backups).
 * F1 > Game "Restore a save backup" writes the name of one in backups\restore.txt:
 * the next start puts it in place, the saves it replaces going to
 * backups\before_restore_<date>_<time>\. */
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

static unsigned long long tree_signature(const fs::path& dir, unsigned* files)
{
    std::vector<std::wstring> lines;   /* wide: no ANSI conversion, which throws on some names */
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const unsigned long long size = it->file_size(ec);
        const long long when = (long long)it->last_write_time(ec).time_since_epoch().count();
        lines.push_back(fs::relative(it->path(), dir, ec).generic_wstring() + L"|" + std::to_wstring(size) + L"|" + std::to_wstring(when));
    }
    std::sort(lines.begin(), lines.end());
    unsigned long long h = 1469598103934665603ull;   /* FNV-1a */
    for (const auto& l : lines) { for (wchar_t c : l) { h ^= (unsigned)c; h *= 1099511628211ull; } h ^= '\n'; h *= 1099511628211ull; }
    *files = (unsigned)lines.size();
    return h;
}

static std::string stamp(const char* prefix)
{
    SYSTEMTIME t; GetLocalTime(&t);
    char name[64];
    snprintf(name, sizeof name, "%s%04d-%02d-%02d_%02d-%02d-%02d",
             prefix, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return name;
}

/* The copy is complete before the current saves move, and they move back if it cannot take their place. */
static void restore_asked(const fs::path& src, const fs::path& base)
{
    const fs::path ask = base / "restore.txt";
    char name[128] = {0};
    FILE* f = _wfopen(ask.c_str(), L"rb");
    if (!f) return;
    const size_t n = fread(name, 1, sizeof name - 1, f);
    fclose(f);
    std::error_code ec;
    fs::remove(ask, ec);                               /* once, even if it fails */
    name[n] = 0;
    const fs::path from = base / name, part = src.parent_path() / "savedata.restore", old = base / stamp("before_restore_");
    unsigned files = 0;
    if (!n || strpbrk(name, "/\\:") || name[0] == '.' || !fs::is_directory(from, ec) || (tree_signature(from, &files), !files)) {
        printf("[saves] restore: no such backup\n");
        return;
    }
    fs::remove_all(part, ec);
    fs::create_directories(src.parent_path(), ec);
    fs::copy(from, part, fs::copy_options::recursive, ec);
    if (ec) { printf("[saves] restore FAILED (%s)\n", ec.message().c_str()); fs::remove_all(part, ec); return; }
    const bool had = fs::exists(src, ec);
    if (had) fs::rename(src, old, ec);
    if (!ec) {
        fs::rename(part, src, ec);
        if (!ec) { printf("[saves] restored %s (%u files)\n", name, files); return; }
        std::error_code back;
        if (had) fs::rename(old, src, back);
    }
    printf("[saves] restore FAILED (%s), the saves did not change\n", ec.message().c_str());
    fs::remove_all(part, ec);
}

extern "C" void diva_backup_saves(void)
{
    const char* env = getenv("PS3_GAMEDATA_ROOT");
    const fs::path root = (env && *env) ? fs::path(env) : fs::path("gamedata");
    const fs::path src = root / "dev_hdd0" / "home" / "00000001" / "savedata";
    const fs::path base = root / "backups";
    restore_asked(src, base);
    int keep = 5;
    if (const char* e = getenv("DIVA_SAVE_BACKUPS")) keep = atoi(e);
    if (keep <= 0) return;
    std::error_code ec;
    if (!fs::is_directory(src, ec)) return;
    unsigned files = 0;
    const unsigned long long sig = tree_signature(src, &files);
    if (!files) return;

    char sigtxt[32];
    snprintf(sigtxt, sizeof sigtxt, "%016llx", sig);
    const fs::path sigfile = base / "last.sig";
    if (FILE* f = _wfopen(sigfile.c_str(), L"rb")) {
        char old[32] = {0};
        const size_t n = fread(old, 1, sizeof old - 1, f);
        fclose(f);
        old[n] = 0;
        if (!strcmp(old, sigtxt)) { printf("[saves] backup up to date\n"); return; }
    }

    const std::string name = stamp("savedata_");
    const fs::path dst = base / name, part = base / (name + ".part");
    fs::create_directories(base, ec);
    fs::remove_all(part, ec);
    fs::copy(src, part, fs::copy_options::recursive, ec);
    if (ec) { printf("[saves] backup FAILED (%s)\n", ec.message().c_str()); fs::remove_all(part, ec); return; }
    fs::rename(part, dst, ec);
    if (ec) { printf("[saves] backup FAILED (%s)\n", ec.message().c_str()); fs::remove_all(part, ec); return; }
    if (FILE* f = _wfopen(sigfile.c_str(), L"wb")) { fputs(sigtxt, f); fclose(f); }
    printf("[saves] %u files backed up to %ls\n", files, dst.c_str());

    /* Keep the newest `keep` (names sort by date). */
    std::vector<fs::path> all;
    for (auto& d : fs::directory_iterator(base, ec)) {
        const std::wstring n = d.path().filename().wstring();
        if (d.is_directory(ec) && n.rfind(L"savedata_", 0) == 0 && n.find(L".part") == std::wstring::npos) all.push_back(d.path());
    }
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i + keep < all.size(); i++) {
        fs::remove_all(all[i], ec);
        printf("[saves] removed old backup %ls\n", all[i].filename().c_str());
    }
}
