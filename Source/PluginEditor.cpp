#include "PluginEditor.h"

using namespace juce;

namespace
{
const int W = 1000, H = 720;

void styleLabel (Label& l, const String& text, Justification j = Justification::centredLeft)
{
    l.setText (text, dontSendNotification);
    l.setFont (FontOptions (12.0f));
    l.setColour (Label::textColourId, Theme::dim);
    l.setJustificationType (j);
    l.setInterceptsMouseClicks (false, false);
}

void toggleStyle (TextButton& b)
{
    b.setClickingTogglesState (false);
}
}

PitchSlicerEditor::PitchSlicerEditor (PitchSlicerProcessor& p)
    : AudioProcessorEditor (p), proc (p), waveform (p), grid (p), dragZone (p)
{
    setLookAndFeel (&lnf);
    setSize (W, H);

    // ---- top bar ----
    addAndMakeVisible (loadButton);
    loadButton.onClick = [this] { loadWithChooser(); };

    setupCombo (sliceModeBox, "sliceMode", sliceModeAtt);
    setupCombo (keyModeBox, "keyMode", keyModeAtt);
    keyModeBox.setTooltip ("Follow MIDI: a chop stops when its note ends, like the generator. Full slice: every chop plays to the end of its slice.");

    sensSlider.setSliderStyle (Slider::LinearHorizontal);
    sensSlider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (sensSlider);
    sensAtt = std::make_unique<SliderAttachment> (proc.params, "sensitivity", sensSlider);
    styleLabel (sensLabel, "Sensitivity");
    addAndMakeVisible (sensLabel);

    chokeButton.setClickingTogglesState (true);
    addAndMakeVisible (chokeButton);
    chokeAtt = std::make_unique<ButtonAttachment> (proc.params, "choke", chokeButton);
    chokeButton.setTooltip ("Only one chop plays at a time");

    setupKnob (volumeSlider, volumeLabel, "Volume", "volume", volumeAtt);
    volumeSlider.setDoubleClickReturnValue (true, 0.0);

    addAndMakeVisible (waveform);
    waveform.onSelectionChanged = [this] { refreshSlicePanel(); grid.repaint(); };

    // ---- slice panel ----
    addAndMakeVisible (copyAllButton);
    copyAllButton.setTooltip ("Copy this slice's gain and fades to every slice");
    copyAllButton.onClick = [this] { proc.copySettingsToAll (proc.selectedSlice.load()); };

    setupSliceSlider (pitchSlider, pitchLabel, "Pitch", -24, 24, 1, {});
    pitchSlider.getProperties().set ("bipolar", true);
    pitchSlider.textFromValueFunction = [] (double v) { const int i = roundToInt (v); return (i > 0 ? "+" : "") + String (i) + " st"; };
    pitchSlider.onValueChange = [this] { applySliceEdit ([this] (SliceSettings& s) { s.pitch = roundToInt (pitchSlider.getValue()); }); };

    setupSliceSlider (gainSlider, gainLabel, "Gain", -24, 12, 0.5, " dB");
    gainSlider.getProperties().set ("bipolar", true);
    gainSlider.onValueChange = [this] { applySliceEdit ([this] (SliceSettings& s) { s.gainDb = (float) gainSlider.getValue(); }); };

    setupSliceSlider (fadeInSlider, fadeInLabel, "Fade in", 0, 500, 1, " ms");
    fadeInSlider.setSkewFactorFromMidPoint (60.0);
    fadeInSlider.onValueChange = [this] { applySliceEdit ([this] (SliceSettings& s) { s.fadeInMs = (float) fadeInSlider.getValue(); }); };

    setupSliceSlider (fadeOutSlider, fadeOutLabel, "Fade out", 0, 1000, 1, " ms");
    fadeOutSlider.setSkewFactorFromMidPoint (120.0);
    fadeOutSlider.onValueChange = [this] { applySliceEdit ([this] (SliceSettings& s) { s.fadeOutMs = (float) fadeOutSlider.getValue(); }); };

    pitchSlider.setDoubleClickReturnValue (true, 0.0);
    gainSlider.setDoubleClickReturnValue (true, 0.0);
    fadeInSlider.setDoubleClickReturnValue (true, 2.0);
    fadeOutSlider.setDoubleClickReturnValue (true, 10.0);

    for (auto* b : { &reverseButton, &warpButton, &halfButton, &normalSpeedButton, &doubleButton, &modeNormal, &modeNever, &modeAlways })
    {
        toggleStyle (*b);
        addAndMakeVisible (*b);
    }
    reverseButton.onClick = [this] { applySliceEdit ([] (SliceSettings& s) { s.reverse = ! s.reverse; }); };
    warpButton.setTooltip ("Change pitch without changing speed");
    warpButton.onClick = [this] { applySliceEdit ([] (SliceSettings& s) { s.warp = ! s.warp; if (! s.warp) s.speed = 1.0f; }); };
    halfButton.onClick = [this] { applySliceEdit ([] (SliceSettings& s) { s.speed = 0.5f; s.warp = true; }); };
    normalSpeedButton.onClick = [this] { applySliceEdit ([] (SliceSettings& s) { s.speed = 1.0f; }); };
    doubleButton.onClick = [this] { applySliceEdit ([] (SliceSettings& s) { s.speed = 2.0f; s.warp = true; }); };
    modeNormal.onClick = [this] { applySliceEdit ([] (SliceSettings& s) { s.mode = GenMode::normal; }); };
    modeNever.onClick = [this] { applySliceEdit ([] (SliceSettings& s) { s.mode = GenMode::never; }); };
    modeAlways.onClick = [this] { applySliceEdit ([] (SliceSettings& s) { s.mode = GenMode::always; }); };

    // ---- generator panel ----
    playButton.setClickingTogglesState (true);
    addAndMakeVisible (playButton);
    playAtt = std::make_unique<ButtonAttachment> (proc.params, "genPlay", playButton);
    playButton.setTooltip ("Play the pattern in time with Ableton");

    for (auto* b : { &backButton, &forwardButton, &generateButton })
        addAndMakeVisible (*b);
    generateButton.getProperties().set ("primary", true);
    backButton.setTooltip ("Previous pattern");
    forwardButton.setTooltip ("Next pattern");
    backButton.onClick = [this] { proc.historyBack(); };
    forwardButton.onClick = [this] { proc.historyForward(); };
    generateButton.onClick = [this] { proc.generate(); };
    styleLabel (historyLabel, "1/1", Justification::centred);
    historyLabel.setColour (Label::textColourId, Theme::text);
    addAndMakeVisible (historyLabel);

    auto* styleParam = dynamic_cast<AudioParameterChoice*> (proc.params.getParameter ("style"));
    for (int i = 0; i < styleParam->choices.size(); ++i)
    {
        auto* b = styleButtons.add (new TextButton (styleParam->choices[i]));
        addAndMakeVisible (b);
        b->onClick = [this, i, styleParam]
        {
            styleParam->setValueNotifyingHost (styleParam->convertTo0to1 ((float) i));
            const float sw = Generator::defaultSwing ((Style) i);
            if (sw >= 0.0f)
                if (auto* swing = proc.params.getParameter ("swing"))
                    swing->setValueNotifyingHost (sw);
            proc.generate();
        };
    }

    setupCombo (barsBox, "bars", barsAtt);
    setupCombo (stepBox, "stepDiv", stepAtt);
    setupKnob (densityKnob, densityLabel, "Density", "density", densityAtt);
    setupKnob (feelKnob, feelLabel, "Feel", "feel", feelAtt);
    setupKnob (lengthKnob, lengthLabel, "Length", "length", lengthAtt);
    setupKnob (repeatKnob, repeatLabel, "Repeat", "repeat", repeatAtt);
    setupKnob (swingKnob, swingLabel, "Swing", "swing", swingAtt);
    feelKnob.setTooltip ("Left: straight, on the beat. Right: syncopated.");
    lengthKnob.setTooltip ("Left: short stabs. Right: longer held chops.");
    repeatKnob.setTooltip ("How often a chop repeats the previous slice");

    addAndMakeVisible (grid);
    grid.onSelectionChanged = [this] { refreshChopBar(); refreshSlicePanel(); waveform.repaint(); };

    // chop toolbar
    styleLabel (chopLabel, "Chop");
    styleLabel (chopSliceLabel, "-", Justification::centred);
    styleLabel (chopLenLabel, "-", Justification::centred);
    chopSliceLabel.setColour (Label::textColourId, Theme::text);
    chopLenLabel.setColour (Label::textColourId, Theme::text);
    for (auto* c : { &chopLabel, &chopSliceLabel, &chopLenLabel })
        addAndMakeVisible (*c);
    for (auto* b : { &chopPrev, &chopNext, &lenMinus, &lenPlus, &chopLock, &chopDelete })
        addAndMakeVisible (*b);
    chopPrev.onClick = [this] { grid.changeSlice (-1); };
    chopNext.onClick = [this] { grid.changeSlice (1); };
    lenMinus.onClick = [this] { grid.changeLength (-1); };
    lenPlus.onClick = [this] { grid.changeLength (1); };
    chopLock.onClick = [this] { grid.toggleLockSelected(); };
    chopDelete.onClick = [this] { grid.deleteSelected(); };
    chopLock.setTooltip ("Locked chops stay put when you press Generate");
    addAndMakeVisible (replaceBox);
    replaceBox.onChange = [this]
    {
        const int id = replaceBox.getSelectedId();
        if (id > 0) grid.replaceAllWith (id - 1);
        replaceBox.setSelectedId (0, dontSendNotification);
    };

    addAndMakeVisible (dragZone);

    refreshSlicePanel();
    refreshChopBar();
    startTimerHz (30);
}

