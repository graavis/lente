// Checks what depends on the song's tempo: tempotest
#include "../src/LenteEngine.h"
#include <memory>
using namespace lente;
static int bad = 0; static void expect(bool ok, const char* w, double v) { printf("%s %s (%.3f)\n", ok ? "ok  " : "FAIL", w, v); bad += !ok; }
static void tone(std::vector<float>& x, double sr) { for (size_t i = 0; i < x.size(); ++i) x[i] = .2f * float(std::sin(2 * kPi * 500 * double(i) / sr)); }
int main() {
    const double sr = 48000; std::vector<float> x(256), y(256), z(256); tone(x, 48000 * 1.); // 500 Hz does not fit 256 exactly, so make it as it goes
    double t = 0; auto feed = [&] { for (auto& v : x) { v = .2f * float(std::sin(2 * kPi * 500 * t)); t += 1 / sr; } };
    for (int sig : {4, 3}) for (int note = 0; note < 6; ++note) { // where in the bar is the wobble at its start, twice, from different places in the song?
        const double bpm = 97, beats = wowBeats(note, sig); double at[2];
        for (int run = 0; run < 2; ++run) {
            std::unique_ptr<Engine> e(new Engine); e->set(P_WOW, 80); e->set(P_FLUTTER, 0); e->set(P_DRIFT, 0); e->set(P_SPREAD, 0); e->set(P_WOWSYNC, 1); e->set(P_WOWRATE, fromNorm(P_WOWRATE, note / 5.)); e->prepare(sr);
            double beat = run ? 37.3 : 0, re = 0, im = 0, span = std::ceil(16 / beats) * beats, from = beat + 8; // correlate the pitch with the note length
            for (; beat < from + span; beat += 256 / sr * bpm / 60) { feed(); e->setTempo(bpm, beat, sig); e->process(x.data(), x.data(), y.data(), z.data(), 256); Snapshot s; e->snapshot(s); if (beat >= from) { const double a = 2 * kPi * beat / beats; re += s.cents * std::cos(a); im += s.cents * std::sin(a); } }
            at[run] = std::atan2(im, re) / 2 / kPi;
        }
        char w[80]; snprintf(w, sizeof w, "%s in %d/4 falls on the same place each time", kWowNotes[note], sig); expect(std::fabs(std::remainder(at[0] - at[1], 1)) < .04, w, at[0] - at[1]);
    }
    for (double bpm : {60., 120., 174.}) for (int len = 0; len < 5; ++len) {
        std::unique_ptr<Engine> e(new Engine); e->set(P_STOPLEN, float(len)); e->set(P_DROPOUTS, 0); e->prepare(sr); auto step = [&] { feed(); e->setTempo(bpm, -1e9, 4); e->process(x.data(), x.data(), y.data(), z.data(), 256); }; for (int i = 0; i < 200; ++i) step();
        e->set(P_STOP, 1); double took = 0; Snapshot s; float jump = 0, last = y[255]; do { step(); took += 256 / sr; for (float v : y) { jump = std::max(jump, std::fabs(v - last)); last = v; } e->snapshot(s); } while (s.tapeSpeed > 0 && took < 20);
        const double want = len ? stopBeats(len, 4) * 60 / bpm : 1.08; char w[80]; snprintf(w, sizeof w, "%s stop at %.0f BPM takes %.2f s", kStopLengths[len], bpm, want); expect(std::fabs(took - want) < .012, w, took); expect(jump < .06, "  without a click", jump);
        e->set(P_STOP, 0); float loud = 0; for (int i = 0; i < 400; ++i) step(); for (float v : y) loud = std::max(loud, std::fabs(v)); expect(loud > .1, "  and starts again", loud);
    }
    return bad != 0;
}
