// Unity Vocal Pro - pruebas del motor (sin DAW)
#include <juce_dsp/juce_dsp.h>
#include "dsp/VocalAnalysis.h"
#include "dsp/NoiseReducer.h"
#include "dsp/BxRms.h"
#include "dsp/LiveProcessor.h"
#include "dsp/SourceRenderer.h"

#include <cstdio>
#include <random>

using namespace uvp;

static int failures = 0;
static void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FALLA", what); if (! ok) ++failures; }

static int realVocal (const char* path)
{
    juce::File f (path);
    juce::MemoryBlock mb; f.loadFileAsData (mb);
    const auto n = (int64_t) (mb.getSize() / sizeof (float));
    const float* x = (const float*) mb.getData();
    const double fs = 48000.0;
    auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto feats = computeFeatures (x, n, fs);
    auto t1 = juce::Time::getMillisecondCounterHiRes();
    std::printf ("voz real: %.1f s analizada en %.0f ms  ruido %.1f dB  brillo auto %.3f\n", n / fs, t1 - t0, feats.noiseFloorDb, feats.autoBrightness);

    auto spread = [&] (const GainPlan* plan, const char* label)
    {
        const int w = (int) (0.4 * fs);
        std::vector<float> lv; float maxPk = -150.0f;
        for (int64_t a = 0; a + w <= n; a += w)
        {
            double p = 0; int c = 0;
            for (int64_t i = a; i < a + w; ++i)
            {
                const float g = plan != nullptr ? plan->gainAt (i) : 1.0f;
                const float y = x[i] * g;
                maxPk = std::max (maxPk, std::abs (y));
                if (plan != nullptr && plan->isSibilantAt (i)) continue;
                p += (double) y * y; ++c;
            }
            const float d = powerToDb (p / std::max (1, c));
            if (d > (plan != nullptr ? plan->outputDb - 25.0f : -50.0f)) lv.push_back (d);
        }
        std::sort (lv.begin(), lv.end());
        auto pc = [&] (double q) { return lv[(size_t) (q * (double) (lv.size() - 1))]; };
        std::printf ("  %-30s p5 %6.1f  p25 %6.1f  p50 %6.1f  p75 %6.1f  p95 %6.1f  | IQR %4.1f  90%% %4.1f  pico %5.1f dBFS\n",
                     label, pc (0.05), pc (0.25), pc (0.5), pc (0.75), pc (0.95), pc (0.75) - pc (0.25), pc (0.95) - pc (0.05), gainToDb (maxPk));
    };
    spread (nullptr, "original");
    for (float amt : { 0.5f, 0.7f, 0.85f })
    {
        AnalysisSettings s; s.amount = amt;
        auto t2 = juce::Time::getMillisecondCounterHiRes();
        auto plan = computePlan (feats, s);
        auto t3 = juce::Time::getMillisecondCounterHiRes();
        char label[64]; std::snprintf (label, sizeof label, "cantidad %d%% (plan %.0f ms)", (int) (amt * 100), t3 - t2);
        spread (&plan, label);
        if (amt > 0.69f && amt < 0.71f)
            std::printf ("  entrada %.1f -> salida %.1f dB RMS, base %+.1f dB, frases %zu, S %d, umbral S %.3f\n",
                         plan.inputDb, plan.outputDb, plan.staticGainDb, plan.phrases.size(), plan.numSibilants, plan.brightnessThreshold);
    }
    AnalysisSettings ag; ag.autoGain = true;
    auto pag = computePlan (feats, ag);
    spread (&pag, "AUTO GAIN (cantidad 70%)");
    return 0;
}

