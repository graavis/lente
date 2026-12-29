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
    // the update notice; a host that never looks for updates can leave these alone
    virtual std::string viewUpdate() { return {}; } // the newer version that is out, or nothing
    virtual void viewSkipUpdate() {}
    virtual void viewOpenDownload() {}
    virtual bool viewChecksOn() { return false; }
    virtual void viewSetChecks(bool) {}
    virtual const char* viewVersion() { return ""; }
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
    // The places that move all the time, in pixels: the tape, both hubs, the number and the level. Macs give each a small layer of its own.
    static const int kNumMoving = 5;
    IRect moving(int i) const { static const Rect at[kNumMoving] = {{203, 150, 456, 92}, {28, 112, 76, 76}, {756, 112, 76, 76}, {218, 254, 100, 19}, {580, 261, 64, 7}}; return front_.pixels(at[i]); }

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
        s.level *= s.tapeSpeed; // nothing reaches a tape that stands still
        level_ = s.level > level_ ? s.level : level_ + (s.level - level_) * float(std::min(1., dt * 6));
        rest_ = s.tapeSpeed > 0 ? 0 : rest_ + dt; const bool run = s.awake && rest_ < 1.1; // a stopped tape draws a little further, so that the fall can be seen
        if (menu_ && !all_) return dirty_; // the list lies over everything, so the picture waits until it closes
        if (all_) { front_.copyFrom(back_, {0, 0, front_.w, front_.h}); }
        if (run) {
            static const float turns[] = {.12f, .2f, .32f, .5f}; angle_ += float(dt * 2 * kPi) * turns[int(host_.viewGet(P_SPEED))] * s.tapeSpeed; if (angle_ > 1e4f) angle_ = 0;
            for (scroll_ += dt * 27; scroll_ >= 1; scroll_ -= 1) { // 27 new points a second, and the line glides between them
                std::copy(trace_ + 1, trace_ + kPoints, trace_); const float now = std::max(-90.f, std::min(90.f, s.cents * s.tapeSpeed + (s.tapeSpeed - 1) * 90)); trace_[kPoints - 1] = s.tapeSpeed < .999f ? trace_[kPoints - 2] + (now - trace_[kPoints - 2]) * .3f : now; cents_ += (trace_[kPoints - 1] - cents_) * .35f;
            }
        }
        const int lit = lights(level_), cents = int(std::lround(cents_)); textAge_ += dt;
        if ((cents != text_ && textAge_ > .1) || all_) { text_ = cents; textAge_ = 0; part({219, 255, 98, 17}, [&] { paintCents(); }); }
        if (run || all_) { paintTrace(); part({kLeftX - 37, kReelY - 37, 74, 74}, [&] { paintHub(kLeftX, angle_); }); part({kRightX - 37, kReelY - 37, 74, 74}, [&] { paintHub(kRightX, angle_); }); }
        if (lit != lit_ || all_) { lit_ = lit; part({581, 262, 62, 5}, [&] { paintLevel(); }); }
        const int sync = host_.viewGet(P_WOWSYNC) > .5f; if (sync != sync_) { sync_ = sync; shown_[kWowRateKnob] = -1e9f; }
        for (int k = 0; k < kNumKnobs; ++k) { const float v = host_.viewGet(kKnobs[k].id); if (v != shown_[k] || all_) { shown_[k] = v; const float x = kKnobs[k].x, y = kKnobs[k].y; part({x - 40, y - kDial, k == kWowRateKnob ? 101.f : 80.f, kDial + 62}, [&] { paintKnob(kKnobs[k], v); }); } }
        const int preset = host_.viewPreset(), speed = int(host_.viewGet(P_SPEED)), stop = host_.viewGet(P_STOP) > .5f;
        if (preset != preset_ || all_) { preset_ = preset; part({366, 24, 128, 28}, [&] { paintPreset(); }); }
        if (speed != speed_ || all_) { speed_ = speed; part({30, 440, 148, 28}, [&] { paintSpeed(); }); }
        const int length = int(host_.viewGet(P_STOPLEN)); if (stop != stop_ || length != length_ || all_) { stop_ = stop; length_ = length; part({345, 249, 170, 30}, [&] { paintStop(); }); }
        noticeAge_ += dt; if (noticeAge_ > .5 || all_) { noticeAge_ = 0; newer_ = host_.viewUpdate(); if (notice_ == Offer && newer_.empty()) notice_ = Quiet; if (notice_ == Quiet && !newer_.empty()) notice_ = Offer; }
        if (notice_ != painted_ || all_) { painted_ = notice_; part({260, 119, 340, 26}, [&] { paintNotice(); }); }
        if (menu_) { front_.noClip(); if (menu_ == Lengths) paintLengths(); else paintMenu(); }
        if (all_) dirty_.assign(1, {0, 0, front_.w, front_.h});
        all_ = false; front_.noClip(); return dirty_;
    }

    // ---- mouse, in pixels
    void down(int px, int py, bool twice, bool alternate) {
        const float x = float(px) / front_.scale, y = float(py) / front_.scale; lastY_ = py;
        if (menu_) { const int i = menuItem(x, y); const int was = menu_; menu_ = 0; all_ = true; if (i >= 0) { if (was == Lengths) once(P_STOPLEN, float(i)); else host_.viewLoadPreset(i); } return; }
        if (Rect{syncChip().x - 3, syncChip().y - 7, 38, 29}.has(x, y)) { once(P_WOWSYNC, host_.viewGet(P_WOWSYNC) > .5f ? 0.f : 1.f); return; }
        const int k = knobAt(x, y);
        if (k >= 0) {
            const int id = kKnobs[k].id;
            if (twice || alternate) { host_.viewBegin(id); host_.viewSet(id, kParams[id].def); host_.viewEnd(id); return; }
            drag_ = id; at_ = toNorm(id, host_.viewGet(id)); host_.viewBegin(id); return;
        }
        if (Rect{328, 20, 38, 36}.has(x, y)) step(-1);
        else if (Rect{494, 20, 38, 36}.has(x, y)) step(1);
        else if (Rect{366, 20, 128, 36}.has(x, y)) { menu_ = Presets; hover_ = -1; all_ = true; }
        else if (Rect{30, 433, 148, 42}.has(x, y)) once(P_SPEED, float(std::min(3, int((x - 30) / 37))));
        else if (Rect{450, 246, 68, 36}.has(x, y)) { menu_ = Lengths; hover_ = -1; all_ = true; }
        else if (notice_ != Quiet && y >= 118 && y < 146 && x >= action_.x && x < action_.x + action_.w + (notice_ == Offer ? 32 : 0)) pressNotice(x);
        else if (Rect{345, 74, 170, 44}.has(x, y)) notice_ = notice_ == Quiet ? (host_.viewChecksOn() ? About : Off) : notice_ == About || notice_ == Off ? Quiet : notice_; // the name shows the version and the switch for update checks
        else if (Rect{342, 246, 108, 36}.has(x, y)) once(P_STOP, host_.viewGet(P_STOP) > .5f ? 0.f : 1.f);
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
    struct Knob { int id; float x, y; bool main; };
    static const int kNumKnobs = 14, kWowRateKnob = 9, kSteps = 150, kPoints = kSteps + 4; // the trace is 150 steps of 3 points wide
    static constexpr float kLeftX = 66, kRightX = 794, kReelY = 150, kTapeY = 196, kTraceX = 206, kDial = 21; // the reels run off the window on both sides
    static constexpr Knob kKnobs[kNumKnobs] = {
        {P_DRIVE, 63, 363, true}, {P_BIAS, 145, 363, true}, {P_WOW, 254, 363, true}, {P_FLUTTER, 336, 363, true}, {P_DRIFT, 418, 363, true}, {P_WEAR, 525, 363, true}, {P_DROPOUTS, 607, 363, true}, {P_BREATH, 713, 363, true}, {P_MIX, 795, 363, true},
        {P_WOWRATE, 284, 454, false}, {P_SPREAD, 388, 454, false}, {P_HISS, 566, 454, false}, {P_TONE, 713, 454, false}, {P_OUTPUT, 795, 454, false}};
    static const int kBlack = 0x000000, kWhite = 0xffffff, kYellow = 0xffbe2e;

    static const Font& medium() { static const Font f(kFontMedium); return f; }
    static const Font& semi() { static const Font f(kFontSemiBold); return f; }
    static const Font& bold() { static const Font f(kFontBold); return f; }
    static const Font& heavy() { static const Font f(kFontExtraBold); return f; }
    static int lights(float level) { const float db = 20 * std::log10(std::max(level, 1e-5f)); return std::min(60, std::max(0, int((db + 42) / 42 * 60 + .5f))); }
    int knobAt(float x, float y) const { for (int k = 0; k < kNumKnobs; ++k) if (std::hypot(x - kKnobs[k].x, y - kKnobs[k].y) < kDial + 5) return k; return -1; }
    int menuItem(float x, float y) const { if (menu_ == Lengths) return x >= 412 && x < 514 && y >= 288 && y < 288 + 28 * 5 ? int((y - 288) / 28) : -1; return x >= 316 && x < 544 && y >= 63 && y < 63 + 26 * kNumPresets ? int((y - 63) / 26) : -1; }
    void step(int by) { const int p = host_.viewPreset(); host_.viewLoadPreset(p < 0 ? 0 : (p + by + kNumPresets) % kNumPresets); }
    void once(int id, float v) { host_.viewBegin(id); host_.viewSet(id, v); host_.viewEnd(id); }

    static Rect syncChip() { return {kKnobs[kWowRateKnob].x + 27, kKnobs[kWowRateKnob].y - 7.5f, 30, 15}; }
    void pressNotice(float x) {
        if (notice_ == Offer) { if (x < action_.x + action_.w) host_.viewOpenDownload(); else { host_.viewSkipUpdate(); notice_ = Skipped; } }
        else if (notice_ == Off) { host_.viewSetChecks(true); notice_ = About; }
        else { host_.viewSetChecks(false); notice_ = Off; }
    }

    template <class F> void part(const Rect& r, F paint) {
        const IRect p = front_.pixels(r); if (p.empty()) return;
        front_.clip = p; if (!all_) front_.copyFrom(back_, p); paint(); dirty_.push_back(p);
    }

    // ---- the parts that never change
    void paintBack() {
        Canvas& c = back_; c.noClip(); const float W = float(c.w) / c.scale, H = float(c.h) / c.scale; const auto all = [](float, float) { return -9.f; };
        c.draw({0, 0, W, H}, all, [](float, float) { return rgb(kBlack); }); c.draw({0, 0, W, 296}, [](float, float y) { return y - 296; }, [](float, float) { return rgb(kYellow); });
        for (float x : {kLeftX, kRightX}) {
            c.ring(x, kReelY, 126, 2, rgb(kBlack)); c.circle(x, kReelY, 100, rgb(kBlack)); for (int q = 50; q < 97; q += 7) c.ring(x, kReelY, float(q), 1, rgb(0x3d3d3d)); // the wound tape
            c.circle(x, kReelY, 42, rgb(kWhite)); c.circle(x, kReelY, 22, rgb(kBlack));
        }
        c.line(150, kTapeY, kTraceX, kTapeY, 4, rgb(kBlack)); c.line(kTraceX + 3 * kSteps, kTapeY, 710, kTapeY, 4, rgb(kBlack));
        const char* const name[] = {"L", "E", "N", "T", "E"}; const float gap = 36 * .24f; float x = 0; for (auto* l : name) x += c.textWidth(heavy(), 36, l) + gap;
        x = 430 - (x - gap) / 2; for (auto* l : name) { c.text(heavy(), 36, x, 108.6f, l, rgb(kBlack), Canvas::Left); x += c.textWidth(heavy(), 36, l) + gap; }
        for (float d : {-1.f, 1.f}) { const float a = 430 + d * 82; c.line(a - d * 3, 32, a + d * 3, 38, 2, rgb(kBlack)); c.line(a + d * 3, 38, a - d * 3, 44, 2, rgb(kBlack)); }
        c.text(bold(), 13, 540, 268.6f, "Level", rgb(kBlack), Canvas::Left); c.rounded({582, 263, 60, 3}, 0, rgb(kBlack, .22f));
        for (auto& k : kKnobs) { c.circle(k.x, k.y, kDial, rgb(k.main ? kWhite : 0x2e2e2e)); c.text(bold(), 13, k.x, k.y + 41.6f, kParams[k.id].name, rgb(kWhite)); }
        c.text(bold(), 13, 104, 495.6f, "Speed", rgb(kWhite)); c.text(medium(), 12, 104, 511.2f, "inches per second", rgb(0xb4b4b4));
        static const struct { const char* name; float x; } groups[] = {{"Tape", 104}, {"Wobble", 336}, {"Age", 566}, {"Master", 754}}; for (auto& g : groups) c.text(bold(), 12, g.x, 326.3f, g.name, rgb(kYellow));
        for (float x : {198.f, 474.f, 658.f}) c.rounded({x - 1, 317, 2, 196}, 1, rgb(kWhite)); // between the groups
    }

    // ---- the parts that move
    void paintHub(float x, float a) {
        Canvas& c = front_; // the disc under it is in paintBack
        for (int i = 0; i < 6; ++i) { // teeth
            const float t = a + float(i) * float(kPi) / 3, k = std::cos(t), s = std::sin(t); const RoundedShape tooth({14, -3, 9, 6}, 1.5f);
            c.draw({x + k * 18.5f - 7, kReelY + s * 18.5f - 7, 14, 14}, [=](float px, float py) { const float u = px - x, v = py - kReelY; return tooth(u * k + v * s, v * k - u * s); }, [](float, float) { return rgb(kWhite); });
        }
        for (int i = 0; i < 3; ++i) { const float t = a + .4f + float(i) * float(kPi) * 2 / 3; c.circle(x + std::cos(t) * 33, kReelY + std::sin(t) * 33, 2.6f, rgb(kBlack)); }
    }
    float traceAt(float x) const { // a smooth curve through the points, which settles on the tape at both ends
        const float u = std::max(0.f, std::min(float(kSteps), (x - kTraceX) / 3)), at = u + float(scroll_), edge = std::min(1.f, std::min(u, kSteps - u) / 15); const int i = std::min(kSteps, int(at)); const float t = at - float(i), *p = trace_ + i;
        const float v = ((1 - t) * (1 - t) * (1 - t) * p[0] + (3 * t * t * t - 6 * t * t + 4) * p[1] + (3 * t * (1 + t - t * t) + 1) * p[2] + t * t * t * p[3]) / 6 * .9f;
        return kTapeY - v / std::sqrt(1 + v * v / 1600) * edge * edge * (3 - 2 * edge); // bends over gently towards the edges of the window
    }
    void paintTrace() {
        IRect r = front_.pixels({205, 151, 452, 90}); column_.resize(size_t(r.x1 - r.x0) + 2); float lo = kTapeY, hi = kTapeY;
        for (size_t i = 0; i < column_.size(); ++i) { const float y = traceAt((float(r.x0) + float(i) - .5f) / front_.scale); column_[i] = y; }
        for (size_t i = 1; i + 1 < column_.size(); ++i) { // a steep piece of the line covers more height than its width, by the same sum as in Canvas::ribbon
            const float slope = (column_[i + 1] - column_[i - 1]) * front_.scale / 2, tall = (2 + 1 / front_.scale) * std::sqrt(1 + slope * slope) + 2 / front_.scale; lo = std::min(lo, column_[i] - tall); hi = std::max(hi, column_[i] + tall);
        }
        lo = std::max(151.f, lo); hi = std::min(241.f, hi); const Rect all{205, std::min(lo, traceTop_), 452, std::max(hi, traceEnd_) - std::min(lo, traceTop_)}; traceTop_ = lo; traceEnd_ = hi; // where the line is, and where it was
        part(all, [&] { front_.ribbon(r, column_.data(), 4, rgb(kBlack), 0, rgb(kBlack, 0)); });
    }
    void paintCents() { front_.text(bold(), 13, 220, 268.6f, (text_ > 0 ? "+" : text_ < 0 ? "\u2212" : "") + std::to_string(std::abs(text_)) + " cents", rgb(kBlack), Canvas::Left); }
    void paintLevel() { if (lit_ > 0) front_.rounded({582, 263, float(lit_), 3}, 0, rgb(kBlack)); }
    void paintKnob(const Knob& k, float v) {
        const bool notes = k.id == P_WOWRATE && sync_ > 0; // the knob then stands on one of six note lengths
        Canvas& c = front_; const float a = float(kPi) * (.75f + 1.5f * (notes ? float(wowNote(v)) / (kNumWowNotes - 1) : float(toNorm(k.id, v)))), cs = std::cos(a), sn = std::sin(a);
        c.line(k.x + cs * 10.3f, k.y + sn * 10.3f, k.x + cs * 18.5f, k.y + sn * 18.5f, 3, rgb(k.main ? kBlack : kYellow));
        char t[32]; if (notes) snprintf(t, sizeof t, "%s", kWowNotes[wowNote(v)]); else formatParam(k.id, v, t, sizeof t);
        if (k.id == P_WOWRATE) { const Rect r = syncChip(); if (notes) c.rounded(r, 7.5f, rgb(kYellow)); else c.border({r.x + .5f, r.y + .5f, r.w - 1, r.h - 1}, 7, 1, rgb(0x7a7a7a)); c.text(bold(), 8, r.x + 15, r.y + 10.4f, "Sync", rgb(notes ? kBlack : 0xb4b4b4)); }
        c.text(medium(), 12, k.x, k.y + 57.2f, t, rgb(0xb4b4b4));
    }
    void paintPreset() { front_.text(semi(), 14, 430, 43, preset_ >= 0 && preset_ < kNumPresets ? kPresets[preset_].name : "Custom", rgb(kBlack)); }
    void paintSpeed() { for (int i = 0; i < 4; ++i) front_.text(bold(), 13, 48.5f + float(i) * 37, 458.6f, kSpeedNames[i], rgb(i == speed_ ? kYellow : 0x9a9a9a)); }
    void paintStop() {
        Canvas& c = front_; c.rounded({346, 250, 168, 28}, 14, rgb(kBlack)); const char* what = stop_ ? "Start tape" : "Tape stop"; const float icon = stop_ ? 8.f : 18.f, w = c.textWidth(bold(), 12, what), x = 399 - (icon + 7 + w) / 2;
        if (stop_) for (int i = 0; i < 16; ++i) { const float h = 5 - float(i) * .3125f; c.line(x + float(i) * .5f, 264 - h, x + float(i) * .5f, 264 + h, .6f, rgb(kYellow)); }
        else { float y[48]; for (int i = 0; i < 48; ++i) { const float t = std::max(0.f, std::min(1.f, (float(i) / 47 - .2f) / .65f)); y[i] = 260 + 8 * t * t * (3 - 2 * t); } c.curve(x + 1, 16 / 47.f, y, 48, 2.2f, rgb(kYellow)); } // a line that falls, as the pitch does
        c.text(bold(), 12, x + icon + 7, 268.3f, what, rgb(kYellow), Canvas::Left);
        c.rounded({450, 256, 1, 16}, 0, rgb(0x5c4a1c)); const char* len = kStopLengths[length_]; const float lw = c.textWidth(bold(), 12, len), lx = 481.5f - (lw + 13) / 2; c.text(bold(), 12, lx, 268.3f, len, rgb(kWhite), Canvas::Left); chevron(lx + lw + 9, 264);
    }
    void chevron(float x, float y) { front_.line(x - 3, y - 1.4f, x, y + 1.6f, 1.6f, rgb(kWhite)); front_.line(x, y + 1.6f, x + 3, y - 1.4f, 1.6f, rgb(kWhite)); }
    void paintNotice() { // under the name: what it is about, then what can be pressed
        if (notice_ == Quiet) return;
        Canvas& c = front_; const bool offer = notice_ == Offer; const char* act = offer ? "Download" : notice_ == Off ? "Turn on" : "Turn off update checks";
        const std::string about = offer ? "Lente " + newer_ + " is out" : notice_ == Skipped ? "Version skipped" : notice_ == Off ? "Update checks are off" : std::string("Version ") + host_.viewVersion();
        const float a = c.textWidth(semi(), 12, about.c_str()), w = c.textWidth(bold(), 12, act), x = 430 - (a + 10 + w + (offer ? 36 : 0)) / 2, b = x + a + 10;
        c.text(semi(), 12, x, 135.4f, about.c_str(), rgb(kBlack), Canvas::Left); c.text(bold(), 12, b, 135.4f, act, rgb(kBlack), Canvas::Left); c.rounded({b, 138.5f, w, 1}, 0, rgb(kBlack)); action_ = {b - 6, 118, w + 12, 28};
        if (offer) { const float q = b + w + 23; c.line(q - 4, 127, q + 4, 135, 1.8f, rgb(kBlack)); c.line(q - 4, 135, q + 4, 127, 1.8f, rgb(kBlack)); }
    }
    void paintLengths() {
        Canvas& c = front_; const Rect r{412, 283, 102, 150}; c.rounded({r.x + 2, r.y + 5, r.w - 4, r.h - 3}, 10, rgb(kBlack, .4f), 12); c.rounded(r, 10, rgb(kWhite));
        for (int i = 0; i < 5; ++i) {
            const float y = 288 + 28.f * float(i); if (i == hover_) c.rounded({r.x + 5, y, r.w - 10, 28}, 5, rgb(kYellow)); c.text(i == length_ ? bold() : medium(), 12, 426, y + 18.3f, kStopLengths[i], rgb(kBlack), Canvas::Left);
            if (i == length_) { c.line(489, y + 14, 492, y + 17, 2, rgb(kBlack)); c.line(492, y + 17, 498, y + 10.5f, 2, rgb(kBlack)); }
        }
    }
    void paintMenu() {
        Canvas& c = front_; const Rect r{312, 58, 236, 26.f * kNumPresets + 10}; c.rounded({r.x + 2, r.y + 6, r.w - 4, r.h - 4}, 8, rgb(kBlack, .4f), 16); c.rounded(r, 8, rgb(kWhite));
        for (int i = 0; i < kNumPresets; ++i) { const float y = 63 + 26.f * float(i); if (i == hover_ || i == preset_) c.rounded({r.x + 5, y, r.w - 10, 26}, 5, rgb(i == hover_ ? kYellow : 0xe8e8e8)); c.text(semi(), 13, 430, y + 17.6f, kPresets[i].name, rgb(kBlack)); }
    }

    ViewHost& host_; const int fastest_; int slow_; Canvas back_, front_; std::vector<IRect> dirty_; std::vector<float> column_; bool all_ = true;
    enum Menu { Presets = 1, Lengths = 2 }; int menu_ = 0, sync_ = -1, length_ = -1;
    enum Notice { Quiet, Offer, Skipped, Off, About }; Notice notice_ = Quiet, painted_ = Quiet; std::string newer_; Rect action_{0, 0, 0, 0}; double noticeAge_ = 9; // the line under the name
    float shown_[kNumKnobs], trace_[kPoints], traceTop_ = kTapeY, traceEnd_ = kTapeY, cents_ = 0, level_ = 0, angle_ = .3f; int lit_ = -1, preset_ = -2, speed_ = -1, stop_ = -1, hover_ = -1, text_ = 0;
    int drag_ = -1, lastY_ = 0; double at_ = 0, idle_ = 0, rest_ = 9, scroll_ = 0, textAge_ = 0, cost_ = 0; uint32_t blocks_ = 0;
};

} // namespace lente
