/* Button icons: Xbox icons in place of the PlayStation symbols, everywhere the
 * game draws them from its sprites -- the notes and targets of the rhythm
 * game (the letters as Mega Mix+ shows them on PC, in the Xbox colours; X is
 * the game's own cross, already blue; the arrow notes recoloured to match),
 * the "x: OK" prompts at the bottom of the menus and in the texts, the
 * note preview of the options.
 *
 * The renderer hands over every RGBA8 or DXT5 texture of a size listed in
 * button_icons_table.h as it uploads it (g_rsx_tex_patch, rsx_port.h),
 * with its key; when the key is one of the table's, each symbol's rectangle is
 * cleared and the matching icon (assets/button_icons_xbox.png, Kenney's
 * "Input Prompts", CC0, embedded in the exe) is drawn there, scaled to fit.
 * The game's files are not touched. Both made by tools/make_button_icons.py.
 *
 * Mode (F1 menu, settings.ini ButtonIcons): 0 Auto = Xbox while an XInput
 * controller is connected, 1 PlayStation, 2 Xbox. DIVA_BUTTON_ICONS=ps|xbox
 * overrides it. A change re-uploads the textures (rsx_tex_invalidate_all). */
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "button_icons_table.h"

extern "C" {
extern int (*g_rsx_tex_patch_shape)(uint32_t w, uint32_t h, uint32_t dxgi);
extern int (*g_rsx_tex_patch)(const char* key, uint8_t* p, uint32_t pitch, uint32_t w, uint32_t h, uint32_t dxgi);
void rsx_tex_invalidate_all(void);
int cellPad_xinput_pads(void);
unsigned char* stbi_load_from_memory(const unsigned char* buf, int len, int* x, int* y, int* comp, int req);
extern const unsigned char g_button_icons_png[];
extern const unsigned int g_button_icons_png_size;
}

