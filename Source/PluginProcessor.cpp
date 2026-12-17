#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "WarpRenderer.h"
#include <cmath>

namespace
{
juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto pct = AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v * 100.0f)) + "%"; });

    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "volume", 1 }, "Volume", NormalisableRange<float> (-36.0f, 6.0f, 0.1f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "sliceMode", 1 }, "Slice mode",
                                                   StringArray { "Transients", "Equal 4", "Equal 8", "Equal 16", "Equal 32" }, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "sensitivity", 1 }, "Sensitivity", NormalisableRange<float> (0.0f, 1.0f), 0.5f, pct));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "choke", 1 }, "Choke", true));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "keyMode", 1 }, "Note length", StringArray { "Follow MIDI", "Full slice" }, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "genPlay", 1 }, "Generator play", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "style", 1 }, "Style",
                                                   StringArray { "Free", "House", "Techno", "EDM", "UK garage" }, 1));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "bars", 1 }, "Bars", StringArray { "1", "2", "4" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "stepDiv", 1 }, "Step", StringArray { "1/8", "1/16", "1/32" }, 1));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "density", 1 }, "Density", NormalisableRange<float> (0.0f, 1.0f), 0.7f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "feel", 1 }, "Feel", NormalisableRange<float> (0.0f, 1.0f), 0.5f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "length", 1 }, "Length", NormalisableRange<float> (0.0f, 1.0f), 0.4f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "repeat", 1 }, "Repeat", NormalisableRange<float> (0.0f, 1.0f), 0.3f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "swing", 1 }, "Swing", NormalisableRange<float> (0.0f, 1.0f), 0.25f, pct));
    return l;
}

int msToSamples (float ms, double rate) { return (int) std::lround (ms * 0.001 * rate); }
}

//==============================================================================
PitchSlicerProcessor::PitchSlicerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("PitchSlicer warp"),
      params (*this, nullptr, "PARAMS", createLayout())
{
    formats.registerBasicFormats();

    pVolume  = params.getRawParameterValue ("volume");
    pChoke   = params.getRawParameterValue ("choke");
    pKeyMode = params.getRawParameterValue ("keyMode");
    pGenPlay = params.getRawParameterValue ("genPlay");
    pSwing   = params.getRawParameterValue ("swing");

    for (auto id : { "sliceMode", "sensitivity", "bars", "stepDiv" })
        params.addParameterListener (id, this);

    history.push_back (Pattern ((size_t) numSteps()));
    lastNumSteps = numSteps();
    events.reserve (4096);

    startThread (juce::Thread::Priority::low);
    startTimer (500);
}

PitchSlicerProcessor::~PitchSlicerProcessor()
{
    for (auto id : { "sliceMode", "sensitivity", "bars", "stepDiv" })
        params.removeParameterListener (id, this);
    signalThreadShouldExit();
    warpWake.signal();
    stopThread (5000);
    stopTimer();
}

bool PitchSlicerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void PitchSlicerProcessor::prepareToPlay (double sampleRate, int)
{
    hostRate = sampleRate;
    for (auto& v : voices)
        v.active = false;
    internalPpq = 0.0;
}

//==============================================================================
// Loading and slicing

bool PitchSlicerProcessor::loadFile (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const auto maxLen = (juce::int64) (reader->sampleRate * 600.0); // 10 minutes
    const int len = (int) std::min (reader->lengthInSamples, maxLen);
    const int chans = (int) std::min (2u, reader->numChannels);

    juce::AudioBuffer<float> buf (chans, len);
    reader->read (&buf, 0, len, 0, true, chans > 1);
    loadBuffer (buf, reader->sampleRate, file.getFullPathName());
    return true;
}

