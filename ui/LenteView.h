// Lente's window: draws itself into a Canvas and turns mouse moves into parameter changes.
// Nothing here knows about macOS, Windows or a plug-in format. Only what changed is painted again.
#pragma once
#include "../src/LenteEngine.h"
#include "Canvas.h"

namespace lente {

struct ViewHost {
    virtual ~ViewHost() = default;
    virtual float viewGet(int id) = 0;
    virtual void viewBegin(int id) = 0;
    virtual void viewSet(int id, float v) = 0;
    virtual void viewEnd(int id) = 0;
    virtual int viewPreset() = 0; // -1: none
    virtual void viewLoadPreset(int n) = 0;
    virtual void viewSnapshot(Snapshot& s) = 0;
};

class View {
public:
    static const int kWidth = 860, kHeight = 548;
    static constexpr double kFrame = 1 / 60.; // seconds between animation steps, at best

    explicit View(ViewHost& h, int fastest = 1) : host_(h), fastest_(fastest), slow_(fastest) { // fastest: 1 for 60 frames a second, 2 for 30
        std::fill_n(trace_, kPoints, 0.f); std::fill_n(shown_, kNumKnobs, -1e9f);
    }

    void resize(int pw, int ph) {
        const float s = std::min(float(pw) / kWidth, float(ph) / kHeight); back_.resize(pw, ph, s); front_.resize(pw, ph, s);
        paintBack(); all_ = true;
    }
    const Canvas& image() const { return front_; }
    // The places that move all the time, in pixels: the line with its number, both reels and the level. Macs give each a small layer of its own.
    static const int kNumMoving = 4;
    IRect moving(int i) const { static const Rect at[kNumMoving] = {{260, 83, 340, 138}, {99, 135, 66, 66}, {695, 135, 66, 66}, {287, 237, 284, 12}}; return front_.pixels(at[i]); }

    // The time to leave between two steps. The platform reports what drawing a frame cost; on a slow computer the window then runs
    // at 30, 20 or 15 frames a second instead, so that it never takes more than about a tenth of a processor core.
    double interval() const { return kFrame * slow_; }
    void spent(double seconds) {
        if (menu_) return; // a new highlighted row repaints everything, which says nothing about the moving picture
        cost_ += (seconds - cost_) * .05; const double need = cost_ * 10 / kFrame; // in frames
        if (need > slow_ && slow_ < 4) ++slow_; else if (slow_ > fastest_ && need < (slow_ - 1) * .7) --slow_;
    }

