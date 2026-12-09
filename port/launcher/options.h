/* Player options (settings.ini), shared by DivaF2nd.exe and the game's F1
 * menu (options_menu.cpp). */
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


#ifdef __cplusplus
}
#endif
