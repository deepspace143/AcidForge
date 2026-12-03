#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// AcidForge visual identity: graphite-blue chassis, amber LEDs, teal value rings.
namespace theme
{
    const juce::Colour bg        { 0xff0f131a };
    const juce::Colour plate     { 0xff171d27 };
    const juce::Colour plateTop  { 0xff1d2431 };
    const juce::Colour border    { 0xff2a3342 };
    const juce::Colour track     { 0xff0a0d12 };
    const juce::Colour text      { 0xffdbe1ec };
    const juce::Colour dim       { 0xff7b8698 };
    const juce::Colour amber     { 0xffffb21e };
    const juce::Colour teal      { 0xff35d3c2 };
    const juce::Colour tealDark  { 0xff17565a };
    const juce::Colour blue      { 0xff5aa7ff };
    const juce::Colour violet    { 0xffc58bff };
    const juce::Colour ledOff    { 0xff2a2f38 };
}

class ForgeLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ForgeLookAndFeel()
    {
        using namespace theme;
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::thumbColourId, amber);
        setColour (juce::Slider::trackColourId, teal);
        setColour (juce::Slider::backgroundColourId, track);
        setColour (juce::Label::textColourId, dim);
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0c1016));
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::outlineColourId, border);
        setColour (juce::ComboBox::arrowColourId, amber);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0c1016));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, tealDark);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::TextButton::buttonColourId, plateTop);
        setColour (juce::TextButton::buttonOnColourId, tealDark);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ToggleButton::textColourId, text);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float a0, float a1, juce::Slider& s) override
    {
        using namespace theme;
        const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (7.0f);
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float angle = a0 + pos * (a1 - a0);
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;

        const juce::PathStrokeType stroke (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        juce::Path ring;  ring.addCentredArc (c.x, c.y, r, r, 0.0f, a0, a1, true);
        g.setColour (track);  g.strokePath (ring, stroke);

        const float from = bipolar ? a0 + 0.5f * (a1 - a0) : a0;
        juce::Path val;  val.addCentredArc (c.x, c.y, r, r, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (s.isEnabled() ? teal : dim);  g.strokePath (val, stroke);

        const float br = r * 0.70f;
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (c.x - br, c.y - br + 2.0f, br * 2.0f, br * 2.0f);                    // soft drop shadow
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff434c5c), c.x, c.y - br,
                                                 juce::Colour (0xff181d26), c.x, c.y + br, false));
        g.fillEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f);
        g.setColour (juce::Colour (0xff07090c));
        g.drawEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f, 1.0f);

        juce::Path pointer;  pointer.addRoundedRectangle (-1.6f, -br * 0.90f, 3.2f, br * 0.52f, 1.6f);
        g.setColour (amber);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& bt, bool highlighted, bool) override
    {
        using namespace theme;
        const auto b = bt.getLocalBounds().toFloat();
        const float d = 11.0f;
        const juce::Rectangle<float> led (b.getX() + 3.0f, b.getCentreY() - d * 0.5f, d, d);
        const bool on = bt.getToggleState();
        if (on) { g.setColour (amber.withAlpha (0.22f)); g.fillRoundedRectangle (led.expanded (3.5f), 5.0f); }
        g.setColour (juce::Colour (0xff07090c));  g.fillRoundedRectangle (led.expanded (1.5f), 3.5f);
        g.setColour (on ? amber : ledOff);        g.fillRoundedRectangle (led, 2.5f);
        g.setColour (highlighted ? text.brighter (0.3f) : text);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        const int tx = (int) led.getRight() + 8;
        g.drawText (bt.getButtonText(), tx, 0, bt.getWidth() - tx, bt.getHeight(), juce::Justification::centredLeft);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& bt, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        using namespace theme;
        const auto b = bt.getLocalBounds().toFloat().reduced (0.5f);
        auto base = bt.getToggleState() ? tealDark : plateTop;
        if (highlighted) base = base.brighter (0.15f);
        if (down)        base = base.darker (0.25f);
        g.setColour (base);    g.fillRoundedRectangle (b, 4.0f);
        g.setColour (bt.getToggleState() ? teal : border);  g.drawRoundedRectangle (b, 4.0f, 1.0f);
    }
};
