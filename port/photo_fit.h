/* A picture for the Photo Studio's background, made to fit what the title takes:
 * a phone's photo is larger than that, and says in its Exif data how to turn it. */
#pragma once
#include <algorithm>
#include <cstring>
#include <vector>

/* The Exif orientation of a JPG, 1 to 8; 1 (as it is) when it says none. */
static int photo_turn(const std::vector<unsigned char>& b)
{
    const size_t n = b.size();
    if (n < 4 || b[0] != 0xFF || b[1] != 0xD8) return 1;
    for (size_t p = 2; p + 4 <= n && b[p] == 0xFF && b[p + 1] != 0xDA; ) {
        const size_t len = b[p + 2] << 8 | b[p + 3], end = p + 2 + len;
        if (len < 2 || end > n) return 1;
        const size_t t = p + 10;                          /* the TIFF block, after "Exif\0\0" */
        if (b[p + 1] == 0xE1 && t + 8 <= end && !memcmp(&b[p + 4], "Exif\0", 6)) {
            const bool le = b[t] == 'I';
            auto rd = [&](size_t o, int size) {           /* 0 past the end */
                unsigned v = 0;
                if (o + size > end) return 0u;
                for (int i = 0; i < size; i++) v |= (unsigned)b[o + i] << 8 * (le ? i : size - 1 - i);
                return v;
            };
            const size_t dir = t + rd(t + 4, 4);
            for (unsigned i = 0, k = rd(dir, 2); i < k; i++)
                if (rd(dir + 2 + 12 * i, 2) == 0x112) {
                    const unsigned v = rd(dir + 2 + 12 * i + 8, 2);
                    return v >= 1 && v <= 8 ? (int)v : 1;
                }
            return 1;
        }
        p = end;
    }
    return 1;
}

/* px (w x h, RGB) turned upright and, when larger, reduced to fit in mw x mh: w and h become the new size. */
static std::vector<unsigned char> photo_fit(const unsigned char* px, int& w, int& h, int turn, int mw, int mh)
{
    const bool side = turn >= 5;                          /* 5 to 8: lying on its side */
    const int uw = side ? h : w, uh = side ? w : h;
    const double k = std::max({ 1.0, (double)uw / mw, (double)uh / mh });
    const int nw = std::clamp((int)(uw / k + .5), 1, mw), nh = std::clamp((int)(uh / k + .5), 1, mh);
    std::vector<unsigned char> out((size_t)nw * nh * 3);
    for (int y = 0; y < nh; y++) {
        const int y0 = (int)((long long)y * uh / nh), y1 = std::max(y0 + 1, (int)((long long)(y + 1) * uh / nh));
        for (int x = 0; x < nw; x++) {
            const int x0 = (int)((long long)x * uw / nw), x1 = std::max(x0 + 1, (int)((long long)(x + 1) * uw / nw));
            unsigned long long s[3] = {};
            for (int v = y0; v < y1; v++)
                for (int u = x0; u < x1; u++) {           /* (u, v) upright -> (i, j) in the file */
                    int i = side ? v : u, j = side ? u : v;
                    if (turn == 2 || turn == 3 || turn == 7 || turn == 8) i = w - 1 - i;
                    if (turn == 3 || turn == 4 || turn == 6 || turn == 7) j = h - 1 - j;
                    const unsigned char* q = px + ((size_t)j * w + i) * 3;
                    s[0] += q[0]; s[1] += q[1]; s[2] += q[2];
                }
            const unsigned long long c = (unsigned long long)(y1 - y0) * (x1 - x0);
            for (int a = 0; a < 3; a++) out[((size_t)y * nw + x) * 3 + a] = (unsigned char)((s[a] + c / 2) / c);
        }
    }
    w = nw; h = nh;
    return out;
}
