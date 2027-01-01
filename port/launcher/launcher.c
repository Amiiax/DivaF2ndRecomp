/* DivaF2nd.exe: double-click launcher for the port.
 *
 * Sits at the repository root (build.cmd copies it there), sets the same
 * environment as run.cmd and starts port\build\MyGameRecomp.exe on
 * game\PS3_GAME\USRDIR\EBOOT.elf without a console window. The game's output
 * goes to run.log / run.err next to the launcher. Variables already set in the
 * environment win, so run.cmd-style overrides still work.
 *
 * The options (settings.ini next to the launcher) are changed in the game,
 * with F1 (port/options_menu.cpp).
 *
 * DLC packages (.pkg) dropped in the dlc folder are installed before the game
 * starts (install_dlc).
 *
 * RecompLauncher (recomplauncher.json):
 *   DivaF2nd.exe --prepare --game=<iso or folder> [--install-tools]
 *     runs tools\Prepare.ps1 without a window (Setup.ps1, then build.cmd) and
 *     passes its progress lines and exit code on.
 *   With RECOMPLAUNCHER_DATA set, the settings, keys, saves, shader cache and
 *     log go under that folder, and the launcher waits for the game so its
 *     exit code reaches RecompLauncher. Without it nothing changes. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#include "options.h"

static DivaOptions s_opt;
static wchar_t s_ini[MAX_PATH];

static void set_default(const wchar_t *name, const wchar_t *value)
{
    if (GetEnvironmentVariableW(name, NULL, 0) == 0)
        SetEnvironmentVariableW(name, value);
}

/* Exit codes, explained to the player by recomplauncher.json. */
enum { EXIT_NOT_BUILT = 2, EXIT_NO_GAME = 3, EXIT_NO_START = 4 };

static int s_under_launcher;    /* RECOMPLAUNCHER=1: no message boxes */

static int fail(int code, const wchar_t *what, const wchar_t *path)
{
    if (!s_under_launcher) {
        wchar_t msg[1024];
        swprintf(msg, 1024, L"%ls\n\n%ls", what, path);
        MessageBoxW(NULL, msg, L"Project DIVA F 2nd", MB_ICONERROR);
    }
    return code;
}

static HANDLE open_log(const wchar_t *path)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };   /* inheritable */
    return CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

/* --prepare: RecompLauncher's setup step. tools\prepare.cmd (which runs
 * Prepare.ps1) gets the whole command line (it skips --prepare) and our
 * stdout/stderr, so its progress lines reach the launcher; its exit code is
 * ours. /s: cmd drops the outer quotes and keeps the rest as written. */
static int prepare(const wchar_t *root, const wchar_t *args)
{
    static wchar_t cmd[32768];
    swprintf(cmd, 32768, L"cmd.exe /d /s /c \"\"%ls\\tools\\prepare.cmd\" %ls\"", root, args);
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, root, &si, &pi))
        return EXIT_NO_START;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)code;
}

/* New .pkg files in the dlc folder (next to settings.ini): tools\Install-Dlc.ps1
 * installs them, in a console that shows its progress, and moves each one to
 * dlc\_installed or dlc\_failed. The game starts whatever happens. */
static void install_dlc(const wchar_t *root, const wchar_t *base)
{
    static wchar_t cmd[4 * MAX_PATH];
    wchar_t dlc[MAX_PATH], title[] = L"Project DIVA F 2nd - installing DLC";
    swprintf(dlc, MAX_PATH, L"%ls\\dlc", base);
    CreateDirectoryW(dlc, NULL);
    if (!diva_count_pkgs(dlc, 4)) return;
    swprintf(cmd, sizeof cmd / sizeof *cmd,
             L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%ls\\tools\\Install-Dlc.ps1\" -Dlc \"%ls\" -Inbox",
             root, dlc);
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    si.lpTitle = title;
    if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, s_under_launcher ? CREATE_NO_WINDOW : CREATE_NEW_CONSOLE,
                       NULL, root, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (code && !s_under_launcher) {
        wchar_t msg[1024];
        swprintf(msg, 1024, L"Some DLC could not be installed. The game starts without them.\n\n"
                            L"The reason is in:\n%ls\\install.log", dlc);
        MessageBoxW(NULL, msg, L"Project DIVA F 2nd", MB_ICONWARNING);
    }
}