    // Brings the picture up to date and lists what changed, in pixels. `dt` is the time since the last call.
    const std::vector<IRect>& tick(double dt) {
        dirty_.clear(); if (!front_.w) return dirty_;
        Snapshot s; host_.viewSnapshot(s);
        idle_ = s.blocks == blocks_ ? idle_ + dt : 0; blocks_ = s.blocks; if (idle_ > .4) { s.awake = false; s.level = 0; } // the host has stopped sending audio
        level_ = s.level > level_ ? s.level : level_ + (s.level - level_) * float(std::min(1., dt * 6));
        const bool run = s.awake && (s.tapeSpeed > 0 || moving_); moving_ = s.awake && s.tapeSpeed > 0;
        if (menu_ && !all_) return dirty_; // the list lies over everything, so the picture waits until it closes
        if (all_) { front_.copyFrom(back_, {0, 0, front_.w, front_.h}); }
        if (run) {
            static const float turns[] = {.12f, .2f, .32f, .5f}; angle_ += float(dt * 2 * kPi) * turns[int(host_.viewGet(P_SPEED))] * s.tapeSpeed; if (angle_ > 1e4f) angle_ = 0;
            for (scroll_ += dt * 20; scroll_ >= 1; scroll_ -= 1) { // 20 new points a second, and the line glides between them
                std::copy(trace_ + 1, trace_ + kPoints, trace_); trace_[kPoints - 1] = std::max(-90.f, std::min(90.f, s.tapeSpeed < .999f ? (s.tapeSpeed - 1) * 90 : s.cents)); cents_ += (trace_[kPoints - 1] - cents_) * .35f;
            }
        }
        const int lit = lights(level_), cents = int(std::lround(cents_)); textAge_ += dt;
        if ((cents != text_ && textAge_ > .1) || all_) { text_ = cents; textAge_ = 0; part({340, 84, 180, 20}, [&] { paintCents(); }); }
        if (run || all_) { paintTrace(); part({100, 136, 64, 64}, [&] { paintHub(kLeftX, angle_); }); part({696, 136, 64, 64}, [&] { paintHub(kRightX, angle_ * 1.34f); }); }
        if (lit != lit_ || all_) { lit_ = lit; part({288, 238, 282, 10}, [&] { paintLevel(); }); }
        for (int k = 0; k < kNumKnobs; ++k) { const float v = host_.viewGet(kKnobs[k].id); if (v != shown_[k] || all_) { shown_[k] = v; const float r = kKnobs[k].big ? 47.f : 29.f, x = kKnobs[k].x, y = kKnobs[k].y; part({x - r, y - r, 2 * r, r + (kKnobs[k].big ? 78.f : 55.f)}, [&] { paintKnob(kKnobs[k], v); }); } }
        const int preset = host_.viewPreset(), speed = int(host_.viewGet(P_SPEED)), stop = host_.viewGet(P_STOP) > .5f;
        if (preset != preset_ || all_) { preset_ = preset; part({268, 17, 266, 36}, [&] { paintPreset(); }); }
        if (speed != speed_ || all_) { speed_ = speed; part({563, 17, 182, 36}, [&] { paintSpeed(); }); }
        if (stop != stop_ || all_) { stop_ = stop; part({750, 10, 90, 50}, [&] { paintStop(); }); }
        if (menu_) { front_.noClip(); paintMenu(); }
        if (all_) dirty_.assign(1, {0, 0, front_.w, front_.h});
        all_ = false; front_.noClip(); return dirty_;
    }

    // ---- mouse, in pixels
    void down(int px, int py, bool twice, bool alternate) {
        const float x = float(px) / front_.scale, y = float(py) / front_.scale; lastY_ = py;
        if (menu_) { const int i = menuItem(x, y); menu_ = false; all_ = true; if (i >= 0) host_.viewLoadPreset(i); return; }
        const int k = knobAt(x, y);
        if (k >= 0) {
            const int id = kKnobs[k].id;
            if (twice || alternate) { host_.viewBegin(id); host_.viewSet(id, kParams[id].def); host_.viewEnd(id); return; }
            drag_ = id; at_ = toNorm(id, host_.viewGet(id)); host_.viewBegin(id); return;
        }
        if (Rect{271, 20, 34, 30}.has(x, y)) step(-1);
        else if (Rect{497, 20, 34, 30}.has(x, y)) step(1);
        else if (Rect{305, 20, 192, 30}.has(x, y)) { menu_ = true; hover_ = -1; all_ = true; }
        else if (Rect{566, 20, 176, 30}.has(x, y)) once(P_SPEED, float(std::min(3, int((x - 566) / 44))));
        else if (Rect{754, 15, 82, 39}.has(x, y)) once(P_STOP, host_.viewGet(P_STOP) > .5f ? 0.f : 1.f);
    }
    void move(int px, int py, bool fine) {
        if (menu_) { const int i = menuItem(float(px) / front_.scale, float(py) / front_.scale); if (i != hover_) { hover_ = i; all_ = true; } }
        if (drag_ < 0) return;
        at_ = std::min(1., std::max(0., at_ + double(lastY_ - py) / front_.scale / (fine ? 1200 : 180))); lastY_ = py; host_.viewSet(drag_, fromNorm(drag_, at_));
    }
    void up() { if (drag_ >= 0) host_.viewEnd(drag_); drag_ = -1; }
    bool wheel(int px, int py, double notches, bool fine) {
        const int k = knobAt(float(px) / front_.scale, float(py) / front_.scale); if (k < 0 || menu_ || drag_ >= 0) return false;
        const int id = kKnobs[k].id; host_.viewBegin(id); host_.viewSet(id, fromNorm(id, toNorm(id, host_.viewGet(id)) + notches * (fine ? .004 : .02))); host_.viewEnd(id); return true;
    }
    bool dragging() const { return drag_ >= 0; }

private:
    struct Knob { int id; float x, y; bool big; int color; };
    static const int kNumKnobs = 12, kSteps = 112, kPoints = kSteps + 4; // the trace is 112 steps of 3 points wide
    static constexpr float kLeftX = 132, kRightX = 728, kReelY = 168;
    static constexpr Knob kKnobs[kNumKnobs] = {
        {P_DRIVE, 94, 352, true, 0xff5a4b}, {P_WOW, 229, 352, true, 0x17b5a0}, {P_FLUTTER, 335, 352, true, 0x17b5a0}, {P_DRIFT, 441, 352, true, 0x17b5a0}, {P_WEAR, 596, 352, true, 0xf5a11c}, {P_MIX, 766, 352, true, 0x5f63ea},
        {P_BIAS, 94, 466, false, 0xff5a4b}, {P_WOWRATE, 282, 466, false, 0x17b5a0}, {P_SPREAD, 388, 466, false, 0x17b5a0}, {P_DROPOUTS, 552, 466, false, 0xf5a11c}, {P_HISS, 640, 466, false, 0xf5a11c}, {P_OUTPUT, 766, 466, false, 0x5f63ea}};
    static const int kInk = 0x1b2047;