PitchSlicerEditor::~PitchSlicerEditor()
{
    setLookAndFeel (nullptr);
}

void PitchSlicerEditor::setupCombo (ComboBox& box, const String& id, std::unique_ptr<ComboAttachment>& att)
{
    if (auto* c = dynamic_cast<AudioParameterChoice*> (proc.params.getParameter (id)))
        box.addItemList (c->choices, 1);
    addAndMakeVisible (box);
    att = std::make_unique<ComboAttachment> (proc.params, id, box);
}

void PitchSlicerEditor::setupKnob (Slider& s, Label& l, const String& name, const String& id, std::unique_ptr<SliderAttachment>& att)
{
    s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    s.setPopupDisplayEnabled (true, true, this);
    addAndMakeVisible (s);
    att = std::make_unique<SliderAttachment> (proc.params, id, s);
    styleLabel (l, name, Justification::centred);
    addAndMakeVisible (l);
}

void PitchSlicerEditor::setupSliceSlider (Slider& s, Label& l, const String& name, double min, double max, double step, const String& suffix)
{
    s.setSliderStyle (Slider::LinearHorizontal);
    s.setRange (min, max, step);
    s.setTextValueSuffix (suffix);
    s.setTextBoxStyle (Slider::TextBoxRight, false, 64, 20);
    s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    s.setColour (Slider::textBoxBackgroundColourId, Theme::control);
    addAndMakeVisible (s);
    styleLabel (l, name);
    addAndMakeVisible (l);
}

