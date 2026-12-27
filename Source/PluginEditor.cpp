// Unity Vocal Pro - Peace Audio Labs
#include "PluginEditor.h"

using namespace uvp;
using namespace uvp::theme;

namespace
{
    const juce::String minus = juce::String::fromUTF8 ("\xe2\x88\x92");
    const juce::String dot   = juce::String::fromUTF8 ("\xc2\xb7");
    juce::String fmtDb (float v, int dec = 1) { return juce::String (v, dec).replace ("-", minus); }

    /** Boton de encendido (bypass) con icono LED. */
    class PowerButton final : public juce::Button
    {
    public:
        PowerButton() : juce::Button ("Bypass") { setClickingTogglesState (true); setTooltip ("Bypass: compara con la voz original"); }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            getLookAndFeel().drawButtonBackground (g, *this, {}, over, down);
            const bool bypassed = getToggleState();
            auto r = getLocalBounds().toFloat().withTrimmedBottom (4).translated (0, down ? 3.0f : 0.0f);
            const auto c = r.getCentre();
            juce::Path p;
            p.addCentredArc (c.x, c.y + 1, 7.5f, 7.5f, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
            p.startNewSubPath (c.x, c.y - 8); p.lineTo (c.x, c.y);
            const auto col = bypassed ? dim : mint;
            if (! bypassed) { g.setColour (col.withAlpha (0.25f)); g.strokePath (p, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
            g.setColour (col);
            g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    };

    /** Barra "Rango sano" con el marcador de la referencia encontrada. */
    class RangeBar final : public juce::Component, private juce::Timer
    {
    public:
        explicit RangeBar (UnityVocalProAudioProcessor& p) : proc (p) { startTimerHz (8); }
        void paint (juce::Graphics& g) override
        {
            const auto& f = Fonts::get();
            auto r = getLocalBounds().toFloat();
            g.setColour (well); g.fillRoundedRectangle (r, 8.0f);
            g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
            auto inner = r.reduced (10, 0);
            g.setColour (muted);
            drawSpaced (g, "RANGO SANO", inner.removeFromLeft (92), f.label (11.0f), 2.0f, juce::Justification::centredLeft);
            g.setColour (textSoft);
            g.setFont (f.number (11.0f));
            g.drawText (fmtDb (hMin, 0) + " " + juce::String::fromUTF8 ("\xe2\x80\xa6") + " " + fmtDb (hMax, 0) + " dB RMS", inner.removeFromRight (122), juce::Justification::centredRight);
            auto bar = inner.reduced (6, 0).withSizeKeepingCentre (inner.getWidth() - 12, 8);
            g.setColour (track); g.fillRoundedRectangle (bar, 4.0f);
            auto mapX = [&] (float db) { return bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 20.0f) / 15.0f); };
            auto zone = juce::Rectangle<float> (mapX (hMin), bar.getY(), mapX (hMax) - mapX (hMin), bar.getHeight());
            g.setGradientFill (brandGradient (zone.getX(), 0, zone.getRight(), 0));
            g.setOpacity (0.6f); g.fillRoundedRectangle (zone, 4.0f); g.setOpacity (1.0f);
            if (ref > -100.0f)
            {
                auto m = juce::Rectangle<float> (4, 16).withCentre ({ mapX (ref), bar.getCentreY() });
                g.setColour (mint.withAlpha (0.35f)); g.fillRoundedRectangle (m.expanded (3), 3.0f);
                g.setColour (text); g.fillRoundedRectangle (m, 2.0f);
            }
        }
    private:
        void timerCallback() override
        {
            const float a = proc.apvts.getRawParameterValue (ids::healthyMin)->load();
            const float b = proc.apvts.getRawParameterValue (ids::healthyMax)->load();
            const float rf = proc.status.referenceDb.load();
            if (std::abs (a - hMin) > 1.0e-4f || std::abs (b - hMax) > 1.0e-4f || std::abs (rf - ref) > 0.05f)
            { hMin = juce::jmin (a, b); hMax = juce::jmax (a, b); ref = rf; repaint(); }
        }
        UnityVocalProAudioProcessor& proc;
        float hMin = -12.0f, hMax = -9.0f, ref = -150.0f;
    };
}

//==============================================================================
class UnityVocalProAudioProcessorEditor::Canvas final : public juce::Component
{
public:
    explicit Canvas (UnityVocalProAudioProcessor& p)
        : proc (p),
          mode (p.apvts, ids::mode, { "ARA", "TRANSFER", "LIVE" }),
          latency (p.apvts, ids::latencyProfile, { "MEZCLA", juce::String::fromUTF8 ("GRABACI\xc3\x93N") }, 11.0f),
          resolution (p.apvts, ids::resolution, { "Frase", juce::String::fromUTF8 ("S\xc3\xadlaba") }, 12.0f),
          wave (p), meters (p), rangeBar (p), target (p),
          speed (p.apvts, ids::speed, "VELOCIDAD", 64.0f),
          smooth (p.apvts, ids::smoothing, "SUAVIZADO", 64.0f),
          range (p.apvts, ids::maxRange, juce::String::fromUTF8 ("RANGO M\xc3\x81X."), 64.0f),
          ceiling (p.apvts, ids::peakCeiling, "TECHO DE PICOS", 64.0f),
          atten (p.apvts, ids::attenuation, juce::String::fromUTF8 ("ATENUACI\xc3\x93N"), 72.0f),
          fade (p.apvts, ids::fade, "FUNDIDO", 72.0f),
          protect (p.apvts, ids::protection, juce::String::fromUTF8 ("PROTECCI\xc3\x93N"), 72.0f),
          sens (p.apvts, ids::sensitivity, "SENSIBILIDAD", 64.0f, amber),
          rest (p.apvts, ids::restGain, "RESTO", mint),
          sFader (p.apvts, ids::sGain, "S", amber),
          ambience (p.apvts, ids::keepAmbience, "Mantener ambiente de sala"),
          hardCut (p.apvts, ids::hardCut, juce::String::fromUTF8 ("Corte total (\xe2\x88\x92\xe2\x88\x9e)")),
          cleanSwitch (p.apvts, ids::cleanOn, {})
    {
        logo = juce::ImageCache::getFromMemory (BinaryData::unityonda_png, BinaryData::unityonda_pngSize);

        for (auto* c : std::initializer_list<juce::Component*> { &mode, &latency, &resolution, &wave, &meters, &rangeBar, &target,
                                                                 &speed, &smooth, &range, &ceiling, &atten, &fade, &protect, &sens,
                                                                 &rest, &sFader, &ambience, &hardCut, &cleanSwitch })
            addAndMakeVisible (c);

        // ---- preset, A/B y bypass
        preset.addItemList (UnityVocalProAudioProcessor::getFactoryPresetNames(), 1);
        preset.setTextWhenNothingSelected ("Personalizado");
        preset.onChange = [this] { proc.loadFactoryPreset (preset.getSelectedId() - 1); };
        addAndMakeVisible (preset);

        abButton.setButtonText ("A | B");
        abButton.setTooltip ("Compara dos ajustes: guarda el actual y cambia al otro");
        abButton.onClick = [this]
        {
            proc.switchAB();
            abButton.setToggleState (proc.getActiveAB() == 1, juce::dontSendNotification);
            abButton.setButtonText (proc.getActiveAB() == 0 ? "A | B" : "B | A");
        };
        addAndMakeVisible (abButton);

        addAndMakeVisible (power);
        powerAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ids::bypass, power);

