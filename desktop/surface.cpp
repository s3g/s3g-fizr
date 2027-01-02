#include "surface.h"
#include "thor_fonts.h"
#include "display_preferences.h"
#include "instrument.h"
#include "sound_fields.h"
#include "spectrum.h"
#include "stereo_scope.h"
#include "bay.h"
#include "patch_roll.h"
#include <optional>
#include <random>
#include <set>
#include "thor_schema.h"
#include "vstgui/lib/cbitmap.h"
#include "vstgui/lib/controls/ctextedit.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/cfileselector.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/cgraphicspath.h"
#include "vstgui/lib/events.h"
#include <cstdio>
#include <chrono>
#include <fstream>

namespace desktop {
#ifdef __APPLE__
float penPressure(uint64_t);
#else
static float penPressure(uint64_t) { return -1; }
#endif
using namespace VSTGUI;
using namespace fizr;
namespace {
// Upper screen uses FizrPatchView's 960 x 540 drawing coordinates.
constexpr double scale = H / 540., split = thorLayout::upperWidth / scale;
// Same 17 point margin on either side of the control panel as ROUT.
constexpr double left = split + 17 / scale, right = (W - 17) / scale;
constexpr double headerTop = 17 / scale, headerBottom = 61 / scale;
constexpr CColor back{19, 22, 20, 255}, panel{29, 35, 30, 255}, plot{16, 20, 17, 255}, rule{58, 69, 59, 255},
    dim{164, 177, 165, 255}, text{234, 240, 229, 255}, hit{216, 241, 166, 255}, pos{239, 165, 115, 255},
    neg{128, 205, 219, 255}, modPos{199, 162, 240, 255}, modNeg{132, 202, 146, 255}, active{47, 61, 47, 255},
    recordPink{255, 168, 155, 255}, recordText{235, 130, 119, 255}, liveText{142, 230, 206, 255},
    blue{41, 55, 71, 255}, selectedBlue{61, 83, 104, 255};
constexpr const char *engines[] = {"CIRCUIT", "FISSURE", "SHIFT", "RING",    "PICKUP", "VLF",
                                   "BLEED",   "DAWN",    "HISS",  "DIVIDER", "TUNER",  "REMANENCE"};
constexpr int brushX = -2, brushY = -3, fadeDial = -4, amountDial = -5, lengthDial = -6, recallDial = -7,
              rateDial = -8, variationDial = -9, stepDial = -32;
enum class Page { Patch, Nodes, Motion, Scenes, Setup, Mix, Fx };
enum class View {
    Grid,
    Wires,
    Meters,
    Relay,
    Mixer,
    Sends,
    Pan,
    Browser,
    Sound,
    Bay,
    Arrangement,
    Library,
    Factory,
    PickScene,
    Name,
    Delete,
    CopySound,
    ManageScene,
    Shortcuts,
    Daw
};
enum class Action {
    Page,
    Settings,
    HelperText,
    ResetReport,
    DawOutputs,
    DawOption,
    View,
    Brush,
    Layer,
    Paint,
    Flip,
    Clear,
    Node,
    EngineMenu,
    Family,
    Candidate,
    Load,
    Choice,
    Scene,
    ScenePage,
    Sequence,
    Working,
    Clip,
    ClipPage,
    EditClipControls,
    Run,
    Strike,
    Fracture,
    Panic,
    Import,
    Fx,
    Meter,
    Param,
    RelayKind,
    Travel,
    Hop,
    ResetPan,
    PatchTab,
    NodeTab,
    MotionTab,
    Structure,
    Apply,
    Restore,
    RandomMenu,
    Roll,
    Record,
    EnableClip,
    ClearClip,
    UndoClip,
    Rewind,
    BaySlot,
    BayKind,
    ChooseKind,
    BayOps,
    GrainPage,
    Unpatch,
    SceneStore,
    Library,
    Factory,
    LibrarySlot,
    RecallScene,
    Rename,
    Delete,
    Confirm,
    Cancel,
    SaveFile,
    SeqAdd,
    SeqRemove,
    SeqPick,
    SeqMark,
    SeqMove,
    SeqPage,
    SeqTransport,
    PickSlot,
    SoundCopy,
    Paste,
    ResetSound
};
enum class Style { Tab, Button, Scene, Fader, Vertical, List };
struct Control {
    CRect box;
    std::string title;
    Action action;
    int arg = 0, setting = 0;
    Style style = Style::Button;
};
void fill(CDrawContext *c, CRect r, CColor color) {
    c->setFillColor(color);
    c->drawRect(r, kDrawFilled);
}
void edge(CDrawContext *c, CRect r, CColor color, double w = 1) {
    c->setFrameColor(color);
    c->setLineWidth(w);
    c->drawRect(r, kDrawStroked);
}
void line(CDrawContext *c, double x0, double y0, double x1, double y1, CColor color, double w = 1) {
    c->setFrameColor(color);
    c->setLineWidth(w);
    c->drawLine({x0, y0}, {x1, y1});
}
CColor alpha(CColor color, int opacity) {
    color.alpha = uint8_t(std::clamp(opacity, 0, 255));
    return color;
}
CColor polarity(int v, bool modulation = false) {
    return !v ? dim : modulation ? (v > 0 ? modPos : modNeg) : (v > 0 ? pos : neg);
}
std::string number(int v) { return std::to_string(v); }
std::string sign(int v) { return (v > 0 ? "+" : "") + number(v); }
std::string decimal(double v, const char *format) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), format, v);
    return buf;
}
std::string db(float amplitude) {
    return amplitude > 0.0001f ? decimal(20. * std::log10(amplitude), "%.1f dBFS") : "−∞ dBFS";
}
double portY(int n) { return 57. + 62 * n; }
double cableX(double t) {
    const double u = 1 - t;
    return 62. + 428. * (3 * u * u * t * .38 + 3 * u * t * t * .62 + t * t * t);
}
double cableY(int r, double t) { return portY(r % 8) + (portY(r / 8) - portY(r % 8)) * t * t * (3 - 2 * t); }
CRect cell(int index) {
    double x = 52 + 59 * (index % 8), y = 40 + 59 * (index / 8);
    return {x, y, x + 59, y + 59};
}
CRect slot(double x0, double x1, double y, double h, int i, int n) {
    constexpr double gap = 4 / scale;
    double w = (x1 - x0 + gap) / n;
    return {x0 + i * w, y, x0 + (i + 1) * w - gap, y + h};
}
constexpr double panX = 747, panY = 258, panRadius = 121;
constexpr CRect xy{606, 137, 888, 419};
class ThorSurface final : public Surface {
  public:
    explicit ThorSurface(Instrument &instrument) : f(instrument) {
        levelDb.fill(-90.f);
        setWantsIdle(true);
        setWantsFocus(true);
        refreshProject();
        const auto &saved = f.position;
        if (saved.project.lock() == imported) {
            page = Page(saved.page);
            view = View(saved.view);
            matrix = View(saved.matrix);
            route = saved.nodeRoute;
            bGain = saved.brushGain;
            bMod = saved.brushMod;
            fxTab = saved.fx;
            meterPage = saved.meters;
            scenePage = saved.scenes;
            family = saved.family;
            candidate = saved.candidate;
            routePad = saved.routePad;
            mod = saved.mod;
            clips = saved.clips;
            patchTab = saved.patchTab;
            motionTab = saved.motionTab;
            shape = saved.shape;
            amount = saved.amount;
            insertSlot = saved.insertSlot;
            grainPage = saved.grainPage;
            sendFocus = saved.sendFocus;
            mixView = View(saved.mixView);
            lastClipPage = Page(saved.clipPage);
            lastClipView = View(saved.clipView);
            lastClipFx = saved.clipFx;
            emptySlot = saved.emptySlot;
            variation = saved.variation;
            rebuild();
        }
    }
    ~ThorSurface() override {
        closeName();
        f.position = {imported,
                      int(page),
                      int(view == View::CopySound ? copyReturn
                          : view == View::PickScene ? View::Arrangement
                          : view == View::Name ? nameReturn
                          : view == View::Delete || view == View::ManageScene ? View::Library : view),
                      int(matrix),
                      route,
                      bGain,
                      bMod,
                      fxTab,
                      meterPage,
                      scenePage,
                      family,
                      candidate,
                      routePad,
                      mod,
                      clips,
                      patchTab,
                      motionTab,
                      shape,
                      amount,
                      insertSlot,
                      grainPage,
                      sendFocus,
                      int(mixView),
                      int(lastClipPage),
                      int(lastClipView),
                      lastClipFx,
                      emptySlot, variation};
        finish();
        f.nodeTap.enable(false);
        f.outputTap.enable(false);
        life.reset();
        if (picker)
            picker->cancel();
    }
    void resume() override {
        helpers = showHelperText();
        refreshProject();
        rebuild();
    }
    void suspend() override {
        if (nameEdit) {
            closeName();
            view = nameReturn;
        }
        if (view == View::CopySound)
            view = copyReturn;
        finish();
        f.nodeTap.enable(false);
        f.outputTap.enable(false);
    }
    void takeFocus() override {
        Surface::takeFocus();
        helpers = showHelperText();
        invalid();
    }
    bool showsWires() const override { return wireSurface() && !mod; }
    void onIdle() override {
        if (!isVisible())
            return;
        // Some hosts defer main-thread callbacks while a window is open.
        f.finishLaunch();
        if (seenLaunch != f.launchGeneration && !busy() && !nameEdit) {
            seenLaunch = f.launchGeneration;
            emptySlot = -1;
            scenePage = std::max(0, currentSlot()) / 8;
            routeRamps = {};
            linkedFaders.clear();
            pendingPan = keyboardControl = -1;
            refreshProject();
            rebuild();
        }
        const auto now = nowMs();
        const auto serial = f.editSerial();
        // Keep automation, meter decay, short-lived feedback and wire ramps
        // animated. Park static surfaces between input or project changes.
        if (f.running.load() || f.manual() || f.recording() || busy() ||
            imported != f.current().project || serial != displaySerial ||
            f.meters[AudioMeters].load(std::memory_order_relaxed) > .0001f ||
            shownRecording != f.recording() || settingsOpen)
            animateUntil = now + 1050.;
        if (now > animateUntil && now < nextRefresh)
            return;
        nextRefresh = now + 250.;
        displaySerial = serial;
        refreshProject();
        if (view == View::CopySound && !copyCurrent()) {
            view = copyReturn;
            if (view == View::Browser) {
                candidate = val(nodeId(0));
                family = familyOf[candidate];
            }
            rebuild();
        }
        if (view == View::Sound && !busy() &&
            (shownKind != val(nodeId(0)) || shownLink != independent()))
            rebuild();
        if (!busy() &&
            ((!clips && page == Page::Patch && patchTab == 2 && shownEffect != val(BusInsert)) ||
             (!clips && view == View::Bay && shownEffect != val(bay::slot(node(), insertSlot)))))
            rebuild();
        if (shownRecording != f.recording())
            rebuild();
        if (undoScene != currentSlot()) {
            bayOp = 0;
            undoShape.clear();
            undoRoll.reset();
            undoBay.reset();
            undoScene = currentSlot();
        }
        if (view == View::Meters)
            sampleMeters();
        if (view == View::Relay) {
            for (int n = 0; n < 8; ++n)
                relayTrace[n][relayHead] =
                    std::min(1.f, std::sqrt(std::max(0.f, 2.f * f.meters[MeterOffset + n].load())));
            relayHead = (relayHead + 1) % 96;
        }
        invalid();
    }
    void draw(CDrawContext *c) override;
    void contact(const Contact &) override;
    void onMouseDownEvent(MouseDownEvent &) override;
    bool navigate(char32_t key) {
        if (busy() || view == View::Delete || view == View::Name || confirmClear) return false;
        if (key >= 'A' && key <= 'Z') key += 'a' - 'A';
        auto go = [&](Action action, int arg=0) { activate({{}, "", action, arg}); };
        auto section = [&](Page p) { go(Action::Page, int(p)); };
        auto screen = [&](View v) { go(Action::View, int(v)); };
        switch (key) {
        case '1': case '2': case '3': case '4':
            if (page == Page::Mix && mixView == View::Pan) mixView = View::Mixer;
            screen(View(key-'1'));
            break;
        case 'u': case 'd': case 'k':
            section(Page::Setup);
            settingsOpen = key != 'u';
            if (settingsOpen) screen(key == 'd' ? View::Daw : View::Shortcuts);
            break;
        case 'l': section(Page::Scenes); break;
        case 'm': case 's':
            section(Page::Mix);
            if (key == 's') screen(View::Sends);
            break;
        case 'i': section(Page::Nodes); go(Action::NodeTab,1); break;
        case 'b': section(Page::Nodes); go(Action::EngineMenu); break;
        case 'e': section(Page::Nodes); screen(View::Sound); break;
        case 'c': go(Action::ClipPage); break;
        case 'f': section(Page::Fx); break;
        default: return false;
        }
        keyboardControl = -1;
        rebuild();
        return true;
    }
    void onKeyboardEvent(KeyboardEvent &e) override {
        if (e.type != EventType::KeyDown || nameEdit || !getFrame() || getFrame()->getFocusView() != this)
            return;
        if (busy()) {
            if (e.virt == VirtualKey::Escape) {
                finish();
                invalid();
                e.consumed = true;
            }
            return;
        }
        if (!e.isRepeat && e.modifiers.is(ModifierKey::None) && navigate(e.character)) {
            e.consumed = true;
            return;
        }
        if (e.virt == VirtualKey::Escape) {
            if (!linkedFaders.empty() && (view == View::Mixer || view == View::Sends)) {
                linkedFaders.clear();
                invalid();
                e.consumed = true;
                return;
            }
            keyboardControl = -1;
            if (clips)
                clips = false;
            else if (view == View::Daw || view == View::Shortcuts)
                view = matrix;
            else if (page == Page::Setup && settingsOpen)
                settingsOpen = false;
            else if (authorView())
                authorAction({{}, "", Action::Cancel});
            else if (randomMenu)
                randomMenu = false;
            else if (view == View::Bay && chooser)
                chooser = false;
            else if (view == View::Bay && bayOp)
                bayOp = 0;
            else if (view == View::Bay && (wireDest >= 0 || wireSource >= 0))
                wireDest = wireSource = -1;
            else if (view != matrix)
                view = matrix;
            else if (page == Page::Patch && patchTab)
                patchTab = 0;
            else if (page == Page::Motion && motionTab)
                motionTab = 0;
            else if (page == Page::Fx && fxTab)
                fxTab = 0;
            else if (page == Page::Mix && mixView != View::Mixer)
                mixView = view = View::Mixer;
            else
                return;
        } else if (e.virt == VirtualKey::Tab && !controls.empty()) {
            int count = int(controls.size()), dir = e.modifiers.has(ModifierKey::Shift) ? -1 : 1;
            if (keyboardControl < 0)
                keyboardControl = dir > 0 ? -1 : 0;
            for (int i = 0; i < count; ++i) {
                keyboardControl = (keyboardControl + dir + count) % count;
                const auto &next = controls[keyboardControl];
                if (!disabled(next)) {
                    if (view == View::Sound && next.box.left < left && next.action == Action::Param)
                        selectedField = next.arg;
                    break;
                }
            }
        } else if (keyboardControl >= 0 && keyboardControl < int(controls.size())) {
            auto a = controls[keyboardControl];
            if (disabled(a))
                return;
            if (e.virt == VirtualKey::Return && a.action != Action::Param) {
                const auto oldView = view;
                keyboardControl = -1;
                f.beginClipGesture();
                activate(a);
                auto focus = std::find_if(controls.begin(), controls.end(), [&](const Control &next) {
                    if (oldView == view)
                        return sameButton(next, a);
                    if (view == View::CopySound)
                        return next.action == Action::Cancel;
                    return oldView == View::CopySound && next.action == Action::SoundCopy;
                });
                if (focus != controls.end())
                    keyboardControl = int(focus - controls.begin());
            } else if (a.action == Action::Param &&
                       (e.virt == VirtualKey::Right || e.virt == VirtualKey::Left)) {
                f.beginClipGesture();
                set(a.arg, std::clamp(val(a.arg) + (e.virt == VirtualKey::Right ? 1 : -1), minimum(a.arg),
                                      maximum(a.arg)));
            } else
                return;
        } else if (view == View::Arrangement && imported->sequence.length &&
                   (e.virt == VirtualKey::Up || e.virt == VirtualKey::Down)) {
            editStep =
                std::clamp(editStep + (e.virt == VirtualKey::Up ? -1 : 1), 0, imported->sequence.length - 1);
            stepPage = editStep / 5;
        } else if (view == View::Sound && selectedField >= 0 &&
                   (e.virt == VirtualKey::Left || e.virt == VirtualKey::Right)) {
            f.beginClipGesture();
            set(selectedField, std::clamp(val(selectedField) + (e.virt == VirtualKey::Left ? -1 : 1),
                                          minimum(selectedField), maximum(selectedField)));
        } else
            return;
        rebuild();
        e.consumed = true;
    }
    void onMouseMoveEvent(MouseMoveEvent &) override;
    void onMouseUpEvent(MouseUpEvent &) override;
    void cancelMouse() override {
        if (!pointers[0].busy()) return;
        finish(pointers[0]);
        invalid();
    }
    void onMouseCancelEvent(MouseCancelEvent &e) override {
        cancelMouse();
        e.consumed = true;
    }

