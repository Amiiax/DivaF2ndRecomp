/* Player options (settings.ini) and the window that edits them; see options.h. */
#include "options.h"
#include <commctrl.h>
#include <wchar.h>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

const wchar_t *const diva_window_sizes[] = { L"1280x720", L"1600x900", L"1920x1080", L"2560x1440" };
const int diva_window_size_count = (int)(sizeof diva_window_sizes / sizeof *diva_window_sizes);

void diva_options_load(const wchar_t *ini, DivaOptions *o)
{
    wchar_t v[32];
    o->fps60 = GetPrivateProfileIntW(L"Options", L"Fps", 60, ini) != 30;
    o->fullscreen = GetPrivateProfileIntW(L"Options", L"Fullscreen", 0, ini) != 0;
    o->skip = GetPrivateProfileIntW(L"Options", L"SkipLauncher", 0, ini) != 0;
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
    WritePrivateProfileStringW(L"Options", L"SkipLauncher", o->skip ? L"1" : L"0", ini);
    put_int(ini, L"VSync", o->vsync);
    put_int(ini, L"ShowFps", o->show_fps);
    put_int(ini, L"PauseInBackground", o->pause_bg);
    put_int(ini, L"Volume", o->volume);
    put_int(ini, L"MuteInBackground", o->mute_bg);
}

enum { ID_FPS = 100, ID_MODE, ID_SIZE, ID_SKIP };

/* One options window at a time (per process). */
static struct {
    HWND fps, mode, size, skip;
    DivaOptions *o;
    int ok, done;
} s_dlg;

static HWND add(HWND parent, const wchar_t *cls, const wchar_t *text, DWORD style,
                int x, int y, int w, int h, int id, HFONT font)
{
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                             parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    return c;
}

static LRESULT CALLBACK opt_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == ID_MODE && HIWORD(wp) == CBN_SELCHANGE)
            EnableWindow(s_dlg.size, SendMessageW(s_dlg.mode, CB_GETCURSEL, 0, 0) == 0);
        if (LOWORD(wp) == IDOK) {
            DivaOptions *o = s_dlg.o;
            o->fps60 = SendMessageW(s_dlg.fps, CB_GETCURSEL, 0, 0) == 0;
            o->fullscreen = SendMessageW(s_dlg.mode, CB_GETCURSEL, 0, 0) == 1;
            o->size = (int)SendMessageW(s_dlg.size, CB_GETCURSEL, 0, 0);
            if (s_dlg.skip)
                o->skip = SendMessageW(s_dlg.skip, BM_GETCHECK, 0, 0) == BST_CHECKED;
            s_dlg.ok = 1;
            DestroyWindow(w);
        }
        if (LOWORD(wp) == IDCANCEL) DestroyWindow(w);
        return 0;
    case WM_CLOSE:
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        s_dlg.done = 1;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

int diva_options_dialog(HWND owner, DivaOptions *o, int in_game)
{
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    HINSTANCE inst = GetModuleHandleW(NULL);

    UINT dpi = 96;
    { HDC dc = GetDC(NULL); dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(NULL, dc); }
#define S(v) MulDiv((v), (int)dpi, 96)
    NONCLIENTMETRICSW ncm = { sizeof ncm };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    HFONT font = CreateFontIndirectW(&ncm.lfMessageFont);

    WNDCLASSEXW wc = { sizeof wc };
    wc.lpfnWndProc = opt_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"DivaF2ndOptions";
    RegisterClassExW(&wc);                     /* a second call finds it registered */

    s_dlg.o = o; s_dlg.ok = 0; s_dlg.done = 0; s_dlg.skip = NULL;

    const int W = 340, H = in_game ? 186 : 196;
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT r = { 0, 0, S(W), S(H) };
    AdjustWindowRect(&r, style, FALSE);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    /* Centred on the owner (the game window), else on the screen. */
    RECT c = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    if (owner) GetWindowRect(owner, &c);
    HWND w = CreateWindowExW(owner ? 0 : WS_EX_APPWINDOW, wc.lpszClassName,
                             L"Project Diva F2nd - Options", style,
                             c.left + (c.right - c.left - ww) / 2,
                             c.top + (c.bottom - c.top - wh) / 2,
                             ww, wh, owner, NULL, inst, NULL);

    const int lx = S(16), cx = S(130), cw = S(194), rh = S(24), dy = S(34);
    int y = S(16);
    add(w, L"STATIC", in_game ? L"Frame rate *" : L"Frame rate", SS_LEFT,
        lx, y + S(4), S(110), rh, -1, font);
    s_dlg.fps = add(w, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                    cx, y, cw, S(200), ID_FPS, font);
    SendMessageW(s_dlg.fps, CB_ADDSTRING, 0, (LPARAM)L"60 fps");
    SendMessageW(s_dlg.fps, CB_ADDSTRING, 0, (LPARAM)L"30 fps (original)");
    SendMessageW(s_dlg.fps, CB_SETCURSEL, o->fps60 ? 0 : 1, 0);
    y += dy;
    add(w, L"STATIC", L"Display mode", SS_LEFT, lx, y + S(4), S(110), rh, -1, font);
    s_dlg.mode = add(w, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                     cx, y, cw, S(200), ID_MODE, font);
    SendMessageW(s_dlg.mode, CB_ADDSTRING, 0, (LPARAM)L"Windowed");
    SendMessageW(s_dlg.mode, CB_ADDSTRING, 0, (LPARAM)L"Fullscreen");
    SendMessageW(s_dlg.mode, CB_SETCURSEL, o->fullscreen, 0);
    y += dy;
    add(w, L"STATIC", L"Window size", SS_LEFT, lx, y + S(4), S(110), rh, -1, font);
    s_dlg.size = add(w, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                     cx, y, cw, S(200), ID_SIZE, font);
    for (int i = 0; i < diva_window_size_count; i++)
        SendMessageW(s_dlg.size, CB_ADDSTRING, 0, (LPARAM)diva_window_sizes[i]);
    SendMessageW(s_dlg.size, CB_SETCURSEL, o->size, 0);
    EnableWindow(s_dlg.size, !o->fullscreen);
    y += dy;
    if (in_game) {
        add(w, L"STATIC", L"* applies the next time the game starts", SS_LEFT,
            lx, y, S(308), rh, -1, font);
        y += S(26);
    } else {
        s_dlg.skip = add(w, L"BUTTON", L"Skip this window (hold Shift to show it)",
                         BS_AUTOCHECKBOX | WS_TABSTOP, lx, y, S(308), rh, ID_SKIP, font);
        SendMessageW(s_dlg.skip, BM_SETCHECK, o->skip ? BST_CHECKED : BST_UNCHECKED, 0);
        y += dy + S(6);
    }
    add(w, L"BUTTON", in_game ? L"OK" : L"Play", BS_DEFPUSHBUTTON | WS_TABSTOP,
        S(W) - S(16) - S(2 * 80 + 8), y, S(80), S(28), IDOK, font);
    add(w, L"BUTTON", in_game ? L"Cancel" : L"Quit", BS_PUSHBUTTON | WS_TABSTOP,
        S(W) - S(16) - S(80), y, S(80), S(28), IDCANCEL, font);
#undef S

    ShowWindow(w, SW_SHOW);
    SetForegroundWindow(w);
    SetFocus(GetDlgItem(w, IDOK));
    MSG m;
    while (!s_dlg.done && GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(w, &m)) continue;   /* Tab, Enter = OK, Esc = Cancel */
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    DeleteObject(font);
    return s_dlg.ok;
}