        // ---- capas visibles del editor de onda
        auto chip = [this] (juce::TextButton& b, const juce::String& t, bool& flag)
        {
            b.setButtonText (t);
            LookAndFeel3D::setStyle (b, "chip");
            b.getProperties().set ("fontSize", 11.0f);
            b.getProperties().set ("tracking", 1.0f);
            b.setClickingTogglesState (true);
            b.setToggleState (true, juce::dontSendNotification);
            b.onClick = [this, &b, &flag] { flag = b.getToggleState(); wave.repaint(); };
            addAndMakeVisible (b);
        };
        chip (chipLevel, "NIVEL", wave.showLevel);
        chip (chipSilence, "SILENCIOS", wave.showSilence);
        chip (chipS, "S", wave.showS);

        // ---- AUTO del objetivo
        autoChip.setButtonText ("AUTO");
        LookAndFeel3D::setStyle (autoChip, "chip");
        autoChip.getProperties().set ("fontSize", 11.0f);
        autoChip.setClickingTogglesState (true);
        autoChip.setTooltip ("Objetivo automatico: usa la frase sana que encontro el plugin");
        addAndMakeVisible (autoChip);
        autoAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ids::autoTarget, autoChip);

        // ---- limpieza de sala
        cleanFader.setSliderStyle (juce::Slider::LinearHorizontal);
        cleanFader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        cleanFader.onValueChange = [this] { repaint (cleanBox.toNearestInt()); };
        addAndMakeVisible (cleanFader);
        cleanAttachment = std::make_unique<APVTS::SliderAttachment> (proc.apvts, ids::cleanAmount, cleanFader);

