#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "LookAndFeel.h"
#include "WaveformView.h"
#include "PatternGrid.h"

class PitchSlicerEditor : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          private juce::Timer
{
public:
    explicit PitchSlicerEditor (PitchSlicerProcessor&);
    ~PitchSlicerEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropHover = false; repaint(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void refreshSlicePanel();
    void refreshChopBar();
    void applySliceEdit (const std::function<void (SliceSettings&)>& edit);
    void loadWithChooser();
    void loadDropped (const juce::File& f);
    void setupCombo (juce::ComboBox& box, const juce::String& paramId, std::unique_ptr<ComboAttachment>& att);
    void setupKnob (juce::Slider& s, juce::Label& l, const juce::String& name, const juce::String& paramId, std::unique_ptr<SliderAttachment>& att);
    void setupSliceSlider (juce::Slider& s, juce::Label& l, const juce::String& name, double min, double max, double step, const juce::String& suffix);

    PitchSlicerProcessor& proc;
    PitchSlicerLookAndFeel lnf;

    // top bar
    juce::TextButton loadButton { "Load" };
    juce::ComboBox sliceModeBox, keyModeBox;
    juce::Slider sensSlider, volumeSlider;
    juce::Label sensLabel, volumeLabel;
    juce::TextButton chokeButton { "Choke" };
    std::unique_ptr<ComboAttachment> sliceModeAtt, keyModeAtt;
    std::unique_ptr<SliderAttachment> sensAtt, volumeAtt;
    std::unique_ptr<ButtonAttachment> chokeAtt;

    WaveformView waveform;

    // slice panel
    juce::TextButton copyAllButton { "Copy to all" };
    juce::Slider pitchSlider, gainSlider, fadeInSlider, fadeOutSlider;
    juce::Label pitchLabel, gainLabel, fadeInLabel, fadeOutLabel;
    juce::TextButton reverseButton { "Reverse" }, warpButton { "Warp" };
    juce::TextButton halfButton { "1/2x" }, normalSpeedButton { "1x" }, doubleButton { "2x" };
    juce::TextButton modeNormal { "Normal" }, modeNever { "Never use" }, modeAlways { "Always use" };

    // generator panel
    juce::TextButton playButton { "Play" }, backButton { "<" }, forwardButton { ">" }, generateButton { "Generate" };
    juce::Label historyLabel;
    juce::OwnedArray<juce::TextButton> styleButtons;
    juce::ComboBox barsBox, stepBox;
    std::unique_ptr<ComboAttachment> barsAtt, stepAtt;
    std::unique_ptr<ButtonAttachment> playAtt;
    juce::Slider densityKnob, feelKnob, lengthKnob, repeatKnob, swingKnob;
    juce::Label densityLabel, feelLabel, lengthLabel, repeatLabel, swingLabel;
    std::unique_ptr<SliderAttachment> densityAtt, feelAtt, lengthAtt, repeatAtt, swingAtt;
    PatternGrid grid;
    juce::TextButton chopPrev { "<" }, chopNext { ">" }, lenMinus { "-" }, lenPlus { "+" };
    juce::TextButton chopLock { "Lock" }, chopDelete { "Delete" };
    juce::ComboBox replaceBox;
    juce::Label chopLabel, chopSliceLabel, chopLenLabel;
    DragZone dragZone;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> sliceArea, genArea, topArea;
    int lastVersion = -1, lastStep = -2, lastSelected = -1;
    bool updating = false, dropHover = false;
    juce::String loadError;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchSlicerEditor)
};
