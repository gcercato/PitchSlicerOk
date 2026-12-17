// Offline tests for PitchSlicer: run without a DAW.
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <iostream>

using namespace juce;

static int failures = 0, passes = 0;
#define CHECK(cond, msg) do { if (cond) { ++passes; std::cout << "  ok    " << msg << "\n"; } \
                              else { ++failures; std::cout << "  FAIL  " << msg << "\n"; } } while (0)

constexpr double SR = 44100.0;
constexpr int hitSpacing = 22050; // a vocal-like burst every 0.5 s

// 4 seconds, stereo, 8 decaying bursts with different pitches
static AudioBuffer<float> makeSample()
{
    AudioBuffer<float> b (2, hitSpacing * 8);
    b.clear();
    for (int h = 0; h < 8; ++h)
    {
        const double f = 220.0 * std::pow (2.0, h / 12.0);
        for (int i = 0; i < hitSpacing - 200; ++i)
        {
            const float v = (float) (0.8 * std::exp (-i / 6000.0) * std::sin (2.0 * MathConstants<double>::pi * f * i / SR));
            b.setSample (0, h * hitSpacing + i, v);
            b.setSample (1, h * hitSpacing + i, v * 0.9f);
        }
    }
    return b;
}

struct FakePlayHead : AudioPlayHead
{
    double ppq = 0.0, bpm = 120.0;
    bool playing = true;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setPpqPosition (ppq);
        p.setBpm (bpm);
        p.setIsPlaying (playing);
        return p;
    }
};

static void setParam (PitchSlicerProcessor& p, const String& id, float plainValue)
{
    auto* prm = p.params.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plainValue));
}

// renders `total` samples in 512-sample blocks, with optional MIDI at given sample positions
static AudioBuffer<float> render (PitchSlicerProcessor& p, int total, std::vector<std::pair<int, MidiMessage>> midi = {},
                                  FakePlayHead* ph = nullptr)
{
    AudioBuffer<float> out (2, total);
    out.clear();
    AudioBuffer<float> block (2, 512);
    for (int pos = 0; pos < total; pos += 512)
    {
        const int n = std::min (512, total - pos);
        block.setSize (2, n, false, false, true);
        MidiBuffer mb;
        for (auto& m : midi)
            if (m.first >= pos && m.first < pos + n)
                mb.addEvent (m.second, m.first - pos);
        p.processBlock (block, mb);
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, pos, block, c, 0, n);
        if (ph != nullptr)
            ph->ppq += n / (SR * 60.0 / ph->bpm);
    }
    return out;
}

// last sample index where the sound is still clearly audible
static int soundEnd (const AudioBuffer<float>& b, float thresh = 0.01f)
{
    for (int i = b.getNumSamples() - 1; i >= 0; --i)
        if (std::abs (b.getSample (0, i)) > thresh)
            return i;
    return -1;
}

static float rms (const AudioBuffer<float>& b, int start, int num)
{
    return b.getRMSLevel (0, start, num);
}

