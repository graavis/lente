// Test host: loads the plug-in the way a music app does.
//   hosttest <Lente.vst3> check [saved settings]     parameters, sound, bypass, automation, saved state
//   hosttest <Lente.vst3> save <file>                saves settings, for another version to open with check
//   hosttest <Lente.vst3> window <seconds>           opens the window, plays through it and works the mouse
#include "../src/LenteEngine.h"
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
#include <windows.h>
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

static int check(Rig& g, const char* oldState) {
    using namespace lente;
    expect(g.ctl->getParameterCount() == kNumParams + 1, "18 controls and bypass");
    bool trip = true; for (int i = 0; i < kNumParams; ++i) for (double n : {0., .33, 1.}) { String128 s; g.ctl->getParamStringByValue(ParamID(i), n, s); ParamValue m = -1; const double w = toNorm(i, fromNorm(i, n)); if (g.ctl->getParamValueByString(ParamID(i), s, m) != kResultOk || std::fabs(m - w) > .02) { trip = false; printf("     %s %g -> %s -> %g\n", kParams[i].key, n, StringConvert::convert(s).c_str(), m); } } expect(trip, "values survive being typed back in");
    g.active(true); double loud = 0; for (int i = 0; i < 100; ++i) loud = g.block(); expect(loud > .1 && loud < .4, "sound goes through"); expect(g.proc->getLatencySamples() == 849, "latency is the same as in 1.1");
    g.param(P_OUTPUT, 0, 300); g.block(); double down = 0; for (int i = 0; i < 20; ++i) down = g.block(); expect(down < loud * .08, "automation reaches the sound");
    g.param(100, 1); g.block(); double worst = 0; for (int i = 0; i < 60; ++i) { g.block(); if (i > 5) for (int k = 0; k < 512; ++k) { const double want = .3 * std::sin(2 * kPi * (g.t - (512 - k + 849) * 440 / 48000.)); worst = std::max(worst, std::fabs(want - g.ol[k])); } } expect(worst < 1e-4, "bypass is the clean input, in time");
    g.param(100, 0); g.param(P_STOP, 1); for (int i = 0; i < 200; ++i) loud = g.block(); expect(loud < 1e-5, "the tape stops"); g.param(P_STOP, 0); g.param(P_OUTPUT, toNorm(P_OUTPUT, 0)); for (int i = 0; i < 200; ++i) loud = g.block(); expect(loud > .1, "and starts again");
    for (int i = 0; i < 1200; ++i) loud = g.block(0); expect(loud == 0, "silence in, silence out"); for (int i = 0; i < 10; ++i) loud = g.block(); expect(loud > .1, "wakes up again");
    { const std::string before = g.state(); g.bpm = 60; g.param(P_STOPLEN, toNorm(P_STOPLEN, 3)); g.param(P_WOWSYNC, 1); g.block(); String128 n; g.ctl->setParamNormalized(P_WOWSYNC, 1); g.ctl->getParamStringByValue(P_WOWRATE, toNorm(P_WOWRATE, .437), n); expect(StringConvert::convert(n) == "1 bar", "with Sync on, Wow Rate reads in notes");
        g.param(P_STOP, 1); for (int i = 0; i < 281; ++i) loud = g.block(); const double late = loud; for (int i = 0; i < 188; ++i) loud = g.block(); expect(late > .005 && loud < 1e-5, "a tape stop of 1 bar at 60 BPM takes 4 seconds"); g.param(P_STOP, 0); g.bpm = 0; g.block(); expect(g.restore(before), "back to before"); for (int i = 0; i < 300; ++i) g.block(); }
    const std::string a = g.state(); g.param(P_WOW, .9); g.param(P_SPEED, 0); g.block(); expect(g.state() != a, "a change is saved"); expect(g.restore(a) && g.state() == a, "saved state comes back exactly"); expect(!g.restore("something else entirely") && g.state() == a, "a foreign state changes nothing");
    if (oldState) { std::ifstream f(oldState, std::ios::binary); std::string s((std::istreambuf_iterator<char>(f)), {}); expect(s.size() == 72 && g.restore(s), "opens settings saved by an older version"); { const std::string t = g.state(); bool kept = t.size() == 88 && !t.compare(8, 56, s, 8, 56) && !t.compare(80, 8, s, 64, 8); for (int i = 14; i < kNumParams; ++i) { float x; std::memcpy(&x, t.data() + 8 + 4 * i, 4); if (x != kParams[i].def) kept = false; } expect(kept, "keeps them, with the new controls at rest"); }
        const float* v = reinterpret_cast<const float*>(s.data()) + 2; bool same = true; for (int i = 0; i < 14; ++i) if (std::fabs(g.get(ParamID(i)) - v[i]) > 1e-3) same = false; expect(same, "every control shows its old value"); }
    g.active(false); g.active(true); g.block(); g.active(false); printf(failures ? "%d FAILED\n" : "all checks passed\n", failures); return failures;
}

static int save(Rig& g, const char* file) {
    g.active(true); for (int i = 0; i < lente::kNumParams; ++i) g.param(ParamID(i), i == lente::P_STOP ? 0 : .61); g.block(); const std::string s = g.state(); g.active(false);
    std::ofstream(file, std::ios::binary).write(s.data(), std::streamsize(s.size())); return s.size() == 72 ? 0 : 1;
}

