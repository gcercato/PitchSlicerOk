#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

// Shows the sample with coloured slices. Click to select and hear a slice,
// drag a marker to move it, double-click to add or delete a marker,
// Cmd+scroll or pinch to zoom, scroll to move along when zoomed.
class WaveformView : public juce::Component
{
public:
    explicit WaveformView (PitchSlicerProcessor& p) : proc (p) {}

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;

    std::function<void()> onSelectionChanged;

private:
    PitchSlicerProcessor& proc;
    double viewStart = 0.0, viewEnd = 1.0; // in samples
    int viewSampleId = -1;
    int dragMarker = -1;
    int dragPos = 0;
    bool draggingOverview = false;

    static constexpr int overviewHeight = 16;
    juce::Rectangle<int> waveArea() const { return getLocalBounds().withTrimmedBottom (overviewHeight + 4); }
    juce::Rectangle<int> overviewArea() const { return getLocalBounds().removeFromBottom (overviewHeight); }

    void syncView (const SampleData& s);
    double xToSample (float x) const;
    float sampleToX (double s) const;
    int markerNear (float x, const std::vector<int>& pts) const;
    void zoomAround (float x, double factor);
    void clampView();
    void centreOverview (float x);
};
