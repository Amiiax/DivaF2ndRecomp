/* F1 in the game window: the options menu, drawn over the game.
 *
 * A layered (per-pixel alpha) window owned by the game window, drawn with
 * GDI+ on a thread of its own: the D3D12 backend is not involved. The style is
 * the song selection's: slanted bars on the right, the chosen one standing
 * out, sliding in from the right. Controller (d-pad / left stick, Cross,
 * Circle, L1/R1), keyboard and mouse all work; Select opens and closes it
 * from a controller (the game never sees Select). The game keeps running while the menu is open (so a
 * change is seen and heard at once) and reads a released pad.
 *
 * Settings live in settings.ini (launcher/options.c), keys in keys.ini
 * (PAD_KEYMAP_FILE, read by cellPad). The same window is where the player writes
 * when the game asks for a text (cellOskDialog). A second small layered window shows the
 * FPS counter. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <map>
#include <string>
#include <vector>
#include <algorithm>
#include <climits>
#include <shellapi.h>
#include <imm.h>
#include "launcher/options.h"
#include "text_entry.h"

#pragma comment(lib, "gdiplus.lib")

using namespace Gdiplus;

extern "C" {
extern int (*g_rsx_key_hook)(void* hwnd, unsigned vk);    /* rsx_d3d12_backend.c */
void* rsx_d3d12_window(void);
extern int g_rsx_vsync;
extern volatile float g_rsx_fps;
extern volatile int g_ps3_paused;                          /* cellAudio.c */
extern volatile float g_audio_volume;
extern volatile int g_audio_mute_background;
extern volatile int g_pad_suppress;                        /* cellPad.c */
extern volatile unsigned short g_pad_menu_buttons;         /* cellPad.c */
static bool s_menu_ready = false;
extern volatile int g_pad_rumble_scale;                    /* cellPad.c */
extern volatile int g_rsx_aniso;                           /* rsx_d3d12_backend.c */
extern volatile int g_rsx_stretch;
extern volatile int g_diva_skip_logos;                     /* game_hooks.cpp */
extern volatile int g_diva_live_cheer;
extern volatile int g_diva_birthday;
void diva_button_icons_set(int mode);                       /* button_icons.cpp */
void diva_button_icons_tick(void);
int  diva_button_icons_xbox(void);
unsigned short cellPad_menu_buttons(void);
void cellPad_reload_keymap(void);
void diva_request_fps(int fps);                            /* game_hooks.cpp */
void rsx_d3d12_set_render_height(int h);                   /* rsx_d3d12_backend.c */
}
#include "../ext/ps3recomp/libs/misc/osk_native.h"
#define RSX_WM_SET_DISPLAY (WM_APP + 0x51)                 /* rsx_d3d12_backend.c */

/* cellPad button bits */
enum : unsigned {
    B_SELECT = 0x0001, B_START = 0x0008, B_UP = 0x0010, B_RIGHT = 0x0020,
    B_DOWN = 0x0040, B_LEFT = 0x0080, B_L2 = 0x0100, B_R2 = 0x0200,
    B_L1 = 0x0400, B_R1 = 0x0800, B_TRIANGLE = 0x1000, B_CIRCLE = 0x2000,
    B_CROSS = 0x4000, B_SQUARE = 0x8000,
};

/* ------------------------------------------------------------------------
 * Settings
 * ---------------------------------------------------------------------- */

static wchar_t s_ini[MAX_PATH];
static char s_keys_path[MAX_PATH];
static DivaOptions s_opt;

struct KeyBind { const char* name; const wchar_t* label; int vk; int def; int glyph; };
static KeyBind s_keys[] = {
    { "triangle", L"Triangle", 0, 'S', 0 }, { "circle", L"Circle", 0, 'X', 1 },
    { "cross", L"Cross", 0, 'Z', 2 },       { "square", L"Square", 0, 'A', 3 },
    { "l1", L"L1", 0, 'Q', -1 }, { "r1", L"R1", 0, 'W', -1 }, { "l2", L"L2", 0, '1', -1 }, { "r2", L"R2", 0, '2', -1 },
    { "up", L"Up", 0, VK_UP, -1 }, { "down", L"Down", 0, VK_DOWN, -1 },
    { "left", L"Left", 0, VK_LEFT, -1 }, { "right", L"Right", 0, VK_RIGHT, -1 },
    { "start", L"Start", 0, VK_RETURN, -1 }, { "select", L"Select", 0, VK_TAB, -1 },
};
static const int N_KEYS = (int)(sizeof s_keys / sizeof *s_keys);

/* keys.ini names (cellPad's pad_key_from_name) */
static const struct { const char* name; int vk; } k_named[] = {
    { "up", VK_UP }, { "down", VK_DOWN }, { "left", VK_LEFT }, { "right", VK_RIGHT },
    { "enter", VK_RETURN }, { "tab", VK_TAB }, { "space", VK_SPACE }, { "escape", VK_ESCAPE },
    { "backspace", VK_BACK }, { "lshift", VK_LSHIFT }, { "rshift", VK_RSHIFT },
    { "lctrl", VK_LCONTROL }, { "rctrl", VK_RCONTROL }, { "shift", VK_SHIFT },
    { "ctrl", VK_CONTROL }, { "alt", VK_MENU }, { "insert", VK_INSERT }, { "delete", VK_DELETE },
    { "home", VK_HOME }, { "end", VK_END }, { "pageup", VK_PRIOR }, { "pagedown", VK_NEXT },
    { "comma", VK_OEM_COMMA }, { "period", VK_OEM_PERIOD }, { "minus", VK_OEM_MINUS },
};

static std::string key_name(int vk)
{
    char b[16];
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { b[0] = (char)vk; b[1] = 0; return b; }
    if (vk >= VK_F1 && vk <= VK_F24) { snprintf(b, sizeof b, "F%d", vk - VK_F1 + 1); return b; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { snprintf(b, sizeof b, "numpad%d", vk - VK_NUMPAD0); return b; }
    for (auto& n : k_named) if (n.vk == vk) return n.name;
    return "";
}

static int key_from_name(const char* s)
{
    if (!s[0]) return 0;
    if (!s[1]) {
        char c = s[0];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    if ((s[0] == 'F' || s[0] == 'f') && atoi(s + 1) >= 1 && atoi(s + 1) <= 24) return VK_F1 + atoi(s + 1) - 1;
    if (!_strnicmp(s, "numpad", 6) && s[6] >= '0' && s[6] <= '9' && !s[7]) return VK_NUMPAD0 + s[6] - '0';
    for (auto& n : k_named) if (!_stricmp(n.name, s)) return n.vk;
    return 0;
}

static std::wstring key_label(int vk)
{
    std::string n = key_name(vk);
    if (n.empty()) return L"?";
    std::wstring w(n.begin(), n.end());
    if (w.size() > 1 && w[0] >= L'a' && w[0] <= L'z') w[0] = (wchar_t)(w[0] - 32);
    return w;
}

static void keys_load(void)
{
    for (auto& k : s_keys) k.vk = k.def;
    FILE* f = fopen(s_keys_path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char* h = strchr(line, '#'); if (h) *h = 0;
        char b[64], k[64];
        if (sscanf(line, " %63[^= \t] = %63s", b, k) != 2) continue;
        for (auto& kb : s_keys)
            if (!_stricmp(kb.name, b)) { int vk = key_from_name(k); if (vk) kb.vk = vk; }
    }
    fclose(f);
}

/* Rewrites each "button = key" line of keys.ini (comments kept), appending
 * the ones that are missing, then has cellPad read it again. */
static void keys_save(void)
{
    std::vector<std::string> lines;
    std::vector<bool> done(N_KEYS, false);
    if (FILE* f = fopen(s_keys_path, "r")) {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            std::string l(line);
            while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
            char b[64];
            if (l.find('#') != 0 && sscanf(l.c_str(), " %63[^= \t] =", b) == 1)
                for (int i = 0; i < N_KEYS; i++)
                    if (!_stricmp(s_keys[i].name, b)) {
                        char o[128];
                        snprintf(o, sizeof o, "%-8s = %s", s_keys[i].name, key_name(s_keys[i].vk).c_str());
                        l = o; done[i] = true;
                    }
            lines.push_back(l);
        }
        fclose(f);
    }
    for (int i = 0; i < N_KEYS; i++)
        if (!done[i]) {
            char o[128];
            snprintf(o, sizeof o, "%-8s = %s", s_keys[i].name, key_name(s_keys[i].vk).c_str());
            lines.push_back(o);
        }
    if (FILE* f = fopen(s_keys_path, "w")) {
        for (auto& l : lines) fprintf(f, "%s\n", l.c_str());
        fclose(f);
    }
    cellPad_reload_keymap();
}

static void apply_runtime(void)
{
    g_rsx_vsync = s_opt.vsync;
    const float v = (float)s_opt.volume / 100.0f;
    g_audio_volume = v * v;                       /* perceptual curve */
    g_audio_mute_background = s_opt.mute_bg;
    static const int aniso[5] = { 0, 2, 4, 8, 16 };
    g_rsx_aniso = aniso[s_opt.aniso];
    g_rsx_stretch = s_opt.stretch;
    g_diva_skip_logos = s_opt.skip_logos;
    g_diva_live_cheer = s_opt.live_cheer;
    g_pad_rumble_scale = s_opt.vibration;
    g_diva_birthday = s_opt.bday_month ? s_opt.bday_month * 100 + s_opt.bday_day + 1 : 0;
    diva_button_icons_set(s_opt.button_icons);
}

static void apply_display(HWND game)
{
    int w = 1280, h = 720;
    swscanf(diva_window_sizes[s_opt.size], L"%dx%d", &w, &h);
    PostMessageW(game, RSX_WM_SET_DISPLAY, (WPARAM)s_opt.fullscreen, MAKELPARAM(w, h));
}

/* ------------------------------------------------------------------------
 * Menu model
 * ---------------------------------------------------------------------- */

#include "lang.h"
static std::wstring lang_wide(const char* s, size_t n)
{
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s, (int)n, nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s, (int)n, w.data(), (int)w.size());
    return w;
}
/* The "<prefix><key><TAB>text" lines of language n (1..), key -> text. */
static std::map<std::wstring, std::wstring> lang_lines(int n, const std::string& prefix)
{
    std::map<std::wstring, std::wstring> m;
    if (n < 1 || n > (int)g_lang_count) return m;
    const std::string all((const char*)g_langs[n - 1].txt, g_langs[n - 1].size);
    for (size_t a = 0; a < all.size();) {
        size_t b = all.find('\n', a);
        if (b == std::string::npos) b = all.size();
        const size_t e = b > a && all[b - 1] == '\r' ? b - 1 : b, tab = all.find('\t', a);
        if (tab < e && !all.compare(a, prefix.size(), prefix))
            m[lang_wide(&all[a + prefix.size()], tab - a - prefix.size())] = lang_wide(all.data() + tab + 1, e - tab - 1);
        a = b + 1;
    }
    return m;
}
/* A text of this menu in the player's language (settings.ini Language). */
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
    if (!en || s_opt.language < 1 || s_opt.language >= (int)s_tr.size()) return en;
    const auto& m = s_tr[s_opt.language];
    const auto t = m.find(en);
    return t == m.end() ? en : t->second.c_str();
}
static std::vector<std::wstring> lang_names()
{
    std::vector<std::wstring> v = { L"English" };
    for (int n = 1; n <= (int)g_lang_count; n++) v.push_back(lang_lines(n, "name")[L""]);
    return v;
}

enum RowKind { R_CHOICE, R_KEY, R_ACTION };
struct Row {
    const wchar_t* label;
    RowKind kind;
    int* value;                         /* R_CHOICE */
    std::vector<std::wstring> choices;  /* R_CHOICE */
    int step;                           /* R_CHOICE with no choices: 0..100 by step */
    int key;                            /* R_KEY: index in s_keys */
    const wchar_t* help;
    bool disabled;
    int id;
    bool restart = false;               /* applies the next time the game starts: a RESTART tag */
};
void diva_unlock_all(void);     /* unlock_all.cpp */
int  diva_unlock_state(void);
static const wchar_t kUnlockHelp[] = L"Songs, modules, items, skins, DIVA Room, gallery. Your saves are copied first";
enum { ID_NONE, ID_MODE, ID_SIZE, ID_VSYNC, ID_FPSC, ID_RATE, ID_PAUSE, ID_VOL, ID_MUTE, ID_RESETKEYS, ID_ANISO, ID_ASPECT,
       ID_LOGOS, ID_RUMBLE, ID_BMONTH, ID_BDAY, ID_HD, ID_HDMAKE, ID_MOD, ID_MODSDIR, ID_DLCDIR, ID_EDITSDIR,
       ID_SHOTSDIR, ID_PHOTOSDIR, ID_BACKUPSDIR, ID_RES, ID_ICONS, ID_LANG, ID_UNLOCK, ID_PICK, ID_RESTORE };

