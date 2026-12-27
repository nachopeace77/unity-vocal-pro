// Unity Vocal Pro - Peace Audio Labs
// Modo Live: plugin normal en tiempo real, sin analisis previo.
//  - Perfil Mezcla:    mira 300 ms hacia adelante (el DAW compensa la latencia).
//  - Perfil Grabacion: mira 3 ms y limpieza ligera (N = 256), para monitorear al grabar.
// Misma filosofia que el modo offline: solo ganancia, sin compresion ni limitacion.
#pragma once

#include "BxRms.h"
#include "NoiseReducer.h"
#include "VocalAnalysis.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <array>

namespace uvp
{
class LiveProcessor
{
public:
    struct Settings
    {
        AnalysisSettings a;
        bool cleanOn = false;
        float cleanAmount = 0.35f;
        bool listenS = false;
    };

    static int lookaheadSamples (bool recordProfile, double fs) { return (int) std::lround (fs * (recordProfile ? 0.003 : 0.300)); }
    static int nrOrder (bool recordProfile) { return recordProfile ? 8 : 10; }
    static int latencyFor (bool recordProfile, double fs) { return lookaheadSamples (recordProfile, fs) + (1 << nrOrder (recordProfile)); }

    void prepare (double sampleRate, int /*maxBlock*/, int numChannels)
    {
        fs = sampleRate;
        channels = juce::jmax (1, numChannels);
        const int maxLook = lookaheadSamples (false, fs);
        delay.setSize (channels, maxLook + 1, false, true, false);
        for (int p = 0; p < 2; ++p)
        {
            reducers[p].clear();
            for (int c = 0; c < channels; ++c)
            {
                reducers[p].emplace_back();
                reducers[p].back().prepare (nrOrder (p == 1), fs);
                reducers[p].back().setAdaptive (true);
            }
        }
        hp.prepare (fs, std::min (4500.0, fs * 0.45));
        hop = std::max (16, (int) std::lround (fs * 0.005));
        resetState (false);
    }

    int getLatency() const noexcept { return latencyFor (recordProfile, fs); }

    /** Se llama en el hilo de audio. Si cambia el perfil se reinicia sin reservar memoria. */
    void process (juce::AudioBuffer<float>& buffer, const Settings& s, bool recordProfileIn, bool bypassed)
    {
        if (recordProfileIn != recordProfile || relearn.exchange (false)) resetState (recordProfileIn);

        const int num = buffer.getNumSamples();
        const int nCh = juce::jmin (buffer.getNumChannels(), channels);
        const int look = lookaheadSamples (recordProfile, fs);
        const int dSize = delay.getNumSamples();
        auto& nr = reducers[recordProfile ? 1 : 0];
        const float hopMs = (float) (1000.0 * hop / fs);

        const float aLevel = alphaFor (std::max (1.0f, s.a.smoothingMs));
        const float aGate  = alphaFor (std::max (1.0f, s.a.fadeMs / 3.0f));
        const float aSib   = alphaFor (4.0f);
        const float aRms   = 1.0f - std::exp (-hopMs / (1000.0f * 0.45f * (1.6f - s.a.speed)));
        const int holdFrames = (int) std::lround ((s.a.syllable ? 60.0f : 250.0f) / hopMs);
        const int protectFrames = (int) std::lround (s.a.protectionMs / hopMs);
        float silenceDb = s.a.attenuationDb;
        if (s.a.hardCut) silenceDb = s.a.keepAmbience ? -30.0f : -100.0f;
        const float hfThr  = 0.60f - 0.35f * s.a.sensitivity;
        const float zcrThr = 0.28f - 0.12f * s.a.sensitivity;
        const size_t decisionDelay = (size_t) std::max (0, (int) ((look - (int) (0.05 * fs)) / hop));

        for (auto& r : nr) r.setAmount ((s.cleanOn && ! bypassed) ? s.cleanAmount : 0.0f);

        for (int i = 0; i < num; ++i)
        {
            // ---- analisis sobre la entrada (el "futuro" respecto a la salida retrasada)
            double m = 0.0;
            for (int c = 0; c < nCh; ++c) m += buffer.getSample (c, i);
            m /= (double) nCh;
            hopE += m * m;
            const double y = hp.process (m);
            hopEh += y * y;
            hopPeak = std::max (hopPeak, (float) std::abs (m));
            if ((m >= 0.0) != (prevSample >= 0.0)) ++hopZc;
            prevSample = m;

            if (++hopPos >= hop)
                endOfHop (s, hopMs, aRms, holdFrames, protectFrames, silenceDb, hfThr, zcrThr, decisionDelay);

            // ---- salida: muestra retrasada x ganancia suavizada -> limpieza
            levelDbS += aLevel * (curLevel - levelDbS);
            gateDbS  += aGate  * (curGate  - gateDbS);
            sibDbS   += aSib   * (curSib   - sibDbS);
            float g = dbToGain (levelDbS + sibDbS + gateDbS);
            if (s.listenS) g = curIsSib ? 1.0f : 0.0f;
            if (bypassed) g = 1.0f;

            for (int c = 0; c < nCh; ++c)
            {
                auto* d = delay.getWritePointer (c);
                d[writePos] = buffer.getSample (c, i);
                const int readPos = (writePos - look + dSize) % dSize;
                const float delayed = d[readPos] * g;
                buffer.setSample (c, i, nr[(size_t) c].processSample (delayed));
            }
            writePos = (writePos + 1) % dSize;
        }
        currentGainDb.store (bypassed ? 0.0f : levelDbS + sibDbS + gateDbS);
    }

