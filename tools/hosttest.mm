// A tiny host: loads a Lente.component straight from its folder, works it the way Logic does and saves a picture.
//   hosttest <Lente.component> <out dir> [older Lente.component]     with the old one, also checks that its saved settings open
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <Cocoa/Cocoa.h>
#include "../src/LenteParams.h"
#include <algorithm>
#include <vector>
#define OK(x) do { OSStatus e_ = (x); if (e_) { printf("FAIL %s -> %d\n", #x, int(e_)); exit(1); } } while (0)
static void expect(bool ok, const char* what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); }
static double phase = 0, sampleTime = 0, amplitude = .3;
static OSStatus feed(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 n, AudioBufferList* io) {
    for (UInt32 i = 0; i < n; ++i, phase += 440 / 44100.) for (UInt32 c = 0; c < io->mNumberBuffers; ++c) ((float*)io->mBuffers[c].mData)[i] = float(amplitude * std::sin(2 * M_PI * phase));
    return noErr;
}
static AudioUnit load(NSString* path, OSType asManufacturer) { // registered under a name of its own, so an installed copy is never touched
    NSBundle* b = [NSBundle bundleWithPath:path]; CFBundleRef cf = CFBundleCreate(nullptr, (__bridge CFURLRef)[NSURL fileURLWithPath:path]); if (!b || !cf || !CFBundleLoadExecutable(cf)) return nullptr;
    auto f = (AudioComponentFactoryFunction)CFBundleGetFunctionPointerForName(cf, CFSTR("LenteFactory")); if (!f) return nullptr;
    AudioComponentDescription d{'aufx', 'Lent', asManufacturer, 0, 0}; AudioComponent c = AudioComponentRegister(&d, CFSTR("Test: Lente"), 1, f); AudioUnit u = nullptr; return c && !AudioComponentInstanceNew(c, &u) ? u : nullptr;
}
static double play(AudioUnit au, double seconds, UInt32 channels = 2) {
    static float L[512], R[512]; double e = 0; int n = int(seconds * 44100 / 512);
    for (int k = 0; k < n; ++k) {
        struct { AudioBufferList l; AudioBuffer extra; } b; b.l.mNumberBuffers = channels; b.l.mBuffers[0] = {1, 2048, L}; (&b.l.mBuffers[0])[1] = {1, 2048, R};
        AudioTimeStamp ts{}; ts.mSampleTime = sampleTime; ts.mFlags = kAudioTimeStampSampleTimeValid; AudioUnitRenderActionFlags f = 0; OK(AudioUnitRender(au, &f, &ts, 0, 512, &b.l)); sampleTime += 512; e = 0;
        for (int i = 0; i < 512; ++i) { if (!std::isfinite(L[i])) { puts("FAIL not finite"); exit(1); } e += L[i] * L[i]; }
    }
    return std::sqrt(e / 512);
}
static void spin(double s, AudioUnit au) { NSDate* end = [NSDate dateWithTimeIntervalSinceNow:s]; while (end.timeIntervalSinceNow > 0) { if (au) play(au, .0117); NSDate* next = [NSDate dateWithTimeIntervalSinceNow:.011]; while (NSEvent* e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:next inMode:NSDefaultRunLoopMode dequeue:YES]) [NSApp sendEvent:e]; } } // as an app does; without its events macOS counts the window as hidden, and nothing moves
static std::vector<float> render(AudioUnit au) { // 10 s of one fixed sound, straight after loading, with every control in use
    AURenderCallbackStruct cb{feed, nullptr}; OK(AudioUnitSetProperty(au, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb)); for (int i = 0; i < lente::kNumParams - 1; ++i) OK(AudioUnitSetParameter(au, UInt32(i), 0, 0, lente::fromNorm(i, .61), 0));
    OK(AudioUnitInitialize(au)); const double p = phase, t = sampleTime; phase = sampleTime = 0; static float L[512], R[512]; std::vector<float> all;
    for (int k = 0; k < 861; ++k) { struct { AudioBufferList l; AudioBuffer extra; } b; b.l.mNumberBuffers = 2; b.l.mBuffers[0] = {1, 2048, L}; (&b.l.mBuffers[0])[1] = {1, 2048, R};
        AudioTimeStamp ts{}; ts.mSampleTime = sampleTime; ts.mFlags = kAudioTimeStampSampleTimeValid; AudioUnitRenderActionFlags f = 0; OK(AudioUnitRender(au, &f, &ts, 0, 512, &b.l)); sampleTime += 512; all.insert(all.end(), L, L + 512); all.insert(all.end(), R, R + 512); }
    phase = p; sampleTime = t; return all;
}
static float get(AudioUnit u, int id) { AudioUnitParameterValue v = -999; OK(AudioUnitGetParameter(u, UInt32(id), 0, 0, &v)); return v; }
int main(int argc, char** argv) { @autoreleasepool {
    if (argc < 3) return 2;
    [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory]; NSString* dir = @(argv[2]);
    AudioUnit au = load(@(argv[1]), 'Tst2'); if (!au) { puts("FAIL could not load the component"); return 1; }
    AURenderCallbackStruct cb{feed, nullptr}; OK(AudioUnitSetProperty(au, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb)); OK(AudioUnitInitialize(au));
    CFArrayRef pr; UInt32 z = sizeof pr; OK(AudioUnitGetProperty(au, kAudioUnitProperty_FactoryPresets, 0, 0, &pr, &z)); bool all = CFArrayGetCount(pr) == lente::kNumPresets;
    for (CFIndex i = 0; i < CFArrayGetCount(pr); ++i) { auto* p = (const AUPreset*)CFArrayGetValueAtIndex(pr, i); OK(AudioUnitSetProperty(au, kAudioUnitProperty_PresentPreset, 0, 0, p, sizeof *p)); const double r = play(au, .6); if (!(r > .003 && r < .8)) { all = false; printf("     preset %ld: %.4f\n", long(i), r); } } expect(all, "10 presets make sound");
    UInt32 on = 1; OK(AudioUnitSetProperty(au, kAudioUnitProperty_BypassEffect, 0, 0, &on, sizeof on)); expect(std::fabs(play(au, .3) - .2121) < .006, "bypass lets the clean sound through"); on = 0; OK(AudioUnitSetProperty(au, kAudioUnitProperty_BypassEffect, 0, 0, &on, sizeof on));
    // saved state, there and back
    for (int i = 0; i < lente::kNumParams; ++i) OK(AudioUnitSetParameter(au, UInt32(i), 0, 0, lente::fromNorm(i, .37), 0));
    CFPropertyListRef st; z = sizeof st; OK(AudioUnitGetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &st, &z)); for (int i = 0; i < lente::kNumParams; ++i) OK(AudioUnitSetParameter(au, UInt32(i), 0, 0, lente::kParams[i].min, 0));
    OK(AudioUnitSetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &st, sizeof st)); bool same = true; for (int i = 0; i < lente::kNumParams; ++i) if (get(au, i) != lente::fromNorm(i, .37)) same = false; expect(same, "saved state comes back exactly");
    if (argc > 3) { // settings saved by a real older version
        AudioUnit old = load(@(argv[3]), 'Tst1'); expect(old != nullptr, "the older Lente loads"); if (old) {
            for (int i = 0; i < lente::kNumParams; ++i) OK(AudioUnitSetParameter(old, UInt32(i), 0, 0, lente::fromNorm(i, .61), 0));
            CFPropertyListRef os; z = sizeof os; OK(AudioUnitGetProperty(old, kAudioUnitProperty_ClassInfo, 0, 0, &os, &z)); NSMutableDictionary* m = [(__bridge NSDictionary*)os mutableCopy]; printf("     it saved: %s\n", [[[m allKeys] sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@", "].UTF8String);
            m[@kAUPresetManufacturerKey] = @(UInt32('Tst2')); CFPropertyListRef q = (__bridge CFPropertyListRef)m; OSStatus e = AudioUnitSetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &q, sizeof q); same = e == noErr;
            for (int i = 0; i < lente::kNumParams; ++i) if (std::fabs(get(au, i) - get(old, i)) > 1e-5) { same = false; printf("     %s: %g, was %g\n", lente::kParams[i].key, get(au, i), get(old, i)); } expect(same, "settings saved by the older version open with every value");
            OK(AudioComponentInstanceDispose(old)); AudioUnit a = load(@(argv[3]), 'Tst3'), c = load(@(argv[1]), 'Tst4'); const std::vector<float> x = render(a), y = render(c); double worst = 0, sum = 0;
            for (size_t i = 0; i < x.size(); ++i) { worst = std::max(worst, std::fabs(double(x[i]) - y[i])); sum += double(x[i]) * x[i]; } printf("     10 s through both: level %.4f, largest difference %g\n", std::sqrt(sum / x.size()), worst);
            expect(sum > 1 && worst < 1e-6, "the older version and this one sound the same (another compiler may round the last digit differently)"); OK(AudioComponentInstanceDispose(a)); OK(AudioComponentInstanceDispose(c)); }
    }
    // the window
    AudioUnitCocoaViewInfo info; z = sizeof info; OK(AudioUnitGetProperty(au, kAudioUnitProperty_CocoaUI, 0, 0, &info, &z)); NSBundle* b = [NSBundle bundleWithURL:(__bridge NSURL*)info.mCocoaAUViewBundleLocation]; Class cls = [b classNamed:(__bridge NSString*)info.mCocoaAUViewClass[0]];
    NSView* view = [(id<AUCocoaUIBase>)[cls new] uiViewForAudioUnit:au withSize:NSMakeSize(860, 548)]; if (!view) { puts("FAIL no view"); return 1; }
    NSWindow* win = [[NSWindow alloc] initWithContentRect:view.frame styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO]; win.contentView = view; [win orderFrontRegardless];
    AUPreset p3 = *(const AUPreset*)CFArrayGetValueAtIndex(pr, 3); OK(AudioUnitSetProperty(au, kAudioUnitProperty_PresentPreset, 0, 0, &p3, sizeof p3)); spin(.5, au);
    spin(1, nil); const clock_t c0 = clock(); spin(3, nil); printf("     the window uses %.1f%% of one core with audio stopped\n", double(clock() - c0) / CLOCKS_PER_SEC / 3 * 100);
    const clock_t c1 = clock(); spin(6, au); printf("     and with the audio engine, %.1f%% while playing\n", double(clock() - c1) / CLOCKS_PER_SEC / 6 * 100);
    auto mouse = [&](NSEventType t, double x, double y, int clicks) { return [NSEvent mouseEventWithType:t location:NSMakePoint(x, 548 - y) modifierFlags:0 timestamp:0 windowNumber:win.windowNumber context:nil eventNumber:0 clickCount:clicks pressure:1]; };
    [view mouseDown:mouse(NSEventTypeLeftMouseDown, 102, 373, 1)]; [view mouseDragged:mouse(NSEventTypeLeftMouseDragged, 102, 321, 1)]; [view mouseUp:mouse(NSEventTypeLeftMouseUp, 102, 321, 1)]; expect(get(au, lente::P_DRIVE) > 12, "dragging a knob turns it");
    [view mouseDown:mouse(NSEventTypeLeftMouseDown, 102, 373, 2)]; [view mouseUp:mouse(NSEventTypeLeftMouseUp, 102, 373, 2)]; expect(get(au, lente::P_DRIVE) == 6, "double click resets it");
    [view mouseDown:mouse(NSEventTypeLeftMouseDown, 102, 373, 1)]; [view mouseDragged:mouse(NSEventTypeLeftMouseDragged, 102, 358, 1)]; [view mouseUp:mouse(NSEventTypeLeftMouseUp, 102, 358, 1)]; for (int want : {1, 0}) { [view mouseDown:mouse(NSEventTypeLeftMouseDown, 430, 264, 1)]; [view mouseUp:mouse(NSEventTypeLeftMouseUp, 430, 264, 1)]; expect(get(au, lente::P_STOP) == want, want ? "the tape stop button stops" : "and starts again"); spin(1.5, au); }
    spin(3, au);
    NSBitmapImageRep* rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds]; [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep]; [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[dir stringByAppendingPathComponent:@"view.png"] atomically:YES]; printf("     picture: %ld x %ld pixels\n", long(rep.pixelsWide), long(rep.pixelsHigh));
    [win setContentView:nil]; view = nil; spin(.2, nil);
    // a mono track
    OK(AudioUnitUninitialize(au)); AudioStreamBasicDescription f; z = sizeof f; OK(AudioUnitGetProperty(au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, &z)); f.mChannelsPerFrame = 1;
    OK(AudioUnitSetProperty(au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f)); OK(AudioUnitInitialize(au)); expect(play(au, .5) > .01, "mono in, stereo out"); OK(AudioUnitUninitialize(au));
    OK(AudioUnitSetProperty(au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &f, sizeof f)); OK(AudioUnitInitialize(au)); expect(play(au, .5, 1) > .01, "mono in, mono out");
    OK(AudioUnitUninitialize(au)); OK(AudioComponentInstanceDispose(au)); puts("done");
} return 0; }
