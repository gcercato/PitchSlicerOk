#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>
#include <atomic>
#include <array>
#include <functional>
#include "Slicer.h"
#include "Generator.h"

struct SampleData
{
    juce::AudioBuffer<float> audio;
    double rate = 44100.0;
    juce::String path;
    int id = 0;                    // changes every time a new sample is loaded
    Slicer::OnsetData onsets;
    std::vector<float> peaks;      // min/max pairs per peakBlock samples, for drawing
    static constexpr int peakBlock = 256;
};

struct SliceSettings
{
    int pitch = 0;           // semitones, -24..+24
    float gainDb = 0.0f;     // -24..+12
    bool reverse = false;
    bool warp = false;       // pitch without changing speed
    float speed = 1.0f;      // 0.5, 1 or 2 (only with warp)
    float fadeInMs = 2.0f;   // 0..500
    float fadeOutMs = 10.0f; // 0..1000
    GenMode mode = GenMode::normal;
};

struct RenderedSlice
{
    juce::AudioBuffer<float> audio;
    int sampleId = 0, start = 0, end = 0, pitch = 0;
    float speed = 1.0f;
};

class PitchSlicerProcessor : public juce::AudioProcessor,
                             private juce::AudioProcessorValueTreeState::Listener,
                             private juce::AsyncUpdater,
                             private juce::Timer,
                             private juce::Thread
{
public:
    static constexpr int baseNote = 36; // C1 in Ableton's naming
    static constexpr int maxVoices = 32;

    PitchSlicerProcessor();
    ~PitchSlicerProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "PitchSlicer"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- used by the editor (message thread) ----
    juce::AudioProcessorValueTreeState params;

    bool loadFile (const juce::File& file);
    void loadBuffer (const juce::AudioBuffer<float>& audio, double rate, const juce::String& path);
    std::shared_ptr<const SampleData> getSample() const;

    std::vector<int> getSlicePoints() const;
    int getNumSlices() const;
    void addMarker (int samplePos);
    void moveMarker (int index, int samplePos);
    void removeMarker (int index);
    void reslice();

    SliceSettings getSliceSettings (int slice) const;
    void setSliceSettings (int slice, const SliceSettings& s);
    void copySettingsToAll (int fromSlice);

    void generate();
    void historyBack();
    void historyForward();
    juce::String historyText() const;
    Pattern getPattern() const;
    void toggleLock (int step);
    // Applies an edit to the current pattern; the function returns false if nothing changed.
    bool editPattern (const std::function<bool (Pattern&)>& edit);
    bool writeMidiFile (const juce::File& file) const;
    int stepsPerBeat() const;
    int numSteps() const;

    void previewSlice (int slice) { previewRequest.store (slice); }
    bool isWarpReady (int slice) const;

    std::atomic<int> currentStep { -1 };
    std::atomic<int> selectedSlice { 0 };
    std::atomic<int> lastPlayedKeySlice { -1 };
    std::atomic<int> version { 0 }; // bumped whenever slices, settings or patterns change

    // for tests
    void waitForWarp (int timeoutMs);
    int activeVoiceCount() const { int n = 0; for (auto& v : voices) n += v.active ? 1 : 0; return n; }
    std::atomic<int> triggerCount { 0 };

private:
    struct Voice
    {
        bool active = false;
        std::shared_ptr<const SampleData> sample;
        std::shared_ptr<const RenderedSlice> rendered;
        const juce::AudioBuffer<float>* src = nullptr;
        double pos = 0.0, inc = 1.0;
        int start = 0, end = 0;
        float gain = 1.0f;
        int age = 0, fadeInLen = 0, fadeOutLen = 0;
        bool releasing = false;
        int relLen = 1, relLeft = 0;
        int untilRelease = -1;
        int note = -1;
        bool fromGenerator = false;

        void startRelease (int lenSamples)
        {
            lenSamples = std::max (1, lenSamples);
            if (releasing && relLeft <= lenSamples)
                return;
            releasing = true;
            relLen = lenSamples;
            relLeft = lenSamples;
        }
    };

    struct Event
    {
        int offset = 0;
        enum Type { noteOn, noteOff, genOn } type = noteOn;
        int value = 0; // note or slice
        float velocity = 1.0f;
        int lengthSamples = -1;
    };

    void parameterChanged (const juce::String& id, float newValue) override;
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void run() override; // warp rendering thread

    void trigger (int slice, float velocity, int note, bool fromGenerator, int lengthSamples);
    void renderVoices (juce::AudioBuffer<float>& out, int start, int num);
    void releaseGeneratorVoices();
    void changed();
    void syncPatternSize();
    void retire (std::shared_ptr<const void> p);
    std::vector<GenMode> sliceModes() const;
    GeneratorSettings generatorSettings() const;

    mutable juce::SpinLock lock; // guards everything below up to `voices`
    std::shared_ptr<const SampleData> sample;
    std::vector<int> slicePoints;
    std::array<SliceSettings, Slicer::maxSlices> sliceSettings;
    std::array<std::shared_ptr<const RenderedSlice>, Slicer::maxSlices> rendered;
    std::vector<Pattern> history;
    int historyIndex = 0;

    juce::CriticalSection trashLock;
    std::vector<std::shared_ptr<const void>> trash; // freed off the audio thread
    juce::WaitableEvent warpWake;
    std::atomic<bool> warpBusy { false };

    std::array<Voice, maxVoices> voices;
    std::vector<Event> events;
    double hostRate = 44100.0;
    double internalPpq = 0.0;
    bool wasPlaying = false;
    std::atomic<int> previewRequest { -1 };
    juce::Random rng;
    int nextSampleId = 1;

    int lastSliceMode = -1;
    float lastSensitivity = -1.0f;
    int lastNumSteps = -1;

    juce::AudioFormatManager formats;

    std::atomic<float>* pVolume = nullptr;
    std::atomic<float>* pChoke = nullptr;
    std::atomic<float>* pKeyMode = nullptr;
    std::atomic<float>* pGenPlay = nullptr;
    std::atomic<float>* pSwing = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchSlicerProcessor)
};
