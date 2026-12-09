/* DivaF2nd.exe: double-click launcher for the port.
 *
 * Sits at the repository root (build.cmd copies it there), sets the same
 * environment as run.cmd and starts port\build\MyGameRecomp.exe on
 * game\PS3_GAME\USRDIR\EBOOT.elf without a console window. The game's output
 * goes to run.log / run.err next to the launcher. Variables already set in the
 * environment win, so run.cmd-style overrides still work.
 *
 * Before that it shows an options window (frame rate, windowed or fullscreen,
 * window size), saved to settings.ini next to the launcher. "Skip this window"
 * starts the game straight away next time; holding Shift brings it back. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <wchar.h>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

/* ---- options ------------------------------------------------------------ */

static const wchar_t *k_sizes[] = { L"1280x720", L"1600x900", L"1920x1080", L"2560x1440" };
#define N_SIZES (int)(sizeof k_sizes / sizeof *k_sizes)

static struct {
    int fps60;          /* 1: 60 fps patch, 0: the game's native 30 */
    int fullscreen;     /* 1: borderless fullscreen */
    int size;           /* index in k_sizes */
    int skip;           /* start without showing the options window */
} s_opt;

static wchar_t s_ini[MAX_PATH];

static void load_options(void)
{
    wchar_t v[32];
    s_opt.fps60 = GetPrivateProfileIntW(L"Options", L"Fps", 60, s_ini) != 30;
    s_opt.fullscreen = GetPrivateProfileIntW(L"Options", L"Fullscreen", 0, s_ini) != 0;
    s_opt.skip = GetPrivateProfileIntW(L"Options", L"SkipLauncher", 0, s_ini) != 0;
    GetPrivateProfileStringW(L"Options", L"WindowSize", L"1280x720", v, 32, s_ini);
    s_opt.size = 0;
    for (int i = 0; i < N_SIZES; i++)
        if (!wcscmp(v, k_sizes[i])) s_opt.size = i;
}

static void save_options(void)
{
    WritePrivateProfileStringW(L"Options", L"Fps", s_opt.fps60 ? L"60" : L"30", s_ini);
    WritePrivateProfileStringW(L"Options", L"Fullscreen", s_opt.fullscreen ? L"1" : L"0", s_ini);
    WritePrivateProfileStringW(L"Options", L"WindowSize", k_sizes[s_opt.size], s_ini);
    WritePrivateProfileStringW(L"Options", L"SkipLauncher", s_opt.skip ? L"1" : L"0", s_ini);
}

enum { ID_FPS = 100, ID_MODE, ID_SIZE, ID_SKIP, ID_PLAY = IDOK, ID_QUIT = IDCANCEL };

static HWND s_fps, s_mode, s_size, s_skip;
static int  s_play;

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
            EnableWindow(s_size, SendMessageW(s_mode, CB_GETCURSEL, 0, 0) == 0);
        if (LOWORD(wp) == ID_PLAY) {
            s_opt.fps60 = SendMessageW(s_fps, CB_GETCURSEL, 0, 0) == 0;
            s_opt.fullscreen = SendMessageW(s_mode, CB_GETCURSEL, 0, 0) == 1;
            s_opt.size = (int)SendMessageW(s_size, CB_GETCURSEL, 0, 0);
            s_opt.skip = SendMessageW(s_skip, BM_GETCHECK, 0, 0) == BST_CHECKED;
            s_play = 1;
            DestroyWindow(w);
        }
        if (LOWORD(wp) == ID_QUIT) DestroyWindow(w);
        return 0;
    case WM_CLOSE:
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

/* Returns 1 to start the game, 0 to quit. */
static int options_window(HINSTANCE inst)
{
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    SetProcessDPIAware();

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
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = { 0, 0, S(340), S(196) };
    AdjustWindowRect(&r, style, FALSE);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    HWND w = CreateWindowExW(0, wc.lpszClassName, L"Project Diva F2nd - Options", style,
                             (GetSystemMetrics(SM_CXSCREEN) - ww) / 2,
                             (GetSystemMetrics(SM_CYSCREEN) - wh) / 2,
                             ww, wh, NULL, NULL, inst, NULL);

    const int lx = S(16), cx = S(130), cw = S(194), rh = S(24), dy = S(34);
    int y = S(16);
    add(w, L"STATIC", L"Frame rate", SS_LEFT, lx, y + S(4), S(110), rh, -1, font);
    s_fps = add(w, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                cx, y, cw, S(200), ID_FPS, font);
    SendMessageW(s_fps, CB_ADDSTRING, 0, (LPARAM)L"60 fps");
    SendMessageW(s_fps, CB_ADDSTRING, 0, (LPARAM)L"30 fps (original)");
    SendMessageW(s_fps, CB_SETCURSEL, s_opt.fps60 ? 0 : 1, 0);
    y += dy;
    add(w, L"STATIC", L"Display mode", SS_LEFT, lx, y + S(4), S(110), rh, -1, font);
    s_mode = add(w, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                 cx, y, cw, S(200), ID_MODE, font);
    SendMessageW(s_mode, CB_ADDSTRING, 0, (LPARAM)L"Windowed");
    SendMessageW(s_mode, CB_ADDSTRING, 0, (LPARAM)L"Fullscreen");
    SendMessageW(s_mode, CB_SETCURSEL, s_opt.fullscreen, 0);
    y += dy;
    add(w, L"STATIC", L"Window size", SS_LEFT, lx, y + S(4), S(110), rh, -1, font);
    s_size = add(w, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                 cx, y, cw, S(200), ID_SIZE, font);
    for (int i = 0; i < N_SIZES; i++)
        SendMessageW(s_size, CB_ADDSTRING, 0, (LPARAM)k_sizes[i]);
    SendMessageW(s_size, CB_SETCURSEL, s_opt.size, 0);
    EnableWindow(s_size, !s_opt.fullscreen);
    y += dy;
    s_skip = add(w, L"BUTTON", L"Skip this window (hold Shift to show it)",
                 BS_AUTOCHECKBOX | WS_TABSTOP, lx, y, S(308), rh, ID_SKIP, font);
    SendMessageW(s_skip, BM_SETCHECK, s_opt.skip ? BST_CHECKED : BST_UNCHECKED, 0);
    y += dy + S(6);
    add(w, L"BUTTON", L"Play", BS_DEFPUSHBUTTON | WS_TABSTOP,
        S(340) - S(16) - S(2 * 90 + 8), y, S(90), S(28), ID_PLAY, font);
    add(w, L"BUTTON", L"Quit", BS_PUSHBUTTON | WS_TABSTOP,
        S(340) - S(16) - S(90), y, S(90), S(28), ID_QUIT, font);
#undef S

    ShowWindow(w, SW_SHOW);
    SetFocus(GetDlgItem(w, ID_PLAY));
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(w, &m)) continue;   /* Tab, Enter = Play, Esc = Quit */
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    DeleteObject(font);
    return s_play;
}