    static const Font& bold() { static const Font f(kFontBold); return f; }
    static const Font& heavy() { static const Font f(kFontExtraBold); return f; }
    static int lights(float level) { const float db = 20 * std::log10(std::max(level, 1e-5f)); return std::min(28, std::max(0, int((db + 42) / 42 * 28 + .5f))); }
    int knobAt(float x, float y) const { for (int k = 0; k < kNumKnobs; ++k) if (std::hypot(x - kKnobs[k].x, y - kKnobs[k].y) < (kKnobs[k].big ? 45 : 28)) return k; return -1; }
    int menuItem(float x, float y) const { return x >= 271 && x < 531 && y >= 60 && y < 60 + 26 * kNumPresets ? int((y - 60) / 26) : -1; }
    void step(int by) { const int p = host_.viewPreset(); host_.viewLoadPreset(p < 0 ? 0 : (p + by + kNumPresets) % kNumPresets); }
    void once(int id, float v) { host_.viewBegin(id); host_.viewSet(id, v); host_.viewEnd(id); }

    template <class F> void part(const Rect& r, F paint) {
        const IRect p = front_.pixels(r); if (p.empty()) return;
        front_.clip = p; if (!all_) front_.copyFrom(back_, p); paint(); dirty_.push_back(p);
    }

    // ---- the parts that never change
    void paintBack() {
        Canvas& c = back_; c.noClip(); const float W = float(c.w) / c.scale, H = float(c.h) / c.scale;
        c.draw({0, 0, W, H}, [](float, float) { return -9.f; }, [=](float x, float y) { return mixColor(rgb(0xe6eaf5), rgb(0x9dadd0), x / W * .3f + y / H * .7f); });
        // a fine grain, so that the lacquer does not look flat
        uint32_t s = 1; for (auto& p : c.px) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; const int n = int(s % 5) - 2; auto k = [&](int sh) { return uint32_t(std::min(255, std::max(0, int(p >> sh & 255) + n))) << sh; }; p = 0xff000000u | k(16) | k(8) | k(0); }
        c.text(heavy(), 37, 27, 45.5f, "lente", rgb(kInk), Canvas::Left);
        float y[64]; for (int i = 0; i < 64; ++i) { const float t = float(i) / 63; y[i] = 43.5f - 11 * std::exp(-std::pow((t - .45f) / .19f, 2.f)); } c.curve(131, 1.9f, y, 64, 4.6f, rgb(0xff5a4b));

        c.rounded({271, 21, 260, 28}, 14, rgb(0xf3f5fb), rgb(0xe2e7f3)); c.border({271, 21, 260, 28}, 14, 1, rgb(0xa9b5d3));
        for (float d : {-1.f, 1.f}) { const float x = d < 0 ? 289.f : 513.f; c.line(x - d * 3, 29.5f, x + d * 3, 35, 2.4f, rgb(kInk)); c.line(x + d * 3, 35, x - d * 3, 40.5f, 2.4f, rgb(kInk)); }
        c.rounded({566, 20, 176, 30}, 15, rgb(0x8fa0c6, .75f), rgb(0xa6b4d5, .75f));

