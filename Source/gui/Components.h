// Unity Vocal Pro - Peace Audio Labs
// Piezas de la interfaz: perillas, faders, interruptores, selectores, medidores y editor de onda.
#pragma once

#include "LookAndFeel3D.h"
#include "../PluginProcessor.h"

namespace uvp
{
using APVTS = juce::AudioProcessorValueTreeState;

//==============================================================================
/** Fondo de modulo tipo rack con LED de color, titulo y subtitulo. */
inline void drawModule (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour dot,
                        const juce::String& title, const juce::String& subtitle)
{
    using namespace theme;
    juce::Path p; p.addRoundedRectangle (r, 14.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.4f), 24, { 0, 12 }).drawForPath (g, p);
    g.setGradientFill (juce::ColourGradient (panelTop, 0, r.getY(), panelBot, 0, r.getBottom(), false));
    g.fillPath (p);
    g.setColour (border);
    g.strokePath (p, juce::PathStrokeType (1.0f));
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 14, r.getRight() - 14);

    if (title.isNotEmpty())
    {
        const auto& f = Fonts::get();
        auto hdr = juce::Rectangle<float> (r.getX() + 18, r.getY() + 14, r.getWidth() - 36, 18);
        for (int i = 3; i >= 1; --i) { g.setColour (dot.withAlpha (0.12f * (float) (4 - i))); g.fillEllipse (juce::Rectangle<float> (8, 8).withCentre ({ hdr.getX() + 4, hdr.getCentreY() }).expanded ((float) i * 1.5f)); }
        g.setColour (dot);
        g.fillEllipse (juce::Rectangle<float> (8, 8).withCentre ({ hdr.getX() + 4, hdr.getCentreY() }));
        g.setColour (textSoft);
        drawSpaced (g, title, hdr.withTrimmedLeft (18), f.label (14.0f), 3.0f, juce::Justification::centredLeft);
        if (subtitle.isNotEmpty())
        {
            juce::GlyphArrangement ga; ga.addLineOfText (f.label (14.0f), title, 0, 0);
            const float tw = ga.getBoundingBox (0, -1, true).getWidth() + 3.0f * (float) title.length();
            g.setColour (dim);
            g.setFont (f.ui (12.0f));
            g.drawText (subtitle, hdr.withTrimmedLeft (18 + tw + 10), juce::Justification::centredLeft);
        }
    }
}

//==============================================================================
class KnobControl : public juce::Component
{
public:
    KnobControl (APVTS& state, const juce::String& paramId, const juce::String& labelText, float diameterIn,
                 juce::Colour ledIn = {}, bool bigIn = false)
        : label (labelText), diameter (diameterIn), big (bigIn)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setMouseDragSensitivity (220);
        slider.setVelocityBasedMode (false);
        if (! ledIn.isTransparent()) slider.getProperties().set ("led", ledIn.toString());
        slider.getProperties().set ("big", big);
        slider.onValueChange = [this] { repaint(); };
        addAndMakeVisible (slider);
        attachment = std::make_unique<APVTS::SliderAttachment> (state, paramId, slider);
    }

    void resized() override
    {
        slider.setBounds (getLocalBounds().removeFromTop ((int) diameter).withSizeKeepingCentre ((int) diameter, (int) diameter));
    }

    void setTooltip (const juce::String& t) { slider.setTooltip (t); }

    void paint (juce::Graphics& g) override
    {
        using namespace theme;
        const auto& f = Fonts::get();
        auto r = getLocalBounds().toFloat().withTrimmedTop (diameter + 2);
        if (! big)
        {
            g.setColour (text);
            g.setFont (f.number (13.0f));
            g.drawText (slider.getTextFromValue (slider.getValue()), r.removeFromTop (17), juce::Justification::centred);
        }
        g.setColour (muted);
        drawSpaced (g, label, r.removeFromTop (16), f.label (12.0f), 1.5f, juce::Justification::centred);
    }

    juce::Slider slider;

protected:
    juce::String label;
    float diameter;
    bool big;
    std::unique_ptr<APVTS::SliderAttachment> attachment;
};

