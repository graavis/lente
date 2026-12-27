// Lente for Windows: the child window that shows the shared View.
#pragma once
#include "../ui/LenteView.h"
#include <windows.h>

namespace lente {
class Window {
public:
    static Window* create(HWND parent, int width, int height, ViewHost& host); // null if Windows refuses the window
    virtual ~Window() = default;
    virtual void resize(int width, int height) = 0;
};
} // namespace lente
