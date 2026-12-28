// Unity Vocal Pro - Peace Audio Labs
#include "VocalAnalysis.h"
#include "BxRms.h"
#include "NoiseReducer.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace uvp
{
bool AnalysisSettings::operator== (const AnalysisSettings& o) const noexcept
{
    auto same = [] (float a, float b) { return std::abs (a - b) < 1.0e-6f; };
    return same (targetDb, o.targetDb) && autoGain == o.autoGain && same (outputDb, o.outputDb)
        && same (amount, o.amount) && same (windowMs, o.windowMs) && same (peaks, o.peaks)
        && same (smoothingMs, o.smoothingMs) && same (maxRangeDb, o.maxRangeDb) && same (peakCeilingDb, o.peakCeilingDb)
        && same (attenuationDb, o.attenuationDb) && same (fadeMs, o.fadeMs) && same (protectionMs, o.protectionMs)
        && keepAmbience == o.keepAmbience && hardCut == o.hardCut
        && same (restGainDb, o.restGainDb) && same (sGainDb, o.sGainDb) && same (brightness, o.brightness)
        && same (tone, o.tone) && same (crossfadeMs, o.crossfadeMs);
}

float brightnessThresholdFor (float autoThreshold, float brightness) noexcept
{
    return juce::jlimit (0.002f, 0.98f, autoThreshold * std::pow (10.0f, kBrightnessDecades * juce::jlimit (-1.0f, 1.0f, brightness)));
}

float flatnessThresholdFor (float tone) noexcept
{
    // 45 -> 0.039 (ajustado contra splitS en 5 voces: principal, dobles y verso). Escala logaritmica:
    // 0 -> 0.004 (casi todo cuenta como S) .. 100 -> 0.63 (solo S muy ruidosas).
    // Antes era 0.02 + 0.29 x tone (45 -> 0.15): en dobles y coros botaba la mayoria de las S.
    return 0.004f * std::pow (10.0f, 2.2f * juce::jlimit (0.0f, 1.0f, tone));
}

//==============================================================================
float GainPlan::gainAt (int64_t sample) const noexcept
{
    if (gain.empty()) return 1.0f;
    const double x = (double) (sample - hop) / (double) hop;   // centro del bloque i = i*hop + hop
    if (x <= 0.0) return gain.front();
    const auto i0 = (size_t) x;
    if (i0 + 1 >= gain.size()) return gain.back();
    const float f = (float) (x - (double) i0);
    return gain[i0] + f * (gain[i0 + 1] - gain[i0]);
}

bool GainPlan::isSibilantAt (int64_t sample) const noexcept
{
    if (sibilant.empty() || sample < 0) return false;
    const auto i = (size_t) std::max<int64_t> (0, (sample - hop / 2) / hop);
    return i < sibilant.size() && sibilant[i] != 0;
}

//==============================================================================
VocalFeatures computeFeatures (const float* mono, int64_t numSamples, double sampleRate,
                               const std::function<bool()>& shouldExit)
{
    VocalFeatures f;
    f.sampleRate = sampleRate;
    f.numSamples = numSamples;
    f.hop = std::max (16, (int) std::lround (sampleRate * 0.005));
    const int hop = f.hop, win = 2 * hop;   // ventana de 10 ms, como splitS

    if (numSamples <= 0 || mono == nullptr)
        return f;

    int order = 4;
    while ((1 << order) < win) ++order;
    const int fftN = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> hann ((size_t) win), buf ((size_t) fftN * 2);
    for (int i = 0; i < win; ++i) hann[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * 3.14159265f * (float) i / (float) (win - 1));
    double hannPow = 0.0;
    for (auto w : hann) hannPow += (double) w * w;
    hannPow /= win;

    const double binHz = sampleRate / fftN;
    const int kLo = std::max (1, (int) std::lround (80.0 / binHz));
    const int kHi = (int) std::lround (4000.0 / binHz);
    const int kTop = std::min (fftN / 2, (int) std::lround (16000.0 / binHz));

    const auto numFrames = (size_t) std::max<int64_t> (1, (numSamples + hop - 1) / hop);
    f.frames.resize (numFrames);

    for (size_t fr = 0; fr < numFrames; ++fr)
    {
        if ((fr & 4095) == 0 && shouldExit && shouldExit())
            return {};

        const int64_t start = (int64_t) fr * hop;
        const int len = (int) std::min<int64_t> (win, numSamples - start);

        double e = 0.0; float pk = 0.0f;
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < len; ++i)
        {
            const float x = mono[start + i];
            e += (double) x * x;
            pk = std::max (pk, std::abs (x));
            buf[(size_t) i] = x * hann[(size_t) i];
        }
        fft.performRealOnlyForwardTransform (buf.data(), true);

        double tot = 0.0, hi = 0.0, logSum = 0.0, linSum = 0.0; int nb = 0;
        for (int k = kLo; k <= fftN / 2; ++k)
        {
            const double re = buf[(size_t) (2 * k)], im = buf[(size_t) (2 * k + 1)];
            const double p = re * re + im * im + 1.0e-20;
            tot += p;
            if (k >= kHi) hi += p;
            if (k >= kHi && k <= kTop) { logSum += std::log (p); linSum += p; ++nb; }
        }

        auto& ff = f.frames[fr];
        ff.rmsDb = powerToDb (e / std::max (1, len));
        ff.peakDb = gainToDb (pk);
        ff.hfRatio = (float) (hi / tot);
        ff.flatness = nb > 0 ? (float) (std::exp (logSum / nb) / (linSum / nb)) : 0.0f;
    }
    juce::ignoreUnused (hannPow);

    // ---- volumen percibido: ponderacion K (ITU BS.1770, la misma de LUFS), bloque a bloque.
    //      Una parte mas brillante suena mas fuerte aunque el RMS plano diga lo mismo: el nivelado
    //      se decide con esta medida para que lo que se OYE mas fuerte se baje.
    {
        const double pi = 3.14159265358979;
        double K = std::tan (pi * 1681.974450955533 / sampleRate);
        const double Vh = std::pow (10.0, 3.999843853973347 / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double Q1 = 0.7071752369554196;
        double a0 = 1.0 + K / Q1 + K * K;
        const double b10 = (Vh + Vb * K / Q1 + K * K) / a0, b11 = 2.0 * (K * K - Vh) / a0, b12 = (Vh - Vb * K / Q1 + K * K) / a0;
        const double a11 = 2.0 * (K * K - 1.0) / a0, a12 = (1.0 - K / Q1 + K * K) / a0;
        K = std::tan (pi * 38.13547087602444 / sampleRate);
        const double Q2 = 0.5003270373238773;
        a0 = 1.0 + K / Q2 + K * K;
        const double a21 = 2.0 * (K * K - 1.0) / a0, a22 = (1.0 - K / Q2 + K * K) / a0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, z1 = 0, z2 = 0, acc = 0.0;
        int cnt = 0; size_t fr = 0;
        for (int64_t i = 0; i < numSamples && fr < numFrames; ++i)
        {
            if ((i & 0xFFFFF) == 0 && shouldExit && shouldExit())
                return {};
            const double x = mono[i];
            const double y = b10 * x + b11 * x1 + b12 * x2 - a11 * y1 - a12 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            const double z = y - 2.0 * u1 + u2 - a21 * z1 - a22 * z2;
            u2 = u1; u1 = y; z2 = z1; z1 = z;
            acc += z * z;
            if (++cnt == hop) { f.frames[fr++].loudDb = powerToDb (acc / cnt); acc = 0.0; cnt = 0; }
        }
        if (cnt > 0 && fr < numFrames) f.frames[fr].loudDb = powerToDb (acc / cnt);
    }

    // piso de ruido: percentil 10 de los bloques con senal, y nunca mas de 20 dB bajo la mediana
    std::vector<float> levels;
    levels.reserve (numFrames);
    for (auto& ff : f.frames)
        if (ff.rmsDb > -120.0f) levels.push_back (ff.rmsDb);

    if (! levels.empty())
    {
        auto p10 = levels; auto med = levels;
        std::nth_element (p10.begin(), p10.begin() + (long) (p10.size() / 10), p10.end());
        std::nth_element (med.begin(), med.begin() + (long) (med.size() / 2), med.end());
        const float medDb = med[med.size() / 2];
        f.noiseFloorDb = std::min (p10[p10.size() / 10], medDb - 20.0f);
        // Compuerta de las S. Si la toma casi no tiene silencio (dobles, coros, clips editados) el
        // "piso" cae dentro de la voz suave y se botaban las S suaves (2 Vox: 5 de cada 10). En ese
        // caso se mide desde la voz: 32 dB bajo su nivel tipico (comparado con splitS en 5 voces).
        f.sibGateDb = std::max (-86.0f, f.noiseFloorDb < medDb - 21.0f ? f.noiseFloorDb + 2.0f : medDb - 32.0f);
    }

    // ---- calibracion automatica de las S (como splitS): el brillo de la voz y el de las S
    // forman dos grupos; el umbral es el valle entre ambos
    {
        std::vector<float> v;
        for (auto& ff : f.frames)
            if (ff.rmsDb > f.noiseFloorDb + 10.0f && ff.rmsDb > -70.0f)
                v.push_back (std::log10 (ff.hfRatio + 1.0e-6f));
        if (v.size() > 400)
        {
            std::sort (v.begin(), v.end());
            const float lo = v[v.size() / 100], hiV = v[(size_t) ((double) (v.size() - 1) * 0.997)];
            const int bins = 60;
            std::vector<float> h ((size_t) bins, 0.0f);
            if (hiV > lo + 0.2f)
            {
                for (auto x : v)
                    if (x >= lo && x <= hiV)
                        h[(size_t) std::min (bins - 1, (int) ((x - lo) / (hiV - lo) * bins))] += 1.0f;
                std::vector<float> hs ((size_t) bins, 0.0f);
                for (int i = 0; i < bins; ++i)
                {
                    float s = 0; int c = 0;
                    for (int j = std::max (0, i - 2); j <= std::min (bins - 1, i + 2); ++j) { s += h[(size_t) j]; ++c; }
                    hs[(size_t) i] = s / (float) c;
                }
                // el valle entre voz y S es ancho: el umbral va justo encima de donde termina el
                // grupo de la voz (x2.4), como hace splitS (comparado con splitS en una voz real)
                int peak = 0;
                for (int i = 0; i < bins / 2; ++i) if (hs[(size_t) i] > hs[(size_t) peak]) peak = i;
                int edge = peak;
                while (edge < bins - 1 && hs[(size_t) edge] > 0.05f * hs[(size_t) peak]) ++edge;
                const float edgeLog = lo + (hiV - lo) * ((float) edge + 0.5f) / bins;
                // tope 0.25: en tomas cortas o con poco silencio el grupo de las S se pega al de la voz,
                // el borde se corre a la derecha y el umbral subia hasta 0.6 (se perdian 5 de cada 10 S)
                f.autoBrightness = juce::jlimit (0.05f, 0.25f, 2.4f * std::pow (10.0f, edgeLog));
            }
        }
    }

    // huella del ruido: promedio espectral de los bloques mas silenciosos (sin silencio digital)
    const int profileSize = 1 << NoiseReducer::kProfileOrder;
    std::vector<size_t> quiet;
    for (size_t fr = 0; fr < numFrames; ++fr)
    {
        const auto& ff = f.frames[fr];
        if (ff.rmsDb > -120.0f && ff.rmsDb < f.noiseFloorDb + 4.0f
            && (int64_t) fr * hop + profileSize <= numSamples)
            quiet.push_back (fr);
    }

    if (! quiet.empty())
    {
        juce::dsp::FFT pfft (NoiseReducer::kProfileOrder);
        std::vector<float> mag, scratch, acc ((size_t) profileSize / 2 + 1, 0.0f);
        const size_t maxFrames = 300;
        const size_t step = std::max<size_t> (1, quiet.size() / maxFrames);
        int count = 0;
        for (size_t q = 0; q < quiet.size(); q += step)
        {
            NoiseReducer::computeProfileFrame (mono + (int64_t) quiet[q] * hop, mag, pfft, scratch);
            for (size_t k = 0; k < acc.size(); ++k) acc[k] += mag[k];
            ++count;
        }
        for (auto& v : acc) v /= (float) count;
        f.noiseProfile = std::move (acc);
    }

    return f;
}

//==============================================================================
namespace
{
    void zeroPhaseSmooth (std::vector<float>& v, float alpha)
    {
        if (v.empty() || alpha >= 1.0f) return;
        float s = v.front();
        for (auto& x : v) { s += alpha * (x - s); x = s; }
        s = v.back();
        for (auto it = v.rbegin(); it != v.rend(); ++it) { s += alpha * (*it - s); *it = s; }
    }

    std::vector<double> prefixSum (const std::vector<double>& v)
    {
        std::vector<double> p (v.size() + 1, 0.0);
        for (size_t i = 0; i < v.size(); ++i) p[i + 1] = p[i] + v[i];
        return p;
    }

    void boxSmooth (std::vector<float>& v, int width)
    {
        if (width <= 1 || v.size() < 2) return;
        std::vector<double> d (v.begin(), v.end());
        const auto p = prefixSum (d);
        const int half = width / 2;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const auto a = (size_t) std::max<long> (0, (long) i - half);
            const auto b = std::min (v.size(), i + (size_t) half + 1);
            v[i] = (float) ((p[b] - p[a]) / (double) (b - a));
        }
    }

    /** Nivel (dB) de los bloques marcados en una ventana centrada de w bloques. */
    std::vector<float> windowedLevel (const std::vector<double>& power, const std::vector<uint8_t>& mask, int w)
    {
        const size_t n = power.size();
        std::vector<double> pw (n), m (n);
        for (size_t i = 0; i < n; ++i) { pw[i] = mask[i] ? power[i] : 0.0; m[i] = mask[i] ? 1.0 : 0.0; }
        const auto pp = prefixSum (pw), pm = prefixSum (m);
        const int half = std::max (1, w / 2);
        std::vector<float> out (n, -150.0f);
        for (size_t i = 0; i < n; ++i)
        {
            const auto a = (size_t) std::max<long> (0, (long) i - half);
            const auto b = std::min (n, i + (size_t) half + 1);
            const double cnt = pm[b] - pm[a];
            if (cnt > 0.5) out[i] = powerToDb ((pp[b] - pp[a]) / cnt);
        }
        return out;
    }

    float onePoleAlpha (float hopMs, float tauMs) { return tauMs <= 0.0f ? 1.0f : 1.0f - std::exp (-hopMs / tauMs); }

    void fillShortGaps (std::vector<uint8_t>& mask, int maxGap)
    {
        const size_t n = mask.size();
        for (size_t i = 0; i < n;)
        {
            if (mask[i]) { ++i; continue; }
            size_t j = i;
            while (j < n && ! mask[j]) ++j;
            if (i > 0 && j < n && (int) (j - i) <= maxGap)
                std::fill (mask.begin() + (long) i, mask.begin() + (long) j, (uint8_t) 1);
            i = j;
        }
    }

    void removeShortRuns (std::vector<uint8_t>& mask, int minRun)
    {
        const size_t n = mask.size();
        for (size_t i = 0; i < n;)
        {
            if (! mask[i]) { ++i; continue; }
            size_t j = i;
            while (j < n && mask[j]) ++j;
            if ((int) (j - i) < minRun)
                std::fill (mask.begin() + (long) i, mask.begin() + (long) j, (uint8_t) 0);
            i = j;
        }
    }
}

