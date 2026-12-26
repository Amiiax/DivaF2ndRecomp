/* The menu's Canvas (gfx.h) on Cairo and Pango, which shapes and finds fonts for
 * every language of the menu. */
#pragma once
#include <cairo.h>
#include <pango/pangocairo.h>
#include <memory>

struct Canvas {
    cairo_t* c;
    Canvas(int w, int h, int stride, BYTE* bits)
    {
        cairo_surface_t* s = bits ? cairo_image_surface_create_for_data(bits, CAIRO_FORMAT_ARGB32, w, h, stride)
                                  : cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        c = cairo_create(s);
        cairo_surface_destroy(s);                /* the cairo_t keeps it */
    }
    ~Canvas() { cairo_destroy(c); }
    Canvas(const Canvas&) = delete;

    void fill(const GraphicsPath& p, const Brush& b) { trace(p); use(b); cairo_fill(c); }
    void stroke(const GraphicsPath& p, const Pen& n) { trace(p); use(SolidBrush(n.c)); cairo_set_line_width(c, n.w); cairo_stroke(c); }
    void clip(const RectF* r)
    {
        cairo_reset_clip(c);
        if (!r) return;
        cairo_new_path(c);
        cairo_rectangle(c, r->X, r->Y, r->Width, r->Height);
        cairo_clip(c);
    }

    struct Unref { void operator()(PangoLayout* l) const { g_object_unref(l); } };
    struct Text { std::unique_ptr<PangoLayout, Unref> l; REAL x, w, h; };
    Text layout(const wchar_t* s, const Font& f, REAL w, REAL h, TextFit fit)
    {
        PangoLayout* l = pango_cairo_create_layout(c);
        PangoFontDescription* d = pango_font_description_from_string("Segoe UI, Noto Sans, Open Sans, DejaVu Sans, Sans");
        pango_font_description_set_absolute_size(d, f.size * PANGO_SCALE);
        if (f.style & 1) pango_font_description_set_weight(d, PANGO_WEIGHT_BOLD);
        if (f.style & 2) pango_font_description_set_style(d, PANGO_STYLE_ITALIC);
        pango_layout_set_font_description(l, d);
        pango_font_description_free(d);
        pango_layout_set_text(l, os_utf8(s).c_str(), -1);
        int tw; pango_layout_get_size(l, &tw, nullptr);
        if (fit == WRAP || (fit == ONE_LINE_ELLIPSIS && tw > w * PANGO_SCALE)) {
            pango_layout_set_width(l, (int)(w * PANGO_SCALE));
            pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        }
        if (fit == WRAP) {
            pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
            pango_layout_set_height(l, (int)(h * PANGO_SCALE));
        }
        PangoRectangle e; pango_layout_get_extents(l, nullptr, &e);
        return { std::unique_ptr<PangoLayout, Unref>(l), (REAL)e.x / PANGO_SCALE, (REAL)e.width / PANGO_SCALE, (REAL)e.height / PANGO_SCALE };
    }
    void show(const Text& t, REAL x, REAL y, const Brush& b)
    {
        use(b);
        cairo_move_to(c, x - t.x, y);
        pango_cairo_show_layout(c, t.l.get());
    }

private:
    void use(const Brush& b)
    {
        auto part = [](int v) { return v / 255.0; };
        if (b.stops.size() == 1) { const Color& k = b.stops[0].second; cairo_set_source_rgba(c, part(k.r), part(k.g), part(k.b), part(k.a)); return; }
        cairo_pattern_t* g = cairo_pattern_create_linear(b.p.X, b.p.Y, b.q.X, b.q.Y);
        for (const auto& [at, k] : b.stops) cairo_pattern_add_color_stop_rgba(g, at, part(k.r), part(k.g), part(k.b), part(k.a));
        cairo_set_source(c, g);
        cairo_pattern_destroy(g);
    }
    void trace(const GraphicsPath& p)
    {
        cairo_new_path(c);
        for (const auto& t : p.s) {
            if (t.kind == GraphicsPath::LINE) cairo_line_to(c, t.x, t.y);   /* the first one of a figure moves there */
            else if (t.kind == GraphicsPath::CLOSE) { cairo_close_path(c); cairo_new_sub_path(c); }
            else {
                cairo_save(c);
                cairo_translate(c, t.x, t.y);
                cairo_scale(c, t.rx, t.ry);
                cairo_arc(c, 0, 0, 1, t.from * M_PI / 180, (t.from + t.sweep) * M_PI / 180);
                cairo_restore(c);
            }
        }
    }
};
