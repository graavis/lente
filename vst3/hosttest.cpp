// Test host: loads the plug-in the way a music app does.
//   hosttest <Lente.vst3> check [saved settings]     parameters, sound, bypass, automation, saved state
//   hosttest <Lente.vst3> names                     the maker name in every field, straight from the file
//   hosttest <Lente.vst3> save <file>                saves settings, for another version to open with check
//   hosttest <Lente.vst3> window <seconds>           opens the window, plays through it and works the mouse
#include "../src/LenteEngine.h"
#include "hostdesk.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/plugprovider.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include <atomic>
#include <fstream>
#include <thread>
using namespace Steinberg; using namespace Steinberg::Vst;

static int failures = 0;
static void expect(bool ok, const char* what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }
static std::atomic<int> begins, ends, edits;
struct Handler : IComponentHandler {
    tresult PLUGIN_API beginEdit(ParamID) override { ++begins; return kResultOk; } tresult PLUGIN_API performEdit(ParamID, ParamValue) override { ++edits; return kResultOk; } tresult PLUGIN_API endEdit(ParamID) override { ++ends; return kResultOk; }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; } tresult PLUGIN_API queryInterface(const TUID, void** o) override { *o = nullptr; return kNoInterface; } uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
};
struct Rig {
    VST3::Hosting::Module::Ptr module; IPtr<PlugProvider> provider; IPtr<IComponent> comp; IPtr<IEditController> ctl; FUnknownPtr<IAudioProcessor> proc{nullptr}; Handler handler; ParameterChanges in; double t = 0, bpm = 0, beat = 0; ProcessContext c{}; float l[512], r[512], ol[512], orr[512];
    bool load(const char* path) {
        std::string err; module = VST3::Hosting::Module::create(path, err); if (!module) { printf("FAIL load: %s\n", err.c_str()); return false; }
        for (auto& c : module->getFactory().classInfos()) if (c.category() == kVstAudioEffectClass) {
            printf("%s | %s | %s | %s\n", c.name().c_str(), c.subCategoriesString().c_str(), c.version().c_str(), c.ID().toString().c_str());
            provider = owned(new PlugProvider(module->getFactory(), c, true)); if (!provider->initialize()) return false;
            comp = provider->getComponentPtr(); ctl = provider->getControllerPtr(); proc = FUnknownPtr<IAudioProcessor>(comp); break;
        }
        if (!comp || !ctl || !proc) return false;
        ctl->setComponentHandler(&handler); SpeakerArrangement st = SpeakerArr::kStereo; proc->setBusArrangements(&st, 1, &st, 1); comp->activateBus(kAudio, kInput, 0, true); comp->activateBus(kAudio, kOutput, 0, true);
        ProcessSetup s{kRealtime, kSample32, 512, 48000}; return proc->setupProcessing(s) == kResultOk;
    }
    void active(bool on) { if (on) { comp->setActive(true); proc->setProcessing(true); } else { proc->setProcessing(false); comp->setActive(false); } }
    void param(ParamID id, double n, int32 at = 0) { int32 i, k; in.addParameterData(id, i)->addPoint(at, n, k); }
    double block(double amp = .3) { // plays a 440 Hz tone, returns how loud the answer is
        for (int i = 0; i < 512; ++i, t += 440 / 48000.) l[i] = r[i] = float(amp * std::sin(2 * lente::kPi * t));
        float *a[2] = {l, r}, *b[2] = {ol, orr}; AudioBusBuffers x, y; x.numChannels = y.numChannels = 2; x.channelBuffers32 = a; y.channelBuffers32 = b;
        ProcessData d; d.processMode = kRealtime; d.symbolicSampleSize = kSample32; d.numSamples = 512; d.numInputs = d.numOutputs = 1; d.inputs = &x; d.outputs = &y; d.inputParameterChanges = &in; if (bpm > 0) { c.state = ProcessContext::kPlaying | ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid | ProcessContext::kTimeSigValid; c.sampleRate = 48000; c.tempo = bpm; c.projectTimeMusic = beat; c.timeSigNumerator = 4; c.timeSigDenominator = 4; d.processContext = &c; beat += 512 / 48000. * bpm / 60; } proc->process(d); in.clearQueue();
        double e = 0; for (int i = 0; i < 512; ++i) { if (!std::isfinite(ol[i])) return 1e9; e += ol[i] * ol[i]; } return std::sqrt(e / 512);
    }
    double get(ParamID id) { return ctl->normalizedParamToPlain(id, ctl->getParamNormalized(id)); }
    std::string state() { MemoryStream m; comp->getState(&m); return std::string(m.getData(), size_t(m.getSize())); }
    bool restore(std::string s) { MemoryStream m(s.data(), TSize(s.size())); return comp->setState(&m) == kResultOk; }
};

