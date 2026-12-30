/* What os.h promises, off Windows. */
#include "os.h"

namespace fs = std::filesystem;

std::string os_exe_dir()
{
#ifdef __ANDROID__
    /* The app's folder that a PC and the phone's file managers can fill (GameActivity.java), laid out like the PC version's. */
    const char* d = getenv("DIVA_HOME");
    return std::string(d ? d : ".") + "/port/build";
#else
    std::error_code ec;
    const fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? "." : p.parent_path().string();
#endif
}

std::vector<std::pair<std::string, bool>> os_list(const std::string& dir)
{
    std::vector<std::pair<std::string, bool>> v;
    std::error_code ec, e2;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        v.push_back({ it->path().filename().string(), it->is_directory(e2) });
    return v;
}

uint64_t os_size(const std::string& file)
{
    std::error_code ec;
    const auto n = fs::file_size(file, ec);
    return ec ? 0 : (uint64_t)n;
}

/* wchar_t holds a whole character here. A broken sequence gives U+FFFD, as on Windows. */
std::wstring os_wide(const char* s)
{
    std::wstring w;
    for (const uint8_t* p = (const uint8_t*)s; *p;) {
        uint32_t c = *p++;
        const int n = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (n < 0) { w += (wchar_t)0xFFFD; continue; }
        if (n) c &= 0x3F >> n;
        int i = 0;
        for (; i < n && (*p & 0xC0) == 0x80; i++) c = c << 6 | (*p++ & 0x3F);
        const bool bad = i < n || (n == 2 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) || (n == 3 && (c < 0x10000 || c > 0x10FFFF));
        w += (wchar_t)(bad ? 0xFFFD : c);
    }
    return w;
}