void PitchSlicerEditor::applySliceEdit (const std::function<void (SliceSettings&)>& edit)
{
    if (updating || proc.getNumSlices() == 0)
        return;
    const int i = proc.selectedSlice.load();
    auto s = proc.getSliceSettings (i);
    edit (s);
    proc.setSliceSettings (i, s);
    refreshSlicePanel();
    waveform.repaint();
}

void PitchSlicerEditor::refreshSlicePanel()
{
    const ScopedValueSetter<bool> svs (updating, true);
    const int n = proc.getNumSlices();
    const int i = jlimit (0, jmax (0, n - 1), proc.selectedSlice.load());
    const auto s = proc.getSliceSettings (i);
    const bool has = n > 0;

    pitchSlider.setValue (s.pitch, dontSendNotification);
    gainSlider.setValue (s.gainDb, dontSendNotification);
    fadeInSlider.setValue (s.fadeInMs, dontSendNotification);
    fadeOutSlider.setValue (s.fadeOutMs, dontSendNotification);
    reverseButton.setToggleState (s.reverse, dontSendNotification);
    warpButton.setToggleState (s.warp, dontSendNotification);
    halfButton.setToggleState (s.speed == 0.5f, dontSendNotification);
    normalSpeedButton.setToggleState (s.speed == 1.0f, dontSendNotification);
    doubleButton.setToggleState (s.speed == 2.0f, dontSendNotification);
    modeNormal.setToggleState (s.mode == GenMode::normal, dontSendNotification);
    modeNever.setToggleState (s.mode == GenMode::never, dontSendNotification);
    modeAlways.setToggleState (s.mode == GenMode::always, dontSendNotification);

    for (Component* c : std::initializer_list<Component*> { &pitchSlider, &gainSlider, &fadeInSlider, &fadeOutSlider, &reverseButton,
                                                            &warpButton, &halfButton, &normalSpeedButton, &doubleButton, &modeNormal,
                                                            &modeNever, &modeAlways, &copyAllButton })
        c->setEnabled (has);
    repaint (sliceArea);
}

