#import <AppKit/AppKit.h>
#include "native_touch.h"

// Each format has a distinct Objective-C class name. A DAW can load both
// bundles and both instruments into the same Objective-C runtime.
@interface S3GTouchRecognizer : NSGestureRecognizer <NSGestureRecognizerDelegate> {
    NSMutableDictionary *_keys;
    uint64_t _nextID;
    NSPoint _lastLocation;
}
@property(nonatomic, assign) desktop::TouchInput *input;
@end

@implementation S3GTouchRecognizer
- (BOOL)gestureRecognizer:(NSGestureRecognizer *)g shouldAttemptToRecognizeWithEvent:(NSEvent *)event {
    // This delegate method filters pointer input. Direct touches are filtered separately.
    return NO;
}
- (BOOL)gestureRecognizer:(NSGestureRecognizer *)g shouldReceiveTouch:(NSTouch *)touch {
    return touch.type == NSTouchTypeDirect;
}
- (NSPoint)locationInView:(NSView *)view {
    return view ? [view convertPoint:_lastLocation fromView:nil] : _lastLocation;
}
- (void)cancelContacts {
    if (_input) _input->cancel();
    [_keys removeAllObjects];
}
- (void)resigned:(NSNotification *)note {
    if (note.object == self.view.window || note.object == NSApp) {
        if (_input) _input->focusLost();
        [_keys removeAllObjects];
        if (self.state == NSGestureRecognizerStateBegan || self.state == NSGestureRecognizerStateChanged)
            self.state = NSGestureRecognizerStateCancelled;
    }
}
- (void)reset {
    if (_keys.count) [self cancelContacts];
    [super reset];
}
- (void)handle:(NSEvent *)event matching:(NSTouchPhase)mask phase:(desktop::Phase)phase {
    NSView *view = self.view;
    if (!view || !_input) return;
    if (!_keys) _keys = [NSMutableDictionary dictionary];
    for (NSTouch *t in [event touchesMatchingPhase:mask inView:view]) {
        if (t.type != NSTouchTypeDirect || !_input) continue;
        id key = t.identity;
        if (phase == desktop::Phase::Down) _keys[key] = @(++_nextID);
        NSNumber *token = _keys[key];
        if (!token) continue;
        if (phase == desktop::Phase::Up || phase == desktop::Phase::Cancel)
            [_keys removeObjectForKey:key];
        NSPoint p = [t locationInView:view];
        _lastLocation = [view convertPoint:p toView:nil];
        NSRect b = view.bounds;
        _input->input(token.unsignedLongLongValue, phase, p.x - NSMinX(b),
                      view.isFlipped ? p.y - NSMinY(b) : NSMaxY(b) - p.y,
                      (int64_t)(event.timestamp * 1000.));
    }
    if (!_input) return;
    if (_keys.count) {
        self.state = self.state == NSGestureRecognizerStatePossible
            ? NSGestureRecognizerStateBegan : NSGestureRecognizerStateChanged;
    } else if (self.state == NSGestureRecognizerStateBegan || self.state == NSGestureRecognizerStateChanged) {
        self.state = phase == desktop::Phase::Cancel
            ? NSGestureRecognizerStateCancelled : NSGestureRecognizerStateEnded;
    }
}
- (void)touchesBeganWithEvent:(NSEvent *)event {
    [self handle:event matching:NSTouchPhaseBegan phase:desktop::Phase::Down];
}
- (void)touchesMovedWithEvent:(NSEvent *)event {
    [self handle:event matching:NSTouchPhaseMoved phase:desktop::Phase::Move];
}
- (void)touchesEndedWithEvent:(NSEvent *)event {
    [self handle:event matching:NSTouchPhaseEnded phase:desktop::Phase::Up];
}
- (void)touchesCancelledWithEvent:(NSEvent *)event {
    [self handle:event matching:NSTouchPhaseCancelled phase:desktop::Phase::Cancel];
    if (!event) [self cancelContacts];
}
@end

namespace desktop {
void TouchInput::attach(void *child) {
    NSView *view = (__bridge NSView *)child;
    if (!view || native) return;
    auto *g = [[S3GTouchRecognizer alloc] initWithTarget:nil action:nil];
    g.input = this;
    g.delegate = g;
    g.allowedTouchTypes = NSTouchTypeMaskDirect;
    [view addGestureRecognizer:g];
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    [center addObserver:g selector:@selector(resigned:) name:NSWindowDidResignKeyNotification object:nil];
    [center addObserver:g selector:@selector(resigned:) name:NSApplicationDidResignActiveNotification object:NSApp];
    native = (__bridge_retained void *)g;
}
void TouchInput::detach() {
    if (!native) return;
    auto *g = (__bridge_transfer S3GTouchRecognizer *)native;
    native = nullptr;
    [NSNotificationCenter.defaultCenter removeObserver:g];
    g.input = nullptr;
    [g.view removeGestureRecognizer:g];
    cancel();
}
} // namespace desktop
