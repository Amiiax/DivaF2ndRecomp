/* "DivaF2nd Setup.exe": the setup window. Native Win32, built with the
 * launcher (the C# version, compiled with csc, was flagged by a dozen
 * antivirus engines as a generic .NET threat; this toolchain's DivaF2nd.exe
 * was not).
 *
 * It runs tools\prepare.cmd (Prepare.ps1, the step RecompLauncher runs too:
 * Setup.ps1, then build.cmd) and shows its "progress <0-1> <text>" and
 * "wrong-input <field> <reason>" lines. Its side jobs (report zip, desktop
 * shortcut, stopping the step) are in tools\setup-tasks.ps1, run through
 * tools\setup-task.cmd. Sits at the release root, where the scripts are. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <wchar.h>
#include "options.h"
#include <stdlib.h>
#include <string.h>

#define W        600         /* content width, as in the C# window */
#define MARGIN_X 18
#define WM_APP_LINE (WM_APP + 1)
#define WM_APP_EXIT (WM_APP + 2)

enum {
    ID_GAME = 100, ID_GAME_FILE, ID_GAME_FOLDER, ID_KEY, ID_KEY_FILE, ID_DLC, ID_DLC_FOLDER,
    ID_SHORTCUT, ID_DETAILS, ID_REPORT, ID_CLOSE
};

static const wchar_t *const STEP_NAMES[] = {
    L"Build tools", L"ps3recomp", L"Python environment", L"Game files", L"RPCS3",
    L"Decrypt the game", L"Firmware library (libsre)", L"Translate the game's code",
    L"Translate the SPU programs", L"libsre, FFmpeg and SDL2", L"Compile the game" };
#define NSTEPS ((int)(sizeof STEP_NAMES / sizeof *STEP_NAMES))

#define TEAL   RGB(0x13, 0x8a, 0x83)
#define ACCENT RGB(0x39, 0xc5, 0xbb)
#define OK_C   RGB(0x1a, 0x7f, 0x37)
#define BAD_C  RGB(0xc6, 0x28, 0x28)
#define NOTE_C RGB(0x66, 0x66, 0x66)
#define TEXT_C GetSysColor(COLOR_WINDOWTEXT)

static HINSTANCE s_inst;
static HWND s_win, s_icon, s_title, s_sub, s_intro, s_game_label, s_game, s_game_file, s_game_folder,
            s_game_check, s_key_label, s_key, s_key_file, s_key_check, s_dlc_label, s_dlc, s_dlc_folder,
            s_dlc_check, s_tools_check, s_shortcut,
            s_bar, s_status, s_log, s_details, s_report, s_go, s_close;
static HWND s_marks[NSTEPS], s_names[NSTEPS];
static HFONT s_font, s_bold, s_big, s_mono;
static HBRUSH s_bg;
static int s_accent_y;
static wchar_t s_root[MAX_PATH];
static wchar_t s_dlc_done[MAX_PATH];   /* the DLC folder installed last (setup.ini) */
static unsigned long long s_release;    /* release_mark() of the release installed last (setup.ini), 0: not known */
static HANDLE s_proc;
static DWORD s_pid;
static int s_update;    /* --update: opened by DivaF2nd.exe, which starts the game once it is built */
static int s_renew;     /* the game is here, built from another release: an update, not an installation */
static int s_built, s_stopping, s_current = -1, s_steps_shown, s_log_shown;

/* ------------------------------------------------------------ small helpers */
static void path_join(wchar_t *out, const wchar_t *rel)
{
    swprintf(out, MAX_PATH, L"%ls\\%ls", s_root, rel);
}
static int file_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static int dir_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static int root_file(const wchar_t *rel)
{
    wchar_t p[MAX_PATH];
    path_join(p, rel);
    return file_exists(p);
}

/* Whole file in memory, NUL-terminated; NULL when it cannot be read. */
static char *read_file(const wchar_t *path, DWORD *size)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    DWORD n = GetFileSize(h, NULL), got = 0;
    char *buf = (n != INVALID_FILE_SIZE && n < (64u << 20)) ? malloc(n + 1) : NULL;
    if (buf && !ReadFile(h, buf, n, &got, NULL)) { free(buf); buf = NULL; }
    CloseHandle(h);
    if (!buf) return NULL;
    buf[got] = 0;
    if (size) *size = got;
    return buf;
}

static int write_utf8(const wchar_t *path, const wchar_t *text)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    char *buf = malloc(n > 0 ? n : 1);
    if (!buf) return 0;
    WideCharToMultiByte(CP_UTF8, 0, text, -1, buf, n, NULL, NULL);
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD put = 0;
    int ok = h != INVALID_HANDLE_VALUE && WriteFile(h, buf, n > 0 ? n - 1 : 0, &put, NULL);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    free(buf);
    return ok;
}

static wchar_t *get_text(HWND h)
{
    int n = GetWindowTextLengthW(h);
    wchar_t *s = malloc((n + 1) * sizeof *s);
    if (s) GetWindowTextW(h, s, n + 1);
    return s;
}

