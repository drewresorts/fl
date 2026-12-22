#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <BinaryData.h>

namespace kwad::ui
{
using namespace juce;

namespace colour
{
    // Warm black and ember, after the 2072 splash page.
    const Colour back    { 0xff0b0605 };
    const Colour panel   { 0xff150e0b };
    const Colour raised  { 0xff221712 };
    const Colour line    { 0xff34251d };
    const Colour text    { 0xfffff3e4 };
    const Colour dim     { 0xffb09a88 };
    const Colour faint   { 0xff6f5c4e };
    const Colour ember   { 0xffff7a2e };
    const Colour glow    { 0xffffc27a };
    const Colour hot     { 0xffff4030 };
}

/** Shared by every open editor, and released with the last one so nothing outlives JUCE. */
struct Fonts
{
    Typeface::Ptr medium = Typeface::createSystemTypefaceFor (BinaryData::InterMedium_otf, BinaryData::InterMedium_otfSize);
    Typeface::Ptr semi   = Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_otf, BinaryData::InterSemiBold_otfSize);
};

inline Font font (float height, bool strong = false)
{
    SharedResourcePointer<Fonts> fonts;
    return Font (FontOptions (strong ? fonts->semi : fonts->medium).withHeight (height).withFeatureEnabled ("tnum"));
}

inline void drawLabel (Graphics& g, const String& text, Rectangle<int> area, Justification j = Justification::centred,
                       Colour c = colour::dim, float height = 13.0f, bool strong = false)
{
    g.setColour (c);
    g.setFont (font (height, strong));
    g.drawText (text, area, j, false);
}

/** "-12.3", or a dash while there is nothing to show. */
inline String formatLevel (float v, float floor = -69.9f)
{
    return v <= floor ? String (CharPointer_UTF8 ("\xe2\x80\x93")) : String (std::abs (v) < 0.05f ? 0.0f : v, 1);
}

class Look final : public LookAndFeel_V4
{
public:
    Look()
    {
        setColour (Slider::textBoxHighlightColourId, colour::ember.withAlpha (0.5f));
        setColour (TextEditor::textColourId, colour::text);
        setColour (TextEditor::backgroundColourId, colour::raised);
        setColour (TextEditor::focusedOutlineColourId, colour::ember);
        setColour (TextEditor::highlightColourId, colour::ember.withAlpha (0.5f));
        setColour (TextEditor::highlightedTextColourId, colour::text);
        setColour (CaretComponent::caretColourId, colour::glow);
        setColour (Label::textColourId, colour::text);
        setColour (Label::textWhenEditingColourId, colour::text);
        setColour (ComboBox::backgroundColourId, colour::raised);
        setColour (ComboBox::outlineColourId, colour::line);
        setColour (ComboBox::textColourId, colour::text);
        setColour (ComboBox::arrowColourId, colour::dim);
        setColour (PopupMenu::backgroundColourId, colour::raised);
        setColour (PopupMenu::textColourId, colour::text);
        setColour (PopupMenu::highlightedBackgroundColourId, colour::ember);
        setColour (PopupMenu::highlightedTextColourId, colour::back);
        setColour (TooltipWindow::backgroundColourId, colour::raised);
        setColour (TooltipWindow::textColourId, colour::text);
        setColour (TooltipWindow::outlineColourId, colour::line);
        setDefaultSansSerifTypeface (font (13.0f).getTypefacePtr());
    }

    Font getLabelFont (Label&) override                        { return font (13.0f); }
    Font getComboBoxFont (ComboBox&) override                  { return font (14.0f); }
    Font getPopupMenuFont() override                           { return font (14.0f); }
    Font getTextButtonFont (TextButton&, int) override         { return font (13.0f, true); }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s) override
    {
        const auto area = Rectangle<int> (x, y, w, h).toFloat();
        const float r = jmin (area.getWidth(), area.getHeight()) * 0.5f - 3.0f;
        const auto c = area.getCentre();
        const float angle = start + pos * (end - start);
        const float thickness = jlimit (2.5f, 4.5f, r * 0.13f);
        const bool active = s.isMouseOverOrDragging();
        const PathStrokeType stroke (thickness, PathStrokeType::curved, PathStrokeType::rounded);

        Path track;
        track.addCentredArc (c.x, c.y, r, r, 0, start, end, true);
        g.setColour (colour::line);
        g.strokePath (track, stroke);

        // Two-way controls fill from zero, one-way controls from the start.
        const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
        const float zero = bipolar ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;
        if (std::abs (angle - zero) > 0.01f)
        {
            Path value;
            value.addCentredArc (c.x, c.y, r, r, 0, jmin (zero, angle), jmax (zero, angle), true);
            g.setColour (active ? colour::glow : colour::ember);
            g.strokePath (value, stroke);
        }

        const float body = r - thickness - 3.0f;
        g.setColour (active ? colour::line : colour::raised);
        g.fillEllipse (Rectangle<float> (body * 2, body * 2).withCentre (c));

        const auto tip = c.getPointOnCircumference (body - 2.0f, angle), base = c.getPointOnCircumference (body * 0.45f, angle);
        g.setColour (colour::text);
        g.drawLine ({ base, tip }, jmax (2.0f, thickness * 0.6f));
    }

    void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s) override
    {
        const auto track = Rectangle<int> (x, y, w, h).toFloat().withSizeKeepingCentre ((float) w, 4.0f);
        g.setColour (colour::line);
        g.fillRoundedRectangle (track, 2.0f);
        g.setColour (s.isMouseOverOrDragging() ? colour::glow : colour::ember);
        g.fillEllipse (Rectangle<float> (12, 12).withCentre ({ pos, track.getCentreY() }));
    }

    Slider::SliderLayout getSliderLayout (Slider& s) override
    {
        auto l = LookAndFeel_V4::getSliderLayout (s);
        if (s.isRotary())
            l.textBoxBounds = { 0, s.getHeight() - s.getTextBoxHeight(), s.getWidth(), s.getTextBoxHeight() };
        return l;
    }

    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        g.setColour (on ? (over ? colour::glow : colour::ember)
                        : (over || down ? colour::line : colour::raised));
        g.fillRoundedRectangle (r, 5.0f);
        if (b.hasKeyboardFocus (true))
        {
            g.setColour (colour::glow);
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
        }
    }

    void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
    {
        g.setColour (b.getToggleState() ? colour::back : colour::text.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
        g.setFont (font (13.0f, true));
        g.drawText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), Justification::centred, false);
    }

    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) override
    {
        g.setColour (box.isMouseOver (true) ? colour::line : colour::raised);
        g.fillRoundedRectangle (Rectangle<int> (w, h).toFloat(), 5.0f);
        Path arrow;
        arrow.addTriangle (0, 0, 9, 0, 4.5f, 5);
        arrow.applyTransform (AffineTransform::translation ((float) w - 21.0f, (float) h * 0.5f - 2.0f));
        g.setColour (colour::dim);
        g.fillPath (arrow);
    }

    void positionComboBoxText (ComboBox& box, Label& label) override
    {
        label.setBounds (8, 0, box.getWidth() - 32, box.getHeight());
        label.setFont (getComboBoxFont (box));
    }

