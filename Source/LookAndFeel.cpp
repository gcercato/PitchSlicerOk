#include "LookAndFeel.h"

using namespace juce;

PitchSlicerLookAndFeel::PitchSlicerLookAndFeel()
{
    setColour (ResizableWindow::backgroundColourId, Theme::bg);
    setColour (Label::textColourId, Theme::text);
    setColour (TextButton::buttonColourId, Theme::panel);
    setColour (TextButton::buttonOnColourId, Theme::accent);
    setColour (TextButton::textColourOffId, Theme::text.withAlpha (0.8f));
    setColour (TextButton::textColourOnId, Theme::bg);
    setColour (ComboBox::backgroundColourId, Theme::control);
    setColour (ComboBox::textColourId, Theme::text);
    setColour (ComboBox::outlineColourId, Theme::border);
    setColour (ComboBox::arrowColourId, Theme::dim);
    setColour (PopupMenu::backgroundColourId, Theme::panel);
    setColour (PopupMenu::textColourId, Theme::text);
    setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent);
    setColour (PopupMenu::highlightedTextColourId, Theme::bg);
    setColour (Slider::textBoxTextColourId, Theme::text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::textBoxHighlightColourId, Theme::accent.withAlpha (0.4f));
    setColour (TextEditor::backgroundColourId, Theme::control);
    setColour (TextEditor::textColourId, Theme::text);
    setColour (TextEditor::highlightColourId, Theme::accent.withAlpha (0.4f));
    setColour (CaretComponent::caretColourId, Theme::accent);
    setColour (AlertWindow::backgroundColourId, Theme::panel);
    setColour (AlertWindow::textColourId, Theme::text);
    setColour (TooltipWindow::backgroundColourId, Theme::control);
    setColour (TooltipWindow::textColourId, Theme::text);
}

void PitchSlicerLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                               float startAngle, float endAngle, Slider& s)
{
    const auto b = Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
    const auto c = b.getCentre();
    const float stroke = 3.5f;

    Path bgArc;
    bgArc.addCentredArc (c.x, c.y, r - stroke, r - stroke, 0.0f, startAngle, endAngle, true);
    g.setColour (Theme::track);
    g.strokePath (bgArc, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));

    const float angle = startAngle + pos * (endAngle - startAngle);
    if (pos > 0.001f)
    {
        Path arc;
        arc.addCentredArc (c.x, c.y, r - stroke, r - stroke, 0.0f, startAngle, angle, true);
        g.setColour (s.isEnabled() ? Theme::accent : Theme::dim);
        g.strokePath (arc, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    }

    const float dotR = r - stroke * 2.6f;
    g.setColour (Theme::text);
    g.fillEllipse (Rectangle<float> (3.0f, 3.0f).withCentre ({ c.x + dotR * std::sin (angle), c.y - dotR * std::cos (angle) }));
}

void PitchSlicerLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                               Slider::SliderStyle, Slider& s)
{
    const float cy = y + h * 0.5f;
    const auto trackRect = Rectangle<float> ((float) x, cy - 2.0f, (float) w, 4.0f);
    g.setColour (Theme::track);
    g.fillRoundedRectangle (trackRect, 2.0f);

    const bool bipolar = s.getProperties().getWithDefault ("bipolar", false);
    float from = (float) x;
    if (bipolar)
        from = (float) s.getPositionOfValue (0.0);
    auto fill = Rectangle<float>::leftTopRightBottom (jmin (from, pos), cy - 2.0f, jmax (from, pos), cy + 2.0f);
    g.setColour (Theme::accent);
    g.fillRoundedRectangle (fill, 2.0f);

    g.setColour (Theme::text);
    g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre ({ pos, cy }));
}

void PitchSlicerLookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    Colour fill = on ? Theme::accent : Theme::panel;
    if (b.getProperties().getWithDefault ("primary", false) && ! on)
        fill = Theme::accent.withAlpha (0.9f);
    if (over) fill = fill.brighter (0.08f);
    if (down) fill = fill.darker (0.1f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? Theme::accent : Theme::border);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

void PitchSlicerLookAndFeel::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    const bool dark = b.getToggleState() || (bool) b.getProperties().getWithDefault ("primary", false);
    g.setColour (dark ? Theme::bg : Theme::text.withAlpha (b.isEnabled() ? 0.85f : 0.4f));
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), Justification::centred, 1);
}

void PitchSlicerLookAndFeel::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox&)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (Theme::control);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (Theme::border);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    Path arrow;
    const float ax = w - 14.0f, ay = h * 0.5f;
    arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
    g.setColour (Theme::dim);
    g.fillPath (arrow);
}

Font PitchSlicerLookAndFeel::getTextButtonFont (TextButton&, int) { return Font (FontOptions (13.0f)); }
Font PitchSlicerLookAndFeel::getComboBoxFont (ComboBox&) { return Font (FontOptions (13.0f)); }
Font PitchSlicerLookAndFeel::getLabelFont (Label& l) { return l.getFont(); }
Font PitchSlicerLookAndFeel::getPopupMenuFont() { return Font (FontOptions (14.0f)); }