//==============================================================================
/** Perilla grande de Nivel: sin AUTO GAIN es el OBJETIVO (dB RMS); con AUTO GAIN pasa a SALIDA (dB). */
class MainLevelKnob final : public juce::Component, private juce::Timer
{
public:
    explicit MainLevelKnob (UnityVocalProAudioProcessor& p)
        : proc (p),
          target (p.apvts, ids::target, "OBJETIVO", 176.0f, {}, true),
          output (p.apvts, ids::output, "SALIDA", 176.0f, {}, true)
    {
        addAndMakeVisible (target);
        addChildComponent (output);
        target.setInterceptsMouseClicks (true, true);
        startTimerHz (10);
        timerCallback();
    }

    void resized() override { target.setBounds (getLocalBounds()); output.setBounds (getLocalBounds()); }

    void paintOverChildren (juce::Graphics& g) override
    {
        using namespace theme;
        const auto& f = Fonts::get();
        const auto c = juce::Point<float> ((float) getWidth() * 0.5f, 88.0f);
        const auto& k = autoGain ? output : target;
        const float v = (float) k.slider.getValue();
        juce::String num = juce::String (v, 1).replace ("-", juce::String::fromUTF8 ("\xe2\x88\x92"));
        if (autoGain && v > 0.05f) num = "+" + num;
        g.setColour (text);
        g.setFont (f.number (20.0f));
        g.drawText (num, juce::Rectangle<float> (110, 24).withCentre ({ c.x, c.y - 8 }), juce::Justification::centred);
        g.setColour (mint);
        drawSpaced (g, autoGain ? "dB" : "dB RMS", juce::Rectangle<float> (100, 12).withCentre ({ c.x, c.y + 11 }), f.label (10.0f), 1.0f, juce::Justification::centred);
        g.setColour (muted);
        drawSpaced (g, autoGain ? "AUTO GAIN" : "OBJETIVO", juce::Rectangle<float> (100, 12).withCentre ({ c.x, c.y + 23 }), f.label (9.0f), 1.5f, juce::Justification::centred);
    }

private:
    void timerCallback() override
    {
        const bool ag = proc.apvts.getRawParameterValue (ids::autoGain)->load() > 0.5f;
        if (ag != autoGain || ! started)
        {
            autoGain = ag; started = true;
            target.setVisible (! ag);
            output.setVisible (ag);
        }
        repaint();
    }

    UnityVocalProAudioProcessor& proc;
    KnobControl target, output;
    bool autoGain = false, started = false;
};

//==============================================================================
/** Fader con boton de solo debajo (como splitS): S = escuchar solo esta parte. */
class SoloFader final : public juce::Component
{
public:
    SoloFader (APVTS& state, const juce::String& paramId, const juce::String& soloId, const juce::String& labelText, juce::Colour led)
        : label (labelText), colour (led)
    {
        slider.setSliderStyle (juce::Slider::LinearVertical);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.getProperties().set ("led", led.toString());
        slider.onValueChange = [this] { repaint(); };
        slider.setDoubleClickReturnValue (true, 0.0);
        addAndMakeVisible (slider);
        attachment = std::make_unique<APVTS::SliderAttachment> (state, paramId, slider);

        solo.setButtonText ("S");
        LookAndFeel3D::setStyle (solo, "chip");
        solo.getProperties().set ("fontSize", 12.0f);
        solo.getProperties().set ("tracking", 0.0f);
        solo.setClickingTogglesState (true);
        solo.setTooltip ("Solo: escucha solo " + labelText);
        addAndMakeVisible (solo);
        soloAttachment = std::make_unique<APVTS::ButtonAttachment> (state, soloId, solo);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        solo.setBounds (r.removeFromBottom (26).withSizeKeepingCentre (30, 24));
        r.removeFromBottom (36);
        slider.setBounds (r);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace theme;
        const auto& f = Fonts::get();
        auto r = getLocalBounds().toFloat().withTrimmedBottom (26).removeFromBottom (36);
        g.setColour (text);
        g.setFont (f.number (12.5f));
        g.drawText (slider.getTextFromValue (slider.getValue()), r.removeFromTop (18), juce::Justification::centred);
        g.setColour (colour.interpolatedWith (muted, 0.4f));
        drawSpaced (g, label, r.removeFromTop (16), f.label (12.0f), 2.0f, juce::Justification::centred);
    }

