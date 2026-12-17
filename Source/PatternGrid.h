#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

// The generator's pattern, 16 steps per row.
// Click a chop to select it, drag to move it, drag its tail to change length,
// double-click an empty step to add the selected slice, Alt-click to lock.
// Keys: Up/Down change slice, Left/Right move, Delete removes, L locks.
class PatternGrid : public juce::Component
{
public:
    explicit PatternGrid (PitchSlicerProcessor& p) : proc (p) { setWantsKeyboardFocus (true); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // used by the chop toolbar
    int getSelected();               // start step of the selected chop, or -1
    void changeSlice (int delta);
    void setSlice (int slice);
    void changeLength (int delta);
    void toggleLockSelected();
    void deleteSelected();
    void replaceAllWith (int slice);
    void select (int step);

    std::function<void()> onSelectionChanged;

private:
    PitchSlicerProcessor& proc;
    int selected = -1;
    enum class Drag { none, move, resize } drag = Drag::none;
    int downStep = -1, origStart = -1, curStart = -1;
    bool moved = false;

    juce::Rectangle<float> cellBounds (int step, int numSteps) const;
    int stepAt (juce::Point<float> p, int numSteps, bool clampToGrid) const;
    void notify();
};

// Drag this into Ableton to get the current pattern as a MIDI clip.
class DragZone : public juce::Component
{
public:
    explicit DragZone (PitchSlicerProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    PitchSlicerProcessor& proc;
    bool dragging = false;
};
