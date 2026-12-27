#include "LenteWindow.h"
#include <memory>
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
    explicit Child(ViewHost& h) : view_(h) {}
    ~Child() override { if (hwnd_) { KillTimer(hwnd_, 1); SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0); DestroyWindow(hwnd_); } UnregisterClassW(class_.c_str(), module()); }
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
        const double now = seconds(), dt = now - last_; if (dt < View::kFrame * .9 && !soon_) return;
        last_ = now; soon_ = false;
        for (auto& r : view_.tick(std::min(dt, .2))) { const RECT q{r.x0, r.y0, r.x1, r.y1}; InvalidateRect(hwnd_, &q, FALSE); }
    }
    void paint() {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd_, &ps); const Canvas& c = view_.image();
        BITMAPINFO b{}; b.bmiHeader.biSize = sizeof b.bmiHeader; b.bmiHeader.biWidth = c.w; b.bmiHeader.biHeight = -c.h; b.bmiHeader.biPlanes = 1; b.bmiHeader.biBitCount = 32; b.bmiHeader.biCompression = BI_RGB;
        if (c.w > 0) SetDIBitsToDevice(dc, 0, 0, DWORD(c.w), DWORD(c.h), 0, 0, 0, UINT(c.h), c.px.data(), &b, DIB_RGB_COLORS); // Windows leaves out what did not change
        EndPaint(hwnd_, &ps);
    }
    void changed() { soon_ = true; }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM a, LPARAM b) {
        Child* w = reinterpret_cast<Child*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (w) switch (m) {
            case WM_TIMER: w->tick(); return 0;
            case WM_PAINT: w->paint(); return 0;
            case WM_ERASEBKGND: return 1;
            case WM_SIZE: if (LOWORD(b) && HIWORD(b)) { w->view_.resize(LOWORD(b), HIWORD(b)); w->changed(); w->tick(); } return 0;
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
};

} // namespace

Window* Window::create(HWND parent, int width, int height, ViewHost& host) { auto w = std::make_unique<Child>(host); return w->open(parent, width, height) ? w.release() : nullptr; }

} // namespace lente