    juce::Slider slider;
    juce::TextButton solo;

private:
    juce::String label;
    juce::Colour colour;
    std::unique_ptr<APVTS::SliderAttachment> attachment;
    std::unique_ptr<APVTS::ButtonAttachment> soloAttachment;
};

//==============================================================================
/** Barra Bright / Dark (como splitS). En el centro = calibrado automatico para esta voz. */
class BrightnessSlider final : public juce::Component, private juce::Timer
{
public:
    explicit BrightnessSlider (UnityVocalProAudioProcessor& p) : proc (p)
    {
        auto& state = p.apvts;
        slider.setSliderStyle (juce::Slider::LinearVertical);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.getProperties().set ("led", theme::amber.toString());
        slider.setDoubleClickReturnValue (true, 0.0);
        slider.onValueChange = [this] { repaint(); };
        slider.setTooltip ("Bright/Dark: en el centro (AUTO) se calibra solo con tu voz. Arriba detecta solo las S mas brillantes; abajo detecta mas. Doble clic = AUTO");
        addAndMakeVisible (slider);
        attachment = std::make_unique<APVTS::SliderAttachment> (state, ids::brightness, slider);
        startTimerHz (30);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedTop (18).withTrimmedBottom (34);
        meterArea = r.removeFromLeft (16).toFloat();
        slider.setBounds (r);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace theme;
        const auto& f = Fonts::get();
        auto r = getLocalBounds().toFloat();
        g.setColour (muted);
        drawSpaced (g, "BRIGHT", r.removeFromTop (16), f.label (10.5f), 1.5f, juce::Justification::centred);
        auto bottom = r.removeFromBottom (34);
        drawSpaced (g, "DARK", bottom.removeFromTop (16), f.label (10.5f), 1.5f, juce::Justification::centred);
        const float v = (float) slider.getValue();
        g.setColour (std::abs (v) < 0.5f ? mint : amber);
        g.setFont (f.number (11.5f));
        g.drawText (std::abs (v) < 0.5f ? juce::String ("AUTO") : (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)), bottom, juce::Justification::centred);

        // barra de brillo en vivo (como splitS): azul = resto, naranja = lo que pasa del umbral (S)
        const auto sb = slider.getBounds().toFloat();
        auto slot = juce::Rectangle<float> (meterArea.getCentreX() - 4, sb.getY() + 4, 8, sb.getHeight() - 8);
        g.setColour (juce::Colour (0xff05080b)); g.fillRoundedRectangle (slot, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f)); g.drawRoundedRectangle (slot, 4.0f, 1.0f);
        if (level > -99.0f)
        {
            const float yLevel = sb.getY() + (float) slider.getPositionOfValue (level);
            const float yThr = sb.getY() + (float) slider.getPositionOfValue (v);
            auto bar = slot.reduced (1.5f).withTop (juce::jlimit (slot.getY() + 1.5f, slot.getBottom() - 1.5f, yLevel));
            auto restPart = bar.withTop (juce::jmax (bar.getY(), yThr));
            auto sPart = bar.withBottom (juce::jmax (bar.getY(), juce::jmin (bar.getBottom(), yThr)));
            g.setColour (blue.withAlpha (0.35f)); g.fillRoundedRectangle (restPart.expanded (2.0f), 3.0f);
            g.setColour (blue); g.fillRoundedRectangle (restPart, 2.5f);
            if (sPart.getHeight() > 0.5f)
            {
                g.setColour (amber.withAlpha (0.4f)); g.fillRoundedRectangle (sPart.expanded (2.0f), 3.0f);
                g.setColour (amber); g.fillRoundedRectangle (sPart, 2.5f);
            }
        }
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        // marca del punto calibrado (centro)
        const auto sb = slider.getBounds().toFloat();
        const float y = sb.getY() + 4 + (sb.getHeight() - 8) * 0.5f;
        g.setColour (theme::mint);
        g.fillRoundedRectangle (sb.getCentreX() + 7, y - 1.5f, 9, 3, 1.5f);
        g.fillRoundedRectangle (sb.getCentreX() - 16, y - 1.5f, 9, 3, 1.5f);
    }

    juce::Slider slider;