void PitchSlicerProcessor::loadBuffer (const juce::AudioBuffer<float>& audio, double rate, const juce::String& path)
{
    auto data = std::make_shared<SampleData>();
    data->audio.makeCopyOf (audio);
    data->rate = rate;
    data->path = path;
    data->id = nextSampleId++;
    data->onsets = Slicer::analyse (data->audio, rate);

    const int n = data->audio.getNumSamples();
    const int blocks = (n + SampleData::peakBlock - 1) / SampleData::peakBlock;
    data->peaks.assign ((size_t) blocks * 2, 0.0f);
    for (int b = 0; b < blocks; ++b)
    {
        const int s = b * SampleData::peakBlock;
        const int num = std::min (SampleData::peakBlock, n - s);
        float lo = 0.0f, hi = 0.0f;
        for (int c = 0; c < data->audio.getNumChannels(); ++c)
        {
            auto r = data->audio.findMinMax (c, s, num);
            lo = std::min (lo, r.getStart());
            hi = std::max (hi, r.getEnd());
        }
        data->peaks[(size_t) b * 2] = lo;
        data->peaks[(size_t) b * 2 + 1] = hi;
    }

    std::shared_ptr<const SampleData> old;
    std::vector<std::shared_ptr<const RenderedSlice>> oldRenders;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        old = sample;
        sample = data;
        for (auto& r : rendered) { oldRenders.push_back (r); r.reset(); }
        for (auto& s : sliceSettings) s = SliceSettings();
    }
    retire (old);
    for (auto& r : oldRenders) retire (r);
    reslice();
}

std::shared_ptr<const SampleData> PitchSlicerProcessor::getSample() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return sample;
}

void PitchSlicerProcessor::reslice()
{
    const int mode = (int) params.getRawParameterValue ("sliceMode")->load();
    const float sens = params.getRawParameterValue ("sensitivity")->load();
    lastSliceMode = mode;
    lastSensitivity = sens;

    auto s = getSample();
    if (s == nullptr)
        return;

    const int n = s->audio.getNumSamples();
    std::vector<int> pts;
    if (mode == 0)
        pts = Slicer::byTransients (s->onsets, n, s->rate, sens);
    else
        pts = Slicer::equal (n, 4 << (mode - 1)); // 4, 8, 16, 32

    {
        const juce::SpinLock::ScopedLockType sl (lock);
        slicePoints = std::move (pts);
    }
    selectedSlice = juce::jlimit (0, getNumSlices() - 1, selectedSlice.load());
    changed();
}

std::vector<int> PitchSlicerProcessor::getSlicePoints() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return slicePoints;
}

int PitchSlicerProcessor::getNumSlices() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return (int) slicePoints.size();
}

void PitchSlicerProcessor::addMarker (int pos)
{
    auto s = getSample();
    if (s == nullptr)
        return;
    const int minGap = (int) (0.01 * s->rate);
    const int n = s->audio.getNumSamples();
    std::shared_ptr<const RenderedSlice> dropped;
    int newIndex = -1;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if ((int) slicePoints.size() >= Slicer::maxSlices)
            return;
        int i = 0;
        while (i + 1 < (int) slicePoints.size() && slicePoints[(size_t) i + 1] <= pos)
            ++i;
        const int next = i + 1 < (int) slicePoints.size() ? slicePoints[(size_t) i + 1] : n;
        if (pos - slicePoints[(size_t) i] < minGap || next - pos < minGap)
            return;
        slicePoints.insert (slicePoints.begin() + i + 1, pos);

        dropped = rendered.back();
        for (int j = Slicer::maxSlices - 1; j > i + 1; --j)
        {
            sliceSettings[(size_t) j] = sliceSettings[(size_t) j - 1];
            rendered[(size_t) j] = rendered[(size_t) j - 1];
        }
        sliceSettings[(size_t) i + 1] = sliceSettings[(size_t) i];
        rendered[(size_t) i + 1].reset();
        newIndex = i + 1;
    }
    retire (dropped);
    selectedSlice = newIndex;
    changed();
}

void PitchSlicerProcessor::moveMarker (int index, int pos)
{
    auto s = getSample();
    if (s == nullptr || index < 1)
        return;
    const int minGap = (int) (0.01 * s->rate);
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (index >= (int) slicePoints.size())
            return;
        const int lo = slicePoints[(size_t) index - 1] + minGap;
        const int hi = (index + 1 < (int) slicePoints.size() ? slicePoints[(size_t) index + 1] : s->audio.getNumSamples()) - minGap;
        if (lo > hi)
            return;
        slicePoints[(size_t) index] = juce::jlimit (lo, hi, pos);
    }
    changed();
}

