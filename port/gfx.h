/* The part of GDI+ options_menu.cpp draws with, off Windows: the menu is written
 * once and looks the same everywhere. A Canvas does the drawing: Cairo and Pango
 * on Linux (gfx_cairo.h), the system's own on Android (gfx_android.h). */
#pragma once
#include <algorithm>
#include <string>
#include <utility>
#include <vector>
#include <math.h>
#include "os.h"

typedef float REAL;
typedef unsigned char BYTE;

struct PointF { REAL X, Y; PointF(REAL x = 0, REAL y = 0) : X(x), Y(y) {} };
struct RectF {
    REAL X, Y, Width, Height;
    RectF(REAL x = 0, REAL y = 0, REAL w = 0, REAL h = 0) : X(x), Y(y), Width(w), Height(h) {}
    bool Contains(REAL x, REAL y) const { return x >= X && x < X + Width && y >= Y && y < Y + Height; }
};
struct Color { int a, r, g, b; Color(int A = 255, int R = 0, int G = 0, int B = 0) : a(A), r(R), g(G), b(B) {} };

struct Brush { PointF p, q; std::vector<std::pair<REAL, Color>> stops; };   /* one stop: a plain colour; more: along p-q */
struct SolidBrush : Brush { explicit SolidBrush(const Color& k) : Brush{ {}, {}, { { 0.0f, k } } } {} };
struct LinearGradientBrush : Brush {
    LinearGradientBrush(PointF a, PointF b, const Color& c, const Color& d) : Brush{ a, b, { { 0.0f, c }, { 1.0f, d } } } {}
    void SetInterpolationColors(const Color* c, const REAL* at, int n) { stops.clear(); for (int i = 0; i < n; i++) stops.push_back({ at[i], c[i] }); }
};
struct Pen { Color c; REAL w; Pen(const Color& k, REAL width) : c(k), w(width) {} };

struct FontFamily { explicit FontFamily(const wchar_t*) {} };   /* Segoe UI is Windows': the system's sans-serif */
enum { FontStyleRegular = 0, FontStyleBold = 1, FontStyleBoldItalic = 3, UnitPixel = 2 };
struct Font { REAL size; int style; Font(const FontFamily*, REAL px, int st, int) : size(px), style(st) {} };

enum StringAlignment { StringAlignmentNear, StringAlignmentCenter, StringAlignmentFar };
enum { StringTrimmingEllipsisCharacter = 3, StringFormatFlagsNoWrap = 0x1000, StringFormatFlagsMeasureTrailingSpaces = 0x800 };
struct StringFormat {
    int align = StringAlignmentNear, line = StringAlignmentNear, flags = 0;
    bool ellipsis = false, tight = false;   /* tight: GDI+'s typographic format, without its margins */
    void SetAlignment(StringAlignment a) { align = a; }
    void SetLineAlignment(StringAlignment a) { line = a; }
    void SetTrimming(int) { ellipsis = true; }
    void SetFormatFlags(int f) { flags = f; }
    int  GetFormatFlags() const { return flags; }
    static const StringFormat* GenericTypographic() { static const StringFormat t = [] { StringFormat f; f.tight = true; return f; }(); return &t; }
    StringFormat() {}
    explicit StringFormat(const StringFormat* f) { *this = *f; }
};

struct GraphicsPath {
    enum Kind { LINE, ARC, CLOSE };              /* a figure's first line moves to its point; angles in degrees, clockwise */
    struct Step { REAL kind, x, y, rx, ry, from, sweep; };
    std::vector<Step> s;
    void AddPolygon(const PointF* p, int n) { for (int i = 0; i < n; i++) s.push_back({ LINE, p[i].X, p[i].Y, 0, 0, 0, 0 }); CloseFigure(); }
    void AddArc(REAL x, REAL y, REAL w, REAL h, REAL from, REAL sweep) { s.push_back({ ARC, x + w / 2, y + h / 2, w / 2, h / 2, from, sweep }); }
    void CloseFigure() { s.push_back({ CLOSE, 0, 0, 0, 0, 0, 0 }); }
};

enum TextFit { ONE_LINE, ONE_LINE_ELLIPSIS, WRAP };   /* WRAP: as many lines as the height has, then an ellipsis */
#ifdef __ANDROID__
#include "gfx_android.h"
#else
#include "gfx_cairo.h"
#endif

enum { PixelFormat32bppPARGB, SmoothingModeAntiAlias, TextRenderingHintAntiAliasGridFit, PixelOffsetModeHalf };
struct Bitmap {
    int w, h, stride; BYTE* bits;            /* null: only to measure with */
    Bitmap(int W, int H, int row, int, BYTE* b) : w(W), h(H), stride(row), bits(b) {}
    Bitmap(int W, int H) : w(W), h(H), stride(W * 4), bits(nullptr) {}
};

