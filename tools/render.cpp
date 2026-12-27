// Runs the engine without a host.
//   render file <preset number> <in.f32> <out.f32> <rate>   one factory preset
//   render jobs <list>                                      lines of: in out rate id=0..1 [id=0..1@sample]
//   render speed                                            how much of one core each preset takes
// Sound files are raw 32-bit floats: the whole left channel, then the whole right.
#include "../src/LenteEngine.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif
using namespace lente;
struct Change { int id; float v; size_t at; };
static bool run(Engine& e, const std::string& in, const std::string& out, double sr, const std::vector<Change>& later) {
    std::ifstream f(in, std::ios::binary); std::string raw((std::istreambuf_iterator<char>(f)), {}); const size_t n = raw.size() / 8; if (!n) return false;
    std::vector<float> x(n * 2), y(n * 2); std::memcpy(x.data(), raw.data(), n * 8); e.prepare(sr);
    for (size_t i = 0; i < n; i += 512) {
        for (auto& c : later) if (c.at >= i && c.at < i + 512) e.set(c.id, c.v);
        e.process(&x[i], &x[n + i], &y[i], &y[n + i], int(std::min<size_t>(512, n - i)));
    }
    std::ofstream(out, std::ios::binary).write(reinterpret_cast<char*>(y.data()), std::streamsize(n * 8)); return true;
}
int main(int argc, char** argv) {
#if defined(__SSE__)
    _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "file" && argc == 6) { Engine e; for (int i = 0; i < kNumParams; ++i) e.set(i, kPresets[atoi(argv[2])].v[i]); return run(e, argv[3], argv[4], atof(argv[5]), {}) ? 0 : 1; }
    if (mode == "jobs" && argc == 3) {
        std::ifstream list(argv[2]); std::string line;
        while (std::getline(list, line)) {
            std::istringstream s(line); std::string in, out, t; double sr; s >> in >> out >> sr; std::unique_ptr<Engine> e(new Engine); std::vector<Change> later;
            while (s >> t) { size_t q = t.find('='), at = t.find('@'); int id = std::stoi(t); float v = fromNorm(id, std::stod(t.substr(q + 1))); if (at == t.npos) e->set(id, v); else later.push_back({id, v, size_t(std::stoul(t.substr(at + 1)))}); }
            if (!run(*e, in, out, sr, later)) return 1;
        }
        return 0;
    }
    if (mode == "speed") {
        std::vector<float> l(48000 * 5), r(l.size()); Rng g(1); for (size_t i = 0; i < l.size(); ++i) { l[i] = g.bi() * .3f; r[i] = g.bi() * .3f; }
        for (auto& p : kPresets) {
            std::unique_ptr<Engine> e(new Engine); for (int i = 0; i < kNumParams; ++i) e->set(i, p.v[i]); e->prepare(48000); auto a = l, b = r;
            auto t = std::chrono::steady_clock::now(); for (size_t i = 0; i < a.size(); i += 256) e->process(&a[i], &b[i], &a[i], &b[i], int(std::min<size_t>(256, a.size() - i)));
            printf("%-16s %.2f%% of one core\n", p.name, std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() / 5 * 100);
        }
        return 0;
    }
    puts("see the top of tools/render.cpp"); return 2;
}