void PitchSlicerProcessor::removeMarker (int index)
{
    std::shared_ptr<const RenderedSlice> dropped;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        if (index < 1 || index >= (int) slicePoints.size())
            return;
        slicePoints.erase (slicePoints.begin() + index);
        dropped = rendered[(size_t) index];
        for (int j = index; j < Slicer::maxSlices - 1; ++j)
        {
            sliceSettings[(size_t) j] = sliceSettings[(size_t) j + 1];
            rendered[(size_t) j] = rendered[(size_t) j + 1];
        }
        sliceSettings.back() = SliceSettings();
        rendered.back().reset();
        // the slice before now ends later, so its warped copy must be redone
        retire (rendered[(size_t) index - 1]);
        rendered[(size_t) index - 1].reset();
    }
    retire (dropped);
    selectedSlice = juce::jlimit (0, getNumSlices() - 1, std::min (selectedSlice.load(), index - 1));
    changed();
}

//==============================================================================
// Slice settings and warp rendering

SliceSettings PitchSlicerProcessor::getSliceSettings (int slice) const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return sliceSettings[(size_t) juce::jlimit (0, Slicer::maxSlices - 1, slice)];
}

void PitchSlicerProcessor::setSliceSettings (int slice, const SliceSettings& in)
{
    if (slice < 0 || slice >= Slicer::maxSlices)
        return;
    SliceSettings s = in;
    s.pitch = juce::jlimit (-24, 24, s.pitch);
    if (s.speed != 1.0f) s.warp = true;   // speed without pitch change needs warp
    if (! s.warp) s.speed = 1.0f;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        sliceSettings[(size_t) slice] = s;
    }
    changed();
}

void PitchSlicerProcessor::copySettingsToAll (int from)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        const auto src = sliceSettings[(size_t) juce::jlimit (0, Slicer::maxSlices - 1, from)];
        for (auto& s : sliceSettings)
        {
            s.gainDb = src.gainDb;
            s.fadeInMs = src.fadeInMs;
            s.fadeOutMs = src.fadeOutMs;
        }
    }
    changed();
}

bool PitchSlicerProcessor::isWarpReady (int slice) const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    if (sample == nullptr || slice < 0 || slice >= (int) slicePoints.size())
        return true;
    const auto& st = sliceSettings[(size_t) slice];
    if (! st.warp)
        return true;
    const auto& r = rendered[(size_t) slice];
    const int start = slicePoints[(size_t) slice];
    const int end = slice + 1 < (int) slicePoints.size() ? slicePoints[(size_t) slice + 1] : sample->audio.getNumSamples();
    return r != nullptr && r->sampleId == sample->id && r->start == start && r->end == end
           && r->pitch == st.pitch && r->speed == st.speed;
}

void PitchSlicerProcessor::run()
{
    while (! threadShouldExit())
    {
        warpWake.wait (-1);
        // wait for edits to settle (e.g. while dragging a slider)
        while (! threadShouldExit() && warpWake.wait (80)) {}
        if (threadShouldExit())
            return;

        warpBusy = true;
        for (int i = 0; i < Slicer::maxSlices && ! threadShouldExit(); ++i)
        {
            std::shared_ptr<const SampleData> s;
            SliceSettings st;
            int start = 0, end = 0;
            {
                const juce::SpinLock::ScopedLockType sl (lock);
                if (sample == nullptr || i >= (int) slicePoints.size())
                    break;
                s = sample;
                st = sliceSettings[(size_t) i];
                start = slicePoints[(size_t) i];
                end = i + 1 < (int) slicePoints.size() ? slicePoints[(size_t) i + 1] : s->audio.getNumSamples();
            }
            if (! st.warp || isWarpReady (i))
                continue;

            auto r = std::make_shared<RenderedSlice>();
            r->audio = WarpRenderer::render (s->audio, start, end - start, s->rate, st.pitch, st.speed);
            r->sampleId = s->id; r->start = start; r->end = end; r->pitch = st.pitch; r->speed = st.speed;

            std::shared_ptr<const RenderedSlice> old;
            bool installed = false;
            {
                const juce::SpinLock::ScopedLockType sl (lock);
                // only install if nothing changed while rendering
                if (sample == s && i < (int) slicePoints.size() && slicePoints[(size_t) i] == start
                    && (i + 1 < (int) slicePoints.size() ? slicePoints[(size_t) i + 1] : s->audio.getNumSamples()) == end
                    && sliceSettings[(size_t) i].pitch == st.pitch && sliceSettings[(size_t) i].speed == st.speed)
                {
                    old = rendered[(size_t) i];
                    rendered[(size_t) i] = r;
                    installed = true;
                }
            }
            retire (old);
            if (! installed)
                warpWake.signal();
        }
        warpBusy = false;
        version.fetch_add (1);
    }
}