private:
    SharedResourcePointer<Fonts> fonts;
};

//==============================================================================
/** Sliders build their text box before they join the editor, so they need its colours up front. */
inline void styleTextBox (Slider& s)
{
    s.setColour (Slider::textBoxTextColourId, colour::text);
    s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    s.setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
}

/** A labelled rotary control bound to a parameter. Double-click resets it; click the value to type one. */
class Knob final : public Component
{
public:
    Knob (AudioProcessorValueTreeState& s, const char* pid, const String& labelText, const String& help = {})
        : label (labelText)
    {
        slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        styleTextBox (slider);
        slider.setTextBoxStyle (Slider::TextBoxBelow, false, 80, 18);
        slider.setTooltip (help);
        slider.setTitle (s.getParameter (pid)->getName (64));
        addAndMakeVisible (slider);
        attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, pid, slider);
    }

    void resized() override             { slider.setBounds (getLocalBounds().withTrimmedTop (17)); }
    void paint (Graphics& g) override   { drawLabel (g, label, getLocalBounds().removeFromTop (17)); }

    Slider slider;

private:
    String label;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** A text button that switches a parameter on and off. */
class Switch final : public TextButton
{
public:
    Switch (AudioProcessorValueTreeState& s, const char* pid, const String& caption, const String& help = {})
        : TextButton (caption)
    {
        setClickingTogglesState (true);
        setTooltip (help);
        attachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (s, pid, *this);
    }

private:
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

/** A row of mutually exclusive buttons for a choice parameter. */
class Segments final : public Component
{
public:
    Segments (AudioProcessorValueTreeState& s, const char* pid, const StringArray& helps = {})
    {
        auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (pid));
        jassert (p != nullptr);
        for (int i = 0; i < p->choices.size(); ++i)
        {
            auto* b = buttons.add (new TextButton (p->choices[i]));
            b->setTooltip (helps[i]);
            b->onClick = [this, i] { attachment->setValueAsCompleteGesture ((float) i); };
            addAndMakeVisible (b);
        }
        attachment = std::make_unique<ParameterAttachment> (*p, [this] (float v)
        {
            for (int i = 0; i < buttons.size(); ++i)
                buttons[i]->setToggleState (i == roundToInt (v), dontSendNotification);
        });
        attachment->sendInitialUpdate();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const int w = r.getWidth() / buttons.size();
        for (auto* b : buttons)
            b->setBounds (r.removeFromLeft (w).reduced (1, 0));
    }

private:
    OwnedArray<TextButton> buttons;
    std::unique_ptr<ParameterAttachment> attachment;
};

//==============================================================================
/** The power light in a chain tab. */
struct PowerLook final : LookAndFeel_V4
{
    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool) override
    {
        const auto c = b.getLocalBounds().toFloat().getCentre();
        const bool on = b.getToggleState();
        if (on)
        {
            g.setGradientFill ({ colour::ember.withAlpha (0.55f), c, colour::ember.withAlpha (0.0f), c.translated (12, 0), true });
            g.fillEllipse (Rectangle<float> (24, 24).withCentre (c));
        }
        g.setColour (on ? colour::glow : (over ? colour::faint : colour::back));
        g.fillEllipse (Rectangle<float> (11, 11).withCentre (c));
        g.setColour (on ? colour::glow : colour::faint);
        g.drawEllipse (Rectangle<float> (11, 11).withCentre (c), 1.4f);
    }
    void drawButtonText (Graphics&, TextButton&, bool, bool) override {}
};

struct TabLook final : LookAndFeel_V4
{
    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool) override
    {
        const auto r = b.getLocalBounds().toFloat();
        const bool selected = b.getToggleState();
        g.setColour (selected ? colour::line : (over ? colour::raised : colour::panel));
        g.fillRoundedRectangle (r, 6.0f);
        if (selected)
        {
            g.setColour (colour::ember);
            g.fillRoundedRectangle (r.withTop (r.getBottom() - 3.0f).reduced (10, 0), 1.5f);
        }
    }
    void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
    {
        ui::drawLabel (g, b.getButtonText(), b.getLocalBounds().withTrimmedLeft (34), Justification::centredLeft,
                   b.getToggleState() ? colour::text : colour::dim, 14.0f, true);
    }
};
} // namespace kwad::ui
