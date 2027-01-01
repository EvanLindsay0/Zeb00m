#pragma once
#include <JuceHeader.h>

/** Writes stereo MP3s at 320 kbps, the highest quality the format has. Takes the stream if it succeeds.
    flush() finishes the file, so call it once, after the last sound, to find out whether everything was written. */
std::unique_ptr<juce::AudioFormatWriter> createMp3Writer (std::unique_ptr<juce::OutputStream>&, double sampleRate);
