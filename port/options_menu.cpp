/* F1 in the game window: the options menu, drawn over the game.
 *
 * A layered (per-pixel alpha) window owned by the game window, drawn with
 * GDI+ on a thread of its own: the D3D12 backend is not involved. The style is
 * the song selection's: slanted bars on the right, the chosen one standing
 * out, sliding in from the right. Controller (d-pad / left stick, Cross,
 * Circle, L1/R1), keyboard and mouse all work. The game is paused while the
 * menu is open (no vblank, no audio blocks) and reads a released pad.
 *
 * Settings live in settings.ini (launcher/options.c), keys in keys.ini
 * (PAD_KEYMAP_FILE, read by cellPad). A second small layered window shows the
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
#include <string>
#include <vector>
#include "launcher/options.h"

#pragma comment(lib, "gdiplus.lib")

using namespace Gdiplus;

extern "C" {
extern void (*g_rsx_key_hook)(void* hwnd, unsigned vk);   /* rsx_d3d12_backend.c */
void* rsx_d3d12_window(void);
extern int g_rsx_vsync;
extern volatile float g_rsx_fps;
extern volatile int g_ps3_paused;                          /* cellAudio.c */
extern volatile float g_audio_volume;
extern volatile int g_audio_mute_background;
extern volatile int g_pad_suppress;                        /* cellPad.c */
unsigned short cellPad_menu_buttons(void);
void cellPad_reload_keymap(void);
}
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
};
enum { ID_NONE, ID_MODE, ID_SIZE, ID_VSYNC, ID_FPSC, ID_RATE, ID_PAUSE, ID_LAUNCH, ID_VOL, ID_MUTE, ID_RESETKEYS };

struct Tab { const wchar_t* name; int glyph; std::vector<Row> rows; };
static std::vector<Tab> s_tabs;
static int s_show_launcher;     /* !s_opt.skip, as a choice */
static int s_res_dummy;

static void build_model(void)
{
    s_tabs.clear();
    std::vector<std::wstring> sizes;
    for (int i = 0; i < diva_window_size_count; i++) sizes.push_back(diva_window_sizes[i]);
    s_tabs.push_back({ L"Display", 0, {
        { L"Display mode", R_CHOICE, &s_opt.fullscreen, { L"Windowed", L"Fullscreen" }, 0, 0, nullptr, false, ID_MODE },
        { L"Window size", R_CHOICE, &s_opt.size, sizes, 0, 0, L"Size of the window when not in fullscreen", false, ID_SIZE },
        { L"Internal resolution", R_CHOICE, &s_res_dummy, { L"720p (native)" }, 0, 0, L"1080p rendering: coming later", true, ID_NONE },
        { L"VSync", R_CHOICE, &s_opt.vsync, { L"Off", L"On" }, 0, 0, L"Off: no wait for the screen (may tear)", false, ID_VSYNC },
        { L"FPS counter", R_CHOICE, &s_opt.show_fps, { L"Off", L"On" }, 0, 0, nullptr, false, ID_FPSC },
    }});
    s_tabs.push_back({ L"Game", 1, {
        { L"Frame rate", R_CHOICE, &s_opt.fps60, { L"30 fps (original)", L"60 fps" }, 0, 0, L"Applies the next time the game starts", false, ID_RATE },
        { L"Pause in background", R_CHOICE, &s_opt.pause_bg, { L"Off", L"On" }, 0, 0, L"Pause while another window has the focus", false, ID_PAUSE },
        { L"Options at launch", R_CHOICE, &s_show_launcher, { L"Skip", L"Show" }, 0, 0, L"The launcher's options window before the game starts", false, ID_LAUNCH },
    }});
    s_tabs.push_back({ L"Audio", 2, {
        { L"Master volume", R_CHOICE, &s_opt.volume, {}, 5, 0, nullptr, false, ID_VOL },
        { L"Mute in background", R_CHOICE, &s_opt.mute_bg, { L"Off", L"On" }, 0, 0, L"Silence while another window has the focus", false, ID_MUTE },
    }});
    Tab keys{ L"Controls", 3, {} };
    for (int i = 0; i < N_KEYS; i++)
        keys.rows.push_back({ s_keys[i].label, R_KEY, nullptr, {}, 0, i,
                              L"Keyboard key. Cross / Enter, then press the new key (Esc cancels)", false, ID_NONE });
    keys.rows.push_back({ L"Reset to defaults", R_ACTION, nullptr, {}, 0, 0, L"Arrows, Z X A S, Q W 1 2, Enter, Tab", false, ID_RESETKEYS });
    s_tabs.push_back(keys);
}