private:
    void timerCallback() override
    {
        // brillo de lo que suena ahora, en la misma escala de la barra (0 = calibrado de esta voz)
        const float hf = proc.status.nowBrightness.load();
        const float autoB = juce::jmax (0.01f, proc.status.liveAutoBrightness.load());
        float target = -100.0f;
        if (hf > 0.0f) target = juce::jlimit (-100.0f, 100.0f, std::log10 (hf / autoB) / 0.6f * 100.0f);
        const bool sounding = hf >= 0.0f;
        float next = level;
        if (! sounding) next = -100.0f;
        else if (target >= level || level < -99.0f) next = target;      // sube al instante
        else next = juce::jmax (target, level - 12.0f);                  // baja suave
        if (! sounding && level <= -99.0f) return;
        if (std::abs (next - level) > 0.2f || (! sounding)) { level = sounding ? next : -100.0f; repaint(); }
    }

    UnityVocalProAudioProcessor& proc;
    std::unique_ptr<APVTS::SliderAttachment> attachment;
    juce::Rectangle<float> meterArea;
    float level = -100.0f;
};

//==============================================================================
/** Tuerquita para mostrar / ocultar los ajustes avanzados (como en splitS). */
class GearButton final : public juce::Button
{
public:
    GearButton() : juce::Button ("avanzado") { setClickingTogglesState (true); setTooltip ("Ajustes avanzados de S (Tone/Noise y Crossfade)"); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        using namespace theme;
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colour (0xff0b1117)); g.fillRoundedRectangle (r, 6.0f);
        g.setColour (getToggleState() ? amber.withAlpha (0.8f) : border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
        const auto c = r.getCentre();
        const float ro = juce::jmin (r.getWidth(), r.getHeight()) * 0.34f, ri = ro * 0.72f;
        juce::Path gear;
        const int teeth = 8;
        for (int i = 0; i < teeth * 2; ++i)
        {
            const float a0 = juce::MathConstants<float>::twoPi * (float) i / (float) (teeth * 2);
            const float a1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / (float) (teeth * 2);
            const float rad = (i % 2 == 0) ? ro : ri;
            if (i == 0) gear.startNewSubPath (c.x + rad * std::sin (a0), c.y - rad * std::cos (a0));
            else gear.lineTo (c.x + rad * std::sin (a0), c.y - rad * std::cos (a0));
            gear.lineTo (c.x + rad * std::sin (a1), c.y - rad * std::cos (a1));
        }
        gear.closeSubPath();
        gear.addEllipse (juce::Rectangle<float> (ri * 0.9f, ri * 0.9f).withCentre (c));
        gear.setUsingNonZeroWinding (false);
        juce::Colour col = getToggleState() ? amber : (over ? theme::text : theme::muted);
        if (down) col = col.darker (0.2f);
        g.setColour (col);
        g.fillPath (gear);
    }
};

//==============================================================================
class FaderControl final : public juce::Component
{
public:
    FaderControl (APVTS& state, const juce::String& paramId, const juce::String& labelText, juce::Colour led)
        : label (labelText)
    {
        slider.setSliderStyle (juce::Slider::LinearVertical);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.getProperties().set ("led", led.toString());
        slider.onValueChange = [this] { repaint(); };
        addAndMakeVisible (slider);
        attachment = std::make_unique<APVTS::SliderAttachment> (state, paramId, slider);
    }

    void resized() override { slider.setBounds (getLocalBounds().withTrimmedBottom (40)); }

    void paint (juce::Graphics& g) override
    {
        using namespace theme;
        const auto& f = Fonts::get();
        auto r = getLocalBounds().toFloat().removeFromBottom (38);
        g.setColour (text);
        g.setFont (f.number (13.0f));
        g.drawText (slider.getTextFromValue (slider.getValue()), r.removeFromTop (18), juce::Justification::centred);
        g.setColour (muted);
        drawSpaced (g, label, r.removeFromTop (16), f.label (12.0f), 2.0f, juce::Justification::centred);
    }