static int names(const char* path, const std::string& want) {
    std::string err; auto module = VST3::Hosting::Module::create(path, err); if (!module) { printf("FAIL load: %s\n", err.c_str()); return 1; }
    auto f = module->getFactory().get(); FUnknownPtr<IPluginFactory2> f2(f); FUnknownPtr<IPluginFactory3> f3(f);
    auto show = [&](const char* field, auto* s, size_t size) { std::string t, codes; for (size_t i = 0; i < size && s[i]; ++i) { const unsigned c = unsigned(s[i]) & (sizeof *s == 1 ? 0xFF : 0xFFFF); char h[8]; snprintf(h, sizeof h, " %02X", c); codes += h; t += c < 128 ? char(c) : '?'; } printf("     %s: %s (%s )\n", field, t.c_str(), codes.c_str()); expect(t == want, field); };
    PFactoryInfo i; f->getFactoryInfo(&i); show("maker of the file", i.vendor, 64); expect(f2 && f3 && f->countClasses() == 1, "one plug-in in it");
    PClassInfo2 a; if (f2 && f2->getClassInfo2(0, &a) == kResultOk) show("maker of the plug-in", a.vendor, 64); else expect(false, "class info 2");
    PClassInfoW w; if (f3 && f3->getClassInfoUnicode(0, &w) == kResultOk) show("maker of the plug-in, Unicode", w.vendor, 64); else expect(false, "Unicode class info");
    return failures;
}

static int check(Rig& g, const char* oldState) {
    using namespace lente;
    expect(g.ctl->getParameterCount() == kNumParams + 1, "18 controls and bypass");
    bool trip = true; for (int i = 0; i < kNumParams; ++i) for (double n : {0., .33, 1.}) { String128 s; g.ctl->getParamStringByValue(ParamID(i), n, s); ParamValue m = -1; const double w = toNorm(i, fromNorm(i, n)); if (g.ctl->getParamValueByString(ParamID(i), s, m) != kResultOk || std::fabs(m - w) > .02) { trip = false; printf("     %s %g -> %s -> %g\n", kParams[i].key, n, StringConvert::convert(s).c_str(), m); } } expect(trip, "values survive being typed back in");
    g.active(true); double loud = 0; for (int i = 0; i < 100; ++i) loud = g.block(); expect(loud > .1 && loud < .4, "sound goes through"); expect(g.proc->getLatencySamples() == 849, "latency is the same as in 1.1");
    g.param(P_OUTPUT, 0, 300); g.block(); double down = 0; for (int i = 0; i < 20; ++i) down = g.block(); expect(down < loud * .08, "automation reaches the sound");
    g.param(100, 1); g.block(); double worst = 0; for (int i = 0; i < 60; ++i) { g.block(); if (i > 5) for (int k = 0; k < 512; ++k) { const double want = .3 * std::sin(2 * kPi * (g.t - (512 - k + 849) * 440 / 48000.)); worst = std::max(worst, std::fabs(want - g.ol[k])); } } expect(worst < 1e-4, "bypass is the clean input, in time");
    g.param(100, 0); g.param(P_STOP, 1); for (int i = 0; i < 200; ++i) loud = g.block(); expect(loud < 1e-5, "the tape stops"); g.param(P_STOP, 0); g.param(P_OUTPUT, toNorm(P_OUTPUT, 0)); for (int i = 0; i < 200; ++i) loud = g.block(); expect(loud > .1, "and starts again");
    { const std::string before = g.state(); g.param(P_WOW, .6); g.param(P_FLUTTER, .6); g.param(P_WEAR, .6); g.param(P_HISS, .3); g.param(P_BREATH, .5); const double c0 = Desk::cpu(); for (int i = 0; i < 1875; ++i) g.block(); printf("     the sound uses %.1f%% of one core\n", (Desk::cpu() - c0) / 20 * 100); g.restore(before); for (int i = 0; i < 300; ++i) g.block(); }
    for (int i = 0; i < 1200; ++i) loud = g.block(0); expect(loud == 0, "silence in, silence out"); for (int i = 0; i < 10; ++i) loud = g.block(); expect(loud > .1, "wakes up again");
    { const std::string before = g.state(); g.bpm = 60; g.param(P_STOPLEN, toNorm(P_STOPLEN, 3)); g.param(P_WOWSYNC, 1); g.block(); String128 n; g.ctl->setParamNormalized(P_WOWSYNC, 1); g.ctl->getParamStringByValue(P_WOWRATE, toNorm(P_WOWRATE, .437), n); expect(StringConvert::convert(n) == "1 bar", "with Sync on, Wow Rate reads in notes");
        g.param(P_STOP, 1); for (int i = 0; i < 281; ++i) loud = g.block(); const double late = loud; for (int i = 0; i < 188; ++i) loud = g.block(); expect(late > .005 && loud < 1e-5, "a tape stop of 1 bar at 60 BPM takes 4 seconds"); g.param(P_STOP, 0); g.bpm = 0; g.block(); expect(g.restore(before), "back to before"); for (int i = 0; i < 300; ++i) g.block(); }
    const std::string a = g.state(); g.param(P_WOW, .9); g.param(P_SPEED, 0); g.block(); expect(g.state() != a, "a change is saved"); expect(g.restore(a) && g.state() == a, "saved state comes back exactly"); expect(!g.restore("something else entirely") && g.state() == a, "a foreign state changes nothing");
    if (oldState) { std::ifstream f(oldState, std::ios::binary); std::string s((std::istreambuf_iterator<char>(f)), {}); expect((s.size() == 72 || s.size() == 88) && g.restore(s), "opens settings saved by an older version"); if (s.size() == 88) expect(g.state() == s, "and has exactly the same ones"); else { const std::string t = g.state(); bool kept = t.size() == 88 && !t.compare(8, 56, s, 8, 56) && !t.compare(80, 8, s, 64, 8); for (int i = 14; i < kNumParams; ++i) { float x; std::memcpy(&x, t.data() + 8 + 4 * i, 4); if (x != kParams[i].def) kept = false; } expect(kept, "keeps them, with the new controls at rest"); }
        const float* v = reinterpret_cast<const float*>(s.data()) + 2; bool same = true; for (int i = 0; i < 14; ++i) if (std::fabs(g.get(ParamID(i)) - v[i]) > 1e-3) same = false; expect(same, "every control shows its old value"); }
    g.active(false); g.active(true); g.block(); g.active(false); printf(failures ? "%d FAILED\n" : "all checks passed\n", failures); return failures;
}