void PitchSlicerEditor::refreshChopBar()
{
    const int sel = grid.getSelected();
    const bool has = sel >= 0;
    const auto p = proc.getPattern();
    const int n = proc.getNumSlices();

    for (Component* c : std::initializer_list<Component*> { &chopPrev, &chopNext, &lenMinus, &lenPlus, &chopLock, &chopDelete, &replaceBox })
        c->setEnabled (has);

    if (has)
    {
        const auto& st = p[(size_t) sel];
        chopLabel.setText ("Step " + String (sel + 1), dontSendNotification);
        chopSliceLabel.setText (String (st.slice + 1), dontSendNotification);
        chopSliceLabel.setColour (Label::textColourId, Theme::sliceColour (st.slice));
        chopLenLabel.setText (String (st.length), dontSendNotification);
        chopLock.setToggleState (st.locked, dontSendNotification);
        chopLock.setButtonText (st.locked ? "Locked" : "Lock");
        replaceBox.clear (dontSendNotification);
        for (int i = 0; i < n; ++i)
            if (i != st.slice)
                replaceBox.addItem ("Slice " + String (i + 1), i + 1);
        replaceBox.setTextWhenNothingSelected ("Replace all " + String (st.slice + 1) + "...");
    }
    else
    {
        chopLabel.setText ("Select a chop to edit it. Double-click an empty step to add one.", dontSendNotification);
        chopSliceLabel.setText ({}, dontSendNotification);
        chopLenLabel.setText ({}, dontSendNotification);
        chopLock.setToggleState (false, dontSendNotification);
        chopLock.setButtonText ("Lock");
        replaceBox.clear (dontSendNotification);
        replaceBox.setTextWhenNothingSelected ("Replace all with...");
    }
    for (Component* c : std::initializer_list<Component*> { &chopPrev, &chopNext, &lenMinus, &lenPlus, &chopLock, &chopDelete, &replaceBox,
                                                            &chopSliceLabel, &chopLenLabel })
        c->setVisible (has);
    resized();
}

