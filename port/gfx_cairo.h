/* The part of GDI+ options_menu.cpp draws with, on Cairo and Pango: the menu is
 * written once and looks the same off Windows. Pango shapes and finds fonts for
 * every language of the menu. */
#pragma once
#include <cairo.h>
#include <pango/pangocairo.h>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>
#include <math.h>
#include "os.h"

typedef float REAL;

struct PointF { REAL X, Y; PointF(REAL x = 0, REAL y = 0) : X(x), Y(y) {} };
struct RectF {
    REAL X, Y, Width, Height;
    RectF(REAL x = 0, REAL y = 0, REAL w = 0, REAL h = 0) : X(x), Y(y), Width(w), Height(h) {}
    bool Contains(REAL x, REAL y) const { return x >= X && x < X + Width && y >= Y && y < Y + Height; }
};
struct Color {
    double a, r, g, b;
    Color(int A = 255, int R = 0, int G = 0, int B = 0) : a(A / 255.0), r(R / 255.0), g(G / 255.0), b(B / 255.0) {}
};

struct Brush { virtual ~Brush() {} virtual void use(cairo_t* c) const = 0; };
struct SolidBrush : Brush {
    Color c;
    explicit SolidBrush(const Color& k) : c(k) {}
    void use(cairo_t* cr) const override { cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a); }
};
struct LinearGradientBrush : Brush {
    PointF p, q;
    std::vector<std::pair<REAL, Color>> stops;
    LinearGradientBrush(PointF a, PointF b, const Color& c, const Color& d) : p(a), q(b), stops{ { 0.0f, c }, { 1.0f, d } } {}
    void SetInterpolationColors(const Color* c, const REAL* at, int n) { stops.clear(); for (int i = 0; i < n; i++) stops.push_back({ at[i], c[i] }); }
    void use(cairo_t* cr) const override
    {
        cairo_pattern_t* g = cairo_pattern_create_linear(p.X, p.Y, q.X, q.Y);
        for (const auto& s : stops) cairo_pattern_add_color_stop_rgba(g, s.first, s.second.r, s.second.g, s.second.b, s.second.a);
        cairo_set_source(cr, g);
        cairo_pattern_destroy(g);
    }
};
struct Pen { Color c; REAL w; Pen(const Color& k, REAL width) : c(k), w(width) {} };

struct FontFamily { explicit FontFamily(const wchar_t*) {} };   /* Segoe UI is Windows': the desktop's sans-serif */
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
    struct Step { int kind; double x, y, rx, ry, a0, a1; };   /* 0 = line to, 1 = arc, 2 = close */
    std::vector<Step> s;
    void AddPolygon(const PointF* p, int n) { for (int i = 0; i < n; i++) s.push_back({ 0, p[i].X, p[i].Y, 0, 0, 0, 0 }); CloseFigure(); }
    void AddArc(REAL x, REAL y, REAL w, REAL h, REAL from, REAL sweep)
    { s.push_back({ 1, x + w / 2, y + h / 2, w / 2, h / 2, from * M_PI / 180, (from + sweep) * M_PI / 180 }); }
    void CloseFigure() { s.push_back({ 2, 0, 0, 0, 0, 0, 0 }); }
    void trace(cairo_t* c) const
    {
        cairo_new_path(c);
        for (const Step& t : s) {
            if (t.kind == 0) cairo_line_to(c, t.x, t.y);   /* the first one of a figure moves there */
            else if (t.kind == 2) { cairo_close_path(c); cairo_new_sub_path(c); }
            else {
                cairo_save(c);
                cairo_translate(c, t.x, t.y);
                cairo_scale(c, t.rx, t.ry);
                cairo_arc(c, 0, 0, 1, t.a0, t.a1);
                cairo_restore(c);
            }
        }
    }
};

enum { PixelFormat32bppPARGB, SmoothingModeAntiAlias, TextRenderingHintAntiAliasGridFit, PixelOffsetModeHalf };
typedef unsigned char BYTE;
struct Bitmap {
    cairo_surface_t* s;
    Bitmap(int w, int h, int stride, int, BYTE* bits) : s(cairo_image_surface_create_for_data(bits, CAIRO_FORMAT_ARGB32, w, h, stride)) {}
    Bitmap(int w, int h) : s(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h)) {}   /* to measure with */
    ~Bitmap() { cairo_surface_destroy(s); }
    Bitmap(const Bitmap&) = delete;
};

struct Graphics {
    cairo_t* c;
    explicit Graphics(Bitmap* b) : c(cairo_create(b->s)) {}
    ~Graphics() { cairo_destroy(c); }
    Graphics(const Graphics&) = delete;
    void SetSmoothingMode(int) {}
    void SetTextRenderingHint(int) {}
    void SetPixelOffsetMode(int) {}

