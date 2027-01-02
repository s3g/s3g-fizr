// Load the actual distributable binaries and embed their editors in a private host window.
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/common/memorystream.h"
#include <clap/clap.h>
#include "touch_input.h"
#include "../../native/fizr_engine.h"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef __APPLE__
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include "direct_touch.h"
#include <dlfcn.h>
#else
#include <windows.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace fs = std::filesystem;
static void check(bool ok, const char *reason) {
    if (!ok)
        throw std::runtime_error(reason);
}
struct Library {
#ifdef __APPLE__
    CFBundleRef bundle;
    void *library;
    explicit Library(const fs::path &binary) {
        auto path = binary.parent_path().parent_path().parent_path();
        auto url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        bundle = CFBundleCreate(nullptr, (__bridge CFURLRef)url);
        library = dlopen(binary.c_str(), RTLD_LOCAL | RTLD_NOW);
        check(bundle && library, "Bundle load failed");
    }
    void *symbol(const char *name) { return dlsym(library, name); }
#else
    HMODULE library;
    explicit Library(const fs::path &binary) : library(LoadLibraryW(binary.c_str())) {
        check(library, "DLL load failed");
    }
    void *symbol(const char *name) { return reinterpret_cast<void *>(GetProcAddress(library, name)); }
#endif
};
#ifdef __APPLE__
static void checkPanHint(NSView *parent, bool expected);
static void toggleHelperText(NSView *parent);
static void tap(NSView *parent, double x, double y);
static void vstCopyReturn(NSView *parent, bool reopen);
#endif
static void vst(const fs::path &binary, const std::vector<char> &bytes, void *parent) {
    Library module(binary);
#ifdef __APPLE__
    check(reinterpret_cast<bool (*)(CFBundleRef)>(module.symbol("bundleEntry"))(module.bundle), "VST3 init");
    const char *platform = kPlatformTypeNSView;
#else
    check(reinterpret_cast<bool (*)()>(module.symbol("InitDll"))(), "VST3 init");
    const char *platform = kPlatformTypeHWND;
#endif
    auto *factory = reinterpret_cast<IPluginFactory *(*)()>(module.symbol("GetPluginFactory"))();
    PClassInfo info{};
    check(factory && factory->getClassInfo(0, &info) == kResultOk, "Missing VST3 class");
    IComponent *component = nullptr;
    check(factory->createInstance(info.cid, IComponent::iid, (void **)&component) == kResultOk,
          "VST3 instance");
    check(component->initialize(nullptr) == kResultOk, "Component init failed");
    MemoryStream in(const_cast<char *>(bytes.data()), bytes.size());
    check(component->setState(&in) == kResultOk, "Thor import via VST3");
    IAudioProcessor *audio = nullptr;
    check(component->queryInterface(IAudioProcessor::iid, (void **)&audio) == kResultOk, "No processor");
    check(component->getBusCount(kAudio, kOutput) == 11, "VST3 missing node buses");
    for (int i = 0; i < 11; ++i) {
        BusInfo port{};
        SpeakerArrangement speakers{};
        check(component->getBusInfo(kAudio, kOutput, i, port) == kResultOk &&
              port.channelCount == (i && i<=8 ? 1 : 2) && port.busType == (i ? kAux : kMain) &&
              bool(port.flags & BusInfo::kDefaultActive) == !i &&
              (!i || i>8 || port.name[5] == '0' + i), "VST3 node type, default or label");
        check(audio->getBusArrangement(kOutput, i, speakers) == kResultOk &&
              speakers == (i && i<=8 ? SpeakerArr::kMono : SpeakerArr::kStereo), "VST3 speaker layout");
        check(component->activateBus(kAudio, kOutput, i, i == 0 || i == 1 || i == 8) == kResultOk,
              "VST3 bus activation");
    }
    SpeakerArrangement layout[11]{SpeakerArr::kStereo};
    layout[9] = layout[10] = SpeakerArr::kStereo;
    for (unsigned i = 1; i <= 8; ++i) layout[i] = SpeakerArr::kMono;
    check(audio->setBusArrangements(nullptr, 0, layout, 1) == kResultOk &&
          audio->setBusArrangements(nullptr, 0, layout, 11) == kResultOk, "VST3 stereo session upgrade");
    layout[1] = SpeakerArr::kStereo;
    check(audio->setBusArrangements(nullptr, 0, layout, 2) != kResultOk, "Node accepted stereo layout");
    ProcessSetup setup{kRealtime, kSample32, 128, 48000};
    check(audio->setupProcessing(setup) == kResultOk && component->setActive(true) == kResultOk,
          "VST3 activation");
    audio->setProcessing(true);
    float left[128]{}, right[128]{};
    float *buffers[]{left, right};
    AudioBusBuffers out{};
    out.numChannels = 2;
    out.channelBuffers32 = buffers;
    ProcessContext context{};
    context.state = ProcessContext::kPlaying;
    context.sampleRate = 48000;
    ProcessData data{};
    data.numSamples = 128;
    data.numOutputs = 1;
    data.outputs = &out;
    data.processContext = &context;
    double energy = 0;
    for (int i = 0; i < 256; ++i) {
        check(audio->process(data) == kResultOk, "VST3 process");
        for (float v : left) {
            check(std::isfinite(v), "Invalid audio");
            energy += v * v;
        }
        context.projectTimeSamples += 128;
    }
    check(energy > 0, "Imported VST3 played silence");
    AudioBusBuffers outputs[9]{};
    outputs[0] = out;
    float node1[128]{}, node8[128]{};
    float *mono[]{node1, node8};
    outputs[1].numChannels = outputs[8].numChannels = 1;
    outputs[1].channelBuffers32 = mono;
    outputs[8].channelBuffers32 = mono + 1;
    data.outputs = outputs;
    data.numOutputs = 9;
    node1[0] = node8[127] = 1;
    check(audio->process(data) == kResultOk && node1[0] == 0 && node8[127] == 0,
          "Main Only left stale VST3 output");
    IEditController *controller = nullptr;
    check(component->queryInterface(IEditController::iid, (void **)&controller) == kResultOk,
          "No controller");
    for (int i = 0; i < 2; ++i) {
        auto *view = controller->createView(ViewType::kEditor);
        check(view && view->attached(parent, platform) == kResultOk, "Could not attach VST3 editor");
        ViewRect size{0, 0, i == 0 ? 1121 : 1317, i == 0 ? 383 : 450};
        check(view->onSize(&size) == kResultOk, "VST3 resize");
#ifdef __APPLE__
        NSView *panel = (__bridge NSView *)parent;
        if (i == 1) vstCopyReturn(panel, true);
        checkPanHint(panel, i == 0);
        if (i == 0) {
            toggleHelperText(panel);
            checkPanHint(panel, false);
            vstCopyReturn(panel, false);
        } else {
            tap(panel, 1519, 24); // FX
            tap(panel, 1487, 185); // OUTPUT
            tap(panel, 1460, 389); // MAIN + NODES
        }
#endif
        check(view->removed() == kResultOk, "VST3 detach");
        view->release();
    }
    MemoryStream saved;
    check(component->getState(&saved) == kResultOk && saved.getSize() > int64(bytes.size()),
          "Save VST3 session");
    saved.seek(0, IBStream::kIBSeekSet, nullptr);
    check(component->setState(&saved) == kResultOk, "Restore VST3 session");
#ifdef __APPLE__
    // The editor is closed. Only buses 1 and 8 are active alongside Main.
    double nodeEnergy = 0;
    for (int i = 0; i < 64; ++i) {
        check(audio->process(data) == kResultOk, "VST3 sparse outputs");
        for (float sample : node1) nodeEnergy += sample * sample;
    }
    check(nodeEnergy > 0, "VST3 editor selection or saved node outputs failed");
#endif
    controller->release();
    audio->setProcessing(false);
    component->setActive(false);
    audio->release();
    component->terminate();
    component->release();
    factory->release();
#ifdef __APPLE__
    reinterpret_cast<bool (*)()>(module.symbol("bundleExit"))();
#else
    reinterpret_cast<bool (*)()>(module.symbol("ExitDll"))();
#endif
}
#ifdef __APPLE__
static void mouse(NSView *parent, double x, double y, NSEventType type, NSEventModifierFlags modifiers = 0) {
    // Coordinates in the Thor canvas. Both tested sizes keep its aspect ratio.
    NSView *content = parent.subviews.lastObject;
    check(content != nil, "No native editor child");
    auto bounds = content.bounds;
    NSPoint local = NSMakePoint(x * bounds.size.width / 1580.,
                                (content.isFlipped ? y : 540. - y) * bounds.size.height / 540.);
    NSPoint location = [content convertPoint:local toView:nil];
    NSEvent *event = [NSEvent mouseEventWithType:type
                                        location:location
                                   modifierFlags:modifiers
                                       timestamp:0
                                    windowNumber:parent.window.windowNumber
                                         context:nil
                                     eventNumber:1
                                      clickCount:1
                                        pressure:1];
    if (type == NSEventTypeLeftMouseDown)
        [content mouseDown:event];
    else if (type == NSEventTypeLeftMouseDragged)
        [content mouseDragged:event];
    else
        [content mouseUp:event];
}
static void tap(NSView *parent, double x, double y) {
    mouse(parent, x, y, NSEventTypeLeftMouseDown);
    mouse(parent, x, y, NSEventTypeLeftMouseUp);
}
static void toggleHelperText(NSView *parent) {
    tap(parent, 1354, 24);  // SETUP
    tap(parent, 1410, 192); // SETTINGS
    tap(parent, 1110, 253); // HELPER TEXT
    tap(parent, 1410, 192); // BACK
}
// VSTGUI paints into a sublayer. A background test host can otherwise
// sample the previous page even after the NSView has displayed.
static void flushEditor(NSView *view) {
    [view.window displayIfNeeded];
    [view displayIfNeeded];
    [view.layer displayIfNeeded];
    for (CALayer *layer in view.layer.sublayers) [layer displayIfNeeded];
    [CATransaction flush];
}
static void checkPanHint(NSView *parent, bool expected) {
    directTouch(parent, 77, NSTouchPhaseBegan, 1436, 24, 540); // MIX, including scaled VST3.
    directTouch(parent, 77, NSTouchPhaseEnded, 1436, 24, 540);
    tap(parent, 697, 44);  // PAN
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.07]];
    NSView *view = parent.subviews.lastObject;
    flushEditor(view);
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    auto hasText = [&](int top, int bottom) {
        for (NSInteger y = top * rep.pixelsHigh / 540; y < bottom * rep.pixelsHigh / 540; ++y)
            for (NSInteger x = 580 * rep.pixelsWide / 1580; x < 915 * rep.pixelsWide / 1580; ++x) {
                NSColor *c = [[rep colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
                if (c.greenComponent > .48)
                    return true;
            }
        return false;
    };
    check(hasText(21, 57), "Pan rotation readout missing");
    check(hasText(492, 523) == expected,
          expected ? "Pan hint missing with Helper Text on" : "Pan hint still visible with Helper Text off");
}
// Sample inside the filled Stop Rec control, clear of its lettering.
static bool stopRecVisible(NSView *parent) {
    NSView *view = parent.subviews.lastObject;
    flushEditor(view);
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    NSInteger x = 1470 * rep.pixelsWide / 1580;
    NSInteger y = 117 * rep.pixelsHigh / 540;
    NSColor *color = [[rep colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    return color.redComponent > 0.9 && color.greenComponent > 0.53 && color.greenComponent < 0.77 &&
           color.blueComponent > 0.48 && color.blueComponent < 0.72;
}
static bool routeValueIsMint(NSView *parent) {
    NSView *view = parent.subviews.lastObject;
    flushEditor(view);
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    // Read the value line of the route Gain card, excluding the meter rail.
    for (NSInteger y = 235 * rep.pixelsHigh / 540; y < 254 * rep.pixelsHigh / 540; ++y) {
        for (NSInteger x = 985 * rep.pixelsWide / 1580; x < 1120 * rep.pixelsWide / 1580; ++x) {
            NSColor *c = [[rep colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
            if (std::abs(c.redComponent - 142 / 255.) < .045 &&
                std::abs(c.greenComponent - 230 / 255.) < .045 &&
                std::abs(c.blueComponent - 206 / 255.) < .045)
                return true;
        }
    }
    return false;
}
// Measure the brightest pixels across a thin section of each ray, between the ring and speakers.
static double panRay(NSView *parent, double speakerX) {
    NSView *view = parent.subviews.lastObject;
    flushEditor(view);
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    double sum = 0;
    for (int step = 5; step <= 8; ++step) {
        double t = step * .1;
        NSInteger x = std::lround((868 + t * (speakerX - 868)) * rep.pixelsWide / 1580.);
        NSInteger y = std::lround((258 + t * (455 - 258)) * rep.pixelsHigh / 540.);
        double peak = 0;
        for (int k = -2; k <= 2; ++k) {
            NSColor *c = [[rep colorAtX:x + k y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
            peak = std::max(peak, double(c.greenComponent));
        }
        sum += peak;
    }
    return sum * .25;
}
static bool relayLatched(NSView *parent, int row) {
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.07]];
    NSView *view = parent.subviews.lastObject;
    flushEditor(view);
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    NSInteger y = (97 + 52 * row) * rep.pixelsHigh / 540;
    NSInteger x = 340 * rep.pixelsWide / 1580;
    // The long latched trace is warm. Ignore short arrival pulses at other positions.
    for (NSInteger dy = -2; dy <= 2; ++dy) {
        NSColor *c = [[rep colorAtX:x y:y + dy] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        if (c.redComponent > c.greenComponent + .12 && c.redComponent > .42)
            return true;
    }
    return false;
}
static bool scopeBackgroundIsDark(NSView *parent) {
    NSView *view = parent.subviews.lastObject;
    flushEditor(view);
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    NSColor *c = [[rep colorAtX:670 * rep.pixelsWide / 1580 y:145 * rep.pixelsHigh / 540]
        colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    return c.greenComponent < .20;
}
static void capture(NSView *parent, const char *name) {
    const char *dir = std::getenv("FIZR_EDITOR_CAPTURES");
    if (!dir)
        return;
    NSView *view = parent.subviews.lastObject;
    [parent.window displayIfNeeded];
    [view displayIfNeeded];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.09]];
    flushEditor(view);
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    auto path = fs::path(dir) / (std::string(name) + ".png");
    auto image = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    check([image writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES], "GUI capture");
}
// Hash actual bright pixels in a logical rectangle. Unlike checking parameters alone this
// catches invisible acknowledgements, missing pressed states and text outside the panel.
static uint64_t inkSignature(NSView *parent, int x0, int y0, int x1, int y1) {
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.04]];
    NSView *view = parent.subviews.lastObject;
    flushEditor(view);
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    uint64_t ink = 0;
    for (NSInteger y = y0 * rep.pixelsHigh / 540; y < y1 * rep.pixelsHigh / 540; ++y)
        for (NSInteger x = x0 * rep.pixelsWide / 1580; x < x1 * rep.pixelsWide / 1580; ++x) {
            NSColor *color = [[rep colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
            if (color.greenComponent > .49)
                ink = (ink ^ uint64_t(x + y * rep.pixelsWide)) * 1099511628211ULL;
        }
    return ink;
}
static void checkCopyPage(NSView *parent) {
    auto status = [&] { return inkSignature(parent, 25, 464, 650, 517); };
    uint64_t prompt = status();
    check(prompt != 0, "Copy To destination prompt missing");
    tap(parent, 82, 165); // Source is disabled.
    check(status() == prompt, "Paste to source changed status");
    auto outline = [&] { return inkSignature(parent, 140, 138, 245, 144); };
    uint64_t rest = outline();
    mouse(parent, 194, 165, NSEventTypeLeftMouseDown);
    check(outline() != rest && status() == prompt, "Paste button did not show its held state");
    mouse(parent, 194, 223, NSEventTypeLeftMouseDragged);
    mouse(parent, 194, 223, NSEventTypeLeftMouseUp);
    check(outline() == rest && status() == prompt, "Drag-off committed a paste");
    tap(parent, 194, 165);
    uint64_t exact = status();
    check(exact && exact != prompt, "Paste succeeded without visible confirmation");
    capture(parent, "copy-exact");
    tap(parent, 194, 165);
    uint64_t matches = status();
    check(matches && matches != exact, "Second identical paste missing Already matches feedback");
    capture(parent, "copy-match");
    tap(parent, 900, 439); // Variation Range near maximum; exercise the non-DSP control.
    tap(parent, 306, 315); // N3 has a different engine, so variation definitely changes it.
    uint64_t varied = status();
    check(varied && varied != matches && varied != exact, "Variation confirmation missing");
    capture(parent, "copy-variation");
}
// Close VST3 inside Copy To and reopen it. The browser remains usable, and the
// next copy snapshots the assigned engine even when another sound is highlighted.
static void vstCopyReturn(NSView *parent, bool reopen) {
    if (!reopen) {
        tap(parent, 1102, 24);
        tap(parent, 1017, 180);
        tap(parent, 1406, 282);
        tap(parent, 760, 96);
        tap(parent, 200, 201);
    }
    tap(parent, 740, 500); // Browser footer → Copy To
    auto prompt = inkSignature(parent, 25, 464, 550, 517);
    check(prompt != 0, "VST3 copy prompt lost on open/reopen");
    tap(parent, 307, 165);
    auto result = inkSignature(parent, 25, 464, 550, 517);
    check(result && result != prompt, "VST3 paste acknowledgement missing");
    capture(parent, reopen ? "vst3-copy-default" : "vst3-copy-scaled");
    if (reopen)
        tap(parent, 860, 32);
}
static void playPanel(const clap_plugin_t *p, NSView *parent, int blocks = 32) {
    clap_event_transport_t transport{};
    transport.flags = CLAP_TRANSPORT_IS_PLAYING;
    float l[256]{}, r[256]{};
    float *channels[]{l, r};
    clap_audio_buffer_t output{};
    output.channel_count = 2;
    output.data32 = channels;
    clap_process_t process{};
    process.frames_count = 256;
    process.audio_outputs_count = 1;
    process.audio_outputs = &output;
    process.transport = &transport;
    for (int i = 0; i < blocks; ++i) {
        check(p->process(p, &process) == CLAP_PROCESS_CONTINUE, "Audio stopped while using editor");
        if (i % 8 == 7)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.02]];
    }
    [parent.window displayIfNeeded];
}
static void checkPanel(const clap_plugin_t *p, NSView *parent) {
    auto *params = static_cast<const clap_plugin_params_t *>(p->get_extension(p, CLAP_EXT_PARAMS));
    auto value = [&](clap_id id) {
        double v = 0;
        check(params->get_value(p, id, &v), "Parameter read");
        return v;
    };
    playPanel(p, parent);
    // Two crossing cables, only the lifted one commits. A cancelled cable
    // must not toggle its destination, even if it was already over the jack.
    auto touch = [parent](int id, NSTouchPhase phase, double x, double y) {
        directTouch(parent, id, phase, x, y, 540);
    };
    double priorA = value(62), priorB = value(55);
    // A DAW can take focus mid-drag and deliver the release much later.
    mouse(parent, 62, 429, NSEventTypeLeftMouseDown);
    mouse(parent, 490, 491, NSEventTypeLeftMouseDragged);
    [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidResignKeyNotification
                                                     object:parent.window];
    mouse(parent, 490, 491, NSEventTypeLeftMouseUp);
    check(value(62) == priorA, "Stale mouse release patched a wire after focus loss");
    touch(52, NSTouchPhaseBegan, 62, 429);
    touch(19, NSTouchPhaseBegan, 62, 491);
    touch(19, NSTouchPhaseMoved, 490, 429);
    touch(52, NSTouchPhaseEnded, 490, 491);
    touch(19, NSTouchPhaseCancelled, 490, 429);
    check(value(62) != priorA && value(55) == priorB, "Independent wire release and cancellation");
    tap(parent, 62, 57);
    tap(parent, 490, 57);
    capture(parent, "wires");
    tap(parent, 882, 32); // ROUTE, then drag gain and modulation together.
    double baseGain = value(0), baseMod = value(64);
    mouse(parent, 747, 278, NSEventTypeLeftMouseDown);
    mouse(parent, 812, 213, NSEventTypeLeftMouseDragged);
    mouse(parent, 812, 213, NSEventTypeLeftMouseUp);
    check(std::abs(value(0) - std::min(100., baseGain + 50)) <= 2 &&
              std::abs(value(64) - std::min(100., baseMod + 50)) <= 2,
          "Route XY did not reach both parameters");
    tap(parent, 1051, 72); // GRID
    playPanel(p, parent);
    capture(parent, "grid");
    tap(parent, 1436, 24); // MIX
    touch(71, NSTouchPhaseBegan, 74, 410);
    touch(23, NSTouchPhaseBegan, 176, 239);
    touch(71, NSTouchPhaseMoved, 74, 239);
    touch(23, NSTouchPhaseMoved, 176, 410);
    check(std::abs(value(129) - 74) < 2 && value(129 + fizr::NodeStride) < 10,
          "Simultaneous mixer gestures");
    touch(71, NSTouchPhaseEnded, 74, 239);
    touch(23, NSTouchPhaseMoved, 176, 200);
    check(std::abs(value(129) - 74) < 2 && value(129 + fizr::NodeStride) > 80,
          "Lifting one fader interrupted the other");
    touch(23, NSTouchPhaseCancelled, 176, 200);
    mouse(parent, 74, 410, NSEventTypeLeftMouseDown);
    mouse(parent, 74, 239, NSEventTypeLeftMouseDragged);
    mouse(parent, 74, 239, NSEventTypeLeftMouseUp);
    check(std::abs(value(129) - 74) < 2, "N1 mixer fader did not reach the instrument");
    playPanel(p, parent);
    capture(parent, "mixer");
    auto priorMute = value(fizr::Mute), priorLevel = value(129);
    tap(parent, 53, 457);
    check(value(fizr::Mute) != priorMute && value(129) == priorLevel, "Mute hit moved level");
    tap(parent, 53, 457);
    auto link = [&](double x) {
        mouse(parent, x, 285, NSEventTypeLeftMouseDown, NSEventModifierFlagShift);
        mouse(parent, x, 285, NSEventTypeLeftMouseUp, NSEventModifierFlagShift);
    };
    tap(parent, 176, 330);
    link(74);
    link(176);
    double one = value(129), two = value(129 + fizr::NodeStride);
    mouse(parent, 74, 285, NSEventTypeLeftMouseDown);
    mouse(parent, 74, 310, NSEventTypeLeftMouseDragged);
    mouse(parent, 74, 310, NSEventTypeLeftMouseUp);
    check(one - value(129) > 0 && one - value(129) == two - value(129 + fizr::NodeStride),
          "Linked mixer faders lost their offset");
    link(74);
    link(176);
    tap(parent, 697, 44);   // Upper mixer → Pan
    tap(parent, 1474, 239); // Reset ring
    tap(parent, 1054, 239); // Linear
    tap(parent, 868, 258);  // Arm N3 at the rightmost position
    playPanel(p, parent, 8);
    double linearL = panRay(parent, 608), linearR = panRay(parent, 886);
    check(linearL > linearR + .03 && linearR > .21, "Linear pan speaker rays do not show N3's balance");
    tap(parent, 1267, 239); // Ring, N3 hard right
    playPanel(p, parent, 8);
    check(panRay(parent, 886) > panRay(parent, 608) + .22, "Ring pan did not brighten the right ray");
    tap(parent, 1199, 72); // Wires should keep the ring on the right.
    check(panRay(parent, 886) > .45, "Wires selection dismissed the pan ring");
    capture(parent, "pan-wires");
    tap(parent, 1051, 72); // back to Grid beside Pan
    tap(parent, 1054, 239);
    tap(parent, 793, 146); // Clicking empty rim must not change Linear to Ring
    check(value(fizr::PanMode) == 0, "Clicking rim changed stereo mode");
    mouse(parent, 793, 146, NSEventTypeLeftMouseDown);
    mouse(parent, 859, 212, NSEventTypeLeftMouseDragged);
    mouse(parent, 859, 212, NSEventTypeLeftMouseUp);
    check(value(fizr::PanMode) == 1 && std::abs(value(fizr::PanRotation) - 45) <= 2,
          "Dragging rim did not rotate into Ring mode");
    tap(parent, 1474, 239);
    mouse(parent, 747, 137, NSEventTypeLeftMouseDown);
    mouse(parent, 747, 258, NSEventTypeLeftMouseUp);
    check(value(fizr::PanSlot) == 0, "Dropping in empty space swapped nodes");
    mouse(parent, 747, 137, NSEventTypeLeftMouseDown);
    mouse(parent, 747, 379, NSEventTypeLeftMouseUp);
    check(value(fizr::PanSlot) == 4 && value(fizr::PanSlot + 4) == 0, "Dropping on N5 did not swap N1");
    tap(parent, 747, 379);
    tap(parent, 747, 137);
    check(value(fizr::PanSlot) == 0 && value(fizr::PanSlot + 4) == 4, "Two-tap swap lost source selection");
    tap(parent, 1054, 239);
    tap(parent, 1054, 183); // Lower Mix → mixer
    tap(parent, 541, 44); // SENDS
    capture(parent, "sends");
    // The upper sends surface has two absolute vertical faders on each of nine strips.
    tap(parent, 52, 184);
    check(value(fizr::DelaySend) > 92, "N1 delay send did not follow its vertical fader");
    tap(parent, 903, 456);
    check(value(fizr::VerbReturn) < 7, "Reverb return fader did not reach its parameter");
    tap(parent, 1493, 69); // RELAY
    capture(parent, "relay");
    tap(parent, 1509, 506); // CONTROL CLIP, preserving the upper surface
    capture(parent, "relay-clips");
    tap(parent, 1493, 506);
    tap(parent, 1342, 72); // METERS
    playPanel(p, parent);
    capture(parent, "level");
    tap(parent, 687, 40);
    playPanel(p, parent);
    capture(parent, "spectrum");
    tap(parent, 1005, 295);
    check(value(fizr::DelaySend) < 15, "Upper Spectrum displaced lower Sends controls");
    tap(parent, 859, 40);
    playPanel(p, parent);
    check(scopeBackgroundIsDark(parent), "Empty scope pixels covered the stereo grid");
    capture(parent, "mix-analysis");
    tap(parent, 1102, 24);
    tap(parent, 1406, 282); // NODES → BROWSE SOUNDS
    tap(parent, 761, 95);
    tap(parent, 260, 202); // NATURAL RADIO → DAWN
    tap(parent, 761, 95); // Re-tapping the same family must retain the browsed sound.
    check(value(128) != 7, "Browsing changed the engine before LOAD");
    capture(parent, "sound-browser");
    tap(parent, 250, 500);
    check(value(128) == 7, "Load engine did not address the selected node");
    tap(parent, 1102, 282);
    playPanel(p, parent);
    capture(parent, "sound-editor");
    tap(parent, 1464, 136); // NODES / INSERT
    const bool occupied = value(fizr::InsertOffset) != 0;
    tap(parent, 327, 109); // N1 slot A (empty slots go straight to the chooser)
    if (occupied)
        tap(parent, 1387, 239); // CHANGE
    tap(parent, 1077, 385);     // Grains
    check(value(fizr::InsertOffset) == 10, "Slot A processor selection");
    tap(parent, 216, 109); // N1 engine out
    tap(parent, 430, 160); // N2 slot B input
    check(value(fizr::BayWires + 5 * 3) == 1, "Patch cable source/destination");
    capture(parent, "insert-bay");
    tap(parent, 1464, 242); // Unpatch
    check(value(fizr::BayWires + 5 * 3) == 0, "Unpatch failed");
    tap(parent, 327, 109); // N1 A is Grains.
    tap(parent, 481, 30);  // Copy Slot.
    tap(parent, 540, 160); // Paste to N2 B and select it.
    tap(parent, 754, 212); // Paste the same source to N3 C.
    check(value(fizr::BayOffset + 2 * fizr::NodeInsert::Stride) == 10 &&
          value(fizr::BayOffset + 5 * fizr::NodeInsert::Stride) == 10, "Repeated insert paste lost its source");
    capture(parent, "insert-copy");
    tap(parent, 876, 30); // Done.
    tap(parent, 327, 109);
    tap(parent, 741, 30); // Swap N1 A with N2 A once.
    double oldN2 = value(fizr::InsertOffset + fizr::NodeInsert::Stride);
    tap(parent, 327, 160);
    tap(parent, 754, 212); // A normal selection, not another swap.
    check(value(fizr::InsertOffset) == oldN2 && value(fizr::InsertOffset + fizr::NodeInsert::Stride) == 10,
          "Swap stayed armed after exchanging the modules");
    tap(parent, 1015, 23);  // Patch
    tap(parent, 1360, 136); // Structure
    tap(parent, 1207, 186); // Pairs
    tap(parent, 1276, 294); // Apply
    check(value(8) == 64, "Pairs topology did not route N1 into N2");
    capture(parent, "structure");
    tap(parent, 1493, 136); // Return
    tap(parent, 1519, 306); // Weave
    check(value(fizr::BusInsert) == 6, "Weave internal return not selected");
    capture(parent, "internal-return");
    tap(parent, 1219, 136); // Routes
    tap(parent, 1509, 506); // Control Clip
    tap(parent, 1519, 136); // Clip 4
    tap(parent, 1069, 266); // Record
    tap(parent, 882, 32);   // Edit live route
    playPanel(p, parent, 48); // Leave a quarter second of the original value at the loop start.
    mouse(parent, 747, 278, NSEventTypeLeftMouseDown);
    mouse(parent, 812, 213, NSEventTypeLeftMouseDragged);
    mouse(parent, 812, 213, NSEventTypeLeftMouseUp); // Record gain + mod together
    playPanel(p, parent, 4);
    check(stopRecVisible(parent), "Pink Stop Rec disappeared outside the clip page");
    check(!routeValueIsMint(parent), "Base value used the automation text color");
    playPanel(p, parent, 708); // Cross the four-second boundary with Record still armed.
    // Allow the UI idle timer to draw the final audio block before sampling pixels.
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.08]];
    check(stopRecVisible(parent) && routeValueIsMint(parent), "Armed loop did not show mint playback text");
    capture(parent, "recording-away");
    tap(parent, 1509, 506); // Control Clip while recording
    capture(parent, "control-clip");
    tap(parent, 1068, 323); // Edit Controls; recording should continue.
    check(stopRecVisible(parent), "Opening the active clip and returning stopped recording");
    tap(parent, 1507, 136); // Stop in place on the route editor.
    check(!stopRecVisible(parent), "Stop Rec did not disarm on the route editor");
    tap(parent, 1509, 506); // Control Clip to inspect the finished take.
    capture(parent, "recorded-clip");
    tap(parent, 1509, 506);
    tap(parent, 1271, 23); // Scenes / Live
    capture(parent, "scenes");
    tap(parent, 1054, 361); // Save As; commit the prefilled name using the native text field.
    tap(parent, 754, 272);
    tap(parent, 1207, 361); // Library
    capture(parent, "library");
    tap(parent, 227, 95);
    capture(parent, "scene-manage");
    tap(parent, 227, 248); // Delete confirmation.
    capture(parent, "scene-delete");
    tap(parent, 852, 32); // Cancel goes back to that scene.
    tap(parent, 852, 32); // Back to library.
    tap(parent, 820, 499); // Factory
    capture(parent, "factory");
    tap(parent, 203, 104);  // Add first to the user library
    tap(parent, 859, 32);   // Back
    tap(parent, 1197, 184); // Sequence
    tap(parent, 120, 94);
    tap(parent, 233, 105); // Add first scene
    tap(parent, 120, 94);
    tap(parent, 713, 135); // Add second saved scene
    capture(parent, "sequence");
    tap(parent, 130, 149);
    playPanel(p, parent);
    tap(parent, 585, 149); // Stop sequence before editing and copying the live sound.
    tap(parent, 859, 32);
    tap(parent, 1102, 24);
    tap(parent, 1019, 181);
    tap(parent, 1102, 282); // Nodes / N1 / Edit
    double drive = value(130);
    tap(parent, 330, 106); // Relative card body must not set the pointer position as a value.
    check(value(130) == drive, "Selecting a sound field changed its value");
    tap(parent, 467, 161); // Change N1 Drive on the rail before copying.
    tap(parent, 824, 500);
    capture(parent, "sound-copy");
    double node2level = value(129 + fizr::NodeStride);
    checkCopyPage(parent);
    check(value(128 + fizr::NodeStride) == value(128), "Copy Sound did not reach N2");
    check(value(129 + fizr::NodeStride) == node2level, "Pasting changed destination level");
    tap(parent, 863, 32);
    tap(parent, 1015, 23);
    tap(parent, 1051, 72);
    tap(parent, 1493, 136);
    tap(parent, 1433, 306); // RPHAS
    playPanel(p, parent);
    capture(parent, "reactive-return");
    tap(parent, 1436, 24); // Select Mix → Sends, go to Setup, then use Edit Controls.
    tap(parent, 541, 44);
    tap(parent, 1354, 24);
    tap(parent, 1509, 506);
    tap(parent, 1068, 323);
    double previous = value(fizr::DelaySend);
    tap(parent, 52, previous > 50 ? 452 : 184);
    check(std::abs(value(fizr::DelaySend) - previous) > 30, "Edit Controls failed to restore Sends");
    tap(parent, 1519, 24); // FX → Reverb → Output
    tap(parent, 1341, 184);
    tap(parent, 1489, 184);
    tap(parent, 1509, 506);
    tap(parent, 1068, 323);
    previous = value(fizr::VerbType);
    tap(parent, previous == 0 ? 1380 : 1080, 236);
    check(value(fizr::VerbType) != previous, "Edit Controls failed to restore the Reverb subpage");
    tap(parent, 1015, 24); // Patch → Routes. Whole-patch Undo should recover subsequent sound edits.
    tap(parent, 1079, 136);
    double oldRegen = value(fizr::Regen);
    double oldMute = value(fizr::Mute);
    tap(parent, 1057, 309);
    tap(parent, 1218, 188); // High / Quick
    tap(parent, 1436, 24);
    tap(parent, 53, 457);
    tap(parent, 1015, 24);
    tap(parent, 1518, 332); // Change Regen after rolling.
    tap(parent, 1255, 309);
    check(value(fizr::Regen) == oldRegen && value(fizr::Mute) != oldMute,
          "Whole-patch Undo lost the live monitor change or failed to restore the sound");
    // Walk the real browser and editor for every engine, including the extra
    // independent parameter rows, then every insert and its secondary page.
    tap(parent, 1102, 24);
    tap(parent, 1017, 181);
    const int engineRows[][6] = {{0, 1, 2, 3, 9, 11}, {4, 6, 10}, {5, 7, 8}};
    for (int family = 0; family < 3; ++family) {
        for (int row = 0; row < (family == 0 ? 6 : 3); ++row) {
            const int engine = engineRows[family][row];
            tap(parent, 1406, 282);
            tap(parent, 170 + 300 * family, 95);
            tap(parent, 250, 150 + row * 52);
            tap(parent, 240, 500);
            check(value(fizr::NodeOffset) == engine, "Sound browser loaded wrong engine");
            tap(parent, 1100, 282);
            if (engine >= 1 && engine <= 3) {
                tap(parent, 358, 198); // Independent
                check(value(fizr::detail(0, engine == 1 ? fizr::FissureFree : fizr::ShiftFree)) == 1,
                      "Independent sound controls unavailable");
            }
            capture(parent, ("engine-" + std::to_string(engine)).c_str());
        }
    }
    tap(parent, 1464, 136);
    tap(parent, 327, 109);
    const int insertOrder[] = {1, 2, 4, 3, 9, 8, 5, 6, 7, 10, 11, 0};
    for (int i = 0; i < 12; ++i) {
        if (value(fizr::InsertOffset) != 0 || i > 0)
            tap(parent, 1387, 239); // Change, unless the empty slot already opened its chooser
        tap(parent, 1077 + (i % 3) * 193, 236 + (i / 3) * 52);
        check(value(fizr::InsertOffset) == insertOrder[i], "Insert chooser selected wrong processor");
        if (insertOrder[i] >= 10)
            tap(parent, 1421, 289); // Source / Pattern
        capture(parent, ("insert-" + std::to_string(insertOrder[i])).c_str());
    }
    tap(parent, 1517, 240); // OFF has no Bypass
    check(value(fizr::InsertOffset + 1) == 0, "Empty slot accepted Bypass");
    tap(parent, 1186, 24);
    capture(parent, "motion-field");
    tap(parent, 1432, 136);
    capture(parent, "motion-react");
    tap(parent, 1517, 24);
    for (int fx = 0; fx < 4; ++fx) {
        tap(parent, 1052 + fx * 145, 185);
        capture(parent, ("fx-" + std::to_string(fx)).c_str());
    }
    tap(parent, 1460, 389);
    capture(parent, "node-outputs");
    tap(parent, 1250, 389);
    tap(parent, 1354, 24);
    tap(parent, 1410, 192);
    tap(parent, 1410, 252);
    tap(parent, 118, 130);
    tap(parent, 294, 130);
    tap(parent, 88, 465);
    tap(parent, 88, 317);
    capture(parent, "daw");
    auto pressKey = [&](NSString *key, unsigned short code, const char *shot) {
        NSView *child = parent.subviews.lastObject;
        // Model the editor becoming key inside a host without foregrounding this test window.
        [child.window makeFirstResponder:child];
        [[NSNotificationCenter defaultCenter] postNotificationName:NSWindowDidBecomeKeyNotification
                                                            object:child.window];
        NSEvent *event = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
            modifierFlags:0 timestamp:0 windowNumber:parent.window.windowNumber context:nil
            characters:key charactersIgnoringModifiers:key isARepeat:NO keyCode:code];
        [child keyDown:event];
        capture(parent, shot);
    };
    pressKey(@"k",40,"keyboard");
    pressKey(@"s",1,"key-sends");
    pressKey(@"d",2,"key-daw");
    tap(parent, 855, 41);
    tap(parent, 1015, 24);
    tap(parent, 1079, 136);
    tap(parent, 1509, 506);
    tap(parent, 1057, 260); // Arm a clip while detaching to catch spurious recorded hold-offs.
    check(stopRecVisible(parent), "Expected clip to be armed during editor detach");
    tap(parent, 1493, 69); // Relay. Latch N2, then hold N3 as the editor detaches.
    mouse(parent, 540, 149, NSEventTypeLeftMouseDown, NSEventModifierFlagShift);
    mouse(parent, 540, 149, NSEventTypeLeftMouseUp, NSEventModifierFlagShift);
    check(relayLatched(parent, 1), "Shift did not latch Relay N2");
    mouse(parent, 695, 201, NSEventTypeLeftMouseDown);
}
#endif
static void clapHost(const fs::path &binary, void *parent, const std::vector<char> &project) {
    Library module(binary);
    auto *entry = static_cast<const clap_plugin_entry_t *>(module.symbol("clap_entry"));
    auto path = binary.u8string();
    check(entry && entry->init(path.c_str()), "CLAP init");
    auto *factory = static_cast<const clap_plugin_factory_t *>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    const clap_host_t host = {CLAP_VERSION,
                              nullptr,
                              "Editor test",
                              "s3g",
                              "",
                              "1",
                              [](const clap_host_t *, const char *) -> const void * { return nullptr; },
                              [](const clap_host_t *) {},
                              [](const clap_host_t *) {},
                              [](const clap_host_t *) {}};
    auto *p = factory->create_plugin(factory, &host, factory->get_plugin_descriptor(factory, 0)->id);
    check(p && p->init(p), "CLAP instance");
    auto *ports = static_cast<const clap_plugin_audio_ports_t *>(p->get_extension(p, CLAP_EXT_AUDIO_PORTS));
    check(ports && !ports->count(p, true) && ports->count(p, false) == 11, "CLAP output count");
    clap_audio_port_info_t port{};
    constexpr const char *auxNames[] = {"Node 1", "Node 2", "Node 3", "Node 4",
                                        "Node 5", "Node 6", "Node 7", "Node 8",
                                        "Delay Return", "Reverb Return"};
    for (unsigned i = 0; i < 11; ++i) {
        check(ports->get(p, i, false, &port) && port.id == i &&
              port.channel_count == (i && i<=8 ? 1u : 2u) && bool(port.flags & CLAP_AUDIO_PORT_IS_MAIN) == !i &&
              !std::strcmp(port.port_type, i && i<=8 ? CLAP_PORT_MONO : CLAP_PORT_STEREO) &&
              (port.flags & CLAP_AUDIO_PORT_SUPPORTS_64BITS) &&
              (!i || !std::strcmp(port.name, auxNames[i - 1])), "CLAP node port");
    }
    check(!ports->get(p, 11, false, &port) && !ports->get(p, 0, true, &port), "Extra CLAP port");
    auto *ui = static_cast<const clap_plugin_gui_t *>(p->get_extension(p, CLAP_EXT_GUI));
    clap_window_t window{};
    bool floating = true;
    check(ui && ui->get_preferred_api(p, &window.api, &floating) && !floating, "CLAP GUI API");
    window.ptr = parent;
    check(p->activate(p, 48000, 1, 256) && p->start_processing(p), "CLAP activation");
    for (int i = 0; i < 2; ++i) {
        check(ui->create(p, window.api, false) && ui->set_parent(p, &window) && ui->show(p),
              "Could not open CLAP editor");
        uint32_t initialW = 0, initialH = 0;
        check(ui->get_size(p, &initialW, &initialH) && initialW == 1317 && initialH == 450,
              "Default Thor editor dimensions");
        // Capture the full walkthrough at default zoom and reopen at a smaller size.
        uint32_t w = i == 0 ? 1317 : 1121, h = i == 0 ? 450 : 383;
        clap_gui_resize_hints_t hints{};
        check(ui->get_resize_hints(p, &hints) && hints.preserve_aspect_ratio &&
              hints.aspect_ratio_width == 79 && hints.aspect_ratio_height == 27, "Thor display ratios");
        for (uint32_t rows : {315u, 383u, 450u, 540u, 720u, 1080u, 1350u}) {
            uint32_t tw = 5000, th = rows;
            check(ui->adjust_size(p, &tw, &th) && th == rows && tw == std::lround(rows * 79. / 27.),
                  "Both displays should use the same zoom");
            const auto fitted = tw;
            check(ui->adjust_size(p, &tw, &th) && tw == fitted && th == rows, "Resize drift");
            uint32_t actualW = 0, actualH = 0;
            check(ui->set_size(p, tw, th) && ui->get_size(p, &actualW, &actualH) &&
                  actualW == fitted && actualH == rows, "Editor rejected a proportional resize");
        }
        check(ui->adjust_size(p, &w, &h) && ui->set_size(p, w, h), "CLAP resize");
#ifdef __APPLE__
        NSView *panel = (__bridge NSView *)parent;
        if (i == 1) {
            capture(panel, "clip-reopened");
            check(stopRecVisible(panel), "Editor close stopped a recording");
            check(relayLatched(panel, 1) && !relayLatched(panel, 2), "Editor detach changed the Relay latch");
            tap(panel, 1047, 506); // Global Pause clears the latch.
            check(!relayLatched(panel, 1), "Main Pause kept Relay latched");
        }
        checkPanHint(panel, i != 0); // A fresh CLAP instance inherits the preference set in VST3.
        if (i == 0) {
            toggleHelperText(panel);
            checkPanHint(panel, true);
            tap(panel, 1015, 24); // PATCH
            tap(panel, 1199, 72); // WIRES
            checkPanel(p, panel);
        }
#endif
        check(ui->hide(p), "CLAP hide");
        ui->destroy(p);
    }
    p->stop_processing(p);
    // Exercise the actual CLAP state entry point with the same portable file as VST3.
    struct Input {
        const std::vector<char> &bytes;
        size_t pos = 0;
    } input{project};
    clap_istream_t stream{&input, [](const clap_istream_t *reader, void *buffer, uint64_t length) -> int64_t {
                              auto &in = *static_cast<Input *>(reader->ctx);
                              size_t count = std::min<uint64_t>(length, in.bytes.size() - in.pos);
                              std::memcpy(buffer, in.bytes.data() + in.pos, count);
                              in.pos += count;
                              return count;
                          }};
    auto *state = static_cast<const clap_plugin_state_t *>(p->get_extension(p, CLAP_EXT_STATE));
    check(state && state->load(p, &stream) && input.pos == project.size(),
          "Portable project through CLAP state");

    p->deactivate(p);
    p->destroy(p);
    entry->deinit();
}
int main(int argc, char **argv) {
    try {
        checkTouchInput();
        check(argc == 4, "Expected VST3, CLAP and project paths");
#ifdef __APPLE__
        fs::path prefs = fs::temp_directory_path() / NSUUID.UUID.UUIDString.UTF8String;
        check(fs::create_directory(prefs) && setenv("S3G_FIZR_PREFERENCES_DIR", prefs.c_str(), 1) == 0,
              "Could not isolate test preferences");
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        auto *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1317, 450)
                                                   styleMask:NSWindowStyleMaskBorderless
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
        [window center];
        [window orderFrontRegardless];
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.12]];
        void *parent = (__bridge void *)window.contentView;
#else
        HWND parent = CreateWindowExW(0, L"STATIC", L"FIZR test", WS_POPUP, 0, 0, 960, 564, nullptr, nullptr,
                                      GetModuleHandleW(nullptr), nullptr);
        check(parent, "Create test window");
#endif
        std::ifstream file(fs::u8path(argv[3]), std::ios::binary);
        std::vector<char> bytes(std::istreambuf_iterator<char>(file), {});
        check(!bytes.empty(), "Missing project");
        vst(fs::u8path(argv[1]), bytes, parent);
        clapHost(fs::u8path(argv[2]), parent, bytes);
#ifdef __APPLE__
        check(fs::remove(prefs), "Default Helper Text setting left a test preference behind");
#endif
        std::cout << "VST3 project audio and state; both native editors attached, resized and reopened.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
