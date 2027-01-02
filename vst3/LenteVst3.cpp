// Lente as a VST3 effect, for Windows, Mac and Linux.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h" // must come before other SDK headers
#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "LenteUpdates.h"
#include "LenteWindow.h"
#include "../src/FlushDenormals.h"
#include "../src/Version.h"
#include <charconv>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#if SMTG_OS_MACOS
#include <xlocale.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using lente::kNumParams; using lente::kNumPresets; using lente::kParams; using lente::kPresets;

namespace {

// Never change these: songs refer to them. Sound parameters use their place in ParamIndex.
const FUID kLenteUID(0x6E1C5A37, 0x0B9D4F62, 0x9C3E7D18, 0x4C656E74);
const ParamID kBypassParam = 100;
#if SMTG_OS_WINDOWS
const FIDString kWindowType = kPlatformTypeHWND;
#elif SMTG_OS_MACOS
const FIDString kWindowType = kPlatformTypeNSView;
#else
const FIDString kWindowType = kPlatformTypeX11EmbedWindowID;
#endif
const uint32 kStateMagic = 0x4C4E5431; // "LNT1", then the number of values, the values, bypass and preset: the same as in 1.x

// Between Lente's UTF-8 and the host's UTF-16, for the plain letters and signs that controls use.
void toHost(const char* utf8, String128 out) {
    int n = 0;
    for (auto* s = reinterpret_cast<const unsigned char*>(utf8); *s && n < 127;) {
        const int more = *s >= 0xE0 ? 2 : *s >= 0xC0 ? 1 : 0; int c = more == 2 ? *s & 15 : more ? *s & 31 : *s; ++s;
        for (int i = 0; i < more && *s; ++i) c = c << 6 | (*s++ & 63);
        out[n++] = TChar(c);
    }
    out[n] = 0;
}
std::string fromHost(const TChar* text) {
    std::string s;
    for (int i = 0; text[i] && i < 128; ++i) {
        const int c = uint16(text[i]);
        if (c < 0x80) s += char(c); else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); } else { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    }
    return s;
}
bool starts(const char* s, const char* word) { for (; *word; ++s, ++word) if ((*s | (*s >= 'A' && *s <= 'Z' ? 32 : 0)) != (*word | (*word >= 'A' && *word <= 'Z' ? 32 : 0))) return false; return true; } // capitals or not
bool same(const char* a, const char* b) { return strlen(a) == strlen(b) && starts(a, b); }

// Reads a number written with a point, whatever the system's language.
bool number(const char* s, double& v) {
#if SMTG_OS_MACOS
    char* end = nullptr; v = strtod_l(s, &end, nullptr); return end != s && std::isfinite(v); // from_chars came to macOS much later
#else
    return std::from_chars(s, s + strlen(s), v).ec == std::errc();
#endif
}

class SoundParam final : public Parameter {
public:
    SoundParam(int id, const lente::Engine& e) : id_(id), engine_(e) {
        auto& d = kParams[id]; toHost(d.name, info.title); toHost(d.name, info.shortTitle);
        info.id = ParamID(id); info.unitId = kRootUnitId; info.stepCount = lente::choices(id) ? int32(d.max - d.min) : 0;
        info.defaultNormalizedValue = valueNormalized = lente::toNorm(id, d.def); info.flags = ParameterInfo::kCanAutomate | (id == lente::P_SPEED || id == lente::P_STOPLEN ? ParameterInfo::kIsList : 0);
    }
    ParamValue toPlain(ParamValue n) const override { return lente::fromNorm(id_, n); }
    ParamValue toNormalized(ParamValue v) const override { return lente::toNorm(id_, v); }
    void toString(ParamValue n, String128 out) const override { if (notes()) { toHost(lente::kWowNotes[lente::wowNote(lente::fromNorm(id_, n))], out); return; } char b[64]; lente::formatParam(id_, lente::fromNorm(id_, n), b, sizeof b); toHost(b, out); }
    bool fromString(const TChar* text, ParamValue& n) const override {
        if (!text) return false;
        std::string typed = fromHost(text); char* const b = typed.data();
        auto& d = kParams[id_];
        if (auto* c = lente::choices(id_)) for (int i = 0; i <= int(d.max); ++i) if (same(b, c[i])) { n = lente::toNorm(id_, i); return true; }
        if (notes()) for (int i = 0; i < lente::kNumWowNotes; ++i) if (same(b, lente::kWowNotes[i])) { n = double(i) / (lente::kNumWowNotes - 1); return true; }
        for (char* c = b; *c; ++c) if (*c == ',') *c = '.';
        const char* s = b; while (*s == ' ' || *s == '+') ++s; double sign = 1;
        if (d.unit == lente::U_TILT) { if (same(s, "Neutral")) { n = lente::toNorm(id_, 0); return true; } if (starts(s, "Dark")) { s += 4; sign = -1; } else if (starts(s, "Bright")) s += 6; while (*s == ' ') ++s; }
        double v; if (!number(s, v)) return false;
        n = lente::toNorm(id_, std::min<double>(d.max, std::max<double>(d.min, sign * v))); return true;
    }
private:
    bool notes() const { return id_ == lente::P_WOWRATE && engine_.get(lente::P_WOWSYNC) > .5f; } // the knob then picks a note length
    int id_; const lente::Engine& engine_;
};

