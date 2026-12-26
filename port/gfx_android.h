/* The menu's Canvas (gfx.h) on Android: the system's own, through
 * android/java/org/divaf2nd/Draw.java. */
#pragma once
#include <SDL2/SDL_system.h>
#include <jni.h>

static jclass s_draw;
static jmethodID s_draw_new, s_draw_shape, s_draw_clip, s_draw_layout, s_draw_show, s_draw_copy;

/* On the Java thread that loads the library: only that one can find the app's classes. */
extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*)
{
    JNIEnv* e;
    if (vm->GetEnv((void**)&e, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    jclass c = e->FindClass("org/divaf2nd/Draw");
    if (!c) return JNI_ERR;
    s_draw = (jclass)e->NewGlobalRef(c);
    s_draw_new    = e->GetMethodID(c, "<init>", "(II)V");
    s_draw_shape  = e->GetMethodID(c, "shape", "([FF[F[F[I)V");
    s_draw_clip   = e->GetMethodID(c, "clip", "(FFFF)V");
    s_draw_layout = e->GetMethodID(c, "layout", "(Ljava/lang/String;FIFFI)[F");
    s_draw_show   = e->GetMethodID(c, "show", "(FF[F[F[I)V");
    s_draw_copy   = e->GetMethodID(c, "copy", "(Ljava/nio/ByteBuffer;)V");
    return e->ExceptionCheck() ? JNI_ERR : JNI_VERSION_1_6;
}

struct Canvas {
    JNIEnv* e = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject d;
    int w, h; BYTE* bits;
    Canvas(int W, int H, int, BYTE* b) : w(W), h(H), bits(b)   /* the menu's rows follow each other */
    {
        Frame f(e);
        d = e->NewGlobalRef(e->NewObject(s_draw, s_draw_new, (jint)w, (jint)h));
    }
    ~Canvas()
    {
        if (bits) {
            Frame f(e);
            e->CallVoidMethod(d, s_draw_copy, e->NewDirectByteBuffer(bits, (jlong)w * h * 4));
            for (BYTE *p = bits, *end = p + (size_t)w * h * 4; p < end; p += 4) std::swap(p[0], p[2]);   /* red first -> blue first */
        }
        e->DeleteGlobalRef(d);
    }
    Canvas(const Canvas&) = delete;

    void fill(const GraphicsPath& p, const Brush& b) { shape(p, -1, b); }
    void stroke(const GraphicsPath& p, const Pen& n) { shape(p, n.w, SolidBrush(n.c)); }
    void clip(const RectF* r)
    {
        Frame f(e);
        if (r) e->CallVoidMethod(d, s_draw_clip, r->X, r->Y, std::max(r->Width, 0.0f), std::max(r->Height, 0.0f));
        else e->CallVoidMethod(d, s_draw_clip, 0.0f, 0.0f, -1.0f, 0.0f);
    }

    struct Text { REAL x, w, h; };               /* the Java side keeps the last one */
    Text layout(const wchar_t* s, const Font& f, REAL tw, REAL th, TextFit fit)
    {
        Frame fr(e);
        std::u16string u;
        for (; *s; s++) {
            const uint32_t c = (uint32_t)*s;
            if (c > 0xFFFF) { u += (char16_t)(0xD800 + ((c - 0x10000) >> 10)); u += (char16_t)(0xDC00 + ((c - 0x10000) & 0x3FF)); }
            else u += (char16_t)c;
        }
        REAL r[3] = {};
        jobject a = e->CallObjectMethod(d, s_draw_layout, e->NewString((const jchar*)u.data(), (jsize)u.size()), f.size, (jint)f.style, tw, th, (jint)fit);
        if (a) e->GetFloatArrayRegion((jfloatArray)a, 0, 3, r);
        return { r[0], r[1], r[2] };
    }
    void show(const Text& t, REAL x, REAL y, const Brush& b)
    {
        Frame f(e);
        const Colors k = colors(b);
        e->CallVoidMethod(d, s_draw_show, x - t.x, y, k.axis, k.stops, k.argb);
    }

private:
    /* This thread never goes back to Java, so what each call makes is freed here. */
    struct Frame {
        JNIEnv* e;
        explicit Frame(JNIEnv* v) : e(v) { e->PushLocalFrame(16); }
        ~Frame() { if (e->ExceptionCheck()) { e->ExceptionDescribe(); e->ExceptionClear(); } e->PopLocalFrame(nullptr); }
    };
    struct Colors { jfloatArray axis, stops; jintArray argb; };
    jfloatArray floats(const REAL* v, size_t n)
    {
        jfloatArray a = e->NewFloatArray((jsize)n);
        e->SetFloatArrayRegion(a, 0, (jsize)n, v);
        return a;
    }
    Colors colors(const Brush& b)
    {
        std::vector<REAL> at; std::vector<jint> argb;
        for (const auto& [t, c] : b.stops) { at.push_back(t); argb.push_back((jint)((uint32_t)c.a << 24 | c.r << 16 | c.g << 8 | c.b)); }
        const REAL axis[4] = { b.p.X, b.p.Y, b.q.X, b.q.Y };
        jintArray a = e->NewIntArray((jsize)argb.size());
        e->SetIntArrayRegion(a, 0, (jsize)argb.size(), argb.data());
        return { b.stops.size() > 1 ? floats(axis, 4) : nullptr, floats(at.data(), at.size()), a };
    }
    void shape(const GraphicsPath& p, REAL width, const Brush& b)
    {
        static_assert(sizeof(GraphicsPath::Step) == 7 * sizeof(REAL));
        if (p.s.empty()) return;
        Frame f(e);
        const Colors k = colors(b);
        e->CallVoidMethod(d, s_draw_shape, floats(&p.s[0].kind, p.s.size() * 7), width, k.axis, k.stops, k.argb);
    }
};