static GainPlan computePlanOnce (const VocalFeatures& f, const AnalysisSettings& s)
{
    GainPlan plan;
    plan.sampleRate = f.sampleRate;
    plan.hop = f.hop;
    plan.noiseFloorDb = f.noiseFloorDb;
    plan.targetDb = s.targetDb;

    const size_t n = f.frames.size();
    if (n == 0) return plan;

    const float hopMs = (float) (1000.0 * f.hop / f.sampleRate);
    auto msToFrames = [hopMs] (float ms) { return std::max (0, (int) std::lround (ms / hopMs)); };

    // ---- 1) S estilo splitS: brillo (calibrado solo) + ruido + nivel
    const float bThr = brightnessThresholdFor (f.autoBrightness, s.brightness);
    const float fThr = flatnessThresholdFor (s.tone);
    plan.brightnessThreshold = bThr;
    std::vector<uint8_t> sib (n, 0), voice (n, 0);
    const float voiceThr = std::max (f.noiseFloorDb + 10.0f, -65.0f);
    for (size_t i = 0; i < n; ++i)
    {
        const auto& ff = f.frames[i];
        // una S muy brillante (mas de 1.6 veces el umbral) cuenta aunque sea "silbada" (poco ruidosa),
        // como en splitS; las demas tienen que ser brillantes Y ruidosas
        sib[i] = (ff.rmsDb > f.sibGateDb
                  && ff.hfRatio > bThr && (ff.flatness > fThr || ff.hfRatio > 1.6f * bThr)) ? 1 : 0;
    }
    fillShortGaps (sib, msToFrames (20.0f));
    removeShortRuns (sib, std::max (2, msToFrames (10.0f)));

    // ---- 2) voz confirmada (lo que esta por encima del ruido de la sala, o una S)
    for (size_t i = 0; i < n; ++i)
        voice[i] = (f.frames[i].rmsDb > voiceThr || sib[i]) ? 1 : 0;
    fillShortGaps (voice, msToFrames (150.0f));
    removeShortRuns (voice, msToFrames (60.0f));

    std::vector<uint8_t> tonal (n, 0);   // voz sin S: la que decide el nivel
    std::vector<double> power (n), rmsPower (n);   // power: como lo oye el oido (K); rmsPower: plano
    for (size_t i = 0; i < n; ++i)
    {
        tonal[i] = (voice[i] && ! sib[i] && f.frames[i].rmsDb > voiceThr) ? 1 : 0;
        power[i] = std::pow (10.0, f.frames[i].loudDb / 10.0);
        rmsPower[i] = std::pow (10.0, f.frames[i].rmsDb / 10.0);
    }

    // ---- 3) nivel tipico de la voz y ganancia de base
    const auto L  = windowedLevel (power, tonal, std::max (2, msToFrames (s.windowMs)));
    std::vector<float> vl;
    for (size_t i = 0; i < n; ++i) if (tonal[i] && L[i] > -149.0f) vl.push_back (L[i]);
    if (vl.empty())
    {
        plan.gain.assign (n, 1.0f);
        plan.levelDb.assign (n, 0.0f);
        plan.sibilant = std::move (sib);
        return plan;
    }
    std::nth_element (vl.begin(), vl.begin() + (long) (vl.size() / 2), vl.end());
    const float ref = vl[vl.size() / 2];
    const float staticDb = s.autoGain ? 0.0f : juce::jlimit (-40.0f, 40.0f, s.targetDb - ref);
    const float outDb = s.autoGain ? s.outputDb : 0.0f;
    plan.inputDb = plan.referenceDb = ref;
    plan.staticGainDb = staticDb;
    plan.outputDb = ref + staticDb + outDb;
    plan.referenceFound = true;

    // ---- 4) emparejado continuo. Lo que suena mas fuerte que lo tipico baja entero (con Cantidad 70 %
    //         o mas); lo que suena mas suave sube segun Cantidad.
    const float amountDown = juce::jlimit (0.0f, 1.0f, s.amount / 0.7f);
    std::vector<float> dyn (n, 0.0f);
    float hold = 0.0f;
    for (size_t i = 0; i < n; ++i)
    {
        if (tonal[i] && L[i] > -149.0f)
        {
            const float d = (L[i] > ref ? amountDown : s.amount) * (ref - L[i]);
            dyn[i] = juce::jlimit (-s.maxRangeDb, s.maxRangeDb, d);
            hold = dyn[i];
        }
        else if (voice[i])
            dyn[i] = hold;   // S y consonantes siguen a la voz que las rodea
        else
            dyn[i] = 0.0f;   // silencio: solo la ganancia de base
    }

    std::vector<float> levelDb (n);
    for (size_t i = 0; i < n; ++i) levelDb[i] = staticDb + dyn[i] + outDb;
    zeroPhaseSmooth (levelDb, onePoleAlpha (hopMs, std::max (5.0f, s.smoothingMs)));

    // ---- 4b) gain automatico por palabra: con la ganancia ya puesta, una palabra (200 ms, como la
    //          oye el oido) que queda por encima del nivel de salida se baja entera, con anticipo y sin
    //          bombeo. No toca silabas sueltas ni picos: la onda conserva su forma natural.
    //          "Picos": 50 % la deja 0.5 dB bajo el nivel de salida; 100 % 1.5 dB bajo; 0 % apagado.
    if (s.peaks > 0.0f)
    {
        const float outRef = ref + staticDb + outDb;
        const float knee = 0.5f - 2.0f * s.peaks;
        const float amountS = std::min (1.0f, s.peaks * 2.0f);
        const auto Ls = windowedLevel (power, tonal, std::max (2, msToFrames (200.0f)));
        std::vector<float> red (n, 0.0f);
        float holdR = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            if (tonal[i] && Ls[i] > -149.0f)
            {
                const float over = Ls[i] + levelDb[i] - (outRef + knee);
                holdR = red[i] = std::max (-12.0f, -amountS * std::max (0.0f, over));
            }
            else if (voice[i]) red[i] = holdR;
            else holdR = 0.0f;
        }
        std::vector<float> wide (red);
        const int r = std::max (1, msToFrames (20.0f));
        for (size_t i = 0; i < n; ++i)
            for (int k = -r; k <= r; ++k)
            {
                const long j = (long) i + k;
                if (j >= 0 && j < (long) n) wide[i] = std::min (wide[i], red[(size_t) j]);
            }
        zeroPhaseSmooth (wide, onePoleAlpha (hopMs, 22.0f));
        for (size_t i = 0; i < n; ++i) levelDb[i] += wide[i];
    }

    // ---- 5) S: Resto / S con fundidos cortos (crossfade)
    std::vector<float> sibDb (n);
    for (size_t i = 0; i < n; ++i) sibDb[i] = sib[i] ? s.sGainDb : s.restGainDb;
    boxSmooth (sibDb, std::max (1, msToFrames (s.crossfadeMs)) + 1);

    // ---- 6) techo de picos (seguridad, en dBFS): solo baja la ganancia donde el pico pasaria del techo,
    //         lento (60 ms, con anticipo) para que actue como gain y no como recorte. En las 5 voces de
    //         prueba casi nunca actua: el emparejado lo hacen las etapas 4 y 4b.
    {
        std::vector<float> red (n, 0.0f);
        for (size_t i = 0; i < n; ++i)
            red[i] = std::min (0.0f, s.peakCeilingDb - (f.frames[i].peakDb + levelDb[i] + sibDb[i]));
        std::vector<float> wide (red);
        const int r = std::max (3, msToFrames (60.0f));
        for (size_t i = 0; i < n; ++i)
            for (int k = -r; k <= r; ++k)
            {
                const long j = (long) i + k;
                if (j >= 0 && j < (long) n) wide[i] = std::min (wide[i], red[(size_t) j]);
            }
        zeroPhaseSmooth (wide, onePoleAlpha (hopMs, 30.0f));
        for (size_t i = 0; i < n; ++i) levelDb[i] += std::min (wide[i], red[i]);
    }

    // ---- 7) silencios suaves (nunca a cero salvo "Corte total"), con proteccion
    std::vector<uint8_t> protectedVoice (voice);
    const int protect = msToFrames (s.protectionMs);
    for (size_t i = 0; i < n; ++i)
        if (voice[i])
        {
            const size_t a = (size_t) std::max<long> (0, (long) i - protect);
            const size_t b = std::min (n, i + (size_t) protect + 1);
            for (size_t j = a; j < b; ++j) protectedVoice[j] = 1;
        }
    float silenceDb = s.attenuationDb;
    if (s.hardCut) silenceDb = s.keepAmbience ? -30.0f : -100.0f;
    std::vector<float> gateLin (n);
    for (size_t i = 0; i < n; ++i) gateLin[i] = protectedVoice[i] ? 1.0f : dbToGain (silenceDb);
    const int fadeFrames = std::max (1, msToFrames (s.fadeMs));
    boxSmooth (gateLin, fadeFrames);
    boxSmooth (gateLin, fadeFrames);

    plan.gain.resize (n);
    for (size_t i = 0; i < n; ++i)
        plan.gain[i] = dbToGain (levelDb[i] + sibDb[i]) * gateLin[i];

    // ---- frases (para la pantalla)
    int refIndex = -1; float bestDist = 1.0e9f;
    for (size_t i = 0; i < n;)
    {
        if (! voice[i]) { ++i; continue; }
        size_t j = i;
        while (j < n && voice[j]) ++j;
        double p = 0.0, g = 0.0; int c = 0;
        for (size_t k = i; k < j; ++k) if (tonal[k]) { p += rmsPower[k]; g += dyn[k]; ++c; }
        if (c > 0)
        {
            Phrase ph;
            ph.start = (int64_t) i * f.hop;
            ph.end = std::min<int64_t> ((int64_t) j * f.hop + f.hop, f.numSamples);
            ph.levelDb = powerToDb (p / c);
            ph.gainDb = (float) (g / c);
            const float dist = std::abs (ph.levelDb - ref);
            if ((j - i) * hopMs > 300.0f && dist < bestDist) { bestDist = dist; refIndex = (int) plan.phrases.size(); }
            plan.phrases.push_back (ph);
        }
        i = j;
    }
    if (refIndex >= 0) plan.phrases[(size_t) refIndex].isReference = true;

    // curva de nivel para dibujar: solo el emparejado (la ganancia de base se ve en el medidor)
    plan.levelDb.resize (n);
    for (size_t i = 0; i < n; ++i) plan.levelDb[i] = levelDb[i] - staticDb - outDb;

    plan.sibilant = std::move (sib);
    for (size_t i = 0; i < n; ++i)
        if (plan.sibilant[i] && (i == 0 || ! plan.sibilant[i - 1])) ++plan.numSibilants;

    return plan;
}

