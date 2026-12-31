/* Player options (settings.ini); see options.h. */
#include "options.h"
#include <wchar.h>

const wchar_t *const diva_window_sizes[] = { L"1280x720", L"1600x900", L"1920x1080", L"2560x1440" };
const int diva_window_size_count = (int)(sizeof diva_window_sizes / sizeof *diva_window_sizes);
const wchar_t *const diva_render_heights[] = { L"720", L"1080", L"1440", L"2160" };
const int diva_render_height_count = 4;

#ifdef __ANDROID__
enum { DEFAULT_RES = 0, DEFAULT_ANISO = 0 };   /* a phone: the game's own 720p, as light as it gets */
#else
enum { DEFAULT_RES = 1, DEFAULT_ANISO = 4 };
#endif

void diva_options_load(const wchar_t *ini, DivaOptions *o)
{
    wchar_t v[32];
    {   const UINT fps = GetPrivateProfileIntW(L"Options", L"Fps", 60, ini);
        o->fps60 = fps != 30;
        /* 120 fps, before frame generation: that now */
        o->framegen = (int)GetPrivateProfileIntW(L"Options", L"FrameGeneration", fps == 120, ini); }
    if (o->framegen < 0) o->framegen = 0;
    o->fullscreen = GetPrivateProfileIntW(L"Options", L"Fullscreen", 0, ini) != 0;
    GetPrivateProfileStringW(L"Options", L"WindowSize", L"1280x720", v, 32, ini);
    o->size = 0;
    for (int i = 0; i < diva_window_size_count; i++)
        if (!wcscmp(v, diva_window_sizes[i])) o->size = i;
    {   const UINT v = GetPrivateProfileIntW(L"Options", L"VSync", 1, ini);
        o->vsync = v == 0 ? 0 : v == 2 ? 2 : 1; }
    o->show_fps = GetPrivateProfileIntW(L"Options", L"ShowFps", 0, ini) != 0;
    o->pause_bg = GetPrivateProfileIntW(L"Options", L"PauseInBackground", 0, ini) != 0;
    o->volume = (int)GetPrivateProfileIntW(L"Options", L"Volume", 100, ini);
    if (o->volume < 0) o->volume = 0;
    if (o->volume > 100) o->volume = 100;
    o->mute_bg = GetPrivateProfileIntW(L"Options", L"MuteInBackground", 0, ini) != 0;
    o->res = (int)GetPrivateProfileIntW(L"Options", L"RenderResolution", DEFAULT_RES, ini);
    if (o->res < 0 || o->res >= diva_render_height_count) o->res = DEFAULT_RES;
    o->hd_textures = GetPrivateProfileIntW(L"Options", L"HdTextures", 1, ini) != 0;
    o->aniso = (int)GetPrivateProfileIntW(L"Options", L"Anisotropy", DEFAULT_ANISO, ini);
    if (o->aniso < 0 || o->aniso > 4) o->aniso = DEFAULT_ANISO;
    o->stretch = GetPrivateProfileIntW(L"Options", L"Stretch", 0, ini) != 0;
    o->skip_logos = GetPrivateProfileIntW(L"Options", L"SkipLogos", 0, ini) != 0;
    o->clip_opacity = (int)GetPrivateProfileIntW(L"Options", L"ClipOpacity", 100, ini);
    if (o->clip_opacity < 0) o->clip_opacity = 0;
    if (o->clip_opacity > 100) o->clip_opacity = 100;
    o->live_cheer = GetPrivateProfileIntW(L"Options", L"LiveCheer", 1, ini) != 0;
    o->vibration = (int)GetPrivateProfileIntW(L"Options", L"Vibration", 100, ini);
    if (o->vibration < 0) o->vibration = 0;
    if (o->vibration > 100) o->vibration = 100;
    o->bday_month = (int)GetPrivateProfileIntW(L"Options", L"BirthdayMonth", 0, ini);
    if (o->bday_month < 0 || o->bday_month > 12) o->bday_month = 0;
    o->bday_day = (int)GetPrivateProfileIntW(L"Options", L"BirthdayDay", 1, ini) - 1;
    if (o->bday_day < 0 || o->bday_day > 30) o->bday_day = 0;
    o->button_icons = (int)GetPrivateProfileIntW(L"Options", L"ButtonIcons", 0, ini);
    if (o->button_icons < 0 || o->button_icons > 2) o->button_icons = 0;
    o->language = (int)GetPrivateProfileIntW(L"Options", L"Language", 0, ini);
    if (o->language < 0 || o->language > 99) o->language = 0;
}

static void put_int(const wchar_t *ini, const wchar_t *key, int v)
{
    wchar_t s[16];
    swprintf(s, 16, L"%d", v);
    WritePrivateProfileStringW(L"Options", key, s, ini);
}

void diva_options_save(const wchar_t *ini, const DivaOptions *o)
{
    WritePrivateProfileStringW(L"Options", L"Fps", o->fps60 ? L"60" : L"30", ini);
    put_int(ini, L"FrameGeneration", o->framegen);
    WritePrivateProfileStringW(L"Options", L"Fullscreen", o->fullscreen ? L"1" : L"0", ini);
    WritePrivateProfileStringW(L"Options", L"WindowSize", diva_window_sizes[o->size], ini);
    put_int(ini, L"VSync", o->vsync);
    put_int(ini, L"ShowFps", o->show_fps);
    put_int(ini, L"PauseInBackground", o->pause_bg);
    put_int(ini, L"Volume", o->volume);
    put_int(ini, L"MuteInBackground", o->mute_bg);
    put_int(ini, L"RenderResolution", o->res);
    put_int(ini, L"HdTextures", o->hd_textures);
    put_int(ini, L"Anisotropy", o->aniso);
    put_int(ini, L"Stretch", o->stretch);
    put_int(ini, L"SkipLogos", o->skip_logos);
    put_int(ini, L"ClipOpacity", o->clip_opacity);
    put_int(ini, L"LiveCheer", o->live_cheer);
    put_int(ini, L"Vibration", o->vibration);
    put_int(ini, L"BirthdayMonth", o->bday_month);
    put_int(ini, L"BirthdayDay", o->bday_day + 1);
    put_int(ini, L"ButtonIcons", o->button_icons);
    put_int(ini, L"Language", o->language);
}

#ifdef _WIN32
/* .pkg files in a folder and its sub-folders (a few levels: DLC dumps come as
 * PS3\<title id>\packages\*.pkg). Not those the dlc folder is done with
 * (tools\Install-Dlc.ps1 -Inbox). */
int diva_count_pkgs(const wchar_t *dir, int depth)
{
    wchar_t pat[MAX_PATH];
    swprintf(pat, MAX_PATH, L"%ls\\*", dir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int n = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth > 0 && wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..") &&
                _wcsicmp(fd.cFileName, L"_installed") && _wcsicmp(fd.cFileName, L"_failed")) {
                wchar_t sub[MAX_PATH];
                swprintf(sub, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
                n += diva_count_pkgs(sub, depth - 1);
            }
        } else {
            size_t l = wcslen(fd.cFileName);
            if (l > 4 && !_wcsicmp(fd.cFileName + l - 4, L".pkg")) n++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}
#endif
