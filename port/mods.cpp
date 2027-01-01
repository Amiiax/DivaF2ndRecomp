/* Mods: mods\<name>\ next to settings.ini, laid out like the game's rom\
 * folder. Mods load in name order (a later one wins over an earlier one for
 * the same file); a folder whose name starts with '_' or '.' is off.
 *
 *  - A file at the top of a mod (no sub-folder) that is not a loose file of
 *    rom\ is an entry of rom\data.psarc, where nearly everything lives
 *    (models, 2D, songs' data: aet_*.farc, rob*.farc, pv_*.dsc...). It
 *    replaces the entry of the same name (case does not matter), or is added.
 *    The game reads the archive itself and never looks for loose files, so
 *    the changes are laid over the original as it is read (overlay below, and
 *    g_ps3_fs_overlay_path in ppu_fs.cpp): nothing is copied. Both copies the
 *    game opens (the disc one, the one it installs in dev_hdd0) get them.
 *  - Any other file replaces the loose file at that path under rom\
 *    (sound\bgm\*.ogg, movie\*.avc...).
 *
 * Language (settings.ini Language=1.., F1 menu): the menus of lang/<code>.txt
 * go in like a first mod: the text table, the names and the buttons, in French
 * the tutorials' blackboard, and the letters the game's font lacks.
 *
 * DIVA_MODS=0 turns mods off. The F1 menu (Mods tab) turns each one on or off by
 * renaming its folder. */
#include "os.h"
#ifdef _WIN32
#include <bcrypt.h>
#else
#include "../ext/ps3recomp/libs/filesystem/edat.h"
#endif
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "lang.h"

extern "C" void (*g_ps3_fs_redirect)(const char* guest, char* host, size_t cap);   /* sys_fs.c */
extern "C" const char* g_ps3_fs_overlay_path;  /* ppu_fs.cpp: a file changed as it is read */
extern "C" uint64_t    g_ps3_fs_overlay_size;
extern "C" size_t    (*g_ps3_fs_overlay_read)(uint64_t off, uint8_t* dst, size_t want, size_t got);
extern "C" char* stbi_zlib_decode_malloc(const char* buffer, int len, int* outlen);    /* stb_image */
extern "C" const unsigned char g_buttons[];           /* lang/buttons.bin, embedded */
extern "C" const unsigned int g_buttons_size;
extern "C" const unsigned char g_font[];              /* lang/font.bin, embedded */
extern "C" const unsigned int g_font_size;
extern "C" const unsigned char g_tutorial[];       /* lang/tutorial.bin, embedded */
extern "C" const unsigned int g_tutorial_size;

namespace {

std::string s_rom;                            /* the game's rom folder */
std::string s_psarc;                          /* the archive the changes go over, empty if none */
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

struct ModFile { std::string rel, host; };

void scan(const std::string& dir, const std::string& rel, std::vector<ModFile>& out)
{
    for (const auto& [n, folder] : os_list(dir)) {
        const std::string r = rel.empty() ? n : rel + "/" + n;
        if (folder) scan(dir + SEP + n, r, out);
        else out.push_back({ r, dir + SEP + n });
    }
}

bool md5(const std::string& s, uint8_t out[16])
{
#ifndef _WIN32
    os_md5(s.data(), s.size(), out);
    return true;
#else
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, nullptr, 0) != 0) return false;
    const bool ok = BCryptHash(alg, nullptr, 0, (PUCHAR)s.data(), (ULONG)s.size(), out, 16) == 0;
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
#endif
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
    /* The bytes of the file named `name` (case does not matter). */
    bool read(const std::string& name, std::vector<uint8_t>& out)
    {
        size_t i = 0;
        while (i < names.size() && lower(names[i]) != lower(name)) i++;
        if (i == names.size()) return false;
        const Ent& e = ents[i + 1];
        out.clear();
        _fseeki64(f, (long long)e.off, SEEK_SET);
        for (uint64_t k = 0; k < nblocks(e.size); k++) {
            const uint32_t z = blocks[e.blk + k] ? blocks[e.blk + k] : bsz;
            const uint64_t want = std::min<uint64_t>(bsz, e.size - k * bsz);
            std::vector<char> c(z);
            if (fread(c.data(), 1, z, f) != z) return false;
            if (z == want) { out.insert(out.end(), c.begin(), c.end()); continue; }
            int len = 0;
            char* d = stbi_zlib_decode_malloc(c.data(), (int)z, &len);
            if (!d) return false;
            out.insert(out.end(), d, d + len); free(d);
        }
        return out.size() == e.size;
    }
};

/* DIVAFILE: "DIVAFILE", two LE sizes, then the file in AES-128-ECB. */
bool aes_ecb_key(std::vector<uint8_t>& b, bool encrypt, const char* key16)
{
#ifndef _WIN32
    if (b.size() % 16) return false;
    edat_aes128_ecb((const uint8_t*)key16, b.data(), b.size(), encrypt);
    return true;
#else
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) == 0
           && BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_ECB, sizeof BCRYPT_CHAIN_MODE_ECB, 0) == 0
           && BCryptGenerateSymmetricKey(alg, &key, nullptr, 0, (PUCHAR)key16, 16, 0) == 0;
    if (ok) {
        std::vector<uint8_t> o(b.size());
        ULONG got = 0;
        ok = (encrypt ? BCryptEncrypt(key, b.data(), (ULONG)b.size(), nullptr, nullptr, 0, o.data(), (ULONG)o.size(), &got, 0)
                      : BCryptDecrypt(key, b.data(), (ULONG)b.size(), nullptr, nullptr, 0, o.data(), (ULONG)o.size(), &got, 0)) == 0;
        if (ok) b.swap(o);
    }
    if (key) BCryptDestroyKey(key);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
#endif
}
bool aes_ecb(std::vector<uint8_t>& b, bool encrypt) { return aes_ecb_key(b, encrypt, "file access deny"); }

uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
void set_le32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
void set_be32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (24 - 8 * i)); }

/* The game's text table (str_array_en.str) with the strings of a translation
 * swapped in. STRA: a 0x40 header (LE data size at 0x14), at 0x40 the count and
 * offset of a table of {offset, id} (BE, offsets from the start), the strings,
 * then the POF0 / EOFC sections. The table keeps its place, so POF0 (where the
 * offsets are) is copied as is; only the strings and the sizes change.
 * Translation: UTF-8 lines "id<TAB>text", \n for a new line, \\ for \, # for
 * a comment; an id it does not list keeps the game's string. */