namespace
{
    /** Lectura tipica de bx_meter / Peace Monitor (RMS de energia, 0.45 s, sin +3) sobre la voz:
        mediana de la lectura en los bloques con voz. ganancia = nullptr mide la toma original. */
    float typicalMeterReading (const VocalFeatures& f, const std::vector<float>* gain)
    {
        const size_t n = f.frames.size();
        if (n == 0) return -150.0f;
        const double hopSec = (double) f.hop / f.sampleRate;
        const double a = 1.0 - std::exp (-hopSec / 0.45);
        const float voiceThr = std::max (f.noiseFloorDb + 10.0f, -65.0f);
        double e = -1.0;
        std::vector<float> readings;
        readings.reserve (n);
        for (size_t i = 0; i < n; ++i)
        {
            double p = std::pow (10.0, f.frames[i].rmsDb / 10.0);
            if (gain != nullptr && i < gain->size()) p *= (double) (*gain)[i] * (double) (*gain)[i];
            e = e < 0.0 ? p : e + a * (p - e);
            if (f.frames[i].rmsDb > voiceThr) readings.push_back (powerToDb (e));
        }
        if (readings.empty()) return -150.0f;
        std::nth_element (readings.begin(), readings.begin() + (long) (readings.size() / 2), readings.end());
        return readings[readings.size() / 2];
    }
}