struct Frame : IPlugFrame {
    HWND top = nullptr;
    tresult PLUGIN_API resizeView(IPlugView* v, ViewRect* r) override { RECT q{0, 0, r->getWidth(), r->getHeight()}; AdjustWindowRect(&q, WS_OVERLAPPEDWINDOW, FALSE); SetWindowPos(top, nullptr, 0, 0, q.right - q.left, q.bottom - q.top, SWP_NOMOVE | SWP_NOZORDER); return v->onSize(r); }
    tresult PLUGIN_API queryInterface(const TUID, void** o) override { *o = nullptr; return kNoInterface; } uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
};
static void pump(double s) { const ULONGLONG end = GetTickCount64() + ULONGLONG(s * 1000); MSG m; while (GetTickCount64() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); } }
static double cpu() { FILETIME a, b, k, u; GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u); auto f = [](FILETIME t) { return double(ULONGLONG(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 1e7; }; return f(k) + f(u); }

static int window(Rig& g, double seconds) {
    OleInitialize(nullptr); WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"LenteTestHost"; RegisterClassW(&c);
    g.active(true); std::atomic<bool> run{true}; std::thread audio([&] { while (run) { g.block(); Sleep(10); } });
    for (int round = 0; round < 2; ++round) {
        Frame f; IPtr<IPlugView> v = owned(g.ctl->createView(ViewType::kEditor)); ViewRect r; v->getSize(&r); RECT q{0, 0, r.getWidth(), r.getHeight()}; AdjustWindowRect(&q, WS_OVERLAPPEDWINDOW, FALSE);
        f.top = CreateWindowW(c.lpszClassName, L"Lente test host", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE, 0, 0, q.right - q.left, q.bottom - q.top, nullptr, nullptr, c.hInstance, nullptr); v->setFrame(&f);
        expect(v->attached(f.top, kPlatformTypeHWND) == kResultTrue, "window opens"); HWND w = GetWindow(f.top, GW_CHILD); const double k = r.getWidth() / 860.;
        auto at = [&](int x, int y) { return MAKELPARAM(int(x * k), int(y * k)); };
        if (!round) {
            SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(254, 363)); SendMessageW(w, WM_MOUSEMOVE, MK_LBUTTON, at(254, 311)); SendMessageW(w, WM_LBUTTONUP, 0, at(254, 311)); expect(g.get(lente::P_WOW) > 45, "dragging a knob turns it");
            SendMessageW(w, WM_LBUTTONDBLCLK, MK_LBUTTON, at(254, 363)); SendMessageW(w, WM_LBUTTONUP, 0, at(254, 363)); expect(std::fabs(g.get(lente::P_WOW) - 25) < .01, "double click resets it");
            SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(430, 38)); SendMessageW(w, WM_LBUTTONUP, 0, at(430, 38)); pump(.2); SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(430, 154)); SendMessageW(w, WM_LBUTTONUP, 0, at(430, 154)); expect(std::fabs(g.get(lente::P_WOW) - 58) < .01 && g.get(lente::P_SPEED) == 1, "the preset list loads Warped Keys");
            for (int want : {1, 0}) { SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(430, 264)); SendMessageW(w, WM_LBUTTONUP, 0, at(430, 264)); expect(g.get(lente::P_STOP) == want, want ? "the tape stop button stops" : "and starts again"); pump(1.5); }
            SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(326, 454)); SendMessageW(w, WM_LBUTTONUP, 0, at(326, 454)); expect(g.get(lente::P_WOWSYNC) == 1, "Sync turns on"); SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(490, 264)); SendMessageW(w, WM_LBUTTONUP, 0, at(490, 264)); pump(.2); SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(480, 386)); SendMessageW(w, WM_LBUTTONUP, 0, at(480, 386)); expect(g.get(lente::P_STOPLEN) == 3, "the list sets the tape stop to 1 bar");
            const double c0 = cpu(); pump(seconds); printf("     the window uses %.1f%% of one core\n", (cpu() - c0) / seconds * 100);
            ViewRect big(0, 0, 1290, 600); v->checkSizeConstraint(&big); expect(big.getWidth() == 1290 && big.getHeight() == 822, "resizing keeps the proportions"); f.resizeView(v, &big);
        }
        pump(1.5); v->removed(); v->setFrame(nullptr); v = nullptr; DestroyWindow(f.top); pump(.1);
    }
    run = false; audio.join(); g.active(false); expect(begins == ends && edits > 0, "every begin has an end"); return failures;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0); if (argc < 3) return 2;
    HostApplication app; PluginContextFactory::instance().setPluginContext(&app); int result = 1;
    { Rig g; if (!g.load(argv[1])) { printf("FAIL could not start the plug-in\n"); return 1; } result = std::string(argv[2]) == "save" && argc > 3 ? save(g, argv[3]) : std::string(argv[2]) == "check" ? check(g, argc > 3 ? argv[3] : nullptr) : window(g, argc > 3 ? atof(argv[3]) : 5); }
    printf("closed cleanly\n"); return result;
}
