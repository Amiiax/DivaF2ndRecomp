/* What options_menu.cpp needs of the system, off Windows: the renderer's SDL
 * window (rsx_port.h) takes the pictures and hands over its events. menu_win.h
 * has the same functions for Windows, whose messages and key codes are kept
 * here. Included by options_menu.cpp only. */
#pragma once
#include <SDL2/SDL.h>
#include <spawn.h>
#include <unistd.h>
#include "../ext/ps3recomp/libs/video/rsx_port.h"
#include "gfx.h"

typedef uintptr_t WPARAM;
typedef intptr_t  LPARAM;
enum { WM_KEYDOWN = 0x100, WM_CHAR = 0x102, WM_SYSKEYDOWN = 0x104, WM_LBUTTONDOWN = 0x201, WM_RBUTTONDOWN = 0x204, WM_MOUSEWHEEL = 0x20A };
#define LOWORD(l) ((WORD)((uintptr_t)(l) & 0xFFFF))
#define HIWORD(l) ((WORD)((uintptr_t)(l) >> 16 & 0xFFFF))
#define GET_WHEEL_DELTA_WPARAM(w) ((short)HIWORD(w))
enum { VK_BACK = 0x08, VK_TAB = 0x09, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_CONTROL, VK_MENU, VK_ESCAPE = 0x1B, VK_SPACE = 0x20,
       VK_PRIOR, VK_NEXT, VK_END, VK_HOME, VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN, VK_INSERT = 0x2D, VK_DELETE, VK_NUMPAD0 = 0x60,
       VK_NUMPAD9 = 0x69, VK_F1 = 0x70, VK_F24 = 0x87, VK_LSHIFT = 0xA0, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL,
       VK_OEM_COMMA = 0xBC, VK_OEM_MINUS, VK_OEM_PERIOD };

static bool menu_msg(UINT msg, WPARAM wp, LPARAM lp);   /* options_menu.cpp; false: not for the menu */
static int  menu_key(unsigned vk, LPARAM lp);

/* A picture shown over the game; bits: premultiplied BGRA. */
struct Layer {
    void* bits = nullptr; int w = 0, h = 0;
    int left = 0;            /* nothing is drawn before this column */
    bool shown = false;
    std::vector<uint32_t> px;
};
static Layer s_layers[6], &s_menu_layer = s_layers[0], &s_fps_layer = s_layers[1], &s_hd_layer = s_layers[2];   /* 3 to 5: touch.h */
static int layer_number(const Layer& L) { return (int)(&L - s_layers); }

static bool layer_size(Layer& L, int w, int h)
{
    L.px.resize((size_t)w * h);
    L.bits = L.px.data(); L.w = w; L.h = h;
    return w > 0 && h > 0;
}
static void layer_show(Layer& L, int x, int y)
{
    const int from = std::clamp(L.left, 0, L.w - 1);
    rsx_vulkan_overlay(layer_number(L), L.px.data() + from, (u32)L.w * 4, x + from, y, (u32)(L.w - from), (u32)L.h);
    L.shown = true;
}
static void layer_move(Layer&, int, int) {}
static void layer_hide(Layer& L)
{
    if (L.shown) rsx_vulkan_overlay(layer_number(L), nullptr, 0, 0, 0, 0, 0);
    L.shown = false;
}

static bool hidden_run(void) { return false; }
static void set_display(int full, int w, int h) { rsx_vulkan_set_display(full, w, h); }

static void show_folder(const std::wstring& d)
{
    const std::string path = os_utf8(d.c_str());
    char* const cmd[] = { (char*)"xdg-open", (char*)path.c_str(), nullptr };
    pid_t pid;
    if (posix_spawnp(&pid, cmd[0], nullptr, nullptr, cmd, environ)) printf("[options] xdg-open is missing: %s\n", path.c_str());
}

