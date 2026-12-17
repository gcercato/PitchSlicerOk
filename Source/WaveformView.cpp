#include "WaveformView.h"
#include "LookAndFeel.h"

using namespace juce;

void WaveformView::syncView (const SampleData& s)
{
    if (s.id != viewSampleId)
    {
        viewSampleId = s.id;
        viewStart = 0.0;
        viewEnd = s.audio.getNumSamples();
    }
}

double WaveformView::xToSample (float x) const
{
    const auto a = waveArea();
    return viewStart + (x - a.getX()) / (double) a.getWidth() * (viewEnd - viewStart);
}

float WaveformView::sampleToX (double s) const
{
    const auto a = waveArea();
    return a.getX() + (float) ((s - viewStart) / (viewEnd - viewStart) * a.getWidth());
}

void WaveformView::clampView()
{
    auto s = proc.getSample();
    if (s == nullptr) return;
    const double n = s->audio.getNumSamples();
    const double minWidth = std::min (n, s->rate * 0.05);
    double w = jlimit (minWidth, n, viewEnd - viewStart);
    double st = jlimit (0.0, n - w, viewStart);
    viewStart = st;
    viewEnd = st + w;
}

void WaveformView::zoomAround (float x, double factor)
{
    const double anchor = xToSample (x);
    viewStart = anchor - (anchor - viewStart) * factor;
    viewEnd = anchor + (viewEnd - anchor) * factor;
    clampView();
    repaint();
}

void WaveformView::centreOverview (float x)
{
    auto s = proc.getSample();
    if (s == nullptr) return;
    const auto o = overviewArea();
    const double centre = (x - o.getX()) / (double) o.getWidth() * s->audio.getNumSamples();
    const double w = viewEnd - viewStart;
    viewStart = centre - w * 0.5;
    viewEnd = centre + w * 0.5;
    clampView();
    repaint();
}

int WaveformView::markerNear (float x, const std::vector<int>& pts) const
{
    int best = -1;
    float bestDist = 6.0f;
    for (int i = 1; i < (int) pts.size(); ++i)
    {
        const float d = std::abs (sampleToX (pts[(size_t) i]) - x);
        if (d < bestDist) { bestDist = d; best = i; }
    }
    return best;
}

void WaveformView::paint (Graphics& g)
{
    const auto area = waveArea();
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (area.toFloat(), 6.0f);
    g.fillRoundedRectangle (overviewArea().toFloat(), 3.0f);

    auto s = proc.getSample();
    if (s == nullptr)
    {
        g.setColour (Theme::dim);
        g.setFont (FontOptions (15.0f));
        g.drawText ("Drop audio here (Finder, Splice or Ableton's browser), or press Load", area, Justification::centred);
        return;
    }
    syncView (*s);

    auto pts = proc.getSlicePoints();
    if (dragMarker > 0 && dragMarker < (int) pts.size())
        pts[(size_t) dragMarker] = dragPos;
    const int n = s->audio.getNumSamples();
    const int sel = proc.selectedSlice.load();
    auto sliceEnd = [&] (int i) { return i + 1 < (int) pts.size() ? pts[(size_t) i + 1] : n; };

    g.saveState();
    g.reduceClipRegion (area);

    // selected slice background
    if (sel >= 0 && sel < (int) pts.size())
    {
        const float x0 = sampleToX (pts[(size_t) sel]), x1 = sampleToX (sliceEnd (sel));
        g.setColour (Theme::sliceColour (sel).withAlpha (0.16f));
        g.fillRect (Rectangle<float>::leftTopRightBottom (x0, (float) area.getY(), x1, (float) area.getBottom()));
    }

    // waveform, one vertical line per pixel, coloured by slice
    const float midY = area.getCentreY();
    const float halfH = area.getHeight() * 0.45f;
    int slice = 0;
    for (int px = area.getX(); px < area.getRight(); ++px)
    {
        const double a = xToSample ((float) px), b = xToSample ((float) px + 1.0f);
        const int ia = jlimit (0, n, (int) a), ib = jlimit (0, n, (int) std::ceil (b));
        if (ib <= ia) continue;
        while (slice + 1 < (int) pts.size() && pts[(size_t) slice + 1] <= ia) ++slice;

        float lo = 0.0f, hi = 0.0f;
        if (ib - ia >= SampleData::peakBlock * 2)
        {
            for (int k = ia / SampleData::peakBlock; k <= (ib - 1) / SampleData::peakBlock; ++k)
            {
                lo = jmin (lo, s->peaks[(size_t) k * 2]);
                hi = jmax (hi, s->peaks[(size_t) k * 2 + 1]);
            }
        }
        else
        {
            for (int c = 0; c < s->audio.getNumChannels(); ++c)
            {
                auto r = s->audio.findMinMax (c, ia, ib - ia);
                lo = jmin (lo, r.getStart());
                hi = jmax (hi, r.getEnd());
            }
        }
        g.setColour (Theme::sliceColour (slice));
        g.drawVerticalLine (px, midY - hi * halfH, midY - lo * halfH + 1.0f);
    }

    // markers and labels
    g.setFont (FontOptions (11.0f));
    for (int i = 0; i < (int) pts.size(); ++i)
    {
        const float x0 = sampleToX (pts[(size_t) i]), x1 = sampleToX (sliceEnd (i));
        if (x1 < area.getX() || x0 > area.getRight()) continue;
        if (i > 0)
        {
            g.setColour (i == dragMarker ? Theme::white : Theme::marker);
            g.drawVerticalLine ((int) x0, (float) area.getY(), (float) area.getBottom());
            g.fillRect (Rectangle<float> (7.0f, 5.0f).withCentre ({ x0, area.getY() + 2.5f }));
        }
        if (x1 - x0 > 20.0f || i == sel)
        {
            const auto st = proc.getSliceSettings (i);
            String t (i + 1);
            if (st.pitch != 0) t << (st.pitch > 0 ? " +" : " ") << st.pitch;
            if (st.reverse) t << " R";
            if (st.warp) t << " W";
            if (st.speed != 1.0f) t << (st.speed > 1.0f ? " 2x" : " 1/2x");
            if (st.mode == GenMode::never) t << " x";
            if (st.mode == GenMode::always) t << " !";
            if (! proc.isWarpReady (i)) t << " ...";
            g.setColour (Theme::sliceColour (i));
            g.drawText (t, Rectangle<float> (x0 + 4.0f, (float) area.getY() + 6.0f, jmax (20.0f, x1 - x0 - 6.0f), 14.0f),
                        Justification::centredLeft, false);
        }
    }

    // overview strip
    g.restoreState();
    const auto o = overviewArea().toFloat();
    for (int i = 0; i < (int) pts.size(); ++i)
    {
        const float x0 = o.getX() + o.getWidth() * pts[(size_t) i] / (float) n;
        const float x1 = o.getX() + o.getWidth() * sliceEnd (i) / (float) n;
        g.setColour (Theme::sliceColour (i).withAlpha (i == sel ? 1.0f : 0.35f));
        g.fillRect (Rectangle<float>::leftTopRightBottom (x0, o.getY(), x1, o.getBottom()));
    }
    if (viewEnd - viewStart < n - 1)
    {
        g.setColour (Theme::white);
        g.drawRect (Rectangle<float>::leftTopRightBottom (o.getX() + o.getWidth() * (float) (viewStart / n), o.getY(),
                                                          o.getX() + o.getWidth() * (float) (viewEnd / n), o.getBottom()), 1.2f);
    }
}

