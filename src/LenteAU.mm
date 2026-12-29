// Lente: Audio Unit v2 effect, written straight against the AudioToolbox plug-in interface.
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <Cocoa/Cocoa.h>
#import <IOSurface/IOSurfaceObjC.h>
#import <QuartzCore/QuartzCore.h>
#include <memory>
#include <os/lock.h>
#include "../ui/LenteView.h"
#include "Version.h"
#if defined(__SSE__)
#include <xmmintrin.h>
#endif

using namespace lente;

// Lente's own properties, between the plug-in and its window
enum : AudioUnitPropertyID { kLenteProp_Snapshot = 64001 };
struct UiSnapshot { Snapshot s; SInt32 preset; };

@interface LenteViewFactory_22 : NSObject <AUCocoaUIBase>
@end

namespace {

struct Listener { AudioUnitPropertyID id; AudioUnitPropertyListenerProc proc; void* user; };
struct Notify { AURenderCallback proc; void* user; };

struct Plug {
    AudioComponentPlugInInterface iface;       // must be first: the host holds a pointer to this
    AudioUnit self = nullptr;
    Engine engine;
    double sampleRate = 44100;
    UInt32 channels[2] = {2, 2};               // in, out
    UInt32 maxFrames = 1156;
    bool initialized = false;
    AUPreset present{0, nullptr};
    AudioUnitConnection source{}; AURenderCallbackStruct callback{};
    HostCallbackInfo host{};
    OSStatus lastRenderError = noErr;
    UInt32 offline = 0;
    CFStringRef context = nullptr;
    std::vector<float> in[2], own[2];
    os_unfair_lock lock = OS_UNFAIR_LOCK_INIT; // guards the two lists below, held only for copies
    std::vector<Listener> listeners;
    std::vector<Notify> notifies, notifyNow;   // notifyNow: the render thread's copy
};
Plug* P(void* p) { return static_cast<Plug*>(p); }

const AUPreset* factoryPresets() {
    static AUPreset* list = [] { AUPreset* a = new AUPreset[kNumPresets]; for (int i = 0; i < kNumPresets; ++i) a[i] = {i, CFStringCreateWithCString(nullptr, kPresets[i].name, kCFStringEncodingUTF8)}; return a; }();
    return list;
}
void setPresent(Plug* u, SInt32 number, CFStringRef name) {
    if (name) CFRetain(name);
    if (u->present.presetName) CFRelease(u->present.presetName);
    u->present = {number, name};
}
void changed(Plug* u, AudioUnitPropertyID id, AudioUnitScope scope = kAudioUnitScope_Global) {
    os_unfair_lock_lock(&u->lock); auto copy = u->listeners; os_unfair_lock_unlock(&u->lock);
    for (auto& l : copy) if (l.id == id) l.proc(l.user, u->self, id, scope, 0);
}
AudioStreamBasicDescription format(double sr, UInt32 channels) {
    AudioStreamBasicDescription f{};
    f.mSampleRate = sr; f.mFormatID = kAudioFormatLinearPCM; f.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
    f.mBytesPerPacket = f.mBytesPerFrame = 4; f.mFramesPerPacket = 1; f.mChannelsPerFrame = channels; f.mBitsPerChannel = 32;
    return f;
}
bool possible(UInt32 in, UInt32 out) { return (in == 1 || in == 2) && (out == 2 || out == in); } // mono, stereo, mono to stereo

// ------------------------------------------------------------ saved state: the same as in 1.0
// "data" holds big-endian words: scope, element, count, then count pairs of parameter number and value.
CFPropertyListRef copyState(Plug* u) {
    AudioComponentDescription d{}; AudioComponentGetDescription(AudioComponentInstanceGetComponent(u->self), &d);
    std::vector<UInt32> w = {0, 0, CFSwapInt32HostToBig(kNumParams)};
    for (int i = 0; i < kNumParams; ++i) { const float v = u->engine.get(i); UInt32 bits; memcpy(&bits, &v, 4); w.push_back(CFSwapInt32HostToBig(UInt32(i))); w.push_back(CFSwapInt32HostToBig(bits)); }
    NSDictionary* state = @{
        @kAUPresetVersionKey: @0, @kAUPresetTypeKey: @(d.componentType), @kAUPresetSubtypeKey: @(d.componentSubType), @kAUPresetManufacturerKey: @(d.componentManufacturer),
        @kAUPresetNameKey: u->present.presetName ? (__bridge NSString*)u->present.presetName : @"Untitled", @"preset-number": @(u->present.presetNumber),
        @kAUPresetDataKey: [NSData dataWithBytes:w.data() length:w.size() * 4] };
    return CFBridgingRetain(state);
}
OSStatus restoreState(Plug* u, CFPropertyListRef plist) {
    NSDictionary* s = (__bridge id)plist; if (![s isKindOfClass:[NSDictionary class]]) return kAudioUnitErr_InvalidPropertyValue;
    AudioComponentDescription d{}; AudioComponentGetDescription(AudioComponentInstanceGetComponent(u->self), &d);
    NSNumber *sub = s[@kAUPresetSubtypeKey], *man = s[@kAUPresetManufacturerKey];
    if (![sub isKindOfClass:[NSNumber class]] || ![man isKindOfClass:[NSNumber class]] || sub.unsignedIntValue != d.componentSubType || man.unsignedIntValue != d.componentManufacturer) return kAudioUnitErr_InvalidPropertyValue;
    NSData* data = s[@kAUPresetDataKey]; if (![data isKindOfClass:[NSData class]] || data.length < 12) return kAudioUnitErr_InvalidPropertyValue;
    auto word = [&](size_t i) { UInt32 v; memcpy(&v, static_cast<const char*>(data.bytes) + 4 * i, 4); return CFSwapInt32BigToHost(v); };
    const UInt32 count = word(2); if (count > 4096 || data.length < 12 + size_t(count) * 8) return kAudioUnitErr_InvalidPropertyValue;
    float v[kNumParams]; for (int i = 0; i < kNumParams; ++i) v[i] = kParams[i].def;
    for (UInt32 k = 0; k < count; ++k) { const UInt32 id = word(3 + 2 * k), bits = word(4 + 2 * k); if (id < kNumParams) memcpy(&v[id], &bits, 4); }
    for (int i = 0; i < kNumParams; ++i) u->engine.set(i, v[i]);
    NSString* name = s[@kAUPresetNameKey]; NSNumber* number = s[@"preset-number"]; SInt32 n = [number isKindOfClass:[NSNumber class]] ? number.intValue : -1; if (n < 0 || n >= kNumPresets) n = -1;
    setPresent(u, n, [name isKindOfClass:[NSString class]] ? (__bridge CFStringRef)name : CFSTR("Untitled")); changed(u, kAudioUnitProperty_PresentPreset); return noErr;
}

// ------------------------------------------------------------ properties
OSStatus propertyInfo(void*, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, UInt32* outSize, Boolean* outWritable) {
    UInt32 size = 0; Boolean w = false; const bool global = scope == kAudioUnitScope_Global, input = scope == kAudioUnitScope_Input, output = scope == kAudioUnitScope_Output;
    if (scope > kAudioUnitScope_Note && scope != kAudioUnitScope_Layer && scope != kAudioUnitScope_LayerItem) return kAudioUnitErr_InvalidScope;
    if (id != kAudioUnitProperty_ParameterInfo && id != kAudioUnitProperty_ParameterValueStrings && el != 0) return kAudioUnitErr_InvalidElement;
    bool needsGlobal = true;
    switch (id) {
        case kAudioUnitProperty_SampleRate: size = sizeof(Float64); w = true; needsGlobal = false; break;
        case kAudioUnitProperty_StreamFormat: size = sizeof(AudioStreamBasicDescription); w = true; needsGlobal = false; break;
        case kAudioUnitProperty_ParameterList: size = global ? kNumParams * sizeof(AudioUnitParameterID) : 0; needsGlobal = false; break;
        case kAudioUnitProperty_ElementCount: size = sizeof(UInt32); needsGlobal = false; break;
        case kAudioUnitProperty_MakeConnection: if (!input && !global) return kAudioUnitErr_InvalidScope; size = sizeof(AudioUnitConnection); w = true; needsGlobal = false; break;
        case kAudioUnitProperty_SetRenderCallback: if (!input && !global) return kAudioUnitErr_InvalidScope; size = sizeof(AURenderCallbackStruct); w = true; needsGlobal = false; break;
        case kAudioUnitProperty_ParameterInfo: if (global && el >= kNumParams) return kAudioUnitErr_InvalidParameter; size = sizeof(AudioUnitParameterInfo); break;
        case kAudioUnitProperty_ParameterValueStrings: if (global && el >= kNumParams) return kAudioUnitErr_InvalidParameter; if (global && !choices(int(el))) return kAudioUnitErr_InvalidProperty; size = sizeof(CFArrayRef); break;
        case kAudioUnitProperty_ParameterStringFromValue: size = sizeof(AudioUnitParameterStringFromValue); break;
        case kAudioUnitProperty_ClassInfo: size = sizeof(CFPropertyListRef); w = true; break;
        case kAudioUnitProperty_Latency: case kAudioUnitProperty_TailTime: size = sizeof(Float64); break;
        case kAudioUnitProperty_SupportedNumChannels: size = 3 * sizeof(AUChannelInfo); break;
        case kAudioUnitProperty_MaximumFramesPerSlice: size = sizeof(UInt32); w = true; break;
        case kAudioUnitProperty_LastRenderError: size = sizeof(OSStatus); break;
        case kAudioUnitProperty_FactoryPresets: size = sizeof(CFArrayRef); break;
        case kAudioUnitProperty_PresentPreset: size = sizeof(AUPreset); w = true; break;
        case kAudioUnitProperty_HostCallbacks: size = sizeof(HostCallbackInfo); w = true; break;
        case kAudioUnitProperty_ContextName: size = sizeof(CFStringRef); w = true; break;
        case kAudioUnitProperty_BypassEffect: case kAudioUnitProperty_OfflineRender: case kAudioUnitProperty_InPlaceProcessing: size = sizeof(UInt32); w = true; break;
        case kAudioUnitProperty_CocoaUI: size = sizeof(AudioUnitCocoaViewInfo); break;
        case kLenteProp_Snapshot: size = sizeof(UiSnapshot); break;
        default: return kAudioUnitErr_InvalidProperty;
    }
    if (needsGlobal ? !global : !(global || input || output) && id != kAudioUnitProperty_ParameterList && id != kAudioUnitProperty_ElementCount) return kAudioUnitErr_InvalidScope;
    if (outSize) *outSize = size;
    if (outWritable) *outWritable = w;
    return noErr;
}

void describeParam(int i, AudioUnitParameterInfo& p) {
    static CFStringRef names[kNumParams]; static dispatch_once_t once;
    dispatch_once(&once, ^{ for (int k = 0; k < kNumParams; ++k) names[k] = CFStringCreateWithCString(nullptr, kParams[k].name, kCFStringEncodingUTF8); });
    const ParamDef& d = kParams[i]; p = {}; strlcpy(p.name, d.name, sizeof p.name); p.cfNameString = names[i]; p.minValue = d.min; p.maxValue = d.max; p.defaultValue = d.def;
    p.flags = kAudioUnitParameterFlag_IsReadable | kAudioUnitParameterFlag_IsWritable | kAudioUnitParameterFlag_HasCFNameString;
    if (d.unit != U_CHOICE) p.flags |= kAudioUnitParameterFlag_IsHighResolution | kAudioUnitParameterFlag_ValuesHaveStrings;
    if (d.unit == U_HZ) p.flags |= kAudioUnitParameterFlag_DisplayLogarithmic;
    p.unit = d.unit == U_TILT ? kAudioUnitParameterUnit_Generic : i == P_STOP || i == P_WOWSYNC ? kAudioUnitParameterUnit_Boolean : d.unit == U_CHOICE ? kAudioUnitParameterUnit_Indexed : d.unit == U_PERCENT ? kAudioUnitParameterUnit_Percent : d.unit == U_HZ ? kAudioUnitParameterUnit_Hertz : kAudioUnitParameterUnit_Decibels;
}

OSStatus getProperty(void* self, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, void* out, UInt32* ioSize) {
    Plug* u = P(self); UInt32 need = 0; Boolean w; OSStatus err = propertyInfo(self, id, scope, el, &need, &w); if (err) return err;
    if (!ioSize) return kAudio_ParamError;
    if (!out) { *ioSize = need; return noErr; }
    if (id == kAudioUnitProperty_MakeConnection || id == kAudioUnitProperty_SetRenderCallback) return kAudioUnitErr_InvalidProperty; // only to be set
    if (*ioSize < need) return kAudioUnitErr_InvalidPropertyValue;
    *ioSize = need;
    @autoreleasepool { switch (id) {
        case kAudioUnitProperty_ClassInfo: *(CFPropertyListRef*)out = copyState(u); break;
        case kAudioUnitProperty_SampleRate: *(Float64*)out = u->sampleRate; break;
        case kAudioUnitProperty_StreamFormat: *(AudioStreamBasicDescription*)out = format(u->sampleRate, u->channels[scope == kAudioUnitScope_Input ? 0 : 1]); break;
        case kAudioUnitProperty_ParameterList: for (UInt32 i = 0; i < need / sizeof(AudioUnitParameterID); ++i) ((AudioUnitParameterID*)out)[i] = i; break;
        case kAudioUnitProperty_ParameterInfo: describeParam(int(el), *(AudioUnitParameterInfo*)out); break;
        case kAudioUnitProperty_ParameterValueStrings: { NSMutableArray* a = [NSMutableArray array]; for (int i = 0; i <= int(kParams[el].max); ++i) [a addObject:@(choices(int(el))[i])]; *(CFArrayRef*)out = (CFArrayRef)CFBridgingRetain(a); break; }
        case kAudioUnitProperty_ParameterStringFromValue: {
            auto* q = (AudioUnitParameterStringFromValue*)out; if (q->inParamID >= kNumParams) return kAudioUnitErr_InvalidParameter;
            char b[64]; const float v = q->inValue ? *q->inValue : u->engine.get(int(q->inParamID));
            if (q->inParamID == P_WOWRATE && u->engine.get(P_WOWSYNC) > .5f) snprintf(b, sizeof b, "%s", kWowNotes[wowNote(clampParam(P_WOWRATE, v))]); else formatParam(int(q->inParamID), v, b, sizeof b); q->outString = CFStringCreateWithCString(nullptr, b, kCFStringEncodingUTF8); break; }
        case kAudioUnitProperty_ElementCount: *(UInt32*)out = scope <= kAudioUnitScope_Output ? 1 : 0; break;
        case kAudioUnitProperty_Latency: *(Float64*)out = Engine::latencyFor(u->sampleRate) / u->sampleRate; break;
        case kAudioUnitProperty_TailTime: *(Float64*)out = Engine::tailSeconds(); break;
        case kAudioUnitProperty_SupportedNumChannels: { auto* c = (AUChannelInfo*)out; c[0] = {1, 1}; c[1] = {2, 2}; c[2] = {1, 2}; break; }
        case kAudioUnitProperty_MaximumFramesPerSlice: *(UInt32*)out = u->maxFrames; break;
        case kAudioUnitProperty_LastRenderError: *(OSStatus*)out = u->lastRenderError; u->lastRenderError = noErr; break;
        case kAudioUnitProperty_FactoryPresets: { CFMutableArrayRef a = CFArrayCreateMutable(nullptr, kNumPresets, nullptr); for (int i = 0; i < kNumPresets; ++i) CFArrayAppendValue(a, &factoryPresets()[i]); *(CFArrayRef*)out = a; break; }
        case kAudioUnitProperty_PresentPreset: *(AUPreset*)out = u->present; if (u->present.presetName) CFRetain(u->present.presetName); break;
        case kAudioUnitProperty_HostCallbacks: *(HostCallbackInfo*)out = u->host; break;
        case kAudioUnitProperty_ContextName: *(CFStringRef*)out = u->context; if (u->context) CFRetain(u->context); break;
        case kAudioUnitProperty_BypassEffect: *(UInt32*)out = u->engine.bypass(); break;
        case kAudioUnitProperty_OfflineRender: *(UInt32*)out = u->offline; break;
        case kAudioUnitProperty_InPlaceProcessing: *(UInt32*)out = 0; break;
        case kAudioUnitProperty_CocoaUI: { auto* v = (AudioUnitCocoaViewInfo*)out; v->mCocoaAUViewBundleLocation = (CFURLRef)CFBridgingRetain([NSBundle bundleForClass:[LenteViewFactory_22 class]].bundleURL); v->mCocoaAUViewClass[0] = CFSTR("LenteViewFactory_22"); break; }
        case kLenteProp_Snapshot: { auto* s = (UiSnapshot*)out; u->engine.snapshot(s->s); s->preset = u->present.presetNumber; break; }
        default: return kAudioUnitErr_InvalidProperty;
    } }
    return noErr;
}

OSStatus setProperty(void* self, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, const void* in, UInt32 size) {
    Plug* u = P(self); UInt32 need = 0; Boolean w = false; OSStatus err = propertyInfo(self, id, scope, el, &need, &w); if (err) return err;
    if (!w) return kAudioUnitErr_PropertyNotWritable;
    if (id == kAudioUnitProperty_HostCallbacks) { u->host = {}; if (in) memcpy(&u->host, in, std::min<size_t>(size, sizeof u->host)); return noErr; } // hosts may pass an older, shorter struct
    if (id == kAudioUnitProperty_MakeConnection) { u->source = {}; if (in && size >= need) { u->source = *(const AudioUnitConnection*)in; u->callback = {}; } return noErr; }
    if (id == kAudioUnitProperty_SetRenderCallback) { u->callback = {}; if (in && size >= need) { u->callback = *(const AURenderCallbackStruct*)in; u->source = {}; } return noErr; }
    if (!in || size < need) return kAudioUnitErr_InvalidPropertyValue;
    @autoreleasepool { switch (id) {
        case kAudioUnitProperty_ClassInfo: return restoreState(u, *(const CFPropertyListRef*)in);
        case kAudioUnitProperty_SampleRate: case kAudioUnitProperty_StreamFormat: {
            const int side = scope == kAudioUnitScope_Input ? 0 : 1; double sr; UInt32 ch = u->channels[side];
            if (id == kAudioUnitProperty_SampleRate) sr = *(const Float64*)in;
            else {
                auto& f = *(const AudioStreamBasicDescription*)in; sr = f.mSampleRate; ch = f.mChannelsPerFrame;
                if (f.mFormatID != kAudioFormatLinearPCM || ch < 1 || ch > 2 || f.mBitsPerChannel != 32 || !(f.mFormatFlags & kAudioFormatFlagIsFloat) || !(f.mFormatFlags & kAudioFormatFlagIsNonInterleaved) || (f.mFormatFlags & kAudioFormatFlagIsBigEndian)) return kAudioUnitErr_FormatNotSupported;
            }
            if (!(sr >= 8000 && sr <= 768000)) return kAudioUnitErr_FormatNotSupported;
            if (sr == u->sampleRate && ch == u->channels[side]) return noErr;
            if (u->initialized) return kAudioUnitErr_Initialized;
            const bool rate = sr != u->sampleRate; u->sampleRate = sr; u->channels[side] = ch;
            changed(u, kAudioUnitProperty_StreamFormat, side ? kAudioUnitScope_Output : kAudioUnitScope_Input);
            if (rate) { changed(u, kAudioUnitProperty_StreamFormat, side ? kAudioUnitScope_Input : kAudioUnitScope_Output); changed(u, kAudioUnitProperty_SampleRate, scope); changed(u, kAudioUnitProperty_Latency); }
            return noErr; }
        case kAudioUnitProperty_MaximumFramesPerSlice: if (u->initialized) return kAudioUnitErr_Initialized; u->maxFrames = *(const UInt32*)in; changed(u, id); return noErr;
        case kAudioUnitProperty_PresentPreset: {
            auto& p = *(const AUPreset*)in;
            if (p.presetNumber >= 0) { if (p.presetNumber >= kNumPresets) return kAudioUnitErr_InvalidPropertyValue; for (int i = 0; i < kNumParams; ++i) if (!keptByPresets(i)) u->engine.set(i, kPresets[p.presetNumber].v[i]); setPresent(u, p.presetNumber, factoryPresets()[p.presetNumber].presetName); }
            else { if (!p.presetName) return kAudioUnitErr_InvalidPropertyValue; setPresent(u, p.presetNumber, p.presetName); }
            changed(u, id); return noErr; }
        case kAudioUnitProperty_ContextName: { CFStringRef s = *(const CFStringRef*)in; if (s) CFRetain(s); if (u->context) CFRelease(u->context); u->context = s; return noErr; }
        case kAudioUnitProperty_BypassEffect: u->engine.setBypass(*(const UInt32*)in != 0); changed(u, id); return noErr;
        case kAudioUnitProperty_OfflineRender: u->offline = *(const UInt32*)in; return noErr;
        case kAudioUnitProperty_InPlaceProcessing: return noErr;
        default: return kAudioUnitErr_InvalidProperty;
    } }
}

OSStatus addListener(void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc, void* user) { Plug* u = P(self); os_unfair_lock_lock(&u->lock); u->listeners.push_back({id, proc, user}); os_unfair_lock_unlock(&u->lock); return noErr; }
template <class L, class F> void removeIf(Plug* u, L& list, F match) { os_unfair_lock_lock(&u->lock); list.erase(std::remove_if(list.begin(), list.end(), match), list.end()); os_unfair_lock_unlock(&u->lock); }
OSStatus removeListenerUser(void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc, void* user) { removeIf(P(self), P(self)->listeners, [&](const Listener& x) { return x.id == id && x.proc == proc && x.user == user; }); return noErr; }
OSStatus removeListener(void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc) { removeIf(P(self), P(self)->listeners, [&](const Listener& x) { return x.id == id && x.proc == proc; }); return noErr; }
OSStatus addNotify(void* self, AURenderCallback proc, void* user) { Plug* u = P(self); os_unfair_lock_lock(&u->lock); if (u->notifies.size() < 32) u->notifies.push_back({proc, user}); os_unfair_lock_unlock(&u->lock); return noErr; }
OSStatus removeNotify(void* self, AURenderCallback proc, void* user) { removeIf(P(self), P(self)->notifies, [&](const Notify& x) { return x.proc == proc && x.user == user; }); return noErr; }

// ------------------------------------------------------------ parameters
OSStatus getParameter(void* self, AudioUnitParameterID id, AudioUnitScope scope, AudioUnitElement el, AudioUnitParameterValue* out) {
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    if (el != 0) return kAudioUnitErr_InvalidElement;
    if (id >= kNumParams) return kAudioUnitErr_InvalidParameter;
    if (!out) return kAudio_ParamError;
    *out = P(self)->engine.get(int(id)); return noErr;
}
OSStatus setParameter(void* self, AudioUnitParameterID id, AudioUnitScope scope, AudioUnitElement el, AudioUnitParameterValue v, UInt32) {
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    if (el != 0) return kAudioUnitErr_InvalidElement;
    if (id >= kNumParams) return kAudioUnitErr_InvalidParameter;
    P(self)->engine.set(int(id), v); return noErr;
}
OSStatus scheduleParameters(void* self, const AudioUnitParameterEvent* ev, UInt32 n) {
    for (UInt32 i = 0; i < n; ++i) { const auto& e = ev[i]; if (OSStatus err = setParameter(self, e.parameter, e.scope, e.element, e.eventType == kParameterEvent_Immediate ? e.eventValues.immediate.value : e.eventValues.ramp.endValue, 0)) return err; }
    return noErr;
}

// ------------------------------------------------------------ life cycle and audio
OSStatus initialize(void* self) {
    Plug* u = P(self); if (u->initialized) return noErr;
    if (!possible(u->channels[0], u->channels[1])) return kAudioUnitErr_FormatNotSupported;
    u->engine.prepare(u->sampleRate); for (int c = 0; c < 2; ++c) { u->in[c].assign(u->maxFrames, 0.f); u->own[c].assign(u->maxFrames, 0.f); }
    u->initialized = true; return noErr;
}
OSStatus uninitialize(void* self) { P(self)->initialized = false; return noErr; }
OSStatus resetUnit(void* self, AudioUnitScope, AudioUnitElement) { Plug* u = P(self); if (u->initialized) u->engine.reset(); return noErr; }

struct TwoBuffers { UInt32 count; AudioBuffer b[2]; }; // an AudioBufferList with room for two

void askTempo(Plug* u) { // what the host says about the song, if it says anything
    const auto& h = u->host; Float64 beat = 0, tempo = 0, down = 0; Float32 num = 0; UInt32 den = 0, delta = 0; double bar = 4; bool playing = false;
    if (h.beatAndTempoProc && h.beatAndTempoProc(h.hostUserData, &beat, &tempo) != noErr) { beat = -1e9; tempo = 0; }
    if (h.transportStateProc) { Boolean on = false, moved = false, loop = false; Float64 at = 0, a = 0, b = 0; playing = h.transportStateProc(h.hostUserData, &on, &moved, &at, &loop, &a, &b) == noErr && on; }
    if (h.musicalTimeLocationProc && h.musicalTimeLocationProc(h.hostUserData, &delta, &num, &den, &down) == noErr && num > 0 && den > 0) bar = num * 4. / den;
    u->engine.setTempo(tempo, playing && h.beatAndTempoProc ? beat : -1e9, bar);
}

OSStatus render(void* self, AudioUnitRenderActionFlags* ioFlags, const AudioTimeStamp* ts, UInt32 bus, UInt32 frames, AudioBufferList* io) {
    Plug* u = P(self);
    if (!u->initialized) return kAudioUnitErr_Uninitialized;
    if (bus != 0) return kAudioUnitErr_InvalidElement;
    if (!io || !ts) return kAudio_ParamError;
    if (frames > u->maxFrames) return u->lastRenderError = kAudioUnitErr_TooManyFramesToProcess;
    const UInt32 nin = u->channels[0], nout = u->channels[1]; if (io->mNumberBuffers != nout) return u->lastRenderError = kAudioUnitErr_FormatNotSupported;
    const AudioUnitRenderActionFlags flags = ioFlags ? *ioFlags : 0;
    os_unfair_lock_lock(&u->lock); u->notifyNow.assign(u->notifies.begin(), u->notifies.end()); os_unfair_lock_unlock(&u->lock);
    for (auto& n : u->notifyNow) { AudioUnitRenderActionFlags f = flags | kAudioUnitRenderAction_PreRender; n.proc(n.user, &f, ts, bus, frames, io); }

    TwoBuffers list{nin, {}}; for (UInt32 c = 0; c < nin; ++c) list.b[c] = {1, frames * 4, u->in[c].data()};
    auto* pull = reinterpret_cast<AudioBufferList*>(&list); AudioUnitRenderActionFlags f = 0; OSStatus err = noErr;
    if (u->callback.inputProc) err = u->callback.inputProc(u->callback.inputProcRefCon, &f, ts, 0, frames, pull);
    else if (u->source.sourceAudioUnit) err = AudioUnitRender(u->source.sourceAudioUnit, &f, ts, u->source.sourceOutputNumber, frames, pull);
    else err = kAudioUnitErr_NoConnection;
    if (!err) {
        float *in[2], *out[2];
        for (UInt32 c = 0; c < 2; ++c) { const UInt32 k = std::min(c, nin - 1); in[c] = static_cast<float*>(list.b[k].mData); if (!in[c] || (f & kAudioUnitRenderAction_OutputIsSilence)) { in[c] = u->in[k].data(); std::fill_n(in[c], frames, 0.f); } }
        for (UInt32 c = 0; c < 2; ++c) { out[c] = u->own[c].data(); if (c < nout) { auto& b = io->mBuffers[c]; if (b.mData) out[c] = static_cast<float*>(b.mData); else b.mData = out[c]; b.mNumberChannels = 1; b.mDataByteSize = frames * 4; } }
#if defined(__SSE__)
        const unsigned fp = _mm_getcsr(); _mm_setcsr(fp | 0x8040); // treat vanishingly small numbers as zero
#elif defined(__aarch64__)
        uint64_t fp; __asm__ volatile("mrs %0, fpcr" : "=r"(fp)); __asm__ volatile("msr fpcr, %0" :: "r"(fp | (1ull << 24)));
#endif
        askTempo(u); u->engine.process(in[0], in[1], out[0], out[1], int(frames));
#if defined(__SSE__)
        _mm_setcsr(fp);
#elif defined(__aarch64__)
        __asm__ volatile("msr fpcr, %0" :: "r"(fp));
#endif
        if (ioFlags) *ioFlags &= ~AudioUnitRenderActionFlags(kAudioUnitRenderAction_OutputIsSilence);
    } else u->lastRenderError = err;
    for (auto& n : u->notifyNow) { AudioUnitRenderActionFlags g = flags | kAudioUnitRenderAction_PostRender; if (err) g |= kAudioUnitRenderAction_PostRenderError; n.proc(n.user, &g, ts, bus, frames, io); }
    return err;
}

OSStatus openUnit(void* self, AudioComponentInstance inst) { Plug* u = P(self); u->self = inst; u->notifyNow.reserve(32); setPresent(u, 0, factoryPresets()[0].presetName); return noErr; }
OSStatus closeUnit(void* self) { Plug* u = P(self); if (u->present.presetName) CFRelease(u->present.presetName); if (u->context) CFRelease(u->context); delete u; return noErr; }

AudioComponentMethod lookup(SInt16 sel) {
    #define M(f) reinterpret_cast<AudioComponentMethod>(reinterpret_cast<void*>(f))
    switch (sel) {
        case kAudioUnitInitializeSelect: return M(initialize);
        case kAudioUnitUninitializeSelect: return M(uninitialize);
        case kAudioUnitGetPropertyInfoSelect: return M(propertyInfo);
        case kAudioUnitGetPropertySelect: return M(getProperty);
        case kAudioUnitSetPropertySelect: return M(setProperty);
        case kAudioUnitAddPropertyListenerSelect: return M(addListener);
        case kAudioUnitRemovePropertyListenerSelect: return M(removeListener);
        case kAudioUnitRemovePropertyListenerWithUserDataSelect: return M(removeListenerUser);
        case kAudioUnitAddRenderNotifySelect: return M(addNotify);
        case kAudioUnitRemoveRenderNotifySelect: return M(removeNotify);
        case kAudioUnitGetParameterSelect: return M(getParameter);
        case kAudioUnitSetParameterSelect: return M(setParameter);
        case kAudioUnitScheduleParametersSelect: return M(scheduleParameters);
        case kAudioUnitRenderSelect: return M(render);
        case kAudioUnitResetSelect: return M(resetUnit);
        default: return nullptr;
    }
    #undef M
}
} // namespace