  private:
    Instrument &f;
    bool settingsOpen = false, helpers = true;
    Page page = Page::Patch;
    View view = View::Wires, matrix = View::Wires, mixView = View::Mixer;
    Page lastClipPage = Page::Patch;
    View lastClipView = View::Wires;
    int lastClipFx = 0, emptySlot = -1;
    bool clipEditorPage() const {
        return page != Page::Scenes && page != Page::Setup && !(page == Page::Fx && fxTab == 3);
    }
    void rememberClipEditor() {
        if (clips || !clipEditorPage())
            return;
        lastClipPage = page;
        lastClipView = authorView() ? matrix : view;
        lastClipFx = fxTab;
    }
    void editClipControls() {
        if (!clipEditorPage()) {
            page = lastClipPage;
            view = lastClipView;
            if (page == Page::Fx)
                fxTab = lastClipFx;
            if (page == Page::Mix && (view == View::Sends || view == View::Pan || view == View::Mixer))
                mixView = view;
        }
        clips = false;
        confirmClear = false;
    }
    int family = 0, candidate = 0, shownKind = -1, shownLink = -1;
    struct Ramp {
        int from = 0, to = 0;
        double start = 0, end = 0;
    };
    std::array<Ramp, 2 * Routes> routeRamps{};
    unsigned displaySerial = 0;
    double animateUntil = 0, nextRefresh = 0;
    static double nowMs() {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }
    int visualRoute(int id, double t) const {
        const auto &r = routeRamps[id];
        int target = val(id);
        if (t >= r.end || r.end <= r.start || target != r.to)
            return target;
        return int(
            std::lround(r.from + (r.to - r.from) * std::clamp((t - r.start) / (r.end - r.start), 0., 1.)));
    }
    int sendFocus = 0;
    int patchTab = 0, motionTab = 0, shape = 0, amount = 100, insertSlot = 0, wireDest = -1, wireSource = -1,
        grainPage = 0, bayOp = 0, shownEffect = -1;
    bool shownRecording = false, chooser = false, randomMenu = false, confirmClear = false;
    std::map<int, std::pair<int, int>> undoShape;
    std::optional<PatchRoll::Values> undoRoll;
    struct BayRoll {
        PatchRoll::Values before, after;
    };
    std::optional<BayRoll> undoBay;
    int undoScene = -3;
    std::mt19937 random{std::random_device{}()};
    int route = 0, bGain = 36, bMod = 62, fxTab = 0, scenePage = 0;
    bool mod = false, routePad = false, clips = false;
    std::shared_ptr<const Project> imported;
    unsigned generation = ~0u, seenLaunch = f.launchGeneration;
    int editStep = 0, stepPage = 0, pickStep = 0, manageSlot = -1, targetSlot = -1;
    int selectedField = -1, variation = 8, nameMode = 0, pendingPan = -1;
    View copyReturn = View::Sound, nameReturn = View::Library;
    int copyNode = 0, copyKind = 0, copyScene = -1, copyPlaying = -1;
    bool copyFree = false;
    std::vector<int> copyValues;
    std::string pasteStatus;
    bool copyCurrent() const {
        return node() == copyNode && currentSlot() == copyScene && copyPlaying == f.sounding.load();
    }
    static bool sameButton(const Control &a, const Control &b) {
        return a.action == b.action && a.arg == b.arg && a.setting == b.setting && a.box == b.box;
    }
    SharedPointer<CTextEdit> nameEdit;
    void closeName();
    void beginName(int mode, int slot);
    void buildAuthor();
    void authorAction(const Control &);
    void buildCopy();
    void saveFile(bool saveAs);
    void pasteSound(int dest, bool vary);
    bool disabled(const Control &) const;
    bool authorView() const { return view >= View::Arrangement && view <= View::ManageScene; }
    mutable ThorFonts fonts;
    const bool audit = std::getenv("FIZR_EDITOR_AUDIT") != nullptr;
    mutable std::set<std::string> audited;
    int keyboardControl = -1;
    std::vector<Control> controls;
    std::set<int> linkedFaders;
    ScopeFrame wave{};
    Spectrum analyzer;
    std::array<Spectrum::Row, 8> spectra{};
    std::array<Spectrum::Peaks, 8> spectralPeaks{};
    std::array<float, 9> levelDb{};
    double lastMeterTime = 0;
    static constexpr int rows = 180;
    std::array<Spectrum::Row, rows> history{};
    int historyHead = 0, meterPage = 0;
    SharedPointer<CBitmap> waterfall;
    StereoScope stereoScope;
    SharedPointer<CBitmap> scopeImage;
    int spectrumFrames = Spectrum::Frames;
    float leftPeak = 0, rightPeak = 0;
    void sampleMeters();
    void drawAnalysis(CDrawContext *);
    std::array<std::array<float, 96>, 8> relayTrace{};
    int relayHead = 0;
    enum class Drag { None, Slider, XY, Paint, Trim, Cable, BayCable, Pan, Relay };
    struct Pointer {
        Drag drag = Drag::None;
        std::optional<Control> pressed;
        std::map<int, int> linkedStart;
        int dragId = -1, secondId = -1, source = -1, initial = 0, initialMod = 0, panNode = -1;
        int relayNode = -1, downJack = -1;
        CRect dragBox{};
        Style dragStyle = Style::Fader;
        CPoint mouse{}, anchor{};
        uint64_t painted = 0;
        double panLastAngle = 0, panDegrees = 0;
        bool panMoved = false, relativeDrag = false;
        float pressure = -1;
        bool busy() const { return drag != Drag::None || pressed.has_value(); }
    };
    std::array<Pointer, TouchInput::limit + 1> pointers{};
    bool busy() const {
        for (const auto &g : pointers) if (g.busy()) return true;
        return false;
    }
    bool dragging(Drag kind) const {
        for (const auto &g : pointers) if (g.drag == kind) return true;
        return false;
    }
    bool ownedParam(int id) const {
        if (id == -1) return false;
        for (const auto &g : pointers)
            if (g.dragId == id || g.secondId == id || g.linkedStart.count(id)) return true;
        return false;
    }
    unsigned relayMask(const Pointer *except = nullptr) const {
        unsigned mask = 0;
        for (const auto &g : pointers)
            if (&g != except && g.relayNode >= 0) mask |= 1u << g.relayNode;
        return mask;
    }
    SharedPointer<CNewFileSelector> picker;
    std::shared_ptr<int> life = std::make_shared<int>(0);
    int node() const { return route / 8; }
    int nodeId(int field) const { return NodeOffset + NodeStride * node() + field; }
    int target(bool y) const { return routePad ? (y ? MotionOffset : 0) + route : (y ? brushY : brushX); }
    int val(int id) const {
        if (id == recallDial)
            return fadeControl(imported->fadeMs);
        if (id == rateDial)
            return rateControl(imported->sequence.hertz);
        if (id == variationDial)
            return variation;
        if (id <= stepDial)
            return fadeControl(imported->sequence.steps[stepDial - id].fadeMs);
        if (id == fadeDial)
            return f.routeFadeMs.load();
        if (id == amountDial)
            return amount;
        if (id == lengthDial)
            return f.take().length;
        if (id == brushX)
            return bGain;
        if (id == brushY)
            return bMod;
        return ownedParam(id) ? f.value(id) : f.displayValue(id);
    }
    int minimum(int id) const {
        if (isMacro(id)) return 0;
        if (id <= recallDial)
            return id == variationDial ? 1 : 0;
        return id == lengthDial ? 250
                                : id == fadeDial || id == amountDial ? 0 : id < 0 ? -100 : thor::minimum[id];
    }
    int maximum(int id) const {
        if (isMacro(id)) return 100;
        if (id <= recallDial)
            return id == rateDial ? 880 : id == variationDial ? 25 : 1000;
        return id == lengthDial ? 30000 : id == fadeDial ? 1000 : id < 0 ? 100 : thor::maximum[id];
    }
    int defaultValue(int id) const {
        if (isMacro(id)) return 0;
        if (id <= recallDial)
            return id == rateDial ? 400 : id == variationDial ? 8 : 100;
        return id == lengthDial
                   ? 4000
                   : id == amountDial
                         ? 100
                         : id == fadeDial ? 80 : id == brushX ? 36 : id == brushY ? 62 : thor::defaults[id];
    }
    int currentSlot() const {
        if (emptySlot >= 0)
            return emptySlot;
        auto &s = f.current();
        return s.slot == -2 ? s.project->active : s.slot;
    }
    const Scene *scene() const {
        auto &all = f.current().project->scenes;
        auto i = all.find(currentSlot());
        return i == all.end() ? nullptr : &i->second;
    }
    int currentClip() const {
        return f.current().variant >= 0 ? f.current().variant : scene() ? scene()->selected : 0;
    }
    int lastScenePage() const { return std::max(0, (f.current().project->slotCount - 1) / 8); }
    void refreshProject() {
        if (imported == f.current().project)
            return;
        if (emptySlot >= 0 && f.current().project->scenes.count(emptySlot))
            emptySlot = -1;
        if (generation == f.projectGeneration) {
            imported = f.current().project;
            return;
        }
        generation = f.projectGeneration;
        confirmClear = false;
        closeName();
        finish();
        emptySlot = -1;
        lastClipPage = Page::Patch;
        lastClipView = f.workspace.wires ? View::Wires : View::Grid;
        lastClipFx = 0;
        editStep = stepPage = 0;
        manageSlot = -1;
        selectedField = -1;
        undoShape.clear();
        undoRoll.reset();
        undoBay.reset();
        randomMenu = false;
        chooser = false;
        wireDest = wireSource = -1;
        bayOp = 0;
        routeRamps = {};
        linkedFaders.clear();
        pendingPan = -1;
        keyboardControl = -1;
        imported = f.current().project;
        route = f.workspace.route;
        bGain = f.workspace.gain;
        bMod = f.workspace.modulation;
        matrix = f.workspace.wires ? View::Wires : View::Grid;
        view = matrix;
        routePad = f.workspace.routePad || f.workspace.trim;
        mod = f.workspace.mod;
        scenePage = std::max(0, currentSlot()) / 8;
        rebuild();
    }
    // Font sizes are specified in the 450-point editor, independently of the
    // 540-unit patch drawing. Apply the host's zoom only once, at the frame.
    void label(CDrawContext *c, CRect box, const std::string &s, CColor color = text, int size = 13,
               CHoriTxtAlign align = kLeftText, bool button = false) const {
        if (s.empty() || box.getWidth() <= 0 || box.getHeight() <= 0)
            return;
        CRect clip;
        c->getClipRect(clip);
        auto r = box;
        r.bound(clip);
        if (r.isEmpty())
            return;
        const auto preferred = size;
        const double width = box.getWidth() - 4 / scale;
        c->setFont(fonts.get(size / scale, button));
        while (size > 10 && (c->getStringWidth(s.c_str()) > width ||
                             size + 1 > box.getHeight() * scale))
            c->setFont(fonts.get(--size / scale, button));
        std::string fitted;
        if (c->getStringWidth(s.c_str()) > width) {
            fitted = s;
            do {
                auto last = fitted.size() - 1;
                while (last && (static_cast<unsigned char>(fitted[last]) & 0xc0) == 0x80)
                    --last;
                fitted.resize(last);
            } while (!fitted.empty() && c->getStringWidth((fitted + "…").c_str()) > width);
            fitted += "…";
        }
        const auto &caption = fitted.empty() ? s : fitted;
        if (audit) {
            auto key = std::to_string(int(view)) + "/" + std::to_string(int(page)) + "/" +
                       std::to_string(int(box.left)) + "/" + std::to_string(int(box.top)) + "/" + s;
            if (audited.insert(key).second)
                std::fprintf(stderr, "FIZR_LABEL %d %d %.1f %.1f %.1f %.1f %.1f %d %d %s %s\n",
                             int(view), int(page), box.left * scale, box.top * scale,
                             box.getWidth() * scale, box.getHeight() * scale,
                             c->getStringWidth(caption.c_str()) * scale, preferred, size,
                             button ? "Medium" : "Regular", caption.c_str());
        }
        c->setClipRect(r);
        c->setFontColor(color);
        c->drawString(caption.c_str(), box, align);
        c->setClipRect(clip);
    }
    void add(CRect box, std::string title, Action a, int arg = 0, Style style = Style::Button,
             int setting = 0) {
        controls.push_back({box, std::move(title), a, arg, setting, style});
    }
    void tabs(double y, std::initializer_list<const char *> names, Action a, double height = 40) {
        int i = 0;
        for (auto name : names) {
            add(slot(left, right, y, height, i, int(names.size())), name, a, i, Style::Tab);
            ++i;
        }
    }
    void choice(double y, int i, int n, const char *title, int id, int v) {
        add(slot(left, right, y, 43, i, n), title, Action::Choice, id, Style::Button, v);
    }
    void slider(double y, int i, int n, const char *title, int id) {
        add(slot(left, right, y, 62, i, n), title, Action::Param, id, Style::Fader);
    }
    void nodes(double y) {
        for (int i = 0; i < 8; ++i)
            add(slot(left, right, y, 45, i, 8), number(i + 1), Action::Node, i, Style::Tab);
    }
    void rebuild();
    bool selected(const Control &) const;
    void drawControl(CDrawContext *, const Control &);
    void buildSound();
    void buildBay();
    void drawBay(CDrawContext *);
    void roll(int profile);
    void restore(std::map<int, std::pair<int, int>> &changes);
    void change(std::map<int, std::pair<int, int>> &changes, int id, int v);
    // As on Thor, slot/row copy takes a snapshot once and can paste to several nodes.
    using SlotSound = std::array<int, NodeInsert::Stride + 16 + 4 + GrainStride>;
    std::array<SlotSound, 3> bayClipboard{};
    int bayOrigin = 0;
    SlotSound readModule(int index) const;
    void pasteModule(int index, const SlotSound &sound);
    void subTabs(std::initializer_list<const char *> names, Action a) {
        int i = 0;
        for (auto name : names) {
            add(slot(left + 170, f.recording() && !clips ? right - 106 : right, 113, 47, i,
                     int(names.size())),
                name, a, i, Style::Tab);
            ++i;
        }
    }
    void jack(int port);

    int independent() const {
        int k = val(nodeId(0));
        return k >= 1 && k <= 3 ? val(detail(node(), k == 1 ? FissureFree : ShiftFree)) : 0;
    }
    bool wireSurface() const { return view == View::Wires || (view == View::Pan && matrix == View::Wires); }
    double panAngle(int n) const {
        return Tau * (val(PanRotation) / 360. + val(PanSlot + n) / double(Nodes));
    }
    CPoint panPoint(int n) const {
        double t = panAngle(n);
        return {panX + panRadius * std::sin(t), panY - panRadius * std::cos(t)};
    }
    double panRight(int n) const {
        return val(PanMode) ? .5 + .5 * std::sin(panAngle(n)) : .22 + .56 * n / (Nodes - 1);
    }
    int panHit(CPoint p) const {
        for (int n = 0; n < Nodes; ++n) {
            auto center = panPoint(n);
            if (std::hypot(p.x - center.x, p.y - center.y) < 26.)
                return n;
        }
        return -1;
    }
    void swapPan(int sourceNode, int destNode) {
        Instrument::Batch batch(f);
        std::array<int, Nodes> slots;
        for (int i = 0; i < Nodes; ++i)
            slots[i] = val(PanSlot + i);
        std::swap(slots[sourceNode], slots[destNode]);
        set(PanMode, 1);
        for (int i = 0; i < Nodes; ++i) {
            int id = PanSlot + i;
            if (f.recording()) {
                arm(id);
                f.gesture(id, slots[i], CLAP_EVENT_PARAM_VALUE, true);
                end(id);
            } else if (i == sourceNode || i == destNode)
                set(id, slots[i]);
        }
        chooseNode(sourceNode);
        pendingPan = -1;
    }
    void drawGrid(CDrawContext *);
    void drawWires(CDrawContext *);
    void drawPad(CDrawContext *);
    void drawMix(CDrawContext *);
    void drawMeters(CDrawContext *);
    void drawPan(CDrawContext *);
    void drawRelay(CDrawContext *);
    void chooseNode(int n) {
        sendFocus = 2 * n + sendFocus % 2;
        route = (n * 8) + route % 8;
        if (view == View::Browser) {
            candidate = val(nodeId(0));
            family = familyOf[candidate];
        }
        rebuild();
    }
    void activate(const Control &);
    void arm(int id) {
        if (id >= 0)
            f.gesture(id, f.value(id), CLAP_EVENT_PARAM_GESTURE_BEGIN);
    }
    void write(int id, int v, bool handEdit = true) {
        if (id == variationDial) {
            variation = v;
            return;
        }
        if (id == rateDial || id == recallDial || id <= stepDial) {
            if (id == rateDial)
                f.setRate(v);
            else
                f.setFade(id == recallDial ? -1 : stepDial - id, v);
            imported = f.current().project;
            return;
        }
        if (id == fadeDial) {
            f.routeFadeMs = v;
            f.notifyChange(false);
        } else if (id == amountDial)
            amount = v;
        else if (id == lengthDial) {
            if (v != f.take().length)
                f.editTake(v, f.take().enabled);
        } else if (id == brushX)
            f.workspace.gain = bGain = v;
        else if (id == brushY)
            f.workspace.modulation = bMod = v;
        else {
            if (handEdit && id == PanRotation && !val(PanMode))
                set(PanMode, 1);
            if (id >= 0 && id < 2 * Routes && f.value(id) != v) {
                const double t = nowMs();
                routeRamps[id] = {visualRoute(id, t), v, t, t + f.routeFadeMs.load()};
            }
            f.gesture(id, v, CLAP_EVENT_PARAM_VALUE);
        }
    }
    void end(int id) {
        if (id >= 0)
            f.gesture(id, f.value(id), CLAP_EVENT_PARAM_GESTURE_END);
    }
    void set(int id, int v, bool handEdit = true) {
        arm(id);
        write(id, v, handEdit);
        end(id);
    }
    void paint(int r, float pressure = -1) {
        if (ownedParam(r) || ownedParam(MotionOffset + r)) return;
        route = r;
        // Only a reported pen pressure scales the signed Grid brush gain.
        set(route, pressure < 0 ? bGain : int(std::lround(bGain * std::clamp(pressure, 0.f, 1.f))));
        set(MotionOffset + route, bMod);
    }
    void finish(Pointer &g) {
        if (g.drag == Drag::Relay) f.releaseRelay(relayMask(&g));
        for (auto [id, initialValue] : g.linkedStart) end(id);
        end(g.dragId);
        end(g.secondId);
        g = {};
    }
    void finish() {
        for (auto &g : pointers) if (g.busy()) finish(g);
    }
    void press(Pointer &, CPoint, bool shift, bool twice, float pressure);
    void move(Pointer &, CPoint);
    void lift(Pointer &, CPoint);
    void open(bool saving = false);
    std::string display(int id) const { return displayAt(id, val(id)); }
    std::string displayAt(int id, int v) const;
};