void WaveformView::mouseMove (const MouseEvent& e)
{
    if (proc.getSample() == nullptr) return;
    const bool near = waveArea().contains (e.getPosition()) && markerNear ((float) e.x, proc.getSlicePoints()) > 0;
    setMouseCursor (near ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
}

void WaveformView::mouseDown (const MouseEvent& e)
{
    auto s = proc.getSample();
    if (s == nullptr) return;

    if (overviewArea().contains (e.getPosition()))
    {
        draggingOverview = true;
        centreOverview ((float) e.x);
        return;
    }

    const auto pts = proc.getSlicePoints();
    dragMarker = markerNear ((float) e.x, pts);
    if (dragMarker > 0)
    {
        dragPos = pts[(size_t) dragMarker];
        return;
    }

    const double pos = xToSample ((float) e.x);
    int slice = 0;
    while (slice + 1 < (int) pts.size() && pts[(size_t) slice + 1] <= pos) ++slice;
    proc.selectedSlice = slice;
    proc.previewSlice (slice);
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void WaveformView::mouseDrag (const MouseEvent& e)
{
    if (draggingOverview)
    {
        centreOverview ((float) e.x);
        return;
    }
    if (dragMarker > 0)
    {
        auto s = proc.getSample();
        const auto pts = proc.getSlicePoints();
        if (s == nullptr || dragMarker >= (int) pts.size()) return;
        const int gap = (int) (0.01 * s->rate);
        const int lo = pts[(size_t) dragMarker - 1] + gap;
        const int hi = (dragMarker + 1 < (int) pts.size() ? pts[(size_t) dragMarker + 1] : s->audio.getNumSamples()) - gap;
        dragPos = jlimit (lo, jmax (lo, hi), (int) xToSample ((float) e.x));
        repaint();
    }
}

void WaveformView::mouseUp (const MouseEvent&)
{
    if (dragMarker > 0)
        proc.moveMarker (dragMarker, dragPos);
    dragMarker = -1;
    draggingOverview = false;
    repaint();
}

void WaveformView::mouseDoubleClick (const MouseEvent& e)
{
    if (proc.getSample() == nullptr || ! waveArea().contains (e.getPosition())) return;
    const int m = markerNear ((float) e.x, proc.getSlicePoints());
    if (m > 0)
        proc.removeMarker (m);
    else
        proc.addMarker ((int) xToSample ((float) e.x));
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

void WaveformView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (proc.getSample() == nullptr) return;
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        zoomAround ((float) e.x, w.deltaY > 0 ? 0.8 : 1.25);
        return;
    }
    const float delta = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : (e.mods.isShiftDown() ? w.deltaY : 0.0f);
    if (delta != 0.0f)
    {
        const double shift = -delta * (viewEnd - viewStart) * 0.5;
        viewStart += shift;
        viewEnd += shift;
        clampView();
        repaint();
    }
}

void WaveformView::mouseMagnify (const MouseEvent& e, float scale)
{
    if (proc.getSample() == nullptr || scale <= 0.0f) return;
    zoomAround ((float) e.x, 1.0 / scale);
}
