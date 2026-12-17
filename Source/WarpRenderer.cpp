#include "WarpRenderer.h"
#include <signalsmith-stretch/signalsmith-stretch.h>
#include <vector>
#include <cmath>

namespace WarpRenderer
{
juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& source, int start, int numSamples,
                                 double sampleRate, int semitones, float speed)
{
    const int chans = std::max (1, source.getNumChannels());
    numSamples = std::max (1, std::min (numSamples, source.getNumSamples() - start));
    const int outLen = std::max (1, (int) std::lround (numSamples / (double) speed));

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault (chans, (float) sampleRate);
    stretch.setTransposeSemitones ((float) semitones);
    stretch.setFormantFactor (1.0f, true); // keep the voice character natural when shifting

    // Very short slices are padded with silence so the stretcher has enough to work on,
    // then the result is trimmed back to the wanted length.
    const int minIn = stretch.outputSeekLength (1.0f / speed) + stretch.blockSamples();
    const int inLen = std::max (numSamples, minIn);
    const int paddedOut = std::max (outLen, (int) std::lround (inLen / (double) speed));

    std::vector<std::vector<float>> in ((size_t) chans, std::vector<float> ((size_t) inLen, 0.0f));
    std::vector<std::vector<float>> out ((size_t) chans, std::vector<float> ((size_t) paddedOut, 0.0f));
    for (int c = 0; c < chans; ++c)
        std::copy (source.getReadPointer (c, start), source.getReadPointer (c, start) + numSamples, in[(size_t) c].begin());

    stretch.exact (in, inLen, out, paddedOut);

    juce::AudioBuffer<float> result (chans, outLen);
    for (int c = 0; c < chans; ++c)
        result.copyFrom (c, 0, out[(size_t) c].data(), outLen);

    // Keeping formants can change the loudness a few dB; match the original level.
    double inSq = 0.0, outSq = 0.0;
    for (int c = 0; c < chans; ++c)
    {
        for (int i = 0; i < numSamples; ++i) inSq += (double) in[(size_t) c][(size_t) i] * in[(size_t) c][(size_t) i];
        const float* o = result.getReadPointer (c);
        for (int i = 0; i < outLen; ++i) outSq += (double) o[i] * o[i];
    }
    const double inRms = std::sqrt (inSq / numSamples), outRms = std::sqrt (outSq / outLen);
    if (outRms > 1.0e-6 && inRms > 1.0e-6)
        result.applyGain ((float) juce::jlimit (0.25, 4.0, inRms / outRms));
    return result;
}
}
