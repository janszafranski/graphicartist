#pragma once

// The part of glass that talks to Windows (JAN-1136), and the only glass code
// that is not the same in the Linux and the Windows builds. Everything it
// decides is decided in Glass.cpp (`judgeWindows`); this file only asks.
//
// No Qt in here, so the Windows side can include <windows.h> and C++/WinRT
// without either meeting Qt's macros. On every other system the functions are
// stubs that say "not Windows", and FrostWatch never calls them.
//
// The pages these follow, read for JAN-1136:
//   DwmSetWindowAttribute, DWMWA_SYSTEMBACKDROP_TYPE (Windows 11 build 22621+)
//     https://learn.microsoft.com/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute
//     https://learn.microsoft.com/windows/win32/api/dwmapi/ne-dwmapi-dwm_systembackdrop_type
//   DwmExtendFrameIntoClientArea, negative margins: the "sheet of glass"
//     https://learn.microsoft.com/windows/win32/api/dwmapi/nf-dwmapi-dwmextendframeintoclientarea
//   UISettings.AdvancedEffectsEnabled: Settings' Transparency effects
//     https://learn.microsoft.com/uwp/api/windows.ui.viewmanagement.uisettings.advancedeffectsenabled

#include <cstdint>

namespace Glass::Win {

#ifdef _WIN32

constexpr bool available() { return true; }

/** Settings ▸ Personalisation ▸ Colours ▸ Transparency effects. @a known is
 *  false, and the answer false, when Windows does not answer. */
bool transparencyEffects(bool *known);

/** `DwmExtendFrameIntoClientArea` over the whole window (@a whole) or back to
 *  none. The HRESULT. */
long extendFrame(std::uintptr_t hwnd, bool whole);

/** `DWMWA_SYSTEMBACKDROP_TYPE` = `DWMSBT_MAINWINDOW`: Mica behind the whole
 *  window. The HRESULT. */
long setMica(std::uintptr_t hwnd);

/** `DWMWA_USE_IMMERSIVE_DARK_MODE`: the frame, and so Mica's tint, dark. */
void setDarkFrame(std::uintptr_t hwnd, bool dark);

#else

constexpr bool available() { return false; }
inline bool transparencyEffects(bool *known)
{
    *known = false;
    return false;
}
inline long extendFrame(std::uintptr_t, bool) { return -1; }
inline long setMica(std::uintptr_t) { return -1; }
inline void setDarkFrame(std::uintptr_t, bool) {}

#endif

} // namespace Glass::Win
