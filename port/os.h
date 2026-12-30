/* The system calls the port's files share. On Windows this is <windows.h>;
 * elsewhere, the toolkit's win32_compat.h plus the few calls it does not have
 * (os_posix.cpp). Paths are joined with SEP. */
#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define SEP "\\"
#else
#include "win32_compat.h"
#include <strings.h>
#define SEP "/"
#define _wcsicmp  wcscasecmp
#define _fseeki64 fseeko
#define _ftelli64 ftello
#ifndef _stricmp
#define _stricmp  strcasecmp
#endif
#define _strnicmp strncasecmp
typedef struct SYSTEMTIME { WORD wYear, wMonth, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
#ifdef __cplusplus
extern "C" {
#endif
void  GetLocalTime(SYSTEMTIME* t);
/* settings.ini ("[section]" then "key=value" lines) */
UINT  GetPrivateProfileIntW(const wchar_t* section, const wchar_t* key, int def, const wchar_t* ini);
DWORD GetPrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* def, wchar_t* out, DWORD cap, const wchar_t* ini);
BOOL  WritePrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* value, const wchar_t* ini);
int   _putenv_s(const char* name, const char* value);
#ifdef __cplusplus
}
#endif
#endif

#ifdef __cplusplus
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

/* The folder of settings.ini (mods, edits, photos, screenshots are beside it):
 * DIVA_SETTINGS', else three levels above the executable (port/build/). */
std::string os_home();
std::string os_exe_dir();
/* Everything in a folder but "." and "..": name, and whether it is a folder. */
std::vector<std::pair<std::string, bool>> os_list(const std::string& dir);
/* Size of a file, 0 if there is none. */
uint64_t os_size(const std::string& file);
std::wstring os_wide(const char* utf8);
std::string  os_utf8(const wchar_t* w);
/* A path as the menu shows and joins it. */
inline std::wstring os_name(const std::filesystem::path& p)
{
#ifdef _WIN32
    return p.wstring();
#else
    return os_wide(p.c_str());
#endif
}
/* Rename; replace = false leaves a file already there alone and fails. */
bool os_move(const std::filesystem::path& from, const std::filesystem::path& to, bool replace, std::error_code* why = nullptr);   /* why: the error, cleared if it worked */
FILE* os_fopen(const std::filesystem::path& p, const char* mode);
#ifndef _WIN32
void os_md5(const void* data, size_t size, uint8_t out[16]);
#endif
#endif
