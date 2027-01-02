#include "TitleBar.h"
#include "Look.h"
#if JUCE_WINDOWS
 #define NOMINMAX
 #define WIN32_LEAN_AND_MEAN
 #include <windows.h>
 #include <dwmapi.h>
#endif

void matchTitleBar (juce::Component& window)
{
   #if JUCE_WINDOWS
    auto* peer = window.getPeer();
    if (peer == nullptr)
        return;
    // By number, because older Windows SDKs don't name them. Windows ignores the ones it doesn't know.
    auto set = [hwnd = (HWND) peer->getNativeHandle()] (DWORD attribute, DWORD value) { DwmSetWindowAttribute (hwnd, attribute, &value, sizeof (value)); };
    auto colour = [] (juce::Colour c) { return (DWORD) RGB (c.getRed(), c.getGreen(), c.getBlue()); };
    set (20, TRUE);                     // dark mode: light buttons and icons
    set (34, colour (look::line));      // border
    set (35, colour (look::panel));     // bar, the same as the app's own top bar
    set (36, colour (look::text));      // title
   #else
    juce::ignoreUnused (window);
   #endif
}