void PitchSlicerProcessor::waitForWarp (int timeoutMs)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    juce::Thread::sleep (150);
    while (juce::Time::getMillisecondCounter() < until)
    {
        bool ready = ! warpBusy;
        for (int i = 0; ready && i < getNumSlices(); ++i)
            ready = isWarpReady (i);
        if (ready)
            return;
        juce::Thread::sleep (10);
    }
}

void PitchSlicerProcessor::retire (std::shared_ptr<const void> p)
{
    if (p == nullptr)
        return;
    const juce::ScopedLock sl (trashLock);
    trash.push_back (std::move (p));
}

void PitchSlicerProcessor::timerCallback()
{
    // free old samples and renders once no voice uses them any more
    const juce::ScopedLock sl (trashLock);
    trash.erase (std::remove_if (trash.begin(), trash.end(), [] (const auto& p) { return p.use_count() == 1; }), trash.end());
}

void PitchSlicerProcessor::changed()
{
    version.fetch_add (1);
    warpWake.signal();
}

//==============================================================================
// Generator

int PitchSlicerProcessor::stepsPerBeat() const
{
    const int idx = (int) params.getRawParameterValue ("stepDiv")->load();
    return idx == 0 ? 2 : (idx == 1 ? 4 : 8);
}

int PitchSlicerProcessor::numSteps() const
{
    const int idx = (int) params.getRawParameterValue ("bars")->load();
    const int bars = idx == 0 ? 1 : (idx == 1 ? 2 : 4);
    return bars * 4 * stepsPerBeat();
}

GeneratorSettings PitchSlicerProcessor::generatorSettings() const
{
    GeneratorSettings g;
    g.style = (Style) (int) params.getRawParameterValue ("style")->load();
    g.numSteps = numSteps();
    g.stepsPerBeat = stepsPerBeat();
    g.density = params.getRawParameterValue ("density")->load();
    g.feel = params.getRawParameterValue ("feel")->load();
    g.length = params.getRawParameterValue ("length")->load();
    g.repeat = params.getRawParameterValue ("repeat")->load();
    return g;
}

std::vector<GenMode> PitchSlicerProcessor::sliceModes() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    std::vector<GenMode> m;
    for (size_t i = 0; i < slicePoints.size(); ++i)
        m.push_back (sliceSettings[i].mode);
    return m;
}

void PitchSlicerProcessor::generate()
{
    syncPatternSize();
    const auto modes = sliceModes();
    const auto newPattern = Generator::generate (generatorSettings(), getPattern(), modes, rng);
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        history.resize ((size_t) historyIndex + 1);
        history.push_back (newPattern);
        if (history.size() > 50)
            history.erase (history.begin());
        historyIndex = (int) history.size() - 1;
    }
    changed();
}

void PitchSlicerProcessor::historyBack()
{
    { const juce::SpinLock::ScopedLockType sl (lock); historyIndex = std::max (0, historyIndex - 1); }
    syncPatternSize();
    changed();
}

void PitchSlicerProcessor::historyForward()
{
    { const juce::SpinLock::ScopedLockType sl (lock); historyIndex = std::min ((int) history.size() - 1, historyIndex + 1); }
    syncPatternSize();
    changed();
}

juce::String PitchSlicerProcessor::historyText() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return juce::String (historyIndex + 1) + "/" + juce::String ((int) history.size());
}

