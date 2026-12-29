// Lente for Linux: the child window that shows the shared View. Plain X11 through xcb, which every Linux music app offers (under Wayland, through XWayland).
// It has its own connection to the screen, and the host's run loop calls it, so no thread is needed.
#include "../vst3/LenteWindow.h"
#include "pluginterfaces/gui/iplugview.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <xcb/xcb.h>

using namespace Steinberg;

namespace lente {
namespace {

double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
struct Free { void operator()(void* p) const { std::free(p); } };
template <class T> using Reply = std::unique_ptr<T, Free>;
xcb_screen_t* screenOf(xcb_connection_t* c, int n) { auto i = xcb_setup_roots_iterator(xcb_get_setup(c)); for (; n > 0 && i.rem > 1; --n) xcb_screen_next(&i); return i.rem ? i.data : nullptr; }

class Child;

// What the host's run loop holds on to. It outlives the window if the host is slow to let go.
class Caller final : public Linux::IEventHandler, public Linux::ITimerHandler {
public:
    explicit Caller(Child* w) : window(w) {}
    virtual ~Caller() = default;
    void PLUGIN_API onFDIsSet(Linux::FileDescriptor) override;
    void PLUGIN_API onTimer() override;
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        QUERY_INTERFACE(iid, obj, FUnknown::iid, Linux::IEventHandler) QUERY_INTERFACE(iid, obj, Linux::IEventHandler::iid, Linux::IEventHandler) QUERY_INTERFACE(iid, obj, Linux::ITimerHandler::iid, Linux::ITimerHandler)
        *obj = nullptr; return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++refs_; }
    uint32 PLUGIN_API release() override { const uint32 n = --refs_; if (!n) delete this; return n; }
    Child* window;
private:
    std::atomic<uint32> refs_{1};
};

class Child final : public Window {
public:
    explicit Child(ViewHost& h) : view_(h, 2) {} // 30 frames a second is plenty, and leaves an older PC alone
    ~Child() override {
        if (caller_) { caller_->window = nullptr; if (loop_) { loop_->unregisterTimer(caller_); loop_->unregisterEventHandler(caller_); } caller_->release(); }
        if (c_) { if (id_) xcb_destroy_window(c_, id_); xcb_flush(c_); xcb_disconnect(c_); }
    }
    bool open(xcb_window_t parent, int w, int h, IPlugFrame* frame) {
        loop_ = FUnknownPtr<Linux::IRunLoop>(frame); if (!loop_) return false;
        int n = 0; c_ = xcb_connect(nullptr, &n); if (xcb_connection_has_error(c_)) return false;
        const xcb_screen_t* s = screenOf(c_, n); const xcb_visualtype_t* v = s ? visual(s) : nullptr; if (!v || xcb_get_setup(c_)->image_byte_order != XCB_IMAGE_ORDER_LSB_FIRST) return false;
        const uint32_t map = xcb_generate_id(c_); xcb_create_colormap(c_, XCB_COLORMAP_ALLOC_NONE, map, s->root, v->visual_id);
        const uint32_t values[] = {0, XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_VISIBILITY_CHANGE | XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION, map};
        const xcb_window_t id = xcb_generate_id(c_); // no background: the picture covers everything, so nothing flickers
        const auto made = xcb_create_window_checked(c_, 24, id, parent, 0, 0, uint16_t(w), uint16_t(h), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, v->visual_id, XCB_CW_BORDER_PIXEL | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP, values);
        if (Reply<xcb_generic_error_t> e{xcb_request_check(c_, made)}) return false;
        id_ = id; gc_ = xcb_generate_id(c_); const uint32_t quiet = 0; xcb_create_gc(c_, gc_, id_, XCB_GC_GRAPHICS_EXPOSURES, &quiet);
        const Reply<xcb_intern_atom_reply_t> embed{xcb_intern_atom_reply(c_, xcb_intern_atom(c_, 0, 12, "_XEMBED_INFO"), nullptr)}; const uint32_t info[] = {0, 1}; // some hosts look for this: version 0, please show
        if (embed) xcb_change_property(c_, XCB_PROP_MODE_REPLACE, id_, embed->atom, embed->atom, 32, 2, info);
        view_.resize(w, h); last_ = seconds(); xcb_map_window(c_, id_); tick(); xcb_flush(c_);
        caller_ = new Caller(this); return loop_->registerEventHandler(caller_, xcb_get_file_descriptor(c_)) == kResultTrue && loop_->registerTimer(caller_, 15) == kResultTrue;
    }
    void resize(int w, int h) override {
        if (!id_ || w < 1 || h < 1) return;
        const uint32_t size[] = {uint32_t(w), uint32_t(h)}; xcb_configure_window(c_, id_, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size); view_.resize(w, h); soon_ = true; tick(); xcb_flush(c_);
    }
    void timer() { events(); tick(); } // events here too: some can be waiting inside xcb, where the host cannot see them