void PitchSlicerEditor::timerCallback()
{
    const int lp = proc.lastPlayedKeySlice.exchange (-1);
    if (lp >= 0 && lp != proc.selectedSlice.load())
    {
        proc.selectedSlice = lp;
        refreshSlicePanel();
        waveform.repaint();
        grid.repaint();
    }

    const int v = proc.version.load();
    if (v != lastVersion)
    {
        lastVersion = v;
        refreshSlicePanel();
        refreshChopBar();
        historyLabel.setText (proc.historyText(), dontSendNotification);
        waveform.repaint();
        grid.repaint();
        repaint (topArea);
    }

    if (proc.selectedSlice.load() != lastSelected)
    {
        lastSelected = proc.selectedSlice.load();
        refreshSlicePanel();
    }

    const int step = proc.currentStep.load();
    if (step != lastStep)
    {
        lastStep = step;
        grid.repaint();
    }

    const int style = (int) proc.params.getRawParameterValue ("style")->load();
    for (int i = 0; i < styleButtons.size(); ++i)
        styleButtons[i]->setToggleState (i == style, dontSendNotification);

    const bool transients = proc.params.getRawParameterValue ("sliceMode")->load() < 0.5f;
    sensSlider.setVisible (transients);
    sensLabel.setVisible (transients);
}

//==============================================================================
void PitchSlicerEditor::paint (Graphics& g)
{
    g.fillAll (Theme::bg);

    g.setColour (Theme::accent);
    g.setFont (FontOptions (17.0f, Font::bold));
    g.drawText ("PITCHSLICER", topArea.withWidth (130), Justification::centredLeft);

    auto s = proc.getSample();
    g.setColour (loadError.isNotEmpty() ? Colour (0xffff6b6b) : Theme::dim);
    g.setFont (FontOptions (12.0f));
    const String name = loadError.isNotEmpty() ? loadError
                      : s != nullptr ? File (s->path).getFileName() + "   " + String (proc.getNumSlices()) + " slices"
                                     : String ("No sample loaded");
    g.drawText (name, Rectangle<int> (topArea.getX() + 205, topArea.getY(), 190, topArea.getHeight()), Justification::centredLeft, true);

    for (auto area : { sliceArea, genArea })
    {
        g.setColour (Theme::panel);
        g.fillRoundedRectangle (area.toFloat(), 8.0f);
    }

    // slice panel header
    const int n = proc.getNumSlices();
    const int i = proc.selectedSlice.load();
    auto header = sliceArea.reduced (14, 12).removeFromTop (24);
    g.setFont (FontOptions (15.0f, Font::bold));
    if (n > 0)
    {
        g.setColour (Theme::sliceColour (i));
        g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre ({ (float) header.getX() + 5.0f, (float) header.getCentreY() }));
        g.setColour (Theme::text);
        g.drawText ("Slice " + String (i + 1) + "  ·  " + MidiMessage::getMidiNoteName (PitchSlicerProcessor::baseNote + i, true, true, 3),
                    header.withTrimmedLeft (18), Justification::centredLeft);

        const auto st = proc.getSliceSettings (i);
        String info = st.warp ? "Warp on: pitch and speed are separate" : "Warp off: pitch also changes speed";
        if (st.warp && ! proc.isWarpReady (i)) info = "Rendering warp...";
        g.setColour (Theme::dim);
        g.setFont (FontOptions (12.0f));
        g.drawText (info, Rectangle<int> (sliceArea.getX() + 14, reverseButton.getBottom() + 4, sliceArea.getWidth() - 28, 18), Justification::centredLeft);
        g.drawText ("Generator", Rectangle<int> (sliceArea.getX() + 14, modeNormal.getY(), 80, modeNormal.getHeight()), Justification::centredLeft);
        g.drawText ("Speed", Rectangle<int> (warpButton.getRight() + 10, warpButton.getY(), 50, warpButton.getHeight()), Justification::centredLeft);
        g.drawText ("Keys: C1 plays slice 1, C#1 slice 2, and so on", Rectangle<int> (sliceArea.getX() + 14, sliceArea.getBottom() - 28, sliceArea.getWidth() - 28, 18), Justification::centredLeft);
    }
    else
    {
        g.setColour (Theme::dim);
        g.drawText ("Load a sample to start", header, Justification::centredLeft);
    }

    // generator panel labels
    auto gh = genArea.reduced (14, 12).removeFromTop (28);
    g.setColour (Theme::text);
    g.setFont (FontOptions (15.0f, Font::bold));
    g.drawText ("Generator", gh, Justification::centredLeft);
    g.setColour (Theme::dim);
    g.setFont (FontOptions (12.0f));
    if (! styleButtons.isEmpty())
        g.drawText ("Style", Rectangle<int> (genArea.getX() + 14, styleButtons[0]->getY(), 50, styleButtons[0]->getHeight()), Justification::centredLeft);
    g.drawText ("Bars", Rectangle<int> (genArea.getX() + 14, barsBox.getY(), 40, barsBox.getHeight()), Justification::centredLeft);
    g.drawText ("Step", Rectangle<int> (barsBox.getRight() + 12, stepBox.getY(), 40, stepBox.getHeight()), Justification::centredLeft);
    g.drawText ("Length", Rectangle<int> (lenMinus.getX() - 50, lenMinus.getY(), 46, lenMinus.getHeight()), Justification::centredRight);
}

