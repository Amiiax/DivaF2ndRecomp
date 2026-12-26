package org.divaf2nd;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import java.nio.ByteBuffer;

/** What the F1 menu is drawn with on Android; called by port/gfx_android.h, whose constants these are. */
public final class Draw {
    private static final int LINE = 0, ARC = 1, CLOSE = 2;                  // GraphicsPath::Kind
    private static final int ONE_LINE = 0, ONE_LINE_ELLIPSIS = 1, WRAP = 2; // TextFit

    private final Bitmap picture;
    private final Canvas canvas;
    private final TextPaint paint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private Layout text;

    Draw(int w, int h) {
        picture = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        canvas = new Canvas(picture);
        canvas.save();
    }

    /** steps: kind, x, y, rx, ry, from, sweep each; width: of the line, negative to fill. */
    void shape(float[] steps, float width, float[] axis, float[] stops, int[] colors) {
        Path p = new Path();
        boolean open = false;
        for (int i = 0; i < steps.length; i += 7) {
            float x = steps[i + 1], y = steps[i + 2], rx = steps[i + 3], ry = steps[i + 4], sweep = steps[i + 6];
            switch ((int) steps[i]) {
                case LINE: if (open) p.lineTo(x, y); else p.moveTo(x, y); open = true; break;
                case CLOSE: p.close(); open = false; break;
                case ARC:                                                    // arcTo draws nothing for a whole turn
                    if (Math.abs(sweep) >= 360) p.addOval(x - rx, y - ry, x + rx, y + ry, Path.Direction.CW);
                    else { p.arcTo(x - rx, y - ry, x + rx, y + ry, steps[i + 5], sweep, !open); open = true; }
                    break;
            }
        }
        use(axis, stops, colors);
        paint.setStyle(width < 0 ? Paint.Style.FILL : Paint.Style.STROKE);
        paint.setStrokeWidth(Math.max(width, 0));
        canvas.drawPath(p, paint);
    }

    /** An empty clip (w < 0): none. */
    void clip(float x, float y, float w, float h) {
        canvas.restoreToCount(1);
        canvas.save();
        if (w >= 0) canvas.clipRect(x, y, x + w, y + h);
    }

    /** Prepares a text for show(): where its left edge is, its width and its height. */
    float[] layout(String s, float size, int style, float w, float h, int fit) {
        paint.setTypeface(Typeface.create(Typeface.SANS_SERIF, style));      // bold 1 and italic 2, as GDI+
        paint.setTextSize(size);
        paint.setStyle(Paint.Style.FILL);
        CharSequence t = fit == ONE_LINE_ELLIPSIS ? TextUtils.ellipsize(s, paint, w, TextUtils.TruncateAt.END) : s;
        float wide = Layout.getDesiredWidth(t, paint);
        int room = fit == WRAP ? (int) w : (int) Math.ceil(wide) + 1;
        StaticLayout.Builder b = StaticLayout.Builder.obtain(t, 0, t.length(), paint, Math.max(room, 1)).setIncludePad(false);
        if (fit == WRAP) {
            int lines = (int) (h / paint.getFontSpacing());
            b.setMaxLines(Math.max(lines, 1)).setEllipsize(TextUtils.TruncateAt.END);
        }
        text = b.build();
        if (fit != WRAP) return new float[] { 0, wide, text.getHeight() };
        float left = room, right = 0;
        for (int i = 0; i < text.getLineCount(); i++) {
            left = Math.min(left, text.getLineLeft(i));
            right = Math.max(right, text.getLineRight(i));
        }
        return new float[] { left, right - left, text.getHeight() };
    }

    void show(float x, float y, float[] axis, float[] stops, int[] colors) {
        canvas.save();
        canvas.translate(x, y);
        if (axis != null) for (int i = 0; i < 4; i += 2) { axis[i] -= x; axis[i + 1] -= y; }
        use(axis, stops, colors);
        paint.setStyle(Paint.Style.FILL);
        text.draw(canvas);
        canvas.restore();
    }

    /** The picture's points, red first, multiplied by their alpha. */
    void copy(ByteBuffer to) {
        picture.copyPixelsToBuffer(to);
        picture.recycle();
    }

    private void use(float[] axis, float[] stops, int[] colors) {            // no axis: a plain colour
        paint.setShader(axis == null ? null : new LinearGradient(axis[0], axis[1], axis[2], axis[3], colors, stops, Shader.TileMode.CLAMP));
        paint.setColor(axis == null ? colors[0] : 0xFF000000);
    }
}