        // ---- escuchar S
        listenS.setButtonText ("ESCUCHAR S");
        LookAndFeel3D::setStyle (listenS, "amber");
        listenS.getProperties().set ("fontSize", 12.0f);
        listenS.setClickingTogglesState (true);
        addAndMakeVisible (listenS);
        listenAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ids::listenS, listenS);

        // ---- pie: aplicar (procesar on/off) y analizar
        apply.setButtonText ("APLICAR");
        apply.setTooltip ("Encendido: la voz sale procesada. Apagado: voz original (igual que el boton de encendido)");
        apply.getProperties().set ("fontSize", 13.0f);
        apply.setClickingTogglesState (true);
        apply.onClick = [this] { if (auto* b = proc.apvts.getParameter (ids::bypass)) b->setValueNotifyingHost (apply.getToggleState() ? 0.0f : 1.0f); };
        bypassAttachment = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter (ids::bypass),
                                                                         [this] (float v) { apply.setToggleState (v < 0.5f, juce::dontSendNotification); });
        bypassAttachment->sendInitialUpdate();
        addAndMakeVisible (apply);

        analyse.setButtonText ("ANALIZAR PISTA");
        LookAndFeel3D::setStyle (analyse, "primary");
        analyse.getProperties().set ("fontSize", 13.0f);
        analyse.onClick = [this] { proc.analyseButtonPressed(); };
        addAndMakeVisible (analyse);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& f = Fonts::get();
        g.setGradientFill (juce::ColourGradient (bgTop, (float) kWidth * 0.5f, 0, juce::Colour (0xff080c11), (float) kWidth * 0.5f, (float) kHeight, true));
        g.fillAll();

        // ---- cabecera
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff111a25), 0, 0, juce::Colour (0xff0c131b), 0, 72, false));
        g.fillRect (0, 0, kWidth, 72);
        g.setColour (borderLo); g.drawHorizontalLine (72, 0, (float) kWidth);
        if (logo.isValid()) g.drawImage (logo, juce::Rectangle<float> (22, 10, 52, 52), juce::RectanglePlacement::centred);

        const auto titleFont = f.ui (27.0f, true);
        float x = 88.0f;
        auto word = [&] (const juce::String& w, juce::Colour c)
        {
            juce::GlyphArrangement wg; wg.addLineOfText (titleFont, w, 0, 0);
            for (int i = 0; i < wg.getNumGlyphs(); ++i) wg.getGlyph (i).moveBy (5.0f * (float) i, 0);
            const float w0 = wg.getBoundingBox (0, -1, true).getWidth();
            wg.moveRangeOfGlyphs (0, -1, x, 40.0f);
            g.setColour (c);
            wg.draw (g);
            x += w0 + 5.0f;
        };
        word ("UNITY", text);
        word ("VOCAL", cyan);
        x += 8.0f;
        word ("PRO", mint);
        g.setColour (juce::Colour (0xff7e93a8));
        drawSpaced (g, "ARA VOCAL LEVELER  " + dot + "  SOFT GATE  " + dot + "  SIBILANCE", { 88, 46, 320, 16 }, f.label (10.5f), 3.0f, juce::Justification::centredLeft);

        g.setColour (juce::Colour (0xff1f2b39)); g.fillRect (1092, 18, 1, 36);
        g.setColour (juce::Colour (0xff7e93a8));
        drawSpaced (g, "DESIGNED BY", { 1100, 12, 154, 12 }, f.label (9.5f), 3.0f, juce::Justification::centredRight);
        {
            juce::GlyphArrangement sig; sig.addLineOfText (f.signature (32.0f), "Nacho Peace", 0, 0);
            const auto bb = sig.getBoundingBox (0, -1, true);
            sig.moveRangeOfGlyphs (0, -1, 1252.0f - bb.getRight(), 54.0f);
            g.setGradientFill (brandGradient (1252.0f - bb.getWidth(), 0, 1252.0f, 0));
            sig.draw (g);
        }

        // marco 3D del selector de presets
        {
            auto face = juce::Rectangle<float> (708, 16, 244, 40);
            g.setColour (juce::Colour (0xff05080b)); g.fillRoundedRectangle (face.translated (0, 3), 9.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff18222e), 0, face.getY(), juce::Colour (0xff111922), 0, face.getBottom(), false));
            g.fillRoundedRectangle (face, 9.0f);
            g.setColour (juce::Colour (0xff243242)); g.drawRoundedRectangle (face, 9.0f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.06f)); g.drawHorizontalLine (17, 716, 944);
            g.setColour (muted);
            drawSpaced (g, "PRESET", { 720, 16, 60, 40 }, f.label (11.0f), 2.0f, juce::Justification::centredLeft);
        }

        // ---- panel del editor de onda
        drawModule (g, wavePanel, {}, {}, {});
        g.setColour (muted);
        drawSpaced (g, "PISTA  " + dot + "  LEAD VOX", { wavePanel.getX() + 14, wavePanel.getY() + 12, 140, 26 }, f.label (13.0f), 3.0f, juce::Justification::centredLeft);
        g.setColour (dim);
        g.setFont (f.number (11.0f));
        g.drawText (trackInfo, juce::Rectangle<float> (wavePanel.getX() + 158, wavePanel.getY() + 12, 220, 26), juce::Justification::centredLeft);
        auto badge = juce::Rectangle<float> (wavePanel.getX() + 384, wavePanel.getY() + 15, 118, 20);
        g.setColour (juce::Colour (0xff0e2128)); g.fillRoundedRectangle (badge, 5.0f);
        g.setColour (juce::Colour (0xff22434d)); g.drawRoundedRectangle (badge, 5.0f, 1.0f);
        g.setColour (mint); g.setFont (f.number (10.5f));
        g.drawText (latencyText, badge, juce::Justification::centred);

        // leyenda (en Live su lugar lo ocupa el selector Mezcla / Grabacion)
        if (! latency.isVisible())
        {
            float lx = 1082.0f;
            const std::pair<const char*, juce::Colour> items[] = { { "Objetivo", text }, { "Ganancia", mint }, { "Silencio suave", silence }, { "S", amber }, { "Voz", cyan } };
            g.setFont (f.ui (11.5f));
            for (auto& it : items)
            {
                const juce::String name = it.first;
                juce::GlyphArrangement lg; lg.addLineOfText (g.getCurrentFont(), name, 0, 0);
                const float tw = lg.getBoundingBox (0, -1, true).getWidth();
                lx -= tw;
                g.setColour (muted);
                g.drawText (name, juce::Rectangle<float> (lx, 104, tw + 2, 24), juce::Justification::centredLeft);
                lx -= 20.0f;
                if (name == "Objetivo")
                {
                    g.setColour (it.second);
                    for (int k = 0; k < 3; ++k) g.fillRect (lx + (float) k * 5.5f, 115.0f, 3.5f, 2.0f);
                }
                else
                {
                    g.setColour (it.second);
                    g.fillRoundedRectangle (lx, name == "Ganancia" ? 115.0f : 114.5f, 14.0f, name == "Ganancia" ? 2.0f : 3.0f, 1.5f);
                }
                lx -= 12.0f;
            }
        }

        // ---- modulos
        drawModule (g, levelPanel, mint, "NIVEL", "solo ganancia");
        drawModule (g, gatePanel, blue, "SILENCIOS Y RUIDO", {});
        g.setColour (dim); g.setFont (f.ui (12.0f));
        g.drawText ("huella de ruido: auto", juce::Rectangle<float> (gatePanel.getX(), gatePanel.getY() + 14, gatePanel.getWidth() - 18, 18), juce::Justification::centredRight);
        drawModule (g, sibPanel, amber, "S " + dot + " SIBILANCIAS", "solo volumen");

        // caja de limpieza
        g.setColour (juce::Colour (0xff0a1016)); g.fillRoundedRectangle (cleanBox, 10.0f);
        g.setColour (borderLo); g.drawRoundedRectangle (cleanBox, 10.0f, 1.0f);
        g.setColour (textSoft);
        drawSpaced (g, "LIMPIEZA DE SALA", { cleanBox.getX() + 12, cleanBox.getY() + 8, 160, 18 }, f.label (12.0f), 2.0f, juce::Justification::centredLeft);
        g.setColour (dim); g.setFont (f.ui (11.0f));
        g.drawText ("tipo NS", juce::Rectangle<float> (cleanBox.getX() + 152, cleanBox.getY() + 8, 60, 18), juce::Justification::centredLeft);
        g.setColour (mint); g.setFont (f.number (12.0f));
        g.drawText (juce::String (juce::roundToInt (cleanFader.getValue())) + "%", juce::Rectangle<float> (cleanBox.getRight() - 104, cleanBox.getY() + 8, 52, 18), juce::Justification::centredRight);

        // ---- pie
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0c131b), 0, 776, juce::Colour (0xff0a1016), 0, (float) kHeight, false));
        g.fillRect (0, 776, kWidth, kHeight - 776);
        g.setColour (borderLo); g.drawHorizontalLine (776, 0, (float) kWidth);
        g.setColour (text);
        drawSpaced (g, "UNITY", { 24, 797, 70, 24 }, f.ui (14.0f, true), 3.0f, juce::Justification::centredLeft);
        g.setColour (mint);
        drawSpaced (g, "VOCAL PRO", { 90, 797, 110, 24 }, f.ui (14.0f, true), 3.0f, juce::Justification::centredLeft);
        g.setColour (dim); g.setFont (f.number (11.0f));
        g.drawText ("v" + juce::String (JucePlugin_VersionString), juce::Rectangle<float> (206, 797, 60, 24), juce::Justification::centredLeft);
        g.setColour (muted); g.setFont (f.ui (13.0f));
        g.drawText ("Ganancia pura " + dot + " Sin compresi" + juce::String::fromUTF8 ("\xc3\xb3") + "n " + dot + " Sin limitaci" + juce::String::fromUTF8 ("\xc3\xb3") + "n",
                    juce::Rectangle<float> (278, 797, 440, 24), juce::Justification::centredLeft);
        g.setColour (textSoft);
        drawSpaced (g, "PEACE AUDIO LABS", { 1084, 797, 172, 24 }, f.heavy (13.0f), 3.0f, juce::Justification::centredRight);
    }

    void resized() override
    {
        mode.setBounds (396, 16, 280, 40);
        preset.setBounds (782, 16, 166, 40);
        abButton.setBounds (964, 16, 66, 44);
        power.setBounds (1040, 16, 42, 44);

        wavePanel = { 20, 88, 1076, 334 };
        chipLevel.setBounds (540, 104, 60, 24);
        chipSilence.setBounds (606, 104, 88, 24);
        chipS.setBounds (700, 104, 32, 24);
        latency.setBounds (876, 100, 206, 30);
        wave.setBounds (34, 140, 1048, 270);
        meters.setBounds (1110, 88, 150, 334);

        levelPanel = { 20, 436, 466, 326 };
        gatePanel  = { 500, 436, 373, 326 };
        sibPanel   = { 887, 436, 373, 326 };

        autoChip.setBounds (282, 448, 52, 24);
        resolution.setBounds (340, 444, 128, 32);
        rangeBar.setBounds (38, 484, 430, 26);
        target.setBounds (38, 520, 176, 196);
        speed.setBounds (232, 522, 118, 100);   smooth.setBounds (350, 522, 118, 100);
        range.setBounds (232, 630, 118, 100);   ceiling.setBounds (350, 630, 118, 100);

        atten.setBounds (518, 482, 112, 108);  fade.setBounds (630, 482, 112, 108);  protect.setBounds (742, 482, 112, 108);
        cleanBox = { 518, 598, 337, 72 };
        cleanSwitch.setBounds (812, 604, 40, 22);
        cleanFader.setBounds (528, 634, 317, 28);
        ambience.setBounds (518, 682, 337, 24);
        hardCut.setBounds (518, 714, 337, 24);

        rest.setBounds (905, 478, 64, 266);
        sFader.setBounds (985, 478, 64, 266);
        sens.setBounds (1086, 520, 140, 100);
        listenS.setBounds (1088, 650, 136, 44);

        apply.setBounds (760, 786, 122, 46);
        analyse.setBounds (894, 786, 180, 46);
    }

    void refresh()
    {
        auto& s = proc.status;
        const auto m = (Mode) juce::roundToInt (proc.apvts.getRawParameterValue (ids::mode)->load());
        const bool bound = s.araBound.load();
        const int st = s.state.load();
        const double fs = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;

        juce::String info;
        if (auto d = proc.getDisplayData(); d != nullptr && st != UnityVocalProAudioProcessor::stateLive)
            info << (int) d->durationSec / 60 << ":" << juce::String ((int) d->durationSec % 60).paddedLeft ('0', 2) << "  " << dot << "  ";
        info << juce::String (fs / 1000.0, 1) << " kHz  " << dot << "  "
             << (bound ? "ARA" : (m == Mode::transfer ? "Transfer" : (m == Mode::live ? "Live" : "Live (DAW sin ARA)")));
        const int latS = s.latencySamples.load();
        const auto lat = "LATENCIA " + juce::String (1000.0 * latS / fs, latS == 0 ? 0 : 1) + " ms";

        const bool liveVisible = ! bound && m != Mode::transfer;
        latency.setVisible (liveVisible);

        juce::String an = "ANALIZAR PISTA";
        if (! bound && m == Mode::transfer && st == UnityVocalProAudioProcessor::stateCapturing) an = "DETENER Y ANALIZAR";
        else if (liveVisible) an = "REAPRENDER";
        if (an != analyse.getButtonText()) analyse.setButtonText (an);

        if (latency.isVisible() != lastLiveVisible) { lastLiveVisible = latency.isVisible(); repaint (wavePanel.withHeight (50).toNearestInt()); }
        if (info != trackInfo || lat != latencyText)
        {
            trackInfo = info; latencyText = lat;
            repaint (wavePanel.withHeight (50).toNearestInt());
        }
    }

