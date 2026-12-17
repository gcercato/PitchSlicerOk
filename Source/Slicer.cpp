#include "Slicer.h"
#include <cmath>
#include <numeric>

namespace Slicer
{
OnsetData analyse (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    OnsetData d;
    d.hop = sampleRate > 60000.0 ? 512 : 256;
    const int n = audio.getNumSamples();
    const int chans = audio.getNumChannels();
    const int frames = n / d.hop;
    if (frames < 2)
        return d;

    std::vector<float> level ((size_t) frames, 0.0f);
    for (int f = 0; f < frames; ++f)
    {
        double sum = 0.0;
        for (int c = 0; c < chans; ++c)
        {
            const float* x = audio.getReadPointer (c, f * d.hop);
            for (int i = 0; i < d.hop; ++i)
                sum += (double) x[i] * x[i];
        }
        const double rms = std::sqrt (sum / (double) (d.hop * chans));
        level[(size_t) f] = (float) (20.0 * std::log10 (rms + 1.0e-6)); // dB
    }

    // Positive change in level, compared with the average of the last few frames.
    d.flux.assign ((size_t) frames, 0.0f);
    for (int f = 1; f < frames; ++f)
    {
        float prev = 0.0f;
        int count = 0;
        for (int k = 1; k <= 3 && f - k >= 0; ++k) { prev += level[(size_t) (f - k)]; ++count; }
        prev /= (float) count;
        // ignore rises that happen far below audible level
        const float gate = level[(size_t) f] > -55.0f ? 1.0f : 0.0f;
        d.flux[(size_t) f] = std::max (0.0f, level[(size_t) f] - prev) * gate;
    }
    return d;
}

std::vector<int> byTransients (const OnsetData& onsets, int numSamples, double sampleRate, float sensitivity)
{
    std::vector<int> points { 0 };
    const auto& fx = onsets.flux;
    const int frames = (int) fx.size();
    if (frames < 3)
        return points;

    double mean = std::accumulate (fx.begin(), fx.end(), 0.0) / frames;
    double var = 0.0;
    for (float v : fx) var += (v - mean) * (v - mean);
    const double sd = std::sqrt (var / frames);

    const double k = 3.0 - 2.8 * juce::jlimit (0.0f, 1.0f, sensitivity);
    const double threshold = mean + k * sd;
    const int minGapFrames = std::max (1, (int) (0.07 * sampleRate / onsets.hop)); // 70 ms

    int lastFrame = -minGapFrames;
    for (int f = 1; f < frames - 1; ++f)
    {
        const float v = fx[(size_t) f];
        if (v < threshold || v < 1.5f)
            continue;

        bool isPeak = true;
        for (int j = std::max (0, f - 3); j <= std::min (frames - 1, f + 3); ++j)
            if (fx[(size_t) j] > v) { isPeak = false; break; }
        if (! isPeak || f - lastFrame < minGapFrames)
            continue;

        // start a little before the detected frame so the attack is not cut
        const int pos = std::max (0, (f - 1) * onsets.hop);
        if (pos > points.back() + onsets.hop && pos < numSamples - onsets.hop)
        {
            points.push_back (pos);
            lastFrame = f;
            if ((int) points.size() >= maxSlices)
                break;
        }
    }
    return points;
}

std::vector<int> equal (int numSamples, int numSlices)
{
    numSlices = juce::jlimit (1, maxSlices, numSlices);
    std::vector<int> points;
    for (int i = 0; i < numSlices; ++i)
        points.push_back ((int) ((juce::int64) numSamples * i / numSlices));
    return points;
}
}