Pattern PitchSlicerProcessor::getPattern() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return history[(size_t) historyIndex];
}

void PitchSlicerProcessor::toggleLock (int step)
{
    editPattern ([step] (Pattern& p)
    {
        const int s = Generator::noteAt (p, step);
        if (s < 0) return false;
        p[(size_t) s].locked = ! p[(size_t) s].locked;
        return true;
    });
}

bool PitchSlicerProcessor::editPattern (const std::function<bool (Pattern&)>& edit)
{
    bool did;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        did = edit (history[(size_t) historyIndex]);
    }
    if (did)
        changed();
    return did;
}

void PitchSlicerProcessor::syncPatternSize()
{
    const int n = numSteps();
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        for (auto& p : history)
            if ((int) p.size() != n)
                p = Generator::resize (p, n);
    }
    lastNumSteps = n;
    changed();
}

bool PitchSlicerProcessor::writeMidiFile (const juce::File& file) const
{
    const auto p = getPattern();
    const int tpq = 960;
    const int spb = stepsPerBeat();
    const double stepTicks = tpq / (double) spb;
    const double swingTicks = pSwing->load() * 0.5 * stepTicks;

    juce::MidiMessageSequence seq;
    for (int i = 0; i < (int) p.size(); ++i)
    {
        const auto& st = p[(size_t) i];
        if (st.slice < 0)
            continue;
        const double on = i * stepTicks + ((i & 1) ? swingTicks : 0.0);
        const int endStep = i + st.length;
        const double off = endStep * stepTicks + ((endStep & 1) ? swingTicks : 0.0) - 1.0;
        const int note = baseNote + st.slice;
        seq.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, note), std::max (on + 10.0, off));
    }
    seq.updateMatchedPairs();
    seq.addEvent (juce::MidiMessage::endOfTrack(), p.size() * stepTicks);

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (tpq);
    mf.addTrack (seq);
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && mf.writeTo (out);
}

//==============================================================================
// Parameters

void PitchSlicerProcessor::parameterChanged (const juce::String&, float)
{
    triggerAsyncUpdate();
}

void PitchSlicerProcessor::handleAsyncUpdate()
{
    const int mode = (int) params.getRawParameterValue ("sliceMode")->load();
    const float sens = params.getRawParameterValue ("sensitivity")->load();
    if (mode != lastSliceMode || (mode == 0 && sens != lastSensitivity))
        reslice();
    if (numSteps() != lastNumSteps)
        syncPatternSize();
}

//==============================================================================
// Audio

void PitchSlicerProcessor::trigger (int slice, float velocity, int note, bool fromGenerator, int lengthSamples)
{
    // called with `lock` held
    if (sample == nullptr || slice < 0 || slice >= (int) slicePoints.size())
        return;

    const auto& st = sliceSettings[(size_t) slice];
    const int start = slicePoints[(size_t) slice];
    const int end = slice + 1 < (int) slicePoints.size() ? slicePoints[(size_t) slice + 1] : sample->audio.getNumSamples();
    const int shortFade = msToSamples (3.0f, hostRate);

    if (pChoke->load() > 0.5f)
        for (auto& v : voices)
            if (v.active)
                v.startRelease (juce::jlimit (shortFade, msToSamples (60.0f, hostRate), v.fadeOutLen));

    Voice* v = nullptr;
    for (auto& cand : voices)
        if (! cand.active) { v = &cand; break; }
    if (v == nullptr)
    {
        v = &voices[0];
        for (auto& cand : voices)
            if (cand.age > v->age) v = &cand;
    }

    const auto& r = rendered[(size_t) slice];
    const bool useRender = st.warp && r != nullptr && r->sampleId == sample->id;

    v->sample = sample;
    if (useRender)
    {
        v->rendered = r;
        v->src = &r->audio;
        v->start = 0;
        v->end = r->audio.getNumSamples();
        v->inc = sample->rate / hostRate;
    }
    else
    {
        v->rendered = nullptr;
        v->src = &sample->audio;
        v->start = start;
        v->end = end;
        v->inc = sample->rate / hostRate * std::pow (2.0, st.pitch / 12.0);
    }

    if (st.reverse)
    {
        v->pos = v->end - 1;
        v->inc = -v->inc;
    }
    else
    {
        v->pos = v->start;
    }

    v->gain = juce::Decibels::decibelsToGain (st.gainDb) * velocity;
    v->fadeInLen = msToSamples (st.fadeInMs, hostRate);
    v->fadeOutLen = msToSamples (st.fadeOutMs, hostRate);
    v->age = 0;
    v->releasing = false;
    v->relLeft = 0;
    v->untilRelease = lengthSamples;
    v->note = note;
    v->fromGenerator = fromGenerator;
    v->active = true;
    triggerCount.fetch_add (1);
}