bool translate_strings(std::vector<uint8_t>& file, const char* txt, size_t len)
{
    std::map<uint32_t, std::string> tr;
    for (size_t a = 0; a < len;) {
        size_t b = a;
        while (b < len && txt[b] != '\n') b++;
        std::string line(txt + a, b - a);
        a = b + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (line.empty() || line[0] < '0' || line[0] > '9' || tab == std::string::npos) continue;
        std::string s;
        for (size_t i = tab + 1; i < line.size(); i++) {
            if (line[i] == '\\' && i + 1 < line.size()) { s += line[i + 1] == 'n' ? '\n' : line[i + 1]; i++; }
            else s += line[i];
        }
        tr[(uint32_t)strtoul(line.c_str(), nullptr, 10)] = s;
    }
    if (file.size() < 32 || memcmp(file.data(), "DIVAFILE", 8)) return false;
    const uint32_t plain = le32(&file[12]);
    std::vector<uint8_t> d(file.begin() + 16, file.end());
    if (!aes_ecb(d, false) || plain > d.size()) return false;
    d.resize(plain);
    if (d.size() < 0x48 || memcmp(d.data(), "STRA", 4)) return false;
    const uint32_t count = (uint32_t)be(&d[0x40], 4), table = (uint32_t)be(&d[0x44], 4);
    const uint32_t pof = 0x40 + le32(&d[0x14]);
    if (table + 8ull * count > pof || pof + 4 > d.size() || memcmp(&d[pof], "POF0", 4)) return false;

    std::vector<uint8_t> o(d.begin(), d.begin() + table + 8 * count);
    while (o.size() % 16) o.push_back(0);
    for (uint32_t i = 0; i < count; i++) {
        uint8_t* ent = &o[table + 8 * i];
        const uint32_t off = (uint32_t)be(ent, 4), id = (uint32_t)be(ent + 4, 4);
        auto t = tr.find(id);
        std::string s;
        if (t != tr.end()) s = t->second;
        else if (off < pof) s = (const char*)&d[off];   /* the game's strings end with a 0 */
        set_be32(ent, (uint32_t)o.size());
        o.insert(o.end(), s.begin(), s.end());
        o.push_back(0);
    }
    while (o.size() % 16) o.push_back(0);
    const uint32_t npof = (uint32_t)o.size();
    o.insert(o.end(), d.begin() + pof, d.end());
    set_le32(&o[0x14], npof - 0x40);
    set_le32(&o[0x04], le32(&o[0x04]) + npof - pof);   /* everything after the 0x20 header up to EOFC */

    while (o.size() % 16) o.push_back(0);
    if (!aes_ecb(o, true)) return false;
    file.assign((const uint8_t*)"DIVAFILE", (const uint8_t*)"DIVAFILE" + 8);
    file.resize(16);
    set_le32(&file[8], (uint32_t)o.size());
    set_le32(&file[12], (uint32_t)o.size());
    file.insert(file.end(), o.begin(), o.end());
    return true;
}

/* The DIVA Room's names and descriptions (diva_room_db.rmrs) with those of the
 * translation: lines "room.<offset of the game's string><TAB>text". RMRS: the
 * same header and POF0 section as STRA; POF0 lists where the pointers are (steps
 * of 4 bytes, the top two bits of each code its length). The new strings go
 * after the old ones and their pointers follow. */
bool translate_room(std::vector<uint8_t>& file, const char* txt, size_t len)
{
    std::map<uint32_t, std::string> tr;
    for (size_t a = 0; a < len;) {
        size_t b = a;
        while (b < len && txt[b] != '\n') b++;
        std::string line(txt + a, b - a);
        a = b + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (line.compare(0, 5, "room.") || tab == std::string::npos) continue;
        std::string& s = tr[(uint32_t)strtoul(line.c_str() + 5, nullptr, 10)];
        for (size_t i = tab + 1; i < line.size(); i++) {
            if (line[i] == '\\' && i + 1 < line.size()) { s += line[i + 1] == 'n' ? '\n' : line[i + 1]; i++; }
            else s += line[i];
        }
    }
    if (tr.empty()) return true;             /* a language without them: the game's file as it is */
    if (file.size() < 32 || memcmp(file.data(), "DIVAFILE", 8)) return false;
    const uint32_t plain = le32(&file[12]);
    std::vector<uint8_t> d(file.begin() + 16, file.end());
    if (!aes_ecb(d, false) || plain > d.size()) return false;
    d.resize(plain);
    if (d.size() < 0x80 || memcmp(d.data(), "RMRS", 4)) return false;
    const uint32_t pof = 0x40 + le32(&d[0x14]);
    if (pof % 16 || pof + 0x24ull > d.size() || memcmp(&d[pof], "POF0", 4)) return false;
    const size_t end = std::min(d.size(), (size_t)pof + 0x20 + le32(&d[pof + 0x20]));

    std::vector<uint8_t> o(d.begin(), d.begin() + pof);
    std::map<uint32_t, uint32_t> moved;
    uint32_t at = 0;
    for (size_t p = pof + 0x24; p < end && d[p] >> 6;) {
        const int n = d[p] >> 6 == 3 ? 4 : d[p] >> 6;
        if (p + n > end) return false;
        at += 4 * (uint32_t)(be(&d[p], n) & ((1ull << (8 * n - 2)) - 1));
        p += n;
        if (at + 4ull > pof) return false;
        const uint32_t to = (uint32_t)be(&d[at], 4);
        auto t = tr.find(to);
        if (t == tr.end()) continue;
        auto m = moved.emplace(to, (uint32_t)o.size());
        if (m.second) {
            o.insert(o.end(), t->second.begin(), t->second.end());
            o.push_back(0);
        }
        set_be32(&o[at], m.first->second);
    }
    while (o.size() % 16) o.push_back(0);
    const uint32_t npof = (uint32_t)o.size();
    o.insert(o.end(), d.begin() + pof, d.end());
    set_le32(&o[0x14], npof - 0x40);
    set_le32(&o[0x04], le32(&o[0x04]) + npof - pof);
    while (o.size() % 16) o.push_back(0);
    if (!aes_ecb(o, true)) return false;
    file.resize(16);
    set_le32(&file[8], (uint32_t)o.size());
    set_le32(&file[12], (uint32_t)o.size());
    file.insert(file.end(), o.begin(), o.end());
    return !moved.empty();
}

