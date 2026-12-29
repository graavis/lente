// Lente: the sound. Tape saturation, frequency response, pitch wobble, dropouts, hiss and tape stop.
//
//   in -> drive and shelf -> [oversampled tanh] -> undo shelf -> level -> head bump and treble loss -> wear
//      -> moving tape delay (wow, flutter, drift, stop) -> dropouts -> + breath -> + hiss -> tone -> mix with delayed dry -> out
//
// The numbers in the tables were fitted to measurements of Lente 1.1.
#pragma once
#include "LenteParams.h"
#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

namespace lente {

static const double kPi = 3.14159265358979323846;

struct Snapshot { float cents, level, tapeSpeed; bool awake; uint32_t blocks; }; // what the window shows; blocks counts the calls to process

// ------------------------------------------------------------ building blocks
struct Rng { // xorshift, one per use so that nothing depends on call order elsewhere
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return float(next() >> 8) * (1.f / 16777216.f); }  // 0..1
    float bi() { return uni() * 2 - 1; }                             // -1..1
};

struct Biquad { // transposed direct form II, one set of coefficients for two channels
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] = {}, z2[2] = {};
    void clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
    inline float run(int c, float in) {
        const double x = in, y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return float(y);
    }
    // (n2 s^2 + n1 s + n0) / (s^2 + d1 s + 1), with s measured in units of f
    void analog(double f, double sr, double n2, double n1, double n0, double d1) {
        const double k = std::tan(kPi * std::min(f, .485 * sr) / sr), kk = k * k, a = 1 + d1 * k + kk;
        b0 = (n2 + n1 * k + n0 * kk) / a; b1 = 2 * (n0 * kk - n2) / a; b2 = (n2 - n1 * k + n0 * kk) / a; a1 = 2 * (kk - 1) / a; a2 = (1 - d1 * k + kk) / a;
    }
    void lowpass(double f, double sr, double q) { analog(f, sr, 0, 0, 1, 1 / q); }
    void highpass(double f, double sr, double q) { analog(f, sr, 1, 0, 0, 1 / q); }
    void peak(double f, double sr, double db, double q) { const double a = std::pow(10., db / 40); analog(f, sr, 1, a / q, 1, 1 / (a * q)); }
    void first(double f, double sr, double n1, double n0) { // (n1 s + n0) / (s + 1)
        const double k = std::tan(kPi * std::min(f, .485 * sr) / sr), a = 1 + k;
        b0 = (n1 + n0 * k) / a; b1 = (n0 * k - n1) / a; b2 = 0; a1 = (k - 1) / a; a2 = 0;
    }
};

// Doubles or halves the sample rate with a linear-phase half-band filter: every second tap is zero.
class HalfBand {
public:
    void design(int quarter, double beta) { // 4 * quarter - 1 taps
        q_ = quarter; taps_.assign(size_t(2 * q_), 0);
        auto bessel = [](double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= x / (2 * k) * x / (2 * k); s += t; } return s; };
        double sum = 0;
        for (int i = 0; i < 2 * q_; ++i) {
            const int n = 2 * i - (2 * q_ - 1); const double r = double(n) / (2 * q_);
            const double v = std::sin(kPi * n / 2) / (kPi * n) * bessel(beta * std::sqrt(1 - r * r)) / bessel(beta);
            taps_[size_t(i)] = float(v); sum += v;
        }
        for (float& t : taps_) t = float(t * .5 / sum);
        clear();
    }
    void clear() { for (auto& h : up_) h.assign(size_t(2 * q_ + kMax), 0); for (auto& h : odd_) h.assign(size_t(2 * q_ + kMax), 0); for (auto& h : even_) h.assign(size_t(q_ + kMax), 0); }
    double latency() const { return 2 * q_ - 1; } // up and down together, in samples of the lower rate
    void up(int c, const float* in, float* out, int n) {
        float* h = up_[c].data(); const int L = 2 * q_; std::memcpy(h + L, in, size_t(n) * 4);
        for (int i = 0; i < n; ++i) { const float* p = h + i + 1; float s = 0; for (int k = 0; k < L; ++k) s += p[k] * taps_[size_t(k)]; out[2 * i] = 2 * s; out[2 * i + 1] = p[q_]; }
        std::memmove(h, h + n, size_t(L) * 4);
    }
    void down(int c, const float* in, float* out, int n) { // n output samples
        float *e = odd_[c].data(), *m = even_[c].data(); const int L = 2 * q_;
        for (int i = 0; i < n; ++i) { e[L + i] = in[2 * i]; m[q_ + i] = in[2 * i + 1]; }
        for (int i = 0; i < n; ++i) { const float* p = e + i + 1; float s = 0; for (int k = 0; k < L; ++k) s += p[k] * taps_[size_t(k)]; out[i] = s + .5f * m[i]; }
        std::memmove(e, e + n, size_t(L) * 4); std::memmove(m, m + n, size_t(q_) * 4);
    }
    static const int kMax = 128;