/* Mods tab: one row per folder of mods\ (mods.cpp), next to settings.ini. A
 * mod is turned off by a '_' in front of its folder name; the game reads the
 * folder when it starts, so a change applies the next time. */
static std::vector<std::wstring> s_mod_dirs;    /* folder names, as on disk */
static std::vector<std::wstring> s_mod_labels;
static std::vector<int> s_mod_on;
static std::wstring mods_root(void);

/* Restore a save backup: "No" then the copies, newest first. The choice goes to
 * backups\restore.txt, which the next start acts on (save_backup.cpp). */
static std::vector<std::wstring> s_backups;     /* folder names */
static int s_restore;
static std::wstring backups_root(void);

/* ------------------------------------------------------------------------
 * "Make HD textures": tools/hd_textures.py run in the background with the
 * setup's Python, its "@progress <stage> <done> <total>" lines read for the
 * menu's gauge and the badge over the game. Killed with the game (job object).
 * ---------------------------------------------------------------------- */

enum HdState { HD_IDLE, HD_RUNNING, HD_DONE, HD_FAILED };
struct HdJob {
    HdState state = HD_IDLE;
    char stage[16] = "";
    int done = 0, total = 0, made = 0;
    double frac = 0;          /* 0..1 over the whole run */
    double t0 = 0, t_end = 0; /* ms */
    wchar_t error[160] = L"";
};
static CRITICAL_SECTION s_hd_cs;
static HdJob s_hd;
static char s_root[MAX_PATH];    /* the port's folder: game\, hd_textures\, ext\, tools\ */

extern "C" void rsx_hd_reload(const char* dir);   /* rsx_d3d12_backend.c */
static double now_ms(void);
static void save_all(void);

static HdJob hd_job(void)
{
    EnterCriticalSection(&s_hd_cs);
    HdJob j = s_hd;
    LeaveCriticalSection(&s_hd_cs);
    return j;
}

static std::wstring wide(const char* s)
{
    wchar_t b[1024];
    if (!MultiByteToWideChar(CP_ACP, 0, s, -1, b, 1024)) b[0] = 0;
    return b;
}

/* HD textures are not ready: both rows show SOON and none are loaded
 * (settings.ini keeps HdTextures for later). PS3_HD_TEXTURES still works. */
static const bool kHdSoon = true;

static std::string hd_dir(void) { return std::string(s_root) + "\\hd_textures"; }

/* Point the renderer at hd_textures (or at nothing), live. */
static void hd_apply(void)
{
    const std::string d = hd_dir();
    const bool on = !kHdSoon && s_opt.hd_textures && GetFileAttributesA(d.c_str()) != INVALID_FILE_ATTRIBUTES;
    rsx_hd_reload(on ? d.c_str() : "");
}

/* Where each stage sits in the whole run (enlarging is most of it). */
static double hd_frac(const char* stage, int done, int total)
{
    static const struct { const char* name; double from, to; } k[] = {
        { "reading", 0.00, 0.03 }, { "downloading", 0.03, 0.05 }, { "decoding", 0.05, 0.10 },
        { "enlarging", 0.10, 0.85 }, { "redoing", 0.85, 0.88 }, { "compressing", 0.88, 1.00 },
    };
    for (auto& s : k)
        if (!strcmp(stage, s.name))
            return s.from + (s.to - s.from) * (total > 0 ? (double)done / total : 0.0);
    return 0;
}

static void hd_line(const std::string& l)
{
    EnterCriticalSection(&s_hd_cs);
    char st[16]; int d = 0, t = 0;
    if (sscanf(l.c_str(), "@progress %15s %d %d", st, &d, &t) == 3) {
        snprintf(s_hd.stage, sizeof s_hd.stage, "%s", st);
        s_hd.done = d; s_hd.total = t;
        const double f = hd_frac(st, d, t);
        if (f > s_hd.frac) s_hd.frac = f;
    } else if (strstr(l.c_str(), " larger textures in ")) {
        s_hd.made = atoi(l.c_str());
    } else if (!l.empty() && l[0] != '@' && !strchr("0123456789", l[0])) {
        swprintf(s_hd.error, 160, L"%ls", wide(l.c_str()).c_str());   /* last plain line: the reason if it fails */
    }
    LeaveCriticalSection(&s_hd_cs);
}

static void hd_finish(HdState st, const wchar_t* why)
{
    EnterCriticalSection(&s_hd_cs);
    s_hd.state = st;
    s_hd.t_end = now_ms();
    if (st == HD_DONE) s_hd.frac = 1;
    if (why) swprintf(s_hd.error, 160, L"%ls", why);
    LeaveCriticalSection(&s_hd_cs);
}

static DWORD WINAPI hd_thread(LPVOID)
{
    wchar_t py[MAX_PATH], tool[MAX_PATH], cmd[3 * MAX_PATH + 64];
    const std::wstring root = wide(s_root);
    swprintf(py, MAX_PATH, L"%ls\\ext\\python\\python.exe", root.c_str());
    swprintf(tool, MAX_PATH, L"%ls\\tools\\hd_textures.py", root.c_str());
    if (GetFileAttributesW(py) == INVALID_FILE_ATTRIBUTES) { hd_finish(HD_FAILED, L"Python is missing: run DivaF2nd Setup again"); return 0; }
    if (GetFileAttributesW(tool) == INVALID_FILE_ATTRIBUTES) { hd_finish(HD_FAILED, L"tools\\hd_textures.py is missing"); return 0; }
    swprintf(cmd, sizeof cmd / sizeof *cmd, L"\"%ls\" -I -X utf8 \"%ls\" --root \"%ls\" --what ui", py, tool, root.c_str());

    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE rd = NULL, wr = NULL;
    if (!CreatePipe(&rd, &wr, &sa, 0)) { hd_finish(HD_FAILED, L"Python could not start"); return 0; }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE job = CreateJobObjectW(NULL, NULL);    /* the tool and its children die with the game */
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE,
                                   CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS,
                                   NULL, NULL, &si, &pi);
    CloseHandle(wr);
    if (!ok) {
        CloseHandle(rd); if (job) CloseHandle(job);
        hd_finish(HD_FAILED, L"Python could not start");
        return 0;
    }
    if (job) AssignProcessToJobObject(job, pi.hProcess);   /* job handle kept open until the game exits */
    ResumeThread(pi.hThread);
    std::string line;
    char buf[4096]; DWORD n = 0;
    while (ReadFile(rd, buf, sizeof buf, &n, NULL) && n) {
        for (DWORD i = 0; i < n; i++) {
            if (buf[i] != '\n' && buf[i] != '\r') line.push_back(buf[i]);
            else if (!line.empty()) { hd_line(line); line.clear(); }
        }
    }
    if (!line.empty()) hd_line(line);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); CloseHandle(rd);
    printf("[options] hd_textures.py ended (%lu)\n", (unsigned long)code);
    if (code == 0) {
        s_opt.hd_textures = 1;   /* made on purpose: use them at once */
        save_all();
        hd_apply();
        hd_finish(HD_DONE, NULL);
    } else {
        hd_finish(HD_FAILED, NULL);
    }
    return 0;
}

static void hd_start(void)
{
    EnterCriticalSection(&s_hd_cs);
    const bool busy = s_hd.state == HD_RUNNING;
    if (!busy) { s_hd = HdJob(); s_hd.state = HD_RUNNING; s_hd.t0 = now_ms(); snprintf(s_hd.stage, sizeof s_hd.stage, "reading"); }
    LeaveCriticalSection(&s_hd_cs);
    if (busy) return;
    HANDLE th = CreateThread(NULL, 0, hd_thread, NULL, 0, NULL);
    if (th) CloseHandle(th); else hd_finish(HD_FAILED, L"could not start");
}

/* "about 3 min left", once there is enough to go on. */
static std::wstring hd_eta(const HdJob& j)
{
    if (j.state != HD_RUNNING || j.frac < 0.12) return L"";
    const double left = (now_ms() - j.t0) / j.frac * (1 - j.frac) / 1000.0;
    wchar_t b[48];
    if (left < 60) swprintf(b, 48, L"less than a minute left");
    else swprintf(b, 48, L"about %d min left", (int)(left / 60 + 0.5));
    return b;
}

static std::wstring hd_stage_text(const HdJob& j)
{
    static const struct { const char* name; const wchar_t* text; } k[] = {
        { "reading", L"Reading" }, { "downloading", L"Downloading tools" }, { "decoding", L"Decoding" },
        { "enlarging", L"Enlarging" }, { "redoing", L"Redoing" }, { "compressing", L"Compressing" },
    };
    const wchar_t* s = L"Working";
    for (auto& e : k) if (!strcmp(j.stage, e.name)) s = e.text;
    wchar_t b[64];
    if (j.total > 0 && strcmp(j.stage, "decoding")) swprintf(b, 64, L"%ls %d/%d", s, j.done, j.total);
    else swprintf(b, 64, L"%ls...", s);
    return b;
}

struct Tab { const wchar_t* name; int glyph; std::vector<Row> rows; };
static std::vector<Tab> s_tabs;

/* A list to choose from, shown in place of the tabs (diva_menu_pick). */
static std::vector<std::wstring> s_pick_rows;
static std::wstring s_pick_title;
static int s_pick_focus, s_pick_result;
static bool s_pick;                 /* the menu is showing the list */
static volatile LONG s_pick_req;
static HANDLE s_pick_done;

/* A text to write, shown in place of the menu (osk_native_open). */
static OskNativeRequest s_text_asked, s_text_req;   /* the game's thread / the menu's */
static CRITICAL_SECTION s_text_cs;
static bool s_text;                 /* the window is showing the text */
static TextEntry s_entry;
static std::vector<std::wstring> s_pages;
static int s_page, s_cell;
static bool s_grid;                 /* a controller is used: its chosen letter stands out */
static unsigned s_text_vk;          /* the key held down, if it went down here */
static PointF s_caret_at;

