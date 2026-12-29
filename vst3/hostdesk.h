// The test host's desktop: a window to put the plug-in in, a mouse and a clock, for Windows, Mac and Linux.
#pragma once
#include "pluginterfaces/gui/iplugview.h"
#include <cstdint>
using namespace Steinberg;

struct Frame : IPlugFrame {
    tresult PLUGIN_API queryInterface(const TUID, void** o) override { *o = nullptr; return kNoInterface; } uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
};

#if SMTG_OS_WINDOWS
#include <windows.h>
struct Desk : Frame {
    static inline const FIDString kType = kPlatformTypeHWND; HWND top_ = nullptr, w_ = nullptr;
    Desk() { OleInitialize(nullptr); WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"LenteTestHost"; RegisterClassW(&c); }
    void open(int w, int h) { RECT q{0, 0, w, h}; AdjustWindowRect(&q, WS_OVERLAPPEDWINDOW, FALSE); top_ = CreateWindowW(L"LenteTestHost", L"Lente test host", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE, 0, 0, q.right - q.left, q.bottom - q.top, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr); }
    void* top() { return top_; }
    void find() { w_ = GetWindow(top_, GW_CHILD); }
    void close() { DestroyWindow(top_); }
    void down(int x, int y, bool twice) { SendMessageW(w_, twice ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)); }
    void drag(int x, int y) { SendMessageW(w_, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x, y)); }
    void up(int x, int y) { SendMessageW(w_, WM_LBUTTONUP, 0, MAKELPARAM(x, y)); }
    tresult PLUGIN_API resizeView(IPlugView* v, ViewRect* r) override { RECT q{0, 0, r->getWidth(), r->getHeight()}; AdjustWindowRect(&q, WS_OVERLAPPEDWINDOW, FALSE); SetWindowPos(top_, nullptr, 0, 0, q.right - q.left, q.bottom - q.top, SWP_NOMOVE | SWP_NOZORDER); return v->onSize(r); }
    void pump(double s) { const ULONGLONG end = GetTickCount64() + ULONGLONG(s * 1000); MSG m; while (GetTickCount64() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); } }
    static double cpu() { FILETIME a, b, k, u; GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u); auto f = [](FILETIME t) { return double(ULONGLONG(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 1e7; }; return f(k) + f(u); }
};
#elif SMTG_OS_MACOS
#import <Cocoa/Cocoa.h>
#include <ctime>
struct Desk : Frame {
    static inline const FIDString kType = kPlatformTypeNSView; NSWindow* top_ = nil; NSView* w_ = nil;
    Desk() { [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory]; }
    void open(int w, int h) { top_ = [[NSWindow alloc] initWithContentRect:NSMakeRect(60, 60, w, h) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO]; top_.releasedWhenClosed = NO; [top_ orderFrontRegardless]; }
    void* top() { return (__bridge void*)top_.contentView; }
    void find() { w_ = top_.contentView.subviews.firstObject; }
    void close() { [top_ close]; top_ = nil; w_ = nil; }
    NSEvent* mouse(NSEventType t, int x, int y, int clicks = 1) { return [NSEvent mouseEventWithType:t location:[w_ convertPoint:NSMakePoint(x, y) toView:nil] modifierFlags:0 timestamp:0 windowNumber:top_.windowNumber context:nil eventNumber:0 clickCount:clicks pressure:1]; }
    void down(int x, int y, bool twice) { [w_ mouseDown:mouse(NSEventTypeLeftMouseDown, x, y, twice ? 2 : 1)]; }
    void drag(int x, int y) { [w_ mouseDragged:mouse(NSEventTypeLeftMouseDragged, x, y)]; }
    void up(int x, int y) { [w_ mouseUp:mouse(NSEventTypeLeftMouseUp, x, y)]; }
    int yellow() { // how many pixels of the picture are Lente's yellow
        NSBitmapImageRep* p = [w_ bitmapImageRepForCachingDisplayInRect:w_.bounds]; [w_ cacheDisplayInRect:w_.bounds toBitmapImageRep:p]; int n = 0;
        for (NSInteger y = 0; y < p.pixelsHigh; ++y) for (NSInteger x = 0; x < p.pixelsWide; ++x) { NSUInteger c[5] = {}; [p getPixel:c atX:x y:y]; n += c[0] > 200 && c[1] > 150 && c[2] < 110; }
        return n;
    }
    tresult PLUGIN_API resizeView(IPlugView* v, ViewRect* r) override { [top_ setContentSize:NSMakeSize(r->getWidth(), r->getHeight())]; return v->onSize(r); }
    void pump(double s) { @autoreleasepool { NSDate* end = [NSDate dateWithTimeIntervalSinceNow:s]; while (end.timeIntervalSinceNow > 0) while (NSEvent* e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.01] inMode:NSDefaultRunLoopMode dequeue:YES]) [NSApp sendEvent:e]; } }
    static double cpu() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return double(t.tv_sec) + double(t.tv_nsec) / 1e9; }
};
#else
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <map>
#include <poll.h>
#include <vector>
#include <xcb/xcb.h>
struct Desk : Frame, Linux::IRunLoop { // the mouse is sent to Lente's window as X events, so they take the same way in as real ones
    static inline const FIDString kType = kPlatformTypeX11EmbedWindowID; xcb_connection_t* c_ = xcb_connect(nullptr, nullptr); xcb_screen_t* s_ = xcb_setup_roots_iterator(xcb_get_setup(c_)).data; xcb_window_t top_ = 0, w_ = 0; uint32_t time_ = 1000;
    struct Timer { Linux::ITimerHandler* h; double every, next; }; std::vector<Timer> timers_; std::map<Linux::IEventHandler*, int> fds_;
    tresult PLUGIN_API queryInterface(const TUID iid, void** o) override { if (FUnknownPrivate::iidEqual(iid, Linux::IRunLoop::iid)) { *o = static_cast<Linux::IRunLoop*>(this); return kResultOk; } return Frame::queryInterface(iid, o); }
    uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API registerEventHandler(Linux::IEventHandler* h, Linux::FileDescriptor fd) override { fds_[h] = fd; return kResultTrue; }
    tresult PLUGIN_API unregisterEventHandler(Linux::IEventHandler* h) override { return fds_.erase(h) ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API registerTimer(Linux::ITimerHandler* h, Linux::TimerInterval ms) override { timers_.push_back({h, double(ms) / 1000, now()}); return kResultTrue; }
    tresult PLUGIN_API unregisterTimer(Linux::ITimerHandler* h) override { for (size_t i = 0; i < timers_.size(); ++i) if (timers_[i].h == h) { timers_.erase(timers_.begin() + long(i)); return kResultTrue; } return kResultFalse; }
    static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

    void open(int w, int h) { top_ = xcb_generate_id(c_); const uint32_t black = s_->black_pixel; xcb_create_window(c_, XCB_COPY_FROM_PARENT, top_, s_->root, 0, 0, uint16_t(w), uint16_t(h), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, s_->root_visual, XCB_CW_BACK_PIXEL, &black); xcb_map_window(c_, top_); sync(); }
    void* top() { return reinterpret_cast<void*>(uintptr_t(top_)); }
    void sync() { free(xcb_get_input_focus_reply(c_, xcb_get_input_focus(c_), nullptr)); }
    void find() { auto* t = xcb_query_tree_reply(c_, xcb_query_tree(c_, top_), nullptr); w_ = t && xcb_query_tree_children_length(t) ? xcb_query_tree_children(t)[0] : 0; free(t); }
    void close() { xcb_destroy_window(c_, top_); sync(); }
    void send(uint8_t type, int x, int y, uint16_t state, uint32_t mask) {
        xcb_button_press_event_t e{}; e.response_type = type; e.detail = type == XCB_MOTION_NOTIFY ? 0 : 1; e.time = time_; e.root = s_->root; e.event = w_; e.event_x = int16_t(x); e.event_y = int16_t(y); e.state = state; e.same_screen = 1;
        xcb_send_event(c_, 0, w_, mask, reinterpret_cast<const char*>(&e)); sync(); pump(.03);
    }
    void press(int x, int y) { send(XCB_BUTTON_PRESS, x, y, 0, XCB_EVENT_MASK_BUTTON_PRESS); }
    void down(int x, int y, bool twice) { time_ += 1000; press(x, y); if (twice) { up(x, y); time_ += 100; press(x, y); } }
    void drag(int x, int y) { send(XCB_MOTION_NOTIFY, x, y, XCB_BUTTON_MASK_1, XCB_EVENT_MASK_POINTER_MOTION); }
    void up(int x, int y) { send(XCB_BUTTON_RELEASE, x, y, XCB_BUTTON_MASK_1, XCB_EVENT_MASK_BUTTON_RELEASE); }
    tresult PLUGIN_API resizeView(IPlugView* v, ViewRect* r) override { const uint32_t q[] = {uint32_t(r->getWidth()), uint32_t(r->getHeight())}; xcb_configure_window(c_, top_, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, q); sync(); return v->onSize(r); }
    void pump(double s) {
        const double end = now() + s;
        while (now() < end) {
            std::vector<pollfd> p; std::vector<Linux::IEventHandler*> h; for (auto& f : fds_) { p.push_back({f.second, POLLIN, 0}); h.push_back(f.first); }
            poll(p.data(), p.size(), 2); for (size_t i = 0; i < p.size(); ++i) if (p[i].revents && fds_.count(h[i])) h[i]->onFDIsSet(p[i].fd);
            const double t = now(); for (size_t i = 0; i < timers_.size(); ++i) if (t >= timers_[i].next) { timers_[i].next = t + timers_[i].every; timers_[i].h->onTimer(); }
        }
    }
    static double cpu() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return double(t.tv_sec) + double(t.tv_nsec) / 1e9; }
};
#endif