namespace {

volatile int s_mode = 0;          /* option: 0 auto, 1 PlayStation, 2 Xbox */
volatile int s_xbox = 0;          /* what is shown now */
int s_forced = -1;                /* DIVA_BUTTON_ICONS: -1 none, 0 ps, 1 xbox */

unsigned char* s_atlas;           /* RGBA, upright */
int s_aw, s_ah;
struct Box { int x, y, w, h; };
Box s_box[sizeof kIconCells / sizeof kIconCells[0]];   /* what is drawn in each cell */

/* A picture to draw from: the atlas, or one of the game's own pictures (a
 * cross, a trail); sx, sy: its size in % of the size that fits the place. */
struct Src { const unsigned char* px; int stride; Box b; int sx = 100, sy = 100; Box ref = { 0, 0, 0, 0 }; };
/* b: where the picture's texels are (outside: transparent); ref: the part
 * that is fitted to the place (b if empty) -- a target's halo may spill out. */

/* The game's crosses (X notes) and trails, RGBA upright, kept from their textures. */
struct Cross { std::vector<unsigned char> px; int w = 0, h = 0; };
Cross s_cross[kCrossCount > 0 ? kCrossCount : 1];
bool s_cross_missing = false;     /* a square was left: its cross had not been seen yet */

bool load_atlas(void)
{
    static int tried = 0;
    if (tried) return s_atlas != nullptr;
    tried = 1;
    int comp = 0;
    s_atlas = stbi_load_from_memory(g_button_icons_png, (int)g_button_icons_png_size, &s_aw, &s_ah, &comp, 4);
    if (!s_atlas) { fprintf(stderr, "[icons] the icon atlas did not load\n"); return false; }
    for (size_t i = 0; i < sizeof kIconCells / sizeof kIconCells[0]; i++) {
        const ButtonIconCell& c = kIconCells[i];
        int x0 = c.x + c.w, y0 = c.y + c.h, x1 = c.x - 1, y1 = c.y - 1;
        for (int y = c.y; y < c.y + c.h; y++)
            for (int x = c.x; x < c.x + c.w; x++)
                if (s_atlas[((size_t)y * s_aw + x) * 4 + 3] > 8) {
                    if (x < x0) x0 = x; if (x > x1) x1 = x;
                    if (y < y0) y0 = y; if (y > y1) y1 = y;
                }
        s_box[i] = x1 >= x0 ? Box{ x0, y0, x1 - x0 + 1, y1 - y0 + 1 } : Box{ c.x, c.y, c.w, c.h };
    }
    return true;
}

/* A picture that holds words too, which a language may have changed (all the DXT5
 * ones, a few RGBA8 ones), is known by the blocks (77) or texels (28) under its
 * first symbol only (FNV-1a; tools/make_button_icons.py). */
const ButtonIconTexture* find_spot(const uint8_t* p, uint32_t pitch, uint32_t w, uint32_t h, uint32_t dxgi)
{
    const uint32_t c = dxgi == 77 ? 4 : 1, bytes = 4 * c;     /* a cell: c x c texels, 16 or 4 bytes */
    char k[48], size[24]; snprintf(size, sizeof size, "_%ux%u_%u", w, h, dxgi);
    for (const ButtonIconTexture& t : kIconTextures) {
        if (strcmp(t.key + 8, size)) continue;          /* 8 digits; a whole texture's key has 16 */
        const ButtonIconSpot& s = t.spots[0];
        uint32_t f = 2166136261u;
        for (uint32_t y = (h - s.y - s.h) / c; y <= (h - 1 - s.y) / c; y++)
            for (uint32_t x = s.x / c * bytes; x < ((s.x + s.w - 1u) / c + 1) * bytes; x++) f = (f ^ p[(size_t)y * pitch + x]) * 16777619u;
        snprintf(k, sizeof k, "%08x%s", f, size);
        if (!strcmp(t.key, k)) return &t;
    }
    return nullptr;
}

const ButtonIconTexture* find(const char* key)
{
    for (const ButtonIconTexture& t : kIconTextures)
        if (!strcmp(t.key, key)) return &t;
    return nullptr;
}

int shape(uint32_t w, uint32_t h, uint32_t dxgi)
{
    if (!s_xbox || (dxgi != 28 && dxgi != 77)) return 0;
    char k[32]; snprintf(k, sizeof k, "_%ux%u_%u", w, h, dxgi);
    for (const ButtonIconTexture& t : kIconTextures)
        if (strstr(t.key, k)) return 1;
    return 0;
}

/* The atlas, premultiplied, sampled over the area of one destination texel
 * (u0..u1, v0..v1 in atlas pixels): a box filter, so a 128 px icon shrunk to
 * 26 px stays smooth. */
void sample(const Src& src, float u0, float v0, float u1, float v1, float out[4])
{
    const Box& b = src.b;
    float acc[4] = { 0, 0, 0, 0 }, wsum = 0;
    for (int y = (int)floorf(v0); y < (int)ceilf(v1); y++) {
        const float wy = fminf(v1, (float)y + 1) - fmaxf(v0, (float)y);
        if (wy <= 0) continue;
        if (y < b.y || y >= b.y + b.h) { wsum += wy * (u1 - u0); continue; }   /* outside the icon: transparent */
        for (int x = (int)floorf(u0); x < (int)ceilf(u1); x++) {
            const float wx = fminf(u1, (float)x + 1) - fmaxf(u0, (float)x);
            if (wx <= 0) continue;
            if (x < b.x || x >= b.x + b.w) { wsum += wx * wy; continue; }
            const unsigned char* p = src.px + ((size_t)y * src.stride + x) * 4;
            const float w = wx * wy, a = p[3] / 255.0f;
            acc[0] += w * p[0] * a; acc[1] += w * p[1] * a; acc[2] += w * p[2] * a; acc[3] += w * a;
            wsum += w;
        }
    }
    for (int i = 0; i < 4; i++) out[i] = wsum > 0 ? acc[i] / wsum : 0;
}

/* Paint one symbol. The texture's rows are stored bottom first (row 0 of the
 * upload = the picture's last line), and its texels as G,B,A,R: the game's
 * A8R8G8B8 data as the renderer uploads it, the shader putting the channels
 * back in place. */
void paint(uint8_t* p, uint32_t pitch, uint32_t w, uint32_t h, const ButtonIconSpot& s, const Src& src, bool over = false)
{
    const Box& b = src.ref.w ? src.ref : src.b;
    const float fitk = fminf((float)s.w / b.w, (float)s.h / b.h);
    const float kx = fitk * src.sx / 100.f, ky = fitk * src.sy / 100.f;
    const float dw = b.w * kx, dh = b.h * ky;
    const float ox = s.x + (s.w - dw) / 2, oy = s.y + (s.h - dh) / 2;   /* ref's top-left, upright */
    /* The game's symbol can spill a texel or two past its rectangle: clear a
     * 2 texel margin too (the sprites sit at least 4 apart). */
    const int M = 2;
    for (int y = (int)s.y - M; !over && y < (int)(s.y + s.h) + M; y++) {
        if (y < 0 || y >= (int)h) continue;
        uint8_t* row = p + (size_t)(h - 1 - y) * pitch;
        for (int x = (int)s.x - M; x < (int)(s.x + s.w) + M; x++)
            if (x >= 0 && x < (int)w) row[(size_t)x * 4 + 2] = 0;   /* alpha (G,B,A,R) */
    }
    for (uint32_t y = s.y; y < (uint32_t)(s.y + s.h) && y < h; y++) {
        uint8_t* row = p + (size_t)(h - 1 - y) * pitch;
        for (uint32_t x = s.x; x < (uint32_t)(s.x + s.w) && x < w; x++) {
            float c[4];
            sample(src, b.x + (x - ox) / kx, b.y + (y - oy) / ky,
                   b.x + (x + 1 - ox) / kx, b.y + (y + 1 - oy) / ky, c);
            float a = c[3];
            uint8_t* t = row + (size_t)x * 4;
            if (over) {                        /* laid over what is there */
                if (a <= 0) continue;
                const float k = (1 - a) * t[2] / 255.f;
                c[0] += k * t[3]; c[1] += k * t[0]; c[2] += k * t[1]; a += k;
            }
            /* straight colour (the colour of the icon even where it fades out,
             * so filtering at its edge does not darken it) */
            const float r = a > 0 ? c[0] / a : 0, g = a > 0 ? c[1] / a : 0, bl = a > 0 ? c[2] / a : 0;
            t[0] = (uint8_t)fminf(255.f, g + 0.5f);
            t[1] = (uint8_t)fminf(255.f, bl + 0.5f);
            t[2] = (uint8_t)fminf(255.f, a * 255.f + 0.5f);
            t[3] = (uint8_t)fminf(255.f, r + 0.5f);
        }
    }
}

/* Recolour a symbol (the arrow notes, their targets, the targets' hands) to
 * another colour. Only the texels of the symbol's main hue change (the W of
 * the W notes keeps its white and yellow). Per texel: how bright it is against
 * the main colour, and how much white is in it; the new colour gets the same
 * -- the body becomes the new colour itself, shading stays. */
static void rgb_hue(float r, float g, float b, float* hue, float* sat)
{
    const float hi = fmaxf(r, fmaxf(g, b)), lo = fminf(r, fminf(g, b)), d = hi - lo;
    *sat = hi > 0 ? d / hi : 0;
    if (d <= 0) { *hue = 0; return; }
    float h = hi == r ? (g - b) / d : hi == g ? 2 + (b - r) / d : 4 + (r - g) / d;
    h *= 60; if (h < 0) h += 360;
    *hue = h;
}

void recolor(uint8_t* p, uint32_t pitch, uint32_t w, uint32_t h, const ButtonIconSpot& s)
{
    const unsigned char* c = kRecolor[s.icon & 0xFF];
    const bool vivid = c[3] == 1, two = c[3] == 2;
    const float wpow = c[4] / 10.f;
    /* ref: the main colour, as bright as 60 % of the strongly coloured texels
     * (the body, not the highlights); its hue: their average */
    unsigned hist[256] = { 0 }, n = 0;
    double sr = 0, sg = 0, sb = 0;
    for (uint32_t y = s.y; y < (uint32_t)(s.y + s.h) && y < h; y++) {
        const uint8_t* row = p + (size_t)(h - 1 - y) * pitch;
        for (uint32_t x = s.x; x < (uint32_t)(s.x + s.w) && x < w; x++) {
            const uint8_t* t = row + (size_t)x * 4;
            const int r = t[3], g = t[0], b = t[1];
            const int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
            const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
            if (t[2] > 128 && (hi - lo) * 10 > hi * 6) { hist[hi]++; n++; sr += r; sg += g; sb += b; }
        }
    }
    if (!n) return;
    int ref = 1;
    for (unsigned i = 0, acc = 0; i < 256; i++) { acc += hist[i]; if (acc * 10 >= n * 6) { ref = i > 0 ? (int)i : 1; break; } }
    float hue0, sat0;
    rgb_hue((float)(sr / n), (float)(sg / n), (float)(sb / n), &hue0, &sat0);
    for (uint32_t y = s.y; y < (uint32_t)(s.y + s.h) && y < h; y++) {
        uint8_t* row = p + (size_t)(h - 1 - y) * pitch;
        for (uint32_t x = s.x; x < (uint32_t)(s.x + s.w) && x < w; x++) {
            uint8_t* t = row + (size_t)x * 4;      /* G, B, A, R */
            const int r = t[3], g = t[0], b = t[1];
            const int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
            const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
            if (hi == 0) continue;
            float hu, sa;
            rgb_hue((float)r, (float)g, (float)b, &hu, &sa);
            float dh = fabsf(hu - hue0); if (dh > 180) dh = 360 - dh;
            if (sa > 0.25f && dh > 45) continue;           /* another colour (the W's yellow) */
            const float v = powf(fminf(1.f, (float)hi / ref), vivid ? 0.8f : 1.f);
            const float wh = powf((float)lo / hi, wpow);
            float o[3];
            if (two) {
                /* the game's W notes: their body (whiteness ~0.4) takes the
                 * colour, their light top (~0.6) the light one, white stays */
                const float t = fminf(1.f, fmaxf(0.f, (wh - 0.40f) / 0.20f));
                const float tw = fminf(1.f, fmaxf(0.f, (wh - 0.75f) / 0.25f));
                for (int k = 0; k < 3; k++) {
                    const float base = c[k] * (1 - t) + c[5 + k] * t;
                    o[k] = v * (base * (1 - tw) + 255 * tw);
                }
            } else
                for (int k = 0; k < 3; k++) o[k] = v * (c[k] * (1 - wh) + 255 * wh);
            if (vivid && hi > ref) for (int k = 0; k < 3; k++) o[k] = fminf(255.f, o[k] * hi / ref);
            t[3] = (uint8_t)fminf(255.f, o[0] + 0.5f);
            t[0] = (uint8_t)fminf(255.f, o[1] + 0.5f);
            t[1] = (uint8_t)fminf(255.f, o[2] + 0.5f);
        }
    }
}

/* Keep a cross as the texture holds it (before an A is painted over it). */
void capture(const uint8_t* p, uint32_t pitch, uint32_t w, uint32_t h, const ButtonIconSpot& s)
{
    Cross& c = s_cross[s.icon & 0xFF];
    if (!c.px.empty()) return;
    c.w = s.w; c.h = s.h;
    c.px.resize((size_t)s.w * s.h * 4);
    for (int y = 0; y < s.h; y++) {
        const uint32_t ty = s.y + y;
        if (ty >= h) break;
        const uint8_t* row = p + (size_t)(h - 1 - ty) * pitch;
        for (int x = 0; x < s.w && s.x + (uint32_t)x < w; x++) {
            const uint8_t* t = row + (size_t)(s.x + x) * 4;      /* G, B, A, R */
            unsigned char* o = &c.px[((size_t)y * s.w + x) * 4];
            o[0] = t[3]; o[1] = t[0]; o[2] = t[1]; o[3] = t[2];
        }
    }
}

/* One DXT5 block <-> 16 texels G,B,A,R (as above; the blocks' rows, like the
 * RGBA8 textures', are stored bottom first). */
void bc3_palette(const uint8_t* b, int al[8], int co[4][3])
{
    al[0] = b[0]; al[1] = b[1];
    for (int i = 1; i < 7; i++)
        al[i + 1] = b[0] > b[1] ? ((7 - i) * b[0] + i * b[1]) / 7 : i < 5 ? ((5 - i) * b[0] + i * b[1]) / 5 : i == 5 ? 0 : 255;
    for (int k = 0; k < 2; k++) {
        const int c = b[8 + 2 * k] | b[9 + 2 * k] << 8, r = c >> 11, g = c >> 5 & 63, l = c & 31;
        co[k][0] = r << 3 | r >> 2; co[k][1] = g << 2 | g >> 4; co[k][2] = l << 3 | l >> 2;
    }
    for (int i = 0; i < 3; i++) { co[2][i] = (2 * co[0][i] + co[1][i]) / 3; co[3][i] = (co[0][i] + 2 * co[1][i]) / 3; }
}

void bc3_decode(const uint8_t* b, uint8_t* out, size_t stride)
{
    int al[8], co[4][3];
    bc3_palette(b, al, co);
    uint64_t ai = 0; for (int i = 0; i < 6; i++) ai |= (uint64_t)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; i++) {
        uint8_t* t = out + (i / 4) * stride + (i % 4) * 4;
        const int* c = co[b[12 + i / 4] >> (2 * (i % 4)) & 3];
        t[0] = (uint8_t)c[1]; t[1] = (uint8_t)c[2]; t[2] = (uint8_t)al[ai >> (3 * i) & 7]; t[3] = (uint8_t)c[0];
    }
}