/* The Edit mode's names (edit_db.edt): scenes, motions, effects, faces, objects.
 * EDDB: 16 tables (offset from 0x40, count) at 0x40, of records that start with
 * the name. "Fan Dance 2", "Leek (Left Hand)": the lines "edit.<English>" give
 * the name, and "edit.(Left Hand)" what is between brackets. */
bool translate_edit(std::vector<uint8_t>& file, const char* txt, size_t len)
{
    std::map<std::string, std::string> tr;
    for (size_t a = 0; a < len;) {
        size_t b = a;
        while (b < len && txt[b] != '\n') b++;
        std::string line(txt + a, b - a);
        a = b + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (!line.compare(0, 5, "edit.") && tab != std::string::npos) tr[line.substr(5, tab - 5)] = line.substr(tab + 1);
    }
    if (tr.empty()) return true;
    if (file.size() < 32 || memcmp(file.data(), "DIVAFILE", 8)) return false;
    const uint32_t plain = le32(&file[12]);
    std::vector<uint8_t> d(file.begin() + 16, file.end());
    if (!aes_ecb(d, false) || plain > d.size() || plain < 0xC0 || memcmp(d.data(), "EDDB", 4)) return false;
    auto name = [&tr](std::string s) -> std::string {
        auto t = tr.find(s);
        if (t != tr.end()) return t->second;
        std::string more;
        const size_t o = s.rfind(" (");
        if (o != std::string::npos && s.back() == ')') {
            for (size_t a = o + 2; a < s.size();) {
                size_t b = s.find(", ", a);
                if (b == std::string::npos) b = s.size() - 1;
                t = tr.find("(" + s.substr(a, b - a) + ")");
                if (t == tr.end()) return "";
                more += (more.empty() ? " (" : ", ") + t->second;
                a = b + (b + 1 == s.size() ? 1 : 2);
            }
            more += ")";
            s.resize(o);
            while (!s.empty() && s.back() == ' ') s.pop_back();
        }
        const size_t n = s.find_last_not_of("0123456789");   /* a number, or the letter of a series */
        const size_t cut = n != std::string::npos && n + 1 < s.size() ? n : s.size() > 2 && s[s.size() - 2] == ' ' ? s.size() - 2 : s.size();
        t = tr.find(s.substr(0, cut));
        return t == tr.end() ? "" : t->second + s.substr(cut) + more;
    };
    static const struct { uint32_t size, cap; } kRec[16] = { { 80, 48 }, { 80, 48 }, { 216, 48 }, { 216, 48 }, { 216, 48 },
        { 216, 48 }, { 216, 48 }, { 216, 48 }, { 216, 48 }, { 56, 0 }, { 64, 40 }, { 48, 36 }, { 48, 32 }, { 48, 32 }, { 48, 32 }, { 96, 48 } };
    int done = 0;
    for (int t = 0; t < 16; t++) {
        const uint32_t at = 0x40 + le32(&d[0x40 + 8 * t]), count = le32(&d[0x44 + 8 * t]);
        if (at + (uint64_t)count * kRec[t].size > plain) return false;
        for (uint32_t i = 0; i < count; i++) {
            char* rec = (char*)&d[at + i * kRec[t].size];
            const std::string s = name(std::string(rec, strnlen(rec, kRec[t].cap)));
            if (s.empty() || s.size() >= kRec[t].cap) continue;      /* no room: in English */
            memset(rec, 0, kRec[t].cap);
            memcpy(rec, s.data(), s.size());
            done++;
        }
    }
    if (!aes_ecb(d, true)) return false;
    std::copy(d.begin(), d.end(), file.begin() + 16);
    return done > 0;
}

extern "C" char* stbi_zlib_decode_noheader_malloc(const char* buffer, int len, int* outlen);

/* A FARC of the game (AES-ECB with the key "project_diva.bin", then gzip) and
 * its files, unpacked; written back as a plain FArc, which the game reads as
 * well. */
struct FarcFile { std::string name; std::vector<uint8_t> data; };
bool farc_read(const std::vector<uint8_t>& farc, std::vector<FarcFile>& out)
{
    if (farc.size() < 0x40 || memcmp(farc.data(), "FARC", 4)) return false;
    const uint32_t flags = (uint32_t)be(&farc[8], 4);
    const size_t end = 8 + (size_t)be(&farc[4], 4);
    if (end > farc.size()) return false;
    for (size_t p = 0x1C; p < end;) {
        const size_t z = std::find(farc.begin() + p, farc.begin() + end, 0) - farc.begin();
        if (z + 13 > end) return false;
        FarcFile f;
        f.name.assign((const char*)&farc[p], z - p);
        const uint64_t off = be(&farc[z + 1], 4), csz = be(&farc[z + 5], 4), pad = (csz + 15) & ~15ull;
        p = z + 13;
        if (off + pad > farc.size()) return false;
        std::vector<uint8_t> d(farc.begin() + off, farc.begin() + off + pad);
        if ((flags & 4) && !aes_ecb_key(d, false, "project_diva.bin")) return false;
        d.resize(csz);
        if (flags & 2) {   /* gzip: skip its header, then raw deflate */
            if (d.size() < 18 || d[0] != 0x1f || d[1] != 0x8b) return false;
            size_t q = 10;
            const uint8_t fl = d[3];
            if (fl & 4) q += 2 + (d[q] | d[q + 1] << 8);
            if (fl & 8) while (q < d.size() && d[q++]) {}
            if (fl & 16) while (q < d.size() && d[q++]) {}
            if (fl & 2) q += 2;
            if (q >= d.size()) return false;
            int n = 0;
            char* u = stbi_zlib_decode_noheader_malloc((const char*)&d[q], (int)(d.size() - q), &n);
            if (!u) return false;
            f.data.assign(u, u + n); free(u);
        } else f.data.swap(d);
        out.push_back(std::move(f));
    }
    return !out.empty();
}

/* FArc: magic, BE header size (from offset 8), BE alignment, {name, BE offset,
 * BE size} per file, 'x' up to the aligned data. */
std::vector<uint8_t> farc_write(const std::vector<FarcFile>& files)
{
    size_t head = 4;
    for (const FarcFile& f : files) head += f.name.size() + 1 + 8;
    auto align = [](size_t n) { return (n + 0x3F) & ~(size_t)0x3F; };
    std::vector<uint8_t> o = { 'F', 'A', 'r', 'c' };
    put(o, head, 4);
    put(o, 0x40, 4);
    size_t at = align(8 + head);
    for (const FarcFile& f : files) {
        o.insert(o.end(), f.name.begin(), f.name.end());
        o.push_back(0);
        put(o, at, 4);
        put(o, f.data.size(), 4);
        at = align(at + f.data.size());
    }
    for (const FarcFile& f : files) {
        o.resize(align(o.size()), 'x');
        o.insert(o.end(), f.data.begin(), f.data.end());
    }
    return o;
}

