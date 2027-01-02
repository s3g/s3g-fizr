#pragma once
#include "thor_layout.h"
#include "native_touch.h"
#include "vstgui/lib/cview.h"
namespace desktop {
class Instrument;
class Surface : public VSTGUI::CView, public TouchSink {
  public:
    Surface() : CView({0, 0, W, H}) {}
    virtual void resume() = 0;
    virtual void suspend() = 0;
    virtual bool showsWires() const = 0;
};
Surface *makeSurface(Instrument &);
} // namespace desktop
