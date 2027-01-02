#include "instrument.h"
#include "surface.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/platform/iplatformframe.h"
#include "vstgui/lib/vstguiinit.h"
#include <cstring>
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <dlfcn.h>
#else
#include "vstgui/lib/platform/win32/win32factory.h"
#include <windows.h>
#endif

namespace desktop {
using namespace VSTGUI;
namespace {
#ifdef __APPLE__
constexpr auto api = CLAP_WINDOW_API_COCOA;
CFBundleRef bundle = nullptr;
CGFontRef faces[2]{};
void loadFaces() {
    for (int i = 0; i < 2; i++) {
        auto url = CFBundleCopyResourceURL(
                bundle, i ? CFSTR("IBMPlexMono-Medium") : CFSTR("IBMPlexMono-Regular"),
                CFSTR("ttf"), CFSTR("Fonts"));
        if (!url)
            continue;
        auto data = CGDataProviderCreateWithURL(url);
        CFRelease(url);
        if (data) {
            faces[i] = CGFontCreateWithDataProvider(data);
            CGDataProviderRelease(data);
        }
    }
}
#else
constexpr auto api = CLAP_WINDOW_API_WIN32;
#endif
unsigned users = 0; // All editor lifecycle calls are on the main thread.
bool acquire() {
    if (users) {
        ++users;
        return true;
    }
#ifdef __APPLE__
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void *>(&acquire), &info) || !info.dli_fname)
        return false;
    auto path = std::filesystem::path(info.dli_fname).parent_path().parent_path().parent_path().string();
    auto url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8 *>(path.data()),
                                                       path.size(), true);
    if (!url)
        return false;
    bundle = CFBundleCreate(nullptr, url);
    CFRelease(url);
    if (!bundle)
        return false;
    VSTGUI::init(bundle);
    loadFaces();
#else
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&users), &mod))
        return false;
    VSTGUI::init(mod);
    wchar_t file[32768]{};
    if (GetModuleFileNameW(mod, file, 32768)) {
        std::filesystem::path binary(file);
        auto folder = binary.parent_path();
        if (binary.extension() != L".clap")
            folder = folder.parent_path() / L"Resources";
        getPlatformFactory().asWin32Factory()->setResourceBasePath(folder.u8string());
    }
#endif
    ++users;
    return true;
}
void release() {
    if (--users)
        return;
    VSTGUI::exit();
#ifdef __APPLE__
    for (auto &face : faces) {
        if (face)
            CGFontRelease(face);
        face = nullptr;
    }
    CFRelease(bundle);
    bundle = nullptr;
#endif
}
struct Editor {
    Surface *surface;
    CFrame *frame;
    TouchInput touch;
    bool attached = false;
    uint32_t w = W, h = H;
    explicit Editor(Instrument &f) : surface(makeSurface(f)), touch(*surface) {
        frame = new CFrame({0, 0, W, H}, nullptr);
        frame->addView(surface);
    }
    ~Editor() {
        touch.detach();
        if (attached)
            frame->close();
        else
            frame->forget();
        release();
    }
};
Editor *get(const clap_plugin_t *p) {
    return static_cast<Editor *>(static_cast<Instrument *>(p->plugin_data)->editor);
}
bool supported(const clap_plugin_t *, const char *name, bool floating) {
    return name && !floating && std::strcmp(name, api) == 0;
}
} // namespace
#ifdef __APPLE__
CGFontRef fizrFace(bool medium) { return faces[medium ? 1 : 0]; }
#endif
void closeEditor(Instrument &f) {
    f.visible = false;
    f.captureWires = false;
    delete static_cast<Editor *>(f.editor);
    f.editor = nullptr;
}
const clap_plugin_gui_t gui = {
    supported,
    [](const clap_plugin_t *, const char **name, bool *floating) {
        *name = api;
        *floating = false;
        return true;
    },
    [](const clap_plugin_t *p, const char *name, bool floating) {
        if (!supported(p, name, floating) || get(p) || !acquire())
            return false;
        auto &f = *static_cast<Instrument *>(p->plugin_data);
        try {
            f.editor = new Editor(f);
            return true;
        } catch (...) {
            release();
            return false;
        }
    },
    [](const clap_plugin_t *p) { closeEditor(*static_cast<Instrument *>(p->plugin_data)); },
    [](const clap_plugin_t *, double) { return false; },
    [](const clap_plugin_t *p, uint32_t *w, uint32_t *h) {
        if (!get(p))
            return false;
        *w = get(p)->w;
        *h = get(p)->h;
        return true;
    },
    [](const clap_plugin_t *) { return true; },
    [](const clap_plugin_t *, clap_gui_resize_hints_t *r) {
        *r = {true, true, true, thorLayout::aspectWidth, thorLayout::aspectHeight};
        return true;
    },
    [](const clap_plugin_t *, uint32_t *w, uint32_t *h) { return thorLayout::fit(w, h); },
    [](const clap_plugin_t *p, uint32_t w, uint32_t h) {
        auto *e = get(p);
        if (!e || !w || !h)
            return false;
        e->w = w;
        e->h = h;
        e->frame->setSize(w, h);
        double scale = thorLayout::zoom(w, h);
        e->touch.zoom = scale;
        e->frame->setTransform(CGraphicsTransform().scale(scale, scale));
        e->frame->invalid();
        return true;
    },
    [](const clap_plugin_t *p, const clap_window_t *parent) {
        auto *e = get(p);
        if (!e || e->attached || !parent || !supported(p, parent->api, false))
            return false;
#ifdef __APPLE__
        e->attached = e->frame->open(parent->cocoa, PlatformType::kNSView);
#else
        e->attached = e->frame->open(parent->win32, PlatformType::kHWND);
#endif
        if (e->attached)
            e->touch.attach(e->frame->getPlatformFrame()->getPlatformRepresentation());
        return e->attached;
    },
    [](const clap_plugin_t *, const clap_window_t *) { return false; },
    [](const clap_plugin_t *, const char *) {},
    [](const clap_plugin_t *p) {
        auto *e = get(p);
        if (!e)
            return false;
        e->surface->resume();
        e->frame->setVisible(true);
        e->surface->setVisible(true);
        static_cast<Instrument *>(p->plugin_data)->visible = true;
        static_cast<Instrument *>(p->plugin_data)->captureWires = e->surface->showsWires();
        return true;
    },
    [](const clap_plugin_t *p) {
        auto *e = get(p);
        if (!e)
            return false;
        e->touch.cancel();
        e->surface->suspend();
        e->frame->setVisible(false);
        e->surface->setVisible(false);
        static_cast<Instrument *>(p->plugin_data)->visible = false;
        static_cast<Instrument *>(p->plugin_data)->captureWires = false;
        return true;
    }};
} // namespace desktop
