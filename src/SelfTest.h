#pragma once
#include <JuceHeader.h>
/** Runs the editor without a person: "--selftest <songs folder> [--separate]". Returns the exit code. */
int runSelfTest (const juce::StringArray& args);