    juce::Slider slider;

private:
    juce::String label;
    std::unique_ptr<APVTS::SliderAttachment> attachment;
};

//==============================================================================
/** Selector segmentado (ARA/TRANSFER/LIVE, Frase/Silaba) atado a un parametro de eleccion. */
class SegmentedChoice final : public juce::Component
{
public:
    SegmentedChoice (APVTS& state, const juce::String& paramId, const juce::StringArray& labels, float fontSize = 12.0f)
    {
        auto* param = state.getParameter (paramId);
        for (int i = 0; i < labels.size(); ++i)
        {
            auto* b = buttons.add (new juce::TextButton (labels[i]));
            LookAndFeel3D::setStyle (*b, "segment");
            b->getProperties().set ("fontSize", fontSize);
            b->setClickingTogglesState (false);
            b->onClick = [this, i] { attachment->setValueAsCompleteGesture ((float) i); };
            addAndMakeVisible (b);
        }
        attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float v)
        {
            const int sel = juce::roundToInt (v);
            for (int i = 0; i < buttons.size(); ++i) buttons[i]->setToggleState (i == sel, juce::dontSendNotification);
        });
        attachment->sendInitialUpdate();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::well);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawHorizontalLine ((int) r.getBottom() - 1, r.getX() + 8, r.getRight() - 8);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        const int w = r.getWidth() / juce::jmax (1, buttons.size());
        for (auto* b : buttons) b->setBounds (r.removeFromLeft (w));
    }

private:
    juce::OwnedArray<juce::TextButton> buttons;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
class SwitchControl final : public juce::Component
{
public:
    SwitchControl (APVTS& state, const juce::String& paramId, const juce::String& text)
    {
        button.setButtonText (text);
        addAndMakeVisible (button);
        attachment = std::make_unique<APVTS::ButtonAttachment> (state, paramId, button);
    }
    void resized() override { button.setBounds (getLocalBounds()); }
    juce::ToggleButton button;
private:
    std::unique_ptr<APVTS::ButtonAttachment> attachment;
};