static UINT key_place(int vk)
{
    if (vk < 'A' || vk > 'Z') return 0;
    switch (SDL_GetScancodeFromKey(vk - 'A' + 'a')) {
    case SDL_SCANCODE_W: return 0x11;
    case SDL_SCANCODE_S: return 0x1F;
    case SDL_SCANCODE_A: return 0x1E;
    case SDL_SCANCODE_D: return 0x20;
    default: return 0;
    }
}

static bool game_area(int* w, int* h) { return rsx_vulkan_window_state(w, h) && *w > 0 && *h > 0; }
static bool game_fullscreen(void) { int w, h; return rsx_vulkan_window_state(&w, &h) == 2; }
static int screen_hz(void) { return g_rsx_screen_hz; }
#ifdef __ANDROID__
static bool can_make_pictures(void) { return false; }     /* frame generation: too heavy for a phone */
static const bool kPhone = true;
static bool game_focused(void) { int w, h; return game_area(&w, &h); }   /* the game is what the screen shows */
#else
static bool can_make_pictures(void) { return true; }
static const bool kPhone = false;
static bool game_focused(void) { return SDL_GetKeyboardFocus() != nullptr; }
#endif
static bool enter_held(void) { const Uint8* k = SDL_GetKeyboardState(nullptr); return k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_ESCAPE]; }
static bool menu_focus(bool) { return true; }
static void track_window_pos(double) {}   /* the desktop places the windows */

struct MenuMsg { UINT msg; WPARAM wp; LPARAM lp; };
static std::vector<MenuMsg> s_msgs;       /* from the thread that pumps SDL to the menu's */
static pthread_mutex_t s_msgs_mu = PTHREAD_MUTEX_INITIALIZER;
static void menu_post(UINT msg, WPARAM wp, LPARAM lp)
{
    pthread_mutex_lock(&s_msgs_mu);
    s_msgs.push_back({ msg, wp, lp });
    pthread_mutex_unlock(&s_msgs_mu);
}

/* As keys.ini means them (cellPad): a letter is the key that types it, a digit its place. */
static unsigned key_vk(const SDL_Keysym& k)
{
    static const struct { SDL_Scancode sc; int vk; } named[] = {
        { SDL_SCANCODE_UP, VK_UP }, { SDL_SCANCODE_DOWN, VK_DOWN }, { SDL_SCANCODE_LEFT, VK_LEFT }, { SDL_SCANCODE_RIGHT, VK_RIGHT },
        { SDL_SCANCODE_RETURN, VK_RETURN }, { SDL_SCANCODE_KP_ENTER, VK_RETURN }, { SDL_SCANCODE_TAB, VK_TAB }, { SDL_SCANCODE_SPACE, VK_SPACE },
        { SDL_SCANCODE_ESCAPE, VK_ESCAPE }, { SDL_SCANCODE_BACKSPACE, VK_BACK }, { SDL_SCANCODE_LSHIFT, VK_LSHIFT }, { SDL_SCANCODE_RSHIFT, VK_RSHIFT },
        { SDL_SCANCODE_LCTRL, VK_LCONTROL }, { SDL_SCANCODE_RCTRL, VK_RCONTROL }, { SDL_SCANCODE_LALT, VK_MENU }, { SDL_SCANCODE_INSERT, VK_INSERT },
        { SDL_SCANCODE_DELETE, VK_DELETE }, { SDL_SCANCODE_HOME, VK_HOME }, { SDL_SCANCODE_END, VK_END }, { SDL_SCANCODE_PAGEUP, VK_PRIOR },
        { SDL_SCANCODE_PAGEDOWN, VK_NEXT }, { SDL_SCANCODE_COMMA, VK_OEM_COMMA }, { SDL_SCANCODE_PERIOD, VK_OEM_PERIOD }, { SDL_SCANCODE_MINUS, VK_OEM_MINUS },
        { SDL_SCANCODE_0, '0' }, { SDL_SCANCODE_KP_0, VK_NUMPAD0 },
    };
    const int c = k.scancode;
    if (k.sym >= 'a' && k.sym <= 'z') return (unsigned)k.sym - 'a' + 'A';
    if (c >= SDL_SCANCODE_1 && c <= SDL_SCANCODE_9) return (unsigned)(c - SDL_SCANCODE_1 + '1');
    if (c >= SDL_SCANCODE_KP_1 && c <= SDL_SCANCODE_KP_9) return (unsigned)(c - SDL_SCANCODE_KP_1 + VK_NUMPAD0 + 1);
    if (c >= SDL_SCANCODE_F1 && c <= SDL_SCANCODE_F12) return (unsigned)(c - SDL_SCANCODE_F1 + VK_F1);
    if (c >= SDL_SCANCODE_F13 && c <= SDL_SCANCODE_F24) return (unsigned)(c - SDL_SCANCODE_F13 + VK_F1 + 12);
    for (const auto& n : named) if (n.sc == c) return (unsigned)n.vk;
    return 0;
}