    void FillRectangle(const Brush* b, REAL x, REAL y, REAL w, REAL h) { cairo_new_path(c); cairo_rectangle(c, x, y, w, h); fill(b); }
    void FillRectangle(const Brush* b, const RectF& r) { FillRectangle(b, r.X, r.Y, r.Width, r.Height); }
    void DrawRectangle(const Pen* p, REAL x, REAL y, REAL w, REAL h) { cairo_new_path(c); cairo_rectangle(c, x, y, w, h); stroke(p); }
    void DrawRectangle(const Pen* p, const RectF& r) { DrawRectangle(p, r.X, r.Y, r.Width, r.Height); }
    void FillEllipse(const Brush* b, REAL x, REAL y, REAL w, REAL h) { ellipse(x, y, w, h); fill(b); }
    void DrawEllipse(const Pen* p, REAL x, REAL y, REAL w, REAL h) { ellipse(x, y, w, h); stroke(p); }
    void DrawLine(const Pen* p, REAL x0, REAL y0, REAL x1, REAL y1) { cairo_new_path(c); cairo_move_to(c, x0, y0); cairo_line_to(c, x1, y1); stroke(p); }
    void DrawPolygon(const Pen* p, const PointF* q, int n) { GraphicsPath g; g.AddPolygon(q, n); DrawPath(p, &g); }
    void FillPath(const Brush* b, const GraphicsPath* p) { p->trace(c); fill(b); }
    void DrawPath(const Pen* n, const GraphicsPath* p) { p->trace(c); stroke(n); }
    void SetClip(const RectF& r) { cairo_reset_clip(c); cairo_new_path(c); cairo_rectangle(c, r.X, r.Y, r.Width, r.Height); cairo_clip(c); }
    void ResetClip() { cairo_reset_clip(c); }

    void MeasureString(const wchar_t* s, int, const Font* f, const PointF&, RectF* out) { MeasureString(s, -1, f, PointF(), nullptr, out); }
    void MeasureString(const wchar_t* s, int, const Font* f, const PointF& at, const StringFormat* sf, RectF* out)
    {
        PangoLayout* l = layout(s, f);
        int w, h; pango_layout_get_size(l, &w, &h);
        g_object_unref(l);
        *out = RectF(at.X, at.Y, (REAL)w / PANGO_SCALE + 2 * margin(f, sf), (REAL)h / PANGO_SCALE);
    }
    void DrawString(const wchar_t* s, int, const Font* f, const PointF& at, const Brush* b) { DrawString(s, -1, f, at, nullptr, b); }
    void DrawString(const wchar_t* s, int, const Font* f, const PointF& at, const StringFormat* sf, const Brush* b)
    {
        PangoLayout* l = layout(s, f);
        show(l, at.X + margin(f, sf), at.Y, b);
    }
    void DrawString(const wchar_t* s, int, const Font* f, const RectF& r, const StringFormat* sf, const Brush* b)
    {
        static const StringFormat plain;
        if (!sf) sf = &plain;
        const REAL m = margin(f, sf), room = r.Width - 2 * m;
        PangoLayout* l = layout(s, f);
        if (!(sf->flags & StringFormatFlagsNoWrap)) {   /* over as many lines as the box has */
            pango_layout_set_width(l, (int)(std::max(room, 1.0f) * PANGO_SCALE));
            pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
            pango_layout_set_height(l, (int)(r.Height * PANGO_SCALE));
            pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        } else if (sf->ellipsis) {
            int w; pango_layout_get_size(l, &w, nullptr);
            if (w > room * PANGO_SCALE) {
                pango_layout_set_width(l, (int)(std::max(room, 1.0f) * PANGO_SCALE));
                pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
            }
        }
        PangoRectangle e; pango_layout_get_extents(l, nullptr, &e);
        const REAL w = (REAL)e.width / PANGO_SCALE, h = (REAL)e.height / PANGO_SCALE;
        const REAL x = sf->align == StringAlignmentNear ? r.X + m : sf->align == StringAlignmentFar ? r.X + r.Width - m - w : r.X + (r.Width - w) / 2;
        const REAL y = sf->line == StringAlignmentNear ? r.Y : sf->line == StringAlignmentFar ? r.Y + r.Height - h : r.Y + (r.Height - h) / 2;
        show(l, x - (REAL)e.x / PANGO_SCALE, y, b);
    }

private:
    void fill(const Brush* b) { b->use(c); cairo_fill(c); }
    void stroke(const Pen* p) { cairo_set_source_rgba(c, p->c.r, p->c.g, p->c.b, p->c.a); cairo_set_line_width(c, p->w); cairo_stroke(c); }
    void ellipse(REAL x, REAL y, REAL w, REAL h) { GraphicsPath p; p.AddArc(x, y, w, h, 0, 360); p.CloseFigure(); p.trace(c); }
    /* GDI+ leaves a sixth of the letter size on both sides of a text. */
    static REAL margin(const Font* f, const StringFormat* sf) { return sf && sf->tight ? 0 : f->size / 6; }
    PangoLayout* layout(const wchar_t* s, const Font* f)
    {
        PangoLayout* l = pango_cairo_create_layout(c);
        PangoFontDescription* d = pango_font_description_from_string("Segoe UI, Noto Sans, Open Sans, DejaVu Sans, Sans");
        pango_font_description_set_absolute_size(d, f->size * PANGO_SCALE);
        if (f->style & 1) pango_font_description_set_weight(d, PANGO_WEIGHT_BOLD);
        if (f->style & 2) pango_font_description_set_style(d, PANGO_STYLE_ITALIC);
        pango_layout_set_font_description(l, d);
        pango_font_description_free(d);
        pango_layout_set_text(l, os_utf8(s).c_str(), -1);
        return l;
    }
    void show(PangoLayout* l, REAL x, REAL y, const Brush* b)
    {
        b->use(c);
        cairo_move_to(c, x, y);
        pango_cairo_show_layout(c, l);
        g_object_unref(l);
    }
};