class LenteVst3;

class LenteView final : public CPluginView, public IPlugViewContentScaleSupport {
public:
    explicit LenteView(LenteVst3* owner); ~LenteView() override;
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override { return FIDStringsEqual(type, kWindowType) ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API attached(void* parent, FIDString type) override;
    tresult PLUGIN_API removed() override { window_.reset(); return CPluginView::removed(); }
    tresult PLUGIN_API onSize(ViewRect* r) override { if (!r) return kInvalidArgument; rect = *r; if (window_) window_->resize(r->getWidth(), r->getHeight()); return kResultTrue; }
    tresult PLUGIN_API canResize() override { return kResultTrue; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r) override { // keeps the proportions, following the side that moved more
        if (!r) return kInvalidArgument;
        const double kw = double(r->getWidth()) / W, kh = double(r->getHeight()) / H, now = double(rect.getWidth()) / W;
        size(*r, std::min(4., std::max(.6, std::fabs(kw - now) >= std::fabs(kh - now) ? kw : kh))); return kResultTrue;
    }
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor f) override {
#if SMTG_OS_MACOS
        return kResultFalse; // sizes are in points there
#endif
        if (!(f >= .5f && f <= 8.f)) return kInvalidArgument;
        told_ = true; if (std::fabs(f - scale_) > .001) rescale(f);
        return kResultTrue;
    }
    DELEGATE_REFCOUNT(CPluginView)
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override { QUERY_INTERFACE(iid, obj, IPlugViewContentScaleSupport::iid, IPlugViewContentScaleSupport) return CPluginView::queryInterface(iid, obj); }
private:
    static const int W = lente::View::kWidth, H = lente::View::kHeight;
    static void size(ViewRect& r, double k) { r.right = r.left + int32(W * k + .5); r.bottom = r.top + int32(H * k + .5); }
    void rescale(double f) {
        const double k = double(rect.getWidth()) / W * f / scale_; scale_ = f; ViewRect r = rect; size(r, k);
        if (plugFrame && isAttached()) plugFrame->resizeView(this, &r); else rect = r;
    }
    LenteVst3* owner_; std::unique_ptr<lente::Window> window_; double scale_ = 1; bool told_ = false;
};