void ThorSurface::rebuild() {
    if (nameEdit && view != View::Name)
        closeName();
    imported = f.current().project;
    f.workspace = {bGain, bMod, route, matrix == View::Wires, routePad, mod, routePad};
    controls.clear();
    shownRecording = f.recording();
    tabs(7 / scale, {"PATCH", "NODES", "MOTION", "SCENES", "SETUP", "MIX", "FX"}, Action::Page, 42 / scale);
    tabs(52 / scale, {"GRID", "WIRES", "METERS", "RELAY"}, Action::View, 41 / scale);
    if (clips) {
        subTabs({"CLIP 1", "CLIP 2", "CLIP 3", "CLIP 4"}, Action::Clip);
        if (scene()) {
            if (int clock = f.daw[3]) {
                int beats = 1 << (clock-1);
                add(slot(left,right,167,58,0,1),"DAW CLIP  /  "+number(beats)+(beats==1?" BEAT":" BEATS"),
                    Action::View, int(View::Daw), Style::Tab);
            } else slider(167, 0, 1, "CLIP LENGTH", lengthDial);
            add(slot(left, right, 240, 48, 0, 3), f.recording() ? "STOP REC" : "RECORD", Action::Record);
            add(slot(left, right, 240, 48, 1, 3), f.take().enabled ? "CLIP ON" : "CLIP OFF",
                Action::EnableClip);
            add(slot(left, right, 240, 48, 2, 3), confirmClear ? "CONFIRM CLEAR" : "CLEAR CLIP",
                Action::ClearClip);
            add(slot(left, right, 300, 48, 0, 3), "EDIT CONTROLS", Action::EditClipControls);
            add(slot(left, right, 300, 48, 1, 3), "UNDO GESTURE", Action::UndoClip);
            add(slot(left, right, 300, 48, 2, 3), "↤ REWIND", Action::Rewind);
        }
    } else
        switch (page) {
        case Page::Patch: {
            subTabs({"ROUTES", "STRUCTURE", "RETURN"}, Action::PatchTab);
            if (patchTab == 0) {
                if (randomMenu) {
                    const char *options[] = {"HIGH / QUICK", "MID / MODERATE", "LOW / SLOW",
                                             "ROUTES + NODES"};
                    for (int i = 0; i < 4; ++i)
                        add(slot(left, right, 166 + 55 * i, 47, 0, 1), options[i], Action::Roll, i);
                    add(slot(left, right, 391, 42, 0, 1), "CANCEL", Action::RandomMenu);
                } else {
                    for (int i = 0; i < 4; ++i)
                        add(slot(left, right, 166, 46, i, 4),
                            std::array<const char *, 4>{"BRUSH", "ROUTE", "GAIN", "MOD"}[i],
                            i < 2 ? Action::Brush : Action::Layer, i % 2, Style::Tab);
                    slider(216, 0, 2, "GAIN", target(false));
                    slider(216, 1, 2, "MOD", target(true));
                    add(slot(left, right, 288, 53, 0, 3), "RND", Action::RandomMenu);
                    add(slot(left, right, 288, 53, 1, 3), "UNDO RND", Action::Restore, 1);
                    slider(284, 2, 3, "REGEN", Regen);
                    add(slot(left, right, 360, 53, 0, 3), "FLIP", Action::Flip);
                    add(slot(left, right, 360, 53, 1, 3), "CLEAR", Action::Clear);
                    slider(356, 2, 3, "ROUTE FADE", fadeDial);
                }
            } else if (patchTab == 1) {
                tabs(166, {"ISLANDS", "PAIRS", "HUB", "CLUSTERS"}, Action::Structure);
                nodes(218);
                slider(270, 0, 3, "AMOUNT", amountDial);
                add(slot(left, right, 270, 62, 1, 3), "APPLY", Action::Apply);
                add(slot(left, right, 270, 62, 2, 3), "UNDO", Action::Restore, 0);
            } else {
                nodes(166);
                slider(216, 0, 3, "NODE SEND", BusSend + node());
                slider(216, 1, 3, "RETURN TO", BusDest);
                slider(216, 2, 3, "RETURN GAIN", BusReturn);
                const char *types[] = {"DRY", "WOOL", "RELAY", "PHASE", "THRT", "RPHAS", "WEAVE"};
                for (int i = 0; i < 7; ++i)
                    choice(288, i, 7, types[i], BusInsert, i);
                int k = shownEffect = val(BusInsert);
                if (k == 6) {
                    for (int i = 0; i < 4; ++i)
                        slider(344, i, 4, bay::weave[i], WeaveReturn + i);
                    choice(410, 0, 4, "HOLD", WeaveReturn + 4, -1);
                } else if (k) {
                    int n = k == 5 ? 4 : 3;
                    int id = k == 5 ? ReactiveBus : BusInsert + 3 + 3 * (k - 1);
                    for (int i = 0; i < n; ++i)
                        slider(344, i, n, bay::labels[k == 5 ? 9 : k][i], id + i);
                }
            }
            break;
        }
        case Page::Nodes:
            subTabs({"SOUND", "INSERT"}, Action::NodeTab);
            if (view == View::Bay)
                buildBay();
            else {
                nodes(166);
                add(slot(left, right, 262, 48, 0, 2), "EDIT N" + number(node() + 1), Action::View,
                    int(View::Sound));
                add(slot(left, right, 262, 48, 1, 2), "BROWSE SOUNDS", Action::EngineMenu);
            }
            break;
        case Page::Motion:
            subTabs({"FIELD", "REACT"}, Action::MotionTab);
            if (motionTab) {
                const char *modes[] = {"OFF", "FOLLOW", "AVOID", "EDGE"};
                for (int i = 0; i < 4; ++i)
                    choice(167, i, 4, modes[i], React, i);
                slider(225, 0, 2, "DEPTH", ReactDepth);
                slider(225, 1, 2, "THRESHOLD", Threshold);
                slider(300, 0, 2, "ATTACK", AttackMs);
                slider(300, 1, 2, "RELEASE", ReleaseMs);
                break;
            }
            for (int i = 0; i < 4; ++i)
                choice(166, i, 4, std::array<const char *, 4>{"OFF", "FLOW", "CHASE", "SCATTER"}[i], Shape,
                       i);
            for (int i = 0; i < 5; ++i)
                choice(218, i, 5,
                       std::array<const char *, 5>{"LEVEL", "SWING", "GATE", "RATE ×1", "RATE ×8"}[i],
                       i < 3 ? Response : Fast, i < 3 ? i : i - 3);
            slider(269, 0, 2, "DEPTH", Depth);
            slider(269, 1, 2, "RATE", Rate);
            choice(339, 0, 2, "HOLD", Hold, -1);
            slider(339, 1, 2, "ROUTE MOD", MotionOffset + route);
            break;
        case Page::Scenes: {
            for (int i = 0; i < 4; ++i)
                add(slot(left, right, 165, 41, i, 4),
                    std::array<const char *, 4>{"LIVE", "SEQUENCE", scene() ? "UPDATE" : "SAVE",
                                                "DUPLICATE"}[i],
                    i < 2 ? Action::Sequence : Action::SceneStore, i < 2 ? i : i - 2,
                    i < 2 ? Style::Tab : Style::Button);
            for (int i = 0; i < 8; ++i) {
                int id = 8 * scenePage + i;
                auto it = imported->scenes.find(id);
                add(slot(left, right - 55, 218 + 48 * (i / 4), 42, i % 4, 4),
                    it == imported->scenes.end() ? "—" : it->second.name, Action::Scene, id, Style::Scene);
            }
            add({right - 48, 218, right, 254}, "‹", Action::ScenePage, -1);
            add({right - 48, 275, right, 311}, "›", Action::ScenePage, 1);
            add(slot(left, right, 330, 60, 0, 4), "SAVE AS", Action::SceneStore, 2);
            add(slot(left, right, 330, 60, 1, 4), "LIBRARY", Action::Library);
            add({(left + right) / 2 + 3, 330, right, 390}, "RECALL FADE", Action::Param, recallDial,
                Style::Fader);
            break;
        }
        case Page::Setup:
            add(slot(left, right, 169, 47, 1, 2), settingsOpen ? "BACK" : "SETTINGS", Action::Settings);
            if (settingsOpen) {
                add(slot(left,right,169,47,0,2), "KEYBOARD", Action::View, int(View::Shortcuts));
                add(slot(left,right,229,48,0,2), "HELPER TEXT", Action::HelperText);
                add(slot(left,right,229,48,1,2), "DAW", Action::View, int(View::Daw));
                add({right - 160, 294, right, 340}, "RESET COUNTERS", Action::ResetReport);
            }
            else {
                add(slot(left, right, 169, 47, 0, 2), "LOAD PROJECT", Action::Import);
                add(slot(left, right, 229, 48, 0, 2), "SAVE CURRENT", Action::SaveFile, 0);
                add(slot(left, right, 229, 48, 1, 2), "SAVE AS…", Action::SaveFile, 1);
            }
            break;
        case Page::Mix:
            for (int i = 0; i < 3; ++i)
                add(slot(left, right, 165, 45, i, 3), std::array<const char *, 3>{"MIXER", "SENDS", "PAN"}[i],
                    Action::View, int(View::Mixer) + i, Style::Tab);
            if (mixView == View::Pan) {
                choice(218, 0, 3, "LINEAR", PanMode, 0);
                choice(218, 1, 3, "RING", PanMode, 1);
                add(slot(left, right, 218, 43, 2, 3), "RESET RING", Action::ResetPan);
                slider(269, 0, 1, "ROTATION", PanRotation);
            } else {
                nodes(215);
                if (mixView == View::Sends) {
                    slider(266, 0, 2, "DELAY SEND", DelaySend + node());
                    slider(266, 1, 2, "REVERB SEND", VerbSend + node());
                } else {
                    slider(266, 0, 2, "LEVEL", nodeId(1));
                    slider(266, 1, 2, "MAIN", Level);
                    choice(339, 0, 2, "MUTE", Mute + node(), -1);
                    choice(339, 1, 2, "SOLO", Solo + node(), -1);
                }
            }
            break;
        case Page::Fx:
            tabs(164, {"FILTER", "DELAY", "REVERB", "OUTPUT"}, Action::Fx);
            if (fxTab == 0) {
                choice(218, 0, 3, "OFF", Filter, 0);
                choice(218, 1, 3, "LOW PASS", Filter, 1);
                choice(218, 2, 3, "HIGH PASS", Filter, 2);
                slider(273, 0, 2, "CUTOFF", Cutoff);
                slider(273, 1, 2, "MIX", Wet);
            }
            if (fxTab == 1) {
                slider(218, 0, 3, "TIME", DelayMs);
                slider(218, 1, 3, "FEEDBACK", Feedback);
                slider(218, 2, 3, "RETURN", DelayReturn);
                slider(285, 0, 2, "TONE", DelayTone);
                slider(285, 1, 2, "CROSSFEED", Crossfeed);
            }
            if (fxTab == 2) {
                choice(217, 0, 2, "PLATE", VerbType, 0);
                choice(217, 1, 2, "ROOM", VerbType, 1);
                slider(267, 0, 3, "DECAY", Decay);
                slider(267, 1, 3, "PRE-DELAY", PreMs);
                slider(267, 2, 3, "RETURN", VerbReturn);
                slider(335, 0, 2, "TONE", VerbTone);
                slider(335, 1, 2, "WIDTH", VerbWidth);
            }
            if (fxTab == 3) {
                slider(221, 0, 3, "MAIN", Level);
                add(slot(left, right, 366, 49, 1, 3), "MAIN ONLY", Action::DawOutputs, 0, Style::Tab);
                add(slot(left, right, 366, 49, 2, 3), "MAIN + NODES", Action::DawOutputs, 1, Style::Tab);
            }
            break;
        }
    if (f.recording() && !clips)
        add({right - 102, 113, right, 160}, "STOP REC", Action::Record);
    const double clipWidth = 110 / scale;
    for (int i = 0; i < 5; ++i)
        add(i == 4 ? CRect{right - clipWidth, 403 / scale, right, 445 / scale}
                   : slot(left, right - clipWidth - 4 / scale, 403 / scale, 42 / scale, i, 4),
            std::array<const char *, 5>{"▶ RUN", "STRIKE", "FRACTURE", "PANIC", "CONTROL CLIP"}[i],
            std::array<Action, 5>{Action::Run, Action::Strike, Action::Fracture, Action::Panic,
                                  Action::ClipPage}[i]);
    if (view == View::Bay) {
        const char *ops[] = {"BACK", "RND BAY", "UNDO RND", "COPY SLOT", "COPY ROW", "SWAP", "DONE"};
        for (int i = 0; i < 7; ++i)
            add(slot(15, 944, 7, 45, i, 7), ops[i], Action::BayOps, i, Style::Tab);
        for (int n = 0; n < 8; ++n)
            for (int k = 0; k < 3; ++k) {
                double x = 249 + 214 * k, y = 92 + 51 * n;
                int kind = val(bay::slot(n, k));
                add({x, y, x + 150, y + 35}, kind ? bay::kinds[kind] : "+", Action::BaySlot, 3 * n + k);
            }
    }
    if (view == View::Grid || view == View::Wires) {
        add({744, 10, 832, 58}, "BRUSH", Action::Brush, 0, Style::Tab);
        add({836, 10, 928, 58}, "ROUTE", Action::Brush, 1, Style::Tab);
        if (!(page == Page::Patch && patchTab == 2 && val(BusInsert) == 5 && !clips))
            add({823, 462, 930, 504}, mod ? "MOD" : "GAIN", Action::Layer, !mod);
    }
    if (view == View::Sound || view == View::Browser)
        buildSound();
    if (view == View::CopySound)
        buildCopy();
    else if (authorView())
        buildAuthor();
    if (view == View::Meters) {
        for (int i = 0; i < 3; ++i)
            add(slot(453, 928, 10, 62, i, 3), std::array<const char *, 3>{"LEVEL", "SPECTRUM", "MIX"}[i],
                Action::Meter, i, Style::Tab);
    }
    f.nodeTap.enable(view == View::Meters && meterPage != 2);
    f.outputTap.enable(view == View::Meters && meterPage != 1);
    if (view == View::Shortcuts)
        add({780,headerTop,930,headerBottom},"BACK",Action::View,int(matrix));
    if (view == View::Daw) {
        add({780,headerTop,930,headerBottom},"BACK",Action::View,int(matrix));
        static constexpr const char *clock[] = {"TIME","1 BEAT","2 BEATS","4 BEATS","8 BEATS","16 BEATS"};
        static constexpr const char *grid[] = {"NOW","BEAT","BAR"};
        for (int i=0;i<5;++i) {
            int n=f.daw[i];
            add(slot(30,930,109,46,i,5),i==1 ? grid[n] : i==2 ? (n?"RESET":"RESUME") :
                i==3 ? clock[n] : n ? "ON":"OFF", Action::DawOption,i,Style::Tab);
        }
        static constexpr const char *names[] = {"OFF","REGEN","DEPTH","RATE","ROTATE","CUTOFF",
            "FILT MIX","DLY TIME","FEEDBK","DLY RTN","DECAY","REV RTN","MAIN"};
        for (int i=0;i<8;++i) {
            add(slot(30,930,202,238,i,8),"",Action::Param,int(MacroBase)+i,Style::Vertical);
            add(slot(30,930,444,47,i,8),names[f.daw[i+5].load()],Action::DawOption,i+5,Style::Tab);
        }
    }
    if (view == View::Relay) {
        add({514, 9, 726, 57}, "TRAVEL", Action::Travel, 0, Style::Tab);
        add({749, 9, 928, 57}, "HOP", Action::Hop, 0, Style::Tab);
        for (int n = 0; n < 8; ++n)
            add({53., 75. + 52 * n, 138., 119. + 52 * n}, "", Action::RelayKind, n, Style::Tab);
    }
    if (view == View::Mixer || view == View::Sends) {
        bool sends = view == View::Sends;
        add({468, headerTop, 618, headerBottom}, sends ? "MIXER" : "SENDS", Action::View,
            int(sends ? View::Mixer : View::Sends));
        add({624, headerTop, 774, headerBottom}, "PAN", Action::View, int(View::Pan));
        add({780, headerTop, 930, headerBottom}, "BACK", Action::View, int(matrix));
        int count = 9;
        for (int i = 0; i < count; ++i) {
            CRect col{30. + 100 * i, 78, 125. + 100 * i, 522};
            if (sends) {
                for (int j = 0; j < 2; ++j)
                    add({col.left + j * 47.5, 166, col.left + (j + 1) * 47.5, 508}, j ? "REV" : "DLY",
                        Action::Param,
                        i == 8 ? (j ? VerbReturn : DelayReturn) : (j ? VerbSend : DelaySend) + i,
                        Style::Vertical);
            } else {
                add({col.left + 4, 166, col.right - 4, i == 8 ? 526. : 455.}, "", Action::Param,
                    i == 8 ? Level : NodeOffset + NodeStride * i + 1, Style::Vertical);
                if (i < 8)
                    for (int j = 0; j < 2; ++j)
                        add(slot(col.left + 2, col.right - 2, 456, 38, j, 2), j ? "S" : "M", Action::Choice,
                            (j ? Solo : Mute) + i, Style::Tab, -1);
            }
        }
    }
    f.captureWires = f.visible.load() && showsWires();
    invalid();
}
void ThorSurface::buildBay() {
    int base = bay::slot(node(), insertSlot), kind = shownEffect = val(base);
    if (chooser) {
        add(slot(left, right, 166, 40, 0, 3), "BACK", Action::ChooseKind);
        constexpr int order[] = {1, 2, 4, 3, 9, 8, 5, 6, 7, 10, 11, 0};
        for (int i = 0; i < 12; ++i)
            add(slot(left, right, 216 + 52 * (i / 3), 46, i % 3, 3), bay::names[order[i]], Action::BayKind,
                order[i]);
        return;
    }
    nodes(166);
    if (wireDest >= 0) {
        int id = bay::wire(wireDest);
        choice(222, 0, 3, "ADD", id + 2, 0);
        choice(222, 1, 3, "REPLACE", id + 2, 1);
        add(slot(left, right, 222, 43, 2, 3), "UNPATCH", Action::Unpatch);
        slider(277, 0, 1, "CABLE LEVEL", id + 1);
        return;
    }
    for (int s = 0; s < 3; ++s)
        add(slot(left, right, 219, 41, s, 5), std::string("SLOT ") + char('A' + s), Action::BaySlot,
            node() * 3 + s, Style::Tab);
    add(slot(left, right, 219, 41, 3, 5), "CHANGE", Action::ChooseKind);
    choice(219, 4, 5, "BYPASS", base + 1, -1);
    int field = kind ? bay::field(node(), insertSlot, kind) : 0, count = bay::count[kind];
    int first = 0, y = 272;
    if (kind >= 10) {
        if (kind == 10)
            tabs(270, {"GRAIN", "SOURCE"}, Action::GrainPage);
        else
            tabs(270, {"PULSE", "PATTERN"}, Action::GrainPage);
        y = 320;
        first = grainPage * 4;
        count = 4;
    }
    int columns = (count + 1) / 2;
    for (int i = 0; i < count; ++i) {
        bool second = i >= columns;
        slider(y + (second ? 66 : 0), second ? i - columns : i, second ? count - columns + 1 : columns,
               bay::labels[kind][first + i], field + first + i);
    }
    slider(y + (count ? 66 : 0), count - columns, count - columns + 1, "TRIM", base + NodeInsert::Trim);
}
static CPoint bayJackPoint(int port) { return {216. + 214 * (port % 4), 109.5 + 51 * (port / 4)}; }
static int bayJackAt(CPoint p) {
    for (int i = 0; i < 32; ++i) {
        auto c = bayJackPoint(i);
        if (std::hypot(c.x - p.x, c.y - p.y) <= 20)
            return i;
    }
    return -1;
}
void ThorSurface::drawBay(CDrawContext *c) {
    label(c, {23, 54, 210, 84}, "ENGINE OUT", dim, 11);
    for (int s = 0; s < 3; ++s)
        label(c, {249. + 214 * s, 54, 399. + 214 * s, 84}, std::string("SLOT ") + char('A' + s), dim, 11,
              kCenterText);
    label(c, {813, 54, 904, 84}, "RETURN", dim, 11, kCenterText);
    for (int n = 0; n < 8; ++n) {
        auto p = bayJackPoint(4 * n);
        label(c, {23, p.y - 17, 198, p.y + 17},
              number(n + 1) + " " + engines[val(NodeOffset + n * NodeStride)], n == node() ? hit : text, 14);
        line(c, p.x, p.y, p.x + 642, p.y, rule);
    }
    for (int j = 0; j < 32; ++j) {
        auto d = bayJackPoint(j);
        int v = val(bay::wire(j));
        if (v) {
            auto a = bayJackPoint(v - 1);
            auto path = owned(c->createGraphicsPath());
            if (path) {
                path->beginSubpath(a);
                path->addBezierCurve({a.x + 57, a.y}, {d.x - 57, d.y}, d);
                int guard = int(f.meters[BayGuardMeters + j / 4].load()) >> (j % 4);
                c->setFrameColor(guard & 1 ? pos : (node() == j / 4 || node() == (v - 1) / 4) ? neg : rule);
                c->setLineWidth(1.8);
                c->drawGraphicsPath(path, CDrawContext::kPathStroked);
            }
        }
    }
    for (int j = 0; j < 32; ++j) {
        auto d = bayJackPoint(j);
        int flags = int(f.meters[BayGuardMeters + j / 4].load());
        c->setFrameColor((flags & (1 << (j % 4))) ? pos : j == wireDest ? hit : dim);
        c->setFillColor(j == wireSource ? hit : val(bay::wire(j)) ? neg : back);
        c->setLineWidth(1.6);
        c->drawEllipse({d.x - 6, d.y - 6, d.x + 6, d.y + 6}, kDrawFilledAndStroked);
        if (val(bay::wire(j))) {
            int guard = flags >> (j % 4);
            if (guard & 1) {
                line(c, d.x - 7, d.y - 7, d.x + 7, d.y + 7, pos, 2);
                line(c, d.x - 7, d.y + 7, d.x + 7, d.y - 7, pos, 2);
            } else if (guard & 16) {
                c->setFrameColor(pos);
                c->drawEllipse({d.x - 10, d.y - 10, d.x + 10, d.y + 10}, kDrawStroked);
            }
        }
    }
    auto portName = [](int port, bool output) {
        const int j = port % 4;
        const std::string endpoint = output ? (j == 0 ? "ENGINE OUT" : std::string(1, char('A' + j - 1)) + " OUT")
                                            : (j == 3 ? "RETURN" : std::string(1, char('A' + j)) + " IN");
        return "N" + number(port / 4 + 1) + " " + endpoint;
    };
    std::string prompt;
    int muted = -1;
    for (int j = 0; j < 32; ++j) {
        if ((int(f.meters[BayGuardMeters + j / 4].load()) >> (j % 4)) & 1) {
            muted = j;
            break;
        }
    }
    if (bayOp) {
        const char *op = bayOp == 3 ? "COPY SLOT" : bayOp == 4 ? "COPY ROW" : "SWAP";
        prompt = std::string(op) + "  ·  TAP DESTINATION   /   DONE TO FINISH";
    } else if (wireDest >= 0) {
        const int flags = int(f.meters[BayGuardMeters + wireDest / 4].load()) >> (wireDest % 4);
        const int src = val(bay::wire(wireDest)) - 1;
        if (flags & 1)
            prompt = "LOOP MUTED  ·  " + portName(wireDest, false) + "  ·  SET CABLE LEVEL TO 0 TO REARM";
        else if (wireSource >= 0)
            prompt = (flags & 16 ? "LOCAL INPUT KEPT  ·  " : "FROM ") + portName(wireSource, true) + "  ·  TAP DESTINATION JACK";
        else
            prompt = (src < 0 ? "LOCAL" : portName(src, true)) + " → " + portName(wireDest, false) +
                     (flags & 16 ? "  ·  LOCAL INPUT KEPT" : "  ·  CABLE CONTROLS BELOW");
    } else if (muted >= 0)
        prompt = "LOOP MUTED  ·  " + portName(muted, false) + "  ·  SELECT JACK TO REARM";
    else
        prompt = "N" + number(node() + 1) + " · SLOT " + char('A' + insertSlot) +
                 (helpers ? "   TAP MODULE TO EDIT   /   TAP TWO JACKS TO PATCH" : "");
    label(c, {18, 491, 942, 533}, prompt, dim, 12);
}
void ThorSurface::jack(int j) {
    if (j < 0)
        return;
    if (f.recording()) {
        f.error = "Finish clip recording to repatch";
        return;
    }
    if (wireSource >= 0 && wireSource != j) {
        set(bay::wire(j), wireSource + 1);
        wireSource = -1;
    } else
        wireSource = wireSource == j ? -1 : j;
    wireDest = j;
    route = (j / 4) * 8 + route % 8;
    chooser = false;
    bayOp = 0;
    rebuild();
}
// The insert state spans four parameter groups. Patch cables belong to the destination.
static auto moduleParameterIds(int index) {
    std::array<int, NodeInsert::Stride + 16 + 4 + GrainStride> ids{};
    auto next = ids.begin();
    for (auto [base, count] : {std::pair<int, int>{bay::slot(index / 3, index % 3), NodeInsert::Stride},
                               {BayFx + 16 * index, 16}, {ReactiveSlots + 4 * index, 4},
                               {GrainSlots + GrainStride * index, GrainStride}}) {
        for (int i = 0; i < count; ++i)
            *next++ = base + i;
    }
    return ids;
}
ThorSurface::SlotSound ThorSurface::readModule(int index) const {
    SlotSound values{};
    auto ids = moduleParameterIds(index);
    std::transform(ids.begin(), ids.end(), values.begin(), [&](int id) { return f.displayValue(id); });
    return values;
}
void ThorSurface::pasteModule(int index, const SlotSound &sound) {
    auto ids = moduleParameterIds(index);
    for (size_t i = 0; i < ids.size(); ++i)
        if (f.value(ids[i]) != sound[i])
            set(ids[i], sound[i]);
}
void ThorSurface::change(std::map<int, std::pair<int, int>> &changes, int id, int v) {
    int old = f.value(id);
    if (old == v)
        return;
    changes.emplace(id, std::make_pair(old, v)).first->second.second = v;
    set(id, v);
}
void ThorSurface::roll(int profile) {
    if (f.recording() || f.current().sequence) {
        f.error = "Finish recording or choose Live to randomize";
        return;
    }
    PatchRoll roll{{}, random, profile};
    for (int i = 0; i < Parameters; ++i)
        roll.value[i] = editable(i) ? f.value(i) : thor::defaults[i];
    auto before = roll.value;
    if (profile == 4) {
        int rowCount = roll.draw(4, 6);
        roll.generateBay(node(), rowCount, roll.draw(2, std::min(4, rowCount - 1)));
        if (roll.next(3) == 0)
            roll.granularAccent(node(), roll.coin() ? 10 : 11);
    } else if (profile == 3)
        roll.routes();
    else {
        for (int id : editableIds)
            if (id != Level && (id < Mute || id >= Solo + Nodes))
                roll.value[id] = thor::defaults[id];
        roll.whole();
    }
    if (profile == 4)
        undoBay = BayRoll{before, roll.value};
    else {
        undoRoll = before;
        undoBay.reset();
        undoShape.clear();
    }
    {
        Instrument::Batch transaction(f);
        for (int id : editableIds)
            if ((profile != 4 || bayEditable(id)) && before[id] != roll.value[id])
                set(id, roll.value[id], false);
    }
    if (profile != 4)
        f.reseedIfRunning();
    f.error.clear();
}
void ThorSurface::restore(std::map<int, std::pair<int, int>> &changes) {
    Instrument::Batch transaction(f);
    for (const auto &[id, values] : changes)
        if (f.value(id) == values.second)
            set(id, values.first);
    changes.clear();
}
bool ThorSurface::disabled(const Control &a) const {
    bool saved = scene() != nullptr;
    bool locked = f.recording();
    const auto &q = imported->sequence;
    switch (a.action) {
    case Action::Scene:
        return locked;
    case Action::SceneStore:
        return locked || (a.arg == 1 && !saved);
    case Action::LibrarySlot:
    case Action::PickSlot:
        return !imported->scenes.count(a.arg);
    case Action::ScenePage:
        return scenePage + a.arg < 0 || scenePage + a.arg > lastScenePage();
    case Action::Clip:
        return !saved || locked;
    case Action::ClearClip:
    case Action::EnableClip:
        return !saved || locked || f.take().lanes.empty();
    case Action::Rewind:
        return !saved || locked || f.clipPosition() < 0;
    case Action::UndoClip:
        return !saved || !locked || !f.canUndo();
    case Action::Restore:
        return locked || f.current().sequence || (a.arg ? !undoRoll : undoShape.empty());
    case Action::BayOps:
        return a.arg == 2 && (!undoBay || locked);
    case Action::Sequence:
    case Action::Library:
    case Action::Factory:
    case Action::Import:
        return locked;
    case Action::SeqAdd:
        return locked || q.length >= SceneSteps || imported->scenes.empty();
    case Action::SeqRemove:
        return locked || !q.length;
    case Action::SeqMove:
        return locked || a.arg + a.setting < 0 || a.arg + a.setting >= q.length;
    case Action::SeqPick:
        return locked;
    case Action::SeqTransport:
        return !q.length || (a.arg != 0 && !f.current().sequence);
    case Action::SeqPage:
        return stepPage + a.arg < 0 || (stepPage + a.arg) * 5 >= q.length;
    case Action::Rename:
    case Action::Delete:
    case Action::RecallScene:
        return locked || !imported->scenes.count(manageSlot);
    case Action::Paste:
        return a.arg == copyNode || !copyCurrent();
    case Action::Hop:
        return val(RelayHops) == 0;
    case Action::Choice:
        return view == View::Bay && a.arg == bay::slot(node(), insertSlot) + 1 && val(a.arg - 1) == 0;
    case Action::ResetSound:
        return selectedField < 0;
    case Action::Param:
        return ((a.arg == Cutoff || a.arg == Wet) && val(Filter) == 0) ||
               (locked &&
                (a.arg == lengthDial || a.arg == rateDial || a.arg == recallDial || a.arg <= stepDial));
    default:
        return false;
    }
}
void ThorSurface::closeName() {
    if (!nameEdit)
        return;
    if (auto *parent = nameEdit->getParentView()) {
        auto *container = static_cast<CViewContainer *>(parent);
        container->removeView(nameEdit);
    }
    nameEdit = nullptr;
}
void ThorSurface::beginName(int mode, int slotId) {
    if (!getFrame() || f.recording())
        return;
    closeName();
    nameReturn = view == View::Library || view == View::ManageScene ? View::Library : matrix;
    targetSlot = slotId;
    nameMode = mode;
    std::string title = "Scene " + number(slotId + 1);
    if (mode == 2)
        title = imported->scenes.at(slotId).name;
    if (mode == 1 && scene())
        title = scene()->name + " copy";
    view = View::Name;
    CRect rect{25 * scale, 119 * scale, 924 * scale, 182 * scale};
    nameEdit = new CTextEdit(rect, nullptr, -1, title.c_str());
    nameEdit->setFont(fonts.get(16));
    nameEdit->setBackColor(panel);
    nameEdit->setFontColor(text);
    nameEdit->setFrameColor(rule);
    nameEdit->setImmediateTextChange(true);
    getFrame()->addView(nameEdit);
    getFrame()->setFocusView(nameEdit);
}
void ThorSurface::saveFile(bool saveAs) {
    if (saveAs || f.projectFile.empty())
        open(true);
    else
        f.saveProjectFile(f.projectFile);
}
void ThorSurface::buildAuthor() {
    add({780, headerTop, 930, headerBottom},
        view == View::Name || view == View::Delete ? "CANCEL"
        : view == View::Arrangement                ? "CLOSE VIEW"
                                                   : "BACK",
        Action::Cancel);
    const auto &q = imported->sequence;
    if (view == View::Arrangement) {
        editStep = std::clamp(editStep, 0, std::max(0, q.length - 1));
        stepPage = std::clamp(stepPage, 0, std::max(0, q.length - 1) / 5);
        add({461, 7, 773, 68}, "STEP RATE", Action::Param, rateDial, Style::Fader);
        add({25, 76, 201, 118}, "ADD SCENE", Action::SeqAdd);
        add({210, 76, 400, 118}, "REMOVE STEP", Action::SeqRemove);
        for (int i = 0; i < 4; ++i)
            add(slot(25, 930, 129, 49, i, 4),
                std::array<const char *, 4>{"▶", "Ⅱ", "■", "↤"}[i],
                Action::SeqTransport, i);
        for (int i = 5 * stepPage; i < std::min(q.length, 5 * stepPage + 5); ++i) {
            double y = 225 + 49 * (i % 5);
            const auto &step = q.steps[i];
            add({25, y, 101, y + 44}, number(i + 1), Action::SeqMark, i, Style::Tab);
            add({109, y, 463, y + 44}, imported->scenes.at(step.slot).name, Action::SeqPick, i);
            add({470, y, 689, y + 44}, "", Action::Param, stepDial - i, Style::Fader);
            add({701, y, 808, y + 44}, "↑", Action::SeqMove, i, Style::Button, -1);
            add({816, y, 931, y + 44}, "↓", Action::SeqMove, i, Style::Button, 1);
        }
        if (q.length > 5) {
            add({700, 480, 808, 527}, "‹", Action::SeqPage, -1);
            add({816, 480, 931, 527}, "›", Action::SeqPage, 1);
        }
    } else if (view == View::Library || view == View::PickScene) {
        int row = 0;
        for (int id = 8 * scenePage; id < 8 * scenePage + 8; ++id) {
            auto it = imported->scenes.find(id);
            if (it == imported->scenes.end())
                continue;
            double y = 73 + 41 * row++;
            add({25., y, 931., y + 39}, number(id + 1) + "   " + it->second.name,
                view == View::Library ? Action::LibrarySlot : Action::PickSlot, id);
        }
        if (lastScenePage() > 0) {
            add({25, 407, 138, 451}, "‹", Action::ScenePage, -1);
            add({817, 407, 931, 451}, "›", Action::ScenePage, 1);
        }
        if (view == View::Library) {
            if (scene())
                add({479, 465, 696, 525}, "SAVE AS", Action::SceneStore, 2);
            add({704, 465, 931, 525}, "FACTORY", Action::Factory, -2);
        }
    } else if (view == View::ManageScene) {
        add({25, 82, 931, 144}, "RECALL", Action::RecallScene);
        add({25, 152, 931, 214}, "RENAME", Action::Rename);
        add({25, 222, 931, 284}, "DELETE", Action::Delete);
    } else if (view == View::Factory) {
        for (const auto &[index, s] : factoryLibrary().scenes) {
            add({25., 72. + index * 51, 931., 119. + index * 51},
                s.name + "   ·   " + thor::factoryRouting[index], Action::Factory, index);
        }
        add({656, 463, 931, 525}, "ADD ALL", Action::Factory, -1);
    } else if (view == View::Name || view == View::Delete) {
        add({600, 244, 929, 303},
            view == View::Delete ? "DELETE SCENE"
            : nameMode == 2      ? "RENAME"
                                 : "SAVE",
            Action::Confirm);
    }
}
void ThorSurface::buildCopy() {
    add({780, headerTop, 930, headerBottom}, "DONE", Action::Cancel);
    for (int i = 0; i < 8; ++i) {
        add(slot(25, 931, 138, 63, i, 8), number(i + 1), Action::Paste, i);
        add(slot(25, 931, 282, 63, i, 8), number(i + 1), Action::Paste, i, Style::Button, 1);
    }
    add({25, 376, 931, 453}, "VARIATION RANGE", Action::Param, variationDial, Style::Fader);
}
void ThorSurface::pasteSound(int dest, bool vary) {
    if (!copyCurrent() || dest == copyNode)
        return;
    Instrument::Batch transaction(f);
    bool changed = false;
    auto pasteValue = [&](int id, int value) {
        const int current = f.current().sequence ? f.displayValue(id) : f.value(id);
        if (current == value && (!f.recording() || f.displayValue(id) == value))
            return;
        set(id, value);
        changed = true;
    };
    pasteValue(NodeOffset + dest * NodeStride, copyKind);
    int i = 0;
    for (auto field : thor::soundFields[copyKind]) {
        if (field.first < 0)
            break;
        int id = field.first + dest * field.stride, v = copyValues.at(i++);
        if (vary && (copyFree ? field.independent : field.linked)) {
            int radius = (maximum(id) - minimum(id)) * variation / 100;
            v = std::uniform_int_distribution<int>(std::max(minimum(id), v - radius),
                                                   std::min(maximum(id), v + radius))(random);
        }
        pasteValue(id, v);
    }
    pasteStatus = "NODE " + number(dest + 1) + "   /   " +
        (!changed ? "Already matches" : vary ? "Variation pasted   ·   " + number(variation) + "%" : "Sound pasted");
}
void ThorSurface::authorAction(const Control &a) {
    switch (a.action) {
    case Action::Library:
        manageSlot = currentSlot();
        view = View::Library;
        break;
    case Action::LibrarySlot:
        manageSlot = a.arg;
        view = View::ManageScene;
        break;
    case Action::Factory:
        if (a.arg == -2)
            view = View::Factory;
        else {
            manageSlot = f.addFactory(a.arg);
            if (f.current().project->scenes.count(emptySlot))
                emptySlot = -1;
            scenePage = std::max(0, manageSlot) / 8;
            view = View::Library;
        }
        break;
    case Action::SceneStore:
        if (a.arg == 2)
            beginName(scene() ? 1 : 0, f.firstEmpty());
        else if (a.arg == 1 && scene()) {
            int id = f.firstEmpty();
            f.storeScene(id, scene()->name + " copy", Instrument::Store::Duplicate);
            scenePage = id / 8;
        } else if (scene())
            f.storeScene(currentSlot(), scene()->name, Instrument::Store::Update);
        else
            beginName(0, emptySlot >= 0 ? emptySlot : f.firstEmpty());
        break;
    case Action::Rename:
        beginName(2, manageSlot);
        break;
    case Action::Delete:
        view = View::Delete;
        break;
    case Action::Cancel:
        if (view == View::PickScene)
            view = View::Arrangement;
        else if (view == View::Delete)
            view = View::ManageScene;
        else if (view == View::Factory || view == View::ManageScene)
            view = View::Library;
        else if (view == View::Name) {
            closeName();
            view = nameReturn;
        } else if (view == View::CopySound)
            view = copyReturn;
        else
            view = matrix;
        break;
    case Action::Confirm:
        if (view == View::Delete) {
            f.deleteScene(manageSlot);
            manageSlot = -1;
            view = View::Library;
        } else if (nameEdit) {
            std::string name = nameEdit->getText().getString();
            auto first = name.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                f.error = "Enter a scene name";
                break;
            }
            name = name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1);
            if (std::count_if(name.begin(), name.end(), [](unsigned char c) { return (c & 192) != 128; }) >
                32) {
                f.error = "Use up to 32 characters";
                break;
            }
            bool saved = nameMode == 2 ? f.renameScene(targetSlot, name)
                                       : f.storeScene(targetSlot, name,
                                                      nameMode == 1 ? Instrument::Store::SaveAs
                                                                    : Instrument::Store::Update);
            if (!saved) {
                f.error = "Could not save scene";
                break;
            }
            if (nameMode != 2)
                emptySlot = -1;
            manageSlot = targetSlot;
            scenePage = targetSlot / 8;
            f.error.clear();
            closeName();
            view = nameReturn;
        }
        break;
    case Action::SaveFile:
        saveFile(a.arg != 0);
        break;
    case Action::SeqAdd:
    case Action::SeqPick:
        pickStep = a.action == Action::SeqAdd ? imported->sequence.length : a.arg;
        view = View::PickScene;
        break;
    case Action::PickSlot:
        if (f.sequenceStep(pickStep, a.arg)) {
            editStep = pickStep;
            stepPage = pickStep / 5;
            view = View::Arrangement;
        }
        break;
    case Action::SeqMark:
        editStep = a.arg;
        break;
    case Action::SeqRemove:
        f.removeStep(editStep);
        break;
    case Action::SeqMove:
        f.moveStep(a.arg, a.setting);
        editStep = a.arg + a.setting;
        stepPage = editStep / 5;
        break;
    case Action::SeqPage:
        stepPage += a.arg;
        break;
    case Action::SeqTransport:
        if (a.arg == 0) {
            f.sequencePaused = false;
            if (!f.current().sequence)
                f.select(f.current().slot, f.current().variant, true);
            f.setManual(true);
        } else if (a.arg == 1)
            f.sequencePaused = true;
        else if (a.arg == 2)
            f.select(f.current().slot, f.current().variant, false);
        else {
            f.rewindSequence();
            f.setManual(true);
        }
        break;
    case Action::SoundCopy:
        pasteStatus = "Choose a destination node";
        copyReturn = view;
        copyPlaying = f.sounding.load();
        copyNode = node();
        copyScene = currentSlot();
        copyKind = val(nodeId(0));
        copyFree = independent();
        copyValues.clear();
        for (auto field : thor::soundFields[copyKind]) {
            if (field.first < 0)
                break;
            copyValues.push_back(val(field.first + copyNode * field.stride));
        }
        view = View::CopySound;
        break;
    case Action::Paste:
        pasteSound(a.arg, a.setting != 0);
        break;
    case Action::ResetSound:
        if (selectedField >= 0)
            set(selectedField, defaultValue(selectedField));
        break;
    default:
        break;
    }
}

