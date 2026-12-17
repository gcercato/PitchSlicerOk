#include "Generator.h"
#include <cmath>
#include <algorithm>

namespace Generator
{
namespace
{
// Free style: how strong a step is. 2 = on the beat, 1 = half beat, 0 = in between.
int strengthOf (int step, int stepsPerBeat)
{
    const int pos = step % stepsPerBeat;
    if (pos == 0) return 2;
    if (stepsPerBeat >= 2 && pos * 2 == stepsPerBeat) return 1;
    return 0;
}

float freeWeight (int step, int spb, float feel)
{
    const float straight[3] = { 0.5f, 1.0f, 1.7f };
    const float synco[3]    = { 1.6f, 0.9f, 0.45f };
    const int s = strengthOf (step, spb);
    return straight[s] * (1.0f - feel) + synco[s] * feel;
}

// Style rhythm maps, written on a 1/16 grid within one bar.
float styleWeight16 (Style style, int i16)
{
    const int inBeat = i16 % 4;
    switch (style)
    {
        case Style::house:    { const float w[4] = { 0.3f, 0.55f, 1.7f, 0.6f };  return w[inBeat]; }
        case Style::techno:   return (i16 % 3 == 0) ? 1.5f : 0.12f;               // groups of 3 over 4/4
        case Style::edm:      { const int p = i16 % 8; return (p == 0 || p == 3 || p == 6) ? 1.7f : 0.12f; } // 3-3-2
        case Style::ukGarage: { const float w[4] = { 0.55f, 0.25f, 1.2f, 1.15f }; return w[inBeat]; }
        case Style::freeStyle: break;
    }
    return 1.0f;
}

float weightFor (const GeneratorSettings& s, int step)
{
    if (s.style == Style::freeStyle)
        return freeWeight (step, s.stepsPerBeat, s.feel);

    // map this step onto the 1/16 grid
    const int stepsPerBar = s.stepsPerBeat * 4;
    const int inBar = step % stepsPerBar;
    float w;
    if (s.stepsPerBeat >= 4)
    {
        const int ratio = s.stepsPerBeat / 4;
        w = (inBar % ratio == 0) ? styleWeight16 (s.style, inBar / ratio) : 0.2f;
    }
    else
    {
        w = styleWeight16 (s.style, inBar * (4 / s.stepsPerBeat));
    }
    // Feel nudges any style straighter or more syncopated
    const bool onBeat = inBar % s.stepsPerBeat == 0;
    return w * (onBeat ? (1.2f - 0.4f * s.feel) : (0.8f + 0.4f * s.feel));
}

int pickLength (const GeneratorSettings& s, juce::Random& rng)
{
    const float L = s.length;
    float w1, w2, w4;
    switch (s.style)
    {
        case Style::house:    w1 = 0.35f; w2 = 0.5f;  w4 = 0.15f; break;
        case Style::techno:   w1 = 0.8f;  w2 = 0.2f;  w4 = 0.0f;  break;
        case Style::edm:      w1 = 0.15f; w2 = 0.45f; w4 = 0.4f;  break;
        case Style::ukGarage: w1 = 0.6f;  w2 = 0.35f; w4 = 0.05f; break;
        default:
            w1 = (1.0f - L) + 0.02f;
            w2 = 1.0f - std::abs (L - 0.5f) * 2.0f;
            w4 = L;
            break;
    }
    if (s.style != Style::freeStyle)
    {
        // Length knob still shifts the style towards shorter or longer chops
        w1 *= 1.4f - L;
        w4 = (w4 + 0.02f) * (0.4f + 1.5f * L);
    }
    const float r = rng.nextFloat() * (w1 + w2 + w4);
    if (r < w1) return 1;
    if (r < w1 + w2) return 2;
    return 4;
}
}

float defaultSwing (Style s)
{
    switch (s)
    {
        case Style::house:    return 0.25f;
        case Style::techno:   return 0.0f;
        case Style::edm:      return 0.0f;
        case Style::ukGarage: return 0.6f;
        case Style::freeStyle: break;
    }
    return -1.0f;
}

Pattern resize (const Pattern& p, int numSteps)
{
    Pattern out ((size_t) numSteps);
    for (int i = 0; i < numSteps && i < (int) p.size(); ++i)
    {
        out[(size_t) i] = p[(size_t) i];
        out[(size_t) i].length = std::max (1, std::min (out[(size_t) i].length, numSteps - i));
    }
    return out;
}

Pattern generate (const GeneratorSettings& s,
                  const Pattern& previous,
                  const std::vector<GenMode>& modes,
                  juce::Random& rng)
{
    const int n = std::max (1, s.numSteps);
    const Pattern prev = resize (previous, n);
    Pattern p ((size_t) n);

    std::vector<int> pool;
    for (int i = 0; i < (int) modes.size(); ++i)
        if (modes[(size_t) i] != GenMode::never)
            pool.push_back (i);

    auto isLocked = [&] (int i) { return prev[(size_t) i].locked; };
    const float repeatChance = s.style == Style::ukGarage ? std::max (s.repeat, 0.45f) : s.repeat;

    int lastSlice = -1;
    for (int i = 0; i < n; ++i)
    {
        if (isLocked (i))
        {
            p[(size_t) i] = prev[(size_t) i];
            if (p[(size_t) i].slice >= 0)
            {
                lastSlice = p[(size_t) i].slice;
                int k = 1;
                while (k < p[(size_t) i].length && i + k < n && ! isLocked (i + k))
                    ++k;
                p[(size_t) i].length = k;
                i += k - 1;
            }
            continue;
        }

        if (pool.empty())
            continue;

        const float chance = juce::jlimit (0.0f, 1.0f, s.density * weightFor (s, i));
        if (rng.nextFloat() >= chance)
            continue;

        int slice;
        const bool canRepeat = lastSlice >= 0 && std::find (pool.begin(), pool.end(), lastSlice) != pool.end();
        if (canRepeat && rng.nextFloat() < repeatChance)
            slice = lastSlice;
        else
            slice = pool[(size_t) rng.nextInt ((int) pool.size())];

        const int wanted = pickLength (s, rng);
        int len = 1;
        while (len < wanted && i + len < n && ! isLocked (i + len))
            ++len;

        p[(size_t) i].slice = slice;
        p[(size_t) i].length = len;
        lastSlice = slice;
        i += len - 1;
    }

    // Make sure every "always use" slice appears at least once.
    for (int sl = 0; sl < (int) modes.size(); ++sl)
    {
        if (modes[(size_t) sl] != GenMode::always)
            continue;
        if (std::any_of (p.begin(), p.end(), [sl] (const Step& st) { return st.slice == sl; }))
            continue;

        std::vector<int> free, replaceable;
        for (int i = 0; i < n; ++i)
        {
            if (p[(size_t) i].locked) continue;
            if (noteAt (p, i) < 0) free.push_back (i);
            else if (p[(size_t) i].slice >= 0 && ! p[(size_t) i].locked) replaceable.push_back (i);
        }
        if (! free.empty())
        {
            const int i = free[(size_t) rng.nextInt ((int) free.size())];
            p[(size_t) i].slice = sl;
            p[(size_t) i].length = 1;
        }
        else if (! replaceable.empty())
        {
            p[(size_t) replaceable[(size_t) rng.nextInt ((int) replaceable.size())]].slice = sl;
        }
    }
    return p;
}

//==============================================================================
int noteAt (const Pattern& p, int step)
{
    for (int i = std::min (step, (int) p.size() - 1); i >= 0; --i)
        if (p[(size_t) i].slice >= 0)
            return (i + p[(size_t) i].length > step) ? i : -1;
    return -1;
}

bool isFree (const Pattern& p, int start, int len, int ignoreStart)
{
    if (start < 0 || len < 1 || start + len > (int) p.size())
        return false;
    for (int t = start; t < start + len; ++t)
    {
        const int o = noteAt (p, t);
        if (o >= 0 && o != ignoreStart)
            return false;
    }
    return true;
}

bool move (Pattern& p, int from, int to)
{
    if (from < 0 || from >= (int) p.size() || p[(size_t) from].slice < 0 || from == to)
        return false;
    const Step st = p[(size_t) from];
    if (! isFree (p, to, st.length, from))
        return false;
    p[(size_t) from] = Step();
    p[(size_t) to] = st;
    return true;
}

bool setLength (Pattern& p, int start, int len)
{
    if (start < 0 || start >= (int) p.size() || p[(size_t) start].slice < 0 || len < 1)
        return false;
    if (! isFree (p, start, len, start))
        return false;
    p[(size_t) start].length = len;
    return true;
}

bool add (Pattern& p, int step, int slice)
{
    if (slice < 0 || ! isFree (p, step, 1, -1))
        return false;
    p[(size_t) step].slice = slice;
    p[(size_t) step].length = 1;
    return true;
}

void remove (Pattern& p, int start)
{
    if (start >= 0 && start < (int) p.size())
        p[(size_t) start] = Step();
}

void replaceAll (Pattern& p, int fromSlice, int toSlice)
{
    for (auto& st : p)
        if (st.slice == fromSlice)
            st.slice = toSlice;
}
}
