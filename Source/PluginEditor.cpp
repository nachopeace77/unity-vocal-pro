// Unity Vocal Pro - Peace Audio Labs
#include "PluginEditor.h"

using namespace uvp;
using namespace uvp::theme;

namespace
{
    const juce::String minus = juce::String::fromUTF8 ("\xe2\x88\x92");
    const juce::String dot   = juce::String::fromUTF8 ("\xc2\xb7");
    const juce::String arrow = juce::String::fromUTF8 ("\xe2\x86\x92");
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

    /** Nivel: donde esta tu voz (ENTRADA) y a donde la lleva el plugin (SALIDA), con la zona sana de referencia.
        Los bordes de la zona se pueden arrastrar. */
    class LevelBar final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        explicit LevelBar (UnityVocalProAudioProcessor& p) : proc (p)
        {
            startTimerHz (8);
            setTooltip ("ENTRADA: nivel tipico de tu voz.  SALIDA: arrastrala para poner el objetivo (con AUTO GAIN, la salida).  Zona: rango sano de referencia (arrastra sus bordes).");
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        }

        void paint (juce::Graphics& g) override
        {
            const auto& f = Fonts::get();
            auto r = getLocalBounds().toFloat();
            g.setColour (well); g.fillRoundedRectangle (r, 8.0f);
            g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
            auto inner = r.reduced (10, 0);
            auto textArea = inner.removeFromRight (170);
            g.setFont (f.number (11.0f));
            if (inDb > -100.0f)
            {
                g.setColour (muted);
                g.drawText (fmtDb (inDb), textArea.removeFromLeft (44), juce::Justification::centredRight);
                g.drawText (arrow, textArea.removeFromLeft (22), juce::Justification::centred);
                g.setColour (mint);
                g.drawText (fmtDb (outDb) + " dB RMS", textArea, juce::Justification::centredLeft);
            }
            else
            {
                g.setColour (muted);
                g.drawText ("analiza la pista", textArea, juce::Justification::centredLeft);
            }

            bar = inner.reduced (6, 0).withSizeKeepingCentre (inner.getWidth() - 12, 8);
            g.setColour (track); g.fillRoundedRectangle (bar, 4.0f);
            auto zone = juce::Rectangle<float> (mapX (hMin), bar.getY(), mapX (hMax) - mapX (hMin), bar.getHeight());
            g.setGradientFill (brandGradient (zone.getX(), 0, zone.getRight(), 0));
            g.setOpacity (0.45f); g.fillRoundedRectangle (zone, 4.0f); g.setOpacity (1.0f);
            g.setColour (dim); g.setFont (f.number (9.0f));
            for (int db = -40; db <= 0; db += 10)
                g.drawText (db == 0 ? juce::String ("0") : fmtDb ((float) db, 0), juce::Rectangle<float> (28, 10).withCentre ({ mapX ((float) db), bar.getBottom() + 8 }), juce::Justification::centred);

            auto marker = [&] (float db, juce::Colour c, bool big)
            {
                auto m = juce::Rectangle<float> (big ? 4.0f : 3.0f, big ? 18.0f : 14.0f).withCentre ({ mapX (db), bar.getCentreY() });
                g.setColour (c.withAlpha (0.35f)); g.fillRoundedRectangle (m.expanded (3), 3.0f);
                g.setColour (c); g.fillRoundedRectangle (m, 2.0f);
            };
            if (inDb > -100.0f)
            {
                g.setColour (mint.withAlpha (0.5f));
                g.drawLine (mapX (inDb), bar.getCentreY(), mapX (outDb), bar.getCentreY(), 2.0f);
                marker (inDb, muted, false);
                marker (outDb, mint, true);
            }
            else if (shownOut() > -100.0f)
                marker (shownOut(), mint, true);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            // por defecto se arrastra la SALIDA (objetivo); los bordes de la zona solo si se toman justo encima
            const float x = (float) e.x;
            const float dMin = std::abs (x - mapX (hMin)), dMax = std::abs (x - mapX (hMax)), dOut = std::abs (x - mapX (shownOut()));
            if (dOut > 4.0f && juce::jmin (dMin, dMax) < 5.0f) dragging = dMin < dMax ? 0 : 1;
            else { dragging = 2; setTargetFromX (x); }
            if (auto* p = proc.apvts.getParameter (dragging == 2 ? targetParamId() : (dragging == 0 ? ids::healthyMin : ids::healthyMax))) p->beginChangeGesture();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging == 2) { setTargetFromX ((float) e.x); return; }
            const float db = juce::jlimit (-30.0f, -3.0f, std::round (unmapX ((float) e.x) * 2.0f) / 2.0f);
            const char* id = dragging == 0 ? ids::healthyMin : ids::healthyMax;
            if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (db));
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (auto* p = proc.apvts.getParameter (dragging == 2 ? targetParamId() : (dragging == 0 ? ids::healthyMin : ids::healthyMax))) p->endChangeGesture();
        }

        void mouseDoubleClick (const juce::MouseEvent&) override
        {
            if (auto* p = proc.apvts.getParameter (targetParamId())) p->setValueNotifyingHost (p->getDefaultValue());
        }

    private:
        bool autoGainOn() const { return proc.apvts.getRawParameterValue (ids::autoGain)->load() > 0.5f; }
        const char* targetParamId() const { return autoGainOn() ? ids::output : ids::target; }
        float shownOut() const
        {
            if (outDb > -100.0f) return outDb;
            return autoGainOn() ? -150.0f : proc.apvts.getRawParameterValue (ids::target)->load();
        }
        void setTargetFromX (float x)
        {
            const float db = std::round (unmapX (x) * 10.0f) / 10.0f;
            if (autoGainOn())
            {
                if (inDb < -100.0f) return;
                if (auto* p = proc.apvts.getParameter (ids::output)) p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (-12.0f, 12.0f, db - inDb)));
            }
            else if (auto* p = proc.apvts.getParameter (ids::target))
                p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (-30.0f, -3.0f, db)));
        }

        float mapX (float db) const { return bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 40.0f) / 40.0f); }
        float unmapX (float x) const { return (x - bar.getX()) / juce::jmax (1.0f, bar.getWidth()) * 40.0f - 40.0f; }

        void timerCallback() override
        {
            const float a = proc.apvts.getRawParameterValue (ids::healthyMin)->load();
            const float b = proc.apvts.getRawParameterValue (ids::healthyMax)->load();
            const float i = proc.status.inputDb.load(), o = proc.status.outputDb.load();
            const float tg = proc.apvts.getRawParameterValue (ids::target)->load();
            if (std::abs (a - hMin) > 1.0e-3f || std::abs (b - hMax) > 1.0e-3f || std::abs (i - inDb) > 0.05f || std::abs (o - outDb) > 0.05f || std::abs (tg - lastTarget) > 0.01f)
            { hMin = juce::jmin (a, b); hMax = juce::jmax (a, b); inDb = i; outDb = o; lastTarget = tg; repaint(); }
        }

        UnityVocalProAudioProcessor& proc;
        juce::Rectangle<float> bar;
        float hMin = -12.0f, hMax = -9.0f, inDb = -150.0f, outDb = -150.0f, lastTarget = 0.0f;
        int dragging = 0;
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
          wave (p), meters (p), levelBar (p), mainKnob (p),
          amount (p.apvts, ids::amount, "CANTIDAD", 64.0f),
          speed (p.apvts, ids::speed, "VELOCIDAD", 64.0f),
          peaks (p.apvts, ids::peaks, "PICOS", 64.0f),
          ceiling (p.apvts, ids::peakCeiling, "TECHO DE PICOS", 64.0f),
          atten (p.apvts, ids::attenuation, juce::String::fromUTF8 ("ATENUACI\xc3\x93N"), 72.0f),
          fade (p.apvts, ids::fade, "FUNDIDO", 72.0f),
          protect (p.apvts, ids::protection, juce::String::fromUTF8 ("PROTECCI\xc3\x93N"), 72.0f),
          tone (p.apvts, ids::tone, "TONE / NOISE", 58.0f, amber),
          crossfade (p.apvts, ids::crossfade, "CROSSFADE", 58.0f, amber),
          brightness (p),
          rest (p.apvts, ids::restGain, ids::listenRest, "RESTO", mint),
          sFader (p.apvts, ids::sGain, ids::listenS, "S", amber),
          ambience (p.apvts, ids::keepAmbience, "Mantener ambiente de sala"),
          hardCut (p.apvts, ids::hardCut, juce::String::fromUTF8 ("Corte total (\xe2\x88\x92\xe2\x88\x9e)")),
          cleanSwitch (p.apvts, ids::cleanOn, {})
    {
        logo = juce::ImageCache::getFromMemory (BinaryData::unityonda_png, BinaryData::unityonda_pngSize);

        for (auto* c : std::initializer_list<juce::Component*> { &mode, &latency, &wave, &meters, &levelBar, &mainKnob,
                                                                 &amount, &speed, &peaks, &ceiling, &atten, &fade, &protect,
                                                                 &tone, &crossfade, &brightness, &rest, &sFader,
                                                                 &ambience, &hardCut, &cleanSwitch })
            addAndMakeVisible (c);

        amount.setTooltip ("Cantidad: cuanto se emparejan las partes altas y bajas. 100% = muy parejo; 50% = conserva mas dinamica");
        speed.setTooltip ("Velocidad: que tan rapido sigue los cambios de la voz (rapido = palabra por palabra, lento = por frases)");
        peaks.setTooltip ("Picos: frena los gritos y golpes que todavia sobresalen, solo con ganancia");
        ceiling.setTooltip ("Techo de picos: si un pico pasaria de aqui, baja la ganancia en ese momento (no es un limitador)");
        tone.setTooltip ("Tone/Noise: que tan 'ruidosa' tiene que ser una S para detectarla (como splitS)");
        crossfade.setTooltip ("Crossfade: fundido de cada S, en milisegundos (splitS usa 5 ms)");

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
            b.onClick = [this, &b, &flag] { flag = b.getToggleState(); wave.invalidate(); };
            addAndMakeVisible (b);
        };
        chip (chipLevel, "NIVEL", wave.showLevel);
        chip (chipSilence, "SILENCIOS", wave.showSilence);
        chip (chipS, "S", wave.showS);

        // ---- AUTO GAIN (misma salida que entrada + salida independiente)
        autoGain.setButtonText ("AUTO GAIN");
        LookAndFeel3D::setStyle (autoGain, "chip");
        autoGain.getProperties().set ("fontSize", 11.0f);
        autoGain.setClickingTogglesState (true);
        autoGain.setTooltip ("AUTO GAIN: la voz sale al mismo volumen con que entra (solo se empareja). La perilla grande pasa a ser SALIDA.");
        addAndMakeVisible (autoGain);
        autoGainAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ids::autoGain, autoGain);

        // ---- limpieza de sala
        cleanFader.setSliderStyle (juce::Slider::LinearHorizontal);
        cleanFader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        cleanFader.onValueChange = [this] { repaint (cleanBox.toNearestInt()); };
        addAndMakeVisible (cleanFader);
        cleanAttachment = std::make_unique<APVTS::SliderAttachment> (proc.apvts, ids::cleanAmount, cleanFader);

        // ---- tuerquita: Tone/Noise y Crossfade son avanzados, se muestran solo si se piden
        gear.onClick = [this] { proc.apvts.state.setProperty ("showAdvancedS", gear.getToggleState(), nullptr); resized(); repaint(); };
        gear.setToggleState ((bool) proc.apvts.state.getProperty ("showAdvancedS", false), juce::dontSendNotification);
        addAndMakeVisible (gear);

        // ---- analizar
        analyse.setButtonText ("ANALIZAR PISTA");
        LookAndFeel3D::setStyle (analyse, "primary");
        analyse.getProperties().set ("fontSize", 13.0f);
        analyse.onClick = [this] { proc.analyseButtonPressed(); };
        addAndMakeVisible (analyse);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& f = Fonts::get();
        const float W = (float) getWidth(), H = (float) getHeight();
        g.setGradientFill (juce::ColourGradient (bgTop, W * 0.5f, 0, juce::Colour (0xff080c11), W * 0.5f, H, true));
        g.fillAll();

        // ---- cabecera
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff111a25), 0, 0, juce::Colour (0xff0c131b), 0, 72, false));
        g.fillRect (0.0f, 0.0f, W, 72.0f);
        g.setColour (borderLo); g.drawHorizontalLine (72, 0, W);
        if (logo.isValid()) g.drawImage (logo, juce::Rectangle<float> (22, 10, 52, 52), juce::RectanglePlacement::centred);

        // logo: UNITY + franja "VOCAL PRO" con borde degradado (como el icono de la linea Unity)
        {
            const auto titleFont = f.ui (27.0f, true);
            juce::GlyphArrangement wg; wg.addLineOfText (titleFont, "UNITY", 0, 0);
            for (int i = 0; i < wg.getNumGlyphs(); ++i) wg.getGlyph (i).moveBy (5.0f * (float) i, 0);
            const float w0 = wg.getBoundingBox (0, -1, true).getWidth();
            wg.moveRangeOfGlyphs (0, -1, 88.0f, 41.0f);
            g.setColour (text);
            wg.draw (g);

            auto badge = juce::Rectangle<float> (88.0f + w0 + 14.0f, 14.0f, 152.0f, 34.0f);
            juce::Path bp; bp.addRoundedRectangle (badge, 9.0f);
            g.setColour (juce::Colour (0xff0b1016)); g.fillPath (bp);
            for (int i = 3; i >= 1; --i) { g.setColour (mint.withAlpha (0.05f * (float) (4 - i))); g.strokePath (bp, juce::PathStrokeType (2.0f + (float) i * 2.0f)); }
            g.setGradientFill (brandGradient (badge.getX(), 0, badge.getRight(), 0));
            g.strokePath (bp, juce::PathStrokeType (2.0f));
            g.setColour (text);
            drawSpaced (g, "VOCAL PRO", badge, f.ui (19.0f, true), 4.0f, juce::Justification::centred);
        }
        g.setColour (juce::Colour (0xffc8d3de));
        drawSpaced (g, "ARA VOCAL LEVELER  " + dot + "  SOFT GATE  " + dot + "  SIBILANCE", { 88, 52, 320, 14 }, f.label (10.0f), 3.0f, juce::Justification::centredLeft);

        g.setColour (juce::Colour (0xff1f2b39)); g.fillRect (W - 188.0f, 18.0f, 1.0f, 36.0f);
        g.setColour (juce::Colour (0xffc8d3de));
        drawSpaced (g, "DESIGNED BY", { W - 180, 12, 154, 12 }, f.label (9.5f), 3.0f, juce::Justification::centredRight);
        {
            juce::GlyphArrangement sig; sig.addLineOfText (f.signature (32.0f), "Nacho Peace", 0, 0);
            const auto bb = sig.getBoundingBox (0, -1, true);
            sig.moveRangeOfGlyphs (0, -1, W - 28.0f - bb.getRight(), 54.0f);
            g.setGradientFill (brandGradient (W - 28.0f - bb.getWidth(), 0, W - 28.0f, 0));
            sig.draw (g);
        }

        // marco 3D del selector de presets
        {
            auto face = presetFrame;
            g.setColour (juce::Colour (0xff05080b)); g.fillRoundedRectangle (face.translated (0, 3), 9.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff18222e), 0, face.getY(), juce::Colour (0xff111922), 0, face.getBottom(), false));
            g.fillRoundedRectangle (face, 9.0f);
            g.setColour (juce::Colour (0xff243242)); g.drawRoundedRectangle (face, 9.0f, 1.0f);
            g.setColour (muted);
            drawSpaced (g, "PRESET", face.withWidth (70).withTrimmedLeft (12), f.label (11.0f), 2.0f, juce::Justification::centredLeft);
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
            float lx = wavePanel.getRight() - 14.0f;
            const std::pair<const char*, juce::Colour> items[] = { { "Ganancia", mint }, { "Silencio suave", silence }, { "S", amber }, { "Voz", cyan } };
            g.setFont (f.ui (11.5f));
            for (auto& it : items)
            {
                const juce::String name = it.first;
                juce::GlyphArrangement lg; lg.addLineOfText (g.getCurrentFont(), name, 0, 0);
                const float tw = lg.getBoundingBox (0, -1, true).getWidth();
                lx -= tw;
                g.setColour (muted);
                g.drawText (name, juce::Rectangle<float> (lx, wavePanel.getY() + 16, tw + 2, 24), juce::Justification::centredLeft);
                lx -= 20.0f;
                g.setColour (it.second);
                g.fillRoundedRectangle (lx, wavePanel.getY() + (name == "Ganancia" ? 27.0f : 26.5f), 14.0f, name == "Ganancia" ? 2.0f : 3.0f, 1.5f);
                lx -= 12.0f;
            }
        }

        // ---- modulos
        drawModule (g, levelPanel, mint, "NIVEL", "solo ganancia");
        drawModule (g, gatePanel, blue, "SILENCIOS Y RUIDO", {});
        g.setColour (dim); g.setFont (f.ui (12.0f));
        g.drawText ("huella de ruido: auto", juce::Rectangle<float> (gatePanel.getX(), gatePanel.getY() + 14, gatePanel.getWidth() - 18, 18), juce::Justification::centredRight);
        drawModule (g, sibPanel, amber, "S " + dot + " SIBILANCIAS", "auto");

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
        const float fy = H - 64.0f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0c131b), 0, fy, juce::Colour (0xff0a1016), 0, H, false));
        g.fillRect (0.0f, fy, W, 64.0f);
        g.setColour (borderLo); g.drawHorizontalLine ((int) fy, 0, W);
        g.setColour (text);
        drawSpaced (g, "UNITY", { 24, fy + 21, 70, 24 }, f.ui (14.0f, true), 3.0f, juce::Justification::centredLeft);
        g.setColour (mint);
        drawSpaced (g, "VOCAL PRO", { 90, fy + 21, 110, 24 }, f.ui (14.0f, true), 3.0f, juce::Justification::centredLeft);
        g.setColour (dim); g.setFont (f.number (11.0f));
        g.drawText ("v" + juce::String (JucePlugin_VersionString), juce::Rectangle<float> (206, fy + 21, 60, 24), juce::Justification::centredLeft);
        g.setColour (muted); g.setFont (f.ui (13.0f));
        g.drawText ("Ganancia pura " + dot + " Sin compresi" + juce::String::fromUTF8 ("\xc3\xb3") + "n " + dot + " Sin limitaci" + juce::String::fromUTF8 ("\xc3\xb3") + "n",
                    juce::Rectangle<float> (278, fy + 21, 440, 24), juce::Justification::centredLeft);
        g.setColour (textSoft);
        drawSpaced (g, "PEACE AUDIO LABS", { W - 196, fy + 21, 172, 24 }, f.heavy (13.0f), 3.0f, juce::Justification::centredRight);
    }

    void resized() override
    {
        // Lienzo flexible: el ancho y el alto extra van al editor de onda y a los modulos.
        const int W = getWidth(), H = getHeight();

        mode.setBounds (W / 2 - 236, 16, 260, 40);
        power.setBounds (W - 240, 16, 42, 44);
        abButton.setBounds (W - 316, 16, 66, 44);
        presetFrame = { (float) W - 566, 16, 238, 40 };
        preset.setBounds ((int) presetFrame.getX() + 72, 16, (int) presetFrame.getWidth() - 78, 40);
        // si no cabe todo en una fila (ventana angosta), el selector de modo se corre a la izquierda
        if (mode.getRight() > (int) presetFrame.getX() - 12) mode.setBounds ((int) presetFrame.getX() - 272, 16, 260, 40);

        const int modulesH = 326, footerH = 64, gap = 14;
        const int modulesY = H - footerH - gap - modulesH;
        wavePanel = { 20, 88, (float) W - 40 - 150 - gap, (float) (modulesY - gap - 88) };
        chipLevel.setBounds ((int) wavePanel.getX() + 520, 104, 60, 24);
        chipSilence.setBounds ((int) wavePanel.getX() + 586, 104, 88, 24);
        chipS.setBounds ((int) wavePanel.getX() + 680, 104, 32, 24);
        latency.setBounds ((int) wavePanel.getRight() - 220, 100, 206, 30);
        wave.setBounds ((int) wavePanel.getX() + 14, 140, (int) wavePanel.getWidth() - 28, (int) wavePanel.getBottom() - 152);
        meters.setBounds (W - 170, 88, 150, (int) wavePanel.getHeight());

        // tres modulos con la proporcion 1.25 : 1 : 1
        const float total = (float) W - 40 - 2 * gap;
        const float wl = total * 1.25f / 3.25f, wr = total / 3.25f;
        levelPanel = { 20, (float) modulesY, wl, (float) modulesH };
        gatePanel  = { 20 + wl + gap, (float) modulesY, wr, (float) modulesH };
        sibPanel   = { 20 + wl + wr + 2 * gap, (float) modulesY, wr, (float) modulesH };

        // contenido de cada modulo centrado en su panel (diseno base 466 / 373 / 373)
        auto origin = [] (juce::Rectangle<float> panel, float baseW) { return juce::Point<int> ((int) (panel.getX() + (panel.getWidth() - baseW) * 0.5f), (int) panel.getY()); };
        const auto L = origin (levelPanel, 466), G = origin (gatePanel, 373), S = origin (sibPanel, 373);
        const int y0 = modulesY;

        autoGain.setBounds ((int) levelPanel.getRight() - 112, y0 + 12, 94, 26);
        levelBar.setBounds (L.x + 18, y0 + 48, 430, 34);
        mainKnob.setBounds (L.x + 18, y0 + 90, 176, 196);
        amount.setBounds (L.x + 212, y0 + 92, 118, 100);   speed.setBounds (L.x + 330, y0 + 92, 118, 100);
        peaks.setBounds (L.x + 212, y0 + 200, 118, 100);   ceiling.setBounds (L.x + 330, y0 + 200, 118, 100);

        atten.setBounds (G.x + 18, y0 + 46, 112, 108);  fade.setBounds (G.x + 130, y0 + 46, 112, 108);  protect.setBounds (G.x + 242, y0 + 46, 112, 108);
        cleanBox = { (float) G.x + 18, (float) y0 + 162, 337, 72 };
        cleanSwitch.setBounds (G.x + 312, y0 + 168, 40, 22);
        cleanFader.setBounds (G.x + 28, y0 + 198, 317, 28);
        ambience.setBounds (G.x + 18, y0 + 246, 337, 24);
        hardCut.setBounds (G.x + 18, y0 + 278, 337, 24);

        gear.setBounds ((int) sibPanel.getRight() - 46, y0 + 10, 30, 28);
        const bool adv = gear.getToggleState();
        tone.setVisible (adv); crossfade.setVisible (adv);
        if (adv)
        {
            brightness.setBounds (S.x + 8, y0 + 44, 66, 270);
            rest.setBounds (S.x + 84, y0 + 44, 64, 270);
            sFader.setBounds (S.x + 156, y0 + 44, 64, 270);
            tone.setBounds (S.x + 232, y0 + 60, 124, 96);
            crossfade.setBounds (S.x + 232, y0 + 180, 124, 96);
        }
        else
        {
            // sin avanzados: brillo, Resto y S centrados en el modulo
            const int groupW = 66 + 24 + 64 + 24 + 64;
            const int gx = (int) (sibPanel.getCentreX() - groupW * 0.5f);
            brightness.setBounds (gx, y0 + 44, 66, 270);
            rest.setBounds (gx + 90, y0 + 44, 64, 270);
            sFader.setBounds (gx + 178, y0 + 44, 64, 270);
        }

        analyse.setBounds (W - 448, H - footerH + 10, 220, 46);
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
    SegmentedChoice mode, latency;
    juce::ComboBox preset;
    juce::TextButton abButton;
    PowerButton power;
    std::unique_ptr<APVTS::ButtonAttachment> powerAttachment;

    WaveformView wave;
    MeterPanel meters;
    juce::TextButton chipLevel, chipSilence, chipS;
    LevelBar levelBar;
    MainLevelKnob mainKnob;
    juce::TextButton autoGain;
    std::unique_ptr<APVTS::ButtonAttachment> autoGainAttachment;
    KnobControl amount, speed, peaks, ceiling, atten, fade, protect, tone, crossfade;
    BrightnessSlider brightness;
    SoloFader rest, sFader;
    SwitchControl ambience, hardCut, cleanSwitch;
    juce::Slider cleanFader;
    std::unique_ptr<APVTS::SliderAttachment> cleanAttachment;
    juce::TextButton analyse;
    GearButton gear;

    juce::Rectangle<float> wavePanel, levelPanel, gatePanel, sibPanel, cleanBox, presetFrame;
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

    // ventana libre: se estira a lo ancho, a lo alto o a pantalla completa
    setResizable (true, false);   // sin esquina propia: la ventana la estira el DAW (evita la zona negra al achicar)
    // minimo bajo: el plugin se adapta siempre a la ventana que le de el DAW (Studio Pro da ventanas ARA angostas)
    setResizeLimits (400, 280, 7680, 4320);
    setSize (kWidth * 4 / 5, kHeight * 4 / 5);
    startTimerHz (10);
}

UnityVocalProAudioProcessorEditor::~UnityVocalProAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

void UnityVocalProAudioProcessorEditor::resized()
{
    // escala para que todo quepa; el espacio que sobra lo aprovecha el lienzo (onda mas grande)
    const float scale = juce::jmin ((float) getWidth() / (float) kWidth, (float) getHeight() / (float) kHeight);
    canvas->setTransform (juce::AffineTransform::scale (scale));
    canvas->setBounds (0, 0, juce::roundToInt ((float) getWidth() / scale), juce::roundToInt ((float) getHeight() / scale));
}

void UnityVocalProAudioProcessorEditor::timerCallback()
{
    canvas->refresh();
}
