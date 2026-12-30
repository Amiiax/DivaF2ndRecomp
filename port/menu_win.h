/* What options_menu.cpp needs of the system, on Windows: layered windows over
 * the game window. menu_sdl.h has the same functions for the others. Included by
 * options_menu.cpp only. */
#pragma once

static HWND s_game, s_menu;

static bool menu_msg(UINT msg, WPARAM wp, LPARAM lp);   /* options_menu.cpp; false: not for the menu */
static int menu_key(unsigned vk, LPARAM lp);            /* a key pressed in the game window; non-zero: taken */
static const PointF* menu_caret(void);                  /* where the player writes, null if nowhere */

/* A picture shown over the game; bits: premultiplied BGRA. */
struct Layer {
    void* bits = nullptr; int w = 0, h = 0;
    int left = 0;            /* nothing is drawn before this column */
    bool shown = false;
    HWND win = 0; HDC dc = 0; HBITMAP bmp = 0;
};
static Layer s_menu_layer, s_fps_layer, s_hd_layer;

/* PS3_WINDOW_HIDDEN=1 (unattended tests): nothing of the port is shown. */
static bool hidden_run(void)
{
    static const char* e = getenv("PS3_WINDOW_HIDDEN");
    return e && *e && *e != '0';
}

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

/* x, y: in the game's picture. */
static void layer_show(Layer& L, int x, int y)
{
    POINT dst = { x, y }, src = { 0, 0 };
    ClientToScreen(s_game, &dst);
    SIZE sz = { L.w, L.h };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(L.win, NULL, &dst, &sz, L.dc, &src, 0, &bf, ULW_ALPHA);
    if (!L.shown) { ShowWindow(L.win, SW_SHOWNOACTIVATE); L.shown = true; }
}