class LenteVst3 final : public SingleComponentEffect, public lente::ViewHost {
public:
    static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new LenteVst3); }

    tresult PLUGIN_API initialize(FUnknown* context) override {
        tresult r = SingleComponentEffect::initialize(context); if (r != kResultOk) return r;
        addAudioInput(u"Stereo In", SpeakerArr::kStereo); addAudioOutput(u"Stereo Out", SpeakerArr::kStereo);
        for (int i = 0; i < kNumParams; ++i) parameters.addParameter(new SoundParam(i, engine_));
        parameters.addParameter(u"Bypass", nullptr, 1, 0, ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass, kBypassParam); processContextRequirements.needTempo().needProjectTimeMusic().needTimeSignature().needTransportState(); return kResultOk;
    }

    // -------------------------------------------------------- audio
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in, int32 numIn, SpeakerArrangement* out, int32 numOut) override {
        return numIn == 1 && numOut == 1 && in && out && in[0] == SpeakerArr::kStereo && out[0] == SpeakerArr::kStereo ? SingleComponentEffect::setBusArrangements(in, numIn, out, numOut) : kResultFalse;
    }
    tresult PLUGIN_API canProcessSampleSize(int32 s) override { return s == kSample32 ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API setupProcessing(ProcessSetup& s) override {
        if (s.symbolicSampleSize != kSample32 || !(s.sampleRate >= 8000 && s.sampleRate <= 768000)) return kResultFalse;
        return SingleComponentEffect::setupProcessing(s);
    }
    tresult PLUGIN_API setActive(TBool on) override { if (on) engine_.prepare(processSetup.sampleRate); return SingleComponentEffect::setActive(on); }
    tresult PLUGIN_API setProcessing(TBool) override { return kResultOk; }
    uint32 PLUGIN_API getLatencySamples() override { return uint32(lente::Engine::latencyFor(processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000)); }
    uint32 PLUGIN_API getTailSamples() override { return uint32(lente::Engine::tailSeconds() * processSetup.sampleRate); }

    tresult PLUGIN_API process(ProcessData& d) override {
        const lente::FlushDenormals quick;
        float *in[2] = {}, *out[2] = {};
        if (d.numInputs > 0 && d.inputs && d.inputs[0].numChannels >= 2 && d.inputs[0].channelBuffers32) for (int c = 0; c < 2; ++c) in[c] = d.inputs[0].channelBuffers32[c];
        if (d.numOutputs > 0 && d.outputs && d.outputs[0].numChannels >= 2 && d.outputs[0].channelBuffers32) for (int c = 0; c < 2; ++c) out[c] = d.outputs[0].channelBuffers32[c];
        if (auto* c = d.processContext) { // what the host says about the song
            const auto has = [c](uint32 f) { return (c->state & f) != 0; }; const double bpm = has(ProcessContext::kTempoValid) ? c->tempo : 0;
            engine_.setTempo(bpm, bpm > 0 && has(ProcessContext::kPlaying) && has(ProcessContext::kProjectTimeMusicValid) ? c->projectTimeMusic : -1e9, has(ProcessContext::kTimeSigValid) && c->timeSigDenominator > 0 ? c->timeSigNumerator * 4. / c->timeSigDenominator : 4);
        }
        // Automation is followed in steps of 64 samples; the engine smooths what is left.
        auto* changes = d.inputParameterChanges; const int32 queues = changes ? changes->getParameterCount() : 0;
        int32 at = 0;
        do {
            const int32 end = queues ? std::min(d.numSamples, at + 64) : d.numSamples;
            for (int32 q = 0; q < queues; ++q) if (auto* queue = changes->getParameterData(q)) {
                ParamValue v = 0, best = 0; int32 off; bool any = false;
                for (int32 p = 0, n = queue->getPointCount(); p < n; ++p) if (queue->getPoint(p, off, v) == kResultOk && (off < end || end >= d.numSamples)) { best = v; any = true; }
                if (any) apply(queue->getParameterId(), best);
            }
            if (in[0] && in[1] && out[0] && out[1] && end > at) engine_.process(in[0] + at, in[1] + at, out[0] + at, out[1] + at, end - at);
            at = end;
        } while (at < d.numSamples);
        if (d.numOutputs > 0 && d.outputs) {
            if (!(in[0] && in[1])) for (float* o : out) if (o) std::memset(o, 0, size_t(d.numSamples) * 4);
            lente::Snapshot s; engine_.snapshot(s); d.outputs[0].silenceFlags = s.awake ? 0 : 3;
        }
        return kResultOk;
    }

    // -------------------------------------------------------- parameters and saved state
    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue v) override {
        tresult r = SingleComponentEffect::setParamNormalized(id, v); if (r == kResultOk) apply(id, v);
        return r;
    }
    tresult PLUGIN_API getState(IBStream* s) override {
        if (!s) return kInvalidArgument;
        uint32 w[kNumParams + 4] = {kStateMagic, uint32(kNumParams)}; for (int i = 0; i < kNumParams; ++i) { const float v = engine_.get(i); std::memcpy(&w[2 + i], &v, 4); }
        w[kNumParams + 2] = engine_.bypass(); w[kNumParams + 3] = uint32(preset_.load());
        int32 done = 0; return s->write(w, sizeof w, &done) == kResultOk && done == int32(sizeof w) ? kResultOk : kResultFalse;
    }
    tresult PLUGIN_API setState(IBStream* s) override {
        if (!s) return kInvalidArgument;
        uint32 head[2]; int32 n = 0; if (s->read(head, 8, &n) != kResultOk || n != 8 || head[0] != kStateMagic || head[1] < 1 || head[1] > 1000) return kResultFalse;
        std::vector<uint32> w(head[1] + 2); const int32 size = int32(w.size() * 4); if (s->read(w.data(), size, &n) != kResultOk || n != size) return kResultFalse;
        for (int i = 0; i < kNumParams; ++i) { float v = kParams[i].def; if (uint32(i) < head[1]) std::memcpy(&v, &w[size_t(i)], 4); engine_.set(i, v); }
        engine_.setBypass(w[head[1]] != 0); const int p = int(w[head[1] + 1]); preset_ = p >= 0 && p < kNumPresets ? p : -1; showEngine(); return kResultOk;
    }
    tresult PLUGIN_API setComponentState(IBStream*) override { showEngine(); return kResultOk; } // one object: setState already did it
    IPlugView* PLUGIN_API createView(FIDString name) override { return FIDStringsEqual(name, ViewType::kEditor) ? new LenteView(this) : nullptr; }

    // -------------------------------------------------------- the window
    float viewGet(int id) override { return engine_.get(id); }
    void viewBegin(int id) override { beginEdit(ParamID(id)); }
    void viewSet(int id, float v) override { v = lente::clampParam(id, v); const double n = lente::toNorm(id, v); setParamNormalized(ParamID(id), n); performEdit(ParamID(id), n); }
    void viewEnd(int id) override { endEdit(ParamID(id)); }
    int viewPreset() override { return preset_; }
    void viewLoadPreset(int n) override {
        for (int i = 0; i < kNumParams; ++i) if (!lente::keptByPresets(i)) { viewBegin(i); viewSet(i, kPresets[n].v[i]); viewEnd(i); }
        preset_ = n; setDirty(true);
    }
    void viewSnapshot(lente::Snapshot& s) override { engine_.snapshot(s); }
    std::string viewUpdate() override { return lente::updates::newer(); }
    void viewSkipUpdate() override { lente::updates::skip(); }
    void viewOpenDownload() override { lente::updates::openDownload(); }
    bool viewChecksOn() override { return lente::updates::on(); }
    void viewSetChecks(bool on) override { lente::updates::setOn(on); }
    const char* viewVersion() override { return LENTE_VERSION; }

    OBJ_METHODS(LenteVst3, SingleComponentEffect)
    REFCOUNT_METHODS(SingleComponentEffect)

