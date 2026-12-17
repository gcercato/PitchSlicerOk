#include "PatternGrid.h"
#include "LookAndFeel.h"

using namespace juce;

namespace { constexpr int perRow = 16; constexpr float gap = 2.0f; }

Rectangle<float> PatternGrid::cellBounds (int step, int numSteps) const
{
    const int rows = (numSteps + perRow - 1) / perRow;
    const float w = (getWidth() - gap * (perRow - 1)) / perRow;
    const float h = jmin (36.0f, (getHeight() - gap * (rows - 1)) / (float) jmax (1, rows));
    const int row = step / perRow, col = step % perRow;
    return { col * (w + gap), row * (h + gap), w, h };
}

int PatternGrid::stepAt (Point<float> p, int numSteps, bool clampToGrid) const
{
    if (numSteps <= 0) return -1;
    const auto first = cellBounds (0, numSteps);
    const int rows = (numSteps + perRow - 1) / perRow;
    int col = (int) std::floor (p.x / (first.getWidth() + gap));
    int row = (int) std::floor (p.y / (first.getHeight() + gap));
    if (! clampToGrid && (col < 0 || col >= perRow || row < 0 || row >= rows))
        return -1;
    col = jlimit (0, perRow - 1, col);
    row = jlimit (0, rows - 1, row);
    return jmin (numSteps - 1, row * perRow + col);
}

void PatternGrid::notify()
{
    repaint();
    if (onSelectionChanged) onSelectionChanged();
}

int PatternGrid::getSelected()
{
    const auto p = proc.getPattern();
    if (selected < 0 || selected >= (int) p.size() || p[(size_t) selected].slice < 0)
        selected = -1;
    return selected;
}

void PatternGrid::select (int step)
{
    selected = step;
    const auto p = proc.getPattern();
    if (step >= 0 && step < (int) p.size() && p[(size_t) step].slice >= 0)
    {
        proc.selectedSlice = p[(size_t) step].slice;
        proc.previewSlice (p[(size_t) step].slice);
    }
    notify();
}

void PatternGrid::paint (Graphics& g)
{
    const auto pattern = proc.getPattern();
    const int n = (int) pattern.size();
    const int numSlices = proc.getNumSlices();
    const int current = proc.currentStep.load();
    const int spb = proc.stepsPerBeat();
    const int sel = getSelected();

    std::vector<int> tail ((size_t) n, -1);
    for (int i = 0; i < n; ++i)
        if (pattern[(size_t) i].slice >= 0)
            for (int k = 1; k < pattern[(size_t) i].length && i + k < n; ++k)
                tail[(size_t) (i + k)] = i;

    g.setFont (FontOptions (11.0f, Font::bold));
    for (int i = 0; i < n; ++i)
    {
        const auto r = cellBounds (i, n);
        const auto& st = pattern[(size_t) i];
        const int owner = st.slice >= 0 ? i : tail[(size_t) i];
        const int slice = owner >= 0 ? pattern[(size_t) owner].slice : -1;
        const bool usable = slice >= 0 && slice < numSlices;

        Colour fill = (i % spb == 0) ? Theme::control.brighter (0.07f) : Theme::control;
        if (usable) fill = Theme::sliceColour (slice).withAlpha (owner == i ? 1.0f : 0.38f);
        else if (slice >= 0) fill = Theme::dim.withAlpha (owner == i ? 0.6f : 0.25f); // slice no longer exists
        if (i == current) fill = fill.brighter (0.35f);
        g.setColour (fill);
        g.fillRoundedRectangle (r, 3.0f);

        if (owner == i && slice >= 0)
        {
            g.setColour (Theme::bg);
            g.drawText (String (slice + 1), r, Justification::centred, false);
            if (st.locked)
                g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withPosition (r.getRight() - 6.0f, r.getY() + 2.0f));
        }
        if (owner >= 0 && owner == sel)
        {
            g.setColour (Theme::white);
            g.drawRoundedRectangle (r.reduced (1.0f), 3.0f, 2.0f);
        }
        if (i == current)
        {
            g.setColour (Theme::white);
            g.fillRect (r.withTop (r.getBottom() - 2.0f));
        }
    }
}

void PatternGrid::mouseDown (const MouseEvent& e)
{
    grabKeyboardFocus();
    const auto p = proc.getPattern();
    const int n = (int) p.size();
    const int step = stepAt (e.position, n, false);
    if (step < 0) return;
    const int owner = Generator::noteAt (p, step);

    if (e.mods.isPopupMenu())
    {
        PopupMenu m;
        const int numSlices = proc.getNumSlices();
        if (owner >= 0)
        {
            select (owner);
            const int s = p[(size_t) owner].slice;
            PopupMenu change, replace;
            for (int i = 0; i < numSlices; ++i)
            {
                change.addItem (100 + i, "Slice " + String (i + 1), i != s, i == s);
                replace.addItem (200 + i, "Slice " + String (i + 1), i != s);
            }
            m.addItem (1, p[(size_t) owner].locked ? "Unlock" : "Lock");
            m.addSubMenu ("Change slice", change);
            m.addSubMenu ("Replace all " + String (s + 1) + " with", replace);
            m.addItem (2, "Delete");
        }
        else
        {
            m.addItem (3, "Add slice " + String (proc.selectedSlice.load() + 1) + " here", numSlices > 0);
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                         [this, step, safe = Component::SafePointer<PatternGrid> (this)] (int r)
                         {
                             if (safe == nullptr || r == 0) return;
                             if (r == 1) toggleLockSelected();
                             else if (r == 2) deleteSelected();
                             else if (r == 3)
                             {
                                 const int s = proc.selectedSlice.load();
                                 if (proc.editPattern ([step, s] (Pattern& pp) { return Generator::add (pp, step, s); }))
                                     select (step);
                             }
                             else if (r >= 200) replaceAllWith (r - 200);
                             else if (r >= 100) setSlice (r - 100);
                         });
        return;
    }

    if (owner < 0)
    {
        selected = -1;
        drag = Drag::none;
        notify();
        return;
    }

    if (e.mods.isAltDown())
    {
        selected = owner;
        toggleLockSelected();
        return;
    }

    drag = (owner == getSelected() && step > owner) ? Drag::resize : Drag::move;
    downStep = step;
    origStart = curStart = owner;
    moved = false;
}

