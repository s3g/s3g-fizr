#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0603
#endif
#include "native_touch.h"
#include <windows.h>
#include <commctrl.h>

namespace desktop {
namespace {
LRESULT CALLBACK pointerProc(HWND window, UINT message, WPARAM w, LPARAM l,
                             UINT_PTR, DWORD_PTR data) {
    auto &input = *reinterpret_cast<TouchInput *>(data);
    auto id = GET_POINTERID_WPARAM(w);
    switch (message) {
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP: {
        POINTER_INFO info{};
        if (!GetPointerInfo(id, &info)) {
            input.input(id, Phase::Cancel, 0, 0, 0);
            break;
        }
        if (info.pointerType != PT_TOUCH && info.pointerType != PT_PEN) break;
        auto phase = message == WM_POINTERDOWN ? Phase::Down
                   : message == WM_POINTERUP ? Phase::Up : Phase::Move;
        if (info.pointerFlags & POINTER_FLAG_CANCELED) phase = Phase::Cancel;
        float pressure = -1;
        if (info.pointerType == PT_PEN) {
            POINTER_PEN_INFO pen{};
            if (GetPointerPenInfo(id, &pen) && (pen.penMask & PEN_MASK_PRESSURE))
                pressure = pen.pressure / 1024.f;
        }
        POINT p = info.ptPixelLocation;
        PhysicalToLogicalPointForPerMonitorDPI(window, &p);
        ScreenToClient(window, &p);
        // Extend the 32-bit message time across the system tick rollover.
        auto now = GetTickCount64();
        input.input(id, phase, p.x, p.y, int64_t(now - (DWORD(now) - info.dwTime)), pressure);
        return 0; // DefWindowProc would promote the primary pointer to a second mouse drag.
    }
    case WM_POINTERCAPTURECHANGED:
        input.input(id, Phase::Cancel, 0, 0, 0);
        break;
    case WM_NCDESTROY:
        input.detach();
        break;
    case WM_CANCELMODE:
    case WM_KILLFOCUS:
        input.focusLost();
        break;
    }
    return DefSubclassProc(window, message, w, l);
}
} // namespace
void TouchInput::attach(void *child) {
    if (child && !native && SetWindowSubclass(static_cast<HWND>(child), pointerProc,
            reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
        native = child;
}
void TouchInput::detach() {
    if (native) RemoveWindowSubclass(static_cast<HWND>(native), pointerProc,
                                     reinterpret_cast<UINT_PTR>(this));
    native = nullptr;
    cancel();
}
} // namespace desktop