private:
    void apply(ParamID id, ParamValue v) { if (id < ParamID(kNumParams)) engine_.set(int(id), lente::fromNorm(int(id), v)); else if (id == kBypassParam) engine_.setBypass(v >= .5); }
    void showEngine() {
        for (int i = 0; i < kNumParams; ++i) SingleComponentEffect::setParamNormalized(ParamID(i), lente::toNorm(i, engine_.get(i)));
        SingleComponentEffect::setParamNormalized(kBypassParam, engine_.bypass());
    }
    lente::Engine engine_; std::atomic<int> preset_{0};
};

LenteView::LenteView(LenteVst3* owner) : owner_(owner) { owner_->addRef(); size(rect, 1); }
LenteView::~LenteView() { window_.reset(); owner_->release(); }
tresult PLUGIN_API LenteView::attached(void* parent, FIDString type) {
    if (isPlatformTypeSupported(type) != kResultTrue || !parent) return kResultFalse;
    CPluginView::attached(parent, type);
    if (!told_) { const double f = lente::Window::scaleOf(parent); if (std::fabs(f - scale_) > .001) rescale(f); } // the host did not mention screen scaling
    window_.reset(lente::Window::create(parent, rect.getWidth(), rect.getHeight(), *owner_, plugFrame));
    if (window_) { lente::updates::look(); return kResultTrue; }
    CPluginView::removed(); return kResultFalse;
}

} // namespace

#define LENTE_MAKER "internetadraugi" // plain letters only: some music apps garble others
BEGIN_FACTORY_DEF(LENTE_MAKER, "", "")
    // The installers find older copies by this ID inside the file: see win/tidy.cpp and linux/install.sh, which the tests try on every build.
    { TUID id = INLINE_UID_FROM_FUID(kLenteUID); static PClassInfo2 lente(id, PClassInfo::kManyInstances, kVstAudioEffectClass, "Lente", 0, "Fx|Distortion|Modulation", LENTE_MAKER, LENTE_VERSION, kVstVersionString); gPluginFactory->registerClass(&lente, LenteVst3::create); }
END_FACTORY