    void events() {
        const xcb_motion_notify_event_t* moved = nullptr; Reply<xcb_generic_event_t> keep; // only the last of many moves counts
        auto flush = [&] { if (moved) { if (view_.dragging() && !(moved->state & XCB_BUTTON_MASK_1)) view_.up(); view_.move(moved->event_x, moved->event_y, (moved->state & XCB_MOD_MASK_SHIFT) != 0); if (view_.dragging()) soon_ = true; moved = nullptr; } };
        while (Reply<xcb_generic_event_t> e{xcb_poll_for_event(c_)}) {
            const int type = e->response_type & 127;
            if (type == XCB_MOTION_NOTIFY) { keep = std::move(e); moved = reinterpret_cast<xcb_motion_notify_event_t*>(keep.get()); continue; }
            flush();
            if (type == XCB_BUTTON_PRESS) {
                const auto& b = *reinterpret_cast<xcb_button_press_event_t*>(e.get()); const int x = b.event_x, y = b.event_y;
                if (b.detail == 1) {
                    const bool twice = b.time - clicked_ < 400 && std::abs(x - x_) < 5 && std::abs(y - y_) < 5; clicked_ = twice ? b.time - 1000 : b.time; x_ = x; y_ = y;
                    view_.down(x, y, twice, (b.state & XCB_MOD_MASK_CONTROL) != 0); soon_ = true;
                } else if (b.detail == 4 || b.detail == 5) { if (view_.wheel(x, y, b.detail == 4 ? 1 : -1, (b.state & XCB_MOD_MASK_SHIFT) != 0)) soon_ = true; }
            } else if (type == XCB_BUTTON_RELEASE) { if (reinterpret_cast<xcb_button_release_event_t*>(e.get())->detail == 1) view_.up(); }
            else if (type == XCB_EXPOSE) { const auto& r = *reinterpret_cast<xcb_expose_event_t*>(e.get()); put({r.x, r.y, r.x + r.width, r.y + r.height}); }
            else if (type == XCB_VISIBILITY_NOTIFY) covered_ = reinterpret_cast<xcb_visibility_notify_event_t*>(e.get())->state == XCB_VISIBILITY_FULLY_OBSCURED;
            else if (type == XCB_DESTROY_NOTIFY && reinterpret_cast<xcb_destroy_notify_event_t*>(e.get())->window == id_) id_ = 0; // the host destroyed our parent first
        }
        flush(); xcb_flush(c_);
    }

private:
    static const xcb_visualtype_t* visual(const xcb_screen_t* s) { // 24 bits of plain red, green and blue, also when the desktop itself uses something else
        for (auto d = xcb_screen_allowed_depths_iterator(s); d.rem; xcb_depth_next(&d)) if (d.data->depth == 24)
            for (auto v = xcb_depth_visuals_iterator(d.data); v.rem; xcb_visualtype_next(&v)) if (v.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR && v.data->red_mask == 0xff0000 && v.data->green_mask == 0xff00 && v.data->blue_mask == 0xff) return v.data;
        return nullptr;
    }
    bool visible(double now) { // in a closed or minimised window nothing needs painting; X does not tell, so ask now and then
        if (now - asked_ > .5) { asked_ = now; const Reply<xcb_get_window_attributes_reply_t> a{xcb_get_window_attributes_reply(c_, xcb_get_window_attributes(c_, id_), nullptr)}; shown_ = a && a->map_state == XCB_MAP_STATE_VIEWABLE; }
        return shown_ && !covered_;
    }
    void tick() {
        const double now = seconds(), dt = now - last_; if (!id_ || (dt < view_.interval() - .004 && !soon_) || xcb_connection_has_error(c_) || !visible(now)) return;
        last_ = now; soon_ = false; const auto& parts = view_.tick(std::min(dt, .2)); if (parts.empty()) return;
        for (auto& r : parts) put(r);
        xcb_flush(c_); view_.spent(seconds() - now);
    }
    void put(IRect r) { // sends a part of the picture, in pieces that every X server accepts
        const Canvas& c = view_.image(); r = {std::max(0, r.x0), std::max(0, r.y0), std::min(c.w, r.x1), std::min(c.h, r.y1)}; if (!id_ || r.empty()) return;
        const int w = r.x1 - r.x0, rows = std::max(1, 60000 / w); // 240 kB at most
        for (int y = r.y0; y < r.y1; y += rows) {
            const int n = std::min(rows, r.y1 - y); piece_.resize(size_t(w) * size_t(n)); for (int i = 0; i < n; ++i) std::copy_n(&c.px[size_t(y + i) * size_t(c.w) + size_t(r.x0)], w, &piece_[size_t(i) * size_t(w)]);
            xcb_put_image(c_, XCB_IMAGE_FORMAT_Z_PIXMAP, id_, gc_, uint16_t(w), uint16_t(n), int16_t(r.x0), int16_t(y), 0, 24, uint32_t(piece_.size() * 4), reinterpret_cast<const uint8_t*>(piece_.data()));
        }
    }
    View view_; IPtr<Linux::IRunLoop> loop_; Caller* caller_ = nullptr; xcb_connection_t* c_ = nullptr; xcb_window_t id_ = 0; xcb_gcontext_t gc_ = 0; std::vector<uint32_t> piece_;
    double last_ = 0, asked_ = -1; bool soon_ = false, shown_ = true, covered_ = false; xcb_timestamp_t clicked_ = 0; int x_ = -99, y_ = -99;
};

void Caller::onFDIsSet(Linux::FileDescriptor) { if (window) window->events(); }
void Caller::onTimer() { if (window) window->timer(); }

} // namespace