void PatternGrid::mouseDrag (const MouseEvent& e)
{
    if (drag == Drag::none) return;
    const int n = (int) proc.getPattern().size();
    const int step = stepAt (e.position, n, true);

    if (drag == Drag::move)
    {
        const int target = origStart + (step - downStep);
        if (target != curStart && proc.editPattern ([this, target] (Pattern& p) { return Generator::move (p, curStart, target); }))
        {
            curStart = target;
            selected = target;
            moved = true;
            notify();
        }
    }
    else
    {
        const int len = jmax (1, step - curStart + 1);
        if (proc.editPattern ([this, len] (Pattern& p) { return p[(size_t) curStart].length != len && Generator::setLength (p, curStart, len); }))
        {
            moved = true;
            notify();
        }
    }
}

void PatternGrid::mouseUp (const MouseEvent&)
{
    if (drag != Drag::none && ! moved)
        select (curStart);
    else if (moved)
        notify();
    drag = Drag::none;
}

void PatternGrid::mouseDoubleClick (const MouseEvent& e)
{
    const auto p = proc.getPattern();
    const int step = stepAt (e.position, (int) p.size(), false);
    if (step < 0 || Generator::noteAt (p, step) >= 0 || proc.getNumSlices() == 0) return;
    const int s = jlimit (0, proc.getNumSlices() - 1, proc.selectedSlice.load());
    if (proc.editPattern ([step, s] (Pattern& pp) { return Generator::add (pp, step, s); }))
        select (step);
}

void PatternGrid::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const auto p = proc.getPattern();
    const int step = stepAt (e.position, (int) p.size(), false);
    if (step >= 0 && Generator::noteAt (p, step) == getSelected() && selected >= 0 && w.deltaY != 0.0f)
        changeSlice (w.deltaY > 0 ? 1 : -1);
}

bool PatternGrid::keyPressed (const KeyPress& k)
{
    if (getSelected() < 0) return false;
    if (k == KeyPress::upKey)   { changeSlice (1); return true; }
    if (k == KeyPress::downKey) { changeSlice (-1); return true; }
    if (k == KeyPress::leftKey || k == KeyPress::rightKey)
    {
        const int target = selected + (k == KeyPress::leftKey ? -1 : 1);
        const int from = selected;
        if (proc.editPattern ([from, target] (Pattern& p) { return Generator::move (p, from, target); }))
        {
            selected = target;
            notify();
        }
        return true;
    }
    if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) { deleteSelected(); return true; }
    if (k.getTextCharacter() == 'l' || k.getTextCharacter() == 'L') { toggleLockSelected(); return true; }
    return false;
}

void PatternGrid::changeSlice (int delta)
{
    const int n = proc.getNumSlices();
    if (getSelected() < 0 || n == 0) return;
    const int cur = proc.getPattern()[(size_t) selected].slice;
    setSlice (((cur + delta) % n + n) % n);
}

void PatternGrid::setSlice (int slice)
{
    if (getSelected() < 0) return;
    const int at = selected;
    proc.editPattern ([at, slice] (Pattern& p) { p[(size_t) at].slice = slice; return true; });
    proc.selectedSlice = slice;
    proc.previewSlice (slice);
    notify();
}

void PatternGrid::changeLength (int delta)
{
    if (getSelected() < 0) return;
    const int at = selected;
    proc.editPattern ([at, delta] (Pattern& p) { return Generator::setLength (p, at, p[(size_t) at].length + delta); });
    notify();
}

void PatternGrid::toggleLockSelected()
{
    if (getSelected() < 0) return;
    proc.toggleLock (selected);
    notify();
}

void PatternGrid::deleteSelected()
{
    if (getSelected() < 0) return;
    const int at = selected;
    proc.editPattern ([at] (Pattern& p) { Generator::remove (p, at); return true; });
    selected = -1;
    notify();
}

void PatternGrid::replaceAllWith (int slice)
{
    if (getSelected() < 0) return;
    const int from = proc.getPattern()[(size_t) selected].slice;
    proc.editPattern ([from, slice] (Pattern& p) { Generator::replaceAll (p, from, slice); return true; });
    proc.selectedSlice = slice;
    notify();
}

//==============================================================================
void DragZone::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    Path p;
    p.addRoundedRectangle (r, 6.0f);
    const float dash[] = { 4.0f, 3.0f };
    Path dashed;
    PathStrokeType (1.0f).createDashedStroke (dashed, p, dash, 2);
    g.setColour (isMouseOver() ? Theme::accent : Theme::border.brighter (0.2f));
    g.fillPath (dashed);
    g.setColour (isMouseOver() ? Theme::text : Theme::dim);
    g.setFont (FontOptions (13.0f));
    g.drawText ("Drag pattern to an Ableton track", getLocalBounds(), Justification::centred);
}

void DragZone::mouseDrag (const MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 4)
        return;
    dragging = true;
    auto file = File::getSpecialLocation (File::tempDirectory).getChildFile ("PitchSlicer Pattern.mid");
    if (proc.writeMidiFile (file))
        DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                              [safe = Component::SafePointer<DragZone> (this)]
                                                              { if (safe != nullptr) safe->dragging = false; });
}