/* A name table (gm_module_tbl.farc, gm_customize_item_tbl.farc...) with the names
 * of a translation ("module.N.name<TAB>text" lines) swapped in: the archive
 * holds one .bin, a "key=value" text. */
bool translate_names(std::vector<uint8_t>& farc, const char* txt, size_t len)
{
    std::map<std::string, std::string> tr;   /* "module.N.name", "cstm_item.N.name"... -> text */
    for (size_t a = 0; a < len;) {
        size_t b = a;
        while (b < len && txt[b] != '\n') b++;
        std::string line(txt + a, b - a);
        a = b + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (tab != std::string::npos && tab > 5 && line[0] != '#' && line.compare(tab - 5, 5, ".name") == 0) tr[line.substr(0, tab)] = line.substr(tab + 1);
    }
    if (tr.empty()) return true;             /* a language without names: the game's file as it is */
    std::vector<FarcFile> files;
    if (!farc_read(farc, files) || files.size() != 1) return false;
    const std::string text(files[0].data.begin(), files[0].data.end());
    std::string out;
    int done = 0;
    for (size_t a = 0; a < text.size();) {
        size_t b = text.find('\n', a);
        if (b == std::string::npos) b = text.size(); else b++;
        std::string line = text.substr(a, b - a);
        a = b;
        const size_t eq = line.find('=');
        auto t = eq == std::string::npos ? tr.end() : tr.find(line.substr(0, eq));
        if (t != tr.end()) {
            const size_t e = line.find_first_of("\r\n", eq);
            line = line.substr(0, eq + 1) + t->second + (e == std::string::npos ? "" : line.substr(e));
            done++;
        }
        out += line;
    }
    files[0].data.assign(out.begin(), out.end());
    farc = farc_write(files);
    return done > 0;
}

std::string lang_line(const char* txt, size_t len, const char* key);

/* The names in a DLC's own table (each starts again at 0), by the id the game knows
 * the module or skin by, so whatever language the package is in: "dlc.module.<id>.name". */
bool translate_dlc(std::vector<uint8_t>& farc, const char* txt, size_t len)
{
    std::vector<FarcFile> files;
    if (!farc_read(farc, files) || files.size() != 1) return false;
    std::string text(files[0].data.begin(), files[0].data.end());
    bool done = false;
    for (size_t a = 0; (a = text.find(".name=", a)) != std::string::npos;) {
        a += 6;
        const size_t n = std::min(text.find_first_of("\r\n", a), text.size()) - a;
        const size_t line = text.rfind('\n', a) + 1;              /* "module.0.name=", its id: "module.0.id=" */
        const std::string entry = text.substr(line, a - 6 - line);
        const size_t id = ("\n" + text).find("\n" + entry + ".id=");   /* may be the first line */
        if (id == std::string::npos) continue;
        const size_t v = id + entry.size() + 4;
        const std::string t = lang_line(txt, len, ("dlc." + entry.substr(0, entry.find('.')) + "." + text.substr(v, text.find_first_of("\r\n", v) - v) + ".name").c_str());
        if (t.empty()) continue;
        text.replace(a, n, t);
        done = true;
    }
    if (!done) return false;
    files[0].data.assign(text.begin(), text.end());
    farc = farc_write(files);
    return true;
}

/* ... of every DLC installed, laid over the game's reads. */
void translate_dlcs(const std::string& rom, const std::string& prefix, const DivaLang& lg)
{
    std::vector<ModFile> found;
    scan(rom + SEP ".." SEP ".." SEP ".." SEP "game" SEP "NPUB31488" SEP "USRDIR" SEP "dlc", "", found);
    for (const ModFile& f : found) {
        const std::string name = lower(f.rel.substr(f.rel.rfind('/') + 1));
        if (name.find("_gm_") == std::string::npos || name.size() < 9 || name.compare(name.size() - 9, 9, "_tbl.farc")) continue;
        FILE* in = fopen(f.host.c_str(), "rb");
        if (!in) continue;
        std::vector<uint8_t> d(1 << 16);         /* they are under 1 KB */
        d.resize(fread(d.data(), 1, d.size(), in));
        fclose(in);
        if (!translate_dlc(d, (const char*)lg.game, lg.game_size)) continue;
        const std::string out = prefix + name;
        FILE* o = fopen(out.c_str(), "wb");
        if (!o) continue;
        const bool ok = fwrite(d.data(), 1, d.size(), o) == d.size();
        if (fclose(o) == 0 && ok) s_loose["data/" + name] = out;
    }
}

/* The blackboard's sentences come as letters alone (DXT5 colour words, rows
 * bottom first): their blocks, with 3 px of outline and a soft shadow. Same
 * whole numbers as expand() in tools/make_tutorial.py: the button icons know
 * the picture by its blocks. */
std::vector<uint8_t> expand_board(const uint8_t* words, int bw, int bh)
{
    static const int kLetter[4] = { 255, 0, 170, 85 }, kBlur[11] = { 2, 7, 17, 31, 45, 52, 45, 31, 17, 7, 2 };
    const int w = bw * 4, h = bh * 4;
    typedef std::vector<int> Plane;
    Plane fill(w * h), edge(w * h), soft(w * h), shade(w * h);
    auto at = [&](const Plane& p, int x, int y) { return x < 0 || y < 0 || x >= w || y >= h ? 0 : p[y * w + x]; };
    auto each = [&](Plane& out, auto f) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) out[y * w + x] = f(x, y); };
    each(fill, [&](int x, int y) { return kLetter[words[(y / 4 * bw + x / 4) * 4 + y % 4] >> x % 4 * 2 & 3]; });
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        if (const int v = fill[y * w + x])
            for (int dy = -3; dy <= 3; dy++) for (int dx = -3; dx <= 3; dx++) {
                const int d = dx * dx + dy * dy, X = x + dx, Y = y + dy;
                if (d <= 10 && X >= 0 && Y >= 0 && X < w && Y < h) edge[Y * w + X] = (std::max)(edge[Y * w + X], d < 10 ? v : v * 86 >> 8);
            }
    /* 2 px right and down (down is up here) */
    each(soft, [&](int x, int y) { int s = 0; for (int i = 0; i < 11; i++) s += kBlur[i] * at(edge, x - 7 + i, y); return s >> 8; });
    each(shade, [&](int x, int y) { int s = 0; for (int i = 0; i < 11; i++) s += kBlur[i] * at(soft, x, y - 3 + i); return s >> 8; });
    std::vector<uint8_t> out((size_t)bw * bh * 16);
    for (int b = 0; b < bw * bh; b++) {
        uint64_t bits = 0;
        for (int i = 0; i < 16; i++) {
            const int p = (b / bw * 4 + i / 4) * w + b % bw * 4 + i % 4;
            const uint64_t a = ((255 - (std::max)(edge[p], shade[p] * 115 >> 8)) * 7 + 127) / 255;   /* 0 = opaque ... 7 = clear */
            bits |= (a == 0 ? 0 : a == 7 ? 1 : a + 1) << 3 * i;
        }
        uint8_t* o = &out[(size_t)b * 16];
        o[0] = 255; o[1] = 0;                                        /* alpha ends */
        for (int i = 0; i < 6; i++) o[2 + i] = (uint8_t)(bits >> 8 * i);
        o[8] = o[9] = 0xFF; o[10] = 0x80; o[11] = 0x01;              /* white, the outline's green */
        memcpy(o + 12, words + (size_t)b * 4, 4);
    }
    return out;
}

