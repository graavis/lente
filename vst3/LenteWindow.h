// Lente's VST3: the child window that shows the shared View. Each system has its own, in win/, mac/ and linux/.
#pragma once
#include "../ui/LenteView.h"

namespace Steinberg { class IPlugFrame; }

namespace lente {
class Window {
public:
    static Window* create(void* parent, int width, int height, ViewHost& host, Steinberg::IPlugFrame* frame); // null if the system refuses the window
    static double scaleOf(void* parent); // how much larger than normal things are on this screen, for a host that does not say
    virtual ~Window() = default;
    virtual void resize(int width, int height) = 0;
};
} // namespace lente