static std::wstring row_value(const Row& r)
{
    if (r.kind == R_KEY) return key_label(s_keys[r.key].vk);
    if (r.kind == R_ACTION) return L"";
    if (r.choices.empty()) { wchar_t b[16]; swprintf(b, 16, L"%d %%", *r.value); return b; }
    int v = *r.value;
    if (v < 0 || v >= (int)r.choices.size()) v = 0;
    return r.choices[v];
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

static void save_all(void)
{
    s_opt.skip = !s_show_launcher;
    diva_options_save(s_ini, &s_opt);
}

static void change(int dir)
{
    Row& r = s_tabs[s_tab].rows[s_sel];
    if (r.disabled) return;
    if (r.kind == R_KEY) { if (dir == 0) s_capture = true; return; }
    if (r.kind == R_ACTION) {
        if (dir == 0 && r.id == ID_RESETKEYS) { for (auto& k : s_keys) k.vk = k.def; keys_save(); }
        return;
    }
    if (r.choices.empty()) {
        int v = *r.value + (dir ? dir : 1) * r.step;
        *r.value = v < 0 ? 0 : v > 100 ? 100 : v;
    } else {
        const int n = (int)r.choices.size();
        *r.value = ((*r.value + (dir ? dir : 1)) % n + n) % n;
    }
    if (r.id == ID_MODE || r.id == ID_SIZE) apply_display(s_game);
    apply_runtime();
    save_all();
}

static void open_menu(void);
static void close_menu(void);

static void select_tab(int t)
{
    const int n = (int)s_tabs.size();
    t = (t % n + n) % n;
    if (t == s_tab) return;
    s_tab = t; s_sel = 0; s_scroll = 0; s_capture = false;
    s_tab_t0 = now_ms();
}

static void move_sel(int d)
{
    const int n = (int)s_tabs[s_tab].rows.size();
    s_sel = (s_sel + d + n) % n;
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
struct Hit { RectF r; int kind; int idx; };   /* kind 0 = tab, 1 = row, 2 = outside */
static std::vector<Hit> s_hits;
static RectF s_panel_rect;

static void draw_menu(int W, int H, double t)
{
    if (!layer_size(s_menu_layer, W, H)) return;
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
        g.DrawString(L"OPTIONS", -1, &f, PointF(x0 + 10 * k, 26 * k), &w);
        RectF bb; g.MeasureString(L"OPTIONS ", -1, &f, PointF(0, 0), &bb);
        g.DrawString(L"F2nd", -1, &f, PointF(x0 + 10 * k + bb.Width, 26 * k), &m);
    }

    /* Tabs: L [tabs] R */
    {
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
            RectF bb; g.MeasureString(s_tabs[i].name, -1, &fo, PointF(0, 0), &bb);
            const float w = bb.Width + 34 * k;
            GraphicsPath p; const float r = h / 2;
            p.AddArc(x, y, h, h, 90, 180); p.AddArc(x + w - h, y, h, h, 270, 180); p.CloseFigure();
            SolidBrush bg(on ? col(255, 255, 255, 255, a) : col(20, 255, 255, 255, a));
            g.FillPath(&bg, &p);
            draw_glyph(g, s_tabs[i].glyph, x + 15 * k, y + r, 8 * k, a, false);
            SolidBrush tx(on ? col(255, 11, 26, 32, a) : col(255, 159, 182, 191, a));
            g.DrawString(s_tabs[i].name, -1, &fo, PointF(x + 25 * k, y + (h - bb.Height) / 2), &tx);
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
            if (on) {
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
            const float dim = r.disabled ? 0.45f : 1.0f;
            SolidBrush tx(col(255, 255, 255, 255, ra * dim));
            std::wstring val = row_value(r);
            if (on && s_capture && r.kind == R_KEY) val = L"Press a key...";
            RectF vb; g.MeasureString(val.c_str(), -1, on ? &fb : &f, PointF(0, 0), &vb);
            const float arrows = (on && r.kind == R_CHOICE && !r.disabled) ? 22 * k : 0;
            const float vw = vb.Width + 2 * arrows;
            float lx = x + 20 * k;
            if (r.kind == R_KEY && s_keys[r.key].glyph >= 0) {
                draw_glyph(g, s_keys[r.key].glyph, lx + 8 * k, y + rh / 2, 10 * k, ra, false);
                lx += 24 * k;
            }
            RectF lr(lx, y, x + w - 20 * k - vw - 16 * k - lx, rh);
            g.DrawString(r.label, -1, on ? &fb : &f, lr, &sf, &tx);
            RectF vr(x + w - 20 * k - vw, y, vw, rh);
            if (arrows > 0) {
                Font fa(&ff, 11 * k, FontStyleRegular, UnitPixel);
                g.DrawString(L"◀", -1, &fa, RectF(vr.X, y, arrows, rh), &sf, &tx);
                g.DrawString(L"▶", -1, &fa, RectF(vr.X + vr.Width - arrows + 6 * k, y, arrows, rh), &sf, &tx);
                vr = RectF(vr.X + arrows, y, vb.Width, rh);
            }
            g.DrawString(val.c_str(), -1, on ? &fb : &f, vr, &sr, &tx);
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
        if (r.help) g.DrawString(r.help, -1, &f, PointF(x0 + 10 * k, lbottom + 8 * k), &hb);
        Font fc(&ff, 12 * k, FontStyleRegular, UnitPixel);
        SolidBrush cb(col(255, 204, 238, 238, a));
        float x = x0 + 10 * k; const float y = H - 40 * k;
        auto item = [&](int glyph, const wchar_t* s) {
            if (glyph >= 0) { draw_glyph(g, glyph, x + 10 * k, y + 9 * k, 10 * k, a, true); x += 24 * k; }
            RectF bb; g.MeasureString(s, -1, &fc, PointF(0, 0), &bb);
            g.DrawString(s, -1, &fc, PointF(x, y), &cb);
            x += bb.Width + 14 * k;
        };
        item(2, L"Confirm"); item(1, L"Back"); item(-1, L"◀ ▶ Change"); item(-1, L"L / R Tabs"); item(-1, L"F1 Close");
    }
}

static void draw_fps(int* w, int* h, float k)
{
    wchar_t s[32];
    swprintf(s, 32, g_ps3_paused ? L"PAUSED" : L"%.0f FPS", (double)g_rsx_fps);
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

/* ------------------------------------------------------------------------
 * Windows and the thread
 * ---------------------------------------------------------------------- */

static void open_menu(void)
{
    if (s_open && !s_closing) return;
    keys_load();
    diva_options_load(s_ini, &s_opt);
    s_show_launcher = !s_opt.skip;
    s_opt.fullscreen = (GetWindowLongPtrW(s_game, GWL_STYLE) & WS_POPUP) != 0;
    s_open = true; s_closing = false; s_capture = false;
    s_anim_t0 = now_ms(); s_tab_t0 = -1e9;
    s_prev_btn = cellPad_menu_buttons();   /* a button already held does not act */
    g_pad_suppress = 1;
    ShowWindow(s_menu, SW_SHOW);
    SetForegroundWindow(s_menu);
    SetFocus(s_menu);
}

static void close_menu(void)
{
    if (!s_open || s_closing) return;
    s_closing = true; s_capture = false;
    s_anim_t0 = now_ms();
    save_all();
}

static LRESULT CALLBACK menu_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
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
        if (vk == VK_ESCAPE || vk == VK_F1 || vk == VK_BACK || vk == circle) close_menu();
        else if (vk == VK_UP) move_sel(-1);
        else if (vk == VK_DOWN) move_sel(1);
        else if (vk == VK_LEFT) change(-1);
        else if (vk == VK_RIGHT) change(1);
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
        if (!s_panel_rect.Contains(mx, my)) { close_menu(); return 0; }
        for (auto& h : s_hits) {
            if (!h.r.Contains(mx, my)) continue;
            if (h.kind == 0) select_tab(h.idx);
            else if (h.kind == 1) {
                if (s_sel != h.idx) s_sel = h.idx;
                else change(mx < h.r.X + h.r.Width * 0.5f ? -1 : (s_tabs[s_tab].rows[s_sel].kind == R_CHOICE ? 1 : 0));
            }
            break;
        }
        return 0;
    }
    case WM_RBUTTONDOWN:
        close_menu();
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    }
    return DefWindowProcW(hw, msg, wp, lp);
}