static void flushMessages (int ms)
{
    MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

int main()
{
    ScopedJuceInitialiser_GUI gui;
    const auto sampleBuf = makeSample();
    const auto wavFile = File::getSpecialLocation (File::tempDirectory).getChildFile ("ps_test_sample.wav");
    {
        wavFile.deleteFile();
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (wavFile), SR, 2, 24, {}, 0));
        w->writeFromAudioSampleBuffer (sampleBuf, 0, sampleBuf.getNumSamples());
    }

    std::cout << "\nSlicing\n";
    {
        PitchSlicerProcessor p;
        p.prepareToPlay (SR, 512);
        CHECK (p.loadFile (wavFile), "loads a WAV file");
        auto pts = p.getSlicePoints();
        CHECK (pts.size() == 8, "transient slicing finds the 8 hits (found " + String ((int) pts.size()) + ")");
        bool near = pts.size() == 8;
        for (int i = 0; near && i < 8; ++i)
            near = std::abs (pts[(size_t) i] - i * hitSpacing) < 700;
        CHECK (near, "each slice starts right at its hit");

        setParam (p, "sliceMode", 3); // Equal 16
        flushMessages (50);
        CHECK (p.getNumSlices() == 16, "Equal 16 gives 16 slices");
        setParam (p, "sliceMode", 0);
        flushMessages (50);
        CHECK (p.getNumSlices() == 8, "back to transients");

        p.moveMarker (3, 3 * hitSpacing + 1000);
        CHECK (p.getSlicePoints()[3] == 3 * hitSpacing + 1000, "a single marker can be moved by hand");
        CHECK (p.getSlicePoints()[2] == 2 * hitSpacing || std::abs (p.getSlicePoints()[2] - 2 * hitSpacing) < 700, "other markers stay where they were");
        auto s4 = p.getSliceSettings (4); s4.pitch = 5; p.setSliceSettings (4, s4);
        p.addMarker (4 * hitSpacing + 8000);
        CHECK (p.getNumSlices() == 9, "double-click adds a marker");
        CHECK (p.getSliceSettings (4).pitch == 5 && p.getSliceSettings (5).pitch == 5, "new slice copies the settings of the slice it was cut from");
        p.removeMarker (5);
        CHECK (p.getNumSlices() == 8 && p.getSliceSettings (4).pitch == 5, "removing a marker keeps the other slices' settings");
    }

    std::cout << "\nPlaying slices\n";
    {
        PitchSlicerProcessor p;
        p.prepareToPlay (SR, 512);
        p.loadBuffer (sampleBuf, SR, "test");
        setParam (p, "choke", 0);

        auto out = render (p, 60000, { { 0, MidiMessage::noteOn (1, 36, (uint8) 100) } });
        const int end1 = soundEnd (out);
        CHECK (rms (out, 0, 4000) > 0.1f, "C1 plays slice 1");
        CHECK (std::abs (end1 - hitSpacing) < 1500, "slice 1 stops at its end (" + String (end1) + " samples)");

        auto s = p.getSliceSettings (1); s.pitch = 12; p.setSliceSettings (1, s);
        out = render (p, 60000, { { 0, MidiMessage::noteOn (1, 37, (uint8) 100) } });
        const int end2 = soundEnd (out);
        CHECK (std::abs (end2 - hitSpacing / 2) < 1500, "+12 without warp plays twice as fast (" + String (end2) + ")");

        out = render (p, 60000, { { 0, MidiMessage::noteOn (1, 50, (uint8) 100) } });
        CHECK (soundEnd (out) < 0, "keys above the last slice do nothing");

        s = p.getSliceSettings (2); s.reverse = true; p.setSliceSettings (2, s);
        out = render (p, 30000, { { 0, MidiMessage::noteOn (1, 38, (uint8) 100) } });
        CHECK (rms (out, 18000, 3000) > rms (out, 500, 3000) * 2.0f, "reverse plays the slice backwards");

        s = p.getSliceSettings (3); s.fadeInMs = 200.0f; p.setSliceSettings (3, s);
        out = render (p, 30000, { { 0, MidiMessage::noteOn (1, 39, (uint8) 100) } });
        CHECK (rms (out, 0, 400) < rms (out, 8000, 400) * 0.5f, "fade in makes the chop swell in");

        s = p.getSliceSettings (4); s.gainDb = -12.0f; p.setSliceSettings (4, s);
        auto loud = render (p, 8000, { { 0, MidiMessage::noteOn (1, 41, (uint8) 100) } });
        auto quiet = render (p, 8000, { { 0, MidiMessage::noteOn (1, 40, (uint8) 100) } });
        CHECK (rms (quiet, 1000, 4000) < rms (loud, 1000, 4000) * 0.4f, "slice gain works");
    }

    std::cout << "\nChoke and gate\n";
    {
        PitchSlicerProcessor p;
        p.prepareToPlay (SR, 512);
        p.loadBuffer (sampleBuf, SR, "test");
        setParam (p, "choke", 0);
        render (p, 8192, { { 0, MidiMessage::noteOn (1, 36, (uint8) 100) }, { 2000, MidiMessage::noteOn (1, 37, (uint8) 100) } });
        CHECK (p.activeVoiceCount() == 2, "choke off: chops overlap");

        PitchSlicerProcessor q;
        q.prepareToPlay (SR, 512);
        q.loadBuffer (sampleBuf, SR, "test");
        render (q, 8192, { { 0, MidiMessage::noteOn (1, 36, (uint8) 100) }, { 2000, MidiMessage::noteOn (1, 37, (uint8) 100) } });
        CHECK (q.activeVoiceCount() == 1, "choke on (default): a new chop stops the previous one");

        render (q, 30000);
        auto out = render (q, 20000, { { 0, MidiMessage::noteOn (1, 36, (uint8) 100) }, { 5000, MidiMessage::noteOff (1, 36) } });
        CHECK (soundEnd (out) < 6500, "Follow MIDI (default): the chop stops when the note ends, like the generator");
        setParam (q, "keyMode", 1); // full slice
        render (q, 30000);
        out = render (q, 30000, { { 0, MidiMessage::noteOn (1, 36, (uint8) 100) }, { 5000, MidiMessage::noteOff (1, 36) } });
        CHECK (soundEnd (out) > 20000, "Full slice: the chop plays to the end of the slice");
    }

    std::cout << "\nWarp\n";
    {
        PitchSlicerProcessor p;
        p.prepareToPlay (SR, 512);
        p.loadBuffer (sampleBuf, SR, "test");
        setParam (p, "choke", 0);

        auto s = p.getSliceSettings (0); s.pitch = 12; s.warp = true; p.setSliceSettings (0, s);
        const auto t0 = Time::getMillisecondCounterHiRes();
        p.waitForWarp (10000);
        const auto took = Time::getMillisecondCounterHiRes() - t0;
        CHECK (p.isWarpReady (0), "warp render finishes in the background (" + String (roundToInt (took)) + " ms incl. 80 ms settle)");
        auto out = render (p, 60000, { { 0, MidiMessage::noteOn (1, 36, (uint8) 100) } });
        CHECK (std::abs (soundEnd (out) - hitSpacing) < 2500, "+12 with warp keeps the length (" + String (soundEnd (out)) + ")");

        // check the pitch really went up an octave (slice 1 is 220 Hz)
        auto pitchOf = [] (const AudioBuffer<float>& b, int start, int num)
        {
            int best = 0; double bestV = -1.0;
            for (int lag = 40; lag < 400; ++lag)
            {
                double a = 0.0;
                for (int i = start; i < start + num; ++i) a += b.getSample (0, i) * b.getSample (0, i + lag);
                if (a > bestV) { bestV = a; best = lag; }
            }
            return SR / best;
        };
        const double hz = pitchOf (out, 4000, 8000);
        CHECK (std::abs (hz - 440.0) < 8.0, "+12 with warp sounds an octave higher (" + String (hz, 1) + " Hz, want 440)");
        auto plain = render (p, 60000, { { 0, MidiMessage::noteOn (1, 37, (uint8) 100) } });
        CHECK (rms (out, 2000, 8000) > rms (plain, 2000, 8000) * 0.6f, "warped chop keeps its loudness");

        s.pitch = 0; s.speed = 0.5f; p.setSliceSettings (0, s);
        p.waitForWarp (10000);
        out = render (p, 80000, { { 0, MidiMessage::noteOn (1, 36, (uint8) 100) } });
        CHECK (std::abs (soundEnd (out) - hitSpacing * 2) < 3000, "1/2x speed lasts twice as long (" + String (soundEnd (out)) + ")");

        s.speed = 2.0f; p.setSliceSettings (0, s);
        p.waitForWarp (10000);
        out = render (p, 60000, { { 0, MidiMessage::noteOn (1, 36, (uint8) 100) } });
        CHECK (std::abs (soundEnd (out) - hitSpacing / 2) < 2000, "2x speed lasts half as long (" + String (soundEnd (out)) + ")");

        auto t = p.getSliceSettings (5); t.speed = 2.0f; t.warp = false; p.setSliceSettings (5, t);
        CHECK (p.getSliceSettings (5).warp, "choosing a speed turns warp on");

        // short slices still render
        p.addMarker (6 * hitSpacing + 600);
        auto sh = p.getSliceSettings (6); sh.warp = true; sh.pitch = 3; p.setSliceSettings (6, sh);
        p.waitForWarp (10000);
        CHECK (p.isWarpReady (6), "very short slices can be warped too");
    }

    std::cout << "\nGenerator\n";
    {
        Random rng (42);
        std::vector<GenMode> modes (8, GenMode::normal);
        GeneratorSettings g;
        g.numSteps = 16; g.stepsPerBeat = 4; g.density = 0.6f; g.feel = 0.5f;

        auto share = [&] (Style st, std::function<bool (int)> isTarget)
        {
            g.style = st;
            int hit = 0, total = 0;
            for (int k = 0; k < 300; ++k)
                for (int i = 0; auto& s : Generator::generate (g, {}, modes, rng))
                {
                    if (s.slice >= 0) { ++total; hit += isTarget (i) ? 1 : 0; }
                    ++i;
                }
            return hit / (double) std::max (1, total);
        };
        const double edm = share (Style::edm, [] (int i) { return i % 8 == 0 || i % 8 == 3 || i % 8 == 6; });
        CHECK (edm > 0.65, "EDM style follows the 3-3-2 rhythm (" + String (roundToInt (edm * 100)) + "% of chops)");
        const double techno = share (Style::techno, [] (int i) { return i % 3 == 0; });
        CHECK (techno > 0.65, "Techno style follows groups of 3 (" + String (roundToInt (techno * 100)) + "%)");
        const double house = share (Style::house, [] (int i) { return i % 4 == 2; });
        const double freeOff = share (Style::freeStyle, [] (int i) { return i % 4 == 2; });
        CHECK (house > 0.35 && house > freeOff, "House style favours the offbeat (" + String (roundToInt (house * 100)) + "%)");

        g.style = Style::freeStyle;
        g.feel = 0.0f;
        const double straight = share (Style::freeStyle, [] (int i) { return i % 4 == 0; });
        g.feel = 1.0f;
        const double synco = share (Style::freeStyle, [] (int i) { return i % 4 == 0; });
        CHECK (straight > synco * 1.8, "Feel moves chops off the beat (" + String (roundToInt (straight * 100)) + "% -> " + String (roundToInt (synco * 100)) + "% on beats)");

        g.feel = 0.5f; g.length = 0.0f;
        int longOnes = 0;
        for (int k = 0; k < 100; ++k) for (auto& s : Generator::generate (g, {}, modes, rng)) longOnes += s.slice >= 0 && s.length > 1;
        g.length = 1.0f;
        int longOnes2 = 0;
        for (int k = 0; k < 100; ++k) for (auto& s : Generator::generate (g, {}, modes, rng)) longOnes2 += s.slice >= 0 && s.length > 1;
        CHECK (longOnes < longOnes2 / 5, "Length knob goes from short stabs to held chops");

        g.length = 0.0f; g.repeat = 1.0f;
        bool allSame = true;
        for (int k = 0; k < 20; ++k)
        {
            int first = -1;
            for (auto& s : Generator::generate (g, {}, modes, rng))
                if (s.slice >= 0) { if (first < 0) first = s.slice; else if (s.slice != first) allSame = false; }
        }
        CHECK (allSame, "Repeat at 100% reuses the same slice");

        g.repeat = 0.3f; g.density = 0.8f;
        std::vector<GenMode> m2 (8, GenMode::normal);
        m2[2] = GenMode::never; m2[5] = GenMode::always;
        bool neverOk = true, alwaysOk = true;
        for (int k = 0; k < 200; ++k)
        {
            auto pat = Generator::generate (g, {}, m2, rng);
            bool has5 = false;
            for (auto& s : pat) { if (s.slice == 2) neverOk = false; if (s.slice == 5) has5 = true; }
            alwaysOk = alwaysOk && has5;
        }
        CHECK (neverOk, "'Never use' slices never appear");
        CHECK (alwaysOk, "'Always use' slices always appear");

        Pattern locked ((size_t) 16);
        locked[0] = { 3, 2, true };
        locked[9] = { 6, 1, true };
        bool kept = true;
        for (int k = 0; k < 100; ++k)
        {
            auto pat = Generator::generate (g, locked, modes, rng);
            kept = kept && pat[0].slice == 3 && pat[0].length == 2 && pat[0].locked && pat[1].slice < 0 && pat[9].slice == 6;
            for (int i = 0; i < 16; ++i)
                if (pat[(size_t) i].slice >= 0 && i != 0 && i != 9)
                    kept = kept && ! (i < 9 && i + pat[(size_t) i].length > 9);
        }
        CHECK (kept, "locked chops stay put and nothing overlaps them");

        g.stepsPerBeat = 2; g.numSteps = 8; g.style = Style::house;
        auto p8 = Generator::generate (g, {}, modes, rng);
        g.stepsPerBeat = 8; g.numSteps = 32 * 4;
        auto p32 = Generator::generate (g, {}, modes, rng);
        CHECK (p8.size() == 8 && p32.size() == 128, "1/8 and 1/32 grids work with styles");
    }

    std::cout << "\nPattern editing\n";
    {
        Pattern p ((size_t) 16);
        CHECK (Generator::add (p, 0, 8), "add a chop");
        CHECK (Generator::setLength (p, 0, 2), "make it 2 steps long");
        CHECK (Generator::add (p, 4, 7) && ! Generator::add (p, 1, 3), "can't add on top of a held chop");
        CHECK (Generator::move (p, 0, 6) && p[6].slice == 8 && p[0].slice < 0, "move a chop to another step");
        CHECK (! Generator::move (p, 6, 3), "can't move onto another chop");
        CHECK (! Generator::setLength (p, 4, 3), "can't stretch into the next chop");
        Generator::replaceAll (p, 8, 0);
        CHECK (p[6].slice == 0, "replace all 9 with 1");
        CHECK (Generator::noteAt (p, 7) == 6 && Generator::noteAt (p, 8) < 0, "held steps belong to their chop");
        Generator::remove (p, 6);
        CHECK (p[6].slice < 0, "delete a chop");
    }

    std::cout << "\nGenerator in time with the host\n";
    {
        PitchSlicerProcessor p;
        p.prepareToPlay (SR, 512);
        p.loadBuffer (sampleBuf, SR, "test");
        p.editPattern ([] (Pattern& pat) { for (int i : { 0, 4, 8, 12 }) Generator::add (pat, i, 0); Generator::add (pat, 6, 1); return true; });
        FakePlayHead ph;
        p.setPlayHead (&ph);
        setParam (p, "genPlay", 1);
        p.triggerCount = 0;
        render (p, (int) (SR * 2.0) - 600, {}, &ph); // one bar at 120 BPM, minus a bit
        CHECK (p.triggerCount.load() == 5, "plays the pattern's 5 chops in one bar (" + String (p.triggerCount.load()) + ")");

        ph.playing = false;
        render (p, 4096, {}, &ph);
        const int after = p.triggerCount.load();
        render (p, 44100, {}, &ph);
        CHECK (p.triggerCount.load() == after, "stops when Ableton stops");

        // swing delays the odd steps
        PitchSlicerProcessor q;
        q.prepareToPlay (SR, 512);
        q.loadBuffer (sampleBuf, SR, "test");
        q.editPattern ([] (Pattern& pat) { Generator::add (pat, 1, 0); return true; });
        FakePlayHead ph2;
        q.setPlayHead (&ph2);
        setParam (q, "genPlay", 1);
        setParam (q, "swing", 1.0f);
        auto out = render (q, 20000, {}, &ph2);
        int first = -1;
        for (int i = 0; i < out.getNumSamples() && first < 0; ++i) if (std::abs (out.getSample (0, i)) > 0.001f) first = i;
        const int expected = (int) (SR * 0.125 * 1.5); // step 2 of 1/16 at 120 BPM, pushed half a step
        CHECK (std::abs (first - expected) < 300, "swing pushes offbeat steps later (" + String (first) + " vs " + String (expected) + ")");
    }

    std::cout << "\nDragged MIDI sounds like the generator\n";
    {
        auto setup = [&] (PitchSlicerProcessor& p)
        {
            p.prepareToPlay (SR, 512);
            p.loadBuffer (sampleBuf, SR, "test");
            p.editPattern ([] (Pattern& pat)
            {
                Generator::add (pat, 0, 0); Generator::add (pat, 3, 2); Generator::setLength (pat, 3, 2);
                Generator::add (pat, 6, 1); Generator::add (pat, 11, 4); Generator::add (pat, 14, 3);
                return true;
            });
        };
        const int barLen = (int) (SR * 2.0);

        PitchSlicerProcessor gen;
        setup (gen);
        FakePlayHead ph;
        gen.setPlayHead (&ph);
        setParam (gen, "genPlay", 1);
        auto a = render (gen, barLen, {}, &ph);

        PitchSlicerProcessor clip;
        setup (clip);
        auto midiFile = File::getSpecialLocation (File::tempDirectory).getChildFile ("ps_compare.mid");
        clip.writeMidiFile (midiFile);
        MidiFile mf;
        FileInputStream in (midiFile);
        mf.readFrom (in);
        std::vector<std::pair<int, MidiMessage>> events;
        for (auto* e : *mf.getTrack (0))
            if (e->message.isNoteOnOrOff())
                events.push_back ({ (int) std::lround (e->message.getTimeStamp() * SR * 0.5 / 960.0), e->message });
        auto b = render (clip, barLen, events);

        double diff = 0.0, total = 0.0;
        for (int i = 0; i < barLen; ++i)
        {
            const double d = a.getSample (0, i) - b.getSample (0, i);
            diff += d * d;
            total += (double) a.getSample (0, i) * a.getSample (0, i);
        }
        const double ratio = std::sqrt (diff / std::max (1e-12, total));
        CHECK (total > 1.0 && ratio < 0.05, "same chops, same lengths, same timing (difference " + String (ratio * 100.0, 2) + "%)");
    }

    std::cout << "\nMIDI drag-out and saving\n";
    {
        PitchSlicerProcessor p;
        p.prepareToPlay (SR, 512);
        CHECK (p.loadFile (wavFile), "load");
        setParam (p, "swing", 0.0f);
        p.generate();
        p.editPattern ([] (Pattern& pat) { pat.assign (16, Step()); Generator::add (pat, 0, 2); Generator::setLength (pat, 0, 3); Generator::add (pat, 5, 4); return true; });
        auto mid = File::getSpecialLocation (File::tempDirectory).getChildFile ("ps_test.mid");
        CHECK (p.writeMidiFile (mid), "writes a MIDI file");
        MidiFile mf;
        FileInputStream in (mid);
        CHECK (mf.readFrom (in), "MIDI file reads back");
        int notes = 0, firstNote = -1;
        double firstLen = 0;
        if (auto* tr = mf.getTrack (0))
            for (auto* e : *tr)
                if (e->message.isNoteOn())
                {
                    if (notes == 0) { firstNote = e->message.getNoteNumber(); firstLen = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() - e->message.getTimeStamp() : 0; }
                    ++notes;
                }
        CHECK (notes == 2 && firstNote == 38, "MIDI has the 2 chops on the right keys (slice 3 = D1)");
        CHECK (std::abs (firstLen - 3 * 240) < 5, "MIDI note lengths match the chops");

        auto s = p.getSliceSettings (2);
        s.pitch = -3; s.warp = true; s.speed = 0.5f; s.reverse = true; s.fadeOutMs = 250; s.mode = GenMode::always;
        p.setSliceSettings (2, s);
        p.moveMarker (2, 2 * hitSpacing + 900);
        setParam (p, "style", 3);
        p.toggleLock (5);
        MemoryBlock state;
        p.getStateInformation (state);

        PitchSlicerProcessor q;
        q.prepareToPlay (SR, 512);
        q.setStateInformation (state.getData(), (int) state.getSize());
        flushMessages (100);
        auto t = q.getSliceSettings (2);
        CHECK (q.getSample() != nullptr, "reopening the project reloads the sample");
        CHECK (q.getSlicePoints() == p.getSlicePoints(), "hand-moved markers are kept");
        CHECK (t.pitch == -3 && t.warp && t.speed == 0.5f && t.reverse && t.fadeOutMs == 250 && t.mode == GenMode::always, "slice settings are kept");
        auto qp = q.getPattern();
        CHECK (qp[0].slice == 2 && qp[0].length == 3 && qp[5].slice == 4 && qp[5].locked, "the pattern and its locks are kept");
        CHECK ((int) q.params.getRawParameterValue ("style")->load() == 3, "style is kept");
    }

    std::cout << "\nWindow\n";
    {
        PitchSlicerProcessor p;
        p.prepareToPlay (SR, 512);
        p.loadFile (wavFile);
        setParam (p, "sliceMode", 0);
        auto s = p.getSliceSettings (2); s.pitch = 2; s.warp = true; p.setSliceSettings (2, s);
        auto s5 = p.getSliceSettings (5); s5.reverse = true; s5.pitch = -1; p.setSliceSettings (5, s5);
        p.selectedSlice = 2;
        p.generate();
        p.editPattern ([] (Pattern& pat) { if (pat[0].slice < 0) Generator::add (pat, 0, 0); pat[0].locked = true; return true; });
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        CHECK (ed != nullptr, "editor opens");
        for (auto* c : ed->getChildren())
            if (auto* g = dynamic_cast<PatternGrid*> (c))
                g->select (0);
        flushMessages (300);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto outDir = File::getSpecialLocation (File::tempDirectory).getChildFile ("pitchslicer_test_out");
        outDir.createDirectory();
        auto png = outDir.getChildFile ("editor.png");
        png.deleteFile();
        PNGImageFormat fmt;
        FileOutputStream os (png);
        CHECK (fmt.writeImageToStream (img, os), "screenshot saved to " + png.getFullPathName());
    }

    std::cout << "\n" << passes << " passed, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
