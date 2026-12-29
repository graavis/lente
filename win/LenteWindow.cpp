// Lente for Windows: the child window that shows the shared View.
#include "../vst3/LenteWindow.h"
#include <memory>
#include <windows.h>
#include <windowsx.h>

namespace lente {
namespace {

HINSTANCE module() { // this plug-in, not the host
    static HMODULE m = [] { HMODULE h = nullptr; static const int here = 0; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&here), &h); return h; }();
    return m;
}
double seconds() { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return double(t.QuadPart) / double(f.QuadPart); }

class Child final : public Window {
public:
    explicit Child(ViewHost& h) : view_(h, 2) {} // 30 frames a second is plenty, and leaves an older PC alone
    ~Child() override { if (hwnd_) { KillTimer(hwnd_, 1); SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0); DestroyWindow(hwnd_); } UnregisterClassW(class_.c_str(), module()); drop(); }
    bool open(HWND parent, int w, int h) {
        class_ = L"Lente" + std::to_wstring(reinterpret_cast<uintptr_t>(this)); // a class of its own, so that nothing is left behind when the plug-in unloads
        WNDCLASSEXW c{}; c.cbSize = sizeof c; c.style = CS_DBLCLKS; c.lpfnWndProc = proc; c.hInstance = module(); c.lpszClassName = class_.c_str(); c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
        if (!RegisterClassExW(&c)) return false;
        hwnd_ = CreateWindowExW(0, class_.c_str(), L"Lente", WS_CHILD | WS_VISIBLE, 0, 0, w, h, parent, nullptr, module(), nullptr); if (!hwnd_) return false;
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this)); view_.resize(w, h); last_ = seconds(); tick(); SetTimer(hwnd_, 1, 15, nullptr); return true;
    }
    void resize(int w, int h) override { if (hwnd_) SetWindowPos(hwnd_, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); }

private:
    void tick() {
        const double now = seconds(), dt = now - last_; if ((dt < view_.interval() - .004 && !soon_) || !IsWindowVisible(hwnd_) || IsIconic(GetAncestor(hwnd_, GA_ROOT))) return;
        last_ = now; soon_ = false; const auto& parts = view_.tick(std::min(dt, .2)); const Canvas& c = view_.image(); if (parts.empty() || !shared(c)) return;
        GdiFlush(); // Windows may still be reading the last picture
        for (auto& r : parts) {
            for (int y = r.y0; y < r.y1; ++y) std::copy_n(&c.px[size_t(y) * size_t(c.w) + size_t(r.x0)], r.x1 - r.x0, bits_ + size_t(y) * size_t(c.w) + size_t(r.x0));
            const RECT q{r.x0, r.y0, r.x1, r.y1}; InvalidateRect(hwnd_, &q, FALSE);
        }
        UpdateWindow(hwnd_); view_.spent(seconds() - now);
    }
    // The picture in memory that Windows can copy from directly, so that a small change costs little however large the window is.
    bool shared(const Canvas& c) {
        if (dc_ && w_ == c.w && h_ == c.h) return true;
        drop(); BITMAPINFO b{}; b.bmiHeader.biSize = sizeof b.bmiHeader; b.bmiHeader.biWidth = c.w; b.bmiHeader.biHeight = -c.h; b.bmiHeader.biPlanes = 1; b.bmiHeader.biBitCount = 32; b.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr; bitmap_ = CreateDIBSection(nullptr, &b, DIB_RGB_COLORS, &bits, nullptr, 0); dc_ = CreateCompatibleDC(nullptr); if (!bitmap_ || !dc_) { drop(); return false; }
        before_ = SelectObject(dc_, bitmap_); bits_ = static_cast<uint32_t*>(bits); w_ = c.w; h_ = c.h; std::copy(c.px.begin(), c.px.end(), bits_); return true;
    }
    void drop() { if (dc_) { if (before_) SelectObject(dc_, before_); DeleteDC(dc_); } if (bitmap_) DeleteObject(bitmap_); dc_ = nullptr; bitmap_ = nullptr; before_ = nullptr; bits_ = nullptr; }
    void paint() {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd_, &ps); const RECT& r = ps.rcPaint;
        if (shared(view_.image())) BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, dc_, r.left, r.top, SRCCOPY); // only what changed
        EndPaint(hwnd_, &ps);
    }
    void changed() { soon_ = true; }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM a, LPARAM b) {
        Child* w = reinterpret_cast<Child*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (w) switch (m) {
            case WM_TIMER: w->tick(); return 0;
            case WM_PAINT: w->paint(); return 0;
            case WM_ERASEBKGND: return 1;
            case WM_SIZE: if (LOWORD(b) && HIWORD(b)) { w->view_.resize(LOWORD(b), HIWORD(b)); w->changed(); w->tick(); InvalidateRect(h, nullptr, FALSE); } return 0;
            case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
                SetCapture(h); w->view_.down(GET_X_LPARAM(b), GET_Y_LPARAM(b), m == WM_LBUTTONDBLCLK, (a & MK_CONTROL) != 0); w->changed(); return 0;
            case WM_MOUSEMOVE: w->view_.move(GET_X_LPARAM(b), GET_Y_LPARAM(b), (a & MK_SHIFT) != 0); if (w->view_.dragging()) w->changed(); return 0;
            case WM_LBUTTONUP: w->view_.up(); ReleaseCapture(); return 0;
            case WM_CAPTURECHANGED: w->view_.up(); return 0;
            case WM_MOUSEWHEEL: { POINT p{GET_X_LPARAM(b), GET_Y_LPARAM(b)}; ScreenToClient(h, &p); if (w->view_.wheel(p.x, p.y, GET_WHEEL_DELTA_WPARAM(a) / double(WHEEL_DELTA), (a & MK_SHIFT) != 0)) { w->changed(); return 0; } break; }
            case WM_NCDESTROY: w->hwnd_ = nullptr; break; // the host destroyed our parent first
        }
        return DefWindowProcW(h, m, a, b);
    }
    View view_; HWND hwnd_ = nullptr; std::wstring class_; double last_ = 0; bool soon_ = false;
    HDC dc_ = nullptr; HBITMAP bitmap_ = nullptr; HGDIOBJ before_ = nullptr; uint32_t* bits_ = nullptr; int w_ = 0, h_ = 0;
};

} // namespace

Window* Window::create(void* parent, int width, int height, ViewHost& host, Steinberg::IPlugFrame*) { auto w = std::make_unique<Child>(host); return w->open(HWND(parent), width, height) ? w.release() : nullptr; }

double Window::scaleOf(void* parent) {
    auto dpi = reinterpret_cast<UINT(WINAPI*)(HWND)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
    const UINT d = dpi ? dpi(HWND(parent)) : 96; return d ? d / 96. : 1;
}

} // namespace lente