void bc3_encode(const uint8_t* in, size_t stride, uint8_t* b)
{
    static const int kAt[3] = { 3, 0, 1 };               /* R, G, B in G,B,A,R */
    auto px = [&](int i) { return in + (i / 4) * stride + (i % 4) * 4; };
    int amin = 255, amax = 0, n = 0;
    float mean[3] = { 0, 0, 0 }, cov[3][3] = { { 0 } }, axis[3] = { 1, 1, 1 };
    for (int i = 0; i < 16; i++) {
        const int a = px(i)[2];
        amin = a < amin ? a : amin; amax = a > amax ? a : amax;
        if (a) { n++; for (int k = 0; k < 3; k++) mean[k] += px(i)[kAt[k]]; }
    }
    for (float& m : mean) m /= n ? n : 1;
    for (int i = 0; i < 16; i++)                         /* the colour nobody sees does not count */
        if (px(i)[2])
            for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) cov[j][k] += (px(i)[kAt[j]] - mean[j]) * (px(i)[kAt[k]] - mean[k]);
    for (int it = 0; it < 8; it++) {                     /* the line the colours lie along */
        float v[3], l = 0;
        for (int j = 0; j < 3; j++) { v[j] = cov[j][0] * axis[0] + cov[j][1] * axis[1] + cov[j][2] * axis[2]; l = fmaxf(l, fabsf(v[j])); }
        if (l <= 0) break;
        for (int j = 0; j < 3; j++) axis[j] = v[j] / l;
    }
    const float len = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
    float lo = 0, hi = 0;
    for (int i = 0; i < 16; i++)
        if (px(i)[2]) {
            float d = 0; for (int k = 0; k < 3; k++) d += (px(i)[kAt[k]] - mean[k]) * axis[k];
            lo = fminf(lo, d / len); hi = fmaxf(hi, d / len);
        }
    b[0] = (uint8_t)amax; b[1] = (uint8_t)amin;
    for (int e = 0; e < 2; e++) {
        int q[3];
        for (int k = 0; k < 3; k++) {
            const float v = fminf(255.f, fmaxf(0.f, mean[k] + (e ? lo : hi) * axis[k]));
            q[k] = (int)(v * (k == 1 ? 63 : 31) / 255.f + 0.5f);
        }
        const int c = q[0] << 11 | q[1] << 5 | q[2];
        b[8 + 2 * e] = (uint8_t)c; b[9 + 2 * e] = (uint8_t)(c >> 8);
    }
    int al[8], co[4][3];
    bc3_palette(b, al, co);
    uint64_t ai = 0; uint32_t ci = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0, bd = 1 << 30;
        for (int k = 0; k < 8; k++) if (abs(al[k] - px(i)[2]) < bd) { bd = abs(al[k] - px(i)[2]); best = k; }
        ai |= (uint64_t)best << (3 * i);
        best = 0; bd = 1 << 30;
        for (int k = 0; k < 4; k++) {
            int d = 0; for (int j = 0; j < 3; j++) { const int x = co[k][j] - px(i)[kAt[j]]; d += x * x; }
            if (d < bd) { bd = d; best = k; }
        }
        ci |= (uint32_t)best << (2 * i);
    }
    for (int i = 0; i < 6; i++) b[2 + i] = (uint8_t)(ai >> (8 * i));
    for (int i = 0; i < 4; i++) b[12 + i] = (uint8_t)(ci >> (8 * i));
}