/* The box's path without surrounding spaces or quotes. */
static void get_path(HWND box, wchar_t *out)
{
    wchar_t raw[MAX_PATH * 2];
    GetWindowTextW(box, raw, MAX_PATH * 2);
    wchar_t *s = raw;
    while (*s == L' ' || *s == L'\t' || *s == L'"') s++;
    size_t n = wcslen(s);
    while (n && (s[n - 1] == L' ' || s[n - 1] == L'\t' || s[n - 1] == L'"')) n--;
    if (n >= MAX_PATH) n = MAX_PATH - 1;
    wmemcpy(out, s, n);
    out[n] = 0;
}

/* Text color of a static control, kept in its user data (0: the default). */
static void set_color(HWND h, COLORREF c)
{
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)c + 1);
    InvalidateRect(h, NULL, TRUE);
}

static void say(const wchar_t *text, COLORREF c)
{
    SetWindowTextW(s_status, text);
    set_color(s_status, c);
}

static void append(const wchar_t *line)
{
    int n = GetWindowTextLengthW(s_log);
    SendMessageW(s_log, EM_SETSEL, n, n);
    SendMessageW(s_log, EM_REPLACESEL, FALSE, (LPARAM)line);
    SendMessageW(s_log, EM_REPLACESEL, FALSE, (LPARAM)L"\r\n");
}

/* tri: 1 ok, 0 bad, -1 neutral. */
static void mark(HWND l, int tri, const wchar_t *text)
{
    wchar_t buf[512];
    swprintf(buf, 512, L"%ls%ls", !text[0] ? L"" : tri == 1 ? L"\u2713  " : tri == 0 ? L"\u2717  " : L"", text);
    SetWindowTextW(l, buf);
    set_color(l, tri == 1 ? OK_C : tri == 0 ? BAD_C : NOTE_C);
}

/* ------------------------------------------------------------ live checks */
static int have_copy(void) { return root_file(L"game\\PS3_GAME\\USRDIR\\EBOOT.BIN"); }
/* A number for this release's sources, the files Get-SourceHash of tools\Prepare.ps1
 * reads: another one than at the last install means a newer release was extracted here. */