void PitchSlicerEditor::paintOverChildren (Graphics& g)
{
    if (dropHover)
    {
        g.setColour (Theme::accent.withAlpha (0.12f));
        g.fillRect (getLocalBounds());
        g.setColour (Theme::accent);
        g.drawRect (getLocalBounds(), 3);
        g.setFont (FontOptions (20.0f, Font::bold));
        g.drawText ("Drop to load and slice", getLocalBounds(), Justification::centred);
    }
}

void PitchSlicerEditor::resized()
{
    auto r = getLocalBounds().reduced (14);

    // top bar
    topArea = r.removeFromTop (40);
    {
        auto t = topArea;
        t.removeFromLeft (130);
        loadButton.setBounds (t.removeFromLeft (64).reduced (0, 6));
        auto right = t.removeFromRight (570);
        auto vol = right.removeFromRight (46);
        volumeSlider.setBounds (vol.withTrimmedBottom (2).withSizeKeepingCentre (36, 36));
        volumeLabel.setBounds (right.removeFromRight (48));
        right.removeFromRight (8);
        keyModeBox.setBounds (right.removeFromRight (110).reduced (0, 7));
        right.removeFromRight (8);
        chokeButton.setBounds (right.removeFromRight (66).reduced (0, 6));
        right.removeFromRight (14);
        sensSlider.setBounds (right.removeFromRight (70).reduced (0, 6));
        sensLabel.setBounds (right.removeFromRight (70));
        right.removeFromRight (6);
        sliceModeBox.setBounds (right.removeFromRight (118).reduced (0, 7));
    }
    r.removeFromTop (8);

    waveform.setBounds (r.removeFromTop (210));
    r.removeFromTop (12);

    sliceArea = r.removeFromLeft (390);
    r.removeFromLeft (12);
    genArea = r;

    // slice panel
    {
        auto a = sliceArea.reduced (14, 12);
        auto header = a.removeFromTop (24);
        copyAllButton.setBounds (header.removeFromRight (96));
        a.removeFromTop (10);
        for (auto pair : { std::make_pair (&pitchLabel, &pitchSlider), std::make_pair (&gainLabel, &gainSlider),
                           std::make_pair (&fadeInLabel, &fadeInSlider), std::make_pair (&fadeOutLabel, &fadeOutSlider) })
        {
            auto row = a.removeFromTop (30);
            pair.first->setBounds (row.removeFromLeft (64));
            pair.second->setBounds (row);
            a.removeFromTop (4);
        }
        a.removeFromTop (8);
        auto row = a.removeFromTop (28);
        reverseButton.setBounds (row.removeFromLeft (76));
        row.removeFromLeft (6);
        warpButton.setBounds (row.removeFromLeft (60));
        row.removeFromLeft (56);
        halfButton.setBounds (row.removeFromLeft (48));
        row.removeFromLeft (4);
        normalSpeedButton.setBounds (row.removeFromLeft (40));
        row.removeFromLeft (4);
        doubleButton.setBounds (row.removeFromLeft (40));
        a.removeFromTop (30);
        row = a.removeFromTop (28);
        row.removeFromLeft (80);
        modeNormal.setBounds (row.removeFromLeft (76));
        row.removeFromLeft (4);
        modeNever.setBounds (row.removeFromLeft (88));
        row.removeFromLeft (4);
        modeAlways.setBounds (row.removeFromLeft (92));
    }

    // generator panel
    {
        auto a = genArea.reduced (14, 12);
        auto header = a.removeFromTop (28);
        header.removeFromLeft (100);
        generateButton.setBounds (header.removeFromRight (100));
        header.removeFromRight (8);
        forwardButton.setBounds (header.removeFromRight (30));
        historyLabel.setBounds (header.removeFromRight (50));
        backButton.setBounds (header.removeFromRight (30));
        header.removeFromRight (12);
        playButton.setBounds (header.removeFromRight (64));

        a.removeFromTop (10);
        auto row = a.removeFromTop (26);
        row.removeFromLeft (50);
        for (auto* b : styleButtons)
        {
            b->setBounds (row.removeFromLeft (84));
            row.removeFromLeft (4);
        }

        a.removeFromTop (8);
        row = a.removeFromTop (26);
        row.removeFromLeft (40);
        barsBox.setBounds (row.removeFromLeft (64));
        row.removeFromLeft (52);
        stepBox.setBounds (row.removeFromLeft (76));

        a.removeFromTop (6);
        auto knobs = a.removeFromTop (70);
        const int kw = knobs.getWidth() / 5;
        for (auto pair : { std::make_pair (&densityKnob, &densityLabel), std::make_pair (&feelKnob, &feelLabel),
                           std::make_pair (&lengthKnob, &lengthLabel), std::make_pair (&repeatKnob, &repeatLabel),
                           std::make_pair (&swingKnob, &swingLabel) })
        {
            auto k = knobs.removeFromLeft (kw);
            pair.second->setBounds (k.removeFromBottom (16));
            pair.first->setBounds (k.withSizeKeepingCentre (52, 52));
        }

        auto drag = a.removeFromBottom (34);
        dragZone.setBounds (drag);
        a.removeFromBottom (8);
        a.removeFromTop (8);
        const int rows = (proc.numSteps() + 15) / 16;
        const int rowH = jlimit (12, 38, (a.getHeight() - 40) / jmax (1, rows));
        grid.setBounds (a.removeFromTop (rows * rowH));
        a.removeFromTop (8);
        auto bar = a.removeFromTop (28);
        if (grid.getSelected() >= 0)
        {
            chopLabel.setBounds (bar.removeFromLeft (56));
            chopPrev.setBounds (bar.removeFromLeft (26));
            chopSliceLabel.setBounds (bar.removeFromLeft (30));
            chopNext.setBounds (bar.removeFromLeft (26));
            bar.removeFromLeft (54);
            lenMinus.setBounds (bar.removeFromLeft (26));
            chopLenLabel.setBounds (bar.removeFromLeft (24));
            lenPlus.setBounds (bar.removeFromLeft (26));
            bar.removeFromLeft (10);
            chopLock.setBounds (bar.removeFromLeft (66));
            bar.removeFromLeft (4);
            chopDelete.setBounds (bar.removeFromLeft (62));
            bar.removeFromLeft (8);
            replaceBox.setBounds (bar);
        }
        else
        {
            chopLabel.setBounds (bar);
        }
    }
}

//==============================================================================
bool PitchSlicerEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files)
        if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;m4a;caf"))
            return true;
    return false;
}

void PitchSlicerEditor::filesDropped (const StringArray& files, int, int)
{
    dropHover = false;
    for (auto& f : files)
        if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;m4a;caf"))
        {
            loadDropped (File (f));
            break;
        }
    repaint();
}

void PitchSlicerEditor::loadDropped (const File& f)
{
    loadError = proc.loadFile (f) ? String() : "Couldn't read " + f.getFileName();
    proc.selectedSlice = 0;
    refreshSlicePanel();
    repaint();
}

void PitchSlicerEditor::loadWithChooser()
{
    chooser = std::make_unique<FileChooser> ("Load a sample", File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.caf");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f.existsAsFile())
                                  loadDropped (f);
                          });
}
