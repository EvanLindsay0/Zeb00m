#pragma once
#include <JuceHeader.h>

/** Gives Windows' own title bar the app's colours, so the window keeps its usual buttons and snapping.
    Windows 11 takes the exact colours. Windows 10 only has a dark version. */
void matchTitleBar (juce::Component& window);