private:
    UnityVocalProAudioProcessor& proc;
    juce::Image logo;
    SegmentedChoice mode, latency, resolution;
    juce::ComboBox preset;
    juce::TextButton abButton;
    PowerButton power;
    std::unique_ptr<APVTS::ButtonAttachment> powerAttachment;

    WaveformView wave;
    MeterPanel meters;
    juce::TextButton chipLevel, chipSilence, chipS;
    RangeBar rangeBar;
    TargetKnob target;
    juce::TextButton autoChip;
    std::unique_ptr<APVTS::ButtonAttachment> autoAttachment;
    KnobControl speed, smooth, range, ceiling, atten, fade, protect, sens;
    FaderControl rest, sFader;
    SwitchControl ambience, hardCut, cleanSwitch;
    juce::Slider cleanFader;
    std::unique_ptr<APVTS::SliderAttachment> cleanAttachment;
    juce::TextButton listenS;
    std::unique_ptr<APVTS::ButtonAttachment> listenAttachment;
    juce::TextButton apply, analyse;
    std::unique_ptr<juce::ParameterAttachment> bypassAttachment;

    juce::Rectangle<float> wavePanel, levelPanel, gatePanel, sibPanel, cleanBox;
    juce::String trackInfo, latencyText;
    bool lastLiveVisible = false;
};

//==============================================================================
UnityVocalProAudioProcessorEditor::UnityVocalProAudioProcessorEditor (UnityVocalProAudioProcessor& p)
    : AudioProcessorEditor (&p),
     #if JucePlugin_Enable_ARA
      AudioProcessorEditorARAExtension (&p),
     #endif
      proc (p)
{
    setLookAndFeel (&laf);
    canvas = std::make_unique<Canvas> (p);
    addAndMakeVisible (*canvas);
    canvas->setBounds (0, 0, kWidth, kHeight);
    canvas->sendLookAndFeelChange();

    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio ((double) kWidth / kHeight);
        c->setSizeLimits (kWidth * 3 / 4, kHeight * 3 / 4, kWidth * 3 / 2, kHeight * 3 / 2);
    }
    setSize (kWidth * 4 / 5, kHeight * 4 / 5);
    startTimerHz (10);
}

UnityVocalProAudioProcessorEditor::~UnityVocalProAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

void UnityVocalProAudioProcessorEditor::resized()
{
    const float scale = (float) getWidth() / (float) kWidth;
    canvas->setTransform (juce::AffineTransform::scale (scale));
}

void UnityVocalProAudioProcessorEditor::timerCallback()
{
    canvas->refresh();
}