extern "C" __attribute__((visibility("default"))) void* LenteFactory(const AudioComponentDescription*) {
    Plug* u = new (std::nothrow) Plug; if (!u) return nullptr;
    u->iface.Open = openUnit; u->iface.Close = closeUnit; u->iface.Lookup = lookup; u->iface.reserved = nullptr; return u;
}

// ------------------------------------------------------------ the window
// It talks to the plug-in only through the Audio Unit interface, as a host does.
// Looks at the version number on GitHub, at most once a day and only while a window is open. It sends nothing about the user or the song,
// never touches the audio, and stays silent when there is no connection. Used from the main thread only.
@interface LenteUpdates_22 : NSObject
+ (NSString*)newer;
+ (void)look;
+ (void)skip;
+ (BOOL)on;
+ (void)setOn:(BOOL)on;
@end
@implementation LenteUpdates_22
+ (NSUserDefaults*)store { static NSUserDefaults* d = [[NSUserDefaults alloc] initWithSuiteName:@"lv.davis.lente.updates"]; return d; }
+ (BOOL)on { return ![self.store boolForKey:@"checksOff"]; }
+ (void)setOn:(BOOL)on { [self.store setBool:!on forKey:@"checksOff"]; if (on) { [self.store removeObjectForKey:@"skipped"]; [self.store removeObjectForKey:@"lastCheck"]; [self look]; } }
+ (NSString*)newer {
    if (!self.on) return nil;
    const char* test = getenv("LENTE_TEST_LATEST"); NSString* v = test ? @(test) : [self.store stringForKey:@"latest"]; // the variable is for the test host
    return v && [v compare:@LENTE_VERSION options:NSNumericSearch] == NSOrderedDescending && ![v isEqualToString:[self.store stringForKey:@"skipped"]] ? v : nil;
}
+ (void)skip { if (NSString* v = self.newer) [self.store setObject:v forKey:@"skipped"]; }
+ (void)look {
    NSDate* last = [self.store objectForKey:@"lastCheck"]; const double age = [last isKindOfClass:[NSDate class]] ? -last.timeIntervalSinceNow : 1e9; if (!self.on || getenv("LENTE_TEST_LATEST") || (age >= 0 && age < 86400)) return;
    [self.store setObject:[NSDate date] forKey:@"lastCheck"];
    NSURLSessionConfiguration* c = NSURLSessionConfiguration.ephemeralSessionConfiguration; c.timeoutIntervalForRequest = 10; c.HTTPAdditionalHeaders = @{@"User-Agent": @"Lente"}; NSURLSession* s = [NSURLSession sessionWithConfiguration:c];
    [[s dataTaskWithURL:[NSURL URLWithString:@"https://raw.githubusercontent.com/graavis/lente/main/src/Version.h"] completionHandler:^(NSData* data, NSURLResponse* r, NSError* e) {
        if (e || !data || data.length > 4096 || ![r isKindOfClass:[NSHTTPURLResponse class]] || ((NSHTTPURLResponse*)r).statusCode != 200) return;
        NSString* t = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]; if (!t) return;
        NSRegularExpression* x = [NSRegularExpression regularExpressionWithPattern:@"LENTE_VERSION \"([0-9]{1,3}(\\.[0-9]{1,3}){1,3})\"" options:0 error:nil];
        NSTextCheckingResult* m = [x firstMatchInString:t options:0 range:NSMakeRange(0, t.length)]; if (!m) return; NSString* v = [t substringWithRange:[m rangeAtIndex:1]];
        dispatch_async(dispatch_get_main_queue(), ^{ [LenteUpdates_22.store setObject:v forKey:@"latest"]; });
    }] resume]; [s finishTasksAndInvalidate];
}
@end

