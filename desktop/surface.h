#pragma once
#include "vstgui/lib/cview.h"
namespace desktop {
class Instrument;
// Two Thor screens in one horizontal, proportionally resizable window.
inline constexpr int W = 1280, H = 450;
class Surface : public VSTGUI::CView {
  public:
    Surface() : CView({0, 0, W, H}) {}
    virtual void resume() = 0;
    virtual void suspend() = 0;
    virtual bool showsWires() const = 0;
};
Surface *makeSurface(Instrument &);
} // namespace desktop
