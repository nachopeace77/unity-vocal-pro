// Unity Vocal Pro - Peace Audio Labs
#include "PluginEditor.h"
#if JUCE_MAC
 #include "gui/MacHostView.h"
#endif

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
            g.setFont (f.ui (13.0f, true));
            if (inDb > -100.0f)
            {
                g.setColour (text);
                g.drawText (fmtDb (inDb), textArea.removeFromLeft (44), juce::Justification::centredRight);
                g.drawText (arrow, textArea.removeFromLeft (22), juce::Justification::centred);
                g.setColour (mint);
                g.drawText (fmtDb (outDb) + " dB RMS", textArea, juce::Justification::centredLeft);
            }
            else
            {
                g.setColour (text);
                g.drawText ("analiza la pista", textArea, juce::Justification::centredLeft);
            }

            bar = inner.reduced (6, 0).withSizeKeepingCentre (inner.getWidth() - 12, 8).translated (0, -6.0f);
            g.setColour (track); g.fillRoundedRectangle (bar, 4.0f);
            auto zone = juce::Rectangle<float> (mapX (hMin), bar.getY(), mapX (hMax) - mapX (hMin), bar.getHeight());
            g.setGradientFill (brandGradient (zone.getX(), 0, zone.getRight(), 0));
            g.setOpacity (0.45f); g.fillRoundedRectangle (zone, 4.0f); g.setOpacity (1.0f);
            g.setColour (text); g.setFont (f.ui (11.5f, true));
            for (int db = -40; db <= 0; db += 10)
                g.drawText (db == 0 ? juce::String ("0") : fmtDb ((float) db, 0), juce::Rectangle<float> (34, 13).withCentre ({ mapX ((float) db), bar.getBottom() + 11 }), juce::Justification::centred);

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
/** Aviso: la toma tiene otra frecuencia de muestreo que el proyecto (se convierte en calidad profesional). */
class RateNotice final : public juce::Component
{
public:
    RateNotice()
    {
        ok.setButtonText (T ("ACEPTAR", "OK"));
        LookAndFeel3D::setStyle (ok, "primary");
        ok.getProperties().set ("fontSize", 14.0f);
        ok.onClick = [this] { if (onOk) onOk(); };
        addAndMakeVisible (ok);
        setInterceptsMouseClicks (true, true);
    }
    void setRates (double fileRate, double projectRate)
    {
        file = fileRate; project = projectRate;
        repaint();
    }
    std::function<void()> onOk;