/* The game's own text is UTF-16: pairs of surrogates are put together. */
std::string os_utf8(const wchar_t* w)
{
    std::string s;
    for (; *w; w++) {
        uint32_t c = (uint32_t)*w;
        if (c >= 0xD800 && c < 0xDC00 && (uint32_t)w[1] >= 0xDC00 && (uint32_t)w[1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + ((uint32_t)*++w - 0xDC00);
        else if ((c >= 0xD800 && c < 0xE000) || c > 0x10FFFF) c = 0xFFFD;
        if (c < 0x80) s += (char)c;
        else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
        else { s += (char)(0xF0 | c >> 18); s += (char)(0x80 | (c >> 12 & 63)); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
    }
    return s;
}

bool os_move(const fs::path& from, const fs::path& to, bool replace, std::error_code* why)
{
    std::error_code ec;
    if (!replace && fs::exists(to, ec)) { if (why) *why = std::make_error_code(std::errc::file_exists); return false; }   /* shortcut: not atomic, fine while only this process writes there */
    fs::rename(from, to, ec);
    if (why) *why = ec;
    return !ec;
}

FILE* os_fopen(const fs::path& p, const char* mode) { return fopen(p.string().c_str(), mode); }

/* RFC 1321: the names in the game's archive are found by their MD5. */
void os_md5(const void* data, size_t size, uint8_t out[16])
{
    static const uint8_t S[16] = { 7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21 };
    static const uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
    std::vector<uint8_t> m((const uint8_t*)data, (const uint8_t*)data + size);
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 0; i < 8; i++) m.push_back((uint8_t)((uint64_t)size * 8 >> (8 * i)));
    uint32_t h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
    for (size_t at = 0; at < m.size(); at += 64) {
        uint32_t w[16], a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 16; i++) { const uint8_t* p = &m[at + 4 * i]; w[i] = p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
        for (int i = 0; i < 64; i++) {
            const uint32_t f = i < 16 ? (b & c) | (~b & d) : i < 32 ? (d & b) | (~d & c) : i < 48 ? b ^ c ^ d : c ^ (b | ~d);
            const int g = i < 16 ? i : i < 32 ? (5 * i + 1) % 16 : i < 48 ? (3 * i + 5) % 16 : 7 * i % 16;
            const uint32_t x = a + f + K[i] + w[g]; const int s = S[i / 16 * 4 + i % 4];
            a = d; d = c; c = b; b += x << s | x >> (32 - s);
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    }
    for (int i = 0; i < 16; i++) out[i] = (uint8_t)(h[i / 4] >> (8 * (i % 4)));
}

static std::vector<std::string> ini_lines(const wchar_t* ini)
{
    std::vector<std::string> v;
    if (FILE* f = os_fopen(os_utf8(ini), "rb")) {
        std::string all; char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) all.append(b, n);
        fclose(f);
        if (!all.compare(0, 3, "\xEF\xBB\xBF")) all.erase(0, 3);
        for (size_t a = 0; a < all.size();) {
            size_t e = all.find('\n', a);
            if (e == std::string::npos) e = all.size();
            v.push_back(all.substr(a, e - a - (e > a && all[e - 1] == '\r')));
            a = e + 1;
        }
    }
    return v;
}
static std::string trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
/* The line of a key, or -1; end = where the section stops, -1 without one. */
static int ini_find(const std::vector<std::string>& v, const std::string& section, const std::string& key, int* end)
{
    bool in = false; *end = -1;
    for (int i = 0; i < (int)v.size(); i++) {
        const std::string l = trim(v[i]);
        if (!l.empty() && l[0] == '[') { in = !strcasecmp(l.c_str(), ("[" + section + "]").c_str()); if (in) *end = i + 1; continue; }
        if (!in) continue;
        if (!l.empty()) *end = i + 1;
        const size_t eq = l.find('=');
        if (eq != std::string::npos && !strcasecmp(trim(l.substr(0, eq)).c_str(), key.c_str())) return i;
    }
    return -1;
}

extern "C" DWORD GetPrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* def, wchar_t* out, DWORD cap, const wchar_t* ini)
{
    int end;
    const auto v = ini_lines(ini);
    const int i = ini_find(v, os_utf8(section), os_utf8(key), &end);
    const std::wstring s = i < 0 ? std::wstring(def ? def : L"") : os_wide(trim(v[i].substr(v[i].find('=') + 1)).c_str());
    if (!cap) return 0;
    const size_t n = s.size() < cap ? s.size() : cap - 1;
    wmemcpy(out, s.data(), n); out[n] = 0;
    return (DWORD)n;
}
extern "C" UINT GetPrivateProfileIntW(const wchar_t* section, const wchar_t* key, int def, const wchar_t* ini)
{
    wchar_t s[32], *e;
    GetPrivateProfileStringW(section, key, L"", s, 32, ini);
    const long n = wcstol(s, &e, 10);
    return (UINT)(!s[0] ? def : e == s ? 0 : n);
}
extern "C" BOOL WritePrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* value, const wchar_t* ini)
{
    auto v = ini_lines(ini);
    int end;
    const std::string line = os_utf8(key) + "=" + os_utf8(value);
    const int i = ini_find(v, os_utf8(section), os_utf8(key), &end);
    if (i >= 0) { if (v[i] == line) return TRUE; v[i] = line; }
    else if (end >= 0) v.insert(v.begin() + end, line);
    else { v.push_back("[" + os_utf8(section) + "]"); v.push_back(line); }
    const std::string to = os_utf8(ini), part = to + ".part";
    FILE* f = fopen(part.c_str(), "wb");              /* whole, then in place: a full disk must not empty the settings */
    if (!f) return FALSE;
    bool ok = true;
    for (const auto& l : v) ok = fprintf(f, "%s\n", l.c_str()) > 0 && ok;
    ok = fclose(f) == 0 && ok;
    return ok && os_move(part, to, true);
}

#ifndef _WIN32
extern "C" void GetLocalTime(SYSTEMTIME* t)
{
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    struct tm m;
    localtime_r(&now.tv_sec, &m);
    *t = { (WORD)(m.tm_year + 1900), (WORD)(m.tm_mon + 1), (WORD)m.tm_mday, (WORD)m.tm_hour, (WORD)m.tm_min, (WORD)m.tm_sec, (WORD)(now.tv_nsec / 1000000) };
}
extern "C" int _putenv_s(const char* name, const char* value) { return setenv(name, value, 1); }
#endif
