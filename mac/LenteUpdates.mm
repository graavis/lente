// The update notice on a Mac, for the Audio Unit and the VST3, which share what they remember.
// Used from the main thread only.
#include "../vst3/LenteUpdates.h"
#include "../src/Version.h"
#import <Cocoa/Cocoa.h>
#include <cstdlib>

namespace lente::updates {
static NSUserDefaults* store() { static NSUserDefaults* d = [[NSUserDefaults alloc] initWithSuiteName:@"lv.davis.lente.updates"]; return d; }
bool on() { return ![store() boolForKey:@"checksOff"]; }
void setOn(bool yes) { [store() setBool:!yes forKey:@"checksOff"]; if (yes) { [store() removeObjectForKey:@"skipped"]; [store() removeObjectForKey:@"lastCheck"]; look(); } }
static NSString* news() {
    if (!on()) return nil;
    const char* test = getenv("LENTE_TEST_LATEST"); NSString* v = test ? @(test) : [store() stringForKey:@"latest"]; // the variable is for the test host
    return v && [v compare:@LENTE_VERSION options:NSNumericSearch] == NSOrderedDescending && ![v isEqualToString:[store() stringForKey:@"skipped"]] ? v : nil;
}
std::string newer() { @autoreleasepool { NSString* v = news(); return v ? v.UTF8String : ""; } }
void skip() { if (NSString* v = news()) [store() setObject:v forKey:@"skipped"]; }
void look() {
    NSDate* last = [store() objectForKey:@"lastCheck"]; const double age = [last isKindOfClass:[NSDate class]] ? -last.timeIntervalSinceNow : 1e9; if (!on() || getenv("LENTE_TEST_LATEST") || (age >= 0 && age < 86400)) return;
    [store() setObject:[NSDate date] forKey:@"lastCheck"];
    NSURLSessionConfiguration* c = NSURLSessionConfiguration.ephemeralSessionConfiguration; c.timeoutIntervalForRequest = 10; c.HTTPAdditionalHeaders = @{@"User-Agent": @"Lente"}; NSURLSession* s = [NSURLSession sessionWithConfiguration:c];
    [[s dataTaskWithURL:[NSURL URLWithString:@"https://raw.githubusercontent.com/graavis/lente/main/src/Version.h"] completionHandler:^(NSData* data, NSURLResponse* r, NSError* e) {
        if (e || !data || data.length > 4096 || ![r isKindOfClass:[NSHTTPURLResponse class]] || ((NSHTTPURLResponse*)r).statusCode != 200) return;
        NSString* t = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]; if (!t) return;
        NSRegularExpression* x = [NSRegularExpression regularExpressionWithPattern:@"LENTE_VERSION \"([0-9]{1,3}(\\.[0-9]{1,3}){1,3})\"" options:0 error:nil];
        NSTextCheckingResult* m = [x firstMatchInString:t options:0 range:NSMakeRange(0, t.length)]; if (!m) return; NSString* v = [t substringWithRange:[m rangeAtIndex:1]];
        dispatch_async(dispatch_get_main_queue(), ^{ [store() setObject:v forKey:@"latest"]; });
    }] resume]; [s finishTasksAndInvalidate];
}
void openDownload() { [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"https://github.com/graavis/lente#install"]]; }
} // namespace lente::updates