//==============================================================================
/** Medidores IN / GAIN / OUT con LEDs segmentados. */
class MeterPanel final : public juce::Component, private juce::Timer
{
public:
    explicit MeterPanel (UnityVocalProAudioProcessor& p) : proc (p) { startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        using namespace theme;
        const auto& f = Fonts::get();
        auto r = getLocalBounds().toFloat();
        drawModule (g, r, {}, {}, {});
        auto inner = r.reduced (10, 12);
        const float colW = inner.getWidth() / 3.0f;

        auto column = [&] (int idx, const juce::String& name, float valueDb, bool isGain)
        {
            auto col = juce::Rectangle<float> (inner.getX() + colW * (float) idx, inner.getY(), colW, inner.getHeight());
            g.setColour (muted);
            drawSpaced (g, name, col.removeFromTop (16), f.label (12.0f), 3.0f, juce::Justification::centred);
            auto num = col.removeFromBottom (18);
            col.removeFromBottom (6);
            col.removeFromTop (6);

            if (isGain)
            {
                auto bar = juce::Rectangle<float> (10, col.getHeight()).withCentre (col.getCentre());
                g.setColour (well); g.fillRoundedRectangle (bar, 3.0f);
                g.setColour (silence); g.fillRect (bar.getX(), bar.getCentreY() - 1, bar.getWidth(), 2.0f);
                const float frac = juce::jlimit (-1.0f, 1.0f, valueDb / 12.0f) * 0.5f;
                auto fill = frac >= 0 ? bar.withTop (bar.getCentreY() - bar.getHeight() * frac).withBottom (bar.getCentreY())
                                      : bar.withTop (bar.getCentreY()).withBottom (bar.getCentreY() - bar.getHeight() * frac);
                for (int i = 3; i >= 1; --i) { g.setColour (mint.withAlpha (0.08f * (float) (4 - i))); g.fillRect (fill.expanded ((float) i, 0)); }
                g.setColour (mint); g.fillRect (fill);
                g.setColour (mint);
            }
            else
            {
                for (int k = 0; k < 2; ++k)
                {
                    auto bar = juce::Rectangle<float> (10, col.getHeight()).withCentre ({ col.getCentreX() + (k == 0 ? -6.5f : 6.5f), col.getCentreY() });
                    g.setColour (well); g.fillRoundedRectangle (bar, 3.0f);
                    const float prop = juce::jlimit (0.0f, 1.0f, (valueDb + 60.0f) / 60.0f);
                    auto fill = bar.withTop (bar.getBottom() - bar.getHeight() * prop);
                    juce::ColourGradient grad (blue, 0, bar.getBottom(), amber, 0, bar.getY(), false);
                    grad.addColour (0.70, mint);
                    g.setGradientFill (grad);
                    g.fillRect (fill);
                    g.setColour (well); // segmentos tipo LED
                    for (float y = bar.getBottom() - 4; y > bar.getY(); y -= 4.0f) g.fillRect (bar.getX(), y, bar.getWidth(), 1.0f);
                }
                g.setColour (text);
            }
            g.setFont (f.number (12.0f));
            const juce::String v = valueDb <= -149.0f ? "-inf" : (isGain && valueDb > 0 ? "+" : "") + juce::String (valueDb, 1);
            g.drawText (v.replace ("-", juce::String::fromUTF8 ("\xe2\x88\x92")), num, juce::Justification::centred);
        };

        column (0, "IN", inDb, false);
        column (1, "GAIN", gainDb, true);
        column (2, "OUT", outDb, false);
    }

private:
    void timerCallback() override
    {
        auto smooth = [] (float& v, float target) { v += (target > v ? 0.6f : 0.25f) * (target - v); };
        smooth (inDb, proc.meterInDb.load());
        smooth (outDb, proc.meterOutDb.load());
        gainDb += 0.4f * (proc.meterGainDb.load() - gainDb);
        repaint();
    }

    UnityVocalProAudioProcessor& proc;
    float inDb = -150.0f, outDb = -150.0f, gainDb = 0.0f;
};

//==============================================================================
/** Editor de onda: la toma completa (ARA / Transfer) con frases, S, silencios y curva de ganancia.
    En Live muestra el historial de los ultimos segundos. */
class WaveformView final : public juce::Component, private juce::Timer
{
public:
    explicit WaveformView (UnityVocalProAudioProcessor& p) : proc (p) { startTimerHz (30); }

    bool showLevel = true, showSilence = true, showS = true;

    void paint (juce::Graphics& g) override;
    void resized() override { invalidate(); }
    /** Vuelve a dibujar la onda (cambio de datos o de capas visibles). */
    void invalidate() { cacheValid = false; repaint(); }

private:
    void paintContent (juce::Graphics& g);
    juce::Rectangle<float> plotArea() const;

    void timerCallback() override
    {
        const int v = proc.displayVersion.load();
        const int st = proc.status.state.load();
        const double ph = proc.status.playheadSec.load();
        if (std::abs (ph - lastPlayhead) > 0.004 || (ph < 0.0) != (lastPlayhead < 0.0))
        {
            lastPlayhead = ph;
            if (st != UnityVocalProAudioProcessor::stateLive) repaint();
        }
        if (st == UnityVocalProAudioProcessor::stateLive)
        {
            history[(size_t) histPos] = { proc.meterInDb.load(), proc.meterGainDb.load() };
            histPos = (histPos + 1) % (int) history.size();
            repaint();
        }
        else if (v != lastVersion || st != lastState)
        {
            lastVersion = v; lastState = st;
            data = proc.getDisplayData();
            invalidate();
        }
    }

    UnityVocalProAudioProcessor& proc;
    std::shared_ptr<const UnityVocalProAudioProcessor::DisplayData> data;
    int lastVersion = -1, lastState = -1;
    std::array<std::pair<float, float>, 240> history {};
    int histPos = 0;
    juce::Image cache;
    bool cacheValid = false;
    float cacheScale = 0.0f;
    double lastPlayhead = -1.0;
};
} // namespace uvp