namespace {
struct UnitHost final : ViewHost {
    AudioUnit unit; explicit UnitHost(AudioUnit u) : unit(u) {}
    AudioUnitParameter param(int id) const { return {unit, AudioUnitParameterID(id), kAudioUnitScope_Global, 0}; }
    void gesture(int id, AudioUnitEventType t) { AudioUnitEvent e{}; e.mEventType = t; e.mArgument.mParameter = param(id); AUEventListenerNotify(nullptr, nullptr, &e); }
    UiSnapshot ask() { UiSnapshot q{}; UInt32 n = sizeof q; AudioUnitGetProperty(unit, kLenteProp_Snapshot, kAudioUnitScope_Global, 0, &q, &n); return q; }
    float viewGet(int id) override { float v = kParams[id].def; AudioUnitGetParameter(unit, AudioUnitParameterID(id), kAudioUnitScope_Global, 0, &v); return clampParam(id, v); }
    void viewBegin(int id) override { gesture(id, kAudioUnitEvent_BeginParameterChangeGesture); }
    void viewSet(int id, float v) override { AudioUnitParameter p = param(id); AUParameterSet(nullptr, nullptr, &p, clampParam(id, v), 0); }
    void viewEnd(int id) override { gesture(id, kAudioUnitEvent_EndParameterChangeGesture); }
    int viewPreset() override { return ask().preset; }
    void viewLoadPreset(int n) override {
        AUPreset p = factoryPresets()[n]; AudioUnitSetProperty(unit, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &p, sizeof p);
        AudioUnitParameter any{unit, kAUParameterListener_AnyParameter, kAudioUnitScope_Global, 0}; AUParameterListenerNotify(nullptr, nullptr, &any);
    }
    void viewSnapshot(Snapshot& s) override { s = ask().s; }
    std::string viewUpdate() override { NSString* v = [LenteUpdates_22 newer]; return v ? v.UTF8String : ""; }
    void viewSkipUpdate() override { [LenteUpdates_22 skip]; }
    void viewOpenDownload() override { [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"https://github.com/graavis/lente#install"]]; }
    bool viewChecksOn() override { return [LenteUpdates_22 on]; }
    void viewSetChecks(bool on) override { [LenteUpdates_22 setOn:on]; }
    const char* viewVersion() override { return LENTE_VERSION; }
};
} // namespace

