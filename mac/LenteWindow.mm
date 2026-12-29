// Lente's VST3 on a Mac: puts the view into the window that the host gives.
#include "../vst3/LenteWindow.h"
#include "LenteMacView.h"

namespace lente {
namespace {
class Child final : public Window {
public:
    Child(NSView* parent, int w, int h, ViewHost& host) {
        view_ = [[LenteView alloc] initWithHost:std::shared_ptr<ViewHost>(&host, [](ViewHost*) {})]; // the plug-in outlives its window
        view_.frame = NSMakeRect(0, 0, w, h); [parent addSubview:view_];
    }
    ~Child() override { @autoreleasepool { [view_ close]; view_ = nil; } }
    void resize(int w, int h) override { [view_ setFrameSize:NSMakeSize(w, h)]; }
private:
    LenteView* view_;
};
} // namespace

Window* Window::create(void* parent, int width, int height, ViewHost& host, Steinberg::IPlugFrame*) { @autoreleasepool { return new Child((__bridge NSView*)parent, width, height, host); } }
double Window::scaleOf(void*) { return 1; } // sizes are in points, and macOS does the rest
} // namespace lente