    void resized() override
    {
        card = getLocalBounds().toFloat().withSizeKeepingCentre (680.0f, 330.0f);
        ok.setBounds (juce::Rectangle<int> ((int) card.getCentreX() - 110, (int) card.getBottom() - 66, 220, 46));
    }
    void paint (juce::Graphics& g) override
    {
        const auto& f = Fonts::get();
        g.fillAll (juce::Colour (0xc0060a0e));
        // tarjeta
        g.setColour (juce::Colour (0xff111922)); g.fillRoundedRectangle (card, 14.0f);
        g.setColour (amber.withAlpha (0.85f)); g.drawRoundedRectangle (card.reduced (0.5f), 14.0f, 1.6f);
        // icono de aviso
        const float ix = card.getX() + 38.0f, iy = card.getY() + 34.0f, s = 40.0f;
        juce::Path tri; tri.addTriangle (ix + s * 0.5f, iy, ix + s, iy + s * 0.88f, ix, iy + s * 0.88f);
        g.setColour (amber); g.fillPath (tri);
        g.setColour (juce::Colour (0xff111922)); g.setFont (f.ui (24.0f, true));
        g.drawText ("!", juce::Rectangle<float> (ix, iy + 6.0f, s, s * 0.8f), juce::Justification::centred);
        // titulo
        const float tx = ix + s + 18.0f, tw = card.getRight() - tx - 30.0f;
        g.setColour (text); g.setFont (f.ui (19.0f, true));
        g.drawText (T ("FRECUENCIA DE MUESTREO DIFERENTE", "SAMPLE RATE MISMATCH"), juce::Rectangle<float> (tx, iy + 2.0f, tw, 26.0f), juce::Justification::centredLeft);
        g.setColour (amber); g.setFont (f.ui (15.0f, true));
        const juce::String arrow = juce::String::fromUTF8 ("\xe2\x86\x92");
        const juce::String khz = T ("Archivo ", "File ") + juce::String (file / 1000.0, 1) + " kHz   " + arrow + "   "
                               + T ("Proyecto ", "Project ") + juce::String (project / 1000.0, 1) + " kHz";
        g.drawText (khz, juce::Rectangle<float> (tx, iy + 28.0f, tw, 22.0f), juce::Justification::centredLeft);
        // texto
        const float bx = card.getX() + 38.0f, bw = card.getWidth() - 76.0f;
        float y = iy + 70.0f;
        auto line = [&] (const juce::String& t, juce::Colour c, float size, bool strong, float h)
        {
            g.setColour (c); g.setFont (f.ui (size, strong));
            g.drawFittedText (t, juce::Rectangle<int> ((int) bx, (int) y, (int) bw, (int) h), juce::Justification::topLeft, 3, 1.0f);
            y += h;
        };
        const juce::String fk = juce::String (file / 1000.0, 1) + " kHz", pk = juce::String (project / 1000.0, 1) + " kHz";
        line (T ("La frecuencia de muestreo de esta pista (", "This track's sample rate (") + fk
              + T (") no coincide con la del proyecto (", ") does not match the project sample rate (") + pk + ").", text, 15.0f, true, 26.0f);
        line (T ("Unity Vocal Pro realizar\xc3\xa1 una conversi\xc3\xb3n de alta resoluci\xc3\xb3n (filtro sinc con ventana Kaiser) "
                 "para garantizar una reproducci\xc3\xb3n y un nivelado precisos. La conversi\xc3\xb3n se realiza una sola vez, "
                 "en segundo plano, y requiere un uso de CPU ligeramente mayor mientras se completa.",
                 "Unity Vocal Pro will perform a high-resolution conversion (Kaiser-windowed sinc filter) to ensure accurate "
                 "playback and leveling. The conversion runs once, in the background, and uses slightly more CPU until it completes."),
              dim.brighter (0.6f), 14.5f, false, 70.0f);
        line (T ("Recomendaci\xc3\xb3n: para un rendimiento \xc3\xb3ptimo, convierta el archivo a ", "Recommendation: for optimal performance, convert the file to ")
              + pk + T (" en su DAW antes de procesarlo.", " in your DAW before processing."), dim.brighter (0.25f), 13.5f, false, 22.0f);
    }
private:
    juce::TextButton ok;
    juce::Rectangle<float> card;
    double file = 44100.0, project = 48000.0;
};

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
          silenceMode (p.apvts, ids::silenceMode, { "SUAVE", "CORTE + AMBIENTE", "CORTE TOTAL" }, 10.5f),
          cleanSwitch (p.apvts, ids::cleanOn, {})
    {
        logo = juce::ImageCache::getFromMemory (BinaryData::unityonda_png, BinaryData::unityonda_pngSize);

        for (auto* c : std::initializer_list<juce::Component*> { &mode, &latency, &wave, &meters, &levelBar, &mainKnob,
                                                                 &amount, &speed, &peaks, &ceiling, &atten, &fade, &protect,
                                                                 &tone, &crossfade, &brightness, &rest, &sFader,
                                                                 &silenceMode, &cleanSwitch })
            addAndMakeVisible (c);

        // ---- idioma: el de la computadora (espanol si Windows / macOS esta en espanol; si no, ingles)
        {
            // idioma de la interfaz de Windows / macOS; la variable UVP_LANG (es / en) lo puede forzar
            auto lang = juce::SystemStats::getEnvironmentVariable ("UVP_LANG", {});
            if (lang.isEmpty()) lang = juce::SystemStats::getDisplayLanguage();
            if (lang.isEmpty()) lang = juce::SystemStats::getUserLanguage();
            uiLanguage() = lang.trim().toLowerCase().startsWith ("es") ? 0 : 1;
        }

        abButton.setButtonText ("A | B");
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

        // ---- aviso de frecuencia de muestreo distinta (encima de todo)
        rateNotice.onOk = [this]
        {
            proc.apvts.state.setProperty ("rateNoticeOk", proc.status.sourceRate.load(), nullptr);
            rateNotice.setVisible (false);
        };
        addChildComponent (rateNotice);

        // ---- analizar
        analyse.setButtonText ("ANALIZAR PISTA");
        LookAndFeel3D::setStyle (analyse, "primary");   // color de siempre (azul a verde)
        analyse.getProperties().set ("fontSize", 12.0f);
        analyse.getProperties().set ("glow", false);       // sin halo: mismo tamano visual que A|B
        analyse.getProperties().set ("darkLip", true);     // mismo labio oscuro que A|B y el encendido
        analyse.onClick = [this] { proc.analyseButtonPressed(); };
        addAndMakeVisible (analyse);

        // ---- LED de los modulos: encienden y apagan Silencios y ruido / Sibilancias
        for (auto* b : { &gateLed, &sibLed, &cleanLed })
        {
            b->onStateChange = [this] { repaint(); };
            addAndMakeVisible (b);
        }
        gateLedAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ids::gateOn, gateLed);
        cleanLedAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ids::cleanOn, cleanLed);
        cleanSwitch.setVisible (false);   // la limpieza se enciende con su LED
        sFader.slider.getProperties().set ("letter", "S");   // la S en el circulito, como splitS
        rest.slider.getProperties().set ("led", theme::cyan.toString());   // Resto = cian, como la parte de abajo de la barra Bright/Dark
        sibLedAttachment  = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ids::sibOn, sibLed);

        applyLanguage();
    }

    void applyLanguage()
    {
        amount.setLabel (T ("CANTIDAD", "AMOUNT"));
        speed.setLabel (T ("VELOCIDAD", "SPEED"));
        peaks.setLabel (T ("PICOS", "PEAKS"));
        ceiling.setLabel (T ("TECHO DE PICOS", "PEAK CEILING"));
        atten.setLabel (T ("ATENUACI\xc3\x93N", "ATTENUATION"));
        fade.setLabel (T ("FUNDIDO", "FADE"));
        protect.setLabel (T ("PROTECCI\xc3\x93N", "PROTECTION"));
        tone.setLabel ("TONE / NOISE");
        crossfade.setLabel ("CROSSFADE");
        mainKnob.applyLanguage();
        rest.setLabel (T ("RESTO", "REST"), T ("Solo: escucha solo el resto (sin las S)", "Solo: listen to the rest only (no S)"));
        gateLed.setTooltip (T ("Enciende o apaga Silencios (la bajada de los silencios). Apagado: los finales con reverb o delay quedan intactos", "Turns Silence on or off (the silence dip). Off: endings with reverb or delay stay untouched"));
        cleanLed.setTooltip (T ("Enciende o apaga la Limpieza de sala (quita el ruido de fondo). Funciona aunque Silencios est\xc3\xa9 apagado", "Turns Room cleanup on or off (removes background noise). Works even with Silence off"));
        sibLed.setTooltip (T ("Enciende o apaga las Sibilancias (Resto y S vuelven a 0 dB)", "Turns Sibilance on or off (Rest and S go back to 0 dB)"));
        sFader.setLabel ("S", T ("Solo: escucha solo las S que se detectaron", "Solo: listen to the detected S only"));
        latency.setLabels ({ T ("MEZCLA", "MIX"), T ("GRABACI\xc3\x93N", "RECORD") });
        silenceMode.setLabels ({ T ("SUAVE", "SOFT"), T ("CORTE + AMBIENTE", "CUT + ROOM"), T ("CORTE TOTAL", "FULL CUT") });
        chipLevel.setButtonText (T ("NIVEL", "LEVEL"));
        chipSilence.setButtonText (T ("SILENCIOS", "SILENCE"));

        amount.setTooltip (T ("Cantidad: cuanto se emparejan las partes altas y bajas. 100% = muy parejo; 50% = conserva mas dinamica",
                              "Amount: how much loud and quiet parts are evened out. 100% = very even; 50% = keeps more dynamics"));
        speed.setTooltip (T ("Velocidad: que tan rapido sigue los cambios de la voz (rapido = palabra por palabra, lento = por frases)",
                             "Speed: how fast it follows the vocal (fast = word by word, slow = phrase by phrase)"));
        peaks.setTooltip (T ("Picos: baja los gritos y silabas que todavia sobresalen, solo con ganancia",
                             "Peaks: pulls down shouts and syllables that still stick out, gain only"));
        ceiling.setTooltip (T ("Techo de picos: si un pico pasaria de aqui, baja la ganancia en ese momento (no es un limitador)",
                               "Peak ceiling: if a peak would go over this, the gain dips right there (not a limiter)"));
        atten.setTooltip (T ("Atenuacion: cuanto bajan los silencios en modo SUAVE", "Attenuation: how much silences drop in SOFT mode"));
        fade.setTooltip (T ("Fundido: que tan suave entra y sale la bajada de los silencios", "Fade: how smoothly the silence dip goes in and out"));
        protect.setTooltip (T ("Proteccion: margen antes y despues de la voz que nunca se baja", "Protection: margin before and after the vocal that is never lowered"));
        tone.setTooltip (T ("Tone/Noise: que tan 'ruidosa' tiene que ser una S para detectarla (como splitS)",
                            "Tone/Noise: how noisy a sound must be to count as S (like splitS)"));
        crossfade.setTooltip (T ("Crossfade: fundido de cada S, en milisegundos (splitS usa 5 ms)", "Crossfade: fade of each S, in milliseconds (splitS uses 5 ms)"));
        silenceMode.setTooltip (T ("Silencios: SUAVE baja lo que marca Atenuacion. CORTE + AMBIENTE baja a -30 dB y deja un aire de la sala. CORTE TOTAL los deja mudos.",
                                   "Silence: SOFT drops by the Attenuation amount. CUT + ROOM drops to -30 dB keeping some room air. FULL CUT mutes them."));
        abButton.setTooltip (T ("Compara dos ajustes: guarda el actual y cambia al otro", "Compare two settings: stores the current one and switches"));
        autoGain.setTooltip (T ("AUTO GAIN: la voz sale al mismo volumen con que entra (solo se empareja). La perilla grande pasa a ser SALIDA.",
                                "AUTO GAIN: the vocal leaves at the same level it came in (only evened out). The big knob becomes OUTPUT."));
        levelBar.repaint();
        wave.invalidate();
        lastAnalyseText = {};
        refresh();
        repaint();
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
        if (logo.isValid()) g.drawImage (logo, juce::Rectangle<float> (26, 14, 44, 44), juce::RectanglePlacement::centred);   // misma altura que ARA/Transfer/Live

        // logo: UNITY VOCAL PRO con la tipografia del kit (Barlow SemiBold + Barlow Regular con degradado)
        drawUnityName (&g, "VOCAL PRO", 88.0f, 36.0f, 28.0f);
        g.setColour (juce::Colour (0xffc8d3de));
        drawSpaced (g, "VOCAL LEVELER  " + dot + "  SOFT GATE  " + dot + "  SIBILANCE", { 88, 44, 320, 14 }, f.label (10.0f), 3.0f, juce::Justification::centredLeft);

        // ---- firma: copia a escala de la de Unity Flow (mismas proporciones, letra y espaciado).
        //      Unity Flow: ventana de 820 px; aqui se escala por k para la cabecera de Unity Vocal Pro.
        {
            const float k = 1.3f;
            auto ux = [&] (float x) { return W - (820.0f - x) * k; };   // x de Unity Flow -> x aqui (anclado a la derecha)
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.fillRect (W - 188.0f, 14.0f * k, 1.0f, 28.0f * k);   // a la derecha del boton de encendido

            g.setFont (juce::Font (juce::FontOptions (f.brandSemi).withHeight (7.5f * 1.2f * k).withKerningFactor (0.34f)));
            g.setColour (juce::Colour (0xff7c8696));
            g.drawText ("DESIGNED BY", juce::Rectangle<float> (ux (680.0f), 8.0f * k, 118.0f * k, 10.0f * k), juce::Justification::centredRight, false);

            const auto sigFont = f.signature (24.0f * 1.2f * k);
            juce::GlyphArrangement sg; sg.addLineOfText (sigFont, "Nacho Peace", 0, 0);
            const float sw = sg.getBoundingBox (0, -1, true).getWidth();
            const float right = ux (799.0f);
            g.setGradientFill (brandGradient (right - sw, 0, right, 0));
            g.setFont (sigFont);
            g.drawText ("Nacho Peace", juce::Rectangle<float> (ux (660.0f), 15.0f * k, 139.0f * k, 32.0f * k), juce::Justification::centredRight, false);

            juce::Path swash;
            swash.startNewSubPath (ux (712.0f), 46.0f * k);
            swash.cubicTo (ux (738.0f), 43.5f * k, ux (764.0f), 48.0f * k, ux (801.0f), 44.0f * k);
            g.setGradientFill (juce::ColourGradient (mint.withAlpha (0.0f), ux (712.0f), 0, blue.withAlpha (0.75f), ux (801.0f), 0, false));
            g.strokePath (swash, juce::PathStrokeType (1.1f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // ---- panel del editor de onda
        drawModule (g, wavePanel, {}, {}, {});
        g.setColour (text);
        const juce::String hdrTxt = T ("PISTA", "TRACK") + "  " + dot + "  LEAD VOX";
        drawSpaced (g, hdrTxt, { wavePanel.getX() + 14, wavePanel.getY() + 12, 200, 26 }, f.label (14.5f), 2.5f, juce::Justification::centredLeft);
        float infoX = wavePanel.getX() + 14;
        { juce::GlyphArrangement hg; hg.addLineOfText (f.label (14.5f), hdrTxt, 0, 0); infoX += hg.getBoundingBox (0, -1, true).getWidth() + 2.5f * (float) hdrTxt.length() + 14.0f; }
        g.setColour (text);
        g.setFont (f.ui (12.5f, true));
        if (rateText.isEmpty())
            g.drawText (trackInfo, juce::Rectangle<float> (infoX, wavePanel.getY() + 12, wavePanel.getX() + 380 - infoX, 26), juce::Justification::centredLeft);
        else
        {
            // duracion  ·  (LED) frecuencia  ·  ARA : el LED titila en naranja mientras convierte y queda verde al terminar
            const auto font = f.ui (12.5f, true);
            auto width = [&] (const juce::String& t) { juce::GlyphArrangement ga; ga.addLineOfText (font, t, 0, 0); return ga.getBoundingBox (0, -1, true).getWidth(); };
            const float cy = wavePanel.getY() + 25.0f;
            float x = infoX;
            g.drawText (infoHead, juce::Rectangle<float> (x, cy - 13, width (infoHead) + 2, 26), juce::Justification::centredLeft);
            x += width (infoHead) + 3.0f;
            const bool converting = convertState == 1;
            const juce::Colour led = converting ? amber : mint;
            const float a = converting ? (blinkOn ? 1.0f : 0.25f) : 1.0f;
            g.setColour (led.withAlpha (0.25f * a)); g.fillEllipse (x - 3.0f, cy - 7.0f, 14.0f, 14.0f);
            g.setColour (led.withAlpha (a));         g.fillEllipse (x, cy - 4.0f, 8.0f, 8.0f);
            x += 14.0f;
            g.setColour (led); g.drawText (rateText, juce::Rectangle<float> (x, cy - 13, width (rateText) + 2, 26), juce::Justification::centredLeft);
            x += width (rateText) + 2.0f;
            g.setColour (text); g.drawText (infoTail, juce::Rectangle<float> (x, cy - 13, width (infoTail) + 2, 26), juce::Justification::centredLeft);
        }
        auto badge = juce::Rectangle<float> (wavePanel.getX() + 384, wavePanel.getY() + 15, 118, 20);
        g.setColour (juce::Colour (0xff0e2128)); g.fillRoundedRectangle (badge, 5.0f);
        g.setColour (juce::Colour (0xff22434d)); g.drawRoundedRectangle (badge, 5.0f, 1.0f);
        g.setColour (mint); g.setFont (f.ui (11.5f, true));
        g.drawText (latencyText, badge, juce::Justification::centred);

        // leyenda (en Live su lugar lo ocupa el selector Mezcla / Grabacion)
        if (! latency.isVisible())
        {
            float lx = wavePanel.getRight() - 14.0f;
            const std::pair<juce::String, juce::Colour> items[] = { { T ("Ganancia", "Gain"), mint }, { T ("Silencio suave", "Soft silence"), silence }, { "S", amber }, { T ("Voz", "Vocal"), cyan } };
            g.setFont (f.ui (12.5f, true));
            for (auto& it : items)
            {
                const juce::String name = it.first;
                const bool isGain = it.second == mint;
                juce::GlyphArrangement lg; lg.addLineOfText (g.getCurrentFont(), name, 0, 0);
                const float tw = lg.getBoundingBox (0, -1, true).getWidth();
                lx -= tw;
                g.setColour (text);
                g.drawText (name, juce::Rectangle<float> (lx, wavePanel.getY() + 16, tw + 2, 24), juce::Justification::centredLeft);
                lx -= 20.0f;
                g.setColour (it.second);
                g.fillRoundedRectangle (lx, wavePanel.getY() + (isGain ? 27.0f : 26.5f), 14.0f, isGain ? 2.0f : 3.0f, 1.5f);
                lx -= 12.0f;
            }
        }

        // ---- modulos
        drawModule (g, levelPanel, mint, T ("NIVEL", "LEVEL"), T ("solo ganancia", "gain only"));
        drawModule (g, gatePanel, blue, T ("SILENCIOS", "SILENCE"), {}, gateLed.getToggleState());
        juce::String sibSub;
        {
            // cuantas S encontro en la toma (solo con la toma analizada)
            const int nS = proc.status.sibilants.load();
            if (! sibLed.getToggleState()) sibSub = T ("apagado", "off");
            else if (nS > 0 && proc.status.state.load() == UnityVocalProAudioProcessor::stateReady) sibSub = juce::String (nS) + " S";
        }
        drawModule (g, sibPanel, amber, "S " + dot + " " + T ("SIBILANCIAS", "SIBILANCE"), sibSub, sibLed.getToggleState());

        // escala compartida entre Resto y S, como splitS: 12 6 0 6 12 24 inf
        {
            const auto rb = rest.getBounds().toFloat(), sb = sFader.getBounds().toFloat();
            const float x = (rb.getCentreX() + sb.getCentreX()) * 0.5f;
            const float sy = rb.getY() + (float) rest.slider.getY();
            g.setFont (f.number (11.5f));
            for (double v : { 12.0, 6.0, 0.0, -6.0, -12.0, -24.0, -60.0 })
            {
                const float y = sy + (float) rest.slider.getPositionOfValue (v);
                g.setColour ((v == 0.0 ? textSoft : dim).withMultipliedAlpha (sibLed.getToggleState() ? 1.0f : 0.35f));
                const bool inf = v <= -60.0;
                const juce::String txt = inf ? juce::String::fromUTF8 ("\xe2\x88\x9e") : juce::String ((int) std::abs (v));
                g.setFont (inf ? f.ui (20.0f) : f.number (11.5f));
                g.drawText (txt, juce::Rectangle<float> (x - 14, y - (inf ? 11.0f : 7.0f), 28, inf ? 20.0f : 14.0f), juce::Justification::centred);
            }
        }
        const float gA = gateLed.getToggleState() ? 1.0f : 0.35f;   // modulo apagado: textos en gris
        g.setColour (textSoft.withMultipliedAlpha (gA));
        drawSpaced (g, T ("MODO", "MODE"), { gatePanel.getX() + 18 + (gatePanel.getWidth() - 373) * 0.5f, silenceLabelY, 200, 16 }, f.label (12.0f), 2.0f, juce::Justification::centredLeft);

        // caja de limpieza de sala: modulo propio con su LED (independiente de Silencios)
        {
            const bool cOn = cleanLed.getToggleState();

            g.setColour (juce::Colour (0xff0a1016)); g.fillRoundedRectangle (cleanBox, 10.0f);
            g.setColour (borderLo); g.drawRoundedRectangle (cleanBox, 10.0f, 1.0f);
            const auto led = juce::Rectangle<float> (8, 8).withCentre ({ cleanBox.getX() + 16, cleanBox.getY() + 17 });
            if (cOn)
            {
                for (int i = 3; i >= 1; --i) { g.setColour (blue.withAlpha (0.12f * (float) (4 - i))); g.fillEllipse (led.expanded ((float) i * 1.5f)); }
                g.setColour (blue); g.fillEllipse (led);
            }
            else
            {
                g.setColour (juce::Colour (0xff0a0f14)); g.fillEllipse (led);
                g.setColour (blue.withAlpha (0.45f)); g.drawEllipse (led, 1.2f);
            }
            g.setColour (cOn ? textSoft : dim);
            drawSpaced (g, T ("LIMPIEZA DE SALA", "ROOM CLEANUP"), { cleanBox.getX() + 28, cleanBox.getY() + 8, 170, 18 }, f.label (12.0f), 2.0f, juce::Justification::centredLeft);
            // cantidad de limpieza: numero grande y claro dentro de una pastilla (legible de lejos)
            {
                const auto pill = juce::Rectangle<float> (cleanBox.getRight() - 84, cleanBox.getY() + 6, 72, 24);
                g.setColour (juce::Colour (0xff111a22)); g.fillRoundedRectangle (pill, 7.0f);
                g.setColour ((cOn ? mint : dim).withAlpha (cOn ? 0.55f : 0.35f)); g.drawRoundedRectangle (pill, 7.0f, 1.0f);
                g.setColour (cOn ? mint.brighter (0.25f) : dim);
                g.setFont (cOn ? f.number (17.0f).boldened() : f.label (11.0f));
                g.drawText (cOn ? juce::String (juce::roundToInt (cleanFader.getValue())) + " %" : T ("APAGADA", "OFF"), pill, juce::Justification::centred);
            }
        }

        // ---- pie (fino, todo en una linea): marca a la izquierda, lema en el centro, producto y version a la derecha
        const float fh = (float) kFooterH, fy = H - fh;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0c131b), 0, fy, juce::Colour (0xff0a1016), 0, H, false));
        g.fillRect (0.0f, fy, W, fh);
        g.setColour (borderLo); g.drawHorizontalLine ((int) fy, 0, W);
        {
            const auto nameFont = f.brand (14.0f);
            const float nameTrack = 2.0f;
            const auto smallFont = f.ui (11.5f);
            const float base = fy + fh * 0.5f + (nameFont.getAscent() - nameFont.getDescent()) * 0.5f - 1.0f;   // linea base comun
            auto glyphs = [&] (const juce::String& t)
            {
                juce::GlyphArrangement ga; ga.addLineOfText (nameFont, t, 0, 0);
                for (int i = 0; i < ga.getNumGlyphs(); ++i) ga.getGlyph (i).moveBy (nameTrack * (float) i, 0);
                return ga;
            };
            // izquierda
            // izquierda: PEACE en blanco y AUDIO LABS con el mismo degradado de VOCAL PRO
            {
                auto gp = glyphs ("PEACE"), ga = glyphs ("AUDIO LABS");
                const float wp = gp.getBoundingBox (0, -1, true).getWidth(), wa = ga.getBoundingBox (0, -1, true).getWidth();
                gp.moveRangeOfGlyphs (0, -1, 24.0f, base); g.setColour (textSoft); gp.draw (g);
                const float xa = 24.0f + wp + 8.0f;
                ga.moveRangeOfGlyphs (0, -1, xa, base);
                juce::Path ap; ga.createPath (ap);
                g.setGradientFill (brandGradient (xa, 0, xa + wa, 0)); g.fillPath (ap);
            }
            // centro: el lema en mayusculas, con el degradado de la marca (suave) y separadores de luz menta
            {
                const auto tagFont = f.label (11.5f);
                const float tagTrack = 2.6f;
                const juce::String parts[] = { T ("GANANCIA PURA", "PURE GAIN"), T ("SIN COMPRESI\xc3\x93N", "NO COMPRESSION"), T ("SIN LIMITACI\xc3\x93N", "NO LIMITING") };
                juce::GlyphArrangement pg[3]; float pw[3], total = 0.0f;
                const float sep = 26.0f;
                for (int k = 0; k < 3; ++k)
                {
                    pg[k].addLineOfText (tagFont, parts[k], 0, 0);
                    for (int i = 0; i < pg[k].getNumGlyphs(); ++i) pg[k].getGlyph (i).moveBy (tagTrack * (float) i, 0);
                    pw[k] = pg[k].getBoundingBox (0, -1, true).getWidth(); total += pw[k];
                }
                total += 2.0f * sep;
                float x = W * 0.5f - total * 0.5f;
                const float tb = fy + fh * 0.5f + (tagFont.getAscent() - tagFont.getDescent()) * 0.5f - 1.0f;
                const float x0 = x, x1 = x + total;
                for (int k = 0; k < 3; ++k)
                {
                    pg[k].moveRangeOfGlyphs (0, -1, x, tb);
                    juce::Path tp; pg[k].createPath (tp);
                    auto grad = brandGradient (x0, 0, x1, 0);
                    grad.multiplyOpacity (1.0f);
                    g.setGradientFill (grad); g.fillPath (tp);
                    x += pw[k];
                    if (k < 2)
                    {
                        // separador: punto menta con un pequeno brillo
                        const juce::Point<float> c (x + sep * 0.5f, fy + fh * 0.5f);
                        for (int r = 3; r >= 1; --r) { g.setColour (mint.withAlpha (0.10f * (float) (4 - r))); g.fillEllipse (juce::Rectangle<float> (3.0f + 2.0f * r, 3.0f + 2.0f * r).withCentre (c)); }
                        g.setColour (mint); g.fillEllipse (juce::Rectangle<float> (3.5f, 3.5f).withCentre (c));
                        x += sep;
                    }
                }
            }
            // derecha: UNITY VOCAL PRO (tipografia del kit) y la version al lado, en la misma linea
            const juce::String ver = "v" + juce::String (JucePlugin_VersionString);
            juce::GlyphArrangement gver; gver.addLineOfText (smallFont, ver, 0, 0);
            const float wv = gver.getBoundingBox (0, -1, true).getWidth();
            const float right = W - 24.0f, xv = right - wv;
            const float nameW = drawUnityName (nullptr, "VOCAL PRO", 0, 0, 15.0f, false);
            drawUnityName (&g, "VOCAL PRO", xv - 10.0f - nameW, base, 15.0f);
            gver.moveRangeOfGlyphs (0, -1, xv, base); g.setColour (juce::Colours::white); gver.draw (g);
        }
    }

    void resized() override
    {
        // Lienzo flexible: el ancho y el alto extra van al editor de onda y a los modulos.
        const int W = getWidth(), H = getHeight();

        mode.setBounds (W / 2 - 290, 16, 260, 40);   // un poco a la izquierda
        power.setBounds (W - 240, 16, 42, 44);
        abButton.setBounds (W - 316, 16, 66, 44);
        analyse.setBounds (W - 476, 16, 150, 44);   // boton principal arriba: misma altura y separacion que A|B y el encendido
        presetFrame = { (float) W - 490, 16, 0, 40 };
        // si no cabe todo en una fila (ventana angosta), el selector de modo se corre a la izquierda
        if (mode.getRight() > (int) presetFrame.getX() - 12) mode.setBounds ((int) presetFrame.getX() - 272, 16, 260, 40);

        const int modulesH = 326, footerH = kFooterH, gap = 14;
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
        levelBar.setBounds (L.x + 18, y0 + 46, 430, 42);
        mainKnob.setBounds (L.x + 18, y0 + 104, 176, 196);   // centrada entre las dos filas de perillas
        // Velocidad ya no se usa (el nivelado es por palabra): la perilla no se muestra
        speed.setVisible (false);
        amount.setBounds (L.x + 212, y0 + 92, 118, 100);   peaks.setBounds (L.x + 330, y0 + 92, 118, 100);
        ceiling.setBounds (L.x + 271, y0 + 200, 118, 100);

        atten.setBounds (G.x + 18, y0 + 46, 112, 108);  fade.setBounds (G.x + 130, y0 + 46, 112, 108);  protect.setBounds (G.x + 242, y0 + 46, 112, 108);
        // arriba todo lo de Silencios (perillas + modo); abajo la Limpieza de sala con su propio LED
        silenceLabelY = (float) y0 + 158;
        silenceMode.setBounds (G.x + 18, y0 + 176, 337, 32);
        cleanBox = { (float) G.x + 18, (float) y0 + 222, 337, 72 };
        cleanLed.setBounds (G.x + 22, y0 + 224, 230, 26);
        cleanSwitch.setBounds (0, 0, 0, 0);
        cleanFader.setBounds (G.x + 28, y0 + 258, 317, 28);

        gear.setBounds ((int) sibPanel.getRight() - 46, y0 + 10, 30, 28);
        gateLed.setBounds ((int) gatePanel.getX() + 10, y0 + 8, 236, 30);
        sibLed.setBounds ((int) sibPanel.getX() + 10, y0 + 8, 226, 30);
        const bool adv = gear.getToggleState();
        tone.setVisible (adv); crossfade.setVisible (adv);
        if (adv)
        {
            brightness.setBounds (S.x + 8, y0 + 40, 66, 280);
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
            brightness.setBounds (gx, y0 + 40, 66, 280);
            rest.setBounds (gx + 90, y0 + 44, 64, 270);
            sFader.setBounds (gx + 178, y0 + 44, 64, 270);
        }

        rateNotice.setBounds (getLocalBounds());
        rateNotice.toFront (false);
    }

    void refresh()
    {
        auto& s = proc.status;
        const auto m = (Mode) juce::roundToInt (proc.apvts.getRawParameterValue (ids::mode)->load());
        const bool bound = s.araBound.load();
        const int st = s.state.load();
        const double fs = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;

        // pestañas de modo: como Evento FX (ARA) solo vale ARA; como insert, ARA queda apagado en gris
        mode.setItemEnabled (0, bound);
        mode.setItemEnabled (1, ! bound);
        mode.setItemEnabled (2, ! bound);
        if ((int) bound != lastBound)
        {
            lastBound = (int) bound;
            if (auto* mp = proc.apvts.getParameter (ids::mode))
            {
                if (bound && m != Mode::ara)       mp->setValueNotifyingHost (mp->convertTo0to1 (0.0f));
                else if (! bound && m == Mode::ara) mp->setValueNotifyingHost (mp->convertTo0to1 (2.0f));
            }
        }

        juce::String info;
        const auto d = proc.getDisplayData();
        if (d != nullptr && st != UnityVocalProAudioProcessor::stateLive)
            info << (int) d->durationSec / 60 << ":" << juce::String ((int) d->durationSec % 60).paddedLeft ('0', 2) << "  " << dot << "  ";
        const double srcRate = s.sourceRate.load();
        const int conv = srcRate > 0.0 ? s.convertState.load() : 0;
        juce::String head = info, rate, tail = juce::String ("  ") + dot + "  " + (bound ? "ARA" : (m == Mode::transfer ? "Transfer" : "Live"));
        if (srcRate > 0.0)
            rate = conv == 2 ? juce::String (fs / 1000.0, 1) + " kHz"
                             : juce::String (srcRate / 1000.0, 1) + juce::String::fromUTF8 (" \xe2\x86\x92 ") + juce::String (fs / 1000.0, 1) + " kHz";
        info << juce::String (fs / 1000.0, 1) << " kHz" << tail;
        const bool blink = (juce::Time::getMillisecondCounter() / 450) % 2 == 0;
        if (head != infoHead || rate != rateText || tail != infoTail || conv != convertState || (conv == 1 && blink != blinkOn))
        {
            infoHead = head; rateText = rate; infoTail = tail; convertState = conv; blinkOn = blink;
            repaint (wavePanel.withHeight (50).toNearestInt());
        }
        const int latS = s.latencySamples.load();
        const auto lat = T ("LATENCIA ", "LATENCY ") + juce::String (1000.0 * latS / fs, latS == 0 ? 0 : 1) + " ms";

        const bool liveVisible = ! bound && m != Mode::transfer;
        latency.setVisible (liveVisible);

        // LED de los modulos: apagado = controles en gris
        const bool gateOn = gateLed.getToggleState(), sibOn = sibLed.getToggleState(), cleanOn = cleanLed.getToggleState();
        if (gateOn != lastGateOn || sibOn != lastSibOn || cleanOn != lastCleanOn)
        {
            lastGateOn = gateOn; lastSibOn = sibOn; lastCleanOn = cleanOn;
            for (auto* c : std::initializer_list<juce::Component*> { &fade, &protect, &silenceMode })
                { c->setEnabled (gateOn); c->setAlpha (gateOn ? 1.0f : 0.35f); }
            cleanFader.setEnabled (cleanOn); cleanFader.setAlpha (cleanOn ? 1.0f : 0.35f);
            for (auto* c : std::initializer_list<juce::Component*> { &brightness, &rest, &sFader, &tone, &crossfade })
                { c->setEnabled (sibOn); c->setAlpha (sibOn ? 1.0f : 0.35f); }
            repaint();
        }

        // Atenuacion solo trabaja en SUAVE: en los cortes se ve apagada (y con el modulo apagado)
        {
            const bool soft = gateOn && juce::roundToInt (proc.apvts.getRawParameterValue (ids::silenceMode)->load()) == 0;
            if (soft != atten.isEnabled()) { atten.setEnabled (soft); atten.setAlpha (soft ? 1.0f : 0.35f); }
        }

        // boton principal: en ARA el analisis es automatico, el boton queda apagado salvo que haga falta
        juce::String an = T ("ANALIZAR PISTA", "ANALYSE TRACK");
        bool enabled = true;
        if (bound)
        {
            if (st == UnityVocalProAudioProcessor::stateAnalysing)        { an = T ("ANALIZANDO...", "ANALYSING..."); enabled = false; }
            else if (d != nullptr && ! d->peakDb.empty())                 { an = T ("ANALIZADO", "ANALYSED"); enabled = false; }
            else                                                           { an = T ("ANALIZAR", "ANALYSE"); }
        }
        else if (m == Mode::transfer && st == UnityVocalProAudioProcessor::stateCapturing) an = T ("DETENER Y ANALIZAR", "STOP & ANALYSE");
        else if (liveVisible) an = T ("REAPRENDER", "RELEARN");
        if (an != analyse.getButtonText()) analyse.setButtonText (an);
        if (enabled != analyse.isEnabled()) { analyse.setEnabled (enabled); analyse.setAlpha (enabled ? 1.0f : 0.4f); }

        // aviso: aparece una vez por pista con otra frecuencia (hasta que se le da OK)
        {
            const bool show = srcRate > 0.0 && std::abs ((double) proc.apvts.state.getProperty ("rateNoticeOk", 0.0) - srcRate) > 0.5;
            if (show != rateNotice.isVisible())
            {
                rateNotice.setRates (srcRate, fs);
                rateNotice.setVisible (show);
                if (show) rateNotice.toFront (false);
            }
        }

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
    static constexpr int kFooterH = 44;   // barra inferior fina
    SegmentedChoice mode, latency;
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
    SegmentedChoice silenceMode;
    SwitchControl cleanSwitch;
    LedToggle gateLed, sibLed, cleanLed;
    std::unique_ptr<APVTS::ButtonAttachment> gateLedAttachment, sibLedAttachment, cleanLedAttachment;
    bool lastGateOn = true, lastSibOn = true, lastCleanOn = true;
    float silenceLabelY = 0.0f;
    juce::String lastAnalyseText;
    juce::Slider cleanFader;
    std::unique_ptr<APVTS::SliderAttachment> cleanAttachment;
    juce::TextButton analyse;
    GearButton gear;
    RateNotice rateNotice;

    juce::Rectangle<float> wavePanel, levelPanel, gatePanel, sibPanel, cleanBox, presetFrame;
    juce::String trackInfo, latencyText;
    juce::String infoHead, rateText, infoTail;   // cabecera con LED de conversion de frecuencia
    int convertState = 0;
    bool blinkOn = true;
    bool lastLiveVisible = false;
    int lastBound = -1;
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
    // los primeros 3 s tras abrir: en Mac, Studio Pro a veces muestra el plugin en un area distinta
    // al tamano que creen tener sus componentes (se veia cortado hasta mover la ventana)
    if (sizeSyncTicks < 30)
    {
        ++sizeSyncTicks;
        syncSizeWithHostWindow();
    }
    // siempre mientras esta abierto: Studio Pro a veces cambia o recorta su ventana despues de abrir
    // (acoplar / separar el editor, o recordar un tamano anterior) sin avisarle al plugin
    fitInsideHostWindow();
    canvas->refresh();
}