/* Follow the window when it moves. */
static void layer_move(Layer& L, int x, int y)
{
    POINT p = { x, y }; ClientToScreen(s_game, &p);
    if (L.shown) SetWindowPos(L.win, NULL, p.x, p.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void layer_hide(Layer& L)
{
    if (L.shown) ShowWindow(L.win, SW_HIDE);
    L.shown = false;
}

#define RSX_WM_SET_DISPLAY (WM_APP + 0x51)                 /* rsx_d3d12_backend.c */
static void set_display(int full, int w, int h) { PostMessageW(s_game, RSX_WM_SET_DISPLAY, (WPARAM)full, MAKELPARAM(w, h)); }

static void show_folder(const std::wstring& d) { ShellExecuteW(nullptr, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

/* The scan code of a key: its place on the keyboard. */
static UINT key_place(int vk) { return MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC); }

/* The size of the game's picture; false while it is not to be seen. */
static bool game_area(int* w, int* h)
{
    RECT cr = {}; GetClientRect(s_game, &cr);
    *w = cr.right; *h = cr.bottom;
    return IsWindowVisible(s_game) && !IsIconic(s_game) && *w > 0 && *h > 0;
}

static int screen_hz(void)
{
    MONITORINFOEXW mi; mi.cbSize = sizeof mi;
    DEVMODEW dm = {}; dm.dmSize = sizeof dm;
    return GetMonitorInfoW(MonitorFromWindow(s_game, MONITOR_DEFAULTTOPRIMARY), &mi) &&
           EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) ? (int)dm.dmDisplayFrequency : 0;
}
static bool can_make_pictures(void)      /* frame generation: Direct3D 12 only */
{
    const char* e = getenv("DIVA_RENDERER");
    return !e || strcmp(e, "vulkan");
}
static bool game_fullscreen(void) { return (GetWindowLongPtrW(s_game, GWL_STYLE) & WS_POPUP) != 0; }

static const bool kPhone = false;
static bool game_focused(void)
{
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return fg && pid == GetCurrentProcessId();
}

/* Enter and Escape are also the game's keys. */
static bool enter_held(void) { return GetAsyncKeyState(VK_RETURN) < 0 || GetAsyncKeyState(VK_ESCAPE) < 0; }

/* The keyboard goes to the menu (true: it has it), or back to the game. */
static bool menu_focus(bool on)
{
    if (hidden_run()) return false;
    if (!on) return SetForegroundWindow(s_game);
    ShowWindow(s_menu, SW_SHOW); s_menu_layer.shown = true;
    const BOOL fg = SetForegroundWindow(s_menu);
    SetFocus(s_menu);
    return fg;
}

static void menu_post(UINT msg, WPARAM wp, LPARAM lp) { PostMessageW(s_menu, msg, wp, lp); }

/* Remember where the windowed game window is (WindowX / WindowY in
 * settings.ini, read back at the next start): saved once it has stayed put
 * for a second, so a drag does not write the file at every step. Fullscreen
 * and minimized windows are not tracked. */
static void track_window_pos(double t)
{
    static double moved_at = -1;
    static RECT seen = { 0, 0, 0, 0 }, saved = { INT_MIN, INT_MIN, 0, 0 };
    if (IsIconic(s_game) || IsZoomed(s_game)) return;
    RECT r; if (!GetWindowRect(s_game, &r)) return;
    if (r.left != seen.left || r.top != seen.top) { seen = r; moved_at = t; return; }
    if (moved_at < 0 || t - moved_at < 1000) return;
    moved_at = -1;
    if (r.left == saved.left && r.top == saved.top) return;
    saved = r;
    wchar_t v[16];
    swprintf(v, 16, L"%ld", r.left); WritePrivateProfileStringW(L"Options", L"WindowX", v, g_settings_ini);
    swprintf(v, 16, L"%ld", r.top);  WritePrivateProfileStringW(L"Options", L"WindowY", v, g_settings_ini);
}

static LRESULT CALLBACK menu_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEACTIVATE) return MA_ACTIVATE;
    if (msg == WM_CHAR && wp == 0x16) {   /* Ctrl+V */
        if (!OpenClipboard(hw)) return 0;
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
            if (const wchar_t* s = (const wchar_t*)GlobalLock(h)) {
                for (; *s; s++) menu_msg(WM_CHAR, *s, 0);
                GlobalUnlock(h);
            }
        CloseClipboard();
        return 0;
    }
    if (msg == WM_IME_STARTCOMPOSITION)   /* what an IME is composing shows where it will go */
        if (const PointF* at = menu_caret())
            if (HIMC c = ImmGetContext(hw)) {
                COMPOSITIONFORM f = {}; f.dwStyle = CFS_POINT;
                f.ptCurrentPos = { (LONG)at->X, (LONG)at->Y };
                ImmSetCompositionWindow(c, &f);
                ImmReleaseContext(hw, c);
            }
    return menu_msg(msg, wp, lp) ? 0 : DefWindowProcW(hw, msg, wp, lp);
}

/* The menu's thread: waits for the game window, then makes its own. */
static void host_open(void)
{
    static ULONG_PTR gdi;
    GdiplusStartupInput gsi;
    GdiplusStartup(&gdi, &gsi, NULL);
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
    s_menu = s_menu_layer.win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, L"DivaF2ndMenu", L"Options",
                                                WS_POPUP, 0, 0, 16, 16, s_game, NULL, wc.hInstance, NULL);
    for (Layer* l : { &s_fps_layer, &s_hd_layer })
        l->win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                                 L"DivaF2ndFps", l == &s_fps_layer ? L"FPS" : L"HD", WS_POPUP, 0, 0, 16, 16, s_game, NULL, wc.hInstance, NULL);
}

/* Hands the menu its messages; false once the game window is gone. */
static bool host_pump(void)
{
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    return IsWindow(s_game);
}

static void host_wait(int ms) { MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)ms, QS_ALLINPUT); }

static int host_key(void*, unsigned vk);
static void host_hook(void) { g_rsx_key_hook = host_key; }
static int host_key(void*, unsigned vk) { return menu_key(vk, 0); }