int patch(const char* key, uint8_t* p, uint32_t pitch, uint32_t w, uint32_t h, uint32_t dxgi)
{
    if (!s_xbox || (dxgi != 28 && dxgi != 77)) return 0;
    const ButtonIconTexture* t = find(key);       /* the 77s come back here unpacked, with the table's key */
    if (!t) t = find_spot(p, pitch, w, h, dxgi);
    if (!t || !load_atlas()) return 0;
    if (dxgi == 77) {   /* painted unpacked; only the blocks that changed are packed again */
        const size_t row = (size_t)w * 4;
        std::vector<uint8_t> px(row * h), was;
        for (uint32_t y = 0; y + 4 <= h; y += 4)
            for (uint32_t x = 0; x + 4 <= w; x += 4) bc3_decode(p + (size_t)(y / 4) * pitch + x * 4, &px[y * row + x * 4], row);
        was = px;
        patch(t->key, px.data(), (uint32_t)row, w, h, 28);
        for (uint32_t y = 0; y + 4 <= h; y += 4)
            for (uint32_t x = 0; x + 4 <= w; x += 4) {
                const size_t at = y * row + x * 4;
                bool same = true;
                for (int i = 0; i < 4 && same; i++) same = !memcmp(&px[at + i * row], &was[at + i * row], 16);
                if (!same) bc3_encode(&px[at], row, p + (size_t)(y / 4) * pitch + x * 4);
            }
        return 1;
    }
    bool kept = false;
    for (int i = 0; i < t->count; i++)          /* the crosses first, as the game drew them */
        if (t->spots[i].icon & 0x2000) {
            kept |= s_cross[t->spots[i].icon & 0xFF].px.empty();
            capture(p, pitch, w, h, t->spots[i]);
        }
    for (int i = 0; i < t->count; i++) {
        const ButtonIconSpot& sp = t->spots[i];
        if (sp.icon & 0x8000) recolor(p, pitch, w, h, sp);
        else if (sp.icon & 0x2000) continue;
        else if (sp.icon & 0x4000) {
            const Cross& c = s_cross[sp.icon & 0xFF];
            if (c.px.empty()) { s_cross_missing = true; continue; }
            paint(p, pitch, w, h, sp, Src{ c.px.data(), c.w, Box{ 0, 0, c.w, c.h } });
        } else {
            const int k = sp.icon & 0xFFF;     /* & 0x1000: over the picture */
            const ButtonIconCell& ic = kIconCells[k];
            paint(p, pitch, w, h, sp, Src{ s_atlas, s_aw, s_box[k], ic.sx, ic.sy, Box{ ic.rx, ic.ry, ic.rw, ic.rh } }, sp.icon & 0x1000);
        }
    }
    /* A texture painted earlier lacked a source seen only now: upload again. */
    if (kept && s_cross_missing) { s_cross_missing = false; rsx_tex_invalidate_all(); }
    /* DIVA_ICONS_DUMP=<dir> (debug): each painted texture as <key>.rgba,
     * rows as uploaded (G,B,A,R, bottom row first). */
    if (const char* d = getenv("DIVA_ICONS_DUMP")) {
        char path[600]; snprintf(path, sizeof path, "%s/%s.rgba", d, key);
        if (FILE* f = fopen(path, "wb")) {
            for (uint32_t y = 0; y < h; y++) fwrite(p + (size_t)y * pitch, 1, (size_t)w * 4, f);
            fclose(f);
        }
    }
    static int logged = 0;
    if (logged++ < 8) { printf("[icons] Xbox icons painted into %s (%d)\n", key, t->count); fflush(stdout); }
    return 1;
}

}  // namespace

/* The option (F1 menu): 0 auto, 1 PlayStation, 2 Xbox. */
extern "C" void diva_button_icons_set(int mode)
{
    s_mode = mode;
}

extern "C" int diva_button_icons_xbox(void) { return s_xbox == 1; }

/* Called a few times a second (options menu thread): follows the option and,
 * in Auto, the controllers; re-uploads the textures when it changes. */
extern "C" void diva_button_icons_tick(void)
{
    static int init = 0;
    if (!init) {
        init = 1;
        const char* e = getenv("DIVA_BUTTON_ICONS");
        if (e && !strcmp(e, "ps")) s_forced = 0;
        else if (e && !strcmp(e, "xbox")) s_forced = 1;
        g_rsx_tex_patch_shape = shape;
        g_rsx_tex_patch = patch;
    }
    const int xbox = s_forced >= 0 ? s_forced : s_mode == 2 ? 1 : s_mode == 1 ? 0 : cellPad_xinput_pads() > 0;
    if (xbox != s_xbox) {
        s_xbox = xbox;
        printf("[icons] %s button icons\n", xbox ? "Xbox" : "PlayStation");
        fflush(stdout);
        rsx_tex_invalidate_all();
    }
}