/* The one of the .bin files used last, unpacked: buttons.bin is 62 MB and serves some thirty files in a row. */
const unsigned char* s_unpacked_of;
std::vector<uint8_t> s_unpacked;
bool unpack(const unsigned char* bin, unsigned size)
{
    if (s_unpacked_of == bin) return true;
    s_unpacked_of = nullptr;
    int n = 0;
    char* u = stbi_zlib_decode_malloc((const char*)bin + 8, (int)size - 8, &n);
    if (!u) return false;
    s_unpacked.assign(u, u + n); free(u);
    if (s_unpacked.size() != be(&bin[4], 4)) return false;
    s_unpacked_of = bin;
    return true;
}

/* Pictures of words: the tutorials' blackboard (lang/tutorial.bin, see
 * tools/make_tutorial.py: letters only), the buttons and screen titles
 * (lang/buttons.bin, see tools/make_buttons.py). Names start with the language:
 * "fr:...". Write ours over them in the textures of the .spr. */
bool translate_pictures(std::vector<uint8_t>& farc, const unsigned char* bin, unsigned size, const std::string& prefix, bool letters = false)
{
    std::vector<FarcFile> files;
    if (size < 8 || memcmp(bin, "TBFR", 4) || !farc_read(farc, files) || !unpack(bin, size)) return false;
    const std::vector<uint8_t>& b = s_unpacked;
    int done = 0;
    for (size_t p = 0; p + 52 <= b.size();) {
        const std::string name((const char*)&b[p], strnlen((const char*)&b[p], 32));
        const uint64_t tex = be(&b[p + 32], 4), bx = be(&b[p + 36], 4), by = be(&b[p + 40], 4), bw = be(&b[p + 44], 4), bh = be(&b[p + 48], 4);
        const size_t src = p + 52;
        p = src + bw * bh * (letters ? 4 : 16);
        if (p > b.size()) return false;
        auto f = std::find_if(files.begin(), files.end(), [&](const FarcFile& x) { return prefix + x.name == name; });
        if (f == files.end()) continue;          /* another archive or language */
        /* TXP set: count at 4, a table of texture offsets at 12; texture: its
         * level 0's offset at 12; level: w, h, format (9 = DXT5) at 4, data at 24.
         * Format 2 = RGBA: 4 texels of one row are 16 bytes too, a block one row high.
         * Format 11 = two-channel blocks: brightness + alpha, then the colours in
         * level 1, whose offset follows; ours say which level above bit 16. */
        std::vector<uint8_t>& d = f->data;
        static const uint8_t kSet[4] = { 3, 'P', 'X', 'T' };
        const uint64_t set = std::search(d.begin(), d.end(), kSet, kSet + 4) - d.begin();
        auto u32 = [&](uint64_t at) { return at + 4 <= d.size() ? be(&d[at], 4) : ~0ull; };
        if (u32(set + 4) == ~0ull || (tex & 0xFFFF) >= u32(set + 4)) return false;
        const uint64_t t = set + u32(set + 12 + 4 * (tex & 0xFFFF)), m = t + u32(t + 12 + 4 * (tex >> 16));
        const uint64_t fmt = u32(m + 12), w = u32(m + 4) / 4, h = u32(m + 8) / (fmt == 2 ? 1 : 4);
        if ((fmt != 9 && fmt != 2 && fmt != 11) || (tex >> 16 && fmt != 11) || tex >> 17 || bx + bw > w || by + bh > h || m + 24 + w * h * 16 > d.size()) return false;
        const std::vector<uint8_t> board = letters ? expand_board(&b[src], (int)bw, (int)bh) : std::vector<uint8_t>();
        for (uint64_t y = 0; y < bh; y++)
            memcpy(&d[m + 24 + ((by + y) * w + bx) * 16], (letters ? board.data() : &b[src]) + y * bw * 16, bw * 16);
        done++;
    }
    farc = farc_write(files);
    return done > 0;
}

const char* s_lang_code = "";     /* the language being built */
bool translate_board(std::vector<uint8_t>& farc, const char*, size_t)
{
    return translate_pictures(farc, g_tutorial, g_tutorial_size, std::string(s_lang_code) + ":", true);
}

bool translate_buttons(std::vector<uint8_t>& farc, const char*, size_t)
{
    return translate_pictures(farc, g_buttons, g_buttons_size, std::string(s_lang_code) + ":");
}

/* The value of "key<TAB>value" in a lang/<code>.txt, empty if there is none. */
std::string lang_line(const char* txt, size_t len, const char* key)
{
    const std::string all(txt, len), k = std::string("\n") + key + "\t";
    const size_t at = all.find(k);
    if (at == std::string::npos) return "";
    const size_t a = at + k.size();
    return all.substr(a, all.find_first_of("\r\n", a) - a);
}

/* Letters the game's 24 px font lacks (lang/font.bin, see tools/make_font.py):
 * drawn over its last rows, rare Chinese characters no menu uses. */
constexpr uint32_t kFontCols = 157, kFontRows = 78;
bool translate_font(std::vector<uint8_t>& farc, const char*, size_t)
{
    return translate_pictures(farc, g_font, g_font_size, std::string(s_lang_code) + ":");
}