// A small layer over one of the moving places. The graphics chip reads its picture straight from shared memory, so the window under it is left alone.
@interface LentePane_22 : CALayer
- (IRect)at;
- (void)place:(IRect)at scale:(double)k;
- (void)show:(const Canvas&)c;
@end
@implementation LentePane_22 { IOSurface* _pictures[3]; int _next; IRect _at; }
- (id<CAAction>)actionForKey:(NSString*)key { return nil; } // no fades between frames
- (IRect)at { return _at; }
- (void)place:(IRect)at scale:(double)k {
    _at = at; const int w = at.x1 - at.x0, h = at.y1 - at.y0; self.frame = CGRectMake(at.x0 / k, at.y0 / k, w / k, h / k); self.contentsScale = k; self.opaque = YES;
    static CFPropertyListRef srgb = [] { CGColorSpaceRef c = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); CFPropertyListRef p = CGColorSpaceCopyPropertyList(c); CGColorSpaceRelease(c); return p; }();
    for (int i = 0; i < 3; ++i) {
        _pictures[i] = [[IOSurface alloc] initWithProperties:@{ IOSurfacePropertyKeyWidth: @(w), IOSurfacePropertyKeyHeight: @(h), IOSurfacePropertyKeyBytesPerElement: @4, IOSurfacePropertyKeyPixelFormat: @(UInt32('BGRA')) }];
        if (_pictures[i] && srgb) IOSurfaceSetValue((__bridge IOSurfaceRef)_pictures[i], CFSTR("IOSurfaceColorSpace"), srgb);
    }
}
- (void)show:(const Canvas&)c {
    for (int i = 0; i < 2 && _pictures[_next].inUse; ++i) _next = (_next + 1) % 3; // one that is not on the screen now
    IOSurface* to = _pictures[_next]; _next = (_next + 1) % 3; if (!to || [to lockWithOptions:0 seed:nullptr] != kIOReturnSuccess) return;
    for (int y = _at.y0; y < _at.y1; ++y) memcpy(static_cast<char*>(to.baseAddress) + (y - _at.y0) * to.bytesPerRow, &c.px[size_t(y) * size_t(c.w) + size_t(_at.x0)], size_t(_at.x1 - _at.x0) * 4);
    [to unlockWithOptions:0 seed:nullptr]; self.contents = to;
}
@end