static void build_model(void)
{
    s_tabs.clear();
    std::vector<std::wstring> sizes;
    for (int i = 0; i < diva_window_size_count; i++) sizes.push_back(diva_window_sizes[i]);
    std::vector<std::wstring> days;
    for (int d = 1; d <= 31; d++) days.push_back(std::to_wstring(d));
    s_backups.clear(); s_restore = 0;
    std::vector<std::wstring> copies{ L"No" };
    {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((backups_root() + L"\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring n = fd.cFileName;
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n.size() > 19 && n.find(L".part") == std::wstring::npos
                    && (n.rfind(L"savedata_", 0) == 0 || n.rfind(L"before_", 0) == 0)) s_backups.push_back(n);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        auto date = [](const std::wstring& n) { return n.substr(n.size() - 19); };   /* 2026-12-23_21-50-07 */
        std::sort(s_backups.begin(), s_backups.end(), [&](const std::wstring& a, const std::wstring& b) { return date(a) > date(b); });
        for (const std::wstring& n : s_backups) {
            std::wstring d = date(n); d[10] = L' '; d[13] = d[16] = L':';
            copies.push_back(d);
        }
    }
    s_tabs.push_back({ L"Display", 0, {
        { L"Display mode", R_CHOICE, &s_opt.fullscreen, { L"Windowed", L"Fullscreen" }, 0, 0, nullptr, false, ID_MODE },
        { L"Window size", R_CHOICE, &s_opt.size, sizes, 0, 0, L"Size of the window when not in fullscreen", false, ID_SIZE },
        { L"Render resolution", R_CHOICE, &s_opt.res, { L"720p (original)", L"1080p", L"1440p", L"2160p (4K)" }, 0, 0,
          L"Sharper image and interface", false, ID_RES },
        { L"VSync", R_CHOICE, &s_opt.vsync, { L"Off", L"On", L"Smooth" }, 0, 0,
          L"Smooth: 120 fps on any screen, no tearing. Off: may tear", false, ID_VSYNC },
        { L"FPS counter", R_CHOICE, &s_opt.show_fps, { L"Off", L"On" }, 0, 0, nullptr, false, ID_FPSC },
        { L"Texture filtering", R_CHOICE, &s_opt.aniso, { L"As the game", L"Anisotropic 2x", L"Anisotropic 4x", L"Anisotropic 8x", L"Anisotropic 16x" },
          0, 0, L"Sharper textures seen at an angle (floors, stages)", false, ID_ANISO },
        { L"HD textures", R_CHOICE, &s_opt.hd_textures, { L"Off", L"On" }, 0, 0,
          kHdSoon ? L"Coming in a later version" : L"Use the 2x menus, notes and text made below", kHdSoon, ID_HD },
        { L"Make HD textures", R_ACTION, nullptr, {}, 0, 0, nullptr, kHdSoon, ID_HDMAKE },
        { L"Button icons", R_CHOICE, &s_opt.button_icons, { L"Auto", L"PlayStation", L"Xbox" }, 0, 0,
          L"Auto: Xbox icons while an Xbox controller is connected", false, ID_ICONS },
        { L"Aspect ratio", R_CHOICE, &s_opt.stretch, { L"16:9 (black bars)", L"Stretch" }, 0, 0, L"On a screen that is not 16:9", false, ID_ASPECT },
    }});
    s_tabs.push_back({ L"Game", 1, {
        { L"Frame rate", R_CHOICE, &s_opt.fps60, { L"30 fps (original)", L"60 fps", L"120 fps (experimental)" }, 0, 0, L"120: a 120 Hz screen, or VSync Smooth", false, ID_RATE },
        { L"Language", R_CHOICE, &s_opt.language, lang_names(), 0, 0,
          L"The game's menus (not the songs or the lyrics). Applies the next time the game starts", false, ID_LANG, true },
        { L"Pause in background", R_CHOICE, &s_opt.pause_bg, { L"Off", L"On" }, 0, 0, L"Pause while another window has the focus", false, ID_PAUSE },
        { L"Skip start-up logos", R_CHOICE, &s_opt.skip_logos, { L"Off", L"On" }, 0, 0, L"SEGA and Crypton logos (the opening movie: press Start). Applies the next time the game starts", false, ID_LOGOS, true },
        { L"Live audience", R_CHOICE, &s_opt.live_cheer, { L"Follows you", L"Always cheers" }, 0, 0,
          L"Live shows: the audience only waves while you move the right stick (original), or always", false, ID_NONE },
        { L"Birthday month", R_CHOICE, &s_opt.bday_month, { L"Not set", L"January", L"February", L"March", L"April", L"May", L"June",
          L"July", L"August", L"September", L"October", L"November", L"December" }, 0, 0, L"Your birthday, celebrated in the DIVA Room", false, ID_BMONTH },
        { L"Birthday day", R_CHOICE, &s_opt.bday_day, days, 0, 0, L"Your birthday, celebrated in the DIVA Room", false, ID_BDAY },
        { L"Open the screenshots folder", R_ACTION, nullptr, {}, 0, 0, L"F12 saves a screenshot there", false, ID_SHOTSDIR },
        { L"Open the photos folder", R_ACTION, nullptr, {}, 0, 0, L"Photos taken in the game; your pictures for the Photo Studio", false, ID_PHOTOSDIR },
        { L"Unlock everything", R_ACTION, nullptr, {}, 0, 0, kUnlockHelp, false, ID_UNLOCK },
        { L"Open the save backups folder", R_ACTION, nullptr, {}, 0, 0, L"A copy of your saves at each start (the 5 newest)", false, ID_BACKUPSDIR },
        { L"Restore a save backup", R_CHOICE, &s_restore, copies, 0, 0,
          L"Your saves go back to that copy the next time the game starts (today's are kept)", s_backups.empty(), ID_RESTORE, true },
    }});
    s_tabs.push_back({ L"Audio", 2, {
        { L"Master volume", R_CHOICE, &s_opt.volume, {}, 5, 0, nullptr, false, ID_VOL },
        { L"Mute in background", R_CHOICE, &s_opt.mute_bg, { L"Off", L"On" }, 0, 0, L"Silence while another window has the focus", false, ID_MUTE },
    }});
    Tab keys{ L"Controls", 3, {} };
    keys.rows.push_back({ L"Controller vibration", R_CHOICE, &s_opt.vibration, {}, 10, 0, L"0 % turns it off", false, ID_RUMBLE });
    for (int i = 0; i < N_KEYS; i++)
        keys.rows.push_back({ s_keys[i].label, R_KEY, nullptr, {}, 0, i,
                              L"Keyboard key. Cross / Enter, then press the new key (Esc cancels)", false, ID_NONE });
    keys.rows.push_back({ L"Reset to defaults", R_ACTION, nullptr, {}, 0, 0, L"Arrows, Z X A S, Q W 1 2, Enter, Tab", false, ID_RESETKEYS });
    s_tabs.push_back(keys);

    s_mod_dirs.clear(); s_mod_labels.clear(); s_mod_on.clear();
    {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((mods_root() + L"\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
                s_mod_dirs.push_back(fd.cFileName);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
    auto bare = [](const std::wstring& d) { return d[0] == L'_' ? d.substr(1) : d; };
    std::sort(s_mod_dirs.begin(), s_mod_dirs.end(),
              [&](const std::wstring& a, const std::wstring& b) { return _wcsicmp(bare(a).c_str(), bare(b).c_str()) < 0; });
    s_mod_labels.reserve(s_mod_dirs.size()); s_mod_on.reserve(s_mod_dirs.size());
    for (const std::wstring& d : s_mod_dirs) { s_mod_labels.push_back(bare(d)); s_mod_on.push_back(d[0] != L'_'); }
    Tab mods{ L"Mods", 4, {} };
    for (size_t i = 0; i < s_mod_dirs.size(); i++)
        mods.rows.push_back({ s_mod_labels[i].c_str(), R_CHOICE, &s_mod_on[i], { L"Off", L"On" }, 0, (int)i,
                              L"Applies the next time the game starts. Mods load in name order", false, ID_MOD, true });
    if (s_mod_dirs.empty())
        mods.rows.push_back({ L"No mods yet", R_ACTION, nullptr, {}, 0, 0,
                              L"Put each mod in its own folder in mods (see the README)", true, ID_NONE });
    mods.rows.push_back({ L"Open the mods folder", R_ACTION, nullptr, {}, 0, 0, nullptr, false, ID_MODSDIR });
    mods.rows.push_back({ L"Open the DLC folder", R_ACTION, nullptr, {}, 0, 0,
                          L"Put your DLC packages (.pkg) there: installed the next time the game starts", false, ID_DLCDIR });
    mods.rows.push_back({ L"Open the Edits folder", R_ACTION, nullptr, {}, 0, 0,
                          L"Put .divaedit files there to get them in Edit Mode; yours are in \"my edits\"", false, ID_EDITSDIR });
    s_tabs.push_back(mods);
}

static std::wstring row_value(const Row& r)
{
    if (r.kind == R_KEY) return diva_tr(key_label(s_keys[r.key].vk).c_str());
    if ((r.id == ID_HD || r.id == ID_HDMAKE) && r.disabled) return diva_tr(L"SOON");
    if (r.id == ID_HDMAKE) {
        const HdJob j = hd_job();
        if (j.state == HD_RUNNING) return hd_stage_text(j);
        if (j.state == HD_DONE) { wchar_t b[48]; swprintf(b, 48, L"Done: %d textures", j.made); return b; }
        if (j.state == HD_FAILED) return L"Failed - try again";
        WIN32_FIND_DATAA fd;
        HANDLE fh = FindFirstFileA((hd_dir() + "\\*.dds").c_str(), &fd);
        if (fh == INVALID_HANDLE_VALUE) return L"Start";
        FindClose(fh);
        return L"Update";
    }
    if (r.kind == R_ACTION) return L"";
    if (r.choices.empty()) { wchar_t b[16]; swprintf(b, 16, L"%d %%", *r.value); return b; }
    int v = *r.value;
    if (v < 0 || v >= (int)r.choices.size()) v = 0;
    return diva_tr(r.choices[v].c_str());
}

/* ------------------------------------------------------------------------
 * State
 * ---------------------------------------------------------------------- */

static HWND s_game, s_menu, s_fpsw;
static volatile LONG s_toggle_req;
static bool s_open, s_closing;
static double s_anim_t0, s_tab_t0;      /* open / tab-change times (ms) */
static int s_tab, s_sel, s_scroll;
static bool s_capture;                  /* waiting for a key (Controls) */
static unsigned s_prev_btn, s_rep_btn;
static double s_rep_at;
static bool s_release_wait;             /* closed: suppress the pad until released */

static double now_ms(void)
{
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

static std::wstring ini_dir(void)   /* the folder of settings.ini (the repository root) */
{
    std::wstring d = s_ini;
    const size_t k = d.find_last_of(L"\\/");
    return k == std::wstring::npos ? std::wstring(L".") : d.substr(0, k);
}

static std::wstring mods_root(void) { return ini_dir() + L"\\mods"; }

/* Where save_backup.cpp puts its copies: <PS3_GAMEDATA_ROOT or gamedata>\backups. */
static std::wstring backups_root(void)
{
    wchar_t v[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"PS3_GAMEDATA_ROOT", v, MAX_PATH);
    std::wstring d = (n && n < MAX_PATH) ? std::wstring(v) : std::wstring(L"gamedata");
    wchar_t full[MAX_PATH];
    if (GetFullPathNameW(d.c_str(), MAX_PATH, full, nullptr)) d = full;
    return d + L"\\backups";
}

static void open_folder(const std::wstring& d)
{
    CreateDirectoryW(d.c_str(), nullptr);
    ShellExecuteW(nullptr, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static void open_menu(void);
static void close_menu(const char* why);

static void save_all(void)
{
    diva_options_save(s_ini, &s_opt);
}

static bool s_unlock_sure;   /* pressed once: the next press unlocks */
static const wchar_t* unlock_help(void)
{
    if (s_unlock_sure) return L"Press again to unlock everything. There is no way back but the copy of your saves";
    switch (diva_unlock_state()) {
    case 1: case 2: return L"Unlocked. Go back to the Home menu, then save in the game to keep it";
    case -1: return L"Load your save first, then try again (a new game: save it, then load it)";
    case -2: return L"Nothing was changed: the saves could not be copied (see run.log)";
    }
    return kUnlockHelp;
}

static void change(int dir)
{
    Row& r = s_tabs[s_tab].rows[s_sel];
    if (r.disabled) return;
    if (r.kind == R_KEY) { if (dir == 0) s_capture = true; return; }
    if (r.kind == R_ACTION) {
        if (dir == 0 && r.id == ID_RESETKEYS) { for (auto& k : s_keys) k.vk = k.def; keys_save(); }
        if (dir == 0 && r.id == ID_HDMAKE) hd_start();
        if (dir == 0 && r.id == ID_UNLOCK) {   /* asks once more, then the game's thread does it */
            if (s_unlock_sure) diva_unlock_all();
            s_unlock_sure = !s_unlock_sure;
        }
        if (dir == 0 && r.id == ID_MODSDIR) open_folder(mods_root());
        if (dir == 0 && r.id == ID_DLCDIR) open_folder(ini_dir() + L"\\dlc");
        if (dir == 0 && r.id == ID_EDITSDIR) open_folder(ini_dir() + L"\\edits");
        if (dir == 0 && r.id == ID_SHOTSDIR) open_folder(ini_dir() + L"\\screenshots");
        if (dir == 0 && r.id == ID_PHOTOSDIR) open_folder(ini_dir() + L"\\photos");
        if (dir == 0 && r.id == ID_BACKUPSDIR) open_folder(backups_root());
        if (dir == 0 && r.id == ID_PICK) { s_pick_result = r.key; close_menu("row chosen"); }
        return;
    }
    if (r.choices.empty()) {
        int v = *r.value + (dir ? dir : 1) * r.step;
        *r.value = v < 0 ? 0 : v > 100 ? 100 : v;
    } else {
        const int n = (int)r.choices.size();
        *r.value = ((*r.value + (dir ? dir : 1)) % n + n) % n;
    }
    if (r.id == ID_MODE || r.id == ID_SIZE || r.id == ID_ASPECT) { apply_runtime(); apply_display(s_game); }
    if (r.id == ID_HD) hd_apply();
    if (r.id == ID_RES) rsx_d3d12_set_render_height(_wtoi(diva_render_heights[s_opt.res]));
    if (r.id == ID_RESTORE) {
        const std::wstring ask = backups_root() + L"\\restore.txt";
        DeleteFileW(ask.c_str());
        if (s_restore)
            if (FILE* f = _wfopen(ask.c_str(), L"wb")) { fprintf(f, "%ls", s_backups[s_restore - 1].c_str()); fclose(f); }
        return;
    }
    if (r.id == ID_MOD) {                   /* rename the folder: '_' in front = off */
        const size_t i = (size_t)r.key;
        const std::wstring want = (*r.value ? L"" : L"_") + s_mod_labels[i];
        if (want != s_mod_dirs[i]) {
            const std::wstring from = mods_root() + L"\\" + s_mod_dirs[i], to = mods_root() + L"\\" + want;
            if (MoveFileW(from.c_str(), to.c_str())) s_mod_dirs[i] = want;
            else *r.value = !*r.value;     /* in use (a file the game has open) or a name clash */
        }
        return;
    }
    apply_runtime();
    if (r.id == ID_RATE || r.id == ID_VSYNC)   /* after apply_runtime: 120 fps depends on VSync */
        diva_request_fps(s_opt.fps60 == 2 ? 120 : s_opt.fps60 ? 60 : 30);
    save_all();
}

static void select_tab(int t)
{
    const int n = (int)s_tabs.size();
    t = (t % n + n) % n;
    if (t == s_tab) return;
    s_tab = t; s_sel = 0; s_scroll = 0; s_capture = false; s_unlock_sure = false;
    s_tab_t0 = now_ms();
}

static void move_sel(int d)
{
    const int n = (int)s_tabs[s_tab].rows.size();
    s_sel = (s_sel + d + n) % n;
    s_unlock_sure = false;
}

/* ------------------------------------------------------------------------
 * Drawing
 * ---------------------------------------------------------------------- */

static Color col(int a, int r, int g, int b, float k = 1.0f)
{
    int A = (int)(a * k); if (A < 0) A = 0; if (A > 255) A = 255;
    return Color((BYTE)A, (BYTE)r, (BYTE)g, (BYTE)b);
}
static double ease_out(double t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return 1 - pow(1 - t, 3); }
static double ease_in(double t)  { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * t; }

/* The four PlayStation shapes, drawn rather than taken from a font. */
static void draw_glyph(Graphics& g, int kind, float cx, float cy, float r, float k, bool disc)
{
    if (disc) { SolidBrush bg(col(255, 27, 34, 41, k)); g.FillEllipse(&bg, cx - r, cy - r, 2 * r, 2 * r); }
    if (disc && kind < 4 && diva_button_icons_xbox()) {   /* a button to press, not a decoration */
        static const wchar_t* const l[4] = { L"Y", L"B", L"A", L"X" };
        const Color c[4] = { col(255, 255, 200, 40, k), col(255, 255, 77, 94, k), col(255, 100, 210, 90, k), col(255, 90, 169, 255, k) };
        FontFamily ff(L"Segoe UI"); Font f(&ff, r * 1.3f, FontStyleBold, UnitPixel);
        StringFormat m; m.SetAlignment(StringAlignmentCenter); m.SetLineAlignment(StringAlignmentCenter);
        SolidBrush b(c[kind]);
        g.DrawString(l[kind], -1, &f, RectF(cx - 2 * r, cy - 2 * r, 4 * r, 4 * r), &m, &b);
        return;
    }
    const float s = r * 0.52f;
    const float w = r * 0.17f;
    switch (kind) {
    case 0: { Pen p(col(255, 61, 220, 132, k), w);
              PointF t[3] = { PointF(cx, cy - s), PointF(cx + s * 0.95f, cy + s * 0.7f), PointF(cx - s * 0.95f, cy + s * 0.7f) };
              g.DrawPolygon(&p, t, 3); break; }
    case 1: { Pen p(col(255, 255, 77, 94, k), w); g.DrawEllipse(&p, cx - s, cy - s, 2 * s, 2 * s); break; }
    case 2: { Pen p(col(255, 90, 169, 255, k), w);
              g.DrawLine(&p, cx - s * .8f, cy - s * .8f, cx + s * .8f, cy + s * .8f);
              g.DrawLine(&p, cx + s * .8f, cy - s * .8f, cx - s * .8f, cy + s * .8f); break; }
    case 4: { Pen p(col(255, 255, 214, 61, k), w);   /* a diamond: Mods */
              PointF d[4] = { PointF(cx, cy - s), PointF(cx + s, cy), PointF(cx, cy + s), PointF(cx - s, cy) };
              g.DrawPolygon(&p, d, 4); break; }
    default: { Pen p(col(255, 255, 122, 217, k), w); g.DrawRectangle(&p, cx - s * .8f, cy - s * .8f, s * 1.6f, s * 1.6f); break; }
    }
}

static void slant(GraphicsPath& p, float x, float y, float w, float h)
{
    const float o = h * 0.2126f / 2;       /* skewX(-12deg) */
    PointF pt[4] = { PointF(x + o, y), PointF(x + w + o, y), PointF(x + w - o, y + h), PointF(x - o, y + h) };
    p.AddPolygon(pt, 4);
}

struct Layer { HDC dc = 0; HBITMAP bmp = 0; void* bits = nullptr; int w = 0, h = 0; };
static Layer s_menu_layer, s_fps_layer;

static bool layer_size(Layer& L, int w, int h)
{
    if (L.w == w && L.h == h && L.bmp) return true;
    if (L.bmp) { DeleteObject(L.bmp); L.bmp = 0; }
    if (!L.dc) L.dc = CreateCompatibleDC(NULL);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    L.bmp = CreateDIBSection(L.dc, &bi, DIB_RGB_COLORS, &L.bits, NULL, 0);
    if (!L.bmp) return false;
    SelectObject(L.dc, L.bmp);
    L.w = w; L.h = h;
    return true;
}

static void layer_show(HWND hw, Layer& L, int x, int y)
{
    POINT dst = { x, y }, src = { 0, 0 };
    SIZE sz = { L.w, L.h };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(hw, NULL, &dst, &sz, L.dc, &src, 0, &bf, ULW_ALPHA);
}

/* Hit-test boxes of the last frame (mouse). */
struct Hit { RectF r; int kind; int idx; };   /* kind 0 = tab, 1 = row, 3 = ◀, 4 = ▶ */
static std::vector<Hit> s_hits;
static RectF s_panel_rect;

static void draw_menu(int W, int H, double t)
{
    if (!layer_size(s_menu_layer, W, H)) return;
    /* Window size only matters in windowed mode: greyed in fullscreen. */
    for (Tab& tb : s_tabs)
        for (Row& rw : tb.rows)
            if (rw.id == ID_SIZE) rw.disabled = s_opt.fullscreen != 0;
    memset(s_menu_layer.bits, 0, (size_t)W * H * 4);
    Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)s_menu_layer.bits);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);

    const float k = (float)H / 720.0f;          /* layout unit: 720p pixels */
    double slide, alpha;
    if (s_closing) { const double e = ease_in((t - s_anim_t0) / 280.0); slide = e; alpha = 1 - e; }
    else { const double e = ease_out((t - s_anim_t0) / 380.0); slide = 1 - e; alpha = e; }

    const float pw = W * 0.48f;
    const float px = W - pw + (float)(slide * pw);
    const float a = (float)alpha;
    s_hits.clear();
    s_panel_rect = RectF(px, 0, pw, (REAL)H);

    /* Panel: transparent on its left edge, dark behind the text. */
    {
        LinearGradientBrush br(PointF(px - 1, 0), PointF(px + pw + 1, 0), col(0, 8, 16, 22), col(242, 8, 16, 22, a));
        Color cs[3] = { col(0, 8, 16, 22), col(224, 8, 16, 22, a), col(242, 8, 16, 22, a) };
        REAL pos[3] = { 0.0f, 0.14f, 1.0f };
        br.SetInterpolationColors(cs, pos, 3);
        g.FillRectangle(&br, px, 0.0f, pw, (REAL)H);
    }

    FontFamily ff(L"Segoe UI");
    const float x0 = px + 62 * k, x1 = px + pw - 30 * k;

    /* Title */
    {
        Font f(&ff, 27 * k, FontStyleBoldItalic, UnitPixel);
        SolidBrush w(col(255, 255, 255, 255, a)), m(col(255, 57, 197, 187, a));
        g.DrawString(s_pick ? s_pick_title.c_str() : L"OPTIONS", -1, &f, PointF(x0 + 10 * k, 26 * k), &w);
        RectF bb; g.MeasureString(L"OPTIONS ", -1, &f, PointF(0, 0), &bb);
        if (!s_pick) g.DrawString(L"F2nd", -1, &f, PointF(x0 + 10 * k + bb.Width, 26 * k), &m);
    }

    /* Tabs: L [tabs] R */
    if (!s_pick) {
        Font f(&ff, 12 * k, FontStyleRegular, UnitPixel);
        Font fb(&ff, 12 * k, FontStyleBold, UnitPixel);
        float x = x0 + 10 * k; const float y = 74 * k, h = 24 * k;
        auto box = [&](const wchar_t* s) {
            RectF bb; g.MeasureString(s, -1, &fb, PointF(0, 0), &bb);
            SolidBrush b(col(255, 42, 55, 64, a)), tx(col(255, 255, 255, 255, a));
            g.FillRectangle(&b, x, y + 2 * k, bb.Width + 6 * k, h - 4 * k);
            g.DrawString(s, -1, &fb, PointF(x + 3 * k, y + (h - bb.Height) / 2), &tx);
            x += bb.Width + 12 * k;
        };
        box(L"L");
        for (int i = 0; i < (int)s_tabs.size(); i++) {
            const bool on = i == s_tab;
            Font& fo = on ? fb : f;
            RectF bb; g.MeasureString(diva_tr(s_tabs[i].name), -1, &fo, PointF(0, 0), &bb);
            const float w = bb.Width + 34 * k;
            GraphicsPath p; const float r = h / 2;
            p.AddArc(x, y, h, h, 90, 180); p.AddArc(x + w - h, y, h, h, 270, 180); p.CloseFigure();
            SolidBrush bg(on ? col(255, 255, 255, 255, a) : col(20, 255, 255, 255, a));
            g.FillPath(&bg, &p);
            draw_glyph(g, s_tabs[i].glyph, x + 15 * k, y + r, 8 * k, a, false);
            SolidBrush tx(on ? col(255, 11, 26, 32, a) : col(255, 159, 182, 191, a));
            g.DrawString(diva_tr(s_tabs[i].name), -1, &fo, PointF(x + 25 * k, y + (h - bb.Height) / 2), &tx);
            s_hits.push_back({ RectF(x, y, w, h), 0, i });
            x += w + 6 * k;
        }
        box(L"R");
    }

    /* Rows */
    const Tab& tab = s_tabs[s_tab];
    const float ly0 = 116 * k, rh = 38 * k, gap = 7 * k;
    const float lbottom = H - 92 * k;
    const int fit = (int)((lbottom - ly0 + gap) / (rh + gap));
    if (s_sel < s_scroll) s_scroll = s_sel;
    if (s_sel >= s_scroll + fit) s_scroll = s_sel - fit + 1;
    {
        Font f(&ff, 14 * k, FontStyleRegular, UnitPixel);
        Font fb(&ff, 14 * k, FontStyleBold, UnitPixel);
        StringFormat sf; sf.SetLineAlignment(StringAlignmentCenter); sf.SetTrimming(StringTrimmingEllipsisCharacter);
        sf.SetFormatFlags(StringFormatFlagsNoWrap);
        StringFormat sr; sr.SetLineAlignment(StringAlignmentCenter); sr.SetAlignment(StringAlignmentFar);
        sr.SetFormatFlags(StringFormatFlagsNoWrap);
        const bool entering = !s_closing && t - s_anim_t0 < 900;
        for (int i = s_scroll; i < (int)tab.rows.size() && i < s_scroll + fit; i++) {
            const Row& r = tab.rows[i];
            const int vi = i - s_scroll;
            /* row entrance: from the right, one after the other */
            double re = 1.0;
            if (entering) re = ease_out((t - s_anim_t0 - 100 - vi * 45) / 360.0);
            if (t - s_tab_t0 < 900) { const double te = ease_out((t - s_tab_t0 - vi * 35) / 360.0); if (te < re) re = te; }
            const float ra = a * (float)re;
            if (ra <= 0.01f) continue;
            const bool on = i == s_sel;
            const float dx = (float)((1 - re) * 90 * k) - (on ? 18 * k : 0);
            const float x = x0 + 22 * k + dx, y = ly0 + vi * (rh + gap), w = x1 - x0 - 22 * k;
            GraphicsPath p; slant(p, x, y, w, rh);
            /* The HD gauge row keeps a dark background once started, so its fill shows. */
            const bool gauge = r.id == ID_HDMAKE && hd_job().state != HD_IDLE;
            if (on && gauge) {
                SolidBrush b(col(235, 14, 34, 42, ra));
                g.FillPath(&b, &p);
            } else if (on) {
                LinearGradientBrush br(PointF(x, 0), PointF(x + w, 0), col(255, 57, 197, 187, ra), col(190, 42, 163, 155, ra));
                Color cs[3] = { col(255, 57, 197, 187, ra), col(255, 42, 163, 155, ra), col(190, 42, 163, 155, ra) };
                REAL pos[3] = { 0, 0.7f, 1 };
                br.SetInterpolationColors(cs, pos, 3);
                g.FillPath(&br, &p);
                Pen pen(col(255, 255, 255, 255, ra), 2 * k);
                g.DrawPath(&pen, &p);
            } else {
                SolidBrush b(col(16, 255, 255, 255, ra));
                g.FillPath(&b, &p);
            }
            /* Make HD textures: the row fills up like a gauge while it runs. */
            if (r.id == ID_HDMAKE) {
                const HdJob j = hd_job();
                if (j.state != HD_IDLE) {
                    const float f = (float)(j.state == HD_FAILED ? j.frac : j.frac < 0.02 ? 0.02 : j.frac);
                    g.SetClip(RectF(x - rh, y, (w + rh) * f, rh));
                    const int fa = on ? 255 : 150;
                    const Color c0 = j.state == HD_FAILED ? col(fa, 214, 72, 120, ra) : col(fa, 57, 197, 187, ra);
                    const Color c1 = j.state == HD_FAILED ? col(fa, 160, 48, 90, ra) : col(fa, 30, 140, 160, ra);
                    LinearGradientBrush gb(PointF(x, 0), PointF(x + w, 0), c0, c1);
                    g.FillPath(&gb, &p);
                    g.ResetClip();
                    if (on) { Pen pen(col(255, 255, 255, 255, ra), 2 * k); g.DrawPath(&pen, &p); }
                }
            }
            const float dim = r.disabled ? 0.45f : 1.0f;
            SolidBrush tx(col(255, 255, 255, 255, ra * dim));
            std::wstring val = row_value(r);
            if (on && s_capture && r.kind == R_KEY) val = diva_tr(L"Press a key...");
            RectF vb; g.MeasureString(val.c_str(), -1, on ? &fb : &f, PointF(0, 0), &vb);
            /* Every choice row shows its arrows (dimmer when not selected), so a
             * click on one changes that row at once. */
            const float arrows = (r.kind == R_CHOICE && !r.disabled) ? 22 * k : 0;
            const float vw = vb.Width + 2 * arrows;
            float lx = x + 20 * k;
            if (r.kind == R_KEY && s_keys[r.key].glyph >= 0) {
                draw_glyph(g, s_keys[r.key].glyph, lx + 8 * k, y + rh / 2, 10 * k, ra, false);
                lx += 24 * k;
            }
            const wchar_t* label = r.id == ID_MOD || r.id == ID_PICK ? r.label : diva_tr(r.label);
            RectF lr(lx, y, x + w - 20 * k - vw - 16 * k - lx, rh);
            g.DrawString(label, -1, on ? &fb : &f, lr, &sf, &tx);
            if (r.restart) {   /* after the label: this one waits for the next start */
                RectF lb; g.MeasureString(label, -1, on ? &fb : &f, PointF(0, 0), &lb);
                Font ft(&ff, 9.5f * k, FontStyleBold, UnitPixel);
                RectF tb; g.MeasureString(diva_tr(L"RESTART"), -1, &ft, PointF(0, 0), &tb);
                const float pw = tb.Width + 6 * k, ph = tb.Height + 1 * k;
                const float px = lx + lb.Width + 4 * k, py = y + (rh - ph) / 2;
                if (px + pw < lr.X + lr.Width) {
                    SolidBrush pb(col(230, 240, 170, 60, ra));
                    g.FillRectangle(&pb, RectF(px, py, pw, ph));
                    SolidBrush pt(col(255, 40, 30, 20, ra));
                    g.DrawString(diva_tr(L"RESTART"), -1, &ft, PointF(px + 3 * k, py + 0.5f * k), &pt);
                }
            }
            RectF vr(x + w - 20 * k - vw, y, vw, rh);
            if (arrows > 0) {
                Font fa(&ff, 11 * k, FontStyleRegular, UnitPixel);
                SolidBrush ta(col(255, 255, 255, 255, ra * (on ? 1.0f : 0.4f)));
                const RectF la(vr.X, y, arrows, rh), rr(vr.X + vr.Width - arrows + 6 * k, y, arrows, rh);
                g.DrawString(L"◀", -1, &fa, la, &sf, &ta);
                g.DrawString(L"▶", -1, &fa, rr, &sf, &ta);
                /* Click boxes a little wider than the glyphs, before the row's own
                 * box so they are found first. */
                s_hits.push_back({ RectF(la.X - 10 * k, y, la.Width + 14 * k, rh), 3, i });
                s_hits.push_back({ RectF(rr.X - 4 * k, y, rr.Width + 14 * k, rh), 4, i });
                vr = RectF(vr.X + arrows, y, vb.Width, rh);
            }
            g.DrawString(val.c_str(), -1, on ? &fb : &f, vr, &sr, &tx);
            if (r.id == ID_HDMAKE) {
                const HdJob j = hd_job();
                if (j.state == HD_RUNNING) {
                    wchar_t pc[16]; swprintf(pc, 16, L"%d%%", (int)(j.frac * 100));
                    Font fp(&ff, 12 * k, FontStyleBoldItalic, UnitPixel);
                    RectF pr(vr.X - 70 * k, y, 60 * k, rh);
                    g.DrawString(pc, -1, &fp, pr, &sr, &tx);
                }
            }
            s_hits.push_back({ RectF(x, y, w, rh), 1, i });
        }
        /* scroll hints */
        if (s_scroll > 0 || s_scroll + fit < (int)tab.rows.size()) {
            Font fs(&ff, 10 * k, FontStyleRegular, UnitPixel);
            SolidBrush hb(col(255, 169, 195, 200, a));
            if (s_scroll > 0) g.DrawString(L"▲", -1, &fs, PointF(x1 - 14 * k, ly0 - 16 * k), &hb);
            if (s_scroll + fit < (int)tab.rows.size()) g.DrawString(L"▼", -1, &fs, PointF(x1 - 14 * k, lbottom - 4 * k), &hb);
        }
    }

    /* Help line and controls */
    {
        Font f(&ff, 11.5f * k, FontStyleRegular, UnitPixel);
        SolidBrush hb(col(255, 169, 195, 200, a));
        const Row& r = tab.rows[s_sel];
        const RectF hr(x0 + 10 * k, lbottom + 8 * k, x1 - x0 - 10 * k, 40 * k);   /* two lines */
        if (r.id == ID_HDMAKE) {
            const HdJob j = hd_job();
            std::wstring h;
            if (j.state == HD_RUNNING) {
                h = L"Enlarging the menus, notes and text 2x on the graphics card";
                const std::wstring eta = hd_eta(j);
                if (!eta.empty()) h += L" - " + eta;
            } else if (j.state == HD_DONE) h = L"Ready and in use. New screens show them at once";
            else if (j.state == HD_FAILED) h = j.error[0] ? j.error : L"The tool stopped";
            else if (r.disabled) h = diva_tr(L"Coming in a later version");
            else h = L"Enlarges the menus, notes and text 2x on your graphics card (about 12 minutes, once)";
            g.DrawString(h.c_str(), -1, &f, hr, nullptr, &hb);
        } else if (r.id == ID_SIZE && r.disabled) {
            g.DrawString(diva_tr(L"Used in windowed mode (fullscreen fills the screen)"), -1, &f, hr, nullptr, &hb);
        } else if (r.help) g.DrawString(diva_tr(r.id == ID_UNLOCK ? unlock_help() : r.help), -1, &f, hr, nullptr, &hb);
        Font fc(&ff, 12 * k, FontStyleRegular, UnitPixel);
        SolidBrush cb(col(255, 204, 238, 238, a));
        float x = x0 + 10 * k; const float y = H - 40 * k;
        auto item = [&](int glyph, const wchar_t* s) {
            s = diva_tr(s);
            if (glyph >= 0) { draw_glyph(g, glyph, x + 10 * k, y + 9 * k, 10 * k, a, true); x += 24 * k; }
            RectF bb; g.MeasureString(s, -1, &fc, PointF(0, 0), &bb);
            g.DrawString(s, -1, &fc, PointF(x, y), &cb);
            x += bb.Width + 14 * k;
        };
        item(2, L"Confirm"); item(1, L"Back"); if (s_pick) return; item(-1, L"◀ ▶ Change"); item(-1, L"L / R Tabs"); item(-1, L"F1 / Select Close");
    }
}

static std::wstring text_shown(const std::wstring& s)
{
    return s_text_req.panels & 0x20000000 ? std::wstring(s.size(), L'\u2022') : s;   /* a password */
}

static void draw_text(int W, int H, double t)
{
    if (!layer_size(s_menu_layer, W, H)) return;
    memset(s_menu_layer.bits, 0, (size_t)W * H * 4);
    Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)s_menu_layer.bits);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const double e = ease_out((t - s_anim_t0) / 280.0);
    const float a = (float)(s_closing ? 1 - e : e);
    const float k = std::min(H / 720.0f, W / 800.0f);
    const float w = 700 * k, h = 430 * k, x = (W - w) / 2, y = (H - h) / 2 + (1 - a) * 30 * k;
    s_hits.clear();
    s_panel_rect = RectF(x, y, w, h);
    SolidBrush dim(col(110, 0, 0, 0, a)), panel(col(242, 8, 16, 22, a)), white(col(255, 255, 255, 255, a)),
               teal(col(255, 57, 197, 187, a)), grey(col(255, 169, 195, 200, a)), cell(col(20, 255, 255, 255, a)),
               key(col(255, 42, 55, 64, a)), dark(col(255, 11, 26, 32, a));
    g.FillRectangle(&dim, 0, 0, W, H);
    g.FillRectangle(&panel, s_panel_rect);
    g.FillRectangle(&teal, x, y, w, 3 * k);

    FontFamily ff(L"Segoe UI");
    Font ft(&ff, 17 * k, FontStyleBold, UnitPixel), fs(&ff, 12 * k, FontStyleRegular, UnitPixel),
         fb(&ff, 12 * k, FontStyleBold, UnitPixel), fe(&ff, 20 * k, FontStyleRegular, UnitPixel);
    StringFormat one; one.SetFormatFlags(StringFormatFlagsNoWrap); one.SetTrimming(StringTrimmingEllipsisCharacter);
    StringFormat mid; mid.SetAlignment(StringAlignmentCenter); mid.SetLineAlignment(StringAlignmentCenter);
    mid.SetFormatFlags(StringFormatFlagsNoWrap);
    StringFormat raw(StringFormat::GenericTypographic());
    raw.SetFormatFlags(raw.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
    const float x0 = x + 28 * k, iw = w - 56 * k;

    /* What is asked, and how many letters are left */
    wchar_t n[32]; swprintf(n, 32, L"%zu / %zu", s_entry.text.size(), s_entry.limit);
    RectF nb; g.MeasureString(n, -1, &fs, PointF(0, 0), &nb);
    g.DrawString((const wchar_t*)s_text_req.message, -1, &ft, RectF(x0, y + 16 * k, iw - nb.Width - 8 * k, 26 * k), &one, &white);
    g.DrawString(n, -1, &fs, PointF(x0 + iw - nb.Width, y + 21 * k), &grey);

    /* The text: it slides so that the caret is always seen */
    const RectF box(x0, y + 50 * k, iw, 40 * k);
    g.FillRectangle(&cell, box);
    g.FillRectangle(&teal, box.X, box.Y + box.Height - 2 * k, box.Width, 2 * k);
    const std::wstring all = text_shown(s_entry.text), before = text_shown(s_entry.text.substr(0, s_entry.caret));
    RectF bb(0, 0, 0, 0);
    if (!before.empty()) g.MeasureString(before.c_str(), -1, &fe, PointF(0, 0), &raw, &bb);
    const float room = iw - 24 * k, shift = std::max(0.0f, bb.Width - room);
    const float tx = box.X + 12 * k - shift, ty = box.Y + 6 * k;
    g.SetClip(RectF(box.X + 10 * k, box.Y, iw - 20 * k, box.Height));
    g.DrawString(all.c_str(), -1, &fe, PointF(tx, ty), &raw, &white);
    if ((int)(t / 500) % 2 == 0) g.FillRectangle(&teal, tx + bb.Width, ty, 2 * k, 27 * k);
    g.ResetClip();
    s_caret_at = PointF(tx + bb.Width, ty);

    /* Pages: L [abc] [ABC] ... R */
    float px = x0; const float py = y + 104 * k, ph = 24 * k;
    auto tab = [&](const std::wstring& s, bool on, int page) {
        RectF b; g.MeasureString(s.c_str(), -1, &fb, PointF(0, 0), &b);
        const RectF r(px, py, b.Width + 14 * k, ph);
        g.FillRectangle(on ? &white : page < 0 ? &key : &cell, r);
        g.DrawString(s.c_str(), -1, &fb, r, &mid, on ? &dark : page < 0 ? &white : &grey);
        if (page >= 0) s_hits.push_back({ r, 0, page });
        px += r.Width + 6 * k;
    };
    tab(L"L", false, -1);
    for (int i = 0; i < (int)s_pages.size(); i++)
        tab(i < 2 ? s_pages[i].substr(20, 1) + s_pages[i].substr(34, 1) + s_pages[i].substr(32, 1) : s_pages[i].substr(i == 2 ? 10 : 0, 3), i == s_page, i);
    tab(L"R", false, -1);

    /* The letters */
    const float cw = iw / TEXT_COLS, ch = 50 * k, gy = y + 140 * k;
    for (int i = 0; i < (int)s_pages[s_page].size(); i++) {
        const RectF r(x0 + i % TEXT_COLS * cw + 2 * k, gy + i / TEXT_COLS * ch + 2 * k, cw - 4 * k, ch - 4 * k);
        const bool on = s_grid && i == s_cell;
        g.FillRectangle(on ? &teal : &cell, r);
        if (on) { Pen pen(col(255, 255, 255, 255, a), 2 * k); g.DrawRectangle(&pen, r); }
        const wchar_t c[2] = { s_pages[s_page][i], 0 };
        g.DrawString(c, -1, &fe, r, &mid, &white);
        s_hits.push_back({ r, 1, i });
    }

    /* Buttons, clickable too; smaller where a language needs more room */
    const struct { int glyph; const wchar_t *key, *what; int act; } hints[] = {
        { 3, nullptr, L"Delete", 5 }, { 0, nullptr, L"Space", 6 }, { -1, diva_button_icons_xbox() ? L"LT / RT" : L"L2 / R2", L"\u25C0 \u25B6", -1 },
        { -1, L"START", L"OK", 7 }, { 1, nullptr, L"Back", 8 } };
    float size = 12 * k, wide;
    for (int pass = 0; pass < 2; pass++) {
        Font f(&ff, size, FontStyleRegular, UnitPixel), fk(&ff, size, FontStyleBold, UnitPixel);
        float hx = x0; const float hy = y + h - 44 * k, hh = 24 * k;
        for (const auto& i : hints) {
            const float from = hx;
            if (i.glyph >= 0) { if (pass) draw_glyph(g, i.glyph, hx + 10 * k, hy + hh / 2, 10 * k, a, true); hx += 24 * k; }
            else {
                RectF b; g.MeasureString(i.key, -1, &fk, PointF(0, 0), &b);
                const RectF r(hx, hy + 2 * k, b.Width + 6 * k, hh - 4 * k);
                if (pass) { g.FillRectangle(&key, r); g.DrawString(i.key, -1, &fk, r, &mid, &white); }
                hx += r.Width + 4 * k;
            }
            RectF b; g.MeasureString(diva_tr(i.what), -1, &f, PointF(0, 0), &b);
            if (pass) {
                g.DrawString(diva_tr(i.what), -1, &f, PointF(hx, hy + (hh - b.Height) / 2), &white);
                if (i.act >= 0) s_hits.push_back({ RectF(from, hy, hx + b.Width - from, hh), i.act, 0 });
            }
            hx += b.Width + 16 * k;
        }
        wide = hx - 16 * k - x0;
        if (!pass && wide > iw) size *= iw / wide * 0.96f;
    }
}

static void draw_fps(int* w, int* h, float k)
{
    wchar_t s[32];
    if (g_ps3_paused) swprintf(s, 32, L"%ls", diva_tr(L"PAUSED"));
    else swprintf(s, 32, L"%.0f FPS", (double)g_rsx_fps);
    static int trace = -1;   /* DIVA_FPS_TRACE=1: log what the counter shows */
    if (trace < 0) trace = getenv("DIVA_FPS_TRACE") ? 1 : 0;
    if (trace) fprintf(stderr, "[fps counter] %llu ms: %ls\n", (unsigned long long)GetTickCount64(), s);
    const int W = (int)(92 * k), H = (int)(26 * k);
    if (!layer_size(s_fps_layer, W, H)) return;
    memset(s_fps_layer.bits, 0, (size_t)W * H * 4);
    Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)s_fps_layer.bits);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    GraphicsPath p; const float r = H / 2.0f - 1;
    p.AddArc(1.0f, 1.0f, 2 * r, 2 * r, 90, 180); p.AddArc(W - 1 - 2 * r, 1.0f, 2 * r, 2 * r, 270, 180); p.CloseFigure();
    SolidBrush bg(col(200, 8, 16, 22)); g.FillPath(&bg, &p);
    FontFamily ff(L"Segoe UI");
    Font f(&ff, 13 * k, FontStyleBold, UnitPixel);
    StringFormat sf; sf.SetAlignment(StringAlignmentCenter); sf.SetLineAlignment(StringAlignmentCenter);
    SolidBrush tx(col(255, 57, 197, 187));
    g.DrawString(s, -1, &f, RectF(0, 0, (REAL)W, (REAL)H), &sf, &tx);
    *w = W; *h = H;
}

/* The HD textures badge over the game, top-left (under the FPS counter):
 * the same dark pill, a turquoise gauge, the percent and the time left. */
static Layer s_hd_layer;
static void draw_hd_badge(const HdJob& j, int* w, int* h, float k)
{
    std::wstring txt;
    if (j.state == HD_RUNNING) {
        wchar_t b[64]; swprintf(b, 64, L"%d%%", (int)(j.frac * 100));
        txt = b;
        const double left = j.frac >= 0.12 ? (now_ms() - j.t0) / j.frac * (1 - j.frac) / 60000.0 : -1;
        if (left >= 1) { swprintf(b, 64, L" \u00B7 %d min", (int)(left + 0.5)); txt += b; }
    } else if (j.state == HD_DONE) txt = L"textures ready \u2713";
    else txt = L"textures failed (F1)";
    const bool bar = j.state == HD_RUNNING;
    FontFamily ff(L"Segoe UI");
    Font fb(&ff, 13 * k, FontStyleBoldItalic, UnitPixel);
    Font f(&ff, 12.5f * k, FontStyleRegular, UnitPixel);
    const int H = (int)(26 * k);
    float tw;
    { Bitmap m(1, 1); Graphics gm(&m); RectF bb; gm.MeasureString(txt.c_str(), -1, &f, PointF(0, 0), &bb); tw = bb.Width; }
    const float barw = bar ? 92 * k : 0;
    const int W = (int)(12 * k + 26 * k + (bar ? barw + 8 * k : 0) + tw + 12 * k);
    if (!layer_size(s_hd_layer, W, H)) return;
    memset(s_hd_layer.bits, 0, (size_t)W * H * 4);
    Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)s_hd_layer.bits);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    GraphicsPath p; const float r = H / 2.0f - 1;
    p.AddArc(1.0f, 1.0f, 2 * r, 2 * r, 90, 180); p.AddArc(W - 1 - 2 * r, 1.0f, 2 * r, 2 * r, 270, 180); p.CloseFigure();
    SolidBrush bg(col(200, 8, 16, 22)); g.FillPath(&bg, &p);
    StringFormat sf; sf.SetLineAlignment(StringAlignmentCenter);
    float x = 12 * k;
    SolidBrush teal(col(255, 57, 197, 187)), pink(col(255, 214, 72, 120)), white(col(255, 255, 255, 255));
    g.DrawString(L"HD", -1, &fb, RectF(x, 0, 26 * k, (REAL)H), &sf, j.state == HD_FAILED ? &pink : &teal);
    x += 26 * k;
    if (bar) {
        /* slanted segments, like the menu rows */
        const int segs = 10;
        const float sw = barw / segs, sh = 9 * k, sy = (H - sh) / 2;
        for (int i = 0; i < segs; i++) {
            GraphicsPath sp; slant(sp, x + i * sw + 1.5f * k, sy, sw - 2.5f * k, sh);
            const float fill = (float)(j.frac * segs - i);
            SolidBrush sb(fill >= 1 ? col(255, 57, 197, 187) : fill > 0 ? col(150, 57, 197, 187) : col(40, 255, 255, 255));
            g.FillPath(&sb, &sp);
        }
        x += barw + 8 * k;
    }
    g.DrawString(txt.c_str(), -1, &f, RectF(x, 0, tw + 4 * k, (REAL)H), &sf, &white);
    *w = W; *h = H;
}

