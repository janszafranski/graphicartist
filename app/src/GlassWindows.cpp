// Built on Windows only (app/CMakeLists.txt). See GlassWindows.h.

#include "GlassWindows.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>

#include <winrt/Windows.UI.ViewManagement.h>

namespace Glass::Win {

bool transparencyEffects(bool *known)
{
    try {
        const bool on = winrt::Windows::UI::ViewManagement::UISettings().AdvancedEffectsEnabled();
        *known = true;
        return on;
    } catch (...) {
        *known = false;
        return false;
    }
}

long extendFrame(std::uintptr_t hwnd, bool whole)
{
    const int m = whole ? -1 : 0;
    const MARGINS margins = {m, m, m, m};
    return DwmExtendFrameIntoClientArea(reinterpret_cast<HWND>(hwnd), &margins);
}

long setMica(std::uintptr_t hwnd)
{
    const DWM_SYSTEMBACKDROP_TYPE mica = DWMSBT_MAINWINDOW;
    return DwmSetWindowAttribute(reinterpret_cast<HWND>(hwnd), DWMWA_SYSTEMBACKDROP_TYPE, &mica,
                                 sizeof mica);
}

void setDarkFrame(std::uintptr_t hwnd, bool dark)
{
    const BOOL on = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(hwnd), DWMWA_USE_IMMERSIVE_DARK_MODE, &on, sizeof on);
}

} // namespace Glass::Win