struct Graphics {
    Canvas c;
    explicit Graphics(Bitmap* b) : c(b->w, b->h, b->stride, b->bits) {}
    void SetSmoothingMode(int) {}
    void SetTextRenderingHint(int) {}
    void SetPixelOffsetMode(int) {}

    void FillRectangle(const Brush* b, REAL x, REAL y, REAL w, REAL h) { c.fill(rect(x, y, w, h), *b); }
    void FillRectangle(const Brush* b, const RectF& r) { FillRectangle(b, r.X, r.Y, r.Width, r.Height); }
    void DrawRectangle(const Pen* p, REAL x, REAL y, REAL w, REAL h) { c.stroke(rect(x, y, w, h), *p); }
    void DrawRectangle(const Pen* p, const RectF& r) { DrawRectangle(p, r.X, r.Y, r.Width, r.Height); }
    void FillEllipse(const Brush* b, REAL x, REAL y, REAL w, REAL h) { c.fill(ellipse(x, y, w, h), *b); }
    void DrawEllipse(const Pen* p, REAL x, REAL y, REAL w, REAL h) { c.stroke(ellipse(x, y, w, h), *p); }
    void DrawLine(const Pen* p, REAL x0, REAL y0, REAL x1, REAL y1)
    { GraphicsPath g; g.s = { { GraphicsPath::LINE, x0, y0, 0, 0, 0, 0 }, { GraphicsPath::LINE, x1, y1, 0, 0, 0, 0 } }; c.stroke(g, *p); }
    void DrawPolygon(const Pen* p, const PointF* q, int n) { GraphicsPath g; g.AddPolygon(q, n); c.stroke(g, *p); }
    void FillPath(const Brush* b, const GraphicsPath* p) { c.fill(*p, *b); }
    void DrawPath(const Pen* n, const GraphicsPath* p) { c.stroke(*p, *n); }
    void SetClip(const RectF& r) { c.clip(&r); }
    void ResetClip() { c.clip(nullptr); }

    void MeasureString(const wchar_t* s, int, const Font* f, const PointF&, RectF* out) { MeasureString(s, -1, f, PointF(), nullptr, out); }
    void MeasureString(const wchar_t* s, int, const Font* f, const PointF& at, const StringFormat* sf, RectF* out)
    {
        const Canvas::Text t = c.layout(s, *f, 0, 0, ONE_LINE);
        *out = RectF(at.X, at.Y, t.w + 2 * margin(f, sf), t.h);
    }
    void DrawString(const wchar_t* s, int, const Font* f, const PointF& at, const Brush* b) { DrawString(s, -1, f, at, nullptr, b); }
    void DrawString(const wchar_t* s, int, const Font* f, const PointF& at, const StringFormat* sf, const Brush* b)
    {
        c.show(c.layout(s, *f, 0, 0, ONE_LINE), at.X + margin(f, sf), at.Y, *b);
    }
    void DrawString(const wchar_t* s, int, const Font* f, const RectF& r, const StringFormat* sf, const Brush* b)
    {
        static const StringFormat plain;
        if (!sf) sf = &plain;
        const REAL m = margin(f, sf);
        const Canvas::Text t = c.layout(s, *f, std::max(r.Width - 2 * m, 1.0f), r.Height,
                                        !(sf->flags & StringFormatFlagsNoWrap) ? WRAP : sf->ellipsis ? ONE_LINE_ELLIPSIS : ONE_LINE);
        c.show(t, sf->align == StringAlignmentNear ? r.X + m : sf->align == StringAlignmentFar ? r.X + r.Width - m - t.w : r.X + (r.Width - t.w) / 2,
               sf->line == StringAlignmentNear ? r.Y : sf->line == StringAlignmentFar ? r.Y + r.Height - t.h : r.Y + (r.Height - t.h) / 2, *b);
    }

private:
    static GraphicsPath rect(REAL x, REAL y, REAL w, REAL h) { const PointF p[] = { { x, y }, { x + w, y }, { x + w, y + h }, { x, y + h } }; GraphicsPath g; g.AddPolygon(p, 4); return g; }
    static GraphicsPath ellipse(REAL x, REAL y, REAL w, REAL h) { GraphicsPath g; g.AddArc(x, y, w, h, 0, 360); g.CloseFigure(); return g; }
    /* GDI+ leaves a sixth of the letter size on both sides of a text. */
    static REAL margin(const Font* f, const StringFormat* sf) { return sf && sf->tight ? 0 : f->size / 6; }
};