/* The version in an executable's properties (app.rc), 0: none. */
static ULONGLONG file_version(const wchar_t *path)
{
    static BYTE buf[8192];
    VS_FIXEDFILEINFO *v;
    UINT n;
    if (!GetFileVersionInfoW(path, 0, sizeof buf, buf) || !VerQueryValueW(buf, L"\\", (void **)&v, &n)) return 0;
    return (ULONGLONG)v->dwFileVersionMS << 32 | v->dwFileVersionLS;
}

/* The setup window, for a game that is not built or not up to date: 0 once the game is built, 1 when the
 * player closed it, -1 when it could not be opened. */
static int run_setup(const wchar_t *root)
{
    wchar_t setup[MAX_PATH], cmd[MAX_PATH + 16];
    swprintf(setup, MAX_PATH, L"%ls\\DivaF2nd Setup.exe", root);
    swprintf(cmd, MAX_PATH + 16, L"\"%ls\" --update", setup);
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(setup, cmd, NULL, NULL, FALSE, 0, NULL, root, &si, &pi)) return -1;
    DWORD code = 1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code != 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show)
{
    (void)inst; (void)prev; (void)show;
    wchar_t root[MAX_PATH], exe[MAX_PATH], elf[MAX_PATH], vfs[MAX_PATH],
            out[MAX_PATH], err[MAX_PATH], data[MAX_PATH], cmd[2 * MAX_PATH + 1024];

    GetModuleFileNameW(NULL, root, MAX_PATH);
    *wcsrchr(root, L'\\') = 0;                    /* directory of the launcher */

    if (args && !wcsncmp(args, L"--prepare", 9) && (!args[9] || args[9] == L' '))
        return prepare(root, args);

    wchar_t flag[8];
    s_under_launcher = GetEnvironmentVariableW(L"RECOMPLAUNCHER", flag, 8) == 1 && flag[0] == L'1';
    /* RecompLauncher's data folder ({data}): everything the game writes. */
    DWORD dn = GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA", data, MAX_PATH);
    const int in_data = dn > 0 && dn < MAX_PATH - 64;

    swprintf(exe, MAX_PATH, L"%ls\\port\\build\\MyGameRecomp.exe", root);
    swprintf(elf, MAX_PATH, L"%ls\\game\\PS3_GAME\\USRDIR\\EBOOT.elf", root);
    swprintf(vfs, MAX_PATH, L"%ls\\game", root);
    if (in_data) {
        /* One log, stdout and stderr together, where RecompLauncher looks. */
        swprintf(out, MAX_PATH, L"%ls\\logs", data);
        CreateDirectoryW(out, NULL);
        swprintf(out, MAX_PATH, L"%ls\\logs\\run.log", data);
        err[0] = 0;
    } else {
        swprintf(out, MAX_PATH, L"%ls\\run.log", root);
        swprintf(err, MAX_PATH, L"%ls\\run.err", root);
    }

    /* Never built, or a new release, which replaces this launcher but not the game built on
     * this PC. RecompLauncher builds it itself, except in a folder the player set up by hand. */
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    if ((file_version(exe) != file_version(self) || GetFileAttributesW(elf) == INVALID_FILE_ATTRIBUTES)
        && run_setup(root) == 1) return 0;
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES)
        return fail(EXIT_NOT_BUILT, L"The port is not built (run build.cmd):", exe);
    if (file_version(exe) != file_version(self))
        return fail(EXIT_NOT_BUILT, L"The update is not built yet: open DivaF2nd Setup.exe and press Update (or run "
                                    L"tools\\Setup.ps1, then build.cmd). Your saves and settings are kept.", exe);
    if (GetFileAttributesW(elf) == INVALID_FILE_ATTRIBUTES)
        return fail(EXIT_NO_GAME, L"Game files not found (run tools\\Setup.ps1):", elf);

    install_dlc(root, in_data ? data : root);

    swprintf(s_ini, MAX_PATH, L"%ls\\settings.ini", in_data ? data : root);
    diva_options_load(s_ini, &s_opt);
    /* The options; variables already set in the environment still win. */
    set_default(L"DIVA_60FPS", s_opt.fps60 ? L"1" : L"0");
    set_default(L"PS3_FULLSCREEN", s_opt.fullscreen ? L"1" : L"0");
    set_default(L"PS3_WINDOW_SIZE", diva_window_sizes[s_opt.size]);
    set_default(L"PS3_RENDER_HEIGHT", diva_render_heights[s_opt.res]);
    SetEnvironmentVariableW(L"DIVA_SETTINGS", s_ini);   /* the F1 menu in the game */

    /* Same switches as run.cmd; see the comments there. */
    set_default(L"PS3_LWCOND_BLOCKING", L"1");
    set_default(L"PS3_AUDIO_EVEN_PACE", L"1");
    set_default(L"RSX_OVERLAP", L"1");
    /* The runtime logs every guest event when stderr goes to a file (run.err):
     * ~280 MB an hour of play. Errors and warnings are written either way;
     * PS3_VERBOSE=1 brings the event lines back. */
    set_default(L"PS3_VERBOSE", L"0");
    set_default(L"PS3_VFS_ROOT", vfs);
    swprintf(cmd, MAX_PATH, L"%ls\\keys.ini", in_data ? data : root);
    set_default(L"PAD_KEYMAP_FILE", cmd);       /* missing: the default keys */
    if (in_data) {
        swprintf(cmd, MAX_PATH, L"%ls\\gamedata", data);     /* saves, trophies */
        set_default(L"PS3_GAMEDATA_ROOT", cmd);
        swprintf(cmd, MAX_PATH, L"%ls\\cache", data);
        CreateDirectoryW(cmd, NULL);
        swprintf(cmd, MAX_PATH, L"%ls\\cache\\shadercache", data);
        set_default(L"RSX_SHADER_CACHE", cmd);
    }
    /* Safety caps, never lifted here. PS3_CPU_CAP is left to the game
     * (port/main.cpp), which sizes it to this PC's processor count. */
    set_default(L"PS3_MEM_CAP_MB", L"6144");

    swprintf(cmd, sizeof cmd / sizeof *cmd, L"\"%ls\" \"%ls\" %ls", exe, elf, args ? args : L"");

    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = NULL;
    si.hStdOutput = open_log(out);
    si.hStdError = err[0] ? open_log(err) : si.hStdOutput;

    BOOL ok = CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                             NULL, root, &si, &pi);
    if (si.hStdOutput != INVALID_HANDLE_VALUE) CloseHandle(si.hStdOutput);
    if (si.hStdError != si.hStdOutput && si.hStdError != INVALID_HANDLE_VALUE)
        CloseHandle(si.hStdError);
    if (!ok)
        return fail(EXIT_NO_START, L"Could not start the game:", exe);
    /* Stay until the game exits: RecompLauncher counts play time and backs
     * the saves up then, and on its own a crash would otherwise just make the
     * window vanish. A Windows exception code (0xC0000005...) or abort() (3)
     * gets a message saying where the logs are; a kill (Task Manager: 1 or
     * 0xFFFFFFFF) and a normal quit (0) do not. */
    DWORD code = 0;
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!s_under_launcher && ((code >= 0x80000000u && code != 0xFFFFFFFFu) || code == 3)) {
        /* run.log / run.err are rewritten on the next start: keep a copy. */
        wchar_t dir[MAX_PATH], keep_out[MAX_PATH], keep_err[MAX_PATH];
        SYSTEMTIME t; GetLocalTime(&t);
        swprintf(dir, MAX_PATH, L"%ls\\crashes", root);
        CreateDirectoryW(dir, NULL);
        swprintf(keep_out, MAX_PATH, L"%ls\\%04d-%02d-%02d_%02d-%02d-%02d_run.log", dir,
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        swprintf(keep_err, MAX_PATH, L"%ls\\%04d-%02d-%02d_%02d-%02d-%02d_run.err", dir,
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        if (CopyFileW(out, keep_out, FALSE)) wcscpy(out, keep_out);
        if (err[0] && CopyFileW(err, keep_err, FALSE)) wcscpy(err, keep_err);
        wchar_t msg[2048];
        swprintf(msg, 2048,
                 L"The game stopped unexpectedly (error 0x%08X).\n\n"
                 L"What it printed is in:\n%ls\n%ls\n\n"
                 L"To report it, \"Report a problem...\" in DivaF2nd Setup.exe puts these files in a zip on the desktop.",
                 (unsigned)code, out, err);
        MessageBoxW(NULL, msg, L"Project DIVA F 2nd", MB_ICONERROR);
    }
    return (int)code;
}