static unsigned long long release_mark(void)
{
    static const wchar_t *const pats[] = { L"build.cmd", L"patches-ps3recomp.diff", L"tools\\*", L"port\\*",
                                           L"port\\launcher\\*", L"port\\cmake\\*", L"lang\\*" };
    unsigned long long sum = 1;                 /* a sum: the order of the files does not count */
    for (size_t i = 0; i < sizeof pats / sizeof *pats; i++) {
        wchar_t p[MAX_PATH];
        WIN32_FIND_DATAW fd;
        path_join(p, pats[i]);
        HANDLE h = FindFirstFileW(p, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            swprintf(wcsrchr(p, L'\\') + 1, MAX_PATH - (wcsrchr(p, L'\\') + 1 - p), L"%ls", fd.cFileName);
            DWORD n = 0;
            char *buf = read_file(p, &n);
            unsigned long long f = 14695981039346656037ull;                     /* FNV-1a */
            for (const wchar_t *c = p + wcslen(s_root); *c; c++) f = (f ^ *c) * 1099511628211ull;
            for (DWORD k = 0; buf && k < n; k++) f = (f ^ (unsigned char)buf[k]) * 1099511628211ull;
            free(buf);
            sum += f;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return sum;
}
static int tools_ready(void) { return root_file(L"toolchain\\path.txt"); }

/* The checks the window can make at once; Setup.ps1 still makes the real ones. */
static int game_ok(wchar_t *text)
{
    wchar_t g[MAX_PATH];
    get_path(s_game, g);
    if (!g[0]) {
        wcscpy(text, have_copy() ? L"not needed: the copy made by an earlier setup is used" : L"");
        return have_copy();
    }
    if (dir_exists(g)) {
        wchar_t sfo[MAX_PATH];
        swprintf(sfo, MAX_PATH, L"%ls\\PS3_GAME\\PARAM.SFO", g);
        const wchar_t *base = wcsrchr(g, L'\\');
        base = base ? base + 1 : g;
        if (!file_exists(sfo) && !_wcsicmp(base, L"PS3_GAME"))
            swprintf(sfo, MAX_PATH, L"%ls\\PARAM.SFO", g);
        if (!file_exists(sfo)) { wcscpy(text, L"no PS3_GAME folder in there"); return 0; }
        DWORD n = 0;
        char *buf = read_file(sfo, &n);
        int us = 0;
        for (DWORD i = 0; buf && i + 9 <= n && !us; i++) us = !memcmp(buf + i, "BLUS31431", 9);
        free(buf);
        wcscpy(text, us ? L"BLUS-31431 (USA) found" : L"this is not BLUS-31431: only the US release works");
        return us;
    }
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(g, GetFileExInfoStandard, &fa)) { wcscpy(text, L"file not found"); return 0; }
    unsigned long long size = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    unsigned gb = (unsigned)(size >> 30);
    if (gb < 1) { wcscpy(text, L"this file is too small to be the disc"); return 0; }
    swprintf(text, 256, L"disc image, %u GB (the setup checks it is BLUS-31431)", gb);
    return 1;
}

/* 1 ok, 0 bad, -1 none given. */
static int key_ok(wchar_t *text)
{
    wchar_t k[MAX_PATH];
    get_path(s_key, k);
    if (!k[0]) { wcscpy(text, L"none: only an already decrypted dump works without it"); return -1; }
    if (!file_exists(k)) { wcscpy(text, L"file not found"); return 0; }
    char *buf = read_file(k, NULL);
    int ok = 0;
    if (buf) {
        char *s = buf;
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
        size_t n = strlen(s);
        while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) n--;
        ok = n == 32;
        for (size_t i = 0; ok && i < n; i++)
            ok = (s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F');
        free(buf);
    }
    wcscpy(text, ok ? L"disc key found" : L"this is not a disc key (32 hexadecimal characters)");
    return ok;
}

/* 1 ok, 0 bad, -1 none given (the DLC are optional). */
static int dlc_ok(wchar_t *text)
{
    wchar_t d[MAX_PATH];
    get_path(s_dlc, d);
    if (!d[0]) { wcscpy(text, L"none (optional)"); return -1; }
    if (!dir_exists(d)) { wcscpy(text, L"folder not found"); return 0; }
    int n = diva_count_pkgs(d, 4);
    if (!n) { wcscpy(text, L"no DLC package (.pkg) in this folder"); return 0; }
    swprintf(text, 256, L"%d package(s) found%ls", n,
             !_wcsicmp(d, s_dlc_done) ? L", installed" : L", not installed yet");
    return 1;
}

/* A DLC folder picked but not installed yet: Install comes back, even once the game is built. */
static int dlc_pending(void)
{
    wchar_t d[MAX_PATH];
    get_path(s_dlc, d);
    return d[0] && _wcsicmp(d, s_dlc_done);
}

static void refresh(void)
{
    if (s_proc) return;
    wchar_t text[512], gp[MAX_PATH];
    int g = game_ok(text);
    get_path(s_game, gp);
    mark(s_game_check, !gp[0] && !have_copy() ? -1 : g, text);
    int k = key_ok(text);
    mark(s_key_check, k, text);
    int d = dlc_ok(text);
    mark(s_dlc_check, d, text);
    int ready = tools_ready();
    mark(s_tools_check, ready ? 1 : -1,
         ready ? L"build tools ready (toolchain folder)"
               : L"build tools: downloaded into the toolchain folder (about 300 MB), nothing is installed on Windows");
    int play = s_built && !dlc_pending();
    SetWindowTextW(s_go, play ? L"Play" : s_renew ? L"Update" : L"Install");
    EnableWindow(s_go, play || ((s_built || (g && k != 0)) && d != 0));
}

/* ------------------------------------------------------------ layout */
static void place(HWND h, int x, int y, int w, int hgt, int show)
{
    SetWindowPos(h, NULL, x, y, w, hgt, SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(h, show ? SW_SHOWNA : SW_HIDE);
}

/* Lays the window out top to bottom, the log log_h high (0: not shown); its height. */
static int arrange(int steps, int log_h)
{
    const int x = MARGIN_X, box = W - 170;
    int y = 14;
    place(s_icon, x, y, 40, 40, 1);
    place(s_title, x + 50, y, W - 50, 24, 1);
    place(s_sub, x + 51, y + 24, W - 51, 18, 1);
    y += 46;
    s_accent_y = y + 4;               /* painted in WM_PAINT */
    y += 4 + 3 + 10;
    place(s_intro, x, y, W, 48, 1);                                y += 48 + 12;
    place(s_game_label, x, y, W, 18, 1);                           y += 18 + 2;
    place(s_game, x, y, box, 23, 1);
    place(s_game_file, x + box + 6, y - 1, 80, 25, 1);
    place(s_game_folder, x + box + 92, y - 1, 80, 25, 1);          y += 25 + 3;
    place(s_game_check, x + 2, y, W, 18, 1);                       y += 18 + 8;
    place(s_key_label, x, y, W, 18, 1);                            y += 18 + 2;
    place(s_key, x, y, box, 23, 1);
    place(s_key_file, x + box + 6, y - 1, 80, 25, 1);              y += 25 + 3;
    place(s_key_check, x + 2, y, W, 18, 1);                        y += 18 + 8;
    place(s_dlc_label, x, y, W, 18, 1);                            y += 18 + 2;
    place(s_dlc, x, y, box, 23, 1);
    place(s_dlc_folder, x + box + 6, y - 1, 80, 25, 1);            y += 25 + 3;
    place(s_dlc_check, x + 2, y, W, 18, 1);                        y += 18 + 8;
    place(s_tools_check, x + 2, y, W, 18, 1);                      y += 18 + 6;
    place(s_shortcut, x, y, W, 20, 1);                             y += 20 + 8;
    if (steps) y += 4;
    for (int i = 0; i < NSTEPS; i++) {
        int col = i % 2, row = i / 2, cx = x + col * 260;
        place(s_marks[i], cx, y + row * 20, 16, 18, steps);
        place(s_names[i], cx + 18, y + row * 20, 230, 18, steps);
    }
    if (steps) y += ((NSTEPS + 1) / 2) * 20 + 4;
    y += 8;
    place(s_bar, x, y, W, 16, 1);                                  y += 16 + 4;
    place(s_status, x, y, W, 34, 1);                               y += 34 + 4;
    place(s_log, x, y, W, log_h, log_h > 0);
    if (log_h) y += log_h + 4;
    y += 12;
    int bw = 96, bh = 28;
    place(s_details, x, y, bw, bh, 1);
    place(s_report, x + bw + 8, y, 130, bh, GetPropW(s_report, L"show") != NULL);
    place(s_close, x + W - bw, y, bw, bh, 1);
    place(s_go, x + W - 2 * bw - 8, y, bw, bh, 1);
    return y + bh + 14;
}

/* The steps and the log take room only when shown. On a small screen the log is
 * lower, then takes the place of the steps, so that the buttons stay on it. */
static void layout(void)
{
    RECT r = { 0, 0, W + 2 * MARGIN_X, 0 }, at, screen;
    AdjustWindowRect(&r, (DWORD)GetWindowLongPtrW(s_win, GWL_STYLE), FALSE);
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(s_win, MONITOR_DEFAULTTONEAREST), &mi);
    screen = mi.rcWork;
    const int room = screen.bottom - screen.top - (r.bottom - r.top);
    int log_h = s_log_shown ? 200 : 0, y = arrange(s_steps_shown, log_h);
    if (y > room && log_h) {
        log_h = log_h - (y - room) > 80 ? log_h - (y - room) : 80;
        y = arrange(s_steps_shown, log_h);
        if (y > room) y = arrange(0, log_h);
    }
    GetWindowRect(s_win, &at);
    const int h = y + r.bottom - r.top;
    int top = at.top;
    if (top + h > screen.bottom) top = screen.bottom - h;
    if (top < screen.top) top = screen.top;
    SetWindowPos(s_win, NULL, at.left, top, r.right - r.left, h, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(s_win, NULL, TRUE);
}

static void show_report(int show)
{
    if (show) SetPropW(s_report, L"show", (HANDLE)1); else RemovePropW(s_report, L"show");
    ShowWindow(s_report, show ? SW_SHOWNA : SW_HIDE);
}

static void show_log(int show)
{
    s_log_shown = show;
    SetWindowTextW(s_details, show ? L"Hide details" : L"Show details");
    layout();
    if (show) {
        int n = GetWindowTextLengthW(s_log);
        SendMessageW(s_log, EM_SETSEL, n, n);
        SendMessageW(s_log, EM_SCROLLCARET, 0, 0);
    }
}

/* ------------------------------------------------------------ pickers */
static void pick_file(HWND box, const wchar_t *filter)
{
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { sizeof ofn };
    ofn.hwndOwner = s_win;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER;
    if (GetOpenFileNameW(&ofn)) SetWindowTextW(box, file);
}

static void pick_folder(HWND box, const wchar_t *title)
{
    BROWSEINFOW bi = { 0 };
    bi.hwndOwner = s_win;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi);
    if (!id) return;
    wchar_t path[MAX_PATH];
    if (SHGetPathFromIDListW(id, path)) SetWindowTextW(box, path);
    CoTaskMemFree(id);
}

/* ------------------------------------------------------------ setup.ini */
/* The paths picked last time (setup.ini beside the setup), so a setup that
 * stopped starts again without picking the files again. */
static void load_paths(void)
{
    wchar_t ini[MAX_PATH];
    path_join(ini, L"setup.ini");
    char *buf = read_file(ini, NULL);
    if (!buf) return;
    char *s = buf;
    if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s += 3;
    for (char *line = strtok(s, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (!strncmp(line, "dlcdone=", 8)) {
            if (!MultiByteToWideChar(CP_UTF8, 0, line + 8, -1, s_dlc_done, MAX_PATH)) s_dlc_done[0] = 0;
            continue;
        }
        if (!strncmp(line, "release=", 8)) { s_release = strtoull(line + 8, NULL, 16); continue; }
        HWND box = !strncmp(line, "game=", 5) ? s_game : !strncmp(line, "dkey=", 5) ? s_key
                 : !strncmp(line, "dlc=", 4) ? s_dlc : NULL;
        if (!box) continue;
        wchar_t w[MAX_PATH * 2];
        if (MultiByteToWideChar(CP_UTF8, 0, strchr(line, '=') + 1, -1, w, MAX_PATH * 2) &&
            !(have_copy() && GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES))    /* deleted since, and not needed any more */
            SetWindowTextW(box, w);
    }
    free(buf);
}

static void save_paths(void)
{
    wchar_t ini[MAX_PATH], g[MAX_PATH], k[MAX_PATH], d[MAX_PATH], text[MAX_PATH * 4 + 64];
    path_join(ini, L"setup.ini");
    get_path(s_game, g);
    get_path(s_key, k);
    get_path(s_dlc, d);
    swprintf(text, MAX_PATH * 4 + 64, L"game=%ls\r\ndkey=%ls\r\ndlc=%ls\r\ndlcdone=%ls\r\nrelease=%llx\r\n", g, k, d, s_dlc_done, s_release);
    write_utf8(ini, text);
}

/* ------------------------------------------------------------ child processes */
/* Backslashes before the closing quote are doubled (Windows argument rules),
 * or a drive root such as E:\ would escape the quote and swallow the next argument. */
static void append_quoted(wchar_t *cmd, size_t cap, const wchar_t *prefix, const wchar_t *value)
{
    size_t len = wcslen(cmd);
    wchar_t v[MAX_PATH * 2];
    size_t j = 0;
    for (const wchar_t *p = value; *p && j < MAX_PATH; p++) if (*p != L'"') v[j++] = *p;
    v[j] = 0;
    size_t n = 0;
    while (n < j && v[j - 1 - n] == L'\\') n++;
    swprintf(cmd + len, cap - len, L" \"%ls%ls", prefix, v);
    len = wcslen(cmd);
    for (size_t i = 0; i < n && len + 2 < cap; i++) cmd[len++] = L'\\';
    if (len + 2 < cap) { cmd[len++] = L'"'; cmd[len] = 0; }
}

/* A tools\*.cmd script through cmd.exe, without a window. out: its merged
 * stdout/stderr (read end), or NULL to let them go nowhere. */
static HANDLE run_script(const wchar_t *script, const wchar_t *args, HANDLE *out, DWORD *pid)
{
    static wchar_t cmd[8192];
    swprintf(cmd, 8192, L"cmd.exe /d /s /c \"\"%ls\\tools\\%ls\"%ls\"", s_root, script, args);
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE rd = NULL, wr = NULL;
    if (out && !CreatePipe(&rd, &wr, &sa, 0)) return NULL;
    if (rd) SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = si.hStdError = wr ? wr : nul;
    PROCESS_INFORMATION pi;
    BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, s_root, &si, &pi);
    if (wr) CloseHandle(wr);
    CloseHandle(nul);
    if (!ok) { if (rd) CloseHandle(rd); return NULL; }
    CloseHandle(pi.hThread);
    if (out) *out = rd;
    if (pid) *pid = pi.dwProcessId;
    return pi.hProcess;
}

/* A side job of tools\setup-tasks.ps1; NULL when it worked, else what it printed. */
static const wchar_t *task(const wchar_t *args)
{
    static wchar_t msg[1024];
    HANDLE rd = NULL;
    HANDLE p = run_script(L"setup-task.cmd", args, &rd, NULL);
    if (!p) return L"the script could not start";
    char buf[4096];
    DWORD total = 0, got;
    while (total < sizeof buf - 1 && ReadFile(rd, buf + total, sizeof buf - 1 - total, &got, NULL) && got) total += got;
    char sink[512];
    while (ReadFile(rd, sink, sizeof sink, &got, NULL) && got) { }
    buf[total] = 0;
    CloseHandle(rd);
    WaitForSingleObject(p, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(p, &code);
    CloseHandle(p);
    if (code == 0) return NULL;
    while (total && (buf[total - 1] == '\r' || buf[total - 1] == '\n' || buf[total - 1] == ' ')) buf[--total] = 0;
    if (!total || !MultiByteToWideChar(CP_UTF8, 0, buf, -1, msg, 1024)) swprintf(msg, 1024, L"exit code %lu", code);
    return msg;
}

/* Reads the setup step's output, one line per message to the window. */
static DWORD WINAPI reader(LPVOID arg)
{
    HANDLE rd = (HANDLE)arg;
    char buf[4096], line[8192];
    size_t len = 0;
    DWORD got;
    for (;;) {
        BOOL more = ReadFile(rd, buf, sizeof buf, &got, NULL) && got;
        for (DWORD i = 0; more && i < got; i++) {
            char c = buf[i];
            if (c == '\n' || len == sizeof line - 1) {
                while (len && line[len - 1] == '\r') len--;
                line[len] = 0;
                int n = MultiByteToWideChar(CP_UTF8, 0, line, -1, NULL, 0);
                wchar_t *w = malloc((n > 0 ? n : 1) * sizeof *w);
                if (w) {
                    if (!MultiByteToWideChar(CP_UTF8, 0, line, -1, w, n)) w[0] = 0;
                    if (!PostMessageW(s_win, WM_APP_LINE, 0, (LPARAM)w)) free(w);
                }
                len = 0;
                if (c != '\n') line[len++] = c;
            } else line[len++] = c;
        }
        if (!more) break;
    }
    CloseHandle(rd);
    return 0;
}

static HANDLE s_reader;

/* The exit comes after the last lines: the reader is given a moment to finish
 * (not forever: a program the step left running may still hold the pipe). */
static DWORD WINAPI waiter(LPVOID arg)
{
    HANDLE p = (HANDLE)arg;
    WaitForSingleObject(p, INFINITE);
    WaitForSingleObject(s_reader, 3000);
    CloseHandle(s_reader);
    DWORD code = 1;
    GetExitCodeProcess(p, &code);
    PostMessageW(s_win, WM_APP_EXIT, code, 0);
    return 0;
}

/* ------------------------------------------------------------ the run */
static void set_busy(int busy)
{
    EnableWindow(s_go, !busy);
    HWND inputs[] = { s_game, s_key, s_dlc, s_shortcut, s_game_file, s_game_folder, s_key_file, s_dlc_folder, s_report };
    for (size_t i = 0; i < sizeof inputs / sizeof *inputs; i++) EnableWindow(inputs[i], !busy);
    SetWindowTextW(s_close, busy ? L"Cancel" : L"Close");
}

static void step(int i)
{
    if (i <= s_current) return;
    s_current = i;
    for (int s = 0; s < NSTEPS; s++) {
        if (s < i) { SetWindowTextW(s_marks[s], L"\u2713"); set_color(s_marks[s], OK_C); }
        else if (s == i) { SetWindowTextW(s_marks[s], L"\u25B6"); set_color(s_marks[s], TEAL); }
    }
}

static void start(void)
{
    save_paths();
    wchar_t args[MAX_PATH * 4] = L"", g[MAX_PATH], k[MAX_PATH], d[MAX_PATH];
    get_path(s_game, g);
    get_path(s_key, k);
    get_path(s_dlc, d);
    if (g[0]) append_quoted(args, MAX_PATH * 4, L"--game=", g);
    if (k[0]) append_quoted(args, MAX_PATH * 4, L"--dkey=", k);
    if (d[0]) append_quoted(args, MAX_PATH * 4, L"--dlc=", d);

    SetWindowTextW(s_log, L"");
    SendMessageW(s_bar, PBM_SETPOS, 0, 0);
    s_current = -1;
    for (int i = 0; i < NSTEPS; i++) { SetWindowTextW(s_marks[i], L"\u25CB"); set_color(s_marks[i], NOTE_C); }
    s_steps_shown = 1;
    show_report(0);
    layout();

    HANDLE rd = NULL;
    s_proc = run_script(L"prepare.cmd", args, &rd, &s_pid);
    if (!s_proc) { say(L"The setup step could not start (tools\\prepare.cmd).", BAD_C); return; }
    set_busy(1);
    say(L"Starting...", TEXT_C);
    s_reader = CreateThread(NULL, 0, reader, rd, 0, NULL);
    CloseHandle(CreateThread(NULL, 0, waiter, s_proc, 0, NULL));
}

static void on_line(wchar_t *line)
{
    if (!wcsncmp(line, L"progress ", 9)) {
        wchar_t *end;
        double f = wcstod(line + 9, &end);
        if (end != line + 9) {
            int pos = (int)(f * 1000);
            SendMessageW(s_bar, PBM_SETPOS, pos < 0 ? 0 : pos > 1000 ? 1000 : pos, 0);
            step(f >= 1 ? NSTEPS : f >= 0.5 ? NSTEPS - 1 : (int)(f / 0.05 + 0.5));
        }
        const wchar_t *text = *end == L' ' ? end + 1 : L"";
        if (*text) say(text, TEXT_C);
        wchar_t buf[2048];
        swprintf(buf, 2048, L"== %ls", text);
        append(buf);
    } else if (!wcsncmp(line, L"wrong-input ", 12)) {
        wchar_t *field = line + 12, *reason = wcschr(field, L' ');
        reason = reason ? reason + 1 : line;
        append(reason);
        SetFocus(!wcsncmp(field, L"dkey ", 5) ? s_key : !wcsncmp(field, L"dlc ", 4) ? s_dlc : s_game);
        MessageBoxW(s_win, reason, L"Project DIVA F 2nd - Setup", MB_OK | MB_ICONWARNING);
    } else append(line);
}

static void launcher_path(wchar_t *exe)
{
    /* From the setup, build.cmd leaves DivaF2nd.exe in port\build; it has to
     * sit at the root, where it finds the game. */
    wchar_t built[MAX_PATH];
    path_join(exe, L"DivaF2nd.exe");
    path_join(built, L"port\\build\\DivaF2nd.exe");
    if (!file_exists(exe) && file_exists(built)) CopyFileW(built, exe, TRUE);
}

static void on_exit(DWORD code)
{
    CloseHandle(s_proc);
    s_proc = NULL;
    set_busy(0);
    if (s_stopping) return;
    s_built = code == 0;
    if (s_built) {
        get_path(s_dlc, s_dlc_done);
        s_release = release_mark();
        save_paths();
        step(NSTEPS);
        SendMessageW(s_bar, PBM_SETPOS, 1000, 0);
        say(L"Ready to play. Press F1 in the game for the options.", OK_C);
        if (SendMessageW(s_shortcut, BM_GETCHECK, 0, 0) == BST_CHECKED) {
            const wchar_t *err = task(L" shortcut");
            if (err) {
                wchar_t buf[1200];
                swprintf(buf, 1200, L"The desktop shortcut could not be made: %ls", err);
                append(buf);
            }
        }
    } else {
        if (s_current >= 0 && s_current < NSTEPS) { SetWindowTextW(s_marks[s_current], L"\u2717"); set_color(s_marks[s_current], BAD_C); }
        say(L"The setup stopped. The details below say why; press the button to pick up where it stopped.", BAD_C);
        show_report(1);
        show_log(1);
    }
    refresh();
    if (s_built && s_update) DestroyWindow(s_win);
}

/* DivaF2nd-report.zip on the desktop: the setup's log, the game's logs and
 * what the PC is. Nothing of the game itself. */
static void make_report(void)
{
    wchar_t dir[MAX_PATH], file[MAX_PATH];
    path_join(dir, L"logs");
    CreateDirectoryW(dir, NULL);
    path_join(file, L"logs\\setup.log");
    wchar_t *text = get_text(s_log);
    int ok = text && write_utf8(file, text);
    free(text);
    if (!ok) { say(L"The report could not be made: logs\\setup.log could not be written.", BAD_C); return; }
    HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    const wchar_t *err = task(L" report");
    SetCursor(old);
    if (!err) say(L"DivaF2nd-report.zip is on your desktop: attach it to an issue on GitHub, with what you were doing.", TEXT_C);
    else {
        wchar_t buf[1200];
        swprintf(buf, 1200, L"The report could not be made: %ls", err);
        say(buf, BAD_C);
    }
}

static void play(void)
{
    wchar_t exe[MAX_PATH];
    launcher_path(exe);
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    wchar_t cmd[MAX_PATH + 2];
    swprintf(cmd, MAX_PATH + 2, L"\"%ls\"", exe);
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, s_root, &si, &pi)) {
        wchar_t buf[MAX_PATH + 64];
        swprintf(buf, MAX_PATH + 64, L"The game could not start:\n%ls", exe);
        MessageBoxW(s_win, buf, L"Project DIVA F 2nd - Setup", MB_OK | MB_ICONERROR);
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    DestroyWindow(s_win);
}

/* ------------------------------------------------------------ window */
static HWND make(const wchar_t *cls, const wchar_t *text, DWORD style, int id, HFONT font)
{
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | style, 0, 0, 10, 10, s_win,
                             (HMENU)(INT_PTR)id, s_inst, NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)font, FALSE);
    return h;
}
static HWND label(const wchar_t *text, HFONT font, COLORREF c)
{
    HWND h = make(L"STATIC", text, SS_LEFT | SS_NOPREFIX, 0, font);
    if (c != (COLORREF)-1) set_color(h, c);
    return h;
}
static HWND button(const wchar_t *text, int id, DWORD style)
{
    return make(L"BUTTON", text, WS_TABSTOP | style, id, s_font);
}