static void set_default(const wchar_t *name, const wchar_t *value)
{
    if (GetEnvironmentVariableW(name, NULL, 0) == 0)
        SetEnvironmentVariableW(name, value);
}

static int fail(const wchar_t *what, const wchar_t *path)
{
    wchar_t msg[1024];
    swprintf(msg, 1024, L"%ls\n\n%ls", what, path);
    MessageBoxW(NULL, msg, L"Project DIVA F 2nd", MB_ICONERROR);
    return 1;
}

static HANDLE open_log(const wchar_t *path)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };   /* inheritable */
    return CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show)
{
    (void)prev; (void)show;
    wchar_t root[MAX_PATH], exe[MAX_PATH], elf[MAX_PATH], vfs[MAX_PATH],
            out[MAX_PATH], err[MAX_PATH], cmd[2 * MAX_PATH + 1024];

    GetModuleFileNameW(NULL, root, MAX_PATH);
    *wcsrchr(root, L'\\') = 0;                    /* directory of the launcher */

    swprintf(exe, MAX_PATH, L"%ls\\port\\build\\MyGameRecomp.exe", root);
    swprintf(elf, MAX_PATH, L"%ls\\game\\PS3_GAME\\USRDIR\\EBOOT.elf", root);
    swprintf(vfs, MAX_PATH, L"%ls\\game", root);
    swprintf(out, MAX_PATH, L"%ls\\run.log", root);
    swprintf(err, MAX_PATH, L"%ls\\run.err", root);

    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES)
        return fail(L"The port is not built (run build.cmd):", exe);
    if (GetFileAttributesW(elf) == INVALID_FILE_ATTRIBUTES)
        return fail(L"Game files not found (run tools\\Setup.ps1):", elf);

    swprintf(s_ini, MAX_PATH, L"%ls\\settings.ini", root);
    load_options();
    if (!s_opt.skip || (GetKeyState(VK_SHIFT) & 0x8000)) {
        if (!options_window(inst)) return 0;
        save_options();
    }
    /* The options; variables already set in the environment still win. */
    set_default(L"DIVA_60FPS", s_opt.fps60 ? L"1" : L"0");
    set_default(L"PS3_FULLSCREEN", s_opt.fullscreen ? L"1" : L"0");
    set_default(L"PS3_WINDOW_SIZE", k_sizes[s_opt.size]);

    /* Same switches as run.cmd; see the comments there. */
    set_default(L"PS3_LWCOND_BLOCKING", L"1");
    set_default(L"PS3_AUDIO_EVEN_PACE", L"1");
    set_default(L"RSX_OVERLAP", L"1");
    set_default(L"PS3_VFS_ROOT", vfs);
    swprintf(cmd, MAX_PATH, L"%ls\\keys.ini", root);
    set_default(L"PAD_KEYMAP_FILE", cmd);
    set_default(L"PS3_CPU_CAP", L"50");           /* safety caps, never lifted here */
    set_default(L"PS3_MEM_CAP_MB", L"6144");

    swprintf(cmd, sizeof cmd / sizeof *cmd, L"\"%ls\" \"%ls\" %ls", exe, elf, args ? args : L"");

    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = NULL;
    si.hStdOutput = open_log(out);
    si.hStdError = open_log(err);

    BOOL ok = CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                             NULL, root, &si, &pi);
    if (si.hStdOutput != INVALID_HANDLE_VALUE) CloseHandle(si.hStdOutput);
    if (si.hStdError != INVALID_HANDLE_VALUE) CloseHandle(si.hStdError);
    if (!ok)
        return fail(L"Could not start the game:", exe);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