int main (int argc, char** argv)
{
    if (argc > 1) return realVocal (argv[1]);

    const double fs = 48000.0;
    std::mt19937 rng (7);
    std::normal_distribution<float> gauss (0.0f, 1.0f);

    // ---- BxRms: una senoidal de pico 1.0 debe marcar -3.0 dB (sin +3 dB)
    {
        BxRms m; m.prepare (fs);
        for (int i = 0; i < (int) fs * 3; ++i) m.push (std::sin (2.0 * 3.14159265 * 1000.0 * i / fs));
        std::printf ("      senoidal 0 dBFS pico -> %.2f dB RMS\n", m.getDb());
        check (std::abs (m.getDb() + 3.01f) < 0.1f, "BxRms sin +3 dB");
    }

    // ---- Voz sintetica: 5 frases a distintos niveles, silencios con ruido de sala y "S"
    const float levels[] = { -16.0f, -10.5f, -20.0f, -6.0f, -13.0f };
    std::vector<float> x, xLive;   // xLive: las mismas frases sin valles (la prueba de Live de siempre)
    bool wordGaps = true;
    auto addNoise = [&] (double seconds) { for (int i = 0; i < (int) (seconds * fs); ++i) x.push_back (0.0015f * gauss (rng)); };
    auto addPhrase = [&] (double seconds, float rmsDb)
    {
        const float amp = dbToGain (rmsDb) * 1.2f; // varias armonicas -> RMS aproximado
        const size_t start = x.size();
        for (int i = 0; i < (int) (seconds * fs); ++i)
        {
            const double t = i / fs;
            // palabras de ~0.4 s separadas por un valle corto (una nota larga sin valles no se sube: eso
            // se prueba aparte, mas abajo)
            const double env = (wordGaps && std::fmod (t, 0.4) < 0.03 ? 0.03 : 1.0) * (0.8 + 0.2 * std::sin (2.0 * 3.14159265 * 3.0 * t));
            double v = 0.0;
            for (int h = 1; h <= 6; ++h) v += std::sin (2.0 * 3.14159265 * 180.0 * h * t) / h;
            x.push_back ((float) (amp * env * v * 0.75) + 0.0015f * gauss (rng));
        }
        // una "S": ruido agudo de 90 ms en medio de la frase
        const size_t sStart = start + (size_t) (seconds * fs * 0.5);
        juce::dsp::IIR::Filter<float> hpS;
        hpS.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass (fs, 5500.0);
        for (size_t i = sStart; i < sStart + (size_t) (0.09 * fs) && i < x.size(); ++i)
            x[i] = hpS.processSample (gauss (rng) * amp * 0.9f);
    };

    wordGaps = false;
    addNoise (1.0);
    for (float l : levels) { addPhrase (1.6, l); addNoise (0.7); }
    xLive.swap (x);
    rng.seed (7);
    wordGaps = true;
    addNoise (1.0);
    for (float l : levels) { addPhrase (1.6, l); addNoise (0.7); }

    auto feats = computeFeatures (x.data(), (int64_t) x.size(), fs);
    std::printf ("      bloques %zu  piso de ruido %.1f dB  huella %zu bandas\n",
                 feats.frames.size(), feats.noiseFloorDb, feats.noiseProfile.size());
    check (feats.noiseFloorDb < -45.0f && feats.noiseFloorDb > -75.0f, "piso de ruido detectado");
    check (! feats.noiseProfile.empty(), "huella de ruido aprendida en los silencios");

    AnalysisSettings s;
    s.peakCeilingDb = 6.0f; // aqui se mide la precision del nivelado (el techo se prueba aparte)
    s.amount = 1.0f;        // emparejado completo para medir la precision
    auto plan = computePlan (feats, s);
    std::printf ("      frases %zu  referencia %.1f dB RMS (%s)  objetivo %.1f  S %d\n",
                 plan.phrases.size(), plan.referenceDb, plan.referenceFound ? "encontrada" : "estimada",
                 plan.targetDb, plan.numSibilants);
    for (auto& ph : plan.phrases)
        std::printf ("        frase %.2f-%.2fs  nivel %.1f  ajuste %+.1f dB%s\n",
                     ph.start / fs, ph.end / fs, ph.levelDb, ph.gainDb, ph.isReference ? "  <- referencia" : "");

    check (plan.phrases.size() == 5, "5 frases detectadas");
    check (plan.referenceFound && std::abs (plan.outputDb - s.targetDb) < 0.1f, "la salida tipica queda en el objetivo");
    check (plan.numSibilants >= 4, "S detectadas");

    // despues de aplicar la curva, cada frase debe quedar cerca del objetivo
    bool allNear = true;
    for (auto& ph : plan.phrases)
    {
        double p = 0.0; int64_t cnt = 0;
        const int64_t a = ph.start + (ph.end - ph.start) / 5, b = ph.end - (ph.end - ph.start) / 5;
        for (int64_t i = a; i < b; ++i)
        {
            if (plan.isSibilantAt (i)) continue;
            const float y = x[(size_t) i] * plan.gainAt (i);
            p += (double) y * y; ++cnt;
        }
        const float outDb = powerToDb (p / (double) std::max<int64_t> (1, cnt));
        std::printf ("        salida frase %.2fs -> %.1f dB RMS\n", ph.start / fs, outDb);
        // si la frase pide mas que el Rango maximo, se queda en el limite (+/-12 dB)
        const float expected = plan.targetDb;
        if (std::abs (outDb - expected) > 1.5f) allNear = false;
    }
    check (allNear, "frases a +/-1.5 dB del objetivo (respetando el Rango maximo)");

    // ---- nota sostenida: una nota larga y suave (sin valles) no queda mas alta que la grabacion
    {
        std::vector<float> y;
        auto tone = [&] (double sec, float db, bool words)
        {
            const float amp = dbToGain (db) * 1.2f;
            for (int i = 0; i < (int) (sec * fs); ++i)
            {
                const double t = i / fs;
                const double env = words && std::fmod (t, 0.4) < 0.03 ? 0.03 : 1.0;
                double v = 0.0;
                for (int h = 1; h <= 6; ++h) v += std::sin (2.0 * 3.14159265 * 200.0 * h * t) / h;
                y.push_back ((float) (amp * env * v * 0.75) + 0.0015f * gauss (rng));
            }
        };
        auto gap = [&] (double sec) { for (int i = 0; i < (int) (sec * fs); ++i) y.push_back (0.0015f * gauss (rng)); };
        gap (0.8); tone (3.0, -10.0f, true); gap (0.6); tone (2.0, -18.0f, false); gap (0.6); tone (3.0, -10.0f, true); gap (0.8);
        auto f2 = computeFeatures (y.data(), (int64_t) y.size(), fs);
        AnalysisSettings s2; s2.autoGain = true;
        auto p2 = computePlan (f2, s2);
        const int64_t mid = (int64_t) ((0.8 + 3.0 + 0.6 + 1.0) * fs);
        const float g = gainToDb (p2.gainAt (mid));
        std::printf ("      nota larga suave: ganancia %+.2f dB\n", g);
        check (g <= 0.05f, "nota sostenida nunca mas alta que la grabacion");
    }

    // los silencios bajan ~10 dB (no a cero)
    {
        const float gSil = plan.gainAt ((int64_t) (0.3 * fs));
        std::printf ("      ganancia en silencio inicial: %.1f dB\n", gainToDb (gSil));
        const float rel = gainToDb (gSil) - plan.staticGainDb;
        std::printf ("      silencio relativo a la ganancia de base: %.1f dB\n", rel);
        check (rel < -8.0f && rel > -12.5f, "silencio atenuado suave (no a cero)");
    }

    // el techo de picos frena la subida (sin limitar) cuando hace falta
    {
        AnalysisSettings s2; s2.peakCeilingDb = -6.0f;
        auto p2 = computePlan (feats, s2);
        float maxPk = -150.0f;
        for (size_t i = 0; i < x.size(); i += 16) maxPk = std::max (maxPk, gainToDb (std::abs (x[i]) * p2.gainAt ((int64_t) i)));
        std::printf ("      con techo -6 dBFS el pico de salida es %.1f dBFS\n", maxPk);
        check (maxPk < -5.0f, "el techo de picos frena la subida");
    }

    // ---- Reductor: con cantidad 0 debe devolver la senal identica retrasada N muestras
    {
        NoiseReducer nr; nr.prepare (10, fs); nr.setAmount (0.0f);
        double err = 0.0, ref = 0.0;
        const int N = nr.getLatency();
        std::vector<float> out (x.size());
        for (size_t i = 0; i < x.size(); ++i) out[i] = nr.processSample (x[i]);
        for (size_t i = (size_t) N * 4; i < x.size(); ++i) { const double d = out[i] - x[i - (size_t) N]; err += d * d; ref += (double) x[i - (size_t) N] * x[i - (size_t) N]; }
        const float snr = (float) (10.0 * std::log10 (ref / std::max (1.0e-20, err)));
        std::printf ("      reconstruccion con limpieza en 0: %.1f dB de precision\n", snr);
        check (snr > 60.0f, "limpieza en 0 = senal intacta (solo retraso)");

        // con la huella y cantidad alta, el ruido de los silencios debe bajar
        NoiseReducer nr2; nr2.prepare (10, fs); nr2.setProfile (feats.noiseProfile); nr2.setAmount (0.6f);
        for (size_t i = 0; i < x.size(); ++i) out[i] = nr2.processSample (x[i]);
        double eIn = 0, eOut = 0;
        for (int i = (int) (0.2 * fs); i < (int) (0.9 * fs); ++i) { eIn += (double) x[(size_t) i] * x[(size_t) i]; eOut += (double) out[(size_t) (i + N)] * out[(size_t) (i + N)]; }
        const float red = (float) (10.0 * std::log10 (eIn / std::max (1.0e-20, eOut)));
        std::printf ("      ruido de sala reducido %.1f dB\n", red);
        check (red > 6.0f, "la limpieza baja el ruido de sala");
    }

    // ---- Transfer/ARA: render con limpieza "adelantada" = misma alineacion, sin latencia
    {
        SourceRenderer r; r.prepare (fs, 512, 1);
        r.setNoiseProfile (&feats.noiseProfile);
        RenderOptions o; o.cleanOn = true; o.cleanAmount = 0.0f; // limpieza en 0: debe salir igual a la curva sola
        SourceRenderer::ReadFn read = [&] (juce::AudioBuffer<float>& d, int ds, int n, int64_t st)
        {
            for (int i = 0; i < n; ++i) { const auto k = st + i; d.setSample (0, ds + i, (k >= 0 && k < (int64_t) x.size()) ? x[(size_t) k] : 0.0f); }
            return true;
        };
        juce::AudioBuffer<float> out (2, 512);
        double err = 0, ref = 0;
        for (int64_t pos = 48000; pos < 48000 * 6; pos += 512)
        {
            r.render (read, pos, 512, out, 0, false, &plan, o);
            for (int i = 0; i < 512; ++i)
            {
                const float want = x[(size_t) (pos + i)] * plan.gainAt (pos + i);
                const float d = out.getSample (1, i) - want;
                err += (double) d * d; ref += (double) want * want;
            }
        }
        const float snr = (float) (10.0 * std::log10 (ref / std::max (1.0e-20, err)));
        std::printf ("      render Transfer/ARA alineado: %.1f dB de precision\n", snr);
        check (snr > 60.0f, "render offline con latencia cero (limpieza adelantada)");
    }

    // ---- Live: perfil Mezcla y Grabacion, sin NaN y nivelando hacia el objetivo
    for (int prof = 0; prof < 2; ++prof)
    {
        LiveProcessor lp; lp.prepare (fs, 256, 1);
        LiveProcessor::Settings ls; ls.a.peakCeilingDb = 6.0f; ls.cleanOn = true; ls.cleanAmount = 0.3f; ls.a.autoGain = true;
        std::vector<float> y (xLive.size());
        juce::AudioBuffer<float> b (1, 256);
        bool finite = true;
        for (size_t pos = 0; pos + 256 <= xLive.size(); pos += 256)
        {
            for (int i = 0; i < 256; ++i) b.setSample (0, i, xLive[pos + (size_t) i]);
            lp.process (b, ls, prof == 1, false);
            for (int i = 0; i < 256; ++i) { y[pos + (size_t) i] = b.getSample (0, i); finite &= std::isfinite (b.getSample (0, i)); }
        }
        const int lat = lp.getLatency();
        // nivel de salida de la frase mas baja (-20 dB aprox) en su tramo final
        const auto& ph = plan.phrases[2];
        double p = 0, pin = 0; int64_t cnt = 0;
        for (int64_t i = ph.start + (ph.end - ph.start) / 2; i < ph.end - 4800; ++i)
        {
            const float v = y[(size_t) (i + lat)]; p += (double) v * v; pin += (double) xLive[(size_t) i] * xLive[(size_t) i]; ++cnt;
        }
        const float outDb = powerToDb (p / (double) std::max<int64_t> (1, cnt));
        const float inDb = powerToDb (pin / (double) std::max<int64_t> (1, cnt));   // el mismo tramo, en la entrada
        std::printf ("      Live %s: latencia %.1f ms, frase baja %.1f -> %.1f dB RMS\n",
                     prof == 0 ? "Mezcla" : "Grabacion", 1000.0 * lat / fs, inDb, outDb);
        check (finite, prof == 0 ? "Live Mezcla sin valores invalidos" : "Live Grabacion sin valores invalidos");
        check (outDb > inDb + 3.0f, prof == 0 ? "Live Mezcla sube la frase baja" : "Live Grabacion sube la frase baja");
    }

    // ---- colas y espacios con Silencios ENCENDIDO: un eco, cola o respiracion suelto poco despues de la frase
    //      (22 dB por debajo de la voz) no sube mas que la frase de la que viene. Antes, con Silencios encendido, las
    //      colas y respiraciones subian de golpe hasta +18 dB (Transfer en Mac); ARA, Transfer y Live igual.
    {
        std::vector<float> y;
        auto gap = [&] (double sec) { for (int i = 0; i < (int) (sec * fs); ++i) y.push_back (0.0015f * gauss (rng)); };
        auto words = [&] (double sec, float db)
        {
            const float amp = dbToGain (db) * 1.2f;
            for (int i = 0; i < (int) (sec * fs); ++i)
            {
                const double t = i / fs, env = std::fmod (t, 0.4) < 0.03 ? 0.03 : 1.0;
                double v = 0.0;
                for (int h = 1; h <= 6; ++h) v += std::sin (2.0 * 3.14159265 * 190.0 * h * t) / h;
                y.push_back ((float) (amp * env * v * 0.75) + 0.0015f * gauss (rng));
            }
        };
        auto echo = [&] (double sec, float db)   // eco/cola suelto con tono (como el delay de TEJADA)
        {
            const float amp = dbToGain (db) * 1.2f;
            for (int i = 0; i < (int) (sec * fs); ++i)
            {
                const double t = i / fs;
                double v = 0.0;
                for (int h = 1; h <= 6; ++h) v += std::sin (2.0 * 3.14159265 * 190.0 * h * t) / h;
                y.push_back ((float) (amp * v * 0.75) + 0.0015f * gauss (rng));
            }
        };
        gap (0.8);
        words (2.4, -12.0f); gap (0.25); echo (0.5, -34.0f); gap (0.8);
        words (2.4, -12.0f); gap (0.25); echo (0.5, -34.0f); gap (0.8);
        const int64_t wordEnd = (int64_t) ((0.8 + 2.2) * fs), tailMid = (int64_t) ((0.8 + 2.4 + 0.25 + 0.25) * fs);

        auto f3 = computeFeatures (y.data(), (int64_t) y.size(), fs);
        AnalysisSettings s3; s3.autoGain = true;   // Silencios encendido (protectTails = false), como viene de fabrica
        auto p3 = computePlan (f3, s3);
        float tailMax = -100.0f;
        for (int64_t i = tailMid - (int64_t) (0.15 * fs); i < tailMid + (int64_t) (0.15 * fs); i += 240)
            tailMax = std::max (tailMax, gainToDb (p3.gainAt (i)));
        const float wordG = gainToDb (p3.gainAt (wordEnd));
        std::printf ("      eco suelto con Silencios encendido: frase %+.1f dB, eco max %+.1f dB\n", wordG, tailMax);
        check (tailMax <= wordG + 1.0f, "ARA/Transfer: la cola no sube mas que la frase (Silencios encendido)");

        // Live (Mezcla): mismo audio en tiempo real
        LiveProcessor lp; lp.prepare (fs, 256, 1);
        LiveProcessor::Settings ls; ls.a.autoGain = true;
        std::vector<float> out (y.size(), 0.0f);
        juce::AudioBuffer<float> b (1, 256);
        for (size_t pos = 0; pos + 256 <= y.size(); pos += 256)
        {
            for (int i = 0; i < 256; ++i) b.setSample (0, i, y[pos + (size_t) i]);
            lp.process (b, ls, false, false);
            for (int i = 0; i < 256; ++i) out[pos + (size_t) i] = b.getSample (0, i);
        }
        const int lat = lp.getLatency();
        auto gainOver = [&] (int64_t a, int64_t len)
        {
            double pi = 0.0, po = 0.0;
            for (int64_t i = a; i < a + len && i + lat < (int64_t) out.size(); ++i)
            { pi += (double) y[(size_t) i] * y[(size_t) i]; const float o = out[(size_t) (i + lat)]; po += (double) o * o; }
            return powerToDb (po / std::max (1.0e-20, pi) );
        };
        const float liveWord = gainOver (wordEnd, (int64_t) (0.2 * fs));   // final de la frase de la que viene el eco
        const float liveTail = gainOver (tailMid - (int64_t) (0.15 * fs), (int64_t) (0.3 * fs));
        std::printf ("      Live eco suelto: frase %+.1f dB, eco %+.1f dB\n", liveWord, liveTail);
        // Live sigue la misma regla, pero con la voz tipica medida en vivo (sin ver la cancion entera): margen 3 dB
        // (antes de la proteccion este eco subia ~6 dB sobre la frase, y en voces reales hasta +18 dB)
        check (liveTail <= liveWord + 3.0f, "Live: la cola no sube mas que la frase");
    }

    // ---- techo de picos en voz ESTEREO: con un canal mas fuerte que el otro, ningun canal pasa el techo
    //      (antes se media sobre la mezcla mono y un canal podia pasarlo ~0.5 dB: TEJADA en ARA/Transfer)
    {
        const int n = (int) (8.0 * fs);
        std::vector<float> Lc ((size_t) n), Rc ((size_t) n), mono ((size_t) n), pk ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / fs;
            double v = 0.0;
            for (int h = 1; h <= 6; ++h) v += std::sin (2.0 * 3.14159265 * 210.0 * h * t) / h;
            const float env = (float) (0.6 + 0.4 * std::sin (2.0 * 3.14159265 * 0.5 * t));
            Lc[(size_t) i] = (float) (0.55 * env * v) + 0.0015f * gauss (rng);   // izquierdo ~6 dB mas bajo
            Rc[(size_t) i] = (float) (1.10 * env * v) + 0.0015f * gauss (rng);   // derecho mas fuerte
            mono[(size_t) i] = 0.5f * (Lc[(size_t) i] + Rc[(size_t) i]);
            pk[(size_t) i] = std::max (std::abs (Lc[(size_t) i]), std::abs (Rc[(size_t) i]));
        }
        auto fs4 = computeFeatures (mono.data(), n, fs, {}, pk.data());
        AnalysisSettings s4; s4.targetDb = -6.0f; s4.peakCeilingDb = -1.0f;   // objetivo alto: obliga a frenar con el techo
        auto p4 = computePlan (fs4, s4);
        float worst = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float g = p4.gainAt (i);
            worst = std::max (worst, std::max (std::abs (Lc[(size_t) i] * g), std::abs (Rc[(size_t) i] * g)));
        }
        std::printf ("      estereo: pico del canal mas alto %.2f dBFS (techo -1.0)\n", gainToDb (worst));
        check (gainToDb (worst) <= -0.9f, "estereo: ningun canal pasa el techo de picos");
    }

    // ---- arranque de Live con AUTO GAIN apagado: el primer sonido (una respiracion y luego la frase) no sube
    //      de golpe mientras aprende la voz tipica (antes +20..+30 dB al empezar a sonar)
    {
        std::vector<float> y;
        auto gap = [&] (double sec) { for (int i = 0; i < (int) (sec * fs); ++i) y.push_back (0.0005f * gauss (rng)); };
        gap (0.6);
        for (int i = 0; i < (int) (0.15 * fs); ++i) y.push_back (0.004f * gauss (rng));   // respiracion ~ -48 dB
        const size_t phraseAt = y.size();
        const float amp = dbToGain (-16.0f) * 1.2f;
        for (int i = 0; i < (int) (4.0 * fs); ++i)
        {
            const double t = i / fs, env = std::fmod (t, 0.4) < 0.03 ? 0.03 : 1.0;
            double v = 0.0;
            for (int h = 1; h <= 6; ++h) v += std::sin (2.0 * 3.14159265 * 190.0 * h * t) / h;
            y.push_back ((float) (amp * env * v * 0.75) + 0.0005f * gauss (rng));
        }
        LiveProcessor lp; lp.prepare (fs, 256, 1);
        LiveProcessor::Settings ls; ls.a.autoGain = false; ls.a.targetDb = -13.5f - kAesRmsOffsetDb;
        std::vector<float> out (y.size(), 0.0f);
        juce::AudioBuffer<float> b (1, 256);
        for (size_t pos = 0; pos + 256 <= y.size(); pos += 256)
        {
            for (int i = 0; i < 256; ++i) b.setSample (0, i, y[pos + (size_t) i]);
            lp.process (b, ls, false, false);
            for (int i = 0; i < 256; ++i) out[pos + (size_t) i] = b.getSample (0, i);
        }
        const int lat = lp.getLatency();
        auto gainOver = [&] (size_t a, size_t len)
        {
            double pi = 0.0, po = 0.0;
            for (size_t i = a; i < a + len && i + (size_t) lat < out.size(); ++i)
            { pi += (double) y[i] * y[i]; const float o = out[i + (size_t) lat]; po += (double) o * o; }
            return powerToDb (po / std::max (1.0e-20, pi));
        };
        const float startG = std::max (gainOver (phraseAt, (size_t) (0.05 * fs)), gainOver (phraseAt + (size_t) (0.1 * fs), (size_t) (0.1 * fs)));
        const float settledG = gainOver (phraseAt + (size_t) (3.0 * fs), (size_t) (0.8 * fs));
        std::printf ("      Live arranque (AUTO GAIN apagado): al empezar %+.1f dB, estable %+.1f dB\n", startG, settledG);
        check (startG <= settledG + 3.0f, "Live: al empezar a sonar no sube de golpe (AUTO GAIN apagado)");
    }

    // ---- S a 96 kHz: la misma voz con S generada a 48 y a 96 kHz debe detectar las mismas S (antes, a 96 kHz la
    //      planitud se media hasta 48 kHz, zona vacia, y casi ninguna S se detectaba: se subian como palabras)
    {
        auto makeVoice = [&] (double rate, std::vector<float>& out)
        {
            std::mt19937 r2 (11); std::normal_distribution<float> g2 (0.0f, 1.0f);
            out.clear();
            auto noise = [&] (double sec) { for (int i = 0; i < (int) (sec * rate); ++i) out.push_back (0.0015f * g2 (r2)); };
            noise (0.8);
            for (int ph = 0; ph < 4; ++ph)
            {
                const float amp = dbToGain (-14.0f) * 1.2f;
                const size_t st = out.size();
                for (int i = 0; i < (int) (1.6 * rate); ++i)
                {
                    const double t = i / rate, env = std::fmod (t, 0.4) < 0.03 ? 0.03 : 1.0;
                    double v = 0.0;
                    for (int h = 1; h <= 6; ++h) v += std::sin (2.0 * 3.14159265 * 180.0 * h * t) / h;
                    out.push_back ((float) (amp * env * v * 0.75) + 0.0015f * g2 (r2));
                }
                // S de 90 ms: ruido filtrado entre 5.5 y 12 kHz (lo que tiene una S de verdad, sin nada sobre 24 kHz)
                juce::dsp::IIR::Filter<float> hpS, lpS;
                hpS.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass (rate, 5500.0);
                lpS.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (rate, 12000.0);
                const size_t s0 = st + (size_t) (0.8 * rate);
                for (size_t i = s0; i < s0 + (size_t) (0.09 * rate) && i < out.size(); ++i)
                    out[i] = lpS.processSample (hpS.processSample (g2 (r2) * amp * 0.9f));
                noise (0.7);
            }
        };
        std::vector<float> v48, v96;
        makeVoice (48000.0, v48); makeVoice (96000.0, v96);
        AnalysisSettings s5;
        auto p48 = computePlan (computeFeatures (v48.data(), (int64_t) v48.size(), 48000.0), s5);
        auto p96 = computePlan (computeFeatures (v96.data(), (int64_t) v96.size(), 96000.0), s5);
        std::printf ("      S detectadas: a 48 kHz %d, a 96 kHz %d\n", p48.numSibilants, p96.numSibilants);
        check (p48.numSibilants >= 3 && std::abs (p48.numSibilants - p96.numSibilants) <= 1, "las S se detectan igual a 48 y a 96 kHz");
    }

    std::printf ("\n%s (%d fallas)\n", failures == 0 ? "TODO OK" : "HAY FALLAS", failures);
    return failures == 0 ? 0 : 1;
}