static void pad_input(double t)
{
    const unsigned b = cellPad_menu_buttons();
    const unsigned pressed = b & ~s_prev_btn;
    s_prev_btn = b;
    if (s_capture) { if (pressed & B_CIRCLE) s_capture = false; return; }
    const unsigned dirs = B_UP | B_DOWN | B_LEFT | B_RIGHT;
    unsigned act = pressed;
    /* d-pad repeat: 400 ms, then every 90 ms */
    if (pressed & dirs) { s_rep_btn = pressed & dirs; s_rep_at = t + 400; }
    else if ((b & s_rep_btn) && t >= s_rep_at) { act |= b & s_rep_btn; s_rep_at = t + 90; }
    else if (!(b & s_rep_btn)) s_rep_btn = 0;
    if (act & B_UP) move_sel(-1);
    if (act & B_DOWN) move_sel(1);
    if (act & B_LEFT) change(-1);
    if (act & B_RIGHT) change(1);
    if (act & B_CROSS) change(0);
    if (act & B_L1) select_tab(s_tab - 1);
    if (act & B_R1) select_tab(s_tab + 1);
    if (act & (B_CIRCLE | B_START)) close_menu();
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

    double fps_at = 0;
    bool fps_shown = false;
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (!IsWindow(s_game)) break;
        const double t = now_ms();

        if (InterlockedExchange(&s_toggle_req, 0)) { if (s_open && !s_closing) close_menu(); else open_menu(); }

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
                SetForegroundWindow(s_game);
            } else if (visible) {
                draw_menu(W, H, t);
                layer_show(s_menu, s_menu_layer, org.x, org.y);
            }
        } else if (s_release_wait) {
            if (!cellPad_menu_buttons()) { s_release_wait = false; g_pad_suppress = 0; }
        }

        /* Paused: menu open, or the window in the background (option). */
        g_ps3_paused = s_open || (s_opt.pause_bg && !game_focused());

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

        MsgWaitForMultipleObjects(0, NULL, FALSE, s_open ? 15 : 40, QS_ALLINPUT);
    }
    GdiplusShutdown(gtok);
    return 0;
}

static void key_hook(void*, unsigned vk)
{
    if (vk == VK_F1) InterlockedExchange(&s_toggle_req, 1);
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
    s_show_launcher = !s_opt.skip;
    /* Started without the launcher (run.cmd): take the display and frame
     * rate from settings.ini too. Variables already set still win. */
    if (!getenv("PS3_FULLSCREEN"))
        _putenv_s("PS3_FULLSCREEN", s_opt.fullscreen ? "1" : "0");
    if (!getenv("PS3_WINDOW_SIZE")) {
        char s[32]; snprintf(s, sizeof s, "%ls", diva_window_sizes[s_opt.size]);
        _putenv_s("PS3_WINDOW_SIZE", s);
    }
    if (!getenv("DIVA_60FPS"))
        _putenv_s("DIVA_60FPS", s_opt.fps60 ? "1" : "0");
    const char* vs = getenv("D3D12_VSYNC");
    if (vs && *vs == '0') s_opt.vsync = 0;
    apply_runtime();
    build_model();

    g_rsx_key_hook = key_hook;
    HANDLE th = getenv("DIVA_NO_MENU") ? NULL : CreateThread(NULL, 0, menu_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
    printf("[options] F1 menu ready, settings: %ls\n", s_ini);
}