/* ... and the font's table told that those places are ours. FONM: font 0's
 * header at 0x80, its glyph count at +20 and their offset at +24; a glyph:
 * BE u16 character, u8 narrow, 0, column, row, left, width. */
bool translate_letters(std::vector<uint8_t>& farc, const char* txt, size_t len)
{
    std::vector<uint32_t> letters;
    const std::string s = lang_line(txt, len, "letters");
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = (uint8_t)s[i];
        const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : 3;
        if (i + n > s.size()) return false;
        letters.push_back(n == 1 ? c : n == 2 ? (c & 31u) << 6 | (s[i + 1] & 63u)
                                              : (c & 15u) << 12 | (s[i + 1] & 63u) << 6 | (s[i + 2] & 63u));
        i += n;
    }
    std::vector<FarcFile> files;
    if (!farc_read(farc, files) || files.size() != 1) return false;
    std::vector<uint8_t>& d = files[0].data;
    if (d.size() < 0xA0 || memcmp(d.data(), "FONM", 4)) return false;
    const uint64_t count = be(&d[0x94], 4), at = be(&d[0x98], 4);
    if (at + 8 * count > d.size()) return false;
    /* the rows taken: an even number, so that they are whole 4x4 blocks */
    const uint32_t rows = ((uint32_t)letters.size() + 2 * kFontCols - 1) / (2 * kFontCols) * 2;
    size_t done = 0;
    std::map<uint32_t, uint32_t> gone;      /* letter -> the one whose place it took */
    auto taken = [&](const uint8_t* g) { return g[5] + rows >= kFontRows && (g[5] + rows - kFontRows) * kFontCols + g[4] < letters.size(); };
    for (uint64_t i = 0; i < count; i++) {
        uint8_t* g = &d[at + 8 * i];
        const uint32_t k = (g[5] + rows - kFontRows) * kFontCols + g[4];
        if (!taken(g)) continue;
        const bool narrow = letters[k] < 0x1100 || (letters[k] >= 0x1E00 && letters[k] < 0x2000) || (letters[k] >= 0x3400 && letters[k] < 0x4DC0);
        gone[letters[k]] = g[0] << 8 | g[1];
        g[0] = (uint8_t)(letters[k] >> 8); g[1] = (uint8_t)letters[k];
        g[2] = narrow; g[6] = narrow ? 1 : 2; g[7] = narrow ? 11 : 20;
        done++;
    }
    for (uint64_t i = 0; i < count; i++) {   /* a letter the game had (Greek) must not be there twice */
        uint8_t* g = &d[at + 8 * i];
        const auto it = gone.find(g[0] << 8 | g[1]);
        if (it == gone.end() || taken(g)) continue;
        g[0] = (uint8_t)(it->second >> 8); g[1] = (uint8_t)it->second;
    }
    farc = farc_write(files);
    return done == letters.size();
}

/* The archive as the game sees it: the original file, read where it is, with the
 * table of contents replaced and new data after its end. Nothing is written. */
struct Segment { uint64_t off, len; std::vector<uint8_t> mem; FILE* f; uint64_t at; };   /* mem, or f from `at` */
std::vector<Segment> s_segs;                  /* sorted; what is not in one is the original */
uint64_t s_size;                              /* the whole, as the game sees it */
std::mutex s_seg_lock;                        /* the segments' FILE positions */

size_t overlay_read(uint64_t off, uint8_t* dst, size_t want, size_t got)
{
    const uint64_t end = std::min(off + want, s_size);
    if (off >= end) return 0;
    if (got > end - off) got = (size_t)(end - off);
    auto it = std::upper_bound(s_segs.begin(), s_segs.end(), off, [](uint64_t o, const Segment& g) { return o < g.off + g.len; });
    for (; it != s_segs.end() && it->off < end; ++it) {
        const uint64_t a = std::max(off, it->off), b = std::min(end, it->off + it->len);
        if (it->mem.empty()) {
            std::lock_guard<std::mutex> hold(s_seg_lock);
            if (_fseeki64(it->f, (long long)(it->at + a - it->off), SEEK_SET) ||
                fread(dst + (a - off), 1, (size_t)(b - a), it->f) != b - a) return (size_t)std::min<uint64_t>(got, a - off);
        } else memcpy(dst + (a - off), it->mem.data() + (a - it->off), (size_t)(b - a));
        if (a <= off + got && b > off + got) got = (size_t)(b - off);
    }
    return got;
}

/* Swap or add the given entries. The table keeps its place: what it grows over
 * (the list of names, then a few files) moves after the end. */
