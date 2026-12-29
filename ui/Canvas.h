// A small software painter: smooth-edged shapes and text on a 32-bit image. No graphics library, same picture everywhere.
#pragma once
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../third_party/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "FontData.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace lente {

struct Color { float r, g, b, a; }; // 0..255, alpha 0..1
inline Color rgb(int hex, float a = 1) { return {float(hex >> 16 & 255), float(hex >> 8 & 255), float(hex & 255), a}; }
inline Color mixColor(Color x, Color y, float t) { t = std::min(1.f, std::max(0.f, t)); return {x.r + (y.r - x.r) * t, x.g + (y.g - x.g) * t, x.b + (y.b - x.b) * t, x.a + (y.a - x.a) * t}; }
struct Rect { float x, y, w, h; bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; } };
struct RoundedShape { // distance to the edge of a rectangle with round corners
    float cx, cy, hx, hy, rad;
    RoundedShape(const Rect& r, float radius) : cx(r.x + r.w / 2), cy(r.y + r.h / 2), hx(r.w / 2 - radius), hy(r.h / 2 - radius), rad(radius) {}
    float operator()(float x, float y) const { const float qx = std::fabs(x - cx) - hx, qy = std::fabs(y - cy) - hy; return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - rad; }
};
struct IRect { int x0, y0, x1, y1; bool empty() const { return x1 <= x0 || y1 <= y0; } };

class Font {
public:
    explicit Font(const unsigned char* d) { stbtt_InitFont(&f_, d, 0); }
    stbtt_fontinfo f_;
};

// All coordinates are in points; `scale` turns them into pixels.
class Canvas {
public:
    std::vector<uint32_t> px; int w = 0, h = 0; float scale = 1; IRect clip{0, 0, 0, 0};

    void resize(int pw, int ph, float s) { w = pw; h = ph; scale = s; px.assign(size_t(w) * size_t(h), 0xff000000u); noClip(); }
    void noClip() { clip = {0, 0, w, h}; }
    IRect pixels(const Rect& r) const {
        return {std::max(0, int(std::floor(r.x * scale))), std::max(0, int(std::floor(r.y * scale))), std::min(w, int(std::ceil((r.x + r.w) * scale))), std::min(h, int(std::ceil((r.y + r.h) * scale)))};
    }
    void copyFrom(const Canvas& o, const IRect& r) { for (int y = r.y0; y < r.y1; ++y) std::copy_n(&o.px[size_t(y) * size_t(w) + size_t(r.x0)], r.x1 - r.x0, &px[size_t(y) * size_t(w) + size_t(r.x0)]); }

