// Unity Vocal Pro - Peace Audio Labs
// Estilo 3D: perillas de metal con anillo LED, faders con capuchon metalico,
// botones tipo hardware con relieve e interruptores con LED.
#pragma once

#include "Theme.h"

namespace uvp
{
class LookAndFeel3D final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel3D();

    /** Dibuja una perilla 3D. proportion 0..1. ledColour vacio = degradado de marca. */
    static void drawKnob (juce::Graphics&, juce::Rectangle<float> bounds, float proportion,
                          juce::Colour ledColour = {}, bool big = false, bool enabled = true);

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override;

    /** Propiedades de boton: "style" = "primary" | "segment" | "amber" | "chip" | (vacio = 3D normal). */
    static void setStyle (juce::Component& c, const juce::String& style) { c.getProperties().set ("style", style); }
};
} // namespace uvp
