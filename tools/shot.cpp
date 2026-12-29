// Draws the window without a host and saves it: shot <out.ppm> <width in pixels> <preset number> [menu|stop|length|update|skip|off|about]
#include "../src/Version.h"
#include "../ui/LenteView.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
using namespace lente;
struct Host : ViewHost {
    Engine e; int preset = 0; std::string newer; bool checks = true; std::string viewUpdate() override { return newer; } bool viewChecksOn() override { return checks; } void viewSetChecks(bool b) override { checks = b; if (!b) newer.clear(); } void viewSkipUpdate() override { newer.clear(); } const char* viewVersion() override { return LENTE_VERSION; }
    float viewGet(int id) override { return e.get(id); } void viewBegin(int) override {} void viewSet(int id, float v) override { e.set(id, v); } void viewEnd(int) override {}
    int viewPreset() override { return preset; } void viewLoadPreset(int n) override { preset = n; for (int i = 0; i < kNumParams; ++i) if (!keptByPresets(i)) e.set(i, kPresets[n].v[i]); } void viewSnapshot(Snapshot& s) override { e.snapshot(s); }
};
int main(int argc, char** argv) {
    if (argc < 4) return 2;
    static Host h; View v(h); h.viewLoadPreset(atoi(argv[3])); h.e.prepare(48000); const int w = atoi(argv[2]), hh = w * View::kHeight / View::kWidth; v.resize(w, hh);
    std::vector<float> x(800), y(800); double t = 0, paint = 0; const char* mode = argc > 4 ? argv[4] : ""; size_t area = 0;
    for (int f = 0; f < 420; ++f) {
        for (size_t i = 0; i < x.size(); ++i, t += 1 / 48000.) x[i] = y[i] = float(.35 * std::sin(2 * kPi * 220 * t) * (.6 + .4 * std::sin(5 * t)));
        if (f == 360 && !strcmp(mode, "stop")) h.e.set(P_STOP, 1);
        if (f == 390 && !strcmp(mode, "menu")) { v.down(int(400 * w / 860.), int(35 * w / 860.), false, false); v.move(int(400 * w / 860.), int(150 * w / 860.), false); }
        auto press = [&](float px, float py) { v.down(int(px * float(w) / 860), int(py * float(w) / 860), false, false); v.up(); };
        const std::string m = mode; if (f == 360 && (m == "update" || m == "skip" || m == "off")) { h.newer = "2.3.0"; h.e.set(P_STOPLEN, 3); }
        if (f == 360 && m == "length") { press(490, 264); press(480, 386); press(326, 454); press(490, 264); } if (f == 362 && m == "length") v.move(int(480 * w / 860.), int(340 * w / 860.), false);
        if (f == 400 && (m == "skip" || m == "off")) press(520, 131); if (f == 405 && m == "off") press(470, 131); if (f == 400 && m == "about") press(430, 95);
        h.e.setTempo(120, f / 60. * 2, 4); h.e.process(x.data(), y.data(), x.data(), y.data(), int(x.size()));
        auto a = std::chrono::steady_clock::now(); auto& d = v.tick(View::kFrame); if (f > 0) { paint += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count(); for (auto& r : d) area += size_t(r.x1 - r.x0) * size_t(r.y1 - r.y0); }
    }
    const auto& c = v.image(); FILE* o = fopen(argv[1], "wb"); if (!o) return 1; fprintf(o, "P6 %d %d 255\n", c.w, c.h);
    for (uint32_t p : c.px) { const unsigned char q[3] = {static_cast<unsigned char>(p >> 16), static_cast<unsigned char>(p >> 8), static_cast<unsigned char>(p)}; fwrite(q, 1, 3, o); }
    fclose(o); printf("painting takes %.1f%% of one core at 60 frames a second, %.0f%% of the window per frame\n", paint / 419 * 60 * 100, 100. * double(area) / 419 / w / hh); return 0;
}