static int save(Rig& g, const char* file) {
    g.active(true); for (int i = 0; i < lente::kNumParams; ++i) g.param(ParamID(i), i == lente::P_STOP ? 0 : .61); g.block(); const std::string s = g.state(); g.active(false);
    std::ofstream(file, std::ios::binary).write(s.data(), std::streamsize(s.size())); return s.size() == 72 || s.size() == 88 ? 0 : 1;
}

static int window(Rig& g, double seconds) {
    Desk desk; g.active(true); std::atomic<bool> run{true}; std::thread audio([&] { while (run) { g.block(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); } });
    for (int round = 0; round < 2; ++round) {
        IPtr<IPlugView> v = owned(g.ctl->createView(ViewType::kEditor)); ViewRect r; v->getSize(&r); desk.open(r.getWidth(), r.getHeight()); v->setFrame(&desk);
        expect(v->attached(desk.top(), Desk::kType) == kResultTrue, "window opens"); desk.find(); v->getSize(&r); const double k = r.getWidth() / 860.;
        auto down = [&](int x, int y, bool twice = false) { desk.down(int(x * k), int(y * k), twice); }; auto drag = [&](int x, int y) { desk.drag(int(x * k), int(y * k)); }; auto up = [&](int x, int y) { desk.up(int(x * k), int(y * k)); }; auto click = [&](int x, int y) { down(x, y); up(x, y); };
        if (!round) {
            down(254, 363); drag(254, 311); up(254, 311); expect(g.get(lente::P_WOW) > 45, "dragging a knob turns it");
            down(254, 363, true); up(254, 363); expect(std::fabs(g.get(lente::P_WOW) - 25) < .01, "double click resets it");
            click(430, 38); desk.pump(.2); click(430, 154); expect(std::fabs(g.get(lente::P_WOW) - 58) < .01 && g.get(lente::P_SPEED) == 1, "the preset list loads Warped Keys");
            for (int want : {1, 0}) { click(430, 264); expect(g.get(lente::P_STOP) == want, want ? "the tape stop button stops" : "and starts again"); desk.pump(1.5); }
            click(326, 454); expect(g.get(lente::P_WOWSYNC) == 1, "Sync turns on"); click(490, 264); desk.pump(.2); click(480, 386); expect(g.get(lente::P_STOPLEN) == 3, "the list sets the tape stop to 1 bar");
            const double c0 = desk.cpu(); desk.pump(seconds); printf("     the window uses %.1f%% of one core\n", (desk.cpu() - c0) / seconds * 100);
#if SMTG_OS_MACOS
            const int n = desk.yellow(); printf("     %d yellow pixels\n", n); expect(n > 50000, "the picture is there");
#endif
            ViewRect big(0, 0, 1290, 600); v->checkSizeConstraint(&big); expect(big.getWidth() == 1290 && big.getHeight() == 822, "resizing keeps the proportions"); desk.resizeView(v, &big);
        }
        desk.pump(1.5); v->removed(); v->setFrame(nullptr); v = nullptr; desk.close(); desk.pump(.1);
    }
    run = false; audio.join(); g.active(false); expect(begins == ends && edits > 0, "every begin has an end"); return failures;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0); if (argc < 3) return 2;
    if (std::string(argv[2]) == "names") return names(argv[1], argc > 3 ? argv[3] : "internetadraugi");
    HostApplication app; PluginContextFactory::instance().setPluginContext(&app); int result = 1;
    { Rig g; if (!g.load(argv[1])) { printf("FAIL could not start the plug-in\n"); return 1; } result = std::string(argv[2]) == "save" && argc > 3 ? save(g, argv[3]) : std::string(argv[2]) == "check" ? check(g, argc > 3 ? argv[3] : nullptr) : window(g, argc > 3 ? atof(argv[3]) : 5); }
    printf("closed cleanly\n"); return result;
}