Window* Window::create(void* parent, int width, int height, ViewHost& host, IPlugFrame* frame) { auto w = std::make_unique<Child>(host); return w->open(xcb_window_t(reinterpret_cast<uintptr_t>(parent)), width, height, frame) ? w.release() : nullptr; }

double Window::scaleOf(void*) { // the "Xft.dpi" setting, which desktops keep up to date and most programs follow
    int n = 0; double scale = 1; xcb_connection_t* c = xcb_connect(nullptr, &n); const xcb_screen_t* s = xcb_connection_has_error(c) ? nullptr : screenOf(c, n);
    if (s) if (const Reply<xcb_get_property_reply_t> r{xcb_get_property_reply(c, xcb_get_property(c, 0, s->root, XCB_ATOM_RESOURCE_MANAGER, XCB_ATOM_STRING, 0, 65536), nullptr)}) {
        const std::string all = "\n" + std::string(static_cast<const char*>(xcb_get_property_value(r.get())), size_t(xcb_get_property_value_length(r.get()))); const size_t at = all.find("\nXft.dpi:");
        if (at != std::string::npos) { const int dpi = std::atoi(all.c_str() + at + 9); if (dpi >= 96 && dpi <= 384) scale = dpi / 96.; }
    }
    xcb_disconnect(c); return scale;
}

} // namespace lente
