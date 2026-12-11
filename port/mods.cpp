/* Mods: mods\<name>\ next to settings.ini, laid out like the game's rom\
 * folder. Mods load in name order (a later one wins over an earlier one for
 * the same file); a folder whose name starts with '_' or '.' is off.
 *
 *  - A file at the top of a mod (no sub-folder) that is not a loose file of
 *    rom\ is an entry of rom\data.psarc, where nearly everything lives
 *    (models, 2D, songs' data: aet_*.farc, rob*.farc, pv_*.dsc...). It
 *    replaces the entry of the same name (case does not matter), or is added.
 *    The game reads the archive itself and never looks for loose files, so
 *    the archive is rebuilt once, with these entries swapped, into
 *    mods\.cache\data.psarc (a copy of the 2.9 GB original; kept until the
 *    mods change), and both copies the game opens (the disc one and the one it
 *    installs in dev_hdd0) are served from it.
 *  - Any other file replaces the loose file at that path under rom\
 *    (sound\bgm\*.ogg, movie\*.avc...).
 *
 * DIVA_MODS=0 turns mods off. The F1 menu (Mods tab) turns each one on or off by
 * renaming its folder. */
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern "C" void (*g_ps3_fs_redirect)(const char* guest, char* host, size_t cap);   /* sys_fs.c */
extern "C" char* stbi_zlib_decode_malloc(const char* buffer, int len, int* outlen);    /* stb_image */

