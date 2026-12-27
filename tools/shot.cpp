// Draws the window without a host and saves it: shot <out.ppm> <width in pixels> <preset number> [menu|stop]
#include "../ui/LenteView.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
using namespace lente;
struct Host : ViewHost {
    Engine e; int preset = 0;
    float viewGet(int id) override { return e.get(id); } void viewBegin(int) override {} void viewSet(int id, float v) override { e.set(id, v); } void viewEnd(int) override {}
    int viewPreset() override { return preset; } void viewLoadPreset(int n) override { preset = n; for (int i = 0; i < kNumParams; ++i) e.set(i, kPresets[n].v[i]); } void viewSnapshot(Snapshot& s) override { e.snapshot(s); }
};
int main(int argc, char** argv) {
    if (argc < 4) return 2;
    static Host h; View v(h); h.viewLoadPreset(atoi(argv[3])); h.e.prepare(48000); const int w = atoi(argv[2]), hh = w * View::kHeight / View::kWidth; v.resize(w, hh);
    std::vector<float> x(2400), y(2400); double t = 0, paint = 0; const char* mode = argc > 4 ? argv[4] : ""; size_t area = 0;
    for (int f = 0; f < 140; ++f) {
        for (size_t i = 0; i < x.size(); ++i, t += 1 / 48000.) x[i] = y[i] = float(.35 * std::sin(2 * kPi * 220 * t) * (.6 + .4 * std::sin(5 * t)));
        if (f == 120 && !strcmp(mode, "stop")) h.e.set(P_STOP, 1);
        if (f == 130 && !strcmp(mode, "menu")) { v.down(int(400 * w / 860.), int(35 * w / 860.), false, false); v.move(int(400 * w / 860.), int(150 * w / 860.), false); }
        h.e.process(x.data(), y.data(), x.data(), y.data(), int(x.size()));
        auto a = std::chrono::steady_clock::now(); auto& d = v.tick(View::kFrame); if (f > 0) { paint += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count(); for (auto& r : d) area += size_t(r.x1 - r.x0) * size_t(r.y1 - r.y0); }
    }
    const auto& c = v.image(); FILE* o = fopen(argv[1], "wb"); if (!o) return 1; fprintf(o, "P6 %d %d 255\n", c.w, c.h);
    for (uint32_t p : c.px) { const unsigned char q[3] = {static_cast<unsigned char>(p >> 16), static_cast<unsigned char>(p >> 8), static_cast<unsigned char>(p)}; fwrite(q, 1, 3, o); }
    fclose(o); printf("painting takes %.1f%% of one core at 20 frames a second, %.0f%% of the window per frame\n", paint / 139 * 20 * 100, 100. * double(area) / 139 / w / hh); return 0;
}
