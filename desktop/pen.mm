#import <AppKit/AppKit.h>
#include <cmath>
#include <cstdint>

namespace desktop {
// VSTGUI only exposes position and time. Accept pressure only for a
// corresponding tablet event. Ordinary mouse clicks can report 1.0 too.
float penPressure(uint64_t stamp) {
  NSEvent *e = [NSApp currentEvent];
  if (!e || std::abs(e.timestamp * 1000. - double(stamp)) >= 1.01)
    return -1;
  if (e.type != NSEventTypeLeftMouseDown && e.type != NSEventTypeLeftMouseDragged)
    return -1;
  return e.subtype == NSEventSubtypeTabletPoint ? e.pressure : -1;
}
} // namespace desktop