private:
    int q_ = 1; std::vector<float> taps_, up_[2], odd_[2], even_[2];
};

inline float softClip(float x) { // tanh, as a fraction that is exact enough to hear no difference
    x = std::min(4.97f, std::max(-4.97f, x)); const float s = x * x;
    return x * (135135 + s * (17325 + s * (378 + s))) / (135135 + s * (62370 + s * (3150 + s * 28)));
}
inline double lerpTable(const double* t, int n, double at) { at = std::min(n - 1., std::max(0., at)); const int i = std::min(n - 2, int(at)); return t[i] + (at - i) * (t[i + 1] - t[i]); }

// ------------------------------------------------------------ the engine
class Engine {
public:
    Engine() { for (int i = 0; i < kNumParams; ++i) p_[i] = kParams[i].def; }

    void set(int id, float v) { if (id >= 0 && id < kNumParams) p_[id].store(clampParam(id, v), std::memory_order_relaxed); }
    float get(int id) const { return p_[id].load(std::memory_order_relaxed); }
    // The song's tempo, before every process call. beat: where the song is, in quarter notes, or below -1e8 when it stands still. bar: quarter notes in a bar.
    void setTempo(double bpm, double beat, double bar) { if (bpm >= 5 && bpm <= 999) bpm_ = bpm; beat_ = std::isfinite(beat) ? beat : -1e9; if (bar >= .5 && bar <= 32) bar_ = bar; }
    void setBypass(bool b) { bypass_ = b; }
    bool bypass() const { return bypass_; }
    static int latencyFor(double sr) { return int(.0177 * sr); }
    int latency() const { return latency_; }
    static double tailSeconds() { return 2; }
    void snapshot(Snapshot& s) const { s.cents = uiCents_; s.level = uiLevel_; s.tapeSpeed = uiSpeed_; s.awake = uiAwake_; s.blocks = uiBlocks_; }

    // Allocates. Everything after this is safe on an audio thread.
    void prepare(double sr) {
        sr_ = sr; latency_ = latencyFor(sr);
        stages_ = sr < 80000 ? 3 : sr < 160000 ? 2 : 1;
        static const int quarter[] = {16, 5, 4}; static const double beta[] = {7.8, 7.5, 7.5};
        double lat = 0, rate = 1;
        for (int s = 0; s < stages_; ++s) { const int k = s + 3 - stages_; os_[s].design(quarter[k], beta[k]); lat += os_[s].latency() / rate; rate *= 2; }
        base_ = latency_ - lat;
        size_t size = 1; while (size < size_t(sr * (kLongestStop / 2 + .3)) + 4096) size *= 2;
        size_t dry = 1; while (dry < size_t(latency_) + 4 * kBlock) dry *= 2;
        for (int c = 0; c < 2; ++c) { tape_[c].assign(size, 0); dry_[c].assign(dry, 0); }
        mask_ = size - 1; dryMask_ = dry - 1;
        if (sinc_.empty()) makeSinc();
        reset();
    }

    void reset() {
        for (int c = 0; c < 2; ++c) { std::fill(tape_[c].begin(), tape_[c].end(), 0.f); std::fill(dry_[c].begin(), dry_[c].end(), 0.f); }
        clearFilters();
        write_ = 0; first_ = true; quiet_ = 0; awake_ = true; speed_ = 1; lag_ = 0; fade_ = 0; oldLag_ = 0; hissEnv_ = 0; hissHold_ = 0;
        dropLeft_ = 0; dropW_ = 0; phase_ = 0; for (double& f : flut_) f = 0; for (auto& d : drift_) for (double& v : d) v = 0;
        wander_[0] = wander_[1] = 0; for (auto& d : drunk_) for (double& v : d) v = 0; delay_[0] = delay_[1] = base_; bypassMix_ = bypass_ ? 1.f : 0.f;
    }

