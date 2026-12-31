/* Player options (settings.ini), shared by DivaF2nd.exe and the game's F1
 * menu (options_menu.cpp). */
#pragma once
#include "../os.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DivaOptions {
    int fps60;          /* frame rate: 0 the game's native 30, 1 the 60 fps patch */
    int framegen;       /* pictures made between the game's: 0 off, 1 one for each refresh of the screen, else that many a second */
    int fullscreen;     /* 1: borderless fullscreen */
    int size;           /* index in diva_window_sizes */
    int vsync;          /* 0 off, 1 on (present on the vblank), 2 smooth (newest frame at the vblank) */
    int show_fps;       /* FPS counter over the game */
    int pause_bg;       /* pause while another window has the focus */
    int volume;         /* master volume, 0..100 */
    int mute_bg;        /* silence while another window has the focus */
    int res;            /* render resolution: index in diva_render_heights (0 = 720p native) */
    int hd_textures;    /* use hd_textures\ (tools/hd_textures.py) when it exists */
    int aniso;          /* texture filtering: 0 as the game asks, 1..4 = 2x/4x/8x/16x anisotropic */
    int stretch;        /* 0: keep 16:9 (black bars), 1: stretch to the window */
    int skip_logos;     /* skip the SEGA / Crypton logos at start-up */
    int clip_opacity;   /* the music video behind the notes, 0..100 (100: as the game) */
    int live_cheer;     /* live shows: the audience cheers without the right stick */
    int vibration;      /* controller vibration strength, 0..100 */
    int bday_month;     /* player's birthday: 0 = left to the game, else 1..12 */
    int bday_day;       /* 0..30 (day - 1; settings.ini keeps the day) */
    int button_icons;   /* 0 auto (Xbox when an XInput controller is connected), 1 PlayStation, 2 Xbox */
    int language;       /* game menus: 0 English (the game's), then the order of lang/ in CMakeLists.txt; at the next start */
} DivaOptions;

extern const wchar_t *const diva_window_sizes[];
extern const int diva_window_size_count;
extern const wchar_t *const diva_render_heights[];   /* L"720", L"1080", ... */
extern const int diva_render_height_count;

void diva_options_load(const wchar_t *ini, DivaOptions *o);
void diva_options_save(const wchar_t *ini, const DivaOptions *o);
int diva_count_pkgs(const wchar_t *dir, int depth);   /* DLC packages (.pkg) in a folder */


#ifdef __cplusplus
}
#endif
