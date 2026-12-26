/* The touch screen, on Android: touch_pad.h's pad for the game, drawn while no
 * controller is in use; in the menu a finger taps, and scrolls by dragging.
 * Back opens the menu, and leaves it. Included by options_menu.cpp only. */
#pragma once
#include <mutex>
#include "touch_pad.h"

extern "C" int  cellPad_controller(void);
extern "C" unsigned short (*volatile g_pad_touch)(unsigned char sticks[4]);

static TouchPad s_touch;                 /* s_touch_mu: Java's thread feeds it, the game's read it, the menu's draws it */
static std::mutex s_touch_mu;
static double s_touch_at;                /* when a finger was last there */

static double touch_now() { return (double)SDL_GetTicks64(); }

static unsigned short touch_read(unsigned char st[4])   /* each time the game reads its pad */
{
    std::lock_guard<std::mutex> lock(s_touch_mu);
    s_touch.keep = std::clamp(1500.0 / std::max((double)g_rsx_fps, 1.0), 50.0, 250.0);   /* a frame and a half */
    s_touch.forget(touch_now());
    s_touch.stick(0, st, st + 1); s_touch.stick(1, st + 2, st + 3);
    return (unsigned short)(s_touch.buttons() & ~TouchPad::SELECT);
}

/* The menu gets SDL's mouse, which follows the first finger: a tap counts when the finger leaves. */
static void touch_menu(const SDL_Event& e)
{
    static float from, at; static bool drag = true; static int px, py;
    const int row = std::max(s_menu_layer.h / 22, 1);      /* about a line of the menu */
    if (e.type == SDL_MOUSEBUTTONDOWN) {                   /* the finger that opened the menu does nothing in it */
        from = at = (float)e.button.y; drag = !s_menu_layer.shown; px = e.button.x; py = e.button.y;
    } else if (!s_menu_layer.shown) return;
    else if (e.type == SDL_MOUSEBUTTONUP) {
        if (!drag) menu_post(WM_LBUTTONDOWN, 0, (px & 0xFFFF) | (LPARAM)(py & 0xFFFF) << 16);
    } else if (e.motion.state) {
        at = (float)e.motion.y;
        for (; fabsf(at - from) >= row; from += at > from ? row : -row) {
            menu_post(WM_MOUSEWHEEL, (WPARAM)(WORD)(short)(at > from ? 120 : -120) << 16, 0);
            drag = true;
        }
    }
}

/* As soon as Android tells, on its thread: SDL's queue is only read once a frame. */
static int touch_watch(void*, SDL_Event* e)
{
    int w, h;
    switch (e->type) {
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: case SDL_MOUSEMOTION: touch_menu(*e); return 0;
    case SDL_FINGERDOWN: case SDL_FINGERMOTION: case SDL_FINGERUP: break;
    default: return 0;
    }
    if (!game_area(&w, &h)) return 0;
    std::lock_guard<std::mutex> lock(s_touch_mu);
    s_touch.size((float)w, (float)h);
    const double t = s_touch_at = touch_now();
    const float x = e->tfinger.x * (float)w, y = e->tfinger.y * (float)h;
    if (s_menu_layer.shown) s_touch.fingers.clear();        /* the menu has the screen */
    else if (e->type == SDL_FINGERDOWN) {
        s_touch.down(e->tfinger.fingerId, x, y, t);
        if (s_touch.buttons() & TouchPad::SELECT) { s_touch.fingers.clear(); menu_key(VK_F1, 0); }
    }
    else if (e->type == SDL_FINGERMOTION) s_touch.move(e->tfinger.fingerId, x, y, t);
    else s_touch.up(e->tfinger.fingerId, t);
    return 0;
}

/* On the thread that pumps SDL's events; non-zero: not for the game's window. */
static int touch_event(const SDL_Event& e, bool open)
{
    if (e.type >= SDL_MOUSEMOTION && e.type <= SDL_MOUSEBUTTONUP) return 1;
    if (e.type != SDL_KEYDOWN || e.key.keysym.scancode != SDL_SCANCODE_AC_BACK) return 0;
    if (!e.key.repeat) menu_key(open ? VK_ESCAPE : VK_F1, 0);
    return 1;
}

static void touch_init()
{
    g_pad_touch = touch_read;
    SDL_AddEventWatch(touch_watch, nullptr);
}