/* ------------------------------------------------------------------------
 * Windows and the thread
 * ---------------------------------------------------------------------- */

/* Remember where the windowed game window is (WindowX / WindowY in
 * settings.ini, read back at the next start): saved once it has stayed put
 * for a second, so a drag does not write the file at every step. Fullscreen
 * and minimized windows are not tracked, but a switch between windowed and
 * fullscreen is saved (Fullscreen). */
static void track_window_pos(double t)
{
    static double next = 0, moved_at = -1;
    static RECT seen = { 0, 0, 0, 0 }, saved = { INT_MIN, INT_MIN, 0, 0 };
    static int fs_seen = -1;
    if (t < next) return;
    next = t + 250;
    /* Fullscreen switched with F11 / Alt+Enter (not through this menu) is
     * kept for the next start too. */
    const int fs = (GetWindowLongPtrW(s_game, GWL_STYLE) & WS_POPUP) != 0;
    if (fs_seen >= 0 && fs != fs_seen) {
        s_opt.fullscreen = fs;
        WritePrivateProfileStringW(L"Options", L"Fullscreen", fs ? L"1" : L"0", s_ini);
    }
    fs_seen = fs;
    if (fs || IsIconic(s_game) || IsZoomed(s_game)) return;
    RECT r; if (!GetWindowRect(s_game, &r)) return;
    if (r.left != seen.left || r.top != seen.top) { seen = r; moved_at = t; return; }
    if (moved_at < 0 || t - moved_at < 1000) return;
    moved_at = -1;
    if (r.left == saved.left && r.top == saved.top) return;
    saved = r;
    wchar_t v[16];
    swprintf(v, 16, L"%ld", r.left); WritePrivateProfileStringW(L"Options", L"WindowX", v, s_ini);
    swprintf(v, 16, L"%ld", r.top);  WritePrivateProfileStringW(L"Options", L"WindowY", v, s_ini);
}

