#pragma once
#import <AppKit/AppKit.h>
#include <stdexcept>

// Deliver a fresh object on each event so the recognizer must track identity,
// not the address of an NSTouch. This bypasses the OS and its gesture arbitration.
@interface TestDirectTouch : NSObject
@property(nonatomic) NSInteger number;
@property(nonatomic) NSPoint point;
@property(nonatomic) NSTimeInterval timestamp;
@end
@implementation TestDirectTouch
- (id)identity { return @(self.number); }
- (NSTouchType)type { return NSTouchTypeDirect; }
- (NSPoint)locationInView:(NSView *)view { return self.point; }
- (NSSet *)touchesMatchingPhase:(NSTouchPhase)phase inView:(NSView *)view {
    return [NSSet setWithObject:self];
}
@end

inline NSGestureRecognizer *directTouch(NSView *parent, NSInteger number, NSTouchPhase phase,
                                        double x, double y, double height) {
    NSView *view = parent.subviews.lastObject;
    for (NSGestureRecognizer *g in view.gestureRecognizers) {
        if (![NSStringFromClass(g.class) hasSuffix:@"_DirectTouch"]) continue;
        TestDirectTouch *finger = [[TestDirectTouch alloc] init];
        finger.number = number;
        double zoom = view.bounds.size.height / height;
        finger.point = NSMakePoint(x * zoom, (view.isFlipped ? y : height - y) * zoom);
        finger.timestamp = NSProcessInfo.processInfo.systemUptime;
        NSEvent *event = (NSEvent *)(id)finger;
        if (phase == NSTouchPhaseBegan) [g touchesBeganWithEvent:event];
        else if (phase == NSTouchPhaseMoved) [g touchesMovedWithEvent:event];
        else if (phase == NSTouchPhaseEnded) [g touchesEndedWithEvent:event];
        else [g touchesCancelledWithEvent:event];
#if !__has_feature(objc_arc)
        [finger release];
#endif
        return g;
    }
    throw std::runtime_error("No direct-touch recognizer attached to the plug-in view");
}