bool overlay(Psarc& src, const std::vector<std::pair<std::string, std::string>>& files)
{
    auto upper = [](std::string u) { for (char& c : u) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A'); return u; };
    std::map<std::string, size_t> index;   /* upper-case name -> entry */
    for (size_t i = 0; i < src.names.size(); i++) index[upper(src.names[i])] = i + 1;
    std::vector<std::string> names = src.names;
    std::map<size_t, std::string> repl;    /* entry -> mod file */
    for (const auto& fl : files) {
        const std::string u = upper(fl.first);
        auto it = index.find(u);
        if (it != index.end()) repl[it->second] = fl.second;
        else { names.push_back(fl.first); index[u] = names.size(); repl[names.size()] = fl.second; }
    }
    std::string list;
    for (size_t i = 0; i < names.size(); i++) { if (i) list += '\n'; list += names[i]; }

    if (_fseeki64(src.f, 0, SEEK_END)) return false;
    uint64_t tail = (uint64_t)_ftelli64(src.f);
    const size_t n = names.size() + 1;
    const uint64_t bsz = src.bsz;
    std::vector<uint32_t> blocks, first(n);
    std::vector<uint64_t> size(n), at(n);
    std::vector<Segment> segs;
    for (size_t i = 0; i < n; i++) {
        first[i] = (uint32_t)blocks.size();
        auto r = repl.find(i);
        if (i && r == repl.end()) {        /* unchanged: its bytes stay compressed as they are */
            const Psarc::Ent& e = src.ents[i];
            size[i] = e.size; at[i] = e.off;
            for (uint64_t k = 0; k < src.nblocks(e.size); k++) blocks.push_back(src.blocks[e.blk + k]);
            continue;
        }
        Segment g = { tail, 0, {}, nullptr, 0 };   /* stored as is, not compressed */
        if (!i) { g.mem.assign(list.begin(), list.end()); g.len = list.size(); }
        else {
            g.f = fopen(r->second.c_str(), "rb");
            if (!g.f || _fseeki64(g.f, 0, SEEK_END)) return false;
            g.len = (uint64_t)_ftelli64(g.f);
        }
        size[i] = g.len; at[i] = tail; tail += g.len;
        for (uint64_t k = 0; k * bsz < size[i]; k++) blocks.push_back(size[i] - k * bsz >= bsz ? 0 : (uint32_t)(size[i] - k * bsz));
        if (g.len) segs.push_back(std::move(g));
    }
    const uint64_t toclen = 32 + n * 30 + blocks.size() * 2;
    for (size_t i = 1; i < src.ents.size(); i++) {
        const uint64_t len = src.stored(src.ents[i]);
        if (repl.count(i) || !len || at[i] >= toclen) continue;
        segs.push_back({ tail, len, {}, src.f, at[i] });
        at[i] = tail; tail += len;
    }
    std::vector<uint8_t> head;
    head.insert(head.end(), { 'P', 'S', 'A', 'R' }); put(head, 0x00010004, 4);
    head.insert(head.end(), { 'z', 'l', 'i', 'b' }); put(head, toclen, 4); put(head, 30, 4);
    put(head, n, 4); put(head, bsz, 4); put(head, src.flags, 4);
    for (size_t i = 0; i < n; i++) {
        uint8_t m[16] = {};
        if (i && i < src.ents.size()) memcpy(m, src.ents[i].md5, 16);
        else if (i && !md5(upper(names[i - 1]), m)) return false;
        head.insert(head.end(), m, m + 16);
        put(head, first[i], 4); put(head, size[i], 5); put(head, at[i], 5);
    }
    for (uint32_t b : blocks) put(head, b, 2);
    segs.insert(segs.begin(), Segment{ 0, toclen, std::move(head), nullptr, 0 });
    s_segs = std::move(segs);
    s_size = tail;
    return true;
}

void redirect(const char* guest, char* host, size_t cap)
{
    const char* r = strstr(guest, "/rom/");
    if (!r) {                              /* the copy the game installs in dev_hdd0 */
        /* Only an install copy that already exists; the runtime refuses to
         * open the overlaid archive for writing. */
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

/* unlock_list.ull, decrypted (unlock_all.cpp). */
bool diva_read_ull(std::vector<uint8_t>& out)
{
    Psarc p;
    std::vector<uint8_t> f;
    bool ok = p.open(s_rom + SEP "data.psarc") && p.read("unlock_list.ull", f) && f.size() > 16 && !memcmp(f.data(), "DIVAFILE", 8);
    if (p.f) fclose(p.f);
    if (!ok) return false;
    out.assign(f.begin() + 16, f.end());
    return aes_ecb(out, false);
}

/* Called once before the game runs (main.cpp), with the folder that holds
 * settings.ini and the game's rom folder. */
extern "C" void diva_mods_init(const char* root, const char* rom)
{
    s_rom = rom;
    const char* e = getenv("DIVA_MODS");
    if (e && !strcmp(e, "0")) return;
    const std::string dir = std::string(root) + SEP "mods";
    std::vector<std::string> mods;
    for (const auto& [n, folder] : os_list(dir))
        if (folder && n[0] != '.' && n[0] != '_') mods.push_back(n);
    std::sort(mods.begin(), mods.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });

    std::map<std::string, ModFile> chosen;   /* lower rel -> file, later mods win */
    /* Language (F1 menu, settings.ini): the menus' text, built into the cache
     * from the game's own table, before the mods so that a mod still wins. */
    const int lang = (int)GetPrivateProfileIntW(L"Options", L"Language", 0, std::filesystem::path(std::string(root) + SEP "settings.ini").wstring().c_str());
    if (lang >= 1 && lang <= (int)g_lang_count) {
        const DivaLang& lg = g_langs[lang - 1];
        /* Each file of the game the translation changes, and how. */
        struct LangFile { const char* entry; bool (*make)(std::vector<uint8_t>&, const char*, size_t); };
        std::vector<LangFile> kFiles = {
            { "str_array_en.str", translate_strings },   /* menus */
            { "diva_room_db.rmrs", translate_room },     /* DIVA Room: objects, themes, events */
            { "edit_db.edt", translate_edit },           /* Edit mode: scenes, motions, effects, objects */
            { "gm_module_tbl.farc", translate_names },   /* module names */
            { "gm_customize_item_tbl.farc", translate_names },
            { "gm_customize_skin_tbl.farc", translate_names },
            { "spr_adv_cmn.farc", translate_buttons },   /* title screen */
            { "spr_adv_demo.farc", translate_buttons },  /* ... during the demo */
            { "spr_gam_win.farc", translate_buttons },   /* Yes / No */
            { "spr_shop_cmn.farc", translate_buttons },
            { "spr_sel_shopsw.farc", translate_buttons },
            { "spr_cmn_listthmb00.farc", translate_buttons },
            { "spr_sel_home.farc", translate_buttons },
            { "spr_rslt_menu.farc", translate_buttons },
            { "spr_sel_pv.farc", translate_buttons },
            { "spr_pv_info.farc", translate_buttons },   /* Unlockables */
            { "spr_sel_pvsw.farc", translate_buttons },  /* Play menu */
            { "spr_sel_start.farc", translate_buttons },
            { "spr_cmn_info.farc", translate_buttons },  /* screen titles */
            { "spr_room_list.farc", translate_buttons }, /* DIVA Room */
            { "spr_sel_record.farc", translate_buttons },
            { "spr_edit_cmn.farc", translate_buttons },  /* Edit mode */
            { "spr_edit_menu.farc", translate_buttons },
            { "spr_gam_gadget02vr.farc", translate_buttons }, /* Live Studio */
            { "spr_gam_gadget01.farc", translate_buttons },   /* DIVA Room: alarm clock, kitchen timer */
            { "spr_gam_gadget02.farc", translate_buttons },   /* ... jukebox */
            { "spr_gam_gadget02edit.farc", translate_buttons }, /* the songs of an Edit */
            { "spr_vr_win.farc", translate_buttons },         /* Photo Studio */
            { "spr_gam_mini01.farc", translate_buttons },     /* the two mini-games of the DIVA Room */
            { "spr_gam_mini01rule.farc", translate_buttons },
            { "spr_gam_mini02.farc", translate_buttons },
            { "spr_gam_mini02rule.farc", translate_buttons },
            { "spr_gam_pv700.farc", translate_board },      /* tutorial blackboard */
            { "spr_gam_pv741.farc", translate_board },      /* ... and the EXTREME one */
        };
        if (!lang_line((const char*)lg.game, lg.game_size, "letters").empty()) {
            kFiles.push_back({ "spr_fnt_24.farc", translate_font });
            kFiles.push_back({ "fontmap_fnm.farc", translate_letters });
        }
        const size_t nfiles = kFiles.size();
        s_lang_code = lg.code;
        const std::string cache = dir + SEP ".cache", sigf = cache + SEP "lang_" + lg.code + ".sig";
        auto out_of = [&](const LangFile& lf) { return cache + SEP + lg.code + "_" + lf.entry; };
        uint32_t hash = 2166136261u;   /* FNV-1a of the translation: rebuilt when it changes */
        for (unsigned i = 0; i < lg.game_size; i++) hash = (hash ^ lg.game[i]) * 16777619u;
        for (unsigned i = 0; i < g_buttons_size; i++) hash = (hash ^ g_buttons[i]) * 16777619u;
        for (unsigned i = 0; i < g_font_size; i++) hash = (hash ^ g_font[i]) * 16777619u;
        for (unsigned i = 0; i < g_tutorial_size; i++) hash = (hash ^ g_tutorial[i]) * 16777619u;
        char key[64];
        snprintf(key, sizeof key, "%08x|%u|%llu", hash, lg.game_size, (unsigned long long)os_size(std::string(rom) + SEP "data.psarc"));
        std::string old;
        if (FILE* f = fopen(sigf.c_str(), "rb")) { char b[64] = {}; old.assign(b, fread(b, 1, sizeof b - 1, f)); fclose(f); }
        bool fresh = old == key;
        for (size_t i = 0; i < nfiles; i++) fresh = fresh && is_file(out_of(kFiles[i]));
        std::vector<char> built(nfiles, fresh);
        if (!fresh) {
            Psarc p;
            CreateDirectoryA(dir.c_str(), nullptr);
            CreateDirectoryA(cache.c_str(), nullptr);
            remove(sigf.c_str());
            const bool open = p.open(std::string(rom) + SEP "data.psarc");
            bool all = open;
            for (size_t i = 0; open && i < nfiles; i++) {
                const LangFile& lf = kFiles[i];
                const std::string out = out_of(lf);
                std::vector<uint8_t> file;
                remove(out.c_str());
                if (p.read(lf.entry, file) && lf.make(file, (const char*)lg.game, lg.game_size))
                    if (FILE* f = fopen(out.c_str(), "wb")) {
                        built[i] = fwrite(file.data(), 1, file.size(), f) == file.size();
                        built[i] = (fclose(f) == 0) && built[i];
                    }
                printf("[lang] %s %s: %s\n", lg.code, lf.entry, built[i] ? "built" : "could not be built, English kept");
                all = all && built[i];
            }
            if (p.f) fclose(p.f);
            s_unpacked_of = nullptr; s_unpacked = {};
            if (all) if (FILE* f = fopen(sigf.c_str(), "wb")) { fputs(key, f); fclose(f); }
        }
        for (size_t i = 0; i < nfiles; i++)
            if (built[i]) chosen[kFiles[i].entry] = { kFiles[i].entry, out_of(kFiles[i]) };
        translate_dlcs(rom, cache + SEP + lg.code + "_", lg);
    }
#ifdef _WIN32
    for (const char* old : { "\\data.psarc", "\\data.sig" }) {   /* the 2.9 GB copy earlier versions made */
        const std::string f = dir + "\\.cache" + old;
        SetFileAttributesA(f.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileA(f.c_str());
    }
#endif
    if (mods.empty() && chosen.empty()) return;

    std::vector<std::string> rom_dirs;
    for (const auto& [n, folder] : os_list(rom)) if (folder) rom_dirs.push_back(lower(n) + "/");
    for (const std::string& m : mods) {
        std::vector<ModFile> files;
        scan(dir + SEP + m, "", files);
        for (ModFile& f : files) {
            const size_t r = lower("/" + f.rel).rfind("/rom/");   /* a mod that holds the rom folder itself */
            if (r != std::string::npos) f.rel.erase(0, r + 4);
        }
        /* All of it in one more folder (an archive unpacked into a folder of its own name): what that one holds.
         * Several folders the game does not have are left alone: they may be variants to choose from. */
        for (size_t n; !files.empty() && (n = files[0].rel.find('/') + 1) != 0; ) {
            const std::string one = lower(files[0].rel.substr(0, n));
            if (std::count(rom_dirs.begin(), rom_dirs.end(), one) ||
                !std::all_of(files.begin(), files.end(), [&](const ModFile& f) { return lower(f.rel.substr(0, n)) == one; })) break;
            for (ModFile& f : files) f.rel.erase(0, n);
        }
        for (ModFile& f : files) {
            FILE* in = fopen(f.host.c_str(), "rb");     /* one bad file must not cost the others */
            if (!in) { printf("[mods] cannot read %s: skipped\n", f.host.c_str()); continue; }
            fclose(in);
            chosen[lower(f.rel)] = f;
        }
        printf("[mods] %s: %zu file(s)\n", m.c_str(), files.size());
    }
    std::vector<std::pair<std::string, std::string>> entries;
    for (auto& [key, f] : chosen) {
        const bool top = f.rel.find('/') == std::string::npos;
        std::string loose = std::string(rom) + SEP + f.rel;
        for (char& c : loose) if (c == '/') c = *SEP;
        if (top && !is_file(loose)) {
            entries.push_back({ f.rel, f.host });
        } else {
            s_loose[key] = f.host;
        }
    }
    printf("[mods] %zu loose file(s), %zu data.psarc entr%s\n", s_loose.size(), entries.size(), entries.size() == 1 ? "y" : "ies");

    if (!entries.empty()) {
        const std::string src = std::string(rom) + SEP "data.psarc";
        static Psarc p;                      /* its file stays open: moved entries are read from it */
        if (!p.open(src)) printf("[mods] cannot read %s: data.psarc entries skipped\n", src.c_str());
        else if (!overlay(p, entries)) printf("[mods] a mod file cannot be read: data.psarc entries skipped\n");
        else {
            s_psarc = src;
            g_ps3_fs_overlay_size = s_size;
            g_ps3_fs_overlay_read = overlay_read;
            g_ps3_fs_overlay_path = s_psarc.c_str();
            printf("[mods] data.psarc: %zu change(s) laid over the original\n", entries.size());
        }
    }
    if (!s_psarc.empty() || !s_loose.empty()) g_ps3_fs_redirect = redirect;
}