/* PS3_WINDOW_HIDDEN=1 (unattended tests): nothing of the port is shown. */
static bool hidden_run(void)
{
    static const char* e = getenv("PS3_WINDOW_HIDDEN");
    return e && *e && *e != '0';
}

static void open_menu(void)
{
    if (s_open && !s_closing) return;
    keys_load();
    diva_options_load(s_ini, &s_opt);
    s_opt.fullscreen = (GetWindowLongPtrW(s_game, GWL_STYLE) & WS_POPUP) != 0;
    s_open = true; s_closing = false; s_capture = false;
    s_anim_t0 = now_ms(); s_tab_t0 = -1e9;
    s_prev_btn = cellPad_menu_buttons();   /* a button already held does not act */
    g_pad_suppress = 1;
    BOOL fg = FALSE;
    if (!hidden_run()) {
        ShowWindow(s_menu, SW_SHOW);
        fg = SetForegroundWindow(s_menu);
        SetFocus(s_menu);
    }
    /* What a menu that opened but was not seen would need to be explained. */
    RECT cr = {}; GetClientRect(s_game, &cr);
    printf("[options] menu opened: game %ldx%ld visible=%d iconic=%d fullscreen=%d foreground=%d menu-visible=%d\n",
           cr.right, cr.bottom, IsWindowVisible(s_game) ? 1 : 0, IsIconic(s_game) ? 1 : 0,
           s_opt.fullscreen ? 1 : 0, fg ? 1 : 0, IsWindowVisible(s_menu) ? 1 : 0);
    fflush(stdout);
}

