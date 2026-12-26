/* A pad on a touch screen: the arrows under the left thumb, the shapes under the
 * right one, small buttons along the top, and a stick wherever else a finger
 * lands (left half: left stick), so a flick plays a star note.
 * Only the rules are here; options_menu.cpp feeds the fingers and draws.
 * Test: port/tests/touch_pad_test.cpp. */
#pragma once
#include <math.h>
#include <stdint.h>
#include <algorithm>
#include <vector>

struct TouchPad {
    enum : unsigned { SELECT = 0x0001, START = 0x0008, UP = 0x0010, RIGHT = 0x0020, DOWN = 0x0040, LEFT = 0x0080, L2 = 0x0100, R2 = 0x0200,
                      L1 = 0x0400, R1 = 0x0800, TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000 };   /* cellPad's */
    struct Small { unsigned bit; float x, y, w, h; };
    struct Finger { int64_t id; int part; float x0, y0, x, y; double since; bool gone; };
    /* part: 0/1 = left/right cross, 2/3 = left/right stick, 4+n = small button n. since: when it began to press what it presses */

    float W = 0, H = 0, k = 1;       /* k: pixels for one of the 720 lines the sizes are written in */
    std::vector<Finger> fingers;

    static constexpr float R = 62, D = 100;                        /* a button of a cross, and how far it is from the middle */
    static constexpr float REACH = 190;                            /* a finger this near a cross is on it */
    static constexpr float THROW = 60;                             /* a stick is pushed fully this far */
    double keep = 50;                                              /* ms: a shorter press lasts this long, or a game at 20-30 fps would miss it */

    void size(float w, float h) { if (w != W || h != H) { W = w; H = h; k = h / 720; fingers.clear(); } }
    float cx(int side) const { return side ? W - 210 * k : 210 * k; }
    float cy() const { return H - 210 * k; }
    std::vector<Small> small() const
    {
        const float y = 52 * k, w = 100 * k, h = 50 * k, g = 14 * k, m = W / 2;
        return { { L1, g, y, w, h }, { L2, 2 * g + w, y, w, h }, { R1, W - g - w, y, w, h }, { R2, W - 2 * (g + w), y, w, h },
                 { SELECT, m - g / 2 - w, g, w, h * .8f }, { START, m + g / 2, g, w, h * .8f } };
    }
    /* The side of a cross a point is on: the nearest button, there is no gap between them. */
    unsigned cross(int side, float x, float y) const
    {
        const float dx = x - cx(side), dy = y - cy();
        if (fabsf(dx) > fabsf(dy)) return side ? (dx > 0 ? CIRCLE : SQUARE) : (dx > 0 ? RIGHT : LEFT);
        return side ? (dy > 0 ? CROSS : TRIANGLE) : (dy > 0 ? DOWN : UP);
    }

    bool pushed(const Finger& f) const { return hypotf(f.x - f.x0, f.y - f.y0) > THROW * k / 2; }

    /* now: ms */
    void down(int64_t id, float x, float y, double now)
    {
        up(id, now);
        int part = x < W / 2 ? 2 : 3;
        for (int s = 0; s < 2; s++) if (hypotf(x - cx(s), y - cy()) < REACH * k) part = s;
        const auto b = small();
        for (int i = 0; i < (int)b.size(); i++)
            if (x >= b[i].x - 6 * k && x < b[i].x + b[i].w + 6 * k && y >= b[i].y - 6 * k && y < b[i].y + b[i].h + 6 * k) part = 4 + i;
        fingers.push_back({ id, part, x, y, x, y, now, false });
    }
    void move(int64_t id, float x, float y, double now)
    {
        for (Finger& f : fingers) {
            if (f.id != id || f.gone) continue;
            const Finger was = f;
            f.x = x; f.y = y;
            if (f.part < 2 ? cross(f.part, x, y) != cross(f.part, was.x, was.y) : f.part < 4 && pushed(f) && !pushed(was)) f.since = now;
        }
    }
    void up(int64_t id, double now)
    {
        for (Finger& f : fingers) if (f.id == id) f.gone = true;
        forget(now);
    }
    /* Before reading the pad: the fingers that left and have been seen. */
    void forget(double now)
    {
        std::erase_if(fingers, [&](const Finger& f) { return f.gone && (now - f.since >= keep || ((f.part == 2 || f.part == 3) && !pushed(f))); });
    }

    unsigned buttons() const
    {
        unsigned b = 0;
        for (const Finger& f : fingers) b |= f.part < 2 ? cross(f.part, f.x, f.y) : f.part >= 4 ? small()[f.part - 4].bit : 0;
        return b;
    }
    /* A stick as the pad gives it: 0-255, 128 in the middle. */
    void stick(int side, uint8_t* x, uint8_t* y) const
    {
        *x = *y = 128;
        for (const Finger& f : fingers) {
            if (f.part != 2 + side) continue;
            float dx = (f.x - f.x0) / (THROW * k), dy = (f.y - f.y0) / (THROW * k);
            const float l = hypotf(dx, dy);
            if (l > 1) { dx /= l; dy /= l; }
            *x = (uint8_t)std::clamp(128 + dx * 127.5f, 0.0f, 255.0f);
            *y = (uint8_t)std::clamp(128 + dy * 127.5f, 0.0f, 255.0f);
        }
    }
};