@interface LenteView_22 : NSView
- (instancetype)initWithUnit:(AudioUnit)unit;
@end
@implementation LenteView_22 { std::unique_ptr<UnitHost> _host; std::unique_ptr<View> _view; NSTimer* _timer; CFTimeInterval _last; NSTrackingArea* _area; id _link; LentePane_22* _panes[View::kNumMoving]; }
- (instancetype)initWithUnit:(AudioUnit)unit {
    if (!(self = [super initWithFrame:NSMakeRect(0, 0, View::kWidth, View::kHeight)])) return nil;
    _host = std::make_unique<UnitHost>(unit); _view = std::make_unique<View>(*_host, 2); self.wantsLayer = YES; self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawOnSetNeedsDisplay; return self;
}
- (NSSize)intrinsicContentSize { return NSMakeSize(View::kWidth, View::kHeight); }
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (BOOL)acceptsFirstResponder { return NO; } // Logic keeps the keyboard
- (void)dealloc { [self rest]; }
- (double)pixels { return self.window ? self.window.backingScaleFactor : 1; }
- (void)fit {
    const double k = self.pixels; const int w = int(std::lround(self.bounds.size.width * k)), h = int(std::lround(self.bounds.size.height * k));
    if (w > 0 && h > 0 && (w != _view->image().w || h != _view->image().h)) {
        _view->resize(w, h); for (int i = 0; i < View::kNumMoving; ++i) { if (!_panes[i]) { _panes[i] = [LentePane_22 layer]; [self.layer addSublayer:_panes[i]]; } [_panes[i] place:_view->moving(i) scale:k]; }
        [self step:0]; [self setNeedsDisplay:YES];
    }
}
- (void)setFrameSize:(NSSize)s { [super setFrameSize:s]; if (_view && self.window) [self fit]; }
- (void)viewDidChangeBackingProperties { [super viewDidChangeBackingProperties]; if (self.window) [self fit]; }
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow]; [self rest]; if (!self.window) { _view->up(); return; }
    [self fit]; _last = CACurrentMediaTime(); [LenteUpdates_22 look]; __weak LenteView_22* weak = self;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
    if (@available(macOS 14, *)) { // in step with the screen
        CADisplayLink* link = [self displayLinkWithTarget:self selector:@selector(nextFrame)]; link.preferredFrameRateRange = CAFrameRateRangeMake(30, 60, 60); [link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes]; _link = link; return;
    }