static void close_menu(const char* why)
{
    if (!s_open || s_closing) return;
    printf("[options] menu closed: %s\n", why);   /* which input closed it */
    fflush(stdout);
    s_closing = true; s_capture = false;
    s_anim_t0 = now_ms();
    save_all();
}

/* Menu thread: the tabs give way to the list, and come back once it is closed. */
static std::vector<Tab> s_own_tabs;
static int s_own_tab, s_own_sel;

static void pick_begin(void)
{
    Tab t{ L"", 0, {} };
    for (size_t i = 0; i < s_pick_rows.size(); i++)
        t.rows.push_back({ s_pick_rows[i].c_str(), R_ACTION, nullptr, {}, 0, (int)i, nullptr, false, ID_PICK });
    s_own_tabs.swap(s_tabs);
    s_tabs.assign(1, t);
    s_own_tab = s_tab; s_own_sel = s_sel;
    s_tab = 0; s_sel = s_pick_focus; s_scroll = 0;
    s_pick = true;
    open_menu();
}

static void pick_end(void)
{
    s_tabs.swap(s_own_tabs);
    s_tab = s_own_tab; s_sel = s_own_sel; s_scroll = 0;
    s_pick = false;
    SetEvent(s_pick_done);
}

/* Called on a game thread, which waits for the player. */
int diva_menu_pick(const wchar_t* title, const std::vector<std::wstring>& rows, int focus)
{
    if (!s_menu_ready || rows.empty()) return -2;
    s_pick_title = title; s_pick_rows = rows;
    s_pick_focus = focus; s_pick_result = -1;
    InterlockedExchange(&s_pick_req, 1);
    WaitForSingleObject(s_pick_done, INFINITE);
    return s_pick_result;
}