    // shape(x, y): distance to the edge in points, negative inside. paint(x, y): the colour there. soft: width of a blurred edge.
    template <class Shape, class Paint> void draw(const Rect& box, Shape shape, Paint paint, float soft = 0) {
        IRect r = pixels({box.x - 1 - soft, box.y - 1 - soft, box.w + 2 + 2 * soft, box.h + 2 + 2 * soft});
        r = {std::max(r.x0, clip.x0), std::max(r.y0, clip.y0), std::min(r.x1, clip.x1), std::min(r.y1, clip.y1)};
        const float inv = 1 / scale, k = soft > 0 ? 1 / soft : scale;
        for (int y = r.y0; y < r.y1; ++y) {
            uint32_t* row = &px[size_t(y) * size_t(w)]; const float py = (float(y) + .5f) * inv;
            for (int x = r.x0; x < r.x1; ++x) {
                const float qx = (float(x) + .5f) * inv, d = .5f - shape(qx, py) * k; if (d <= 0) continue;
                float c = std::min(1.f, d); if (soft > 0) c = c * c * (3 - 2 * c);
                const Color q = paint(qx, py); blend(row[x], q, c * q.a);
            }
        }
    }
    void rounded(const Rect& r, float rad, Color c, float soft = 0) { draw(r, RoundedShape(r, rad), [=](float, float) { return c; }, soft); }
    void rounded(const Rect& r, float rad, Color top, Color bottom) { draw(r, RoundedShape(r, rad), [=](float, float y) { return mixColor(top, bottom, (y - r.y) / r.h); }); }
    void border(const Rect& r, float rad, float width, Color c) { auto s = RoundedShape(r, rad); draw(r, [=](float x, float y) { return std::fabs(s(x, y)) - width / 2; }, [=](float, float) { return c; }); }
    void circle(float cx, float cy, float rad, Color c, float soft = 0) { draw({cx - rad, cy - rad, 2 * rad, 2 * rad}, [=](float x, float y) { return std::hypot(x - cx, y - cy) - rad; }, [=](float, float) { return c; }, soft); }
    void ring(float cx, float cy, float rad, float width, Color c) { const float o = rad + width / 2; draw({cx - o, cy - o, 2 * o, 2 * o}, [=](float x, float y) { return std::fabs(std::hypot(x - cx, y - cy) - rad) - width / 2; }, [=](float, float) { return c; }); }
    void line(float x0, float y0, float x1, float y1, float width, Color c) {
        const float hw = width / 2, dx = x1 - x0, dy = y1 - y0, l = std::max(1e-6f, dx * dx + dy * dy);
        draw({std::min(x0, x1) - hw, std::min(y0, y1) - hw, std::fabs(dx) + width, std::fabs(dy) + width}, [=](float x, float y) {
            const float t = std::min(1.f, std::max(0.f, ((x - x0) * dx + (y - y0) * dy) / l)); return std::hypot(x - x0 - t * dx, y - y0 - t * dy) - hw; }, [=](float, float) { return c; });
    }
    // Round-ended arc, clockwise from a0 to a1, in radians from the right.
    void arc(float cx, float cy, float rad, float width, float a0, float a1, Color c) {
        const float hw = width / 2, o = rad + hw, mid = (a0 + a1) / 2, half = (a1 - a0) / 2, ex = rad * std::cos(half), ey = rad * std::sin(half), cm = std::cos(mid), sm = std::sin(mid), ch = std::cos(half);
        draw({cx - o, cy - o, 2 * o, 2 * o}, [=](float x, float y) {
            const float dx = x - cx, dy = y - cy, u = dx * cm + dy * sm, v = std::fabs(dy * cm - dx * sm), l = std::hypot(u, v);
            return (u >= l * ch ? std::fabs(l - rad) : std::hypot(u - ex, v - ey)) - hw; }, [=](float, float) { return c; });
    }
    // A smooth line through y values at even steps; overlapping pieces are merged first, so a see-through colour stays even.
    void curve(float x0, float step, const float* y, int n, float width, Color c) {
        if (n < 2) return;
        const float hw = width / 2; float lo = y[0], hi = y[0]; for (int i = 1; i < n; ++i) { lo = std::min(lo, y[i]); hi = std::max(hi, y[i]); }
        const int reach = int(std::ceil(hw / step)) + 1; const float far = hw + 1;
        std::vector<float> top(size_t(n), 1e9f), low(size_t(n), -1e9f); // how high and low the line goes near each step, to skip empty pixels
        for (int i = 0; i < n; ++i) for (int k = std::max(0, i - reach); k <= std::min(n - 1, i + reach + 1); ++k) { top[size_t(i)] = std::min(top[size_t(i)], y[k]); low[size_t(i)] = std::max(low[size_t(i)], y[k]); }
        draw({x0 - hw, lo - hw, step * float(n - 1) + width, hi - lo + width}, [&](float px_, float py) {
            const int m = std::min(n - 1, std::max(0, int((px_ - x0) / step))); if (py < top[size_t(m)] - far || py > low[size_t(m)] + far) return 1e6f;
            float best = 1e9f;
            for (int i = std::max(0, m - reach); i <= std::min(n - 2, m + reach); ++i) {
                const float ax = x0 + step * float(i), dy = y[i + 1] - y[i], qx = px_ - ax, qy = py - y[i], t = std::min(1.f, std::max(0.f, (qx * step + qy * dy) / (step * step + dy * dy)));
                const float ex = qx - t * step, ey = qy - t * dy; best = std::min(best, ex * ex + ey * ey);
            }
            return std::sqrt(best) - hw; }, [&](float, float) { return c; });
    }
    // A line y(x), with a glow if `glow` is not 0, quick enough to draw 60 times a second. `y` holds its height at the middle of every column of `area`, plus one more on either side.
    void ribbon(const IRect& area, const float* y, float width, Color c, float glow, Color glowColor) {
        const int n = area.x1 - area.x0, cell = std::max(1, int(scale + .5f)), step = 3 * cell, reach = int(std::ceil((width / 2 + glow) * scale / float(step))); const float half = width / 2 * scale, soft = glow * scale; // in pixels from here on
        // the glow is soft, so it is worked out for cells of a point each, from its distance to short straight pieces of the line
        std::vector<float> nearest;
        for (int cx = 0; cx < n && glow > 0; cx += cell) {
            const int m = cx / step, from = std::max(0, m - reach), to = std::min((n - 1) / step - 1, m + reach); float lo = 1e9f, hi = -1e9f; const float px_ = float(cx) + float(cell) / 2;
            for (int i = from; i <= to + 1; ++i) { const float v = y[1 + i * step] * scale; lo = std::min(lo, v); hi = std::max(hi, v); }
            const int x0 = std::max(clip.x0, area.x0 + cx), x1 = std::min(clip.x1, std::min(area.x1, area.x0 + cx + cell));
            const int top = std::max(clip.y0, int(lo - half - soft)) / cell * cell, rows = std::max(0, (std::min(clip.y1, int(std::ceil(hi + half + soft))) - top + cell - 1) / cell);
            nearest.assign(size_t(rows), 1e9f); float* best = nearest.data();
            for (int i = from; i <= to; ++i) { // piece by piece, so that the compiler can work out several rows at once
                const float ay = y[1 + i * step] * scale, dx = float(step), dy = y[1 + (i + 1) * step] * scale - ay, qx = px_ - float(i * step) - .5f, inv = 1 / (dx * dx + dy * dy), y0 = float(top) + float(cell) / 2 - ay, high = float(cell);
                for (int r = 0; r < rows; ++r) { const float qy = y0 + float(r) * high, t = std::min(1.f, std::max(0.f, (qx * dx + qy * dy) * inv)), ex = qx - t * dx, ey = qy - t * dy, d = ex * ex + ey * ey; best[r] = std::min(best[r], d); }
            }
            for (int r = 0; r < rows; ++r) {
                if (best[r] >= (half + soft) * (half + soft)) continue;
                float g = std::min(1.f, 1 - (std::sqrt(best[r]) - half) / soft); g = g * g * (3 - 2 * g) * glowColor.a; const int cy = top + r * cell;
                for (int yy = std::max(clip.y0, cy); yy < std::min(clip.y1, cy + cell); ++yy) for (int x = x0; x < x1; ++x) blend(px[size_t(yy) * size_t(w) + size_t(x)], glowColor, g);
            }
        }
        // the line itself, column by column
        for (int x = std::max(area.x0, clip.x0); x < std::min(area.x1, clip.x1); ++x) {
            const float* at = y + (x - area.x0) + 1; const float mid = *at * scale, slope = (at[1] - at[-1]) * scale / 2, k = 1 / std::sqrt(1 + slope * slope), far = (half + 1) / k; // k turns height above the line into distance from it
            for (int yy = std::max(clip.y0, int(mid - far)); yy < std::min(clip.y1, int(mid + far) + 1); ++yy) { const float v = std::min(1.f, half + .5f - std::fabs(float(yy) + .5f - mid) * k); if (v > 0) blend(px[size_t(yy) * size_t(w) + size_t(x)], c, v * c.a); }
        }
    }
    enum Align { Left, Center, Right };
    float textWidth(const Font& f, float size, const std::string& s) const {
        const float k = stbtt_ScaleForMappingEmToPixels(&f.f_, size); float x = 0;
        for (size_t i = 0; i < s.size();) { int a, b; const int cp = next(s, i); stbtt_GetCodepointHMetrics(&f.f_, cp, &a, &b); x += float(a + kern(f, cp, s, i)) * k; } return x;
    }
    void text(const Font& f, float size, float x, float baseline, const std::string& s, Color c, Align align = Center) {
        if (align != Left) x -= textWidth(f, size, s) * (align == Center ? .5f : 1);
        const float k = stbtt_ScaleForMappingEmToPixels(&f.f_, size * scale); float at = x * scale; const float by = baseline * scale;
        for (size_t i = 0; i < s.size();) {
            const int cp = next(s, i); int a, b, x0, y0, x1, y1; stbtt_GetCodepointHMetrics(&f.f_, cp, &a, &b);
            const float fx = at - std::floor(at), fy = by - std::floor(by);
            stbtt_GetCodepointBitmapBoxSubpixel(&f.f_, cp, k, k, fx, fy, &x0, &y0, &x1, &y1); const int gw = x1 - x0, gh = y1 - y0;
            if (gw > 0 && gh > 0) {
                glyph_.assign(size_t(gw) * size_t(gh), 0); stbtt_MakeCodepointBitmapSubpixel(&f.f_, glyph_.data(), gw, gh, gw, k, k, fx, fy, cp);
                const int ox = int(std::floor(at)) + x0, oy = int(std::floor(by)) + y0;
                for (int gy = std::max(0, clip.y0 - oy); gy < std::min(gh, clip.y1 - oy); ++gy) for (int gx = std::max(0, clip.x0 - ox); gx < std::min(gw, clip.x1 - ox); ++gx)
                    if (int v = glyph_[size_t(gy) * size_t(gw) + size_t(gx)]) blend(px[size_t(oy + gy) * size_t(w) + size_t(ox + gx)], c, c.a * float(v) / 255.f);
            }
            at += float(a + kern(f, cp, s, i)) * k;
        }
    }
private:
    static int kern(const Font& f, int cp, const std::string& s, size_t i) { return i < s.size() ? stbtt_GetCodepointKernAdvance(&f.f_, cp, next(s, i)) : 0; }
    static int next(const std::string& s, size_t& i) { // UTF-8, as far as this window needs it
        const auto c = static_cast<unsigned char>(s[i++]); if (c < 0x80) return c;
        const int more = c >= 0xE0 ? 2 : 1; int v = c & (more == 2 ? 15 : 31); for (int k = 0; k < more && i < s.size(); ++k) v = v << 6 | (static_cast<unsigned char>(s[i++]) & 63); return v;
    }
    static void blend(uint32_t& p, const Color& c, float a) {
        const int k = int(a * 256 + .5f), r = int(p >> 16 & 255), g = int(p >> 8 & 255), b = int(p & 255);
        p = 0xff000000u | uint32_t(r + ((int(c.r) - r) * k >> 8)) << 16 | uint32_t(g + ((int(c.g) - g) * k >> 8)) << 8 | uint32_t(b + ((int(c.b) - b) * k >> 8));
    }
    std::vector<unsigned char> glyph_;
};

} // namespace lente