        // the deck window
        const Rect win{25, 67, 810, 202}; c.rounded({25, 69, 810, 202}, 24, rgb(0xffffff, .75f)); c.rounded(win, 24, rgb(0x64749f)); const Rect in{27.5f, 69.5f, 805, 197};
        c.draw(in, RoundedShape(in, 21.5f), [](float x, float yy) { const Color a = mixColor(rgb(0x161735), rgb(0x1c2150), (yy - 69) / 197); const float d = std::hypot((x - 430) / 260, (yy - 150) / 110); return mixColor(rgb(0x1a3d50), a, d * d); });
        auto shape = RoundedShape(in, 21.5f);
        c.draw({27, 69, 806, 80}, [=](float x, float yy) { return std::max(shape(x, yy), yy - (147 - 63 * std::sin(float(kPi) / 2 * std::min(1.f, (x - 27) / 806)))); }, [](float, float) { return rgb(0xffffff, .075f); });
        reel(c, kLeftX, 78); reel(c, kRightX, 58);
        c.line(159, 95.5f, 222, 129, 1.6f, rgb(0xa4626c)); c.line(222, 129, 262, 162, 1.6f, rgb(0xa4626c)); c.line(598, 162, 648, 136, 1.6f, rgb(0xa4626c)); c.line(648, 136, 700, 117.5f, 1.6f, rgb(0xa4626c));
        for (auto p : {std::make_pair(222.f, 129.f), std::make_pair(648.f, 136.f)}) { c.circle(p.first, p.second, 6.6f, rgb(0xe9edf8)); c.circle(p.first, p.second, 2.6f, rgb(0x14162f)); }
        for (float yy : {122.f, 202.f}) for (float x = 262; x < 597; x += 8.2f) c.line(x, yy, x + 3, yy, .8f, rgb(0x5ea6a0, .65f));
        c.text(bold(), 11, 253, 126, "+50", rgb(0x74b3ac), Canvas::Right); c.text(bold(), 11, 253, 206, "\u221250", rgb(0x74b3ac), Canvas::Right);
        c.text(bold(), 11, 279, 247, "Tape level", rgb(0x74b3ac), Canvas::Right);

        for (auto& p : {Rect{26.5f, 285, 135, 244.5f}, Rect{176.5f, 285, 317, 244.5f}, Rect{508.5f, 285, 175, 244.5f}, Rect{698.5f, 285, 135, 244.5f}}) { c.rounded(p, 13, rgb(0xffffff, .38f), rgb(0xffffff, .30f)); c.border(p, 13, 1, rgb(0xffffff, .8f)); }
        for (auto& k : kKnobs) {
            const float r = k.big ? 32.f : 17.f, R = k.big ? 41.5f : 24.5f; c.arc(k.x, k.y, R, k.big ? 4.6f : 3.6f, float(kPi) * .75f, float(kPi) * 2.25f, rgb(0x8c9cc4, .62f));
            c.circle(k.x + r * .1f, k.y + r * .32f, r * .86f, rgb(0x1f2a55, .55f), r * .55f);
            const float teeth = k.big ? 36.f : 24.f, deep = k.big ? .75f : .5f;
            c.draw({k.x - r - 1, k.y - r - 1, 2 * r + 2, 2 * r + 2}, [=](float x, float yy) { return std::hypot(x - k.x, yy - k.y) - r - deep * std::cos(teeth * std::atan2(yy - k.y, x - k.x)); }, [=](float, float yy) { return mixColor(rgb(0x3b4173), rgb(0x15183a), (yy - k.y + r) / (2 * r)); });
            const float q = r * .875f; c.circle(k.x, k.y, q, rgb(0x6d75a8, .55f)); c.draw({k.x - q, k.y - q, 2 * q, 2 * q}, [=](float x, float yy) { return std::hypot(x - k.x, yy - k.y) - q + .7f; }, [=](float x, float yy) { return mixColor(rgb(0x565d95), rgb(0x232754), std::hypot(x - k.x + q * .35f, yy - k.y + q * .8f) / (q * 1.7f)); });
            c.text(bold(), k.big ? 14 : 12, k.x, k.y + (k.big ? 59 : 38), k.id == P_SPEED ? "" : kParams[k.id].name, rgb(kInk));
        }
    }
    static void reel(Canvas& c, float x, float r) {
        c.circle(x, kReelY, 85, rgb(0x0a0d22, .75f)); c.ring(x, kReelY, 85, 1, rgb(0x4a5688));
        c.draw({x - r, kReelY - r, 2 * r, 2 * r}, [=](float px, float py) { return std::hypot(px - x, py - kReelY) - r; }, [=](float px, float py) {
            const float d = std::hypot(px - x, py - kReelY), a = std::atan2(py - kReelY, px - x); // rings of tape, and light that falls across them
            const float wind = .5f + .5f * std::sin(d * 1.9f + 3 * std::sin(d * .23f)), sheen = std::pow(std::fabs(std::cos(a + .95f)), 14.f);
            return mixColor(mixColor(rgb(0x4a2734), rgb(0x643641), wind), rgb(0xa9757c), sheen * .55f + (d > r - 1.6f ? .5f : 0)); });
        c.circle(x, kReelY, 31, rgb(0xdfe4f3)); c.circle(x, kReelY, 29.5f, rgb(0xf4f6fc)); c.circle(x, kReelY, 20.5f, rgb(0x0f1230)); // the hub
    }