#endif
    _timer = [NSTimer timerWithTimeInterval:View::kFrame repeats:YES block:^(NSTimer* t) { LenteView_22* s = weak; if (s) [s nextFrame]; else [t invalidate]; }];
    _timer.tolerance = .003; [[NSRunLoop mainRunLoop] addTimer:_timer forMode:NSRunLoopCommonModes];
}
- (void)rest { [_timer invalidate]; _timer = nil; [_link invalidate]; _link = nil; }
- (void)nextFrame {
    const CFTimeInterval now = CACurrentMediaTime(), dt = now - _last; if (dt < _view->interval() - .004) return;
    _last = now; if (self.hiddenOrHasHiddenAncestor || !(self.window.occlusionState & NSWindowOcclusionStateVisible)) return;
    [self step:std::min(.2, dt)]; _view->spent(CACurrentMediaTime() - now);
}
- (void)step:(double)dt {
    const double k = self.pixels; bool pane[View::kNumMoving] = {};
    for (auto& r : _view->tick(dt)) {
        bool inside = false;
        for (int i = 0; i < View::kNumMoving; ++i) { const IRect a = _panes[i].at; if (r.x0 < a.x1 && r.x1 > a.x0 && r.y0 < a.y1 && r.y1 > a.y0) { pane[i] = true; inside = inside || (r.x0 >= a.x0 && r.x1 <= a.x1 && r.y0 >= a.y0 && r.y1 <= a.y1); } }
        if (!inside) [self setNeedsDisplayInRect:NSMakeRect(r.x0 / k, r.y0 / k, (r.x1 - r.x0) / k, (r.y1 - r.y0) / k)];
    }
    for (int i = 0; i < View::kNumMoving; ++i) if (pane[i]) [_panes[i] show:_view->image()];
}
- (void)drawRect:(NSRect)dirty {
    if (!_view->image().w) return;
    // only the parts that changed, drawn upright in this top-down view
    const NSRect* rects; NSInteger count; [self getRectsBeingDrawn:&rects count:&count]; for (NSInteger i = 0; i < count; ++i) [self paintPart:rects[i]];
}
- (void)paintPart:(NSRect)part {
    const Canvas& c = _view->image(); const double k = self.pixels; CGContextRef g = NSGraphicsContext.currentContext.CGContext; static CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    const int x0 = std::max(0, int(std::floor(NSMinX(part) * k))), x1 = std::min(c.w, int(std::ceil(NSMaxX(part) * k))), w = x1 - x0, y0 = std::max(0, int(std::floor(NSMinY(part) * k))), y1 = std::min(c.h, int(std::ceil(NSMaxY(part) * k))), h = y1 - y0; if (w <= 0 || h <= 0) return;
    CFMutableDataRef data = CFDataCreateMutable(nullptr, 0); CFDataSetLength(data, CFIndex(w) * h * 4); auto* to = reinterpret_cast<uint32_t*>(CFDataGetMutableBytePtr(data));
    for (int y = 0; y < h; ++y) std::copy_n(&c.px[size_t(y0 + y) * size_t(c.w) + size_t(x0)], w, to + size_t(y) * size_t(w));
    CGDataProviderRef from = CGDataProviderCreateWithCFData(data);
    CGImageRef image = CGImageCreate(size_t(w), size_t(h), 8, 32, size_t(w) * 4, space, CGBitmapInfo(kCGBitmapByteOrder32Little) | CGBitmapInfo(kCGImageAlphaNoneSkipFirst), from, nullptr, false, kCGRenderingIntentDefault);
    CGContextSaveGState(g); CGContextSetInterpolationQuality(g, kCGInterpolationNone); CGContextTranslateCTM(g, x0 / k, y1 / k); CGContextScaleCTM(g, 1, -1); CGContextDrawImage(g, CGRectMake(0, 0, w / k, h / k), image); CGContextRestoreGState(g);
    CGImageRelease(image); CGDataProviderRelease(from); CFRelease(data);
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas]; if (_area) [self removeTrackingArea:_area];
    _area = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]; [self addTrackingArea:_area];
}
- (NSPoint)at:(NSEvent*)e { const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; const double k = self.pixels; return NSMakePoint(p.x * k, p.y * k); }
- (void)mouseDown:(NSEvent*)e { const NSPoint p = [self at:e]; _view->down(int(p.x), int(p.y), e.clickCount == 2, (e.modifierFlags & NSEventModifierFlagOption) != 0); [self step:0]; }
- (void)mouseDragged:(NSEvent*)e { const NSPoint p = [self at:e]; _view->move(int(p.x), int(p.y), (e.modifierFlags & NSEventModifierFlagShift) != 0); [self step:0]; }
- (void)mouseMoved:(NSEvent*)e { const NSPoint p = [self at:e]; _view->move(int(p.x), int(p.y), false); }
- (void)mouseUp:(NSEvent*)e { _view->up(); }
- (void)scrollWheel:(NSEvent*)e {
    const NSPoint p = [self at:e]; const double n = e.scrollingDeltaY * (e.hasPreciseScrollingDeltas ? .1 : 1) * (e.directionInvertedFromDevice ? -1 : 1);
    if (n == 0 || !_view->wheel(int(p.x), int(p.y), n, (e.modifierFlags & NSEventModifierFlagShift) != 0)) [super scrollWheel:e];
}
@end

@implementation LenteViewFactory_22
- (unsigned)interfaceVersion { return 0; }
- (NSString*)description { return @"Lente"; }
- (NSView*)uiViewForAudioUnit:(AudioUnit)unit withSize:(NSSize)size { return [[LenteView_22 alloc] initWithUnit:unit]; }
@end