    // In place is fine. Any number of samples.
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) {
        ++uiBlocks_;
        while (n > 0) {
            const int m = std::min(n, kBlock); block(inL, inR, outL, outR, m); if (beat_ > -1e8) beat_ += m / sr_ * bpm_ / 60;
            inL += m; inR += m; outL += m; outR += m; n -= m;
        }
    }

private:
    static const int kBlock = 16;

    void clearFilters() {
        for (auto* f : {&shelf_, &unshelf_, &tilt_, &hp_, &bump_, &lp_, &air_, &wearHp_, &wearLp_, &breathHp_, &breathLp_, &airHp_, &airLp_, &tone_}) f->clear();
        for (auto& o : os_) o.clear();
        for (int c = 0; c < 2; ++c) hissLp_[c] = hissHp_[c] = dropLp_[c] = breathEnv_[c] = 0;
    }
    void makeSinc() { // 16 points, 512 positions between two samples
        sinc_.resize((kPhases + 1) * kTaps);
        for (int f = 0; f <= kPhases; ++f) {
            double sum = 0, v[kTaps];
            for (int k = 0; k < kTaps; ++k) {
                const double x = k - (kTaps / 2 - 1) - double(f) / kPhases, r = x / (kTaps / 2);
                const double w = std::fabs(r) >= 1 ? 0 : .42 + .5 * std::cos(kPi * r) + .08 * std::cos(2 * kPi * r);
                v[k] = (std::fabs(x) < 1e-9 ? 1 : std::sin(kPi * x) / (kPi * x)) * w; sum += v[k];
            }
            for (int k = 0; k < kTaps; ++k) sinc_[size_t(f * kTaps + k)] = float(v[k] / sum);
        }
    }
    inline float read(int c, size_t now, double delay) const {
        const double at = delay * kPhases; const int64_t i = int64_t(at); const float f = float(at - double(i));
        const size_t whole = size_t(i / kPhases); const float* a = &sinc_[size_t(i % kPhases) * kTaps]; const float* b = a + kTaps;
        const float* t = tape_[c].data(); float s = 0; const size_t start = now - whole + kTaps / 2 - 1;
        for (int k = 0; k < kTaps; ++k) s += t[(start - size_t(k)) & mask_] * (a[k] + f * (b[k] - a[k]));
        return s;
    }

    // Moves a smoothed value towards its target. `ms` is the time constant.
    double glide(double& v, double target, double ms, int n) { if (first_) v = target; else v += (target - v) * (1 - std::exp(-n / (sr_ * ms * .001))); return v; }

    void updateTone(int n) {
        const double drive = glide(sDrive_, get(P_DRIVE), 20, n), bias = glide(sBias_, get(P_BIAS) * .01, 20, n), wear = glide(sWear_, get(P_WEAR) * .01, 30, n), speed = glide(sSpeed_, get(P_SPEED), 40, n);
        if (!first_ && drive == tDrive_ && bias == tBias_ && wear == tWear_ && speed == tSpeed_) return;
        const bool snap = std::fabs(drive - get(P_DRIVE)) < 1e-4 && std::fabs(bias - get(P_BIAS) * .01) < 1e-5 && std::fabs(wear - get(P_WEAR) * .01) < 1e-5 && std::fabs(speed - get(P_SPEED)) < 1e-4;
        if (snap) { sDrive_ = get(P_DRIVE); sBias_ = get(P_BIAS) * .01; sWear_ = get(P_WEAR) * .01; sSpeed_ = get(P_SPEED); }
        tDrive_ = sDrive_; tBias_ = sBias_; tWear_ = sWear_; tSpeed_ = sSpeed_;

        // Level: what the old Lente does to a quiet 1 kHz tone, every 3 dB of drive, and what full bias changes.
        static const double net[] = {0, -.49, -.70, .44, 2.15, 4.51, 7.32, 10.38, 13.60}, biased[] = {-.11, -.17, -.25, -.36, -.47, -.62, -.79, -.97, -1.18};
        const double push = tDrive_ * 1.042; gain_ = float(std::pow(10., push / 20)); offset_ = float(tBias_ * (.228 + .0193 * tDrive_));
        const double tb = std::tanh(double(offset_));
        makeup_ = float(std::pow(10., (lerpTable(net, 9, tDrive_ / 3) + .22 - push + tBias_ * tBias_ * lerpTable(biased, 9, tDrive_ / 3)) / 20) / (1 - tb * tb));
        rest_ = softClip(offset_);
        const double fz = kShelfZero, fp = kShelfPole;
        shelf_.first(fp, sr_, fp / fz, 1); unshelf_.first(fz, sr_, fz / fp, 1);
        const double t = tDrive_ / 24; tilt_.first(700, sr_, std::pow(10., -.75 * t / 20), std::pow(10., .85 * t / 20));

        // Tape speed: low cut, head bump, treble loss
        static const double cut[] = {18.6, 17.6, 15.7, 14.5}, bumpF[] = {40, 51.7, 71.8, 105}, bumpG[] = {3.82, 3.475, 3.37, 3.19}, bumpQ[] = {.678, .633, .664, .632}, topQ[] = {.658, .633, .603, .707};
        static const double air[] = {23155, 23155, 23155, 20297};
        // Treble limit in Hz, by speed and by wear at 0, 12.5, 25, 50, 75 and 100 %
        static const double top[4][6] = {{7686, 5700, 4250, 2520, 1480, 880}, {12681, 9270, 6880, 4000, 2330, 1400}, {17394, 13120, 9780, 5600, 3150, 1920}, {22328, 17000, 12900, 6500, 3650, 2130}};
        static const double second[] = {60000, 50000, 40000, 26000, 19000, 14000}, low[] = {4, 10.9, 15.4, 29, 67.5, 200};
        const double w = tWear_ < .25 ? tWear_ * 8 : 1 + tWear_ * 4;
        auto geo = [&](const double* tab) { const int i = std::min(4, int(w)); return tab[i] * std::pow(tab[i + 1] / tab[i], w - i); };
        const int s0 = std::min(2, int(tSpeed_)); const double f = tSpeed_ - s0;
        hp_.first(lerpTable(cut, 4, tSpeed_), sr_, 1, 0);
        bump_.peak(lerpTable(bumpF, 4, tSpeed_), sr_, lerpTable(bumpG, 4, tSpeed_), lerpTable(bumpQ, 4, tSpeed_));
        lp_.lowpass(geo(top[s0]) * std::pow(geo(top[s0 + 1]) / geo(top[s0]), f), sr_, lerpTable(topQ, 4, tSpeed_));
        air_.first(lerpTable(air, 4, tSpeed_), sr_, 0, 1);
        wearHp_.highpass(geo(low), sr_, .7); wearLp_.lowpass(geo(second), sr_, .5);
        { // how much of the 3.5 kHz region the settings above take away, for Breath to give back
            auto left = [](double f, double q) { const double w = 3500 / f, r = 1 - w * w; return 1 / std::sqrt(r * r + w * w / (q * q)); };
            const double lost = left(geo(top[s0]) * std::pow(geo(top[s0 + 1]) / geo(top[s0]), f), lerpTable(topQ, 4, tSpeed_)) * left(geo(second), .5); lostTreble_ = float(std::min(6., 1 / std::max(.01, lost)));
        }
        wearGain_ = float(std::pow(10., -.8 * tWear_ * tWear_ / 20));
    }

    // Where the tape is, in samples of extra delay, for both channels.
    void updateMotion(int n, double* target) {
        const double dt = n / sr_, wow = glide(sWow_, std::pow(get(P_WOW) * .01, 1.5), 60, n), flutter = glide(sFlutter_, std::pow(get(P_FLUTTER) * .01, 1.5), 60, n);
        const double drift = glide(sDrift_, std::pow(get(P_DRIFT) * .01, 1.5), 60, n), spread = glide(sSpread_, get(P_SPREAD) * .01, 60, n) * kPi / 2;
        const bool sync = get(P_WOWSYNC) > .5f; const double beats = wowBeats(wowNote(get(P_WOWRATE)), bar_);
        const double rate = glide(sRate_, sync ? bpm_ / 60 / beats : get(P_WOWRATE), 60, n), kc = 1 / 1731.234 / (2 * kPi), speed = tSpeed_;
        // slow wandering of the wow's own rate and depth, so that it never repeats exactly
        const double wa = 1 - std::exp(-2 * kPi * .5 * dt), wn = 2 * std::sqrt(8. / wa);
        for (int k = 0; k < 2; ++k) { double x = wowRng_.bi() * wn / 1.155; for (double& v : drunk_[k]) { v += (x - v) * wa; x = v; } wander_[k] = x; }
        const double r = rate * (1 + .07 * std::max(-2., std::min(2., wander_[0]))), depth = 1 + .05 * std::max(-2., std::min(2., wander_[1]));
        phase_ += 2 * kPi * (sync ? rate : r) * dt; if (phase_ > 2 * kPi) phase_ -= 2 * kPi;
        if (sync && beat_ > -1e8) { // the same place in the bar every time the song is played; what is heard now went in `latency_` samples ago
            const double at = (beat_ - latency_ / sr_ * bpm_ / 60) / beats, off = std::remainder(2 * kPi * (at - std::floor(at)) - phase_, 2 * kPi);
            phase_ += first_ ? off : off * (1 - std::exp(-dt / .15)); if (phase_ < 0) phase_ += 2 * kPi; if (phase_ > 2 * kPi) phase_ -= 2 * kPi;
        }
        static const double wowCents[] = {65.9, 58.4, 53, 37.5}, flutterF[] = {.65, .85, 1, 1.41}, flutterA[] = {.815, .91, 1, .97};
        // Cents turn into delay through the rate; slow wow would need more tape than there is, so it is capped at 7 ms.
        const double wowAmp = std::min(lerpTable(wowCents, 4, speed) * kc / rate * wow, .00706) * depth;
        static const double fHz[] = {9.67, 6.30, 24.02}, fCents[] = {9.9, 9.1, 7.3}; const double fm = lerpTable(flutterF, 4, speed), fa = lerpTable(flutterA, 4, speed);
        const double da = 1 - std::exp(-2 * kPi * kDriftHz * dt), dn = std::sqrt(12. / da);
        for (int c = 0; c < 2; ++c) { double x = driftRng_.bi() * .5 * dn; for (double& v : drift_[c]) { v += (x - v) * da; x = v; } }
        for (int k = 0; k < 3; ++k) { flut_[k] += 2 * kPi * fHz[k] * fm * dt * (1 + .01 * wander_[k & 1]); if (flut_[k] > 2 * kPi) flut_[k] -= 2 * kPi; }
        for (int c = 0; c < 2; ++c) {
            const double o = c ? spread : 0, a = phase_ + o; double d = wowAmp * (std::sin(a) + .084 * std::sin(2 * a + .8));
            for (int k = 0; k < 3; ++k) d += fCents[k] * fa * kc / (fHz[k] * fm) * flutter * std::sin(flut_[k] + o);
            const double x = c ? std::cos(spread) * drift_[0][3] + std::sin(spread) * drift_[1][3] : drift_[0][3];
            d += .0001 * kDriftDepth * drift * std::max(-3.5, std::min(3.5, x));
            const double room = (base_ - 12) / sr_; d = room * std::tanh(d / room); // never past the write head
            target[c] = base_ + d * sr_;
        }
    }

    void block(const float* inL, const float* inR, float* outL, float* outR, int n) {
        const float* in[2] = {inL, inR}; float* out[2] = {outL, outR};
        // ---- keep the input, and sleep when nothing has come in for a while
        float peak = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { float x = in[c][i]; if (!(std::fabs(x) < 64.f)) x = 0; wet_[c][i] = x; peak = std::max(peak, std::fabs(x)); }
        if (peak < 1e-6f) quiet_ += n; else quiet_ = 0;
        if (quiet_ > sr_ * 9) {
            if (awake_) { awake_ = false; clearFilters(); for (int c = 0; c < 2; ++c) { std::fill(tape_[c].begin(), tape_[c].end(), 0.f); std::fill(dry_[c].begin(), dry_[c].end(), 0.f); } hissEnv_ = 0; first_ = true; }
            for (int c = 0; c < 2; ++c) std::memset(out[c], 0, size_t(n) * 4);
            const bool stop = get(P_STOP) > .5f; speed_ = stop ? 0 : 1; lag_ = 0; fade_ = 0; bypassMix_ = bypass_ ? 1.f : 0.f;
            uiCents_ = 0; uiLevel_ = 0; uiSpeed_ = float(speed_); uiAwake_ = false; return;
        }
        awake_ = true; uiAwake_ = true;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) dry_[c][(write_ + size_t(i)) & dryMask_] = wet_[c][i];

        // ---- saturation
        const float g0 = gain_, o0 = offset_, m0 = makeup_, r0 = rest_, w0 = wearGain_; updateTone(n);
        const bool snap = first_; const float gs = snap ? gain_ : g0, os = snap ? offset_ : o0, ms = snap ? makeup_ : m0, rs = snap ? rest_ : r0, ws = snap ? wearGain_ : w0;
        const int up = 1 << stages_, big = n * up; const float step = 1.f / float(big); float level = 0;
        for (int c = 0; c < 2; ++c) {
            float* x = wet_[c]; for (int i = 0; i < n; ++i) x[i] = shelf_.run(c, x[i]);
            float *a = work_[0], *b = work_[1]; std::memcpy(a, x, size_t(n) * 4);
            for (int s = 0, k = n; s < stages_; ++s, k *= 2) { os_[s].up(c, a, b, k); std::swap(a, b); }
            for (int i = 0; i < big; ++i) { const float t = float(i) * step; a[i] = softClip(a[i] * (gs + t * (gain_ - gs)) + os + t * (offset_ - os)) - (rs + t * (rest_ - rs)); }
            for (int i = 0; i < big; i += up) level = std::max(level, std::fabs(a[i]));
            for (int s = stages_ - 1, k = big / 2; s >= 0; --s, k /= 2) { os_[s].down(c, a, b, k); std::swap(a, b); }
            for (int i = 0; i < n; ++i) {
                const float t = float(i) / float(n); float y = a[i] * (ms + t * (makeup_ - ms));
                y = tilt_.run(c, unshelf_.run(c, y)); y = lp_.run(c, bump_.run(c, hp_.run(c, y))); y = air_.run(c, y);
                y = wearLp_.run(c, wearHp_.run(c, y)) * (ws + t * (wearGain_ - ws));
                tape_[c][(write_ + size_t(i)) & mask_] = y;
            }
        }

        // ---- the moving tape
        double target[2]; updateMotion(n, target); if (first_) { delay_[0] = target[0]; delay_[1] = target[1]; }
        const bool stop = get(P_STOP) > .5f; const double was = speed_; const int length = int(get(P_STOPLEN)); const double down = 1 / ((length ? std::min(kLongestStop, stopBeats(length, bar_) * 60 / bpm_) : 1.08) * sr_), upStep = 1 / (.5 * sr_);
        double lag = lag_, sp = speed_, fade = fade_;
        const double inc[2] = {(target[0] - delay_[0]) / n, (target[1] - delay_[1]) / n};
        for (int i = 0; i < n; ++i) {
            if (stop) sp = std::max(0., sp - down);
            else if (sp < 1) { if (sp == 0) lag = 0; sp += upStep; if (sp >= 1) { sp = 1; oldLag_ = lag; lag = 0; fade = 1; } } // up to speed: glide back to the present
            if (sp < 1) lag = std::min(lag + 1 - sp, sr_ * (kLongestStop / 2 + .1));
            const float edge = float(std::min(1., sp / .12)), loud = edge * edge * (3 - 2 * edge); const size_t now = write_ + size_t(i);
            for (int c = 0; c < 2; ++c) {
                const double d = delay_[c] + inc[c] * (i + 1); float y = loud > 0 ? read(c, now, d + lag) * loud : 0;
                if (fade > 0) { const float k = float(fade * fade * (3 - 2 * fade)); y = y * (1 - k) + k * read(c, now, d + oldLag_); }
                wet_[c][i] = y;
            }
            if (fade > 0) fade = std::max(0., fade - 1 / (.05 * sr_));
        }
        lag_ = lag; speed_ = sp; fade_ = fade; delay_[0] = target[0]; delay_[1] = target[1];

        // ---- dropouts: short dips that take the treble first
        const double drop = get(P_DROPOUTS) * .01;
        if (dropLeft_ <= 0 && drop > 0 && dropRng_.uni() < 3.8 * drop * n / sr_) {
            dropLength_ = dropLeft_ = (.05 + .13 * dropRng_.uni()) * sr_; dropDepth_ = float((.45 + .54 * std::sqrt(dropRng_.uni())) * (.5 + .5 * drop));
        }
        float w1 = 0; if (dropLeft_ > 0) { dropLeft_ -= n; const double s = std::sin(kPi * std::max(0., dropLeft_) / dropLength_); w1 = float(s * s) * dropDepth_; }
        if (w1 > 0 || dropW_ > 0) {
            const float a = float(1 - std::exp(-2 * kPi * 3500 / sr_));
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { const float w = dropW_ + (w1 - dropW_) * float(i + 1) / float(n); dropLp_[c] += (wet_[c][i] - dropLp_[c]) * a; wet_[c][i] = (wet_[c][i] + (dropLp_[c] - wet_[c][i]) * w) * (1 - w); }
        } else { const float a = float(1 - std::exp(-2 * kPi * 3500 / sr_)); for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) dropLp_[c] += (wet_[c][i] - dropLp_[c]) * a; }
        dropW_ = w1;

        // ---- breath: new, soft treble made from the upper mids of the tape, so it wobbles and drops out with it
        // The mids are brought to an even level, bent so that they give their 2nd and 3rd harmonic and nothing above that, and put back at their own level.
        const float br0 = float(sBreath_); if (glide(sBreath_, get(P_BREATH) * .01, 30, n) < 1e-4 && get(P_BREATH) <= 0) sBreath_ = 0;
        if (sBreath_ > 0 || br0 > 0) {
            if (!breathOn_) { breathOn_ = true; breathHp_.highpass(2600, sr_, .7); breathLp_.lowpass(std::min(7000., sr_ * .15), sr_, .7); airHp_.highpass(7500, sr_, .8); airLp_.lowpass(15000, sr_, .6); }
            const float fall = float(std::exp(-n / (.05 * sr_)));
            for (int c = 0; c < 2; ++c) {
                float b[kBlock], top = 1e-7f; for (int i = 0; i < n; ++i) { b[i] = breathLp_.run(c, breathHp_.run(c, wet_[c][i])); top = std::max(top, std::fabs(b[i])); }
                const float e0 = std::max(breathEnv_[c], 1e-7f), e1 = std::max(top, e0 * fall); breathEnv_[c] = e1;
                for (int i = 0; i < n; ++i) {
                    const float t = float(i + 1) / float(n), e = e0 + t * (e1 - e0), u = std::max(-1.f, std::min(1.f, b[i] / e)), bent = .55f * (2 * u * u - 1) + .45f * (3 - 4 * u * u) * u;
                    wet_[c][i] += airLp_.run(c, airHp_.run(c, bent * e * lostTreble_)) * kBreathLevel * (br0 + t * (float(sBreath_) - br0));
                }
            }
        } else if (breathOn_) { breathOn_ = false; for (auto* f : {&breathHp_, &breathLp_, &airHp_, &airLp_}) f->clear(); breathEnv_[0] = breathEnv_[1] = 0; }

        // ---- hiss: comes in with the music and fades a little after it
        if (peak > 1e-5f) { hissHold_ = 2.25 * sr_; hissEnv_ += (1 - hissEnv_) * (1 - std::exp(-n / (.03 * sr_))); }
        else if (hissHold_ > 0) hissHold_ -= n; else hissEnv_ *= std::pow(10., -16.7 / 20 * n / sr_);
        const double h = get(P_HISS) * .01; const float hiss = float(glide(sHiss_, h <= 0 ? 0 : std::pow(10., 44 * (h - 1) / 20) * std::min(1., h * 20), 30, n) * hissEnv_ * kHissLevel * std::sqrt(sr_ / 48000) * (speed_ > 0 ? std::min(1., speed_ * 4) : 0));
        if (hiss > 1e-9f) {
            const float la = float(1 - std::exp(-2 * kPi * 6500 / sr_)), ha = float(1 - std::exp(-2 * kPi * 380 / sr_));
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { hissLp_[c] += (hissRng_.bi() - hissLp_[c]) * la; hissHp_[c] += (hissLp_[c] - hissHp_[c]) * ha; wet_[c][i] += (hissLp_[c] - hissHp_[c]) * hiss; }
        }

        // ---- tone: tips the whole tape sound around 800 Hz, by up to 6 dB at either end
        const double tone = glide(sTone_, get(P_TONE) * .01, 30, n);
        if (std::fabs(tone) > 1e-4 || get(P_TONE) != 0) { const double g = std::pow(10., 6 * tone / 20); tone_.first(800, sr_, g, 1 / g); for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) wet_[c][i] = tone_.run(c, wet_[c][i]); }
        else { sTone_ = 0; tone_.clear(); }

        // ---- mix, level, bypass
        const float mix0 = float(sMix_), out0 = float(sOut_); glide(sMix_, get(P_MIX) * .01, 15, n); glide(sOut_, std::pow(10., get(P_OUTPUT) / 20), 15, n);
        const float mA = snap ? float(sMix_) : mix0, oA = snap ? float(sOut_) : out0, by0 = bypassMix_, by1 = bypass_ ? std::min(1.f, by0 + n / float(.012 * sr_)) : std::max(0.f, by0 - n / float(.012 * sr_));
        const float slow = float(1 - speed_); // a stopping tape takes the dry sound with it
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) {
            const float t = float(i + 1) / float(n), m0 = mA + t * (float(sMix_) - mA), m = m0 + (1 - m0) * slow, o = oA + t * (float(sOut_) - oA), b = by0 + t * (by1 - by0);
            const float d = dry_[c][(write_ + size_t(i) - size_t(latency_)) & dryMask_], y = (d + (wet_[c][i] - d) * m) * o; out[c][i] = y + (d - y) * b;
        }
        bypassMix_ = by1; write_ += size_t(n);

        // ---- for the window
        const double cents = -1731.234 * (inc[0] + (1 - was)); uiCents_ = float(std::max(-1200., std::min(1200., cents)));
        const float fall = float(std::exp(-n / (.25 * sr_))); uiLevel_ = std::max(level, uiLevel_.load(std::memory_order_relaxed) * fall); uiSpeed_ = float(speed_); first_ = false;
    }

    static constexpr double kShelfZero = 2400, kShelfPole = 4200, kDriftHz = 1.0, kDriftDepth = 58, kHissLevel = .038, kLongestStop = 8; // seconds
    static constexpr float kBreathLevel = 2.2f;
    static const int kTaps = 16, kPhases = 512;

    std::atomic<float> p_[kNumParams]; std::atomic<bool> bypass_{false};
    std::atomic<float> uiCents_{0}, uiLevel_{0}, uiSpeed_{1}; std::atomic<bool> uiAwake_{false}; std::atomic<uint32_t> uiBlocks_{0};
    double sr_ = 48000, base_ = 800; int latency_ = 849, stages_ = 3; bool first_ = true, awake_ = true; double quiet_ = 0;
    HalfBand os_[3]; Biquad shelf_, unshelf_, tilt_, hp_, bump_, lp_, air_, wearHp_, wearLp_, breathHp_, breathLp_, airHp_, airLp_, tone_;
    std::vector<float> tape_[2], dry_[2], sinc_; size_t mask_ = 0, dryMask_ = 0, write_ = 0;
    double bpm_ = 120, beat_ = -1e9, bar_ = 4, sBreath_ = 0, sTone_ = 0; float breathEnv_[2] = {}, lostTreble_ = 1; bool breathOn_ = false;
    float wet_[2][kBlock], work_[2][kBlock * 8];
    double sDrive_ = 0, sBias_ = 0, sWear_ = 0, sSpeed_ = 0, sWow_ = 0, sFlutter_ = 0, sDrift_ = 0, sSpread_ = 0, sRate_ = 1, sHiss_ = 0, sMix_ = 1, sOut_ = 1;
    double tDrive_ = -1, tBias_ = -1, tWear_ = -1, tSpeed_ = 2;
    float gain_ = 1, offset_ = 0, makeup_ = 1, rest_ = 0, wearGain_ = 1, bypassMix_ = 0;
    double phase_ = 0, flut_[3] = {}, drift_[2][4] = {}, drunk_[2][3] = {}, wander_[2] = {}, delay_[2] = {};
    double speed_ = 1, lag_ = 0, oldLag_ = 0, fade_ = 0;
    double dropLeft_ = 0, dropLength_ = 1; float dropDepth_ = 0, dropW_ = 0, dropLp_[2] = {};
    double hissEnv_ = 0, hissHold_ = 0; float hissLp_[2] = {}, hissHp_[2] = {};
    Rng wowRng_{0x9E3779B9}, driftRng_{0x7F4A7C15}, dropRng_{0x51ED270B}, hissRng_{0x2545F491};
};

} // namespace lente