static void create_controls(void)
{
    s_icon = make(L"STATIC", NULL, SS_ICON | SS_REALSIZEIMAGE, 0, s_font);
    HICON big = LoadImageW(s_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 40, 40, 0);
    SendMessageW(s_icon, STM_SETICON, (WPARAM)big, 0);
    s_title = label(L"Hatsune Miku: Project DIVA F 2nd", s_big, (COLORREF)-1);
    s_sub = label(L"PC version: native recompilation", s_font, TEAL);
    s_intro = label(L"This setup builds the PC version of the game on this computer from your own copy: the US disc "
                    L"BLUS-31431, dumped from your PS3. Nothing of the game is downloaded. The first build takes about an "
                    L"hour and 15 GB; later builds reuse what is done.", s_font, (COLORREF)-1);
    s_game_label = label(L"Disc image (.iso) or extracted folder", s_bold, (COLORREF)-1);
    s_game = make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, ID_GAME, s_font);
    s_game_file = button(L"Browse...", ID_GAME_FILE, BS_PUSHBUTTON);
    s_game_folder = button(L"Folder...", ID_GAME_FOLDER, BS_PUSHBUTTON);
    s_game_check = label(L"", s_font, NOTE_C);
    s_key_label = label(L"Disc key (.dkey), for an encrypted dump such as a Redump ISO", s_bold, (COLORREF)-1);
    s_key = make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, ID_KEY, s_font);
    s_key_file = button(L"Browse...", ID_KEY_FILE, BS_PUSHBUTTON);
    s_key_check = label(L"", s_font, NOTE_C);
    s_dlc_label = label(L"DLC (optional): the folder holding your DLC packages (.pkg)", s_bold, (COLORREF)-1);
    s_dlc = make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, ID_DLC, s_font);
    s_dlc_folder = button(L"Folder...", ID_DLC_FOLDER, BS_PUSHBUTTON);
    s_dlc_check = label(L"", s_font, NOTE_C);
    s_tools_check = label(L"", s_font, NOTE_C);
    s_shortcut = button(L"Create a desktop shortcut", ID_SHORTCUT, BS_AUTOCHECKBOX);
    SendMessageW(s_shortcut, BM_SETCHECK, BST_CHECKED, 0);
    for (int i = 0; i < NSTEPS; i++) {
        s_marks[i] = label(L"\u25CB", s_font, NOTE_C);
        s_names[i] = label(STEP_NAMES[i], s_font, (COLORREF)-1);
    }
    s_bar = make(PROGRESS_CLASSW, NULL, 0, 0, s_font);
    SendMessageW(s_bar, PBM_SETRANGE32, 0, 1000);
    s_status = label(L"", s_font, (COLORREF)-1);
    s_log = make(L"EDIT", L"", WS_BORDER | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL, 0, s_mono);
    SendMessageW(s_log, EM_SETLIMITTEXT, 0x7FFFFFFE, 0);
    s_details = button(L"Show details", ID_DETAILS, BS_PUSHBUTTON);
    s_report = button(L"Report a problem...", ID_REPORT, BS_PUSHBUTTON);
    s_go = button(L"Install", IDOK, BS_DEFPUSHBUTTON);
    SendMessageW(s_go, WM_SETFONT, (WPARAM)s_bold, FALSE);
    s_close = button(L"Close", ID_CLOSE, BS_PUSHBUTTON);
}

