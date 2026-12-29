// The window on a Mac: an NSView that shows the shared View, for the Audio Unit and the VST3 alike.
#include "LenteMacView.h"
#include "../vst3/LenteUpdates.h"
#import <IOSurface/IOSurfaceObjC.h>
#import <QuartzCore/QuartzCore.h>
#define LentePane LENTE_CLASS(LentePane)

using namespace lente;

// A small layer over one of the moving places. The graphics chip reads its picture straight from shared memory, so the window under it is left alone.
@interface LentePane : CALayer
- (IRect)at;
- (void)place:(IRect)at scale:(double)k;
- (void)show:(const Canvas&)c;
@end
@implementation LentePane { IOSurface* _pictures[3]; int _next; IRect _at; }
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

@implementation LenteView { std::shared_ptr<ViewHost> _host; std::unique_ptr<View> _view; NSTimer* _timer; CFTimeInterval _last; NSTrackingArea* _area; id _link; LentePane* _panes[View::kNumMoving]; }
- (instancetype)initWithHost:(std::shared_ptr<ViewHost>)host {
    if (!(self = [super initWithFrame:NSMakeRect(0, 0, View::kWidth, View::kHeight)])) return nil;
    _host = std::move(host); _view = std::make_unique<View>(*_host, 2); self.wantsLayer = YES; self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawOnSetNeedsDisplay; return self;
}
- (NSSize)intrinsicContentSize { return NSMakeSize(View::kWidth, View::kHeight); }
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (BOOL)acceptsFirstResponder { return NO; } // Logic keeps the keyboard
- (void)dealloc { [self rest]; }
- (void)close { [self removeFromSuperview]; [self rest]; _view.reset(); _host.reset(); } // macOS may hold on to a view for a moment, and still send it a click
- (double)pixels { return self.window ? self.window.backingScaleFactor : 1; }
- (void)fit {
    const double k = self.pixels; const int w = int(std::lround(self.bounds.size.width * k)), h = int(std::lround(self.bounds.size.height * k));
    if (w > 0 && h > 0 && (w != _view->image().w || h != _view->image().h)) {
        _view->resize(w, h); for (int i = 0; i < View::kNumMoving; ++i) { if (!_panes[i]) { _panes[i] = [LentePane layer]; [self.layer addSublayer:_panes[i]]; } [_panes[i] place:_view->moving(i) scale:k]; }
        [self step:0]; [self setNeedsDisplay:YES];
    }
}
- (void)setFrameSize:(NSSize)s { [super setFrameSize:s]; if (_view && self.window) [self fit]; }
- (void)viewDidChangeBackingProperties { [super viewDidChangeBackingProperties]; if (_view && self.window) [self fit]; }
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow]; [self rest]; if (!_view) return; if (!self.window) { _view->up(); return; }
    [self fit]; _last = CACurrentMediaTime(); updates::look(); __weak LenteView* weak = self;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
    if (@available(macOS 14, *)) { // in step with the screen
        CADisplayLink* link = [self displayLinkWithTarget:self selector:@selector(nextFrame)]; link.preferredFrameRateRange = CAFrameRateRangeMake(30, 60, 60); [link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes]; _link = link; return;
    }
#endif
    _timer = [NSTimer timerWithTimeInterval:View::kFrame repeats:YES block:^(NSTimer* t) { LenteView* s = weak; if (s) [s nextFrame]; else [t invalidate]; }];
    _timer.tolerance = .003; [[NSRunLoop mainRunLoop] addTimer:_timer forMode:NSRunLoopCommonModes];
}
- (void)rest { [_timer invalidate]; _timer = nil; [_link invalidate]; _link = nil; }
- (void)nextFrame {
    if (!_view) return;
    const CFTimeInterval now = CACurrentMediaTime(), dt = now - _last; if (dt < _view->interval() - .004) return;
    _last = now; if (self.hiddenOrHasHiddenAncestor || !(self.window.occlusionState & NSWindowOcclusionStateVisible)) return;
    [self step:std::min(.2, dt)]; _view->spent(CACurrentMediaTime() - now);
}
- (void)step:(double)dt {
    if (!_view) return;
    const double k = self.pixels; bool pane[View::kNumMoving] = {};
    for (auto& r : _view->tick(dt)) {
        bool inside = false;
        for (int i = 0; i < View::kNumMoving; ++i) { const IRect a = _panes[i].at; if (r.x0 < a.x1 && r.x1 > a.x0 && r.y0 < a.y1 && r.y1 > a.y0) { pane[i] = true; inside = inside || (r.x0 >= a.x0 && r.x1 <= a.x1 && r.y0 >= a.y0 && r.y1 <= a.y1); } }
        if (!inside) [self setNeedsDisplayInRect:NSMakeRect(r.x0 / k, r.y0 / k, (r.x1 - r.x0) / k, (r.y1 - r.y0) / k)];
    }
    for (int i = 0; i < View::kNumMoving; ++i) if (pane[i]) [_panes[i] show:_view->image()];
}
- (void)drawRect:(NSRect)dirty {
    if (!_view || !_view->image().w) return;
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
- (void)mouseDown:(NSEvent*)e { if (!_view) return; const NSPoint p = [self at:e]; _view->down(int(p.x), int(p.y), e.clickCount == 2, (e.modifierFlags & NSEventModifierFlagOption) != 0); [self step:0]; }
- (void)mouseDragged:(NSEvent*)e { if (!_view) return; const NSPoint p = [self at:e]; _view->move(int(p.x), int(p.y), (e.modifierFlags & NSEventModifierFlagShift) != 0); [self step:0]; }
- (void)mouseMoved:(NSEvent*)e { if (!_view) return; const NSPoint p = [self at:e]; _view->move(int(p.x), int(p.y), false); }
- (void)mouseUp:(NSEvent*)e { if (!_view) return; _view->up(); }
- (void)scrollWheel:(NSEvent*)e {
    if (!_view) return;
    const NSPoint p = [self at:e]; const double n = e.scrollingDeltaY * (e.hasPreciseScrollingDeltas ? .1 : 1) * (e.directionInvertedFromDevice ? -1 : 1);
    if (n == 0 || !_view->wheel(int(p.x), int(p.y), n, (e.modifierFlags & NSEventModifierFlagShift) != 0)) [super scrollWheel:e];
}
@end