/* The game asks for a text (its own thread: it goes on, and polls for the answer). */
extern "C" int osk_native_available(void) { return s_menu_ready; }
extern "C" void osk_native_open(const OskNativeRequest* r)
{
    EnterCriticalSection(&s_text_cs);
    s_text_asked = *r;
    LeaveCriticalSection(&s_text_cs);
}
extern "C" void osk_native_close(uint64_t) {}      /* menu_thread sees that it is no longer open */
extern "C" void osk_native_confirm(uint64_t) {}

static void text_begin(void)
{
    s_entry.start((const wchar_t*)s_text_req.initial, s_text_req.limit, s_text_req.prohibit & 1);
    s_text = true;
    open_menu();
    s_pages = text_pages(s_opt.language ? lang_wide((const char*)g_langs[s_opt.language - 1].txt, g_langs[s_opt.language - 1].size) : L"");
    s_page = 0; s_cell = 10;
    s_grid = s_prev_btn != 0;       /* opened with a controller's button */
    s_text_vk = 0;
    osk_native_did_open(s_text_req.token);
}

static void text_end(bool ok)
{
    if (s_closing) return;
    osk_native_did_finish(s_text_req.token, ok ? 0 : 1, (const uint16_t*)s_entry.text.c_str(), (uint32_t)s_entry.text.size());
    close_menu(ok ? "text entered" : "text cancelled");
}

static void text_page(int p)
{
    s_page = (p + (int)s_pages.size()) % (int)s_pages.size();
    s_cell = std::min(s_cell, (int)s_pages[s_page].size() - 1);
}

static void text_type_cell(void) { s_entry.insert(s_pages[s_page][s_cell]); }

/* d-pad: round the edges; a page's last row may be short */
static void text_move(int dx, int dy)
{
    const int n = (int)s_pages[s_page].size(), rows = (n + TEXT_COLS - 1) / TEXT_COLS;
    const int x = (s_cell % TEXT_COLS + dx + TEXT_COLS) % TEXT_COLS, y = (s_cell / TEXT_COLS + dy + rows) % rows;
    s_cell = std::min(y * TEXT_COLS + x, n - 1);
}

static void text_paste(HWND hw)
{
    if (!OpenClipboard(hw)) return;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
        if (const wchar_t* s = (const wchar_t*)GlobalLock(h)) {
            for (; *s; s++) s_entry.insert(*s);
            GlobalUnlock(h);
        }
    CloseClipboard();
}

/* Keyboard and mouse while a text is written. False: the message is not for it. */
static bool text_msg(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_KEYDOWN: {
        /* The key that opened this, still held, neither types nor confirms. */
        if (!(lp & (1 << 30))) s_text_vk = (unsigned)wp;
        if (s_text_vk != wp || s_closing) return true;
        switch (wp) {
        case VK_RETURN: if (now_ms() - s_anim_t0 > 400) text_end(true); break;   /* not the press that opened it, passed on by key_hook */
        case VK_ESCAPE: text_end(false); break;
        case VK_BACK:   s_entry.back(); break;
        case VK_DELETE: s_entry.del(); break;
        case VK_LEFT:   s_entry.left(); break;
        case VK_RIGHT:  s_entry.right(); break;
        case VK_HOME:   s_entry.caret = 0; break;
        case VK_END:    s_entry.caret = s_entry.text.size(); break;
        }
        s_grid = false;
        return true;
    }
    case WM_CHAR:
        if (s_closing || ((lp & (1 << 30)) && !s_text_vk)) return true;
        if (wp == 0x16) text_paste(hw); else s_entry.insert((wchar_t)wp);
        return true;
    case WM_IME_STARTCOMPOSITION:    /* what an IME is composing shows where it will go */
        if (HIMC c = ImmGetContext(hw)) {
            COMPOSITIONFORM f = {}; f.dwStyle = CFS_POINT;
            f.ptCurrentPos = { (LONG)s_caret_at.X, (LONG)s_caret_at.Y };
            ImmSetCompositionWindow(c, &f);
            ImmReleaseContext(hw, c);
        }
        return false;
    case WM_LBUTTONDOWN:
        if (s_closing) return true;
        for (auto& h : s_hits) {
            if (!h.r.Contains((float)(short)LOWORD(lp), (float)(short)HIWORD(lp))) continue;
            if (h.kind == 0) text_page(h.idx);
            else if (h.kind == 1) { s_cell = h.idx; text_type_cell(); }
            else if (h.kind == 5) s_entry.back();
            else if (h.kind == 6) s_entry.insert(L' ');
            else text_end(h.kind == 7);
            break;
        }
        return true;
    case WM_RBUTTONDOWN: case WM_MOUSEWHEEL: return true;
    }
    return false;
}

static LRESULT CALLBACK menu_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    if (s_text && s_open) { if (text_msg(hw, msg, wp, lp)) return 0; if (msg == WM_SYSKEYDOWN) return DefWindowProcW(hw, msg, wp, lp); }
    switch (msg) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        if (!s_open || s_closing) return 0;
        const int vk = (int)wp;
        if (s_capture) {
            if (vk != VK_ESCAPE && vk != VK_F1 && !key_name(vk).empty()) {
                s_keys[s_tabs[s_tab].rows[s_sel].key].vk = vk;
                keys_save();
            }
            s_capture = false;
            return 0;
        }
        int cross = 0, circle = 0, l1 = 0, r1 = 0;
        for (auto& kb : s_keys) {
            if (!strcmp(kb.name, "cross")) cross = kb.vk;
            if (!strcmp(kb.name, "circle")) circle = kb.vk;
            if (!strcmp(kb.name, "l1")) l1 = kb.vk;
            if (!strcmp(kb.name, "r1")) r1 = kb.vk;
        }
        /* ZQSD on AZERTY, WASD on QWERTY: the physical keys, by scan code.
         * Checked before the pad bindings (cross is Z, L1 is Q by default). */
        const UINT sc = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
        if (vk == VK_ESCAPE || vk == VK_F1 || vk == VK_BACK || vk == circle) {
            char why[48]; snprintf(why, sizeof why, "key %s", key_name(vk).c_str());
            close_menu(why);
        }
        else if (vk == VK_UP || sc == 0x11) move_sel(-1);
        else if (vk == VK_DOWN || sc == 0x1F) move_sel(1);
        else if (vk == VK_LEFT || sc == 0x1E) change(-1);
        else if (vk == VK_RIGHT || sc == 0x20) change(1);
        else if (vk == VK_RETURN || vk == VK_SPACE || vk == cross) change(0);
        else if (vk == VK_PRIOR || vk == l1) select_tab(s_tab - 1);
        else if (vk == VK_NEXT || vk == VK_TAB || vk == r1) select_tab(s_tab + 1);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (s_open && !s_closing) move_sel(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1);
        return 0;
    case WM_LBUTTONDOWN: {
        if (!s_open || s_closing) return 0;
        const float mx = (float)(short)LOWORD(lp), my = (float)(short)HIWORD(lp);
        if (!s_panel_rect.Contains(mx, my)) { close_menu("click outside the panel"); return 0; }
        for (auto& h : s_hits) {
            if (!h.r.Contains(mx, my)) continue;
            if (h.kind == 0) select_tab(h.idx);
            else if (h.kind == 3 || h.kind == 4) { s_sel = h.idx; change(h.kind == 3 ? -1 : 1); }
            else if (h.kind == 1) {
                /* First click selects; a click on the selected row confirms
                 * (next value for a choice, the action, or a key capture). */
                if (s_sel != h.idx) s_sel = h.idx;
                else change(s_tabs[s_tab].rows[s_sel].kind == R_CHOICE ? 1 : 0);
            }
            break;
        }
        return 0;
    }
    case WM_RBUTTONDOWN:
        close_menu("right click");
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    }
    return DefWindowProcW(hw, msg, wp, lp);
}

static bool s_select_held;   /* Select's last state while the menu is closed */

static void pad_input(double t)
{
    const unsigned b = cellPad_menu_buttons();
    const unsigned pressed = b & ~s_prev_btn;
    s_prev_btn = b;
    if (s_capture) { if (pressed & B_CIRCLE) s_capture = false; return; }
    const unsigned dirs = B_UP | B_DOWN | B_LEFT | B_RIGHT | (s_text ? B_SQUARE | B_L2 | B_R2 : 0u);
    unsigned act = pressed;
    /* d-pad repeat: 400 ms, then every 90 ms */
    if (pressed & dirs) { s_rep_btn = pressed & dirs; s_rep_at = t + 400; }
    else if ((b & s_rep_btn) && t >= s_rep_at) { act |= b & s_rep_btn; s_rep_at = t + 90; }
    else if (!(b & s_rep_btn)) s_rep_btn = 0;
    if (s_text) {
        if (act) s_grid = true;
        if (act & (B_LEFT | B_RIGHT)) text_move(act & B_LEFT ? -1 : 1, 0);
        if (act & (B_UP | B_DOWN)) text_move(0, act & B_UP ? -1 : 1);
        if (act & (B_L1 | B_R1)) text_page(s_page + (act & B_L1 ? -1 : 1));
        if (act & B_L2) s_entry.left();
        if (act & B_R2) s_entry.right();
        if (act & B_CROSS) text_type_cell();
        if (act & B_SQUARE) s_entry.back();
        if (act & B_TRIANGLE) s_entry.insert(L' ');
        if (act & (B_START | B_CIRCLE)) text_end(act & B_START);
        return;
    }
    if (act & B_UP) move_sel(-1);
    if (act & B_DOWN) move_sel(1);
    if (act & B_LEFT) change(-1);
    if (act & B_RIGHT) change(1);
    if (act & B_CROSS) change(0);
    if (act & B_L1) select_tab(s_tab - 1);
    if (act & B_R1) select_tab(s_tab + 1);
    if (act & (B_CIRCLE | B_START | B_SELECT))
        close_menu(act & B_CIRCLE ? "controller circle" : act & B_START ? "controller start" : "controller select");
}