GainPlan computePlan (const VocalFeatures& f, const AnalysisSettings& s)
{
    // 1a pasada con el objetivo tal cual; luego se corrige para que el medidor (bx_meter /
    // Peace Monitor) marque exactamente el objetivo sobre la voz procesada.
    const float inMeter = typicalMeterReading (f, nullptr);
    const float wanted = s.autoGain ? inMeter + s.outputDb : s.targetDb;
    const AnalysisSettings& s1 = s;

    auto plan = computePlanOnce (f, s1);
    if (! plan.referenceFound) return plan;

    float outMeter = typicalMeterReading (f, &plan.gain);
    float corr = 0.0f;
    for (int pass = 0; pass < 3 && std::abs (wanted - outMeter) > 0.05f; ++pass)
    {
        corr += wanted - outMeter;
        AnalysisSettings s2 = s1;
        if (s.autoGain) s2.outputDb = s.outputDb + corr;
        else            s2.targetDb = s.targetDb + corr;
        plan = computePlanOnce (f, s2);
        outMeter = typicalMeterReading (f, &plan.gain);
    }
    plan.targetDb = s.targetDb;
    plan.inputDb = inMeter;      // lo que marca el medidor en la toma original
    plan.outputDb = outMeter;    // lo que marcara despues del plugin
    return plan;
}
} // namespace uvp