static int ask_stop(void)
{
    if (!s_proc) return 1;
    if (MessageBoxW(s_win, L"Stop the setup? The next one picks up where this one stopped.", L"Project DIVA F 2nd - Setup",
                    MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
    s_stopping = 1;
    /* The whole tree: Setup.ps1, RPCS3, the compiler. */
    wchar_t args[32];
    swprintf(args, 32, L" stop %lu", s_pid);
    task(args);
    return 1;
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_GAME: case ID_KEY: case ID_DLC: if (HIWORD(wp) == EN_CHANGE) refresh(); return 0;
        case ID_GAME_FILE: pick_file(s_game, L"PS3 disc image (*.iso)\0*.iso\0All files (*.*)\0*.*\0"); return 0;
        case ID_GAME_FOLDER: pick_folder(s_game, L"Choose the folder holding PS3_GAME"); return 0;
        case ID_DLC_FOLDER: pick_folder(s_dlc, L"Choose the folder holding your DLC packages (.pkg)"); return 0;
        case ID_KEY_FILE: pick_file(s_key, L"Disc key (*.dkey)\0*.dkey\0All files (*.*)\0*.*\0"); return 0;
        case ID_DETAILS: show_log(!s_log_shown); return 0;
        case ID_REPORT: make_report(); return 0;
        case IDOK: if (IsWindowEnabled(s_go)) { if (s_built && !dlc_pending()) play(); else start(); } return 0;
        case ID_CLOSE: PostMessageW(h, WM_CLOSE, 0, 0); return 0;
        }
        break;
    case WM_APP_LINE: {
        wchar_t *line = (wchar_t *)lp;
        on_line(line);
        free(line);
        return 0;
    }
    case WM_APP_EXIT: on_exit((DWORD)wp); return 0;
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        LONG_PTR c = GetWindowLongPtrW((HWND)lp, GWLP_USERDATA);
        SetTextColor(dc, c ? (COLORREF)(c - 1) : TEXT_C);
        SetBkColor(dc, GetSysColor(COLOR_WINDOW));
        return (LRESULT)s_bg;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r = { MARGIN_X, s_accent_y, MARGIN_X + W, s_accent_y + 3 };
        HBRUSH b = CreateSolidBrush(ACCENT);
        FillRect(dc, &r, b);
        DeleteObject(b);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CLOSE:
        if (ask_stop()) DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static HFONT font(const wchar_t *face, int pt10, int weight)
{
    HDC dc = GetDC(NULL);
    int px = -MulDiv(pt10, GetDeviceCaps(dc, LOGPIXELSY), 720);
    ReleaseDC(NULL, dc);
    return CreateFontW(px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}

/* What the window says when it opens. */
static void opening(void)
{
    load_paths();
    const int built = root_file(L"port\\build\\prepare.done") && root_file(L"port\\build\\MyGameRecomp.exe");
    s_built = !s_update && built && s_release == release_mark();
    s_renew = !s_built && have_copy() && root_file(L"port\\build\\MyGameRecomp.exe");
    show_report(built);    /* the game's own logs go in the report too */
    if (s_built) {
        SendMessageW(s_bar, PBM_SETPOS, 1000, 0);
        say(L"The game is installed.", TEXT_C);
    } else if (s_renew) {
        SetWindowTextW(s_intro, L"This version of the PC port has to be built on this computer. It is made from the game files already "
                                L"in this folder: your disc is not needed again. It takes about 10 minutes.");
        SendMessageW(s_shortcut, BM_SETCHECK, BST_UNCHECKED, 0);    /* chosen at the installation */
        say(L"Press Update to finish the update. Your saves and settings are kept.", TEXT_C);
    }
    refresh();
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show)
{
    (void)prev;
    s_update = args && wcsstr(args, L"--update") != NULL;
    s_inst = inst;
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    GetModuleFileNameW(NULL, s_root, MAX_PATH);
    wchar_t *slash = wcsrchr(s_root, L'\\');
    if (slash) *slash = 0;

    s_font = font(L"Segoe UI", 90, FW_NORMAL);
    s_bold = font(L"Segoe UI", 90, FW_BOLD);
    s_big = font(L"Segoe UI", 130, FW_BOLD);
    s_mono = font(L"Consolas", 85, FW_NORMAL);
    s_bg = GetSysColorBrush(COLOR_WINDOW);

    WNDCLASSEXW wc = { sizeof wc };
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"DivaF2ndSetup";
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    s_win = CreateWindowExW(0, wc.lpszClassName, L"Project DIVA F 2nd - Setup", style,
                            CW_USEDEFAULT, CW_USEDEFAULT, 640, 600, NULL, NULL, inst, NULL);
    create_controls();

    opening();
    if (!root_file(L"tools\\prepare.cmd")) {
        EnableWindow(s_go, FALSE);
        say(L"Start this program from the DivaF2ndRecomp folder: tools\\prepare.cmd is not here.", BAD_C);
    }
    layout();

    /* Centered on the screen. */
    RECT r;
    GetWindowRect(s_win, &r);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    SetWindowPos(s_win, NULL, (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2,
                 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(s_win, show);
    SetFocus(s_game);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(s_win, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return s_update && !s_built;
}