void ThorSurface::buildSound() {
    add({780, headerTop, 930, headerBottom}, "BACK", Action::View, int(matrix));
    if (view == View::Sound && f.recording())
        add({468, headerTop, 618, headerBottom}, "STOP REC", Action::Record);
    if (view == View::Sound)
        add({624, headerTop, 774, headerBottom}, "CONTROL CLIP", Action::ClipPage);
    if (view == View::Browser) {
        for (int i = 0; i < 3; ++i)
            add(slot(30, 930, 80, 41, i, 3), families[i], Action::Family, i, Style::Tab);
        int row = 0;
        for (int k = 0; k < 12; ++k)
            if (familyOf[k] == family) {
                add({30, 125. + row * 52, 930, 173. + row * 52}, engines[k], Action::Candidate, k,
                    Style::List);
                ++row;
            }
        add(slot(30, 930, 472, 50, 0, 2), "LOAD", Action::Load);
        add(slot(30, 930, 472, 50, 1, 2), "COPY TO…", Action::SoundCopy);
        return;
    }
    int k = shownKind = val(nodeId(0));
    shownLink = independent();
    double y = 81;
    auto field = [&](int col, const char *name, int id) {
        add(slot(30, 930, y, 90, col, 4), name, Action::Param, id, Style::Fader);
    };
    for (int i = 0; i < 4; ++i) {
        if (i == 2 && shownLink && (k == 2 || k == 3))
            continue;
        field(i, std::array<const char *, 4>{"LEVEL", "DRIVE", "TUNE", "COLOR"}[i], nodeId(i + 1));
    }
    y += 96;
    if (k >= 1 && k <= 3) {
        int link = detail(node(), k == 1 ? FissureFree : ShiftFree);
        for (int i = 0; i < 2; ++i)
            add(slot(30, 930, y, 42, i, 4), i ? "INDEPENDENT" : "LINKED", Action::Choice, link, Style::Button,
                i);
        if (k == 1 && shownLink)
            for (int i = 0; i < 2; ++i)
                add(slot(30, 930, y, 42, i + 2, 4), i ? "PLATE" : "HINGE", Action::Choice,
                    detail(node(), BodyType), Style::Button, i);
        y += 50;
        if (shownLink) {
            if (k == 1) {
                field(0, "DECAY", detail(node(), RingTime));
                field(1, "HARDNESS", detail(node(), Hardness));
                field(2, "SENSITIVITY", detail(node(), Sensitivity));
            } else {
                field(0, k == 2 ? "SHIFT" : "CARRIER", detail(node(), ShiftHz));
                field(1, "BODY", detail(node(), ShiftBody));
                field(2, "LOCAL REGEN", detail(node(), ShiftRegen));
            }
            y += 96;
        }
    } else if (k >= 4 && k <= 6) {
        int index = k - 4;
        for (int i = 0; i < 2; ++i)
            field(i, radioNames[2 * index + i], radioControl(node(), 2 * index + i));
        field(2, natureNames[index], natureControl(node(), index));
        y += 96;
    } else if (k == 7 || k == 8) {
        int start = k == 7 ? 3 : 7;
        for (int i = 0; i < 4; ++i)
            field(i, natureNames[start + i], natureControl(node(), start + i));
        y += 96;
    }
    auto extra = extraRanges[k];
    for (int i = 0; i < extra.second; ++i)
        field(i, extraNames[extra.first + i], extraControl(node(), extra.first + i));
    if (std::none_of(controls.begin(), controls.end(), [&](const Control &a) {
            return a.box.left < split && a.action == Action::Param && a.arg == selectedField;
        }))
        selectedField = nodeId(1);
    add(slot(30, 930, 472, 50, 2, 4), "RESET", Action::ResetSound);
    add(slot(30, 930, 472, 50, 3, 4), "COPY TO…", Action::SoundCopy);
    add(slot(30, 930, 472, 50, 0, 4), "PLAY / PAUSE", Action::Run);
    add(slot(30, 930, 472, 50, 1, 4), "STRIKE", Action::Strike);
}
bool ThorSurface::selected(const Control &a) const {
    switch (a.action) {
    case Action::Page:
        return !clips && a.arg == int(page);
    case Action::View:
        return a.arg == int(a.box.left >= left && a.arg >= int(View::Mixer) && a.arg <= int(View::Pan)
                                ? mixView
                            : view == View::Pan && a.box.left >= left ? matrix
                                                                      : view);
    case Action::Brush:
        return a.arg == int(routePad);
    case Action::Layer:
        return a.style == Style::Tab && a.arg == int(mod);
    case Action::Choice:
        return a.setting < 0 ? val(a.arg) != 0 : val(a.arg) == a.setting;
    case Action::Node:
        return a.arg == node();
    case Action::Family:
        return a.arg == family;
    case Action::Candidate:
        return a.arg == candidate;
    case Action::MotionTab:
        return a.arg == motionTab;
    case Action::PatchTab:
        return a.arg == patchTab;
    case Action::NodeTab:
        return a.arg == int(view == View::Bay);
    case Action::Structure:
        return a.arg == shape;
    case Action::GrainPage:
        return a.arg == grainPage;
    case Action::BaySlot:
        return !chooser && wireDest < 0 && a.arg == node() * 3 + insertSlot;
    case Action::BayOps:
        return bayOp && a.arg == bayOp;
    case Action::BayKind:
        return a.arg == val(bay::slot(node(), insertSlot));
    case Action::EnableClip:
        return f.take().enabled;
    case Action::Record:
        return f.recording();
    case Action::Clip:
        return scene() && a.arg == currentClip();
    case Action::Scene:
        return a.arg == (emptySlot < 0 && f.current().sequence && f.running && f.sounding >= 0
                             ? f.sounding.load()
                             : currentSlot());
    case Action::SeqTransport:
        return f.current().sequence && (a.arg == (f.sequencePaused ? 1 : 0));
    case Action::PickSlot:
        return pickStep < imported->sequence.length && imported->sequence.steps[pickStep].slot == a.arg;
    case Action::SeqMark:
        return a.arg == editStep;
    case Action::LibrarySlot:
        return a.arg == manageSlot;
    case Action::Sequence:
        return a.arg == int(view == View::Arrangement || view == View::PickScene);
    case Action::Run:
        return f.running || f.manual();
    case Action::ClipPage:
        return clips;
    case Action::Working:
        return f.current().slot == -2;
    case Action::Fx:
        return a.arg == fxTab;
    case Action::DawOption:
        return f.daw[a.arg] != 0;
    case Action::DawOutputs:
        return a.arg == int(f.nodeOutputs.load());
    case Action::Meter:
        return a.arg == meterPage;
    default:
        return false;
    }
}
std::string ThorSurface::displayAt(int id, int v) const {
    if (isMacro(id) || id == variationDial)
        return number(v) + "%";
    if (id == rateDial)
        return decimal(imported->sequence.hertz, "%.3f Hz");
    if (id == recallDial || id <= stepDial) {
        int ms = fadeMilliseconds(v), limit = int(std::lround(2000 / imported->sequence.hertz));
        return id <= stepDial && ms > limit ? number(limit) + " ms · CAP" : number(ms) + " ms";
    }
    if (id == fadeDial || id == AttackMs || id == ReleaseMs || id == WeaveReturn)
        return number(v) + " ms";
    if (id == lengthDial)
        return decimal(v / 1000., "%.2f s");
    if (id == amountDial)
        return number(v) + "%";
    if (id == BusDest)
        return "NODE " + number(v + 1);
    if (id == WeaveReturn + 1)
        return number(v) + "×";
    if (id >= WeaveReturn)
        return number(v) + "%";
    if ((id >= ReactiveSlots && id < GrainSlots) || (id >= ReactiveBus && id < ReactiveSlots)) {
        int field = (id - (id >= ReactiveSlots ? ReactiveSlots : ReactiveBus)) % 4;
        if (field == 0)
            return number(int(std::round(70 * std::exp2(4.25 * v * .01)))) + " Hz";
        if (field >= 2)
            return number(int(std::round((field == 2 ? 4 : 35) * std::exp2(7 * v * .01)))) + " ms";
        return number(v) + "%";
    }
    if (id >= GrainSlots) {
        int field = (id - GrainSlots) % 16;
        if (field == 0 || field == 4 || field == 10)
            return number(v) + " ms";
        if (field == 1)
            return number(v) + " Hz";
        if (field == 2)
            return sign(v) + " st";
        if (field == 6 || field == 14)
            return std::array<const char *, 4>{"ROUND", "BELL", "TRI", "PLATEAU"}[v];
        if (field == 7)
            return v ? "HOLD" : "LIVE";
        if (field == 8 || field == 9)
            return decimal((field == 8 ? .5 : 1.) * std::exp2(.1 * v), "%.2f Hz");
        if (field == 12)
            return std::array<const char *, 5>{"CONT", "2:1", "3:1", "1:1", "2:2"}[v];
        return number(v) + "%";
    }
    if (id >= BayWires && id < ReactiveBus)
        return number(v) + "%";
    if (id >= BayFx && id < BayWires) {
        int i = (id - BayFx) % 16;
        if (i == 0 || i == 5 || i == 8)
            return number(v) + " ms";
        if (i == 4 || i == 13)
            return number(v) + " Hz";
        if (i == 9 || i == 14)
            return decimal(v * .01, "%.2f Hz");
        return number(v) + "%";
    }
    if (bayEditable(id)) {
        int k = (id - (id >= BayOffset ? BayOffset : InsertOffset)) % NodeInsert::Stride;
        return number(v) + (k == NodeInsert::Trim ? " dB" : "%");
    }
    if (id >= ExtraOffset && id < BayOffset) {
        int field = (id - ExtraOffset) % ExtraStride;
        if (field == 6)
            return words[v];
        if (field == 9)
            return "÷" + number(v);
        if (field == 5 || field == 10 || field == 11 || field == 14)
            return number(v) + " ms";
    }
    if (id >= Detail && id < BusSend) {
        int field = (id - Detail) % DetailStride;
        if (field == ShiftHz)
            return decimal(std::copysign(6000 * std::expm1(std::abs(v) * .022) / std::expm1(6.6), v),
                           "%+.2f Hz");
        if (field == RingTime)
            return number(v) + " ms";
    }
    if (id == Rate)
        return decimal((val(Fast) ? .25 : .03125) * std::exp2(.08 * v), "%.2f Hz");
    if (id == Cutoff)
        return number(int(std::round(35 * std::exp2(.09 * v)))) + " Hz";
    if (id == DelayMs || id == PreMs || id == Decay)
        return number(v) + " ms";
    if (id == PanRotation)
        return number(v) + "°";
    return ((id < 0 || thor::minimum[id] < 0) ? sign(v) : number(v)) + "%";
}
void ThorSurface::drawControl(CDrawContext *c, const Control &a) {
    const auto &r = a.box;
    if (a.action == Action::Param) {
        int id = a.arg;
        const bool showBase = id >= 0 && f.running && !f.current().sequence && f.take().enabled &&
                              f.take().lanes.count(id) && val(id) != f.value(id);
        int lo = minimum(id), hi = maximum(id);
        double t = std::clamp(double(val(id) - lo) / (hi - lo), 0., 1.);
        if (a.style == Style::Vertical) {
            const double x = r.getCenter().x, top = r.top + 10, bottom = r.bottom - 42,
                         y = bottom - t * (bottom - top);
            if (linkedFaders.count(id))
                edge(c, r, neg, .8);
            line(c, x, top, x, bottom, rule);
            for (int j = 0; j <= 10; ++j) {
                double y0 = top + j * (bottom - top) / 10.;
                double reach = j % 5 ? 4.5 : 9.;
                line(c, x - reach, y0, x + reach, y0, rule);
            }
            line(c, x, y, x, bottom, a.title == "REV" ? liveText : hit, 1.5);
            double reach = a.title.empty() ? 13. : 9.;
            line(c, x - reach, y, x + reach, y, text, 2);
            label(c, {r.left, bottom + 8, r.right, showBase ? r.bottom - 14 : r.bottom}, display(id),
                  showBase ? liveText : text, 12, kCenterText);
            if (showBase)
                label(c, {r.left, r.bottom - 15, r.right, r.bottom}, "B " + displayAt(id, f.value(id)), dim,
                      10, kCenterText);
            return;
        }
        fill(c, r, disabled(a) ? back : panel);
        edge(c, r, view == View::Sound && r.left < split && selectedField == id ? hit : rule, .8);
        const double top = r.top + std::max(0., (r.getHeight() - 60 / scale) * .5);
        label(c, {r.left + 9, top, r.right - 9, top + 14 / scale}, a.title, dim, 11);
        auto reading = display(id);
        if (showBase)
            reading += " / BASE " + displayAt(id, f.value(id));
        const double valueTop = a.title.empty() ? r.top : top + 14 / scale;
        label(c, {r.left + 9, valueTop, r.right - 9, std::min(r.bottom - 15, valueTop + 20 / scale)},
              reading, disabled(a) ? dim : showBase ? liveText : text, 16);
        double x0 = r.left + 9, x1 = r.right - 9, x = x0 + t * (x1 - x0),
               y = r.bottom - std::min(14 / scale, r.getHeight() * .18);
        line(c, x0, y, x1, y, rule, 1.4);
        line(c, x0, y, x, y, disabled(a) ? rule : hit, 1.5);
        double half = std::min(9.5 / scale, r.getHeight() * .13);
        line(c, x, y - half, x, y + half, disabled(a) ? dim : hit, 4 / scale);
        return;
    }
    bool on = selected(a);
    auto caption = a.title;
    if (a.action == Action::HelperText) {
        fill(c, r, panel);
        edge(c, r, rule, .9);
        label(c, r, helpers ? "HELPER TEXT ON" : "HELPER TEXT OFF", helpers ? hit : dim, 14, kCenterText, true);
        return;
    }
    if (a.action == Action::Travel)
        caption = val(RelayHops) ? "TRAVEL  " + number(val(RelayHops)) + (val(RelayHops) == 1 ? " HOP" : " HOPS") : "TRAVEL  LOCAL";
    if (a.action == Action::Hop)
        caption = "HOP  " + number(val(RelayDelay)) + " ms";
    if (a.action == Action::RelayKind)
        caption = std::array<const char *, 4>{"GAP", "CATCH", "FOLD", "PASS"}[val(RelayMode + a.arg)];
    if (a.action == Action::Choice && a.arg >= Mute && a.arg < Solo + Nodes)
        caption = std::string(a.arg < Solo ? "M " : "S ") + (val(a.arg) ? "ON" : "OFF");
    if (a.action == Action::Run && r.left >= left && (f.manual() || f.running))
        caption = "Ⅱ PAUSE";

    if (a.action == Action::BaySlot && a.style != Style::Tab) {
        int k = val(bay::slot(a.arg / 3, a.arg % 3));
        caption = k ? bay::kinds[k] : "+";
    }
    if (a.action == Action::ClipPage && a.title == "CONTROL CLIP")
        caption = clips           ? (a.box.left < split ? "EDIT CONTROLS" : "BACK")
                  : f.recording() ? "BACK TO CLIP"
                                  : caption;
    bool enabled = !disabled(a);
    if (a.action == Action::SeqMark && f.current().sequence && f.playingStep == a.arg)
        caption = (f.running && !f.sequencePaused ? "▶ " : "Ⅱ ") + caption;
    if ((a.action == Action::Factory && a.arg >= 0) || a.action == Action::LibrarySlot || a.action == Action::PickSlot ||
        (view == View::ManageScene && a.action != Action::Cancel && r.left < split)) {
        line(c, r.left, r.bottom - 1, r.right, r.bottom - 1, on ? hit : rule, on ? 2 : 1);
        label(c, {r.left + 10, r.top, r.right - 8, r.bottom}, caption, on ? hit : text, 14);
        return;
    }
    if (a.style == Style::List) {
        fill(c, r, on ? panel : back);
        line(c, r.left, r.bottom - 1, r.right, r.bottom - 1, on ? hit : rule, on ? 2 : 1);
        label(c, {r.left + 10, r.top + 2, r.right - 9, r.top + 22}, caption, on ? hit : text, 14);
        label(c, {r.left + 10, r.top + 22, r.right - 9, r.bottom - 2}, descriptions[a.arg], on ? hit : dim,
              12);
        return;
    }
    const bool stopRecording = a.action == Action::Record && f.recording();
    if (stopRecording)
        fill(c, r, recordPink);
    else if (a.action == Action::SeqTransport) {
        constexpr CColor colors[] = {
            {155, 232, 117, 255}, {255, 204, 112, 255}, {255, 132, 144, 255}, {210, 169, 255, 255}};
        fill(c, r, panel);
        auto face = r;
        face.inset(0, 4);
        fill(c, face, alpha(colors[a.arg], on ? 224 : enabled ? 107 : 41));
        label(c, face, caption, on ? back : enabled ? text : dim, 21, kCenterText, true);
        return;
    } else if (a.action == Action::BaySlot && a.style != Style::Tab) {
        fill(c, r, on ? active : panel);
        edge(c, r, on ? hit : rule, .9);
    } else if (a.style == Style::Tab)
        line(c, r.left, r.bottom - 1, r.right, r.bottom - 1, on ? hit : rule, on ? 2.4 : 1);
    else if (a.style == Style::Scene)
        fill(c, r, enabled ? (on ? selectedBlue : blue) : panel);
    else
        fill(c, r, on ? active : panel);
    if (a.action == Action::BaySlot && a.style != Style::Tab && val(bay::slot(a.arg / 3, a.arg % 3)) == 9 &&
        !val(bay::slot(a.arg / 3, a.arg % 3) + 1)) {
        double phase = f.meters[ReactiveMeter + 1 + a.arg].load();
        if (!f.running || phase <= 0)
            phase = val(ReactiveSlots + 4 * a.arg) * (.0425 / 7.);
        double x0 = r.left + 9, x1 = r.right - 9, y = r.bottom - 5,
               x = x0 + (x1 - x0) * std::clamp(phase, 0., 1.);
        line(c, x0, y, x1, y, rule);
        line(c, x, y - 2, x, y + 2, hit);
    }
    label(c, r, caption,
          stopRecording ? back
          : !enabled    ? dim
          : a.action == Action::Hop || a.action == Action::Travel ? pos
          : a.action == Action::BaySlot && a.style != Style::Tab && val(bay::slot(a.arg / 3, a.arg % 3) + 1) ? dim
          : on          ? hit
          : (a.action == Action::Panic || (a.action == Action::Record && f.recording()))
              ? CColor{235, 130, 119, 255}
          : a.style == Style::Tab ? dim
                                  : text,
          a.action == Action::Choice && r.left < split && r.getWidth() < 50 ? 10 : 14,
          kCenterText, true);
}
void ThorSurface::drawGrid(CDrawContext *c) {
    const double now = nowMs();
    for (int i = 0; i < 8; ++i) {
        double x = 52 + 59 * i, y = 40 + 59 * i;
        label(c, {x, 5, x + 59, 36}, "S" + number(i + 1), i == route % 8 ? hit : dim, 13, kCenterText);
        label(c, {5, y, 47, y + 59}, "D" + number(i + 1), i == node() ? hit : dim, 13, kCenterText);
    }
    for (int i = 0; i < 64; ++i) {
        auto r = cell(i);
        int v = visualRoute((mod ? 64 : 0) + i, now);
        fill(c, r, i % 8 == i / 8 ? panel : plot);
        edge(c, r, rule, .65);
        if (v) {
            auto inner = r;
            inner.inset(1, 1);
            fill(c, inner, alpha(polarity(v, mod), 12 + int(.47 * std::abs(v))));
            label(c, r, sign(v), polarity(v, mod), 14, kCenterText);
            if (f.running) {
                float live = f.meters[i];
                line(c, r.left + 6, r.top + 44, r.left + 6 + 47 * std::min(1.f, std::abs(live)), r.top + 44,
                     polarity(live < 0 ? -1 : 1), 1.5);
            }
        } else
            line(c, r.left + 26, r.top + 29, r.left + 31, r.top + 29, rule);
        if (i == route) {
            r.inset(1, 1);
            edge(c, r, hit, 1.2);
        }
    }
}
void ThorSurface::drawWires(CDrawContext *c) {
    const double now = nowMs();
    if (!mod)
        f.scope.read(wave);
    label(c, {31, 4, 142, 34}, "SOURCE", dim, 11);
    label(c, {412, 4, 521, 34}, "DEST", dim, 11, kRightText);
    for (int order = 0; order <= 64; ++order) {
        int i = order == 64 ? route : order;
        if (order != 64 && i == route)
            continue;
        int gain = visualRoute(i, now);
        if (!gain && i != route)
            continue;
        float peak = 0, energy = 0;
        const auto *samples = &wave[i * ScopeSamples];
        if (gain && f.running && !mod)
            for (int k = 0; k < ScopeSamples; ++k) {
                peak = std::max(peak, std::abs(samples[k]));
                energy += samples[k] * samples[k];
            }
        double level =
            peak > .00002 ? std::clamp((10. * std::log10(energy / ScopeSamples) + 74.) / 64., 0., 1.) : 0.;
        float live = f.meters[i];
        auto color = !gain           ? rule
                     : mod           ? polarity(visualRoute(MotionOffset + i, now), true)
                     : peak > .00002 ? polarity(live < 0 ? -1 : 1)
                                     : polarity(gain);
        double strength =
            f.running ? std::max(std::abs(live), std::abs(gain) * .0015f) : std::abs(gain) * .01;
        int opacity =
            mod ? int((i == route ? 46 : 24) + 209 * strength) : i == route ? 250 : 145 + int(102 * level);
        const auto &ramp = routeRamps[i];
        if (now < ramp.end && ramp.end > ramp.start && (!ramp.from || !ramp.to)) {
            double t = std::clamp((now - ramp.start) / (ramp.end - ramp.start), 0., 1.);
            opacity = int(opacity * (ramp.to ? t : 1. - t));
        }
        c->setFrameColor(!gain ? CColor{70, 83, 71, 96} : alpha(color, opacity));
        c->setLineWidth(!gain ? .85 : (i == route ? 1.45 : .85) + .55 * (mod ? strength : level));
        CPoint prev{62, portY(i % 8)};
        for (int k = 0; k <= ScopeSamples; ++k) {
            double t = (k + 1.) / (ScopeSamples + 1.), u = 1. - t, x = cableX(t), y = cableY(i, t);
            if (k < ScopeSamples && peak > .00002) {
                double dx = 1284. * (.38 * (u * u + t * t) + .48 * u * t),
                       dy = 6 * (portY(i / 8) - portY(i % 8)) * u * t;
                double fade = std::min(1., std::min(k + 1, ScopeSamples - k) / 6.);
                double offset = (1.1 + 10.9 * level) * fade * samples[k] / (peak * std::hypot(dx, dy));
                x -= dy * offset;
                y += dx * offset;
            }
            CPoint next{x, y};
            c->drawLine(prev, next);
            prev = next;
        }
    }
    for (const auto &g : pointers) {
        if (g.source < 0 || std::hypot(g.mouse.x - g.anchor.x, g.mouse.y - g.anchor.y) < 7) continue;
        int source = g.source;
        auto mouse = g.mouse;
        const double startY = portY(source), endX = std::max(62., mouse.x);
        if (auto draft = owned(c->createGraphicsPath())) {
            draft->beginSubpath({62, startY});
            draft->addBezierCurve({62 + .38 * (endX - 62), startY}, {endX - .38 * (endX - 62), mouse.y},
                                  {endX, mouse.y});
            c->setFrameColor(hit);
            c->setLineWidth(1.5);
            c->drawGraphicsPath(draft, CDrawContext::kPathStroked);
        }
    }
    for (int i = 0; i < 8; ++i)
        for (int end = 0; end < 2; ++end) {
            double x = end ? 490 : 62, y = portY(i);
            bool on = end ? i == node() : i == route % 8;
            if (!end) for (const auto &g : pointers) on |= i == g.source;
            CRect port{x - 6, y - 6, x + 6, y + 6};
            fill(c, port, back);
            edge(c, port, on ? hit : dim, on ? 1.2 : .8);
            if (on)
                fill(c, {x - 2, y - 2, x + 2, y + 2}, hit);
            label(c, {x + (end ? 11 : -39), y - 16, x + (end ? 38 : -12), y + 16}, number(i + 1),
                  on ? hit : text, 14, kCenterText);
        }
}
void ThorSurface::drawPad(CDrawContext *c) {
    label(c, {566, 11, 741, 58}, "S" + number(route % 8 + 1) + " → D" + number(node() + 1), text, 17);
    line(c, 566, 60, 928, 60, rule);
    int g = val(target(false)), m = val(target(true));
    const std::string prefix = routePad ? "ROUTE " : "BRUSH ";
    for (int i = 0; i < 3; ++i) {
        double x = 566 + 127 * i;
        label(c, {x, 66, x + 121, 89}, i == 0 ? prefix + "GAIN" : i == 1 ? prefix + "MOD" : "ROUTE LIVE", dim,
              11);
        auto value =
            i == 0 ? sign(g) + "%"
                   : i == 1 ? sign(m) + "%"
                            : f.running ? sign(int(std::lround(float(f.meters[route]) * 100))) + "%" : "—";
        label(c, {x, 89, x + 120, 119}, value, i == 0 ? polarity(g) : i == 1 ? polarity(m, true) : hit, 16);
    }
    fill(c, xy, plot);
    edge(c, xy, dragging(Drag::XY) ? hit : rule);
    auto mid = xy.getCenter();
    double x = mid.x + 1.29 * g, y = mid.y - 1.29 * m;
    line(c, mid.x, xy.top, mid.x, xy.bottom, rule);
    line(c, xy.left, mid.y, xy.right, mid.y, rule);
    line(c, mid.x, y, x, y, polarity(g));
    line(c, x, mid.y, x, y, polarity(m, true));
    c->setFillColor(plot);
    c->setFrameColor(hit);
    c->setLineWidth(1.3);
    c->drawEllipse({x - 5, y - 5, x + 5, y + 5}, kDrawFilledAndStroked);
    {
        CDrawContext::Transform rotate(*c, CGraphicsTransform().rotate(-90, {592, 278}));
        label(c, {533, 266, 651, 290}, "MODULATION", dim, 11, kCenterText);
    }
    label(c, {580, 134, 601, 157}, "+", dim, 12, kCenterText);
    label(c, {580, 398, 601, 420}, "−", dim, 12, kCenterText);
    label(c, {606, 422, 625, 448}, "−", dim, 12);
    label(c, {869, 422, 888, 448}, "+", dim, 12, kRightText);
    label(c, {690, 422, 804, 448}, "GAIN", dim, 11, kCenterText);
    line(c, 566, 460, 928, 460, rule);
    if (page == Page::Patch && patchTab == 2 && !clips && val(BusInsert) == 5) {
        double rest = std::clamp(val(ReactiveBus) * (.0425 / 7.), 0., 1.);
        double live = f.meters[ReactiveMeter].load();
        if (!f.running || live <= 0)
            live = rest;
        label(c, {566, 466, 690, 498}, "REACTIVE PHASE", dim, 11);
        line(c, 690, 481, 928, 481, rule);
        double marker = 690 + 238 * rest;
        line(c, marker, 476, marker, 486, dim);
        marker = 690 + 238 * std::clamp(live, 0., 1.);
        c->setFillColor(hit);
        c->drawEllipse({marker - 4, 477, marker + 4, 485}, kDrawFilled);
    } else if (helpers)
        label(c, {566, 465, 818, 499},
              view == View::Wires ? "DRAG PORT TO PATCH"
              : routePad          ? "DRAG CELL TO TRIM"
                                  : "DRAG CELLS TO PAINT",
              text, 11);
    label(c, {566, 493, 930, 525},
          (routePad ? "BRUSH   " : "ROUTE   ") + sign(routePad ? bGain : val(route)) + "% GAIN   " +
              sign(routePad ? bMod : val(64 + route)) + "% MOD",
          dim, 11);
}
void ThorSurface::drawMix(CDrawContext *c) {
    bool sends = view == View::Sends;
    label(c, {30, headerTop, 400, headerBottom}, sends ? "SENDS   /   NODES" : "MIX   /   NODES", text, 16);
    line(c, 30, 76, 930, 76, rule);
    int count = 9;
    for (int i = 0; i < count; ++i) {
        CRect r{30. + 100 * i, 78, 125. + 100 * i, 522};
        fill(c, r, i == 8 ? panel : CColor{24, 28, 25, 255});
        line(c, r.left, 78, r.left, 522, rule, .75);
        label(c, {r.left, 91, r.right, 125}, i == 8 ? (sends ? "RETURNS" : "MAIN") : "N" + number(i + 1),
              i == node() ? hit : text, 15, kCenterText);
        int kind = i < 8 ? val(NodeOffset + i * NodeStride) : 0;
        if (sends) {
            for (int j = 0; j < 2; ++j)
                label(c, slot(r.left, r.right, 124, 23, j, 2), j ? "REV" : "DLY",
                      j ? CColor{142, 230, 206, 255} : hit, 11, kCenterText);
        } else
            label(c, {r.left, 124, r.right, 146}, i == 8 ? "OUTPUT" : engines[kind], dim, 11, kCenterText);
        double level = std::clamp(double(f.meters[i == 8 ? AudioMeters : MeterOffset + i].load()), 0., 1.);
        line(c, r.left + 7, 147, r.right - 7, 147, i == node() ? hit : rule);
        if (!sends && i < Nodes) {
            double x = r.left + 8 + (r.getWidth() - 16) * panRight(i);
            fill(c, {x - 1, 144, x + 1, 151}, hit);
        }
        if (!sends && level > 0) {
            double end = i == 8 ? 484 : 419;
            double height = (end - 176) * std::clamp(1. + std::log10(std::max(.001, level)) / 3., 0., 1.);
            fill(c, {r.right - 9, end - height, r.right - 6, end}, CColor{142, 230, 206, 255});
        }
        if (sends && sendFocus / 2 == i) {
            double x = r.left + (sendFocus % 2 ? .75 : .25) * r.getWidth();
            line(c, x - 12, 147, x + 12, 147, sendFocus % 2 ? CColor{142, 230, 206, 255} : hit, 2);
        }
    }
}
static CColor waterfallColor(float value) {
    constexpr CColor palette[] = {plot,
                                  {33, 39, 75, 255},
                                  {57, 89, 175, 255},
                                  {66, 153, 119, 255},
                                  {208, 198, 94, 255},
                                  {255, 237, 207, 255}};
    float v = std::clamp(value, 0.f, 1.f) * 5;
    int k = std::min(4, int(v));
    auto lerp = [&](uint8_t a, uint8_t b) { return uint8_t(a + (b - a) * (v - k)); };
    return {lerp(palette[k].red, palette[k + 1].red), lerp(palette[k].green, palette[k + 1].green),
            lerp(palette[k].blue, palette[k + 1].blue), 255};
}
void ThorSurface::sampleMeters() {
    bool newSpectrum = false;
    // Re-enable when the host reopens a previously hidden editor.
    f.nodeTap.enable(meterPage != 2);
    f.outputTap.enable(meterPage != 1);
    const double now = nowMs();
    float decay = lastMeterTime ? float(std::clamp((now - lastMeterTime) * .036, 0., 60.)) : 0.f;
    lastMeterTime = now;
    for (auto &level : levelDb)
        level = std::max(-90.f, level - decay);
    const float release = std::pow(10.f, -decay / 20.f);
    leftPeak *= release;
    rightPeak *= release;
    for (int window = 0; window < 4; ++window) {
        if (!f.nodeTap.read([&](const float *p, int n) {
                if (meterPage == 1) {
                    for (int i = 0; i < 8; i += 2)
                        analyzer.analyze(p + i, 8, f.analysisRate, spectra[i], spectra[i + 1], false, n,
                                         &spectralPeaks[i], &spectralPeaks[i + 1]);
                } else {
                    std::array<float, 8> peak{};
                    for (int i = 0; i < n; ++i)
                        for (int ch = 0; ch < 8; ++ch)
                            peak[ch] = std::max(peak[ch], std::abs(p[8 * i + ch]));
                    for (int ch = 0; ch < 8; ++ch)
                        levelDb[ch] =
                            std::max(levelDb[ch], 20.f * std::log10(std::max(.00003162f, peak[ch])));
                }
            }))
            break;
    }
    for (int window = 0; window < 4; ++window) {
        if (!f.outputTap.read([&](const float *p, int n) {
                if (meterPage == 0) {
                    float peak = 0;
                    for (int i = 0; i < 2 * n; ++i)
                        peak = std::max(peak, std::abs(p[i]));
                    levelDb[8] = std::max(levelDb[8], 20.f * std::log10(std::max(.00003162f, peak)));
                    return;
                }
                newSpectrum = true;
                spectrumFrames = n;
                stereoScope.add(p, n, f.analysisRate, now);
                Spectrum::Row other;
                historyHead = (historyHead + rows - 1) % rows;
                analyzer.analyze(p, 2, f.analysisRate, history[historyHead], other, true, n);
                for (int i = 0; i < n; ++i) {
                    leftPeak = std::max(leftPeak, std::abs(p[2 * i]));
                    rightPeak = std::max(rightPeak, std::abs(p[2 * i + 1]));
                }
            }))
            break;
    }
    if (meterPage != 2 || !newSpectrum)
        return;
    if (!scopeImage)
        scopeImage = owned(new CBitmap(StereoScope::Size, StereoScope::Size));
    if (auto pixels = owned(CBitmapPixelAccess::create(scopeImage))) {
        StereoScope::Image density;
        stereoScope.rasterize(density);
        for (int y = 0; y < StereoScope::Size; ++y)
            for (int x = 0; x < StereoScope::Size; ++x) {
                pixels->setPosition(x, y);
                const unsigned a = density[y * StereoScope::Size + x];
                pixels->setColor(
                    {uint8_t(151 * a / 255), uint8_t(232 * a / 255), uint8_t(173 * a / 255), uint8_t(a)});
            }
    }
    if (!waterfall)
        waterfall = owned(new CBitmap(Spectrum::Bands, rows));
    auto pixels = owned(CBitmapPixelAccess::create(waterfall));
    if (!pixels)
        return;
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < Spectrum::Bands; ++x) {
            pixels->setPosition(x, y);
            pixels->setColor(waterfallColor(history[(historyHead + y) % rows][x]));
        }
}
void ThorSurface::drawAnalysis(CDrawContext *c) {
    if (meterPage == 1) {
        constexpr double x0 = 68, x1 = 753;
        double logSpan = std::log(std::min(16000., f.analysisRate.load() * .5) / 32.);
        auto freqX = [&](double hz) { return x0 + (x1 - x0) * std::log(hz / 32.) / logSpan; };
        for (int hz : {32, 125, 500, 2000, 8000, 16000}) {
            double x = freqX(hz);
            if (x > x1 + .1)
                continue;
            line(c, x, 106, x, 486, rule);
            label(c, {x - 22, 77, x + 22, 104}, hz >= 1000 ? number(hz / 1000) + "k" : number(hz), dim, 10,
                  kCenterText);
        }
        label(c, {762, 77, 850, 104}, "STRONGEST", dim, 11, kRightText);
        label(c, {850, 77, 928, 104}, "dBFS", dim, 11, kRightText);
        for (int n = 0; n < 8; ++n) {
            double y = 108 + n * 47, bottom = y + 44;
            label(c, {22, y, 61, bottom}, "N" + number(n + 1), n == node() ? hit : dim, 12);
            line(c, x0, bottom, x1, bottom, rule);
            CPoint prev{x0, bottom};
            for (int b = 0; b < Spectrum::Bands; ++b) {
                CPoint next{x0 + (x1 - x0) * (b + .5) / Spectrum::Bands, bottom - 38 * spectra[n][b]};
                line(c, prev.x, prev.y, next.x, next.y, n == node() ? hit : dim);
                prev = next;
            }
            const auto &peaks = spectralPeaks[n];
            for (auto it = peaks.rbegin(); it != peaks.rend(); ++it)
                if (it->hz > 0) {
                    double x = freqX(it->hz), py = bottom - 38 * std::clamp((it->db + 84) / 84., 0., 1.);
                    c->setFillColor(&*it == &peaks[0] ? hit : pos);
                    c->drawEllipse({x - 2, py - 2, x + 2, py + 2}, kDrawFilled);
                }
            label(c, {756, y, 850, bottom}, peaks[0].hz ? number(int(std::lround(peaks[0].hz))) + " Hz" : "—",
                  text, 11, kRightText);
            label(c, {851, y, 928, bottom}, peaks[0].hz ? decimal(peaks[0].db, "%.1f") : "—", dim, 11,
                  kRightText);
        }
        label(c, {68, 494, 929, 533},
              "32 Hz – " + number(int(std::min(16000., f.analysisRate.load() * .5) / 1000)) +
                  " kHz    /    Up to 8 peaks per node    /    −84 to 0 dBFS",
              dim, 11);
        return;
    }
    fill(c, {68, 99, 610, 468}, plot);
    if (waterfall) {
        CGraphicsTransform transform;
        transform.scale(542. / Spectrum::Bands, 369. / rows).translate(68, 99);
        CDrawContext::Transform image(*c, transform);
        waterfall->draw(c, {0, 0, Spectrum::Bands, rows});
    }
    for (int sec = 0;; sec += 2) {
        double y = 99. + 369. * sec * f.analysisRate.load() / (rows * spectrumFrames);
        if (y > 468)
            break;
        if (sec)
            line(c, 68, y, 610, y, alpha(dim, 56));
        label(c, {17, y - 11, 62, y + 12}, sec ? number(sec) + "s" : "NOW", dim, 10, kRightText);
    }
    for (int hz : {50, 200, 1000, 5000, 15000}) {
        double t = std::log(hz / 32.) / std::log(std::min(16000, f.analysisRate.load() / 2) / 32.);
        if (t > 1)
            continue;
        double x = 68 + 542 * t;
        line(c, x, 99, x, 468, alpha(dim, 42));
        label(c, {x - 25, 471, x + 25, 500}, hz >= 1000 ? number(hz / 1000) + "k" : number(hz), dim, 11,
              kCenterText);
    }
    for (int i = 0; i < 128; ++i)
        fill(c, {452. + i, 503, 453. + i, 508}, waterfallColor(i / 127.f));
    label(c, {400, 494, 447, 519}, "−84", dim, 10, kRightText);
    label(c, {584, 494, 644, 519}, "0 dBFS", dim, 10);
    constexpr double x = 785, y = 259, r = 132;
    label(c, {650, 92, 920, 124}, "MID / SIDE", text, 11, kCenterText);
    fill(c, {x - r, y - r, x + r, y + r}, plot);
    const CPoint corners[] = {{x, y - r}, {x + r, y}, {x, y + r}, {x - r, y}};
    for (int i = 0; i < 4; ++i) {
        auto a = corners[i], b = corners[(i + 1) % 4];
        line(c, a.x, a.y, b.x, b.y, rule);
    }
    line(c, x - r, y, x + r, y, dim, .6);
    line(c, x, y - r, x, y + r, dim, .6);
    line(c, x - r / 2, y - r / 2, x + r / 2, y + r / 2, rule);
    line(c, x + r / 2, y - r / 2, x - r / 2, y + r / 2, rule);
    if (scopeImage && stereoScope.recent(nowMs())) {
        CGraphicsTransform t;
        t.scale(2 * r / StereoScope::Size, 2 * r / StereoScope::Size).translate(x - r, y - r);
        CDrawContext::Transform image(*c, t);
        scopeImage->draw(c, {0, 0, StereoScope::Size, StereoScope::Size});
    }
    label(c, {x - r / 2 - 31, y - r / 2 - 24, x - r / 2 - 6, y - r / 2 - 1}, "L", dim, 10, kRightText);
    label(c, {x + r / 2 + 6, y - r / 2 - 24, x + r / 2 + 31, y - r / 2 - 1}, "R", dim, 10);
    label(c, {672, 411, 925, 437}, "PEAK dBFS", dim, 10);
    auto barX = [](float db) { return 672. + 198. * (60 + db) / 60; };
    constexpr CColor colors[] = {{80, 198, 94, 255}, {237, 206, 85, 255}, {237, 98, 93, 255}};
    constexpr float ends[] = {-12, -3, 0};
    for (int i = 0; i < 2; ++i) {
        float amp = i ? rightPeak : leftPeak;
        float dbfs = 20 * std::log10(std::max(.00003162f, amp));
        double yy = 452. + 24 * i;
        label(c, {637, yy - 11, 662, yy + 12}, i ? "R" : "L", text, 11, kRightText);
        fill(c, {672, yy - 5, 870, yy + 5}, panel);
        float lo = -60;
        for (int j = 0; j < 3 && dbfs > lo; ++j) {
            fill(c, {barX(lo), yy - 4, barX(std::min(dbfs, ends[j])), yy + 4}, colors[j]);
            lo = ends[j];
        }
        for (int mark : {-60, -36, -12, 0}) {
            double xx = barX(mark);
            line(c, xx, yy - 5, xx, yy + 5, rule, .75);
            if (i)
                label(c, {xx - 17, 489, xx + 17, 511}, number(mark), dim, 10, kCenterText);
        }
        label(c, {875, yy - 11, 925, yy + 12}, dbfs > -89.99 ? decimal(dbfs, "%.1f") : "−∞", text, 11,
              kRightText);
    }
    float gain = f.meters[AudioMeters + 1].load();
    double reduction = gain > 0 ? std::max(0., -20. * std::log10(double(gain))) : 0.;
    label(c, {68, 502, 390, 533}, "LIMITER   " + decimal(reduction, "%.1f") + " dB reduction", dim, 12);
}
void ThorSurface::drawMeters(CDrawContext *c) {
    label(c, {30, 18, 336, 74}, "METERS", text, 16);
    if (meterPage) {
        drawAnalysis(c);
        return;
    }
    for (int tick : {-48, -24, -12, 0}) {
        double x = 240 + 620 * (tick + 60) / 60.;
        label(c, {x - 20, 86, x + 20, 113}, number(tick), dim, 11, kCenterText);
        line(c, x, 119, x, 497, alpha(rule, 105));
    }
    label(c, {865, 86, 932, 113}, "dBFS", dim, 11, kRightText);
    for (int n = 0; n <= 8; ++n) {
        double y = 127 + 44 * n;
        double dbfs = levelDb[n];
        label(c, {30, y - 13, 78, y + 23}, n == 8 ? "OUT" : "N" + number(n + 1),
              n == node() || n == 8 ? hit : text, 14);
        label(c, {87, y - 13, 232, y + 23}, n == 8 ? "STEREO" : engines[val(NodeOffset + n * NodeStride)],
              dim, 12);
        fill(c, {240, y + 4, 860, y + 10}, panel);
        double width = 620 * std::clamp((dbfs + 60) / 60., 0., 1.);
        if (width > 0)
            fill(c, {240, y + 4, 240 + width, y + 10},
                 n == 8 || n == node() ? hit : CColor{139, 173, 150, 255});
        label(c, {863, y - 13, 933, y + 23}, dbfs > -89.99 ? decimal(dbfs, "%.1f") : "−∞", dim, 12,
              kRightText);
        if (n == 7)
            line(c, 30, y + 31, 929, y + 31, rule);
    }
}
void ThorSurface::drawRelay(CDrawContext *c) {
    label(c, {25, 9, 493, 57}, "FRACTURE RELAY", text, 16);
    for (int n = 0; n < 8; ++n) {
        double y = 97 + 52 * n;
        int arrival = int(std::round(f.meters[RelayLights + n]));
        bool held = (relayMask() | f.relayHolds()) & (1u << n);
        int ms = held ? f.relayLength(n) : std::abs(arrival);
        label(c, {22, y - 18, 50, y + 18}, number(n + 1), ms ? (arrival < 0 ? neg : pos) : dim, 15);
        line(c, 160, y, 932, y, (f.relayHolds() & (1u << n)) ? pos : rule);
        for (int i = 0; i < 96; ++i) {
            double x = 160 + 772 * i / 95., h = 15 * relayTrace[n][(i + relayHead) % 96];
            if (h > .5)
                line(c, x, y - h, x, y + h, dim);
        }
        if (ms) {
            double x = 160 + 772 * std::clamp(std::log(std::abs(ms) / 8.) / std::log(30.), 0., 1.);
            line(c, x, y - 16, x, y + 16, arrival < 0 ? neg : pos, 2);
            if (arrival < 0)
                line(c, x - 4, y - 4, x, y, neg, 2);
            double labelX = std::min(x + 7, 875.);
            label(c, {labelX, y - 26, labelX + 62, y - 4}, number(std::abs(ms)) + " ms",
                  arrival < 0 ? neg : pos, 11);
        }
    }
    label(c, {25, 490, 250, 534}, "TAP RESPONSE", dim, 11);
    label(c, {160, 490, 226, 534}, "8 ms", dim, 11);
    if (helpers)
        label(c, {280, 490, 858, 534},
              val(RelayHops) ? "HOLD TO LOOP  /  SHIFT-CLICK TO LATCH"
                             : "HOLD TO SUSTAIN  /  SHIFT-CLICK TO LATCH",
              dim, 12, kCenterText);
    label(c, {855, 490, 933, 534}, "240 ms", dim, 11, kRightText);
}
void ThorSurface::drawPan(CDrawContext *c) {
    label(c, {569, 18, 925, 62}, "ROTATION  " + display(PanRotation), val(PanMode) ? hit : dim, 14,
          kCenterText);
    line(c, panX - panRadius, panY, panX + panRadius, panY, rule);
    line(c, panX, panY - panRadius, panX, panY + panRadius, rule);
    c->setFrameColor(rule);
    c->setLineWidth(.85);
    c->drawEllipse({panX - panRadius, panY - panRadius, panX + panRadius, panY + panRadius}, kDrawStroked);
    int selected = pendingPan >= 0 ? pendingPan : node();
    auto origin = panPoint(selected);
    const double balance = panRight(selected);
    for (int side = 0; side < 2; ++side) {
        const double x = side ? 886 : 608;
        line(c, origin.x, origin.y, x, 455,
             alpha(hit, 36 + int(std::lround(155 * (side ? balance : 1 - balance)))));
        line(c, x - 10, 448, x + 10, 448, dim);
        label(c, {x - 19, 450, x + 19, 473}, side ? "R" : "L", text, 12, kCenterText);
    }
    for (int i = 0; i < Nodes; ++i) {
        auto p = panPoint(i);
        CRect disk{p.x - 14, p.y - 14, p.x + 14, p.y + 14};
        c->setFillColor(i == pendingPan ? hit : back);
        c->setFrameColor(i == selected ? hit : dim);
        c->setLineWidth(i == selected ? 1.3 : .8);
        c->drawEllipse(disk, kDrawFilledAndStroked);
        label(c, disk, number(i + 1), i == pendingPan ? back : i == selected ? hit : text, 12, kCenterText);
    }
    if (helpers)
        label(c, {566, 490, 928, 526}, "DRAG RING TO ROTATE  ·  DRAG NODE TO SWAP", dim, 11, kCenterText);
}
void ThorSurface::draw(CDrawContext *c) {
    refreshProject();
    c->setDrawMode(kAntiAliasing);
    fill(c, getViewSize(), back);
    CDrawContext::Transform logical(*c, CGraphicsTransform().scale(scale, scale));
    if (view == View::Grid || view == View::Wires || view == View::Pan) {
        if (!wireSurface())
            drawGrid(c);
        else
            drawWires(c);
        line(c, 543, 23, 543, 517, rule);
        if (view == View::Pan)
            drawPan(c);
        else
            drawPad(c);
        label(c, {52, 509, 365, 539}, mod ? "MODULATION" : "GAIN", dim, 11);
        if (helpers && mod && wireSurface())
            label(c, {215, 508, 530, 540}, "BRIGHTNESS = ROUTE STRENGTH", dim, 10, kRightText);
    } else if (view == View::Shortcuts) {
        label(c, {30,headerTop,460,headerBottom}, "KEYBOARD", text,16);
        static const char *lines[][2] = {
            {"M   MIXER","S   SENDS"}, {"I   INSERTS","F   FX"},
            {"B   BROWSE SOUNDS","E   EDIT SOUND"}, {"L   SCENES","C   CONTROL CLIP"},
            {"U   SETUP","D   DAW"}, {"1   GRID","2   WIRES"},
            {"3   METERS","4   RELAY"}, {"K   KEYBOARD","ESC   BACK"}};
        for (int i=0;i<8;++i) for (int col=0;col<2;++col)
            label(c,slot(30,930,85+52*i,44,col,2),lines[i][col],text,16);
    } else if (view == View::Daw) {
        label(c, {30,headerTop,460,headerBottom}, "DAW", text,16);
        static const char *titles[] = {"PROGRAM CH 1","LAUNCH","ON PLAY","CLIP CLOCK","FX OUTS"};
        for (int i=0;i<5;++i) label(c,slot(30,930,76,29,i,5),titles[i],dim,13,kCenterText);
        for (int i=0;i<8;++i) label(c,slot(30,930,169,29,i,8),"MACRO "+number(i+1),dim,13,kCenterText);
        std::string status = f.clockReady ? "DAW CLOCK" : "FREE / STOPPED";
        if (f.nextScene >= 0) status += "     NEXT SCENE "+number(f.nextScene+1);
        if (f.nextClip >= 0) status += "     NEXT CLIP "+number(f.nextClip+1);
        label(c,{30,498,930,530},status,dim,13);
    } else if (view == View::Meters)
        drawMeters(c);
    else if (view == View::Bay)
        drawBay(c);
    else if (view == View::Relay)
        drawRelay(c);
    else if (view == View::Sound || view == View::Browser) {
        label(c, {30, headerTop, f.recording() ? 463. : 619., headerBottom},
              (view == View::Browser ? "SOUND BROWSER   ·   N" : "N") + number(node() + 1) + "   ·   " +
                  engines[val(nodeId(0))],
              text, 16);
        line(c, 30, 76, 930, 76, rule);
        if (helpers)
            label(c, {30, 436, 930, 468},
                  view == View::Browser ? "SELECT A SOUND, THEN LOAD IT INTO THE NODE"
                                        : "SELECT A PARAMETER, THEN USE LEFT / RIGHT TO ADJUST",
                  dim, 11);
    } else if (authorView()) {
        if (view != View::Arrangement)
            line(c, 30, 76, 930, 76, rule);
        const char *title = view == View::Arrangement ? "SEQUENCE"
                            : view == View::Library   ? "SCENE LIBRARY"
                            : view == View::Factory   ? "ADD FACTORY SCENES"
                            : view == View::PickScene ? "ASSIGN SCENE"
                            : view == View::Delete    ? "DELETE SCENE?"
                            : view == View::CopySound ? "COPY NODE SOUND"
                            : nameMode == 2           ? "RENAME SCENE"
                                                      : "SAVE SCENE";
        if (view == View::ManageScene && imported->scenes.count(manageSlot))
            label(c, {30, headerTop, 775, headerBottom}, imported->scenes.at(manageSlot).name, text, 16);
        else if (view == View::CopySound)
            label(c, {30, headerTop, 775, headerBottom}, "COPY TO   /   NODE " + number(copyNode + 1) + "   /   " + engines[copyKind], text, 16);
        else
            label(c, {30, headerTop, 454, headerBottom}, title, text, 16);
        if (view == View::Arrangement) {
            const auto &q = imported->sequence;
            label(c, {28, 189, 95, 222}, "STEP", dim, 11);
            label(c, {117, 189, 466, 222}, "SCENE", dim, 11);
            label(c, {478, 189, 680, 222}, "STEP FADE", dim, 11);
            label(c, {724, 189, 910, 222}, "MOVE", dim, 11);
            std::string state = !f.current().sequence ? "STOPPED" : f.sequencePaused ? "PAUSED" : "PLAY";
            int step = f.playingStep.load();
            if (f.current().sequence && step >= 0 && step < q.length) {
                const auto it = imported->scenes.find(q.steps[step].slot);
                state += "   " + number(step + 1) + "/" + number(q.length);
                if (it != imported->scenes.end())
                    state += " · " + it->second.name;
            }
            label(c, {407, 73, 928, 115}, state, dim, 12, kRightText);
            if (!q.length)
                label(c, {30, 243, 700, 289}, imported->scenes.empty() ? "Save a scene in Scenes, then choose Add Scene." : "Choose Add Scene to start the sequence.", dim, 13);
        }
        if (view == View::CopySound) {
            label(c, {25, 91, 928, 128}, "PASTE", dim, 13);
            label(c, {25, 463, 931, 519}, pasteStatus, dim, 14);
            label(c, {25, 233, 928, 269}, "PASTE WITH VARIATION", dim, 13);
        }
        if (view == View::Library || view == View::PickScene) {
            auto it = imported->scenes.lower_bound(8 * scenePage);
            if (it == imported->scenes.end() || it->first >= 8 * (scenePage + 1))
                label(c, {25, 82, 931, 144}, "No saved scenes on this page.", dim, 13);
            if (lastScenePage() > 0)
                label(c, {145, 407, 811, 451}, number(scenePage + 1) + "/" + number(lastScenePage() + 1),
                      dim, 13, kCenterText);
        }
        if (view == View::Delete && imported->scenes.count(manageSlot))
            label(c, {25, 130, 920, 195},
                  "Remove " + imported->scenes.at(manageSlot).name + ", its four clips and its sequence steps?",
                  text, 13);
    } else
        drawMix(c);
    std::string title =
        clips ? "SC " + number(currentSlot() + 1) + " · " +
                    number(scene() ? int(std::distance(f.take().lanes.begin(),
                                                       f.take().lanes.lower_bound(StrikeEvent)))
                                   : 0) +
                    " PARAMS"
        : page == Page::Patch && patchTab == 2 ? "MATRIX / SEND · N" + number(node() + 1)
        : page == Page::Patch && patchTab == 1 ? "MATRIX / STRUCTURE"
        : page == Page::Nodes && view == View::Bay
            ? "N" + number(node() + 1) + " " + char('A' + insertSlot) + " · " +
                  (wireDest >= 0 ? "CABLE" : bay::kinds[val(bay::slot(node(), insertSlot))])
        : page == Page::Nodes  ? "MATRIX / NODE " + number(node() + 1)
        : page == Page::Scenes ? "MATRIX / " + (scene() ? scene()->name : std::string("WORKING PATCH"))
        : page == Page::Mix    ? "MATRIX / NODE " + number(node() + 1)
        : page == Page::Motion ? "MOTION / FIELD"
        : page == Page::Fx     ? "FX"
        : page == Page::Setup  ? (settingsOpen ? "SETUP / SETTINGS" : "SETUP")
        : routePad             ? "MATRIX / ROUTE"
                               : "MATRIX / BRUSH";
    label(c,
          {left, 113,
           (clips || page == Page::Patch || page == Page::Nodes || page == Page::Motion)
               ? left + 168
               : (f.recording() ? right - 106 : right),
           160},
          title, f.recording() && page != Page::Setup ? recordText : text, 12);
    for (const auto &a : controls) {
        drawControl(c, a);
        for (const auto &g : pointers) {
            if (!g.pressed || !sameButton(a, *g.pressed) || disabled(a) || !a.box.pointInside(g.mouse)) continue;
            auto outline = a.box;
            outline.inset(1, 1);
            edge(c, outline, hit, 2);
        }
    }
    if (keyboardControl >= 0 && keyboardControl < int(controls.size()))
        edge(c, controls[keyboardControl].box, hit, 1.2);
    if (clips) {
        if (scene()) {
            line(c, left, 371, right, 371, rule, 2);
            if (int position = f.clipPosition(); position >= 0)
                line(c, left, 371, left + (right - left) * position / ClipTicks, 371, hit, 3);
        } else
            label(c, {left, 181, right, 251}, "Choose a scene to record a Control Clip", dim, 13);
    } else if (page == Page::Nodes && view != View::Bay)
        label(c, {left, 212, right, 260}, engines[val(nodeId(0))], text, 16);
    else if (page == Page::Setup && settingsOpen) {
        label(c, {left, 286, right - 166, 316}, "PEAK  " + number(f.peakMicros.load()) +
              " us    OVER BUDGET  " + number(f.overBudget.load()), dim, 12);
        label(c, {left, 317, right - 166, 347}, "GESTURE OVERFLOW  " + number(f.lostGestures.load()), dim, 12);
    }
    else if (page == Page::Setup && !settingsOpen && !f.projectFile.empty())
        label(c, {left, 300, right, 349}, f.projectFile.filename().u8string(), dim, 13);
    else if (page == Page::Scenes)
        label(c, {right - 53, 253, right, 275}, number(scenePage + 1) + " / " + number(lastScenePage() + 1),
              dim, 13, kCenterText);
    else if (page == Page::Fx && fxTab == 3) {
        label(c, slot(left, right, 366, 49, 0, 3), "DAW OUTPUTS", dim, 12);
        label(c, {left, 419, right, 448}, f.nodeOutputs ? "1–2  MAIN     3–10  NODES 1–8 (MONO)" : "1–2  MAIN (STEREO)",
              dim, 12);
        const char *names[] = {"SAMPLE RATE", "AUDIO", "PEAK", "LIMITER", "BLOCK SIZE"};
        std::string readings[] = {
            decimal(f.hostRate.load() / 1000., "%.1f kHz"), f.running ? "RUNNING" : "PAUSED",
            db(f.meters[AudioMeters].load()),
            decimal(f.running ? -20. * std::log10(std::clamp(f.meters[AudioMeters + 1].load(), .001f, 1.f))
                              : 0.,
                    "%.1f dB"),
            number(f.lastBlock.load()) + " frames"};
        for (int i = 0; i < 5; ++i) {
            auto r = slot(left, right, 221. + 70 * ((i + 1) / 3), 62, (i + 1) % 3, 3);
            fill(c, r, panel);
            edge(c, r, rule, .8);
            label(c, {r.left + 8, r.top + 2, r.right - 8, r.top + 23}, names[i], dim, 11);
            label(c, {r.left + 8, r.top + 22, r.right - 8, r.bottom - 5}, readings[i], text, 16);
        }
    }
    std::string status =
        f.running ? (f.manual() ? "AUDIO   ·   FREE RUN" : "AUDIO   ·   HOST PLAYING") :
        (f.nodeOutputs ? "MAIN + NODES   ·   READY" : "STEREO   ·   READY");
    if (f.current().sequence) {
        const auto &score = imported->sequence;
        int step = f.playingStep.load();
        if (step >= 0 && step < score.length) {
            const auto sceneSlot = score.steps[step].slot;
            auto it = imported->scenes.find(sceneSlot);
            status = std::string(f.sequencePaused.load() ? "PAUSED STEP " : "STEP ") + number(step + 1) +
                     "/" + number(score.length) +
                     (it == imported->scenes.end() ? "" : " · " + it->second.name);
        }
    }
    if ((clips || f.recording()) && scene()) {
        const auto &t = f.take();
        int hits = 0;
        for (auto i = t.lanes.lower_bound(StrikeEvent); i != t.lanes.end(); ++i)
            hits += int(i->second.size());
        status = std::string(f.recording() ? "REC CLIP " : "CLIP ") + number(currentClip() + 1) + " · " +
                 number(hits) + " HITS · ";
        int position = f.clipPosition();
        if (position >= 0 || f.recording())
            status += decimal(t.length * std::max(0, position) / (1000. * ClipTicks), "%.2f") + " / ";
        status += decimal(t.length * .001, "%.2f s");
    }
    label(c, {left, 454, right, 480}, f.error.empty() ? status : f.error,
          f.error.empty() ? (f.recording() ? recordText : dim) : pos, 12);
    setDirty(false);
}
void ThorSurface::activate(const Control &a) {
    if (disabled(a))
        return;
    if (f.recording() &&
        (a.action == Action::BayKind || a.action == Action::Unpatch ||
         (a.action == Action::BayOps && a.arg >= 1 && a.arg <= 5) || (a.action == Action::BaySlot && bayOp) ||
         (a.action == Action::Choice && a.arg >= BayWires && a.arg < ReactiveBus))) {
        f.error = "Finish clip recording to repatch";
        return;
    }
    switch (a.action) {
    case Action::ResetPan: {
        Instrument::Batch batch(f);
        pendingPan = -1;
        arm(PanRotation);
        f.gesture(PanRotation, 0, CLAP_EVENT_PARAM_VALUE);
        end(PanRotation);
        for (int n = 0; n < Nodes; ++n)
            set(PanSlot + n, n);
        break;
    }
    case Action::PatchTab:
        patchTab = a.arg;
        randomMenu = false;
        break;
    case Action::NodeTab:
        view = a.arg ? View::Bay : matrix;
        chooser = false;
        wireDest = wireSource = -1;
        bayOp = 0;
        break;
    case Action::MotionTab:
        motionTab = a.arg;
        break;
    case Action::Structure:
        shape = a.arg;
        break;
    case Action::Apply: {
        Instrument::Batch transaction(f);
        if (!amount)
            break;
        undoShape.clear();
        for (int d = 0; d < 8; ++d)
            for (int n = 0; n < 8; ++n) {
                int target = n == d ? 65 : 0;
                if (n != d) {
                    if (shape == 1 && (n ^ 1) == d)
                        target = n % 2 ? -43 : 64;
                    if (shape == 2 && (n == node() || d == node()))
                        target = (n + d) % 2 ? -52 : 52;
                    if (shape == 3 && n / 4 == d / 4 && (n + 1) % 4 == d % 4)
                        target = 64;
                    if (shape == 3 && ((n == 3 && d == 4) || (n == 7 && d == 0)))
                        target = -23;
                }
                int id = d * 8 + n, old = f.value(id);
                change(undoShape, id, old + int(std::floor((target - old) * amount * .01 + .5)));
            }
        break;
    }
    case Action::Restore:
        if (!a.arg)
            restore(undoShape);
        else if (undoRoll) {
            {
                Instrument::Batch transaction(f);
                for (int id : editableIds)
                    if (id != Level && (id < Mute || id >= Solo + Nodes) && f.value(id) != (*undoRoll)[id])
                        set(id, (*undoRoll)[id], false);
            }
            undoRoll.reset();
            undoBay.reset();
            undoShape.clear();
            f.reseedIfRunning();
        }
        break;
    case Action::RandomMenu:
        randomMenu = !randomMenu;
        break;
    case Action::Roll:
        roll(a.arg);
        randomMenu = false;
        break;
    case Action::Record:
        confirmClear = false;
        f.toggleRecord();
        if (f.recording() && clipEditorPage())
            clips = false;
        break;
    case Action::Rewind:
        f.rewindClip();
        break;
    case Action::EnableClip:
        f.editTake(f.take().length, !f.take().enabled);
        break;
    case Action::UndoClip:
        f.undoTake();
        break;
    case Action::ClearClip:
        if (confirmClear)
            f.editTake(f.take().length, true, true);
        confirmClear = !confirmClear;
        break;
    case Action::GrainPage:
        grainPage = a.arg;
        break;
    case Action::ChooseKind:
        chooser = !chooser;
        break;
    case Action::BayKind:
        set(bay::slot(node(), insertSlot), a.arg);
        chooser = false;
        grainPage = 0;
        break;
    case Action::Unpatch:
        if (wireDest >= 0)
            set(bay::wire(wireDest), 0);
        wireSource = -1;
        break;
    case Action::BaySlot: {
        Instrument::Batch transaction(f);
        bool editing = bayOp == 0;
        if (bayOp == 4 && a.arg / 3 != bayOrigin / 3) {
            for (int i = 0; i < 3; ++i)
                pasteModule(a.arg / 3 * 3 + i, bayClipboard[i]);
        } else if ((bayOp == 3 || bayOp == 5) && a.arg != bayOrigin) {
            if (bayOp == 5)
                pasteModule(bayOrigin, readModule(a.arg));
            pasteModule(a.arg, bayClipboard[0]);
        }
        if (bayOp == 5)
            bayOp = 0;
        insertSlot = a.arg % 3;
        route = a.arg / 3 * 8 + route % 8;
        chooser = editing && !val(bay::slot(node(), insertSlot));
        wireDest = wireSource = -1;
        grainPage = 0;
        break;
    }
    case Action::BayOps:
        if (a.arg == 0) {
            view = matrix;
            bayOp = 0;
        } else if (a.arg == 1) {
            roll(4);
            insertSlot = 0;
            bayOp = 0;
        } else if (a.arg == 2 && undoBay) {
            Instrument::Batch transaction(f);
            bay::undoRoll(
                undoBay->before, undoBay->after, [&](int id) { return f.value(id); },
                [&](int id, int v) { set(id, v); });
            undoBay.reset();
        } else {
            bayOp = a.arg == 6 || bayOp == a.arg ? 0 : a.arg;
            if (bayOp) {
                bayOrigin = node() * 3 + insertSlot;
                if (bayOp == 4)
                    for (int i = 0; i < 3; ++i)
                        bayClipboard[i] = readModule(node() * 3 + i);
                else
                    bayClipboard[0] = readModule(bayOrigin);
            }
        }
        wireDest = wireSource = -1;
        chooser = false;
        break;
    case Action::Settings:
        settingsOpen = !settingsOpen;
        if (view == View::Daw || view == View::Shortcuts) view = matrix;
        helpers = showHelperText();
        break;
    case Action::DawOption:
        f.daw[a.arg] = (f.daw[a.arg]+1) % (a.arg >= 5 ? 13 : a.arg == 1 ? 3 : a.arg == 3 ? 6 : 2);
        f.notifyChange(false);
        break;
    case Action::DawOutputs:
        if (f.nodeOutputs.exchange(a.arg != 0) != (a.arg != 0))
            f.notifyChange(false);
        break;
    case Action::ResetReport:
        f.clearReport();
        break;
    case Action::HelperText: {
        bool show = !showHelperText();
        if (saveHelperText(show))
            helpers = show;
        else
            f.error = "Could not save the Helper Text setting";
        break;
    }
    case Action::Page:
        confirmClear = false;
        bayOp = 0;
        rememberClipEditor();
        if (a.arg != int(Page::Setup))
            settingsOpen = false;
        if (authorView())
            view = matrix;
        page = Page(a.arg);
        clips = false;
        if (page == Page::Mix)
            view = mixView = View::Mixer;
        else if (view == View::Mixer || view == View::Sends || view == View::Pan || view == View::Browser ||
                 view == View::Sound || view == View::Bay || view == View::Daw || view == View::Shortcuts)
            view = matrix;
        break;
    case Action::View:
        if (view == View::Bay && a.arg != int(View::Bay))
            bayOp = 0;
        view = View(a.arg);
        if (view == View::Mixer || view == View::Sends || view == View::Pan)
            mixView = view;
        if (view == View::Grid || view == View::Wires)
            matrix = view;
        if ((view == View::Grid || view == View::Wires) && page == Page::Mix && mixView == View::Pan)
            view = View::Pan;
        if (view != View::Pan)
            pendingPan = -1;
        break;
    case Action::Brush:
        routePad = a.arg;
        break;
    case Action::Layer:
        mod = a.arg;
        break;
    case Action::Node:
        wireDest = wireSource = -1;
        chooser = false;
        chooseNode(a.arg);
        break;
    case Action::Paint:
        paint(route);
        break;
    case Action::Flip:
        set(target(mod), -val(target(mod)));
        break;
    case Action::Clear:
        set(target(mod), 0);
        break;
    case Action::EngineMenu:
        view = View::Browser;
        candidate = val(nodeId(0));
        family = familyOf[candidate];
        break;
    case Action::Family:
        if (family == a.arg)
            break;
        family = a.arg;
        candidate = int(std::find(std::begin(familyOf), std::end(familyOf), family) - std::begin(familyOf));
        break;
    case Action::Candidate:
        candidate = a.arg;
        break;
    case Action::Load:
        set(nodeId(0), candidate);
        view = matrix;
        break;
    case Action::Choice:
        set(a.arg, a.setting < 0 ? !val(a.arg) : a.setting);
        break;
    case Action::Scene:
    case Action::RecallScene: {
        int slot = a.action == Action::RecallScene ? manageSlot : a.arg;
        if (a.action == Action::RecallScene)
            view = matrix;
        routeRamps = {};
        linkedFaders.clear();
        pendingPan = -1;
        keyboardControl = -1;
        undoShape.clear();
        undoRoll.reset();
        undoBay.reset();
        emptySlot = imported->scenes.count(slot) ? -1 : slot;
        if (emptySlot < 0)
            f.requestLaunch(slot);
        break;
    }
    case Action::ScenePage:
        scenePage = std::clamp(scenePage + a.arg, 0, lastScenePage());
        break;
    case Action::Travel:
        set(RelayHops, (val(RelayHops) + 1) % 4);
        break;
    case Action::Hop: {
        constexpr int lengths[] = {8, 15, 30, 60, 90, 120, 180, 240};
        if (val(RelayHops)) {
            auto it = std::upper_bound(std::begin(lengths), std::end(lengths), val(RelayDelay));
            set(RelayDelay, it == std::end(lengths) ? 8 : *it);
        }
        break;
    }
    case Action::RelayKind:
        set(RelayMode + a.arg, (val(RelayMode + a.arg) + 1) % 4);
        break;
    case Action::Working:
        emptySlot = -1;
        f.select(-2, -1, false);
        break;
    case Action::Sequence:
        view = a.arg ? View::Arrangement : matrix;
        if (!a.arg && f.current().sequence)
            f.select(f.current().slot, f.current().variant, false);
        break;
    case Action::Clip:
        confirmClear = false;
        if (scene())
            f.requestLaunch(f.takeKey().first, a.arg);
        break;
    case Action::EditClipControls:
        editClipControls();
        break;
    case Action::ClipPage:
        if (clips && a.box.left < split) {
            editClipControls();
            break;
        }
        rememberClipEditor();
        clips = !clips;
        confirmClear = false;
        break;
    case Action::Fx:
        rememberClipEditor();
        fxTab = a.arg;
        break;
    case Action::Meter:
        if (meterPage == a.arg)
            break;
        meterPage = a.arg;
        history = {};
        historyHead = 0;
        waterfall = nullptr;
        stereoScope.clear();
        scopeImage = nullptr;
        levelDb.fill(-90);
        spectralPeaks = {};
        spectra = {};
        leftPeak = rightPeak = 0;
        lastMeterTime = 0;
        break;
    case Action::Import:
        open();
        break;
    case Action::Run:
        if (f.manual() || f.running)
            f.pause(false);
        else
            f.setManual(true);
        break;
    case Action::Panic:
        f.pause(true);
        break;
    case Action::Strike:
    case Action::Fracture:
        if (!f.running)
            f.setManual(true);
        f.strike(node(), a.action == Action::Fracture);
        break;
    case Action::Param:
        break;
    default:
        authorAction(a);
        break;
    }
    rebuild();
}
int routeAt(CPoint p) {
    if (p.x < 52 || p.x >= 524 || p.y < 40 || p.y >= 512)
        return -1;
    return int((p.y - 40) / 59) * 8 + int((p.x - 52) / 59);
}
int portAt(double y) {
    int i = int(std::round((y - 57) / 62));
    return i >= 0 && i < 8 && std::abs(y - portY(i)) < 26 ? i : -1;
}
void ThorSurface::contact(const Contact &e) {
    auto &g = pointers[e.slot];
    CPoint pos{e.x / scale, e.y / scale};
    switch (e.phase) {
    case Phase::Down: press(g, pos, false, e.twice, e.pressure); break;
    case Phase::Move:
        g.pressure = e.pressure;
        if (g.pressed) g.mouse = pos;
        else if (g.drag != Drag::None) move(g, pos);
        break;
    case Phase::Up: lift(g, pos); break;
    case Phase::Cancel: finish(g); break;
    }
    invalid();
}
void ThorSurface::onMouseDownEvent(MouseDownEvent &e) {
    if (!e.buttonState.isLeft()) return;
    press(pointers[0], {e.mousePosition.x / scale, e.mousePosition.y / scale},
          e.modifiers.has(ModifierKey::Shift), e.clickCount == 2, penPressure(e.timestamp));
    e.consumed = true;
}
void ThorSurface::onMouseMoveEvent(MouseMoveEvent &e) {
    if (!pointers[0].busy()) return;
    contact({Phase::Move, 0, e.mousePosition.x, e.mousePosition.y, int64_t(e.timestamp), penPressure(e.timestamp)});
    e.consumed = true;
}
void ThorSurface::onMouseUpEvent(MouseUpEvent &e) {
    if (!e.buttonState.isLeft() || !pointers[0].busy()) return;
    lift(pointers[0], {e.mousePosition.x / scale, e.mousePosition.y / scale});
    e.consumed = true;
}
void ThorSurface::press(Pointer &g, CPoint pos, bool shift, bool twice, float pressure) {
    refreshProject();
    if (!nameEdit && getFrame())
        getFrame()->setFocusView(this);
    if (g.busy()) finish(g);
    for (const auto &other : pointers)
        if (other.pressed && other.pressed->action != Action::Strike &&
            other.pressed->action != Action::Fracture) return;
    g.pressure = pressure;
    keyboardControl = -1;
    if (!busy()) f.beginClipGesture();
    g.mouse = g.anchor = pos;
    for (const auto &item : controls)
        if (item.box.pointInside(g.mouse)) {
            Control a = item; // Navigation can replace the layout.
            if (disabled(a))
                return;
            if (a.action == Action::Param) {
                if (ownedParam(a.arg)) return;
                if (a.style == Style::Vertical && shift) {
                    if (!linkedFaders.erase(a.arg))
                        linkedFaders.insert(a.arg);
                    invalid();
                    return;
                }
                if (view == View::Sound && a.box.left < split)
                    selectedField = a.arg;
                g.relativeDrag = view == View::Sound && a.box.left < split && g.mouse.y < a.box.bottom - 23;
                if (a.style == Style::Vertical && view == View::Mixer && a.arg != Level) {
                    route = ((a.arg - NodeOffset) / NodeStride) * 8 + route % 8;
                    rebuild();
                }
                if (a.style == Style::Vertical && view == View::Sends) {
                    int strip = a.arg == VerbReturn || a.arg == DelayReturn
                                    ? 8
                                    : a.arg >= VerbSend ? a.arg - VerbSend : a.arg - DelaySend;
                    sendFocus = 2 * strip + (a.title == "REV");
                    if (strip < 8) {
                        route = strip * 8 + route % 8;
                        rebuild();
                    }
                }
                if (twice) {
                    set(a.arg, defaultValue(a.arg));
                } else {
                    g.drag = Drag::Slider;
                    g.dragId = a.arg;
                    g.dragBox = a.box;
                    g.dragStyle = a.style;
                    g.initial = a.arg < 0 ? val(a.arg) : f.displayValue(a.arg);
                    if (a.style == Style::Vertical && linkedFaders.count(a.arg)) {
                        for (const auto &other : controls) {
                            if (other.style != Style::Vertical || other.arg == a.arg ||
                                !linkedFaders.count(other.arg) || ownedParam(other.arg))
                                continue;
                            g.linkedStart[other.arg] = val(other.arg);
                            arm(other.arg);
                        }
                    }
                    arm(g.dragId);
                    move(g, g.mouse);
                }
            } else {
                if (a.action == Action::Panic) finish();
                else if (busy() && a.action != Action::Strike && a.action != Action::Fracture) return;
                g.pressed = a;
                // Keep performance hits responsive on contact. Commands commit on release.
                if (a.action == Action::Strike || a.action == Action::Fracture || a.action == Action::Panic)
                    activate(a);
            }
            invalid();
            return;
        }
    if (view == View::Bay && g.mouse.x < split) {
        if (dragging(Drag::BayCable)) return;
        g.downJack = bayJackAt(g.mouse);
        if (g.downJack >= 0)
            g.drag = Drag::BayCable;
        return;
    }
    if (view == View::Mixer || view == View::Sends) {
        if (g.mouse.y >= 78 && g.mouse.y < 150 && g.mouse.x >= 30 && g.mouse.x < 830) {
            int n = int((g.mouse.x - 30) / 100);
            if (g.mouse.x < 30 + n * 100 + 95)
                chooseNode(n);
        }
        return;
    }
    if (view == View::Daw || view == View::Shortcuts || authorView() || view == View::Sound || view == View::Browser || view == View::Bay)
        return;
    if (view == View::Relay) {
        if (g.mouse.x >= 160 && g.mouse.x <= 932 && g.mouse.y >= 71 && g.mouse.y < 487) {
            if (shift) {
                if (dragging(Drag::Relay)) return;
                int n = int((g.mouse.y - 71) / 52);
                if (!f.running)
                    f.setManual(true);
                f.toggleRelayHold(n, int(std::round(8 * std::pow(30., (g.mouse.x - 160) / 772.))));
            } else {
                g.drag = Drag::Relay;
                move(g, g.mouse);
            }
        }
        return;
    }
    if (view == View::Meters) {
        if (!meterPage && g.mouse.x >= 30 && g.mouse.x < 929 && g.mouse.y >= 113 && g.mouse.y < 465)
            chooseNode(int((g.mouse.y - 113) / 44));
        if (meterPage == 1 && g.mouse.y >= 108 && g.mouse.y < 484)
            chooseNode(int((g.mouse.y - 108) / 47));
        return;
    }
    if (view == View::Pan && g.mouse.x > 550) {
        if (std::abs(std::hypot(g.mouse.x - panX, g.mouse.y - panY) - panRadius) > 37)
            return;
        if (dragging(Drag::Pan) || ownedParam(PanRotation)) return;
        g.drag = Drag::Pan;
        g.panNode = panHit(g.mouse);
        g.panMoved = false;
        g.panLastAngle = std::atan2(g.mouse.x - panX, panY - g.mouse.y);
        g.panDegrees = val(PanRotation);
        if (g.panNode < 0) {
            g.dragId = PanRotation;
            arm(g.dragId);
        }
        return;
    }
    if (view != View::Pan && xy.pointInside(g.mouse)) {
        if (ownedParam(target(false)) || ownedParam(target(true))) return;
        g.drag = Drag::XY;
        g.dragId = target(false);
        g.secondId = target(true);
        g.initial = val(g.dragId);
        g.initialMod = val(g.secondId);
        arm(g.dragId);
        arm(g.secondId);
        if (!routePad)
            move(g, g.mouse);
        return;
    }
    if (view == View::Grid || (view == View::Pan && !wireSurface())) {
        int r = routeAt(g.mouse);
        if (r < 0)
            return;
        route = r;
        if (routePad) {
            if (ownedParam(mod ? 64 + r : r)) return;
            g.drag = Drag::Trim;
            g.dragId = mod ? 64 + r : r;
            g.initial = val(g.dragId);
            arm(g.dragId);
        } else if (!routePad) {
            g.drag = Drag::Paint;
            move(g, g.mouse);
        }
        rebuild();
        return;
    }
    int port = portAt(g.mouse.y);
    if (port >= 0 && g.mouse.x >= 16 && g.mouse.x <= 86) {
        g.source = port;
        route = node() * 8 + g.source;
        g.drag = Drag::Cable;
    } else if (port >= 0 && g.mouse.x >= 466 && g.mouse.x <= 536)
        route = port * 8 + route % 8;
    else if (g.mouse.x >= 62 && g.mouse.x <= 490) {
        double lo = 0, hi = 1;
        for (int j = 0; j < 10; ++j) {
            double t = (lo + hi) * .5;
            if (cableX(t) < g.mouse.x)
                lo = t;
            else
                hi = t;
        }
        double best = 17;
        for (int i = 0; i < 64; ++i)
            if (val(i)) {
                double d = std::abs(g.mouse.y - cableY(i, (hi + lo) * .5));
                if (d < best) {
                    best = d;
                    route = i;
                }
            }
    }
    rebuild();
}
void ThorSurface::move(Pointer &g, CPoint p) {
    auto previous = g.mouse;
    g.mouse = p;
    if (g.drag == Drag::Relay) {
        int n = (p.x >= 160 && p.x <= 932 && p.y >= 71 && p.y < 487) ? int((p.y - 71) / 52) : -1;
        if (n != g.relayNode) {
            if (n < 0)
                f.releaseRelay(relayMask(&g));
            else {
                if (!f.running)
                    f.setManual(true);
                int ms = int(std::round(8 * std::pow(30., (p.x - 160) / 772.)));
                int step = n >= g.relayNode ? 1 : -1;
                for (int row = g.relayNode < 0 ? n : g.relayNode + step;; row += step) {
                    f.relayTouch(row, ms, relayMask(&g));
                    if (row == n)
                        break;
                }
            }
            g.relayNode = n;
        }
    } else if (g.drag == Drag::XY) {
        if (routePad && std::hypot(p.x - g.anchor.x, p.y - g.anchor.y) < 7 && val(g.dragId) == g.initial &&
            val(g.secondId) == g.initialMod)
            return;
        int x = int(std::lround(routePad ? g.initial + (p.x - g.anchor.x) / 1.29 : (p.x - 747) / 1.29));
        int y = int(std::lround(routePad ? g.initialMod + (g.anchor.y - p.y) / 1.29 : (278 - p.y) / 1.29));
        write(g.dragId, !routePad && std::abs(x) <= 2 ? 0 : std::clamp(x, -100, 100));
        write(g.secondId, !routePad && std::abs(y) <= 2 ? 0 : std::clamp(y, -100, 100));
    } else if (g.drag == Drag::Trim) {
        write(g.dragId, int(std::clamp(g.initial + .8 * (g.anchor.y - p.y), -100., 100.)));
    } else if (g.drag == Drag::Paint) {
        int points = std::max(1, int(std::ceil(std::hypot(p.x - previous.x, p.y - previous.y) / 19.)));
        for (int j = 1; j <= points; ++j) {
            double t = double(j) / points;
            int r = routeAt({previous.x + (p.x - previous.x) * t, previous.y + (p.y - previous.y) * t});
            if (r >= 0 && !(g.painted & (uint64_t(1) << r))) {
                g.painted |= uint64_t(1) << r;
                paint(r, g.pressure);
            }
        }
        rebuild();
    } else if (g.drag == Drag::Slider) {
        const auto &r = g.dragBox;
        int lo = minimum(g.dragId), hi = maximum(g.dragId);
        if (g.relativeDrag && p.x == g.anchor.x && g.initial == val(g.dragId))
            return;
        double t = (p.x - r.left - 9) / (r.getWidth() - 18);
        if (g.relativeDrag)
            t = double(g.initial - lo) / (hi - lo) + (p.x - g.anchor.x) / (r.getWidth() - 18);
        else if (g.dragStyle == Style::Vertical)
            t = (r.bottom - 42 - p.y) / (r.getHeight() - 52);
        if (!g.linkedStart.empty())
            t = double(g.initial - lo) / (hi - lo) + (g.anchor.y - p.y) / (r.getHeight() - 52);
        int target = lo + int(std::lround(std::clamp(t, 0., 1.) * (hi - lo)));
        if (g.linkedStart.empty())
            write(g.dragId, target);
        else {
            Instrument::Batch batch(f);
            write(g.dragId, target);
            for (auto [id, start] : g.linkedStart)
                write(id, std::clamp(start + target - g.initial, minimum(id), maximum(id)));
        }
    } else if (g.drag == Drag::Pan) {
        if (!g.panMoved && std::hypot(p.x - g.anchor.x, p.y - g.anchor.y) < 6)
            return;
        g.panMoved = true;
        if (g.panNode >= 0 || std::hypot(p.x - panX, p.y - panY) < 30)
            return;
        const double angle = std::atan2(p.x - panX, panY - p.y);
        g.panDegrees += std::remainder(angle - g.panLastAngle, double(Tau)) * 360 / Tau;
        g.panLastAngle = angle;
        write(g.dragId, (int(std::lround(g.panDegrees)) % 360 + 360) % 360);
    }
    invalid();
}
void ThorSurface::lift(Pointer &g, CPoint p) {
    if (g.pressed) {
        const auto button = *g.pressed;
        g.pressed.reset();
        g.mouse = p;
        if (button.box.pointInside(g.mouse) && button.action != Action::Strike &&
            button.action != Action::Fracture && button.action != Action::Panic) {
            auto it = std::find_if(controls.begin(), controls.end(), [&](const Control &a) {
                return sameButton(a, button);
            });
            if (it != controls.end())
                activate(button);
        }
        invalid();
        return;
    }
    if (g.drag == Drag::None)
        return;
    move(g, p);
    if (g.drag == Drag::BayCable) {
        int target = bayJackAt(p);
        if (target == g.downJack)
            jack(target);
        else if (target >= 0) {
            wireDest = wireSource = -1;
            jack(g.downJack);
            jack(target);
        }
        g.downJack = -1;
    }
    if (g.drag == Drag::Cable && p.x >= 466 && p.x <= 536) {
        int n = portAt(p.y);
        if (n >= 0) {
            route = n * 8 + g.source;
            if (ownedParam(route) || ownedParam(MotionOffset + route)) { finish(g); return; }
            if (val(route))
                set(route, 0);
            else
                paint(route);
        }
    }
    if (g.drag == Drag::Pan) {
        int dest = panHit(p);
        if (g.panNode < 0)
            pendingPan = -1;
        else if (dest >= 0 && dest != g.panNode)
            swapPan(g.panNode, dest);
        else if (!g.panMoved) {
            if (pendingPan >= 0 && pendingPan != g.panNode)
                swapPan(pendingPan, g.panNode);
            else {
                pendingPan = pendingPan == g.panNode ? -1 : g.panNode;
                chooseNode(g.panNode);
            }
        }
    }
    finish(g);
    rebuild();
}
void ThorSurface::open(bool saving) {
    if (picker)
        return;
    picker = owned(CNewFileSelector::create(getFrame(), saving ? CNewFileSelector::kSelectSaveFile
                                                               : CNewFileSelector::kSelectFile));
    if (!picker)
        return;
    picker->setTitle(saving ? "Save FIZR project" : "Load FIZR project");
    if (saving)
        picker->setDefaultSaveName(f.projectFile.empty() ? "Untitled.fizr"
                                                         : f.projectFile.filename().u8string().c_str());
    picker->addFileExtension(CFileExtension("FIZR project", "fizr"));
    auto weak = std::weak_ptr<int>(life);
    auto keep = picker;
    if (!picker->run([this, weak, saving](CNewFileSelector *s) {
            if (!weak.lock())
                return;
            if (const char *path = s->getSelectedFile(0)) {
                auto file = std::filesystem::u8path(path);
                if (saving) {
                    if (!file.has_extension())
                        file += ".fizr";
                    f.saveProjectFile(file);
                } else {
                    std::ifstream in(file, std::ios::binary | std::ios::ate);
                    auto length = in.tellg();
                    if (length <= 0 || length > std::streamoff(MaxProject))
                        f.error = "Invalid FIZR project size";
                    else {
                        Bytes bytes(static_cast<size_t>(length));
                        in.seekg(0);
                        if (!in.read(reinterpret_cast<char *>(bytes.data()), length))
                            f.error = "Could not read project";
                        else if (f.load(std::move(bytes))) {
                            f.projectFile = file;
                            f.notifyChange(true);
                        }
                    }
                }
            }
            picker = nullptr;
            refreshProject();
            invalid();
        }))
        picker = nullptr;
}
} // namespace
Surface *makeSurface(Instrument &f) { return new ThorSurface(f); }
} // namespace desktop
