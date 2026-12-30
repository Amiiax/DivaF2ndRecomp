/* See os.h. */
#include "os.h"

static std::string up(std::string p)
{
    const size_t s = p.find_last_of(SEP);
    return s == std::string::npos ? "." : p.substr(0, s);
}

std::string os_home()
{
    const char* e = getenv("DIVA_SETTINGS");
    return e && *e ? up(e) : up(up(os_exe_dir()));
}

#ifdef _WIN32
std::string os_exe_dir()
{
    char d[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, d, MAX_PATH);
    return n && n < MAX_PATH ? up(d) : ".";
}

std::vector<std::pair<std::string, bool>> os_list(const std::string& dir)
{
    std::vector<std::pair<std::string, bool>> v;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return v;
    do {
        if (strcmp(fd.cFileName, ".") && strcmp(fd.cFileName, ".."))
            v.push_back({ fd.cFileName, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 });
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return v;
}

uint64_t os_size(const std::string& file)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    return GetFileAttributesExA(file.c_str(), GetFileExInfoStandard, &a) ? (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow : 0;
}

std::wstring os_wide(const char* s)
{
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), (int)w.size());
    while (!w.empty() && !w.back()) w.pop_back();
    return w;
}

std::string os_utf8(const wchar_t* w)
{
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), (int)s.size(), nullptr, nullptr);
    while (!s.empty() && !s.back()) s.pop_back();
    return s;
}

bool os_move(const std::filesystem::path& from, const std::filesystem::path& to, bool replace, std::error_code* why)
{
    /* What was just written may be held for a moment by an antivirus or the search index: half a second for it. */
    DWORD e = 0;
    for (int i = 0; i < 11; i++) {
        if (i) Sleep(50);
        e = MoveFileExW(from.c_str(), to.c_str(), replace ? MOVEFILE_REPLACE_EXISTING : 0) ? 0 : GetLastError();
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION && e != ERROR_LOCK_VIOLATION) break;
    }
    if (why) *why = std::error_code((int)e, std::system_category());
    return !e;
}

FILE* os_fopen(const std::filesystem::path& p, const char* mode)
{
    return _wfopen(p.c_str(), std::wstring(mode, mode + strlen(mode)).c_str());
}
#endif
