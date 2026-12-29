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
        && keepAmbience == o.keepAmbience && hardCut == o.hardCut && protectTails == o.protectTails
        && same (restGainDb, o.restGainDb) && same (sGainDb, o.sGainDb) && same (brightness, o.brightness)
        && same (tone, o.tone) && same (crossfadeMs, o.crossfadeMs);
}

float brightnessThresholdFor (float autoThreshold, float brightness) noexcept
{
    return juce::jlimit (0.002f, 0.98f, autoThreshold * std::pow (10.0f, kBrightnessDecades * juce::jlimit (-1.0f, 1.0f, brightness)));
}

float flatnessThresholdFor (float tone) noexcept
{
    // planitud de TODO el espectro (como splitS). 45 -> 0.0003 (igualado con splitS en 10 pistas);
    // escala logaritmica: 0 -> 0.000012 (casi todo cuenta) .. 100 -> 0.015 (solo S muy ruidosas)
    return 0.0003f * std::pow (10.0f, 3.1f * (juce::jlimit (0.0f, 1.0f, tone) - 0.45f));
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
                               const std::function<bool()>& shouldExit, const float* channelPeak)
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

    // tono (como splitS: "presencia de tono por autocorrelacion"): ventana de ~21 ms centrada en el bloque
    int pOrder = 4;
    while ((1 << pOrder) < (int) std::lround (sampleRate * 0.0213)) ++pOrder;
    const int pN = 1 << pOrder;
    juce::dsp::FFT acfFft (pOrder + 1);
    std::vector<float> pwin ((size_t) pN), pbuf ((size_t) pN * 4);
    for (int i = 0; i < pN; ++i) pwin[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * 3.14159265f * (float) i / (float) (pN - 1));
    const int lagLo = std::max (2, (int) std::lround (sampleRate / 1000.0)), lagHi = std::min (pN - 1, (int) std::lround (sampleRate / 70.0));
    const int kFlat = std::max (1, (int) std::lround (200.0 / binHz));
    // tope de la planitud (Tone/Noise de las S): 24 kHz como maximo. A 44.1/48 kHz es su Nyquist (no cambia nada);
    // a 88.2/96/192 kHz la zona sobre 24 kHz esta casi vacia (la voz no tiene nada ahi) y hacia que ninguna S
    // pareciera ruido: a 96 kHz las S no se detectaban y se subian como palabras suaves.
    const int kFlatTop = std::min (fftN / 2, (int) std::floor (24000.0 / binHz));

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
            pk = std::max (pk, channelPeak != nullptr ? channelPeak[start + i] : std::abs (x));
            buf[(size_t) i] = x * hann[(size_t) i];
        }
        fft.performRealOnlyForwardTransform (buf.data(), true);

        double tot = 0.0, hi = 0.0, logSum = 0.0, linSum = 0.0; int nb = 0;
        double fLog = 0.0, fLin = 0.0; int fN = 0;
        for (int k = kLo; k <= fftN / 2; ++k)
        {
            const double re = buf[(size_t) (2 * k)], im = buf[(size_t) (2 * k + 1)];
            const double p = re * re + im * im + 1.0e-20;
            tot += p;
            if (k >= kHi) hi += p;
            if (k >= kHi && k <= kTop) { logSum += std::log (p); linSum += p; ++nb; }
            if (k >= kFlat && k <= kFlatTop) { fLog += std::log (p + 1.0e-14); fLin += p + 1.0e-14; ++fN; }
        }

        auto& ff = f.frames[fr];
        ff.hiPow = (float) hi; ff.totPow = (float) tot;
        ff.fullFlat = fN > 0 ? (float) (std::exp (fLog / fN) / (fLin / fN)) : 0.0f;
        {
            // autocorrelacion (sesgada, con ventana) via FFT: maximo en 1..14 ms / energia
            const int64_t c = start + hop;   // centro del bloque
            std::fill (pbuf.begin(), pbuf.end(), 0.0f);
            for (int i = 0; i < pN; ++i)
            {
                const int64_t s0 = c - pN / 2 + i;
                if (s0 >= 0 && s0 < numSamples) pbuf[(size_t) i] = mono[s0] * pwin[(size_t) i];
            }
            acfFft.performRealOnlyForwardTransform (pbuf.data(), true);
            for (int i = 0; i <= pN; ++i)
            {
                const float re = pbuf[(size_t) (2 * i)], im = pbuf[(size_t) (2 * i + 1)];
                pbuf[(size_t) (2 * i)] = re * re + im * im; pbuf[(size_t) (2 * i + 1)] = 0.0f;
            }
            acfFft.performRealOnlyInverseTransform (pbuf.data());
            const float r0 = pbuf[0];
            float best = 0.0f;
            for (int l = lagLo; l <= lagHi; ++l) best = std::max (best, pbuf[(size_t) l]);
            ff.pitch = r0 > 1.0e-12f ? best / r0 : 0.0f;
        }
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
        // Ademas, una S nunca esta a mas de ~33 dB bajo las partes fuertes de la voz (percentil 90).
        // En pistas con mucho silencio (ponches) el piso queda muy abajo y el ruido o las respiraciones
        // brillantes entre frase y frase se marcaban como S (PONCHES: 112 S falsas a -55/-70 dB).
        auto p90 = levels;
        std::nth_element (p90.begin(), p90.begin() + (long) (p90.size() * 9 / 10), p90.end());
        f.sibGateDb = std::max (f.sibGateDb, p90[p90.size() * 9 / 10] - 33.0f);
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
                // tope 0.20 (antes 0.25, en coros se perdian 3 de cada 10 S suaves): en tomas cortas o con poco silencio el grupo de las S se pega al de la voz,
                // el borde se corre a la derecha y el umbral subia hasta 0.6 (se perdian 5 de cada 10 S)
                f.autoBrightness = juce::jlimit (0.05f, 0.20f, 2.4f * std::pow (10.0f, edgeLog));
            }
        }
    }

    // el punto central de Bright/Dark es fijo, como en splitS (igualado con splitS en 10 pistas):
    // el calibrado automatico por toma daba umbrales distintos en cada pista y se alejaba de splitS
    f.autoBrightness = kSplitsBrightness;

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

    // ---- 1) S como splitS (manual de splitS: Nivel + Tono + Brillo + Ruido, todos a la vez, y una
    //         ventana minima). Umbrales igualados con splitS en 10 pistas (5 voces y 5 coros):
    //         - brillo: energia sobre 4 kHz / total, promediada en 20 ms (4 bloques)
    //         - ruido:  planitud de todo el espectro (Tone/Noise)
    //         - tono:   sin nota (autocorrelacion < 0.6, promedio de 15 ms): una S no tiene tono
    //         - nivel:  por encima de -53 dBFS (y de la compuerta relativa a la voz)
    const float bThr = brightnessThresholdFor (kSplitsBrightness, s.brightness);
    const float fThr = flatnessThresholdFor (s.tone);
    const float pThr = 0.6f;      // por encima hay nota: no es S
    const float lAbs = -52.8f;    // dBFS RMS (20 ms): mas bajo es ruido o respiracion, no S
    plan.brightnessThreshold = bThr;
    std::vector<uint8_t> sib (n, 0), voice (n, 0);
    const float voiceThr = std::max (f.noiseFloorDb + 10.0f, -65.0f);
    const float gate = std::max (f.sibGateDb, lAbs);
    for (size_t i = 0; i < n; ++i)
    {
        double hi = 0.0, tot = 0.0, e = 0.0; float pit = 0.0f; int pc = 0;
        for (long k = (long) i - 2; k <= (long) i + 1; ++k)
            if (k >= 0 && k < (long) n)
            {
                hi += f.frames[(size_t) k].hiPow; tot += f.frames[(size_t) k].totPow;
                e += std::pow (10.0, f.frames[(size_t) k].rmsDb / 10.0);
            }
        for (long k = (long) i - 1; k <= (long) i + 1; ++k)
            if (k >= 0 && k < (long) n) { pit += f.frames[(size_t) k].pitch; ++pc; }
        const float bright = tot > 0.0 ? (float) (hi / tot) : 0.0f;
        const float lvl = powerToDb (e / 4.0);
        sib[i] = (lvl > gate && bright > bThr && f.frames[i].fullFlat > fThr && pit / (float) std::max (1, pc) < pThr) ? 1 : 0;
    }
    fillShortGaps (sib, 3);     // huecos de hasta 15 ms dentro de una S
    removeShortRuns (sib, 2);   // ventana minima (como Window de splitS): una S dura al menos 10 ms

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

    // ---- 4) AUTO-VOLUMEN POR PALABRA (la onda no cambia de forma).
    //         La voz se corta en palabras/frases en sus valles naturales (donde la senal baja). Cada
    //         palabra recibe UNA sola ganancia, pareja de principio a fin: es como mover el fader entre
    //         palabras. Dentro de la palabra no hay curva, ni limitacion, ni corte de picos.
    //         - Lo que suena mas fuerte que lo tipico baja entero; lo mas suave sube segun Cantidad.
    //         - Si una palabra llegaria al techo, se baja la palabra entera (no se recortan sus picos).
    //         - El cambio de una palabra a otra ocurre solo en el valle entre ellas (rampa corta).
    //         - Una nota larga que crece sin ningun valle queda con una sola ganancia: bajar solo su
    //           parte alta cambiaria su forma (eso lo termina el compresor de la etapa siguiente).
    std::vector<float> sibDb (n);    // S: Resto / S con fundidos cortos (crossfade)
    for (size_t i = 0; i < n; ++i) sibDb[i] = sib[i] ? s.sGainDb : s.restGainDb;
    boxSmooth (sibDb, std::max (1, msToFrames (s.crossfadeMs)) + 1);

    std::vector<float> dyn (n, 0.0f), levelDb (n, staticDb + outDb);
    {
        // valles: con TODO el sonido (consonantes y S incluidas: suelen estar justo en el valle)
        const std::vector<uint8_t> allFrames (n, 1);
        const auto Lw = windowedLevel (power, allFrames, std::max (2, msToFrames (30.0f)));
        const int look = msToFrames (150.0f), loc = msToFrames (60.0f);
        auto valleyDepth = [&] (size_t i, size_t lo, size_t hi) -> float
        {
            if (Lw[i] < -149.0f) return 0.0f;
            for (int k = -loc; k <= loc; ++k)
            {
                const long j = (long) i + k;
                if (j >= (long) lo && j < (long) hi && Lw[(size_t) j] > -149.0f && Lw[(size_t) j] < Lw[i]) return 0.0f;
            }
            float mxL = -200.0f, mxR = -200.0f;
            for (int k = 1; k <= look; ++k)
            {
                if ((long) i - k >= (long) lo) mxL = std::max (mxL, Lw[i - (size_t) k]);
                if (i + (size_t) k < hi) mxR = std::max (mxR, Lw[i + (size_t) k]);
            }
            const float dMin = std::min (mxL, mxR) - Lw[i], dMax = std::max (mxL, mxR) - Lw[i];
            // valle claro a ambos lados (6 dB), o el pie de una palabra mucho mas fuerte (escalon)
            return dMax >= 8.0f ? std::max (dMin, 6.0f) : dMin;   // pie de un escalon de 8 dB o mas
        };

        std::vector<uint8_t> cut (n, 0);
        for (size_t i = 0; i < n; ++i)
            cut[i] = (! voice[i] || valleyDepth (i, 0, n) >= 6.0f) ? 1 : 0;

        // tramos (palabras / frases)
        std::vector<std::pair<size_t, size_t>> segs;
        for (size_t i = 0; i < n;)
        {
            if (cut[i]) { ++i; continue; }
            size_t j = i; while (j < n && ! cut[j]) ++j;
            segs.push_back ({ i, j });
            i = j;
        }
        // una ganancia por tramo
        const float downFactor = juce::jlimit (0.0f, 1.0f, (s.amount / 0.7f) * (0.5f + s.peaks));
        std::vector<float> segGain (n, std::nanf ("")), segLoudOf (segs.size(), std::nanf (""));
        for (size_t si = 0; si < segs.size(); ++si)
        {
            const auto [a0, b0] = segs[si];
            double p = 0.0; int c = 0; float room = 1000.0f;
            for (size_t k = a0; k < b0; ++k)
            {
                if (tonal[k]) { p += power[k]; ++c; }
                room = std::min (room, s.peakCeilingDb - (f.frames[k].peakDb + staticDb + outDb + sibDb[k]));
            }
            float d = 0.0f;
            if (c > 0)
            {
                const float segLoud = powerToDb (p / c);
                segLoudOf[si] = segLoud;
                d = (segLoud > ref ? downFactor : s.amount) * (ref - segLoud);
                d = juce::jlimit (-s.maxRangeDb, s.maxRangeDb, d);
                // NOTA SOSTENIDA: una nota larga y pareja ya se siente fuerte por lo que dura; subirla la
                // hace sonar mas alta que la original (VOX MAIN, notas extendidas). Desde 0.6 s la subida
                // se va apagando y desde 1.2 s ya no se sube (bajar si: lo que sobresale baja igual).
                if (d > 0.0f)
                {
                    // ademas, si el AUTO GAIN sube toda la toma (para que el medidor marque igual que antes),
                    // la nota larga se queda en su volumen original: nunca mas alta que la grabacion
                    const float dur = (float) (b0 - a0) * hopMs / 1000.0f;
                    const float w = juce::jlimit (0.0f, 1.0f, (1.2f - dur) / 0.6f);
                    d = w * d + (1.0f - w) * std::min (0.0f, -(staticDb + outDb));
                }
            }
            d = std::min (d, room);   // llegaria al techo: baja la palabra ENTERA
            for (size_t k = a0; k < b0; ++k) { segGain[k] = d; dyn[k] = d; }
        }

        // FINAL DE FRASE QUE CAE: cuando la frase termina bajando (la nota que cae, el ultimo pedazo que
        // se apaga, el delay que repite), esos tramos finales no se suben mas que lo que venia antes:
        // si se subieran, el final que ya venia cayendo volveria a crecer (VOX MAIN final de estrofa,
        // TEJADA final con delays). Solo los tramos pegados al final de la frase y cada vez mas bajos.
        {
            const long endGap = msToFrames (250.0f), joinGap = msToFrames (150.0f);
            for (size_t q = 0; q < segs.size(); ++q)
            {
                const bool phraseEnd = q + 1 == segs.size() || (long) segs[q + 1].first - (long) segs[q].second >= endGap;
                if (! phraseEnd) continue;
                size_t k = q;
                while (k > 0 && (long) segs[k].first - (long) segs[k - 1].second <= joinGap
                       && ! std::isnan (segLoudOf[k]) && ! std::isnan (segLoudOf[k - 1])
                       && segLoudOf[k] < segLoudOf[k - 1] - 2.0f)
                    --k;
                for (size_t r = k + 1; r <= q; ++r)
                {
                    // tope: lo mismo que recibio el tramo anterior (el final sigue la ganancia de la palabra de
                    // la que viene, asi se apaga en la misma proporcion que en la grabacion)
                    const float cap = segGain[segs[r - 1].second - 1];
                    if (segGain[segs[r].first] > cap)
                        for (size_t z = segs[r].first; z < segs[r].second; ++z) { segGain[z] = cap; dyn[z] = cap; }
                }
            }
        }

        // COLAS Y AMBIENTE: lo que esta muy por debajo de la voz tipica (colas de reverb o delay, la
        // nota que muere, respiraciones, sala) no es una palabra suave: no se sube. Antes se subia hasta
        // el rango maximo (TEJADA: colas subidas +18 dB = bombeo). Entre 12 y 20 dB bajo la voz la subida
        // se va apagando; mas abajo sigue con la ganancia de lo anterior (si viene pegado) o la base.
        // Activo SIEMPRE (con Silencios encendido o apagado): antes solo con Silencios apagado, y con
        // Silencios encendido las respiraciones y los espacios subian de golpe hasta +18 dB (Transfer en
        // Mac). Las palabras no cambian: solo actua en lo que esta 12 dB o mas por debajo de la voz tipica.
        {
            const float q0 = 12.0f, q1 = 20.0f;
            const int gapMax = msToFrames (300.0f);
            for (size_t q = 0; q < segs.size(); ++q)
            {
                const auto [a0, b0] = segs[q];
                if (std::isnan (segLoudOf[q])) continue;
                const float quiet = ref - segLoudOf[q];
                if (quiet <= q0) continue;
                const float w = juce::jlimit (0.0f, 1.0f, (q1 - quiet) / (q1 - q0));
                float hold = 0.0f;
                if (q > 0 && (long) a0 - (long) segs[q - 1].second <= gapMax) hold = segGain[segs[q - 1].second - 1];
                const float d = std::min (segGain[a0], w * segGain[a0] + (1.0f - w) * hold);
                for (size_t k = a0; k < b0; ++k) { segGain[k] = d; dyn[k] = d; }
            }
        }

        // valles y silencios: rampa corta centrada en lo mas bajo del valle (la onda ahi casi no suena)
        const int ramp = std::max (2, msToFrames (juce::jlimit (10.0f, 60.0f, s.smoothingMs * 0.5f)));
        std::vector<float> g (n, 0.0f);
        for (size_t i = 0; i < n;)
        {
            if (! std::isnan (segGain[i])) { g[i] = segGain[i]; ++i; continue; }
            size_t j = i; while (j < n && std::isnan (segGain[j])) ++j;   // hueco [i, j)
            const float gA = i > 0 ? segGain[i - 1] : (j < n ? segGain[j] : 0.0f);
            const float gB = j < n ? segGain[j] : gA;
            size_t c = i;   // centro: el punto mas bajo del hueco
            for (size_t k = i; k < j; ++k) if (f.frames[k].rmsDb < f.frames[c].rmsDb) c = k;
            // hueco largo con sonido (cola de reverb/delay que baja hasta el valle): la ganancia se
            // mantiene y cambia con una rampa corta en lo mas bajo, no repartida por toda la cola
            const long half = (! s.protectTails || (long) (j - i) <= 3 * ramp) ? std::max<long> (ramp / 2, (long) (j - i) / 2) : (long) ramp / 2;
            const long r0 = std::max<long> ((long) i - 1, (long) c - half), r1 = std::min<long> ((long) j, (long) c + half);
            const long prot = msToFrames (s.protectionMs);
            const bool silence = std::all_of (voice.begin() + (long) i, voice.begin() + (long) j, [] (uint8_t v) { return v == 0; });
            if (silence && (long) (j - i) > 2 * prot + 2 * ramp)
            {
                // silencio largo: lejos de las palabras la ganancia vuelve a la base (igual que antes)
                const long e1 = (long) i + prot, e2 = (long) j - prot;
                // la vuelta a la base es lenta (hasta 300 ms): ahi solo queda la cola de la sala o de la
                // reverb, y un cambio rapido de varios dB se oiria como un escalon en la cola
                const long rs = s.protectTails ? std::max<long> (ramp, std::min<long> (msToFrames (300.0f), (e2 - e1) / 2)) : (long) ramp;
                for (size_t k = i; k < j; ++k)
                {
                    const long kk = (long) k;
                    float v = 0.0f;
                    if (kk < e1) v = gA;
                    else if (kk < e1 + rs) v = gA * (1.0f - (float) (kk - e1) / (float) rs);
                    else if (kk >= e2) v = gB;
                    else if (kk >= e2 - ramp) v = gB * (float) (kk - (e2 - ramp)) / (float) ramp;
                    g[k] = (i == 0 && kk < e2 - ramp) ? 0.0f : (j == n && kk >= e1 + rs ? 0.0f : v);
                }
            }
            else
                for (size_t k = i; k < j; ++k)
                {
                    const float t = r1 > r0 ? juce::jlimit (0.0f, 1.0f, (float) ((long) k - r0) / (float) (r1 - r0)) : 1.0f;
                    g[k] = gA + (gB - gA) * t;
                }
            i = j;
        }
        dyn.swap (g);
        for (size_t i = 0; i < n; ++i) levelDb[i] = staticDb + outDb + dyn[i];
    }

    // ---- 6) seguridad final del techo (no deberia actuar: la etapa 4 ya baja la palabra entera).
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