void PitchSlicerProcessor::releaseGeneratorVoices()
{
    for (auto& v : voices)
        if (v.active && v.fromGenerator)
            v.startRelease (std::max (msToSamples (3.0f, hostRate), v.fadeOutLen));
}

void PitchSlicerProcessor::renderVoices (juce::AudioBuffer<float>& out, int startSample, int num)
{
    if (num <= 0)
        return;
    const int outChans = out.getNumChannels();
    float* outL = out.getWritePointer (0);
    float* outR = outChans > 1 ? out.getWritePointer (1) : nullptr;
    const int shortFade = msToSamples (3.0f, hostRate);

    for (auto& v : voices)
    {
        if (! v.active)
            continue;
        const int srcLen = v.src->getNumSamples();
        const float* inL = v.src->getReadPointer (0);
        const float* inR = v.src->getNumChannels() > 1 ? v.src->getReadPointer (1) : inL;
        const double absInc = std::abs (v.inc);

        for (int i = startSample; i < startSample + num; ++i)
        {
            const double remaining = v.inc > 0 ? (v.end - v.pos) : (v.pos - v.start + 1.0);
            if (remaining <= 0.0)
            {
                v.active = false;
                break;
            }

            float env = 1.0f;
            if (v.age < v.fadeInLen)
                env *= (float) v.age / (float) v.fadeInLen;
            const double remOut = remaining / absInc;
            const int endFade = std::max (v.fadeOutLen, shortFade);
            if (remOut < endFade)
                env *= (float) (remOut / endFade);

            bool finished = false;
            if (v.releasing)
            {
                env *= (float) v.relLeft / (float) v.relLen;
                if (--v.relLeft <= 0)
                    finished = true;
            }
            if (v.untilRelease > 0 && --v.untilRelease == 0)
                v.startRelease (std::max (v.fadeOutLen, shortFade));

            const int idx = (int) v.pos;
            const float frac = (float) (v.pos - idx);
            const int idx2 = std::min (idx + 1, srcLen - 1);
            const float g = env * v.gain;
            const float l = (inL[idx] + (inL[idx2] - inL[idx]) * frac) * g;
            const float r = (inR[idx] + (inR[idx2] - inR[idx]) * frac) * g;
            if (outR != nullptr) { outL[i] += l; outR[i] += r; }
            else outL[i] += 0.5f * (l + r);

            v.pos += v.inc;
            ++v.age;
            if (finished)
            {
                v.active = false;
                break;
            }
        }
    }
}

void PitchSlicerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    events.clear();

    const bool gate = pKeyMode->load() < 0.5f; // 0 = follow MIDI note length, 1 = always play the full slice

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        Event e;
        e.offset = juce::jlimit (0, n - 1, meta.samplePosition);
        if (m.isNoteOn())
        {
            e.type = Event::noteOn; e.value = m.getNoteNumber(); e.velocity = m.getFloatVelocity();
        }
        else if (m.isNoteOff())
        {
            e.type = Event::noteOff; e.value = m.getNoteNumber();
        }
        else
            continue;
        if (events.size() < events.capacity())
            events.push_back (e);
    }

    // ---- generator timing ----
    bool hostTime = false, playing = false;
    double ppq0 = 0.0, bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto info = ph->getPosition())
            if (info->getPpqPosition().hasValue() && info->getBpm().hasValue())
            {
                hostTime = true;
                ppq0 = *info->getPpqPosition();
                bpm = *info->getBpm();
                playing = info->getIsPlaying();
            }

    const bool genOn = pGenPlay->load() > 0.5f;
    if (! hostTime)
    {
        playing = genOn; // standalone: run on our own clock at 120 BPM
        ppq0 = internalPpq;
    }
    const bool active = genOn && playing && bpm > 0.0;

    const juce::SpinLock::ScopedLockType sl (lock);

    if (wasPlaying && ! active)
    {
        releaseGeneratorVoices();
        currentStep = -1;
    }
    wasPlaying = active;

    const double samplesPerPpq = hostRate * 60.0 / bpm;
    const double ppq1 = ppq0 + n / samplesPerPpq;
    if (active)
    {
        const auto& pat = history[(size_t) historyIndex];
        const int steps = (int) pat.size();
        const double stepPpq = 1.0 / stepsPerBeat();
        const double swingPpq = pSwing->load() * 0.5 * stepPpq;
        if (steps > 0)
        {
            const auto k0 = (juce::int64) std::floor (ppq0 / stepPpq) - 1;
            const auto k1 = (juce::int64) std::floor (ppq1 / stepPpq);
            for (auto k = k0; k <= k1; ++k)
            {
                const bool odd = ((k % 2) + 2) % 2 == 1;
                const double t = k * stepPpq + (odd ? swingPpq : 0.0);
                if (t < ppq0 || t >= ppq1)
                    continue;
                const int idx = (int) (((k % steps) + steps) % steps);
                currentStep = idx;
                const auto& st = pat[(size_t) idx];
                if (st.slice < 0 || events.size() >= events.capacity())
                    continue;
                Event e;
                e.type = Event::genOn;
                e.offset = juce::jlimit (0, n - 1, (int) ((t - ppq0) * samplesPerPpq));
                e.value = st.slice;
                e.velocity = 100.0f / 127.0f;
                // end where the step after the chop starts, swing included (same as the dragged-out MIDI)
                const auto kEnd = k + st.length;
                const double tEnd = kEnd * stepPpq + ((((kEnd % 2) + 2) % 2 == 1) ? swingPpq : 0.0);
                e.lengthSamples = std::max (1, (int) ((tEnd - t) * samplesPerPpq));
                events.push_back (e);
            }
        }
    }
    if (! hostTime)
        internalPpq = active ? ppq1 : 0.0;

    std::sort (events.begin(), events.end(), [] (const Event& a, const Event& b)
               { return a.offset != b.offset ? a.offset < b.offset : a.type > b.type; }); // note-offs first at same time

    // preview from the editor plays straight away
    const int preview = previewRequest.exchange (-1);
    if (preview >= 0)
        trigger (preview, 0.8f, -1, false, -1);

    int pos = 0;
    for (const auto& e : events)
    {
        renderVoices (buffer, pos, e.offset - pos);
        pos = e.offset;
        if (e.type == Event::noteOn)
        {
            const int slice = e.value - baseNote;
            if (slice >= 0 && slice < (int) slicePoints.size())
            {
                trigger (slice, e.velocity, e.value, false, -1);
                lastPlayedKeySlice = slice;
            }
        }
        else if (e.type == Event::noteOff)
        {
            if (gate)
                for (auto& v : voices)
                    if (v.active && ! v.fromGenerator && v.note == e.value)
                        v.startRelease (std::max (v.fadeOutLen, msToSamples (3.0f, hostRate)));
        }
        else
        {
            trigger (e.value, e.velocity, -1, true, e.lengthSamples);
        }
    }
    renderVoices (buffer, pos, n - pos);

    buffer.applyGain (juce::Decibels::decibelsToGain (pVolume->load(), -36.0f));
}

//==============================================================================
// State

void PitchSlicerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("PitchSlicer");
    if (auto x = params.copyState().createXml())
        root.addChildElement (x.release());

    auto* data = root.createNewChildElement ("Data");
    auto s = getSample();
    data->setAttribute ("path", s != nullptr ? s->path : juce::String());
    data->setAttribute ("selected", selectedSlice.load());

    const auto pts = getSlicePoints();
    juce::StringArray ptsText;
    for (int p : pts) ptsText.add (juce::String (p));
    data->setAttribute ("slices", ptsText.joinIntoString (","));

    for (int i = 0; i < (int) pts.size(); ++i)
    {
        const auto st = getSliceSettings (i);
        auto* e = data->createNewChildElement ("Slice");
        e->setAttribute ("pitch", st.pitch);
        e->setAttribute ("gain", st.gainDb);
        e->setAttribute ("reverse", st.reverse);
        e->setAttribute ("warp", st.warp);
        e->setAttribute ("speed", st.speed);
        e->setAttribute ("fadeIn", st.fadeInMs);
        e->setAttribute ("fadeOut", st.fadeOutMs);
        e->setAttribute ("mode", (int) st.mode);
    }

    juce::StringArray steps;
    for (const auto& st : getPattern())
        steps.add (juce::String (st.slice) + ":" + juce::String (st.length) + ":" + (st.locked ? "1" : "0"));
    data->setAttribute ("pattern", steps.joinIntoString (";"));

    copyXmlToBinary (root, destData);
}

void PitchSlicerProcessor::setStateInformation (const void* bytes, int size)
{
    auto root = getXmlFromBinary (bytes, size);
    if (root == nullptr || ! root->hasTagName ("PitchSlicer"))
        return;

    if (auto* p = root->getChildByName (params.state.getType()))
        params.replaceState (juce::ValueTree::fromXml (*p));

    auto* data = root->getChildByName ("Data");
    if (data == nullptr)
        return;

    const juce::File file (data->getStringAttribute ("path"));
    if (file.existsAsFile())
        loadFile (file);

    auto s = getSample();
    if (s != nullptr)
    {
        std::vector<int> pts;
        for (auto& t : juce::StringArray::fromTokens (data->getStringAttribute ("slices"), ",", ""))
            pts.push_back (t.getIntValue());
        const bool valid = ! pts.empty() && pts.front() == 0 && (int) pts.size() <= Slicer::maxSlices
                           && std::is_sorted (pts.begin(), pts.end()) && pts.back() < s->audio.getNumSamples();
        const juce::SpinLock::ScopedLockType sl (lock);
        if (valid)
            slicePoints = pts;
        int i = 0;
        for (auto* e : data->getChildWithTagNameIterator ("Slice"))
        {
            if (i >= Slicer::maxSlices) break;
            auto& st = sliceSettings[(size_t) i++];
            st.pitch = e->getIntAttribute ("pitch");
            st.gainDb = (float) e->getDoubleAttribute ("gain");
            st.reverse = e->getBoolAttribute ("reverse");
            st.warp = e->getBoolAttribute ("warp");
            st.speed = (float) e->getDoubleAttribute ("speed", 1.0);
            st.fadeInMs = (float) e->getDoubleAttribute ("fadeIn", 2.0);
            st.fadeOutMs = (float) e->getDoubleAttribute ("fadeOut", 10.0);
            st.mode = (GenMode) juce::jlimit (0, 2, e->getIntAttribute ("mode"));
        }
    }

    Pattern p;
    for (auto& t : juce::StringArray::fromTokens (data->getStringAttribute ("pattern"), ";", ""))
    {
        auto parts = juce::StringArray::fromTokens (t, ":", "");
        if (parts.size() != 3) continue;
        Step st;
        st.slice = parts[0].getIntValue();
        st.length = std::max (1, parts[1].getIntValue());
        st.locked = parts[2] == "1";
        p.push_back (st);
    }
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        history.assign (1, p.empty() ? Pattern ((size_t) numSteps()) : p);
        historyIndex = 0;
    }
    lastSliceMode = (int) params.getRawParameterValue ("sliceMode")->load();
    lastSensitivity = params.getRawParameterValue ("sensitivity")->load();
    syncPatternSize();
    selectedSlice = juce::jlimit (0, std::max (0, getNumSlices() - 1), data->getIntAttribute ("selected"));
    changed();
}

//==============================================================================
juce::AudioProcessorEditor* PitchSlicerProcessor::createEditor()
{
    return new PitchSlicerEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PitchSlicerProcessor();
}
