/* Player options (settings.ini); see options.h. */
#include "options.h"
#include <wchar.h>

const wchar_t *const diva_window_sizes[] = { L"1280x720", L"1600x900", L"1920x1080", L"2560x1440" };
const int diva_window_size_count = (int)(sizeof diva_window_sizes / sizeof *diva_window_sizes);

void diva_options_load(const wchar_t *ini, DivaOptions *o)
{
    wchar_t v[32];
    o->fps60 = GetPrivateProfileIntW(L"Options", L"Fps", 60, ini) != 30;
    o->fullscreen = GetPrivateProfileIntW(L"Options", L"Fullscreen", 0, ini) != 0;
    GetPrivateProfileStringW(L"Options", L"WindowSize", L"1280x720", v, 32, ini);
    o->size = 0;
    for (int i = 0; i < diva_window_size_count; i++)
        if (!wcscmp(v, diva_window_sizes[i])) o->size = i;
    o->vsync = GetPrivateProfileIntW(L"Options", L"VSync", 1, ini) != 0;
    o->show_fps = GetPrivateProfileIntW(L"Options", L"ShowFps", 0, ini) != 0;
    o->pause_bg = GetPrivateProfileIntW(L"Options", L"PauseInBackground", 0, ini) != 0;
    o->volume = (int)GetPrivateProfileIntW(L"Options", L"Volume", 100, ini);
    if (o->volume < 0) o->volume = 0;
    if (o->volume > 100) o->volume = 100;
    o->mute_bg = GetPrivateProfileIntW(L"Options", L"MuteInBackground", 0, ini) != 0;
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
    WritePrivateProfileStringW(L"Options", L"Fullscreen", o->fullscreen ? L"1" : L"0", ini);
    WritePrivateProfileStringW(L"Options", L"WindowSize", diva_window_sizes[o->size], ini);
    put_int(ini, L"VSync", o->vsync);
    put_int(ini, L"ShowFps", o->show_fps);
    put_int(ini, L"PauseInBackground", o->pause_bg);
    put_int(ini, L"Volume", o->volume);
    put_int(ini, L"MuteInBackground", o->mute_bg);
}
