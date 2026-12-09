/* Player options (settings.ini) and the window that edits them.
 *
 * Shared by DivaF2nd.exe (shown before the game starts) and the game itself
 * (F1 in the game window, see options_menu.c). */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DivaOptions {
    int fps60;          /* 1: 60 fps patch, 0: the game's native 30 */
    int fullscreen;     /* 1: borderless fullscreen */
    int size;           /* index in diva_window_sizes */
    int skip;           /* launcher: start without showing the options */
    int vsync;          /* 1: present on the vblank */
    int show_fps;       /* FPS counter over the game */
    int pause_bg;       /* pause while another window has the focus */
    int volume;         /* master volume, 0..100 */
    int mute_bg;        /* silence while another window has the focus */
} DivaOptions;

extern const wchar_t *const diva_window_sizes[];
extern const int diva_window_size_count;

void diva_options_load(const wchar_t *ini, DivaOptions *o);
void diva_options_save(const wchar_t *ini, const DivaOptions *o);

/* Shows the options window and runs its message loop until it closes.
 * in_game = 0: Play / Quit buttons and the "skip" checkbox (launcher).
 * in_game = 1: OK / Cancel; the frame rate applies at the next launch.
 * Returns 1 when the player confirmed (o updated), 0 otherwise. */
int diva_options_dialog(HWND owner, DivaOptions *o, int in_game);

#ifdef __cplusplus
}
#endif
