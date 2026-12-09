/* F1 in the game window: the launcher's options window (launcher/options.c),
 * on a thread of its own so the game keeps running behind it. Display mode
 * and window size apply at once; the frame rate is saved for the next start.
 * The settings file is the launcher's (DIVA_SETTINGS), else settings.ini at
 * the repository root (two levels above port\build\MyGameRecomp.exe). */
#include "launcher/options.h"
#include <stdio.h>
#include <wchar.h>

extern void (*g_rsx_key_hook)(void* hwnd, unsigned vk);   /* rsx_d3d12_backend.c */
#define RSX_WM_SET_DISPLAY (WM_APP + 0x51)                 /* idem */

static wchar_t s_ini[MAX_PATH];
static volatile LONG s_open;

static DWORD WINAPI menu_thread(LPVOID arg)
{
    HWND game = (HWND)arg;
    DivaOptions o;
    printf("[options] F1: menu open (%ls)\n", s_ini);
    diva_options_load(s_ini, &o);
    /* Show the window as it is now (F11 may have changed it). */
    o.fullscreen = (GetWindowLongPtrW(game, GWL_STYLE) & WS_POPUP) != 0;
    const int ok = diva_options_dialog(game, &o, 1);
    printf("[options] menu closed (%s)\n", ok ? "OK" : "cancel");
    if (ok) {
        diva_options_save(s_ini, &o);
        int w = 1280, h = 720;
        swscanf(diva_window_sizes[o.size], L"%dx%d", &w, &h);
        PostMessageW(game, RSX_WM_SET_DISPLAY, (WPARAM)o.fullscreen, MAKELPARAM(w, h));
    }
    SetForegroundWindow(game);
    InterlockedExchange(&s_open, 0);
    return 0;
}

static void key_hook(void* hwnd, unsigned vk)
{
    if (vk != VK_F1 || InterlockedExchange(&s_open, 1)) return;
    HANDLE t = CreateThread(NULL, 0, menu_thread, hwnd, 0, NULL);
    if (t) CloseHandle(t); else InterlockedExchange(&s_open, 0);
}

void diva_options_menu_init(void)
{
    DWORD n = GetEnvironmentVariableW(L"DIVA_SETTINGS", s_ini, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        GetModuleFileNameW(NULL, s_ini, MAX_PATH);
        for (int i = 0; i < 3; i++) { wchar_t* s = wcsrchr(s_ini, L'\\'); if (s) *s = 0; }
        wcscat_s(s_ini, MAX_PATH, L"\\settings.ini");
    }
    g_rsx_key_hook = key_hook;
    printf("[options] F1 menu ready, settings: %ls\n", s_ini);
}
