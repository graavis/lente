// Plays the window with a restless tape and compares every frame with one painted from scratch: nothing old may be left behind.
#include "../ui/LenteView.h"
#include <cstdlib>
using namespace lente;
struct Host : ViewHost {
    Engine e; float viewGet(int id) override { return e.get(id); } void viewBegin(int) override {} void viewSet(int id, float v) override { e.set(id, v); } void viewEnd(int) override {}
    int viewPreset() override { return 0; } void viewLoadPreset(int) override {} void viewSnapshot(Snapshot& s) override { e.snapshot(s); }
};
int main(int argc, char** argv) { // smudge [width]
    int bad = 0; const float ways[][4] = {{45, 1, 10, 20}, {100, 5, 100, 100}, {70, 3, 30, 50}, {100, .5f, 0, 100}};
    for (int w : {860, 1290, 1720}) if (argc < 2 || w == atoi(argv[1])) for (auto& how : ways) {
        static Host h; View v(h), fresh(h); h.e.prepare(48000); h.e.set(P_WOW, how[0]); h.e.set(P_WOWRATE, how[1]); h.e.set(P_FLUTTER, how[2]); h.e.set(P_DRIFT, how[3]); h.e.set(P_STOP, 0);
        const int hh = w * View::kHeight / View::kWidth; v.resize(w, hh); std::vector<float> x(800, .1f), y(800, .1f); int frames = 0, worst = 0;
        for (int f = 0; f < 700; ++f) {
            if (f % 150 == 100) h.e.set(P_STOP, 1); if (f % 150 == 149) h.e.set(P_STOP, 0);
            h.e.process(x.data(), y.data(), x.data(), y.data(), 800); v.tick(View::kFrame); fresh.resize(w, hh); fresh.tick(View::kFrame);
            const IRect r = v.moving(0); int n = 0; for (int j = r.y0; j < r.y1; ++j) for (int i = r.x0; i < r.x1; ++i) n += v.image().px[size_t(j * w + i)] != fresh.image().px[size_t(j * w + i)];
            frames += n > 0; worst = std::max(worst, n);
        }
        if (frames) { ++bad; printf("FAIL width %d, wow %g: %d of 700 frames have leftovers, up to %d pixels\n", w, double(how[0]), frames, worst); }
    }
    if (!bad) puts("ok   the moving line leaves nothing behind"); return bad > 0;
}
