// Unity Vocal Pro - Peace Audio Labs
#include "Components.h"
#include <numeric>

namespace uvp
{
using namespace theme;

juce::Rectangle<float> WaveformView::plotArea() const
{
    auto all = getLocalBounds().toFloat();
    all.removeFromBottom (18);
    return all.withTrimmedBottom (4).reduced (10, 0);
}

void WaveformView::paint (juce::Graphics& g)
{
    const int state = proc.status.state.load();
    const bool canCache = state != UnityVocalProAudioProcessor::stateLive && data != nullptr && ! data->peakDb.empty();
    if (! canCache) { paintContent (g); return; }

    // la onda se dibuja una vez en una imagen; encima solo se mueve el cabezal
    const float scale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    const int iw = juce::jmax (1, juce::roundToInt ((float) getWidth() * scale)), ih = juce::jmax (1, juce::roundToInt ((float) getHeight() * scale));
    if (! cacheValid || cache.getWidth() != iw || cache.getHeight() != ih || std::abs (scale - cacheScale) > 0.01f)
    {
        cache = juce::Image (juce::Image::ARGB, iw, ih, true);
        juce::Graphics ig (cache);
        ig.addTransform (juce::AffineTransform::scale (scale));
        paintContent (ig);
        cacheValid = true; cacheScale = scale;
    }
    g.drawImage (cache, getLocalBounds().toFloat());

    // ---- cabezal de reproduccion: sigue al DAW
    const double ph = proc.status.playheadSec.load();
    if (ph >= 0.0 && data->durationSec > 0.0 && ph <= data->durationSec)
    {
        const auto plot = plotArea();
        const float x = plot.getX() + plot.getWidth() * (float) (ph / data->durationSec);
        const float top = plot.getY() + 2.0f, bottom = plot.getBottom() - 2.0f;
        g.setColour (juce::Colours::white.withAlpha (0.12f)); g.fillRect (x - 3.0f, top, 6.0f, bottom - top);
        g.setColour (juce::Colours::white); g.fillRect (x - 0.75f, top, 1.5f, bottom - top);
        juce::Path tri; tri.addTriangle (x - 6.0f, top - 1.0f, x + 6.0f, top - 1.0f, x, top + 7.0f);
        g.setColour (mint); g.fillPath (tri);
    }
}

void WaveformView::paintContent (juce::Graphics& g)
{
    const auto& f = Fonts::get();
    auto all = getLocalBounds().toFloat();
    auto ruler = all.removeFromBottom (18);
    auto r = all.withTrimmedBottom (4);

    // pozo oscuro con sombra interior
    g.setColour (well);
    g.fillRoundedRectangle (r, 10.0f);
    for (int i = 0; i < 6; ++i)
    {
        g.setColour (juce::Colours::black.withAlpha (0.16f - 0.025f * (float) i));
        g.drawRoundedRectangle (r.reduced ((float) i), 10.0f, 1.0f);
    }

    const auto plot = r.reduced (10, 0);
    const float cy = plot.getCentreY(), halfH = plot.getHeight() * 0.46f;
    const int state = proc.status.state.load();

    auto centredMessage = [&] (const juce::String& m1, const juce::String& m2)
    {
        g.setColour (textSoft);
        g.setFont (f.ui (16.0f, true));
        g.drawText (m1, r.withTrimmedBottom (r.getHeight() * 0.5f - 4), juce::Justification::centredBottom);
        g.setColour (muted);
        g.setFont (f.ui (13.0f));
        g.drawText (m2, r.withTrimmedTop (r.getHeight() * 0.5f + 4), juce::Justification::centredTop);
    };

    // ---- Live: historial de los ultimos segundos
    if (state == UnityVocalProAudioProcessor::stateLive)
    {
        const int n = (int) history.size();
        const float bw = plot.getWidth() / (float) n;
        juce::Path gainPath;
        for (int i = 0; i < n; ++i)
        {
            const auto& hpt = history[(size_t) ((histPos + i) % n)];
            const float amp = juce::jmap (juce::jlimit (-60.0f, 0.0f, hpt.first), -60.0f, 0.0f, 1.0f, halfH);
            g.setColour (cyan.withAlpha (0.9f));
            g.fillRoundedRectangle (plot.getX() + (float) i * bw, cy - amp, juce::jmax (1.0f, bw - 1.0f), amp * 2, 1.0f);
            const float y = cy - juce::jlimit (-18.0f, 18.0f, hpt.second) * halfH / 18.0f;
            if (i == 0) gainPath.startNewSubPath (plot.getX(), y); else gainPath.lineTo (plot.getX() + (float) i * bw, y);
        }
        g.setColour (mint.withAlpha (0.25f));
        g.strokePath (gainPath, juce::PathStrokeType (6.0f));
        g.setColour (mint);
        g.strokePath (gainPath, juce::PathStrokeType (2.2f));
        g.setColour (muted);
        drawSpaced (g, "LIVE  " + juce::String::fromUTF8 ("\xc2\xb7") + "  " + T ("HISTORIAL EN TIEMPO REAL", "REAL-TIME HISTORY"), { r.getX() + 12, r.getY() + 8, 400, 16 }, f.label (11.0f), 2.0f, juce::Justification::centredLeft);
        return;
    }

    if (data == nullptr || data->peakDb.empty())
    {
        if (state == UnityVocalProAudioProcessor::stateAnalysing)        centredMessage (T ("Analizando la pista...", "Analysing the track..."), T ("Esto toma solo unos segundos", "This only takes a few seconds"));
        else if (state == UnityVocalProAudioProcessor::stateCapturing)   centredMessage (T ("Escuchando la pista", "Listening to the track"), T ("Reproduce toda la voz y luego pulsa DETENER Y ANALIZAR", "Play the whole vocal, then press STOP & ANALYSE"));
        else if (state == UnityVocalProAudioProcessor::stateAraWaiting)  centredMessage (T ("ARA conectado", "ARA connected"), T ("Coloca o selecciona la region de voz en la pista", "Place or select the vocal region on the track"));
        else                                                              centredMessage (T ("Sin pista analizada", "No track analysed"), T ("ARA: pon el plugin sobre el evento de audio.  Transfer: pulsa ANALIZAR PISTA y dale Play.", "ARA: drop the plugin on the audio event.  Transfer: press ANALYSE TRACK and hit Play."));
        return;
    }

    const auto& d = *data;
    const int cols = (int) d.peakDb.size();
    auto colX = [&] (int c) { return plot.getX() + plot.getWidth() * (float) c / (float) cols; };
    auto secX = [&] (double s) { return plot.getX() + plot.getWidth() * (float) (s / juce::jmax (0.001, d.durationSec)); };

    // ---- silencios: zonas suaves que se funden en los bordes (como en el diseno)
    if (showSilence)
        for (int c = 0; c < cols;)
        {
            if (d.voiced[(size_t) c]) { ++c; continue; }
            int e = c; while (e < cols && ! d.voiced[(size_t) e]) ++e;
            const float pad = plot.getWidth() * 0.012f;
            auto zone = juce::Rectangle<float> (colX (c) - pad, r.getY(), colX (e) - colX (c) + 2 * pad, r.getHeight()).getIntersection (r);
            juce::ColourGradient z (juce::Colour (0x00141e2a), zone.getX(), 0, juce::Colour (0x00141e2a), zone.getRight(), 0, false);
            z.addColour (0.3, juce::Colour (0xf2141e2a));
            z.addColour (0.7, juce::Colour (0xf2141e2a));
            g.setGradientFill (z);
            g.fillRect (zone);
            c = e;
        }

    // ---- barras finas y separadas, centradas (altura = RMS, como el diseno)
    {
        const int bars = 170;
        const float slot = plot.getWidth() / (float) bars;
        const float bw = juce::jmax (2.0f, slot - 2.0f);
        for (int b = 0; b < bars; ++b)
        {
            const int c0 = b * cols / bars, c1 = juce::jmax (c0 + 1, (b + 1) * cols / bars);
            double pw = 0.0; int n = 0, sibCount = 0, voicedCount = 0;
            for (int c = c0; c < c1 && c < cols; ++c)
            {
                pw += std::pow (10.0, d.rmsDb[(size_t) c] / 10.0); ++n;
                sibCount += d.sibilant[(size_t) c];
                voicedCount += d.voiced[(size_t) c];
            }
            const float barDb = powerToDb (pw / juce::jmax (1, n));
            const bool vc = voicedCount * 2 >= n;
            const bool sb = showS && sibCount * 3 >= n;
            const bool sMark = showS && sibCount > 0 && ! sb;
            // altura relativa al nivel tipico de la toma (asi una voz grabada baja tambien se ve grande)
            const float rel = juce::jlimit (0.0f, 1.0f, (barDb + kAesRmsOffsetDb - (d.inputDb - 30.0f)) / 38.0f);
            float h = plot.getHeight() * 0.86f * rel * rel;
            if (! vc && ! sb) h = juce::jlimit (3.0f, 9.0f, h);
            else h = juce::jmax (h, 14.0f);
            const juce::Colour col = sb ? amber : (vc ? (b % 2 ? cyan : juce::Colour (0xff36b4ea)) : silence);
            g.setColour (col.withAlpha (vc || sb ? 1.0f : 0.9f));
            g.fillRoundedRectangle (plot.getX() + (float) b * slot + (slot - bw) * 0.5f, cy - h * 0.5f, bw, h, 2.0f);
            if (sMark)
            {
                g.setColour (amber);
                const float xm = plot.getX() + (float) b * slot + (slot - bw) * 0.5f;
                g.fillRoundedRectangle (xm, cy - h * 0.5f - 5.0f, bw, 3.0f, 1.0f);
                g.fillRoundedRectangle (xm, cy + h * 0.5f + 2.0f, bw, 3.0f, 1.0f);
            }
        }
    }

    // ---- linea del objetivo
    {
        juce::Path line; line.startNewSubPath (plot.getX(), cy); line.lineTo (plot.getRight(), cy);
        const float dash[] = { 6.0f, 6.0f };
        juce::Path dashed; juce::PathStrokeType (1.0f).createDashedStroke (dashed, line, dash, 2);
        g.setColour (text.withAlpha (0.55f));
        g.fillPath (dashed);
        const auto tag = T ("ENTRADA ", "INPUT ") + juce::String (d.inputDb, 1).replace ("-", juce::String::fromUTF8 ("\xe2\x88\x92"))
                       + juce::String::fromUTF8 ("  \xe2\x86\x92  ") + T ("SALIDA ", "OUTPUT ") + juce::String (d.outputDb, 1).replace ("-", juce::String::fromUTF8 ("\xe2\x88\x92")) + " dB RMS";
        auto tagR = juce::Rectangle<float> (plot.getRight() - 314, r.getBottom() - 30, 310, 21);
        g.setColour (well.withAlpha (0.85f));
        g.fillRoundedRectangle (tagR, 4.0f);
        g.setColour (text);
        g.setFont (f.ui (12.5f, true));
        g.drawText (tag, tagR, juce::Justification::centred);
    }

    // ---- curva de ganancia (emparejado): un punto por barra, suavizada para leerla facil
    std::vector<juce::Point<float>> curvePts;
    auto gy = [&] (float db) { return cy - juce::jlimit (-12.0f, 12.0f, db) * halfH / 12.0f * 0.8f; };
    if (showLevel)
    {
        const int pts = 170;
        std::vector<float> v ((size_t) pts, 0.0f);
        for (int b = 0; b < pts; ++b)
        {
            const int c0 = b * cols / pts, c1 = juce::jmax (c0 + 1, (b + 1) * cols / pts);
            double acc = 0; int cnt = 0;
            for (int c = c0; c < c1 && c < cols; ++c) { acc += d.gainDb[(size_t) c]; ++cnt; }
            v[(size_t) b] = (float) (acc / juce::jmax (1, cnt));
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            auto t = v;
            for (int b = 1; b < pts - 1; ++b) v[(size_t) b] = 0.25f * t[(size_t) b - 1] + 0.5f * t[(size_t) b] + 0.25f * t[(size_t) b + 1];
        }
        juce::Path curve;
        for (int b = 0; b < pts; ++b)
        {
            const juce::Point<float> pt (plot.getX() + plot.getWidth() * ((float) b + 0.5f) / (float) pts, gy (v[(size_t) b]));
            curvePts.push_back (pt);
            if (b == 0) curve.startNewSubPath (pt); else curve.lineTo (pt);
        }
        for (int i = 3; i >= 1; --i) { g.setColour (mint.withAlpha (0.06f * (float) (4 - i))); g.strokePath (curve, juce::PathStrokeType (2.0f + (float) i * 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        g.setColour (mint);
        g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // ---- etiqueta del silencio mas largo: cuanto baja y si se limpio el ruido
    if (showSilence)
    {
        int bestC = -1, bestLen = 0;
        for (int c = 0; c < cols;)
        {
            if (d.voiced[(size_t) c]) { ++c; continue; }
            int e = c; while (e < cols && ! d.voiced[(size_t) e]) ++e;
            if (c > 0 && e < cols && e - c > bestLen) { bestLen = e - c; bestC = c; }
            c = e;
        }
        if (bestC >= 0)
        {
            juce::String t = T ("RUIDO ", "NOISE ") + juce::String (d.silenceDb, 0).replace ("-", juce::String::fromUTF8 ("\xe2\x88\x92")) + " dB";
            if (d.cleanOn) t << "  " << juce::String::fromUTF8 ("\xc2\xb7") << "  " << T ("LIMPIO", "CLEAN");
            const auto font = f.label (12.5f);
            juce::GlyphArrangement ga; ga.addLineOfText (font, t, 0, 0);
            const float w = ga.getBoundingBox (0, -1, true).getWidth() + 2.0f * (float) t.length() + 14.0f;
            const float x = juce::jlimit (plot.getX(), plot.getRight() - w, colX (bestC + bestLen / 2) - w * 0.5f);
            auto chip = juce::Rectangle<float> (x, r.getBottom() - 30, w, 21);
            g.setColour (well.withAlpha (0.85f)); g.fillRoundedRectangle (chip, 4.0f);
            g.setColour (text);
            drawSpaced (g, t, chip, font, 2.0f, juce::Justification::centred);
        }
    }

    // ---- regla de tiempo
    g.setColour (text);
    g.setFont (f.ui (12.0f, true));
    const int ticks = 8;
    for (int i = 0; i < ticks; ++i)
    {
        const double s = d.durationSec * i / (ticks - 1);
        const auto label = juce::String ((int) s / 60) + ":" + juce::String ((int) s % 60).paddedLeft ('0', 2);
        const float x = secX (s);
        g.drawText (label, juce::Rectangle<float> (60, ruler.getHeight()).withCentre ({ juce::jlimit (plot.getX() + 20, plot.getRight() - 20, x), ruler.getCentreY() }), juce::Justification::centred);
    }
}
} // namespace uvp
