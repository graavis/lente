// The window on a Mac, for the Audio Unit and the VST3 alike.
#pragma once
#import <Cocoa/Cocoa.h>
#include <memory>
#include "../ui/LenteView.h"

// All plug-ins in an app share one list of Objective-C class names, so the Audio Unit, the VST3 and every version need names of their own.
// build.sh sets LENTE_TAG, such as 2_3_0_AU.
#define LENTE_JOIN2(a, b) a##_##b
#define LENTE_JOIN(a, b) LENTE_JOIN2(a, b)
#define LENTE_CLASS(name) LENTE_JOIN(name, LENTE_TAG)
#define LenteView LENTE_CLASS(LenteView)

@interface LenteView : NSView
- (instancetype)initWithHost:(std::shared_ptr<lente::ViewHost>)host;
- (void)close; // takes it off the screen; it never calls the host again
@end
