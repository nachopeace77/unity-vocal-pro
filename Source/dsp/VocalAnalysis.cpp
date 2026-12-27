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
    return autoTarget == o.autoTarget && same (manualTargetDb, o.manualTargetDb)
        && same (healthyMinDb, o.healthyMinDb) && same (healthyMaxDb, o.healthyMaxDb)
        && syllable == o.syllable && same (speed, o.speed) && same (smoothingMs, o.smoothingMs)
        && same (maxRangeDb, o.maxRangeDb) && same (peakCeilingDb, o.peakCeilingDb)
        && same (attenuationDb, o.attenuationDb) && same (fadeMs, o.fadeMs) && same (protectionMs, o.protectionMs)
        && keepAmbience == o.keepAmbience && hardCut == o.hardCut
        && same (restGainDb, o.restGainDb) && same (sGainDb, o.sGainDb) && same (sensitivity, o.sensitivity);
}

//==============================================================================
float GainPlan::gainAt (int64_t sample) const noexcept
{
    if (gain.empty()) return 1.0f;
    // el centro del bloque i esta en i*hop + hop
    const double x = (double) (sample - hop) / (double) hop;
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
    const int hop = f.hop, win = 2 * hop;

    if (numSamples <= 0 || mono == nullptr)
        return f;

    // energia de agudos (S) con un paso alto a 4.5 kHz sobre toda la senal
    HighPass hp;
    hp.prepare (sampleRate, std::min (4500.0, sampleRate * 0.45));
    std::vector<float> hiEnergyPerHop ((size_t) (numSamples / hop + 2), 0.0f);
    for (int64_t i = 0; i < numSamples; ++i)
    {
        const double y = hp.process (mono[i]);
        hiEnergyPerHop[(size_t) (i / hop)] += (float) (y * y);
    }

    const auto numFrames = (size_t) std::max<int64_t> (1, (numSamples + hop - 1) / hop);
    f.frames.resize (numFrames);

    for (size_t fr = 0; fr < numFrames; ++fr)
    {
        if ((fr & 4095) == 0 && shouldExit && shouldExit())
            return {};

        const int64_t start = (int64_t) fr * hop;
        const int64_t end = std::min<int64_t> (start + win, numSamples);
        const int len = (int) std::max<int64_t> (1, end - start);

        double e = 0.0; float pk = 0.0f; int zc = 0;
        for (int64_t i = start; i < end; ++i)
        {
            const float x = mono[i];
            e += (double) x * x;
            pk = std::max (pk, std::abs (x));
            if (i > start && ((x >= 0.0f) != (mono[i - 1] >= 0.0f))) ++zc;
        }
        double eh = hiEnergyPerHop[fr];
        if (fr + 1 < hiEnergyPerHop.size()) eh += hiEnergyPerHop[fr + 1];

        auto& ff = f.frames[fr];
        ff.rmsDb = powerToDb (e / len);
        ff.peakDb = gainToDb (pk);
        ff.hfRatio = e > 1.0e-12 ? (float) std::min (1.0, eh / e) : 0.0f;
        ff.zcr = (float) zc / (float) len;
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
        f.noiseFloorDb = std::min (p10[p10.size() / 10], med[med.size() / 2] - 20.0f);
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
        juce::dsp::FFT fft (NoiseReducer::kProfileOrder);
        std::vector<float> mag, scratch, acc ((size_t) profileSize / 2 + 1, 0.0f);
        const size_t maxFrames = 300;
        const size_t step = std::max<size_t> (1, quiet.size() / maxFrames);
        int count = 0;
        for (size_t q = 0; q < quiet.size(); q += step)
        {
            NoiseReducer::computeProfileFrame (mono + (int64_t) quiet[q] * hop, mag, fft, scratch);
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
    // suavizado de un polo hacia adelante y hacia atras (sin desfase: los cambios
    // empiezan un poco antes de cada frase, algo que solo se puede hacer offline)
    void zeroPhaseSmooth (std::vector<float>& v, float alpha)
    {
        if (v.empty() || alpha >= 1.0f) return;
        float s = v.front();
        for (auto& x : v) { s += alpha * (x - s); x = s; }
        s = v.back();
        for (auto it = v.rbegin(); it != v.rend(); ++it) { s += alpha * (*it - s); *it = s; }
    }

    void boxSmooth (std::vector<float>& v, int width)
    {
        if (width <= 1 || v.size() < 2) return;
        std::vector<float> out (v.size());
        const int half = width / 2;
        std::vector<double> prefix (v.size() + 1, 0.0);
        for (size_t i = 0; i < v.size(); ++i) prefix[i + 1] = prefix[i] + v[i];
        for (size_t i = 0; i < v.size(); ++i)
        {
            const auto a = (size_t) std::max<long> (0, (long) i - half);
            const auto b = std::min (v.size(), i + (size_t) half + 1);
            out[i] = (float) ((prefix[b] - prefix[a]) / (double) (b - a));
        }
        v.swap (out);
    }

    float onePoleAlpha (float hopMs, float tauMs)
    {
        return tauMs <= 0.0f ? 1.0f : 1.0f - std::exp (-hopMs / tauMs);
    }

    float median (std::vector<float> v)
    {
        if (v.empty()) return -150.0f;
        std::nth_element (v.begin(), v.begin() + (long) (v.size() / 2), v.end());
        return v[v.size() / 2];
    }
}

GainPlan computePlan (const VocalFeatures& f, const AnalysisSettings& s)
{
    GainPlan plan;
    plan.sampleRate = f.sampleRate;
    plan.hop = f.hop;
    plan.noiseFloorDb = f.noiseFloorDb;

    const size_t n = f.frames.size();
    if (n == 0) return plan;

    const float hopMs = (float) (1000.0 * f.hop / f.sampleRate);
    auto msToFrames = [hopMs] (float ms) { return std::max (0, (int) std::lround (ms / hopMs)); };

    // 1) S: muchos agudos y muchos cruces por cero
    const float hfThr  = 0.60f - 0.35f * s.sensitivity;
    const float zcrThr = 0.28f - 0.12f * s.sensitivity;
    std::vector<uint8_t> sib (n, 0), voice (n, 0);
    for (size_t i = 0; i < n; ++i)
    {
        const auto& ff = f.frames[i];
        const bool audible = ff.rmsDb > f.noiseFloorDb + 6.0f && ff.rmsDb > -70.0f;
        sib[i] = (audible && ff.hfRatio > hfThr && ff.zcr > zcrThr) ? 1 : 0;
        // 2) voz: bien por encima del ruido de la sala (o una S, que tambien es voz)
        voice[i] = ((ff.rmsDb > f.noiseFloorDb + 8.0f && ff.rmsDb > -65.0f) || sib[i]) ? 1 : 0;
    }

    // une huecos cortos dentro de la voz (respiraciones cortas, consonantes)
    const int gapFill = msToFrames (s.syllable ? 60.0f : 250.0f);
    for (size_t i = 0; i < n;)
    {
        if (voice[i]) { ++i; continue; }
        size_t j = i;
        while (j < n && ! voice[j]) ++j;
        if (i > 0 && j < n && (int) (j - i) <= gapFill)
            std::fill (voice.begin() + (long) i, voice.begin() + (long) j, (uint8_t) 1);
        i = j;
    }
    // descarta "voz" demasiado corta (clics, golpes): no se sube nada que no sea voz confirmada
    const int minVoice = msToFrames (100.0f);
    for (size_t i = 0; i < n;)
    {
        if (! voice[i]) { ++i; continue; }
        size_t j = i;
        while (j < n && voice[j]) ++j;
        if ((int) (j - i) < minVoice)
            std::fill (voice.begin() + (long) i, voice.begin() + (long) j, (uint8_t) 0);
        i = j;
    }

    // 3) frases (o trozos de ~150 ms en modo Silaba)
    struct Seg { size_t a, b; float level, peak, gain; };
    std::vector<Seg> segs;
    const size_t chunk = (size_t) std::max (1, msToFrames (150.0f));
    for (size_t i = 0; i < n;)
    {
        if (! voice[i]) { ++i; continue; }
        size_t j = i;
        while (j < n && voice[j]) ++j;
        if (! s.syllable)
            segs.push_back ({ i, j, 0, 0, 0 });
        else
            for (size_t a = i; a < j; a += chunk)
            {
                size_t b = std::min (j, a + chunk);
                if (j - b < chunk / 2) b = j; // el ultimo trozo corto se une al anterior
                segs.push_back ({ a, b, 0, 0, 0 });
                if (b == j) break;
            }
        i = j;
    }

    for (auto& sg : segs)
    {
        double p = 0.0; int cnt = 0;
        std::vector<float> peaks;
        for (size_t i = sg.a; i < sg.b; ++i)
        {
            peaks.push_back (f.frames[i].peakDb);
            if (sib[i]) continue; // el nivel de la frase no lo deciden las S
            p += std::pow (10.0, f.frames[i].rmsDb / 10.0);
            ++cnt;
        }
        if (cnt == 0)
            for (size_t i = sg.a; i < sg.b; ++i) { p += std::pow (10.0, f.frames[i].rmsDb / 10.0); ++cnt; }
        sg.level = powerToDb (p / std::max (1, cnt));
        // pico "robusto" (percentil 98): un solo golpe aislado no frena la subida de toda la frase
        std::sort (peaks.begin(), peaks.end());
        sg.peak = peaks.empty() ? -150.0f : peaks[(size_t) ((peaks.size() - 1) * 0.98)];
    }

    // 4) referencia sana: las frases que ya estan entre -12 y -9 dB RMS
    std::vector<float> healthy, all;
    for (auto& sg : segs)
    {
        all.push_back (sg.level);
        if (sg.level >= s.healthyMinDb && sg.level <= s.healthyMaxDb) healthy.push_back (sg.level);
    }
    plan.referenceFound = ! healthy.empty();
    if (plan.referenceFound)            plan.referenceDb = median (healthy);
    else if (! all.empty())             plan.referenceDb = juce::jlimit (s.healthyMinDb, s.healthyMaxDb, median (all));
    else                                plan.referenceDb = 0.5f * (s.healthyMinDb + s.healthyMaxDb);

    plan.targetDb = s.autoTarget ? plan.referenceDb : s.manualTargetDb;

    // 5) ganancia por frase: baja lo alto, sube lo bajo (solo voz confirmada)
    int refIndex = -1; float bestDist = 1.0e9f;
    for (size_t k = 0; k < segs.size(); ++k)
    {
        auto& sg = segs[k];
        float g = juce::jlimit (-s.maxRangeDb, s.maxRangeDb, plan.targetDb - sg.level);
        if (g > 0.0f && sg.peak + g > s.peakCeilingDb)   // techo de picos: sube menos, no limita
            g = std::max (0.0f, s.peakCeilingDb - sg.peak);
        sg.gain = g;
        const float d = std::abs (sg.level - plan.referenceDb);
        if (plan.referenceFound && d < bestDist) { bestDist = d; refIndex = (int) k; }
    }

    for (size_t k = 0; k < segs.size(); ++k)
    {
        Phrase ph;
        ph.start = (int64_t) segs[k].a * f.hop;
        ph.end = std::min<int64_t> ((int64_t) segs[k].b * f.hop + f.hop, f.numSamples);
        ph.levelDb = segs[k].level;
        ph.gainDb = segs[k].gain;
        ph.isReference = (int) k == refIndex;
        plan.phrases.push_back (ph);
    }

    // curva de nivel: la ganancia de cada frase se mantiene entre frases (sin saltos de ambiente)
    std::vector<float> levelDb (n, 0.0f);
    {
        float hold = segs.empty() ? 0.0f : segs.front().gain;
        size_t k = 0;
        for (size_t i = 0; i < n; ++i)
        {
            while (k < segs.size() && i >= segs[k].b) { hold = segs[k].gain; ++k; }
            levelDb[i] = (k < segs.size() && i >= segs[k].a) ? segs[k].gain : hold;
        }
    }
    const float tau = s.smoothingMs * (1.6f - s.speed);
    zeroPhaseSmooth (levelDb, onePoleAlpha (hopMs, tau));

    // 6) silencios suaves: nunca a cero salvo "Corte total"; con margen de proteccion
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
    for (size_t i = 0; i < n; ++i)
        gateLin[i] = protectedVoice[i] ? 1.0f : dbToGain (silenceDb);
    const int fadeFrames = std::max (1, msToFrames (s.fadeMs));
    boxSmooth (gateLin, fadeFrames);   // dos pasadas = fundido triangular, sin cortes
    boxSmooth (gateLin, fadeFrames);

    // 7) S: solo volumen (Resto vs S), con rampas cortas
    std::vector<float> sibDb (n);
    for (size_t i = 0; i < n; ++i) sibDb[i] = sib[i] ? s.sGainDb : s.restGainDb;
    zeroPhaseSmooth (sibDb, onePoleAlpha (hopMs, 4.0f));

    // en los silencios nunca se sube el ruido: ahi solo cuenta la atenuacion
    const float gSil = dbToGain (silenceDb);
    plan.gain.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        const float open = gSil < 1.0f ? juce::jlimit (0.0f, 1.0f, (gateLin[i] - gSil) / (1.0f - gSil))
                                       : (protectedVoice[i] ? 1.0f : 0.0f);
        const float lvl = open * levelDb[i] + (1.0f - open) * std::min (levelDb[i], 0.0f);
        plan.gain[i] = dbToGain (lvl + sibDb[i]) * gateLin[i];
    }

    plan.levelDb = levelDb;
    plan.sibilant = std::move (sib);
    for (size_t i = 0; i < n; ++i)
        if (plan.sibilant[i] && (i == 0 || ! plan.sibilant[i - 1])) ++plan.numSibilants;

    return plan;
}
} // namespace uvp
