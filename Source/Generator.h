#pragma once
#include <juce_core/juce_core.h>
#include <vector>

// One step of a pattern. A step with slice >= 0 starts a chop that lasts `length` steps.
struct Step
{
    int slice = -1;
    int length = 1;
    bool locked = false;
};

using Pattern = std::vector<Step>;

enum class GenMode { normal = 0, never = 1, always = 2 };

enum class Style { freeStyle = 0, house, techno, edm, ukGarage };

struct GeneratorSettings
{
    Style style = Style::house;
    int numSteps = 16;      // bars * steps per bar
    int stepsPerBeat = 4;   // 2 for 1/8, 4 for 1/16, 8 for 1/32
    float density = 0.7f;   // 0..1
    float feel = 0.5f;      // 0 = straight, 1 = syncopated
    float length = 0.4f;    // 0 = all short, 1 = mostly long
    float repeat = 0.3f;    // chance to reuse the previous slice
};

namespace Generator
{
    // Makes a new pattern. Locked chops of `previous` are kept as they are.
    Pattern generate (const GeneratorSettings& s,
                      const Pattern& previous,
                      const std::vector<GenMode>& sliceModes,
                      juce::Random& rng);

    // Resizes a pattern to a new step count, keeping what fits.
    Pattern resize (const Pattern& p, int numSteps);

    // Swing that suits each style, set when the style is picked (-1 = leave as is).
    float defaultSwing (Style s);

    // ---- editing helpers ----
    int noteAt (const Pattern& p, int step);                         // start of the chop covering `step`, or -1
    bool isFree (const Pattern& p, int start, int len, int ignoreStart); // no other chop in [start, start+len)
    bool move (Pattern& p, int from, int to);
    bool setLength (Pattern& p, int start, int len);
    bool add (Pattern& p, int step, int slice);
    void remove (Pattern& p, int start);
    void replaceAll (Pattern& p, int fromSlice, int toSlice);
}