namespace {

std::string s_psarc;                          /* the rebuilt archive, empty if none */
std::map<std::string, std::string> s_loose;   /* lower-case path under rom/ -> mod file */

std::string lower(std::string s)
{
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

bool is_file(const std::string& p)
{
    const DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

struct ModFile { std::string rel, host; uint64_t size; uint64_t mtime; };

void scan(const std::string& dir, const std::string& rel, std::vector<ModFile>& out)
{
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const std::string n = fd.cFileName;
        if (n == "." || n == "..") continue;
        const std::string r = rel.empty() ? n : rel + "/" + n;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) scan(dir + "\\" + n, r, out);
        else out.push_back({ r, dir + "\\" + n,
                             (uint64_t)fd.nFileSizeHigh << 32 | fd.nFileSizeLow,
                             (uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32 | fd.ftLastWriteTime.dwLowDateTime });
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

bool md5(const std::string& s, uint8_t out[16])
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, nullptr, 0) != 0) return false;
    const bool ok = BCryptHash(alg, nullptr, 0, (PUCHAR)s.data(), (ULONG)s.size(), out, 16) == 0;
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

uint64_t be(const uint8_t* p, int n) { uint64_t v = 0; for (int i = 0; i < n; i++) v = v << 8 | p[i]; return v; }
void put(std::vector<uint8_t>& b, uint64_t v, int n) { for (int i = n - 1; i >= 0; i--) b.push_back((uint8_t)(v >> (8 * i))); }

/* PSARC 1.4, zlib, 64 KB blocks, 30-byte entries, 2-byte block sizes (what
 * data.psarc is). Entry 0 is the list of names, entry i+1 the file named on
 * line i; an entry's MD5 is that of its name in upper case. A block size of 0
 * is a full stored block, a size equal to the block's length a stored one. */
struct Psarc {
    FILE* f = nullptr;
    uint32_t bsz = 0, flags = 0;
    struct Ent { uint8_t md5[16]; uint32_t blk; uint64_t size, off; };
    std::vector<Ent> ents;
    std::vector<uint32_t> blocks;
    std::vector<std::string> names;

    uint64_t nblocks(uint64_t size) const { return (size + bsz - 1) / bsz; }
    uint64_t stored(const Ent& e) const     /* bytes the entry takes in the file */
    {
        uint64_t n = 0;
        for (uint64_t i = 0; i < nblocks(e.size); i++) n += blocks[e.blk + i] ? blocks[e.blk + i] : bsz;
        return n;
    }
    bool open(const std::string& path)
    {
        f = fopen(path.c_str(), "rb");
        if (!f) return false;
        uint8_t h[32];
        if (fread(h, 1, 32, f) != 32 || memcmp(h, "PSAR", 4) || memcmp(h + 8, "zlib", 4)) return false;
        const uint32_t toclen = (uint32_t)be(h + 12, 4), esz = (uint32_t)be(h + 16, 4), n = (uint32_t)be(h + 20, 4);
        bsz = (uint32_t)be(h + 24, 4); flags = (uint32_t)be(h + 28, 4);
        if (esz != 30 || bsz != 0x10000 || n == 0 || toclen < 32 + n * 30) return false;
        std::vector<uint8_t> toc(toclen - 32);
        if (fread(toc.data(), 1, toc.size(), f) != toc.size()) return false;
        for (uint32_t i = 0; i < n; i++) {
            const uint8_t* e = &toc[i * 30];
            Ent x; memcpy(x.md5, e, 16); x.blk = (uint32_t)be(e + 16, 4); x.size = be(e + 20, 5); x.off = be(e + 25, 5);
            ents.push_back(x);
        }
        for (size_t i = n * 30; i + 2 <= toc.size(); i += 2) blocks.push_back((uint32_t)be(&toc[i], 2));
        /* the names */
        std::string list;
        const Ent& m = ents[0];
        _fseeki64(f, (long long)m.off, SEEK_SET);
        for (uint64_t i = 0; i < nblocks(m.size); i++) {
            const uint32_t z = blocks[m.blk + i] ? blocks[m.blk + i] : bsz;
            const uint64_t want = std::min<uint64_t>(bsz, m.size - i * bsz);
            std::vector<char> c(z);
            if (fread(c.data(), 1, z, f) != z) return false;
            if (z == want) { list.append(c.data(), z); continue; }
            int len = 0;
            char* d = stbi_zlib_decode_malloc(c.data(), (int)z, &len);
            if (!d) return false;
            list.append(d, (size_t)len); free(d);
        }
        size_t a = 0;
        while (a <= list.size()) {
            size_t b = list.find('\n', a);
            if (b == std::string::npos) b = list.size();
            names.push_back(list.substr(a, b - a));
            a = b + 1;
        }
        return names.size() == ents.size() - 1;
    }
};

/* Write the archive with the given entries swapped or added. */
bool rebuild(Psarc& src, const std::vector<std::pair<std::string, std::string>>& files, const std::string& out)
{
    std::map<std::string, size_t> index;   /* upper-case name -> entry */
    for (size_t i = 0; i < src.names.size(); i++) {
        std::string u = src.names[i]; for (char& c : u) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        index[u] = i + 1;
    }
    std::vector<std::string> names = src.names;
    std::map<size_t, std::string> repl;    /* entry -> mod file */
    for (const auto& fl : files) {
        std::string u = fl.first; for (char& c : u) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        auto it = index.find(u);
        if (it != index.end()) repl[it->second] = fl.second;
        else { names.push_back(fl.first); index[u] = names.size(); repl[names.size()] = fl.second; }
    }
    std::string list;
    for (size_t i = 0; i < names.size(); i++) { if (i) list += '\n'; list += names[i]; }

    const size_t n = names.size() + 1;
    const uint64_t bsz = src.bsz;
    /* sizes first: the table of contents comes before the data */
    std::vector<uint64_t> size(n);
    size[0] = list.size();
    for (size_t i = 1; i < n; i++) {
        auto r = repl.find(i);
        if (r == repl.end()) { size[i] = src.ents[i].size; continue; }
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (!GetFileAttributesExA(r->second.c_str(), GetFileExInfoStandard, &a)) return false;
        size[i] = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    }
    std::vector<uint32_t> blocks;
    std::vector<uint32_t> first(n);
    std::vector<uint64_t> bytes(n);
    for (size_t i = 0; i < n; i++) {
        first[i] = (uint32_t)blocks.size();
        const bool kept = i > 0 && !repl.count(i);
        if (kept) {
            const Psarc::Ent& e = src.ents[i];
            for (uint64_t k = 0; k < src.nblocks(e.size); k++) blocks.push_back(src.blocks[e.blk + k]);
            bytes[i] = src.stored(e);
        } else {                           /* stored as is, not compressed */
            for (uint64_t k = 0; k * bsz < size[i]; k++) blocks.push_back(size[i] - k * bsz >= bsz ? 0 : (uint32_t)(size[i] - k * bsz));
            bytes[i] = size[i];
        }
    }
    const uint64_t toclen = 32 + n * 30 + blocks.size() * 2;
    std::vector<uint8_t> head;
    head.insert(head.end(), { 'P', 'S', 'A', 'R' }); put(head, 0x00010004, 4);
    head.insert(head.end(), { 'z', 'l', 'i', 'b' }); put(head, toclen, 4); put(head, 30, 4);
    put(head, n, 4); put(head, bsz, 4); put(head, src.flags, 4);
    uint64_t off = toclen;
    for (size_t i = 0; i < n; i++) {
        uint8_t m[16] = {};
        if (i) {
            std::string u = names[i - 1]; for (char& c : u) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            if (i < src.ents.size() && !repl.count(i)) memcpy(m, src.ents[i].md5, 16);
            else if (!md5(u, m)) return false;
        }
        head.insert(head.end(), m, m + 16);
        put(head, first[i], 4); put(head, size[i], 5); put(head, off, 5);
        off += bytes[i];
    }
    for (uint32_t b : blocks) put(head, b, 2);

    const std::string tmp = out + ".part";
    FILE* o = fopen(tmp.c_str(), "wb");
    if (!o) return false;
    bool ok = fwrite(head.data(), 1, head.size(), o) == head.size();
    ok = ok && fwrite(list.data(), 1, list.size(), o) == list.size();
    std::vector<char> buf(8 << 20);
    uint64_t done = 0, total = off;
    DWORD last = GetTickCount();
    for (size_t i = 1; ok && i < n; i++) {
        auto r = repl.find(i);
        FILE* in = r == repl.end() ? src.f : fopen(r->second.c_str(), "rb");
        if (!in) { ok = false; break; }
        if (r == repl.end()) _fseeki64(in, (long long)src.ents[i].off, SEEK_SET);
        for (uint64_t left = bytes[i]; ok && left;) {
            const size_t k = (size_t)std::min<uint64_t>(left, buf.size());
            ok = fread(buf.data(), 1, k, in) == k && fwrite(buf.data(), 1, k, o) == k;
            left -= k; done += k;
        }
        if (in != src.f) fclose(in);
        if (GetTickCount() - last > 2000) {
            last = GetTickCount();
            printf("[mods] building data.psarc: %d%%\n", (int)(done * 100 / (total ? total : 1)));
        }
    }
    ok = (fclose(o) == 0) && ok;
    if (!ok) { DeleteFileA(tmp.c_str()); return false; }
    SetFileAttributesA(out.c_str(), FILE_ATTRIBUTE_NORMAL);
    DeleteFileA(out.c_str());
    if (!MoveFileA(tmp.c_str(), out.c_str())) return false;
    /* Read-only: a game write redirected here fails instead of truncating it. */
    SetFileAttributesA(out.c_str(), FILE_ATTRIBUTE_READONLY);
    return true;
}

void redirect(const char* guest, char* host, size_t cap)
{
    const char* r = strstr(guest, "/rom/");
    if (!r) {                              /* the copy the game installs in dev_hdd0 */
        /* Only an install copy that already exists: while the game writes
         * one, it must not land on the cache (which is read-only as well). */
        if (!s_psarc.empty() && strstr(guest, "_CACHE/USRDIR/install/data.psarc") && is_file(host))
            snprintf(host, cap, "%s", s_psarc.c_str());
        return;
    }
    const std::string rel = lower(r + 5);
    if (rel == "data.psarc") { if (!s_psarc.empty()) snprintf(host, cap, "%s", s_psarc.c_str()); return; }
    auto it = s_loose.find(rel);
    if (it != s_loose.end()) snprintf(host, cap, "%s", it->second.c_str());
}

} // namespace

/* Called once before the game runs (main.cpp), with the folder that holds
 * settings.ini and the game's rom folder. */
extern "C" void diva_mods_init(const char* root, const char* rom)
{
    const char* e = getenv("DIVA_MODS");
    if (e && !strcmp(e, "0")) return;
    const std::string dir = std::string(root) + "\\mods";
    std::vector<std::string> mods;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (fd.cFileName[0] == '.' || fd.cFileName[0] == '_') continue;
        mods.push_back(fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    std::sort(mods.begin(), mods.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    if (mods.empty()) return;

    std::map<std::string, ModFile> chosen;   /* lower rel -> file, later mods win */
    for (const std::string& m : mods) {
        std::vector<ModFile> files;
        scan(dir + "\\" + m, "", files);
        for (ModFile& f : files) chosen[lower(f.rel)] = f;
        printf("[mods] %s: %zu file(s)\n", m.c_str(), files.size());
    }
    std::vector<std::pair<std::string, std::string>> entries;
    std::string sig;
    for (auto& [key, f] : chosen) {
        const bool top = f.rel.find('/') == std::string::npos;
        std::string loose = std::string(rom) + "\\" + f.rel;
        for (char& c : loose) if (c == '/') c = '\\';
        if (top && !is_file(loose)) {
            entries.push_back({ f.rel, f.host });
            char line[64]; snprintf(line, sizeof line, "|%llu|%llu\n", (unsigned long long)f.size, (unsigned long long)f.mtime);
            sig += f.host + line;
        } else {
            s_loose[key] = f.host;
        }
    }
    printf("[mods] %zu loose file(s), %zu data.psarc entr%s\n", s_loose.size(), entries.size(), entries.size() == 1 ? "y" : "ies");

    if (!entries.empty()) {
        const std::string src = std::string(rom) + "\\data.psarc";
        const std::string cache = dir + "\\.cache";
        const std::string out = cache + "\\data.psarc", sigf = cache + "\\data.sig";
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (GetFileAttributesExA(src.c_str(), GetFileExInfoStandard, &a)) {
            char line[64]; snprintf(line, sizeof line, "source|%llu\n",
                                    (unsigned long long)((uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow));
            sig += line;
        }
        std::string old;
        if (FILE* f = fopen(sigf.c_str(), "rb")) {
            char b[4096]; size_t k;
            while ((k = fread(b, 1, sizeof b, f)) > 0) old.append(b, k);
            fclose(f);
        }
        if (old == sig && is_file(out)) {
            s_psarc = out;
            printf("[mods] data.psarc: up to date\n");
        } else {
            CreateDirectoryA(cache.c_str(), nullptr);
            DeleteFileA(sigf.c_str());
            Psarc p;
            const DWORD t0 = GetTickCount();
            if (!p.open(src)) printf("[mods] cannot read %s: data.psarc entries skipped\n", src.c_str());
            else if (!rebuild(p, entries, out)) printf("[mods] could not write %s: data.psarc entries skipped\n", out.c_str());
            else {
                s_psarc = out;
                if (FILE* f = fopen(sigf.c_str(), "wb")) { fwrite(sig.data(), 1, sig.size(), f); fclose(f); }
                printf("[mods] data.psarc rebuilt in %.1f s\n", (GetTickCount() - t0) / 1000.0);
            }
            if (p.f) fclose(p.f);
        }
    }
    if (!s_psarc.empty() || !s_loose.empty()) g_ps3_fs_redirect = redirect;
}
#endif
