#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

// Finds slice points in a sample, either at transients or at equal spacing.
namespace Slicer
{
    constexpr int maxSlices = 64;

    // Onset strength per hop, computed once when a sample is loaded.
    struct OnsetData
    {
        int hop = 256;
        std::vector<float> flux;
    };

    OnsetData analyse (const juce::AudioBuffer<float>& audio, double sampleRate);

    // sensitivity 0..1: higher gives more slices
    std::vector<int> byTransients (const OnsetData& onsets, int numSamples, double sampleRate, float sensitivity);
    std::vector<int> equal (int numSamples, int numSlices);
}
