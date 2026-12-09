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
 * starts the game straight away next time; holding Shift brings it back.
 * F1 in the game opens the same options (port/options_menu.c). */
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
    (void)inst; (void)prev; (void)show;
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
    diva_options_load(s_ini, &s_opt);
    if (!s_opt.skip || (GetKeyState(VK_SHIFT) & 0x8000)) {
        SetProcessDPIAware();
        if (!diva_options_dialog(NULL, &s_opt, 0)) return 0;
        diva_options_save(s_ini, &s_opt);
    }
    /* The options; variables already set in the environment still win. */
    set_default(L"DIVA_60FPS", s_opt.fps60 ? L"1" : L"0");
    set_default(L"PS3_FULLSCREEN", s_opt.fullscreen ? L"1" : L"0");
    set_default(L"PS3_WINDOW_SIZE", diva_window_sizes[s_opt.size]);
    SetEnvironmentVariableW(L"DIVA_SETTINGS", s_ini);   /* the F1 menu in the game */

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
