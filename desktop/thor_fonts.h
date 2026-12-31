#pragma once
#include "vstgui/lib/cfont.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#ifdef __APPLE__
#include "vstgui/lib/platform/mac/cfontmac.h"
#endif

namespace desktop {
using namespace VSTGUI;
#ifdef __APPLE__
// CoreTextFont normally searches by *family*. Both Android faces are in
// IBM Plex Mono, so a weight appended to that name can silently pick Helvetica.
// Use the actual bundle faces without changing the host's font selection.
CGFontRef fizrFace(bool medium);
struct PlexPlatformFont final : CoreTextFont {
  PlexPlatformFont(double size, bool medium)
      : CoreTextFont("IBM Plex Mono", size, 0) {
    auto file = fizrFace(medium);
    auto face = file
                    ? CTFontCreateWithGraphicsFont(file, size, nullptr, nullptr)
                    : nullptr;
    if (face) {
      if (fontRef)
        CFRelease(fontRef);
      fontRef = face;
      ascent = CTFontGetAscent(face);
      descent = CTFontGetDescent(face);
      leading = CTFontGetLeading(face);
      capHeight = CTFontGetCapHeight(face);
    }
    if (std::getenv("FIZR_EDITOR_AUDIT")) {
      auto ps = fontRef ? CTFontCopyPostScriptName(fontRef) : nullptr;
      char name[128]{};
      if (ps) {
        CFStringGetCString(ps, name, sizeof(name), kCFStringEncodingUTF8);
        CFRelease(ps);
      }
      std::fprintf(stderr, "FIZR_FONT %s %.2f %s %s\n",
                   medium ? "Medium" : "Regular", size, name,
                   face ? "bundle" : "fallback");
    }
  }
};
struct PlexFont final : CFontDesc {
  PlexFont(double size, bool medium)
      : CFontDesc(medium ? "IBM Plex Mono Medm" : "IBM Plex Mono", size) {
    platformFont = makeOwned<PlexPlatformFont>(size, medium);
  }
};
#endif
class ThorFonts {
  std::map<std::pair<double, bool>, SharedPointer<CFontDesc>> cache;

public:
  CFontDesc *get(double size, bool medium = false) {
    auto &f = cache[{size, medium}];
    if (!f) {
#ifdef __APPLE__
      f = owned(new PlexFont(size, medium));
#else
      f = owned(
          new CFontDesc(medium ? "IBM Plex Mono Medm" : "IBM Plex Mono", size));
#endif
    }
    return f.get();
  }
};
} // namespace desktop