void UnityVocalProAudioProcessorEditor::fitInsideHostWindow()
{
   #if JUCE_MAC
    auto* peer = getPeer();
    if (peer == nullptr || ! isShowing())
        return;

    int visW = 0, visH = 0, fullW = 0, fullH = 0;
    if (! uvp::getVisibleSizeOfNativeView (peer->getNativeHandle(), visW, visH, fullW, fullH))
        return;

    // no esta recortado: nada que hacer (margen de 1 punto por redondeos)
    if (visW >= fullW - 1 && visH >= fullH - 1)
        return;

    // la vista nativa es la del contenedor del formato; el editor puede ocupar un poco menos
    auto* top = getTopLevelComponent();
    const int extraW = top != nullptr ? top->getWidth()  - getWidth()  : 0;
    const int extraH = top != nullptr ? top->getHeight() - getHeight() : 0;
    const int w = juce::jmin (getWidth(),  visW - extraW);
    const int h = juce::jmin (getHeight(), visH - extraH);

    // solo achica (nunca agranda: eso lo decide el DAW) y nunca por debajo del minimo
    if (w >= 400 && h >= 280 && (w < getWidth() || h < getHeight()))
        setSize (w, h);   // resized() reescala todo para que quepa completo
   #endif
}

void UnityVocalProAudioProcessorEditor::syncSizeWithHostWindow()
{
   #if JUCE_MAC
    auto* peer = getPeer();
    if (peer == nullptr || ! isShowing())
        return;

    // area que el DAW muestra de verdad (la vista nativa), menos lo que ocupe el contenedor del formato
    auto* top = getTopLevelComponent();
    const auto shown = peer->getBounds();
    const int extraW = top != nullptr ? top->getWidth()  - getWidth()  : 0;
    const int extraH = top != nullptr ? top->getHeight() - getHeight() : 0;
    const int w = shown.getWidth()  - extraW;
    const int h = shown.getHeight() - extraH;

    if (w >= 400 && h >= 280 && (w != getWidth() || h != getHeight()))
        setSize (w, h);   // resized() reescala todo para que quepa completo
   #endif
}
