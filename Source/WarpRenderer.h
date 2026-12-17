#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

// Pitch-shifts and/or time-stretches one slice offline (pitch and length kept separate).
namespace WarpRenderer
{
    // Returns a new buffer of length round(numSamples / speed).
    juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& source, int start, int numSamples,
                                     double sampleRate, int semitones, float speed);
}