static bool game_focused(void)
{
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return fg && pid == GetCurrentProcessId();
}

static DWORD WINAPI menu_thread(LPVOID)
{
    GdiplusStartupInput gsi; ULONG_PTR gtok;
    GdiplusStartup(&gtok, &gsi, NULL);
    while (!(s_game = (HWND)rsx_d3d12_window())) Sleep(100);

    WNDCLASSEXW wc = { sizeof wc };
    wc.lpfnWndProc = menu_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = L"DivaF2ndMenu";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"DivaF2ndFps";
    RegisterClassExW(&wc);
    s_menu = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, L"DivaF2ndMenu", L"Options",
                             WS_POPUP, 0, 0, 16, 16, s_game, NULL, wc.hInstance, NULL);
    s_fpsw = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                             L"DivaF2ndFps", L"FPS", WS_POPUP, 0, 0, 16, 16, s_game, NULL, wc.hInstance, NULL);
    HWND hdw = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                               L"DivaF2ndFps", L"HD", WS_POPUP, 0, 0, 16, 16, s_game, NULL, wc.hInstance, NULL);
    double hd_at = 0;
    bool hd_shown = false;

    double fps_at = 0;
    bool fps_shown = false;
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (!IsWindow(s_game)) break;
        const double t = now_ms();

        if (InterlockedExchange(&s_toggle_req, 0)) { if (s_open && !s_closing) close_menu("F1"); else open_menu(); }
        if (!s_open && InterlockedExchange(&s_pick_req, 0)) pick_begin();
        if (!s_open) {
            EnterCriticalSection(&s_text_cs);
            s_text_req = s_text_asked; s_text_asked.token = 0;
            LeaveCriticalSection(&s_text_cs);
            if (s_text_req.token && osk_native_is_pending(s_text_req.token)) text_begin();
        } else if (s_text && !s_closing && !osk_native_is_open(s_text_req.token)) close_menu("the game took the text back");
        track_window_pos(t);

        RECT cr; GetClientRect(s_game, &cr);
        POINT org = { 0, 0 }; ClientToScreen(s_game, &org);
        const int W = cr.right, H = cr.bottom;
        const bool visible = IsWindowVisible(s_game) && !IsIconic(s_game) && W > 0 && H > 0;

        if (s_open) {
            pad_input(t);
            if (s_closing && t - s_anim_t0 >= 280) {
                s_open = s_closing = false;
                ShowWindow(s_menu, SW_HIDE);
                s_release_wait = true;
                if (!hidden_run()) SetForegroundWindow(s_game);
                if (s_pick) pick_end();
                s_text = false;
            } else if (visible) {
                if (s_text) draw_text(W, H, t); else draw_menu(W, H, t);
                layer_show(s_menu, s_menu_layer, org.x, org.y);
            }
        } else if (s_release_wait) {
            /* Enter and Escape are also the game's keys. */
            const unsigned held = cellPad_menu_buttons() | (GetAsyncKeyState(VK_RETURN) < 0 || GetAsyncKeyState(VK_ESCAPE) < 0 ? B_START : 0u);
            if (!held) { s_release_wait = false; g_pad_suppress = 0; s_select_held = false; }
            else if (held & B_SELECT) {   /* Select ignored: buttons still held since the last close */
                static double s_last_log = -1e9;
                if (t - s_last_log > 2000) {
                    s_last_log = t;
                    printf("[options] Select ignored: waiting for every button to be released (held 0x%04X)\n", held);
                    fflush(stdout);
                }
            }
        } else {
            /* Select opens the menu from a controller (cellPad hides it from the game). */
            const bool sel = (cellPad_menu_buttons() & B_SELECT) != 0;
            if (sel && !s_select_held && g_pad_menu_buttons) { printf("[options] Select pressed: opening\n"); fflush(stdout); open_menu(); }
            s_select_held = sel;
        }

        /* Paused only with the window in the background (option). The menu
         * itself does not pause: volume and other changes are heard live. */
        g_ps3_paused = s_opt.pause_bg && !hidden_run() && !game_focused();
        diva_button_icons_tick();

        /* FPS counter: top-left of the game, refreshed twice a second. */
        const bool want_fps = s_opt.show_fps && visible;
        if (want_fps && (t >= fps_at || !fps_shown)) {
            int fw = 0, fh = 0;
            draw_fps(&fw, &fh, (float)H / 720.0f);
            if (fw) layer_show(s_fpsw, s_fps_layer, org.x + (int)(12 * H / 720.0f), org.y + (int)(12 * H / 720.0f));
            if (!fps_shown) { ShowWindow(s_fpsw, SW_SHOWNOACTIVATE); fps_shown = true; }
            fps_at = t + 500;
        } else if (!want_fps && fps_shown) { ShowWindow(s_fpsw, SW_HIDE); fps_shown = false; }
        else if (want_fps) {
            /* follow the window when it moves */
            SetWindowPos(s_fpsw, NULL, org.x + (int)(12 * H / 720.0f), org.y + (int)(12 * H / 720.0f), 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }

        /* HD textures badge: while the tool runs, and 6 s after it ends. */
        {
            const HdJob j = hd_job();
            const bool want = visible && !s_open && j.state != HD_IDLE &&
                              (j.state == HD_RUNNING || t - j.t_end < 6000);
            const float k = (float)H / 720.0f;
            const int bx = org.x + (int)(12 * k), by = org.y + (int)((want_fps ? 44 : 12) * k);
            if (want && (t >= hd_at || !hd_shown)) {
                int bw = 0, bh = 0;
                draw_hd_badge(j, &bw, &bh, k);
                if (bw) layer_show(hdw, s_hd_layer, bx, by);
                if (!hd_shown) { ShowWindow(hdw, SW_SHOWNOACTIVATE); hd_shown = true; }
                hd_at = t + 500;
            } else if (!want && hd_shown) { ShowWindow(hdw, SW_HIDE); hd_shown = false; }
            else if (want) SetWindowPos(hdw, NULL, bx, by, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }

        MsgWaitForMultipleObjects(0, NULL, FALSE, s_open ? 15 : 40, QS_ALLINPUT);
    }
    s_menu_ready = false;
    if (s_pick_done) SetEvent(s_pick_done);   /* the game is closing: cancels a list being shown */
    GdiplusShutdown(gtok);
    return 0;
}

/* Keys pressed in the game window. While the menu is open they are its own
 * (Windows may have kept the focus on the game window): passed on, and the
 * game window does not act on them. */
static int key_hook(void*, unsigned vk)
{
    if (s_open && !s_closing) { PostMessageW(s_menu, WM_KEYDOWN, vk, 0); return 1; }
    if (vk == VK_F1) { InterlockedExchange(&s_toggle_req, 1); return 1; }
    return 0;
}

extern "C" void diva_options_menu_init(void)
{
    DWORD n = GetEnvironmentVariableW(L"DIVA_SETTINGS", s_ini, MAX_PATH);
    wchar_t root[MAX_PATH];
    GetModuleFileNameW(NULL, root, MAX_PATH);
    for (int i = 0; i < 3; i++) { wchar_t* s = wcsrchr(root, L'\\'); if (s) *s = 0; }
    if (n == 0 || n >= MAX_PATH) swprintf(s_ini, MAX_PATH, L"%ls\\settings.ini", root);
    const char* kp = getenv("PAD_KEYMAP_FILE");
    if (kp && *kp) snprintf(s_keys_path, sizeof s_keys_path, "%s", kp);
    else {
        snprintf(s_keys_path, sizeof s_keys_path, "%ls\\keys.ini", root);
        _putenv_s("PAD_KEYMAP_FILE", s_keys_path);   /* cellPad reads it */
    }

    diva_options_load(s_ini, &s_opt);
    InitializeCriticalSection(&s_hd_cs);
    InitializeCriticalSection(&s_text_cs);
    /* Started without the launcher (run.cmd): take the display and frame
     * rate from settings.ini too. Variables already set still win. */
    if (!getenv("PS3_FULLSCREEN"))
        _putenv_s("PS3_FULLSCREEN", s_opt.fullscreen ? "1" : "0");
    if (!getenv("PS3_WINDOW_SIZE")) {
        char s[32]; snprintf(s, sizeof s, "%ls", diva_window_sizes[s_opt.size]);
        _putenv_s("PS3_WINDOW_SIZE", s);
    }
    /* HD textures: hd_textures beside the game folder, made by tools/hd_textures.py. */
    {
        char d[MAX_PATH];
        const char* vfs = getenv("PS3_VFS_ROOT");
        if (vfs && *vfs) snprintf(d, sizeof d, "%s", vfs);
        else snprintf(d, sizeof d, "%ls\\game", root);
        char* sl = strrchr(d, '\\');
        if (sl && !sl[1]) { *sl = 0; sl = strrchr(d, '\\'); }
        if (sl) {
            *sl = 0; snprintf(s_root, sizeof s_root, "%s", d);
            snprintf(sl, sizeof d - (size_t)(sl - d), "\\hd_textures");
            if (!getenv("PS3_HD_TEXTURES") && !kHdSoon && s_opt.hd_textures && GetFileAttributesA(d) != INVALID_FILE_ATTRIBUTES)
                _putenv_s("PS3_HD_TEXTURES", d);
        }
    }
    if (!getenv("PS3_RENDER_HEIGHT")) {
        char s[16]; snprintf(s, sizeof s, "%ls", diva_render_heights[s_opt.res]);
        _putenv_s("PS3_RENDER_HEIGHT", s);
    }
    if (!getenv("DIVA_60FPS"))
        _putenv_s("DIVA_60FPS", s_opt.fps60 ? "1" : "0");
    if (!getenv("DIVA_FPS") && s_opt.fps60 == 2)
        _putenv_s("DIVA_FPS", "120");
    if (!getenv("PS3_WINDOW_POS")) {   /* where the window was last time (see track_window_pos) */
        /* As strings: GetPrivateProfileInt turns a negative value (a monitor
         * left of or above the main one) into 0. */
        wchar_t xs[16] = L"", ys[16] = L"";
        GetPrivateProfileStringW(L"Options", L"WindowX", L"", xs, 16, s_ini);
        GetPrivateProfileStringW(L"Options", L"WindowY", L"", ys, 16, s_ini);
        int x, y;
        if (swscanf(xs, L"%d", &x) == 1 && swscanf(ys, L"%d", &y) == 1) {
            char s[32]; snprintf(s, sizeof s, "%d,%d", x, y); _putenv_s("PS3_WINDOW_POS", s);
        }
    }
    const char* vs = getenv("D3D12_VSYNC");
    if (vs && *vs == '0') s_opt.vsync = 0;
    else if (vs && *vs == '2') s_opt.vsync = 2;
    apply_runtime();
    if (s_opt.language > (int)g_lang_count) s_opt.language = 0;   /* a newer version's settings.ini */
    build_model();

    g_rsx_key_hook = key_hook;
    s_pick_done = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE th = getenv("DIVA_NO_MENU") ? NULL : CreateThread(NULL, 0, menu_thread, NULL, 0, NULL);
    if (th) { CloseHandle(th); g_pad_menu_buttons = B_SELECT; s_menu_ready = true; }
    printf("[options] F1 menu ready, settings: %ls\n", s_ini);
}

/* Edit mode has its own use for Select (help): there, only F1 opens the menu. */
extern "C" void diva_options_select_to_game(int to_game)
{
    if (s_menu_ready) g_pad_menu_buttons = to_game ? 0 : B_SELECT;
}