static void touch_small(Graphics& g, const TouchPad::Small& b, const wchar_t* name, float left, bool on, float k)
{
    GraphicsPath p; const float r = b.h, x = b.x - left;
    p.AddArc(x, b.y, r, r, 90, 180); p.AddArc(x + b.w - r, b.y, r, r, 270, 180); p.CloseFigure();
    SolidBrush bg(col(on ? 200 : 120, 20, 30, 38)), fg(col(on ? 255 : 170, 255, 255, 255));
    g.FillPath(&bg, &p);
    FontFamily ff(L""); Font f(&ff, 21 * k, FontStyleBold, UnitPixel);
    StringFormat m; m.SetAlignment(StringAlignmentCenter); m.SetLineAlignment(StringAlignmentCenter);
    g.DrawString(name, -1, &f, RectF(x, b.y, b.w, b.h), &m, &fg);
}

/* On the menu's thread, every turn. A layer is drawn again only when it changes. */
static void touch_draw(bool game, int W, int H, double)
{
    static unsigned drawn[3] = { ~0u, ~0u, ~0u }; static int dw, dh, dx;
    TouchPad p;
    { std::lock_guard<std::mutex> lock(s_touch_mu); s_touch.size((float)W, (float)H); s_touch.forget(touch_now()); if (!s_touch_at) s_touch_at = touch_now(); p = s_touch; }
    /* Out of the way of a clip: gone after 10 s without a finger, 2 with a controller. They still work, and show up again. */
    if (!game || touch_now() - s_touch_at > (cellPad_controller() ? 2000 : 10000)) {
        for (int i = 0; i < 3; i++) { layer_hide(s_layers[3 + i]); drawn[i] = ~0u; }
        return;
    }
    const float k = p.k, side = 420 * k;                    /* left, right: the cross and L1 L2; middle: MENU START */
    const float left[3] = { 0, (float)W - side, (float)W / 2 - 130 * k }, wide[3] = { side, side, 260 * k };
    const auto small = p.small();
    const unsigned on = p.buttons(), xbox = diva_button_icons_xbox() ? 1u << 31 : 0;
    const bool moved = dw != W || dh != H || dx != (int)xbox;
    dw = W; dh = H; dx = (int)xbox;
    for (int i = 0; i < 3; i++) {
        const unsigned mask = i == 0 ? 0x00F0 | TouchPad::L1 | TouchPad::L2 : i == 1 ? 0xF000 | TouchPad::R1 | TouchPad::R2 : 0x0009;
        Layer& L = s_layers[3 + i];
        if (!moved && drawn[i] == (on & mask)) continue;
        drawn[i] = on & mask;
        const int w = (int)wide[i], h = i == 2 ? (int)(70 * k) : H;
        if (!layer_size(L, w, h)) continue;
        memset(L.bits, 0, (size_t)w * h * 4);
        {
            Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)L.bits);
            Graphics g(&bmp);
            static const wchar_t* const names[] = { L"L1", L"L2", L"R1", L"R2", L"MENU", L"START" };
            for (int n = i * 2; n < i * 2 + 2; n++) touch_small(g, small[n], names[n], left[i], on & small[n].bit, k);
            for (int b = 0; i < 2 && b < 4; b++) {           /* up, right, down, left: triangle, circle, cross, square */
                static const float ux[] = { 0, 1, 0, -1 }, uy[] = { -1, 0, 1, 0 };
                const float x = p.cx(i) - left[i] + ux[b] * TouchPad::D * k, y = p.cy() + uy[b] * TouchPad::D * k, r = TouchPad::R * k;
                const bool held = on & (0x0010u << b << (i ? 8 : 0));
                SolidBrush bg(col(held ? 200 : 120, 20, 30, 38)); g.FillEllipse(&bg, x - r, y - r, 2 * r, 2 * r);
                Pen rim(col(held ? 255 : 110, 255, 255, 255), 2.5f * k); g.DrawEllipse(&rim, x - r, y - r, 2 * r, 2 * r);
                if (i) { draw_glyph(g, b, x, y, r * (xbox ? .8f : 1.05f), held ? 1.0f : .75f, xbox); continue; }
                const float s = r * .5f;                     /* an arrow head that points away from the middle */
                const PointF t[3] = { { x + ux[b] * s, y + uy[b] * s }, { x - ux[b] * s * .6f - uy[b] * s, y - uy[b] * s * .6f + ux[b] * s },
                                      { x - ux[b] * s * .6f + uy[b] * s, y - uy[b] * s * .6f - ux[b] * s } };
                GraphicsPath a; a.AddPolygon(t, 3);
                SolidBrush fg(col(held ? 255 : 180, 255, 255, 255)); g.FillPath(&fg, &a);
            }
        }
        layer_show(L, (int)left[i], 0);
    }
}