    /** Boton ANALIZAR en Live: olvida la referencia aprendida y vuelve a aprender. */
    void requestRelearn() noexcept { relearn.store (true); }
    float getCurrentGainDb() const noexcept { return currentGainDb.load(); }

    float getReferenceDb() const noexcept { return referenceDb.load(); }
    float getNoiseFloorDb() const noexcept { return noiseFloorShared.load(); }

private:
    struct Decision { float level, gate, sib; bool isSib; };

    float alphaFor (float ms) const { return 1.0f - std::exp (-1.0f / (0.001f * ms * (float) fs)); }

    void resetState (bool recordProfileIn)
    {
        recordProfile = recordProfileIn;
        delay.clear();
        for (auto& set : reducers) for (auto& r : set) r.reset();
        hp.reset();
        writePos = 0; hopPos = 0; hopE = hopEh = 0.0; hopPeak = 0.0f; hopZc = 0; prevSample = 0.0;
        floorDb = -60.0f; levelE = 0.0; levelInit = false; voiceHold = 0; protectHold = 0;
        refDb = -10.5f; desired = 0.0f;
        curLevel = curGate = curSib = 0.0f; curIsSib = false;
        levelDbS = gateDbS = sibDbS = 0.0f;
        decW = 0; decCount = 0;
    }

    void endOfHop (const Settings& s, float hopMs, float aRms, int holdFrames, int protectFrames,
                   float silenceDb, float hfThr, float zcrThr, size_t decisionDelay)
    {
        const float rmsDb = powerToDb (hopE / hop);
        const float hf = hopE > 1.0e-12 ? (float) std::min (1.0, hopEh / hopE) : 0.0f;
        const float zcr = (float) hopZc / (float) hop;
        const float peakDb = gainToDb (hopPeak);
        hopPos = 0; hopE = hopEh = 0.0; hopPeak = 0.0f; hopZc = 0;

        // piso de ruido: sigue el minimo, sube despacio (0.3 dB/s)
        if (rmsDb > -120.0f) floorDb = std::min (rmsDb, floorDb + 0.3f * hopMs / 1000.0f);
        noiseFloorShared.store (floorDb);

        const bool sib = rmsDb > floorDb + 6.0f && rmsDb > -70.0f && hf > hfThr && zcr > zcrThr;
        const bool voiceNow = (rmsDb > floorDb + 8.0f && rmsDb > -65.0f) || sib;
        if (voiceNow) voiceHold = holdFrames;
        const bool voice = voiceNow || voiceHold-- > 0;
        if (voice) protectHold = protectFrames;
        const bool open = voice || protectHold-- > 0;

        if (voiceNow && ! sib)
        {
            const double e = std::pow (10.0, rmsDb / 10.0);
            levelE = levelInit ? levelE + aRms * (e - levelE) : e;
            levelInit = true;
            const float levelDb = powerToDb (levelE);

            if (levelDb >= s.a.healthyMinDb && levelDb <= s.a.healthyMaxDb)
                refDb += 0.02f * (levelDb - refDb);   // aprende la referencia sana
            refDb = juce::jlimit (s.a.healthyMinDb, s.a.healthyMaxDb, refDb);
            referenceDb.store (refDb);

            const float target = s.a.autoTarget ? refDb : s.a.manualTargetDb;
            float g = juce::jlimit (-s.a.maxRangeDb, s.a.maxRangeDb, target - levelDb);
            if (g > 0.0f && peakDb + g > s.a.peakCeilingDb) g = std::max (0.0f, s.a.peakCeilingDb - peakDb);
            desired = g;
        }

        // cola fija (sin reservar memoria en el hilo de audio)
        decisions[decW] = { desired, open ? 0.0f : silenceDb, sib ? s.a.sGainDb : s.a.restGainDb, sib };
        decW = (decW + 1) % decisions.size();
        ++decCount;
        const size_t delayHops = std::min (decisionDelay, decisions.size() - 1);
        if (decCount > delayHops)
        {
            const auto& d = decisions[(decW + decisions.size() - 1 - delayHops) % decisions.size()];
            curLevel = d.level; curGate = d.gate; curSib = d.sib; curIsSib = d.isSib;
        }
    }

    double fs = 48000.0;
    int channels = 2, hop = 240;
    bool recordProfile = false;
    juce::AudioBuffer<float> delay;
    std::vector<NoiseReducer> reducers[2];
    HighPass hp;

    int writePos = 0, hopPos = 0, hopZc = 0, voiceHold = 0, protectHold = 0;
    double hopE = 0, hopEh = 0, prevSample = 0, levelE = 0;
    float hopPeak = 0, floorDb = -60, refDb = -10.5f, desired = 0;
    bool levelInit = false;
    float curLevel = 0, curGate = 0, curSib = 0, levelDbS = 0, gateDbS = 0, sibDbS = 0;
    bool curIsSib = false;
    std::array<Decision, 128> decisions {};
    size_t decW = 0, decCount = 0;
    std::atomic<float> referenceDb { -10.5f }, noiseFloorShared { -90.0f }, currentGainDb { 0.0f };
    std::atomic<bool> relearn { false };
};
} // namespace uvp