static void post_text(const char* utf8)   /* in UTF-16 units, as the game counts letters */
{
    for (wchar_t c : os_wide(utf8)) {
        if (c > 0xFFFF) { menu_post(WM_CHAR, 0xD800 + ((c - 0x10000) >> 10), 0); menu_post(WM_CHAR, 0xDC00 + ((c - 0x10000) & 0x3FF), 0); }
        else menu_post(WM_CHAR, (WPARAM)c, 0);
    }
}

#ifdef __ANDROID__
static int touch_event(const SDL_Event& e, bool open);   /* touch.h; 0: not a finger's */
#endif

/* On the thread that pumps SDL's events. Non-zero: the menu took it. */
static int host_event(const void* ev)
{
    const SDL_Event& e = *(const SDL_Event*)ev;
    const bool open = s_menu_layer.shown;
#ifdef __ANDROID__
    if (touch_event(e, open)) return 1;
#endif
    switch (e.type) {
    case SDL_KEYDOWN:
        if (open && (e.key.keysym.mod & KMOD_CTRL) && e.key.keysym.sym == SDLK_v) {
            if (char* s = SDL_GetClipboardText()) { post_text(s); SDL_free(s); }
            return 1;
        }
        if (e.key.keysym.scancode == SDL_SCANCODE_F11) return 0;   /* the window's: fullscreen */
        return menu_key(key_vk(e.key.keysym), e.key.repeat ? 1 << 30 : 0);
    case SDL_TEXTINPUT: if (open) post_text(e.text.text); return open;
    case SDL_MOUSEBUTTONDOWN:
        if (open && (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT))
            menu_post(e.button.button == SDL_BUTTON_LEFT ? WM_LBUTTONDOWN : WM_RBUTTONDOWN, 0, (e.button.x & 0xFFFF) | (LPARAM)(e.button.y & 0xFFFF) << 16);
        return open;
    case SDL_MOUSEWHEEL: if (open && e.wheel.y) menu_post(WM_MOUSEWHEEL, (WPARAM)(WORD)(short)(e.wheel.y > 0 ? 120 : -120) << 16, 0); return open;
    case SDL_MOUSEMOTION: if (game_fullscreen()) SDL_ShowCursor(open ? SDL_ENABLE : SDL_DISABLE); return 0;
    }
    return 0;
}

static void host_hook(void)
{
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");      /* Back is a key: touch.h */
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
#endif
    g_rsx_event_hook = host_event;
}

static void host_open(void) { int w, h; while (!rsx_vulkan_window_state(&w, &h)) Sleep(100); }

static bool host_pump(void)
{
    pthread_mutex_lock(&s_msgs_mu);
    std::vector<MenuMsg> now; now.swap(s_msgs);
    pthread_mutex_unlock(&s_msgs_mu);
    for (const MenuMsg& m : now) menu_msg(m.msg, m.wp, m.lp);
    int w, h;
    return rsx_vulkan_window_state(&w, &h) != 0;
}

static void host_wait(int ms) { Sleep((DWORD)ms); }