    // ---- the parts that move
    void paintHub(float x, float a) {
        Canvas& c = front_; // the disc under it is in paintBack
        for (int i = 0; i < 6; ++i) { const float t = a + float(i) * float(kPi) / 3, k = std::cos(t), s = std::sin(t); c.line(x + k * 14.5f, kReelY + s * 14.5f, x + k * 21, kReelY + s * 21, 5, rgb(0xeef1f9)); }
        for (int i = 0; i < 3; ++i) { const float t = a + .42f + float(i) * float(kPi) * 2 / 3; c.circle(x + std::cos(t) * 25.4f, kReelY + std::sin(t) * 25.4f, 2.4f, rgb(0xff5a4b)); }
    }
    float traceAt(float x) const { // a smooth curve through the points, which settles on the tape at both ends
        const float u = std::max(0.f, std::min(float(kSteps), (x - 262) / 3)), at = u + float(scroll_), edge = std::min(1.f, std::min(u, kSteps - u) / 10); const int i = std::min(kSteps, int(at)); const float t = at - float(i), *p = trace_ + i;
        const float v = ((1 - t) * (1 - t) * (1 - t) * p[0] + (3 * t * t * t - 6 * t * t + 4) * p[1] + (3 * t * (1 + t - t * t) + 1) * p[2] + t * t * t * p[3]) / 6 * .8f;
        return 162 - v / std::sqrt(1 + v * v / 3600) * edge * edge * (3 - 2 * edge); // bends over gently towards the edges of the window
    }
    void paintTrace() {
        IRect r = front_.pixels({261, 105, 338, 115}); column_.resize(size_t(r.x1 - r.x0) + 2); float lo = 162, hi = 162;
        for (size_t i = 0; i < column_.size(); ++i) { const float y = traceAt((float(r.x0) + float(i) - .5f) / front_.scale); column_[i] = y; lo = std::min(lo, y); hi = std::max(hi, y); }
        lo -= 7.5f; hi += 7.5f; const Rect all{261, std::min(lo, traceTop_), 338, std::max(hi, traceEnd_) - std::min(lo, traceTop_)}; traceTop_ = lo; traceEnd_ = hi; // where the line is, and where it was
        part(all, [&] { front_.ribbon(r, column_.data(), 2.6f, rgb(0x73f3da), 5.2f, rgb(0x5ff0d4, .28f)); });
    }
    void paintCents() { front_.text(bold(), 15.5f, 430, 100, (text_ > 0 ? "+" : text_ < 0 ? "\u2212" : "") + std::to_string(std::abs(text_)) + " cents", rgb(0xd9fff5)); }
    void paintLevel() { for (int i = 0; i < 28; ++i) front_.rounded({291 + float(i) * 9.9f, 241, 8, 4}, 2, i < lit_ ? i > 23 ? rgb(0xff8a70) : rgb(0x73f3da) : rgb(0x343a70)); }
    void paintKnob(const Knob& k, float v) {
        Canvas& c = front_; const float R = k.big ? 41.5f : 24.5f, w = k.big ? 4.6f : 3.6f, r = k.big ? 32.f : 17.f, a0 = float(kPi) * .75f, a = a0 + float(toNorm(k.id, v)) * float(kPi) * 1.5f, z = k.id == P_OUTPUT ? a0 + float(toNorm(k.id, 0)) * float(kPi) * 1.5f : a0;
        if (std::fabs(a - z) > .004f) c.arc(k.x, k.y, R, w, std::min(a, z), std::max(a, z), rgb(k.color));
        const float cs = std::cos(a), sn = std::sin(a); c.line(k.x + cs * r * .42f, k.y + sn * r * .42f, k.x + cs * r * .7f, k.y + sn * r * .7f, k.big ? 3.6f : 2.4f, rgb(0xffffff));
        char t[32]; formatParam(k.id, v, t, sizeof t); c.text(bold(), k.big ? 12 : 11, k.x, k.y + (k.big ? 74 : 51.5f), t, rgb(0x3c4672));
    }
    void paintPreset() { front_.text(bold(), 14.5f, 401, 40.5f, preset_ >= 0 && preset_ < kNumPresets ? kPresets[preset_].name : "Custom", rgb(kInk)); }
    void paintSpeed() {
        for (int i = 0; i < 4; ++i) { const float x = 588 + float(i) * 44; if (i == speed_) front_.rounded({x - 19, 23, 38, 24}, 12, rgb(0x343a72), rgb(0x1d2149)); front_.text(bold(), 13, x, 40, kSpeedNames[i], i == speed_ ? rgb(0xffffff) : rgb(kInk)); }
    }
    void paintStop() {
        Canvas& c = front_; const float d = stop_ ? 3.f : 0.f; c.rounded({754, 15, 82, 39}, 10, rgb(0x7081ad)); c.rounded({756, 20, 78, 32.5f}, 8, rgb(0xb92e27));
        c.rounded({756, 17 + d, 78, 32.5f - d * .3f}, 8, stop_ ? rgb(0xe04a3d) : rgb(0xff8071), stop_ ? rgb(0xd63f33) : rgb(0xf4503f));
        if (stop_) { for (int i = 0; i < 12; ++i) { const float hgt = 6 - float(i) * .5f; c.line(769 + float(i) * .85f, 34.5f + d - hgt, 769 + float(i) * .85f, 34.5f + d + hgt, 1, rgb(0xffffff)); } }
        else c.rounded({768, 29, 10.5f, 10.5f}, 1.8f, rgb(0xffffff));
        c.text(bold(), 14, 802, 39 + d, stop_ ? "Play" : "Stop", rgb(0xffffff));
    }
    void paintMenu() {
        Canvas& c = front_; const Rect r{271, 55, 260, 26.f * kNumPresets + 10}; c.rounded({r.x + 2, r.y + 8, r.w - 4, r.h - 4}, 14, rgb(0x0a0d28, .5f), 18); c.rounded(r, 13, rgb(0xf7f8fd)); c.border(r, 13, 1, rgb(0xa9b5d3));
        for (int i = 0; i < kNumPresets; ++i) { const float y = 60 + 26.f * float(i); if (i == hover_ || i == preset_) c.rounded({r.x + 6, y + 1, r.w - 12, 24}, 8, i == hover_ ? rgb(0x2a2f63) : rgb(0xdfe5f4)); c.text(bold(), 13.5f, 401, y + 18, kPresets[i].name, i == hover_ ? rgb(0xffffff) : rgb(kInk)); }
    }

    ViewHost& host_; const int fastest_; int slow_; Canvas back_, front_; std::vector<IRect> dirty_; std::vector<float> column_; bool all_ = true, menu_ = false, moving_ = false;
    float shown_[kNumKnobs], trace_[kPoints], traceTop_ = 162, traceEnd_ = 162, cents_ = 0, level_ = 0, angle_ = .3f; int lit_ = -1, preset_ = -2, speed_ = -1, stop_ = -1, hover_ = -1, text_ = 0;
    int drag_ = -1, lastY_ = 0; double at_ = 0, idle_ = 0, scroll_ = 0, textAge_ = 0, cost_ = 0; uint32_t blocks_ = 0;
};

} // namespace lente
