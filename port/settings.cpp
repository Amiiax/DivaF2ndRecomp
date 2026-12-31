/* See settings.h. */
#include "settings.h"
#include <algorithm>
#include <vector>
#include "lang.h"

extern "C" {
extern int g_rsx_vsync;                                    /* rsx_port.c */
extern volatile int g_rsx_framegen;
extern volatile int g_rsx_aniso;
extern volatile int g_rsx_stretch;
extern volatile float g_audio_volume;                      /* cellAudio.c */
extern volatile int g_audio_mute_background;
extern volatile int g_pad_rumble_scale;                    /* cellPad.c */
extern volatile int g_diva_skip_logos;                     /* game_hooks.cpp */
extern volatile int g_diva_live_cheer;
extern volatile int g_diva_clip_opacity;
extern volatile int g_diva_birthday;
void diva_button_icons_set(int mode);                      /* button_icons.cpp */
}

DivaOptions g_opt;
wchar_t g_settings_ini[MAX_PATH];

void settings_apply()
{
    g_rsx_vsync = g_opt.vsync;
    g_rsx_framegen = g_opt.framegen;
    const float v = (float)g_opt.volume / 100.0f;
    g_audio_volume = v * v;                       /* perceptual curve */
    g_audio_mute_background = g_opt.mute_bg;
    static const int aniso[5] = { 0, 2, 4, 8, 16 };
    g_rsx_aniso = aniso[g_opt.aniso];
    g_rsx_stretch = g_opt.stretch;
    g_diva_skip_logos = g_opt.skip_logos;
    g_diva_live_cheer = g_opt.live_cheer;
    g_diva_clip_opacity = g_opt.clip_opacity;
    g_pad_rumble_scale = g_opt.vibration;
    g_diva_birthday = g_opt.bday_month ? g_opt.bday_month * 100 + g_opt.bday_day + 1 : 0;
    diva_button_icons_set(g_opt.button_icons);
}

/* The "<prefix><key><TAB>text" lines of language n (1..), key -> text. */
std::map<std::wstring, std::wstring> lang_lines(int n, const std::string& prefix)
{
    std::map<std::wstring, std::wstring> m;
    if (n < 1 || n > (int)g_lang_count) return m;
    const std::string all((const char*)g_langs[n - 1].txt, g_langs[n - 1].size);
    for (size_t a = 0; a < all.size();) {
        size_t b = all.find('\n', a);
        if (b == std::string::npos) b = all.size();
        const size_t e = b > a && all[b - 1] == '\r' ? b - 1 : b, tab = all.find('\t', a);
        if (tab < e && !all.compare(a, prefix.size(), prefix))
            m[os_wide(all.substr(a + prefix.size(), tab - a - prefix.size()).c_str())] = os_wide(all.substr(tab + 1, e - tab - 1).c_str());
        a = b + 1;
    }
    return m;
}
/* A text of the port in the player's language (settings.ini Language). */
const wchar_t* diva_tr(const wchar_t* en)
{
    /* all read once: the game's threads ask too, and keep what they get */
    static const auto s_tr = [] {
        std::vector<std::map<std::wstring, std::wstring>> v(1);
        for (int n = 1; n <= (int)g_lang_count; n++) {
            v.push_back(lang_lines(n, "menu."));
            for (auto& l : v.back())            /* Hebrew, Arabic: read from the right, final points and values included */
                if (std::any_of(l.second.begin(), l.second.end(), [](wchar_t c) { return c >= 0x590 && c < 0x700; }))
                    l.second = L"\x202B" + l.second + L"\x202C";
        }
        return v;
    }();
    if (!en || g_opt.language < 1 || g_opt.language >= (int)s_tr.size()) return en;
    const auto& m = s_tr[g_opt.language];
    const auto t = m.find(en);
    return t == m.end() ? en : t->second.c_str();
}

static void set_default(const char* name, const std::string& v)
{
    if (!getenv(name)) _putenv_s(name, v.c_str());
}


void settings_init()
{
#ifdef _WIN32
    const DWORD n = GetEnvironmentVariableW(L"DIVA_SETTINGS", g_settings_ini, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        wchar_t root[MAX_PATH];
        GetModuleFileNameW(NULL, root, MAX_PATH);
        for (int i = 0; i < 3; i++) { wchar_t* s = wcsrchr(root, L'\\'); if (s) *s = 0; }
        swprintf(g_settings_ini, MAX_PATH, L"%ls\\settings.ini", root);
    }
#else
    /* What DivaF2nd.exe and run.cmd set on Windows: there is no launcher here. */
    const std::string home = os_home(), ini = getenv("DIVA_SETTINGS") ? getenv("DIVA_SETTINGS") : home + "/settings.ini";
    swprintf(g_settings_ini, MAX_PATH, L"%ls", os_wide(ini.c_str()).c_str());
    set_default("PS3_LWCOND_BLOCKING", "1");
    set_default("PS3_AUDIO_EVEN_PACE", "1");
    set_default("RSX_OVERLAP", "1");
    set_default("PS3_VERBOSE", "0");
    set_default("PS3_VFS_ROOT", home + "/game");
    set_default("PS3RECOMP_VK_WINDOW", "1");
#ifdef __ANDROID__
    set_default("PS3_FULLSCREEN", "1");
#endif
#endif
    diva_options_load(g_settings_ini, &g_opt);
    if (const char* kp = getenv("PAD_KEYMAP_FILE"); !kp || !*kp) _putenv_s("PAD_KEYMAP_FILE", (os_exe_dir() + SEP ".." SEP ".." SEP "keys.ini").c_str());   /* cellPad reads it */
    /* The display and frame rate, for a start without the launcher (run.cmd). */
    set_default("PS3_FULLSCREEN", g_opt.fullscreen ? "1" : "0");
    set_default("PS3_WINDOW_SIZE", os_utf8(diva_window_sizes[g_opt.size]));
    set_default("PS3_RENDER_HEIGHT", os_utf8(diva_render_heights[g_opt.res]));
    set_default("DIVA_60FPS", g_opt.fps60 ? "1" : "0");
    const char* vs = getenv("D3D12_VSYNC");
    if (vs && *vs == '0') g_opt.vsync = 0;
    else if (vs && *vs == '2') g_opt.vsync = 2;
    if (g_opt.language > (int)g_lang_count) g_opt.language = 0;   /* a newer version's settings.ini */
    settings_apply();
}
