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
#include <vector>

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
        bool listenRest = false;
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
        pkRing.assign ((size_t) maxLook + 2, 0.0f);
        dq.assign ((size_t) maxLook + 2, 0);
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
        const float aSib   = alphaFor (std::max (1.0f, s.a.crossfadeMs));
        const float aShort = 1.0f - std::exp (-hopMs / std::max (20.0f, 0.5f * s.a.windowMs));   // ventana del emparejado
        const float aFast  = 1.0f - std::exp (-hopMs / 15.0f);                                     // golpes
        const float aRef   = 1.0f - std::exp (-hopMs / 4000.0f);                                   // nivel tipico de la voz
        const int holdFrames = (int) std::lround (150.0f / hopMs);
        const int protectFrames = (int) std::lround (s.a.protectionMs / hopMs);
        float silenceDb = s.a.attenuationDb;
        if (s.a.hardCut) silenceDb = s.a.keepAmbience ? -30.0f : -100.0f;
        const float hfThr = brightnessThresholdFor (kLiveAutoBrightness, s.a.brightness);
        const size_t decisionDelay = (size_t) std::max (0, (int) ((look - (int) (0.05 * fs)) / hop));

        for (auto& r : nr) r.setAmount ((s.cleanOn && ! bypassed) ? s.cleanAmount : 0.0f);
        // seguro del techo: mira lo que viene en el retardo (los proximos 'look' samples) y baja la
        // ganancia ANTES del pico, solo lo justo para no pasar el techo. Nunca sube nada.
        const float aCapAtk = 1.0f - std::exp (-1.0f / std::max (1.0f, (float) look / 5.0f));
        const float aCapRel = alphaFor (80.0f);
        const float ceilLin = dbToGain (s.a.peakCeilingDb - 0.2f);
        const auto ringN = (juce::int64) pkRing.size();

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
                endOfHop (s, hopMs, aShort, aFast, aRef, holdFrames, protectFrames, silenceDb, hfThr, decisionDelay);

            // ---- salida: muestra retrasada x ganancia suavizada -> limpieza
            levelDbS += aLevel * (curLevel - levelDbS);
            gateDbS  += aGate  * (curGate  - gateDbS);
            sibDbS   += aSib   * (curSib   - sibDbS);
            // ventana deslizante con el maximo de |x| entre la muestra que sale y la que entra
            {
                float a = 0.0f;
                for (int c = 0; c < nCh; ++c) a = std::max (a, std::abs (buffer.getSample (c, i)));
                const juce::int64 nNow = sampleCount++;
                pkRing[(size_t) (nNow % ringN)] = a;
                while (dqSize > 0 && pkRing[(size_t) (dq[(size_t) ((dqHead + dqSize - 1) % dq.size())] % ringN)] <= a) --dqSize;
                dq[(size_t) ((dqHead + dqSize) % dq.size())] = nNow; ++dqSize;
                while (dqSize > 0 && dq[(size_t) dqHead] < nNow - look) { dqHead = (dqHead + 1) % dq.size(); --dqSize; }
                const float pkAhead = dqSize > 0 ? pkRing[(size_t) (dq[(size_t) dqHead] % ringN)] : 0.0f;
                const float capDb = pkAhead > 1.0e-9f ? gainToDb (ceilLin / pkAhead) : 60.0f;
                capDbS += (capDb < capDbS ? aCapAtk : aCapRel) * (capDb - capDbS);
            }
            float g = dbToGain (std::min (levelDbS + sibDbS + gateDbS, std::min (capDbS, 60.0f)));
            if (s.listenS)         g = curIsSib ? 1.0f : 0.0f;
            else if (s.listenRest) g = curIsSib ? 0.0f : g;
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
    float getNowBrightness() const noexcept { return nowBright.load(); }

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
        floorDb = -60.0f; shortE = fastE = refE = 0.0; levelInit = false; voiceHold = 0; protectHold = 0;
        desired = 0.0f; staticHold = 0.0f;
        curLevel = curGate = curSib = 0.0f; curIsSib = false;
        levelDbS = gateDbS = sibDbS = 0.0f;
        decW = 0; decCount = 0;
        std::fill (pkRing.begin(), pkRing.end(), 0.0f);
        dqHead = 0; dqSize = 0; sampleCount = 0; capDbS = 60.0f;
        lastWordDyn = 0.0f; hopsSinceWord = 100000; quietHold = 0.0f; inQuiet = false; voicedSec = 0.0f;
    }

    void endOfHop (const Settings& s, float hopMs, float aShort, float aFast, float aRef, int holdFrames, int protectFrames,
                   float silenceDb, float hfThr, size_t decisionDelay)
    {
        const float rmsDb = powerToDb (hopE / hop);
        const float hf = hopE > 1.0e-12 ? (float) std::min (1.0, hopEh / hopE) : 0.0f;
        const float peakDb = gainToDb (hopPeak);
        hopPos = 0; hopE = hopEh = 0.0; hopPeak = 0.0f; hopZc = 0;
        if (hopsSinceWord < 100000) ++hopsSinceWord;

        // piso de ruido: sigue el minimo, sube despacio (0.3 dB/s)
        if (rmsDb > -120.0f) floorDb = std::min (rmsDb, floorDb + 0.3f * 0.005f);
        noiseFloorShared.store (floorDb);

        const bool sib = rmsDb > floorDb + 2.0f && rmsDb > -86.0f && hf > hfThr;
        nowBright.store (rmsDb > floorDb + 2.0f && rmsDb > -86.0f ? hf : 0.0f);
        const bool voiceNow = (rmsDb > std::max (floorDb + 10.0f, -65.0f)) || sib;
        if (voiceNow) voiceHold = holdFrames;
        const bool voice = voiceNow || voiceHold-- > 0;
        if (voice) protectHold = protectFrames;
        const bool open = voice || protectHold-- > 0;

        if (voiceNow && ! sib)
        {
            const double e = std::pow (10.0, rmsDb / 10.0);
            if (! levelInit) { shortE = fastE = refE = e; levelInit = true; }
            shortE += aShort * (e - shortE);
            fastE  += aFast  * (e - fastE);
            // ARRANQUE: la voz tipica se aprende rapido los primeros 2 s de voz (300 ms en vez de 4 s). Antes
            // arrancaba desde el primer sonido (a menudo una respiracion) y, con AUTO GAIN apagado, la ganancia
            // de base subia de golpe +20..+30 dB al empezar a sonar mientras la referencia la alcanzaba.
            const bool warmUp = voicedSec < 2.0f;
            voicedSec += hopMs / 1000.0f;
            const float aRefNow = warmUp ? 1.0f - std::exp (-hopMs / 300.0f) : aRef;
            // la referencia (voz tipica) no se deja arrastrar por colas, ecos ni respiraciones: igual que la
            // mediana de ARA/Transfer, solo la mueve lo que esta a menos de 12 dB de la voz
            if (warmUp || powerToDb (refE) - rmsDb <= 12.0f)
                refE += aRefNow * (e - refE);
            const float L = powerToDb (shortE), Lf = powerToDb (fastE), ref = powerToDb (refE);
            referenceDb.store (ref);

            // la ganancia de base entra de a poco durante el primer segundo de voz (nunca de golpe)
            const float confidence = juce::jlimit (0.0f, 1.0f, voicedSec / 1.0f);
            const float staticDb = s.a.autoGain ? 0.0f : confidence * juce::jlimit (-40.0f, 40.0f, s.a.targetDb - ref);
            float d = juce::jlimit (-s.a.maxRangeDb, s.a.maxRangeDb, s.a.amount * (ref - L));
            d -= s.a.peaks * std::max (0.0f, (Lf + d) - (ref + 4.0f));
            // COLAS Y AMBIENTE (igual que ARA/Transfer): lo que esta 12 dB o mas bajo la voz tipica
            // (colas de reverb o delay, respiraciones, espacios) no se sube como si fuera una palabra.
            // Entre 12 y 20 dB la subida se va apagando; mas abajo queda la ganancia de la palabra
            // anterior (si viene pegada, 300 ms) o la base.
            {
                // con el nivel de este instante: las medidas promediadas aun "recuerdan" la palabra anterior
                // y no ven enseguida que el eco o la respiracion es bajo
                const float quiet = ref - rmsDb;
                if (quiet > 12.0f)
                {
                    const float w = juce::jlimit (0.0f, 1.0f, (20.0f - quiet) / 8.0f);
                    // como ARA: se decide una vez por tramo bajo (si empezo pegado a la palabra, 300 ms)
                    if (! inQuiet) { quietHold = hopsSinceWord <= 60 ? lastWordDyn : 0.0f; inQuiet = true; }
                    d = std::min (d, w * d + (1.0f - w) * quietHold);
                }
                else
                {
                    // la ganancia que se mantiene es la del cuerpo de la palabra (a menos de 6 dB de la voz),
                    // no la de su final que ya se apaga (como ARA: una sola ganancia por palabra)
                    if (quiet <= 6.0f) lastWordDyn = d;
                    hopsSinceWord = 0;
                    inQuiet = false;
                }
            }
            float g = staticDb + juce::jlimit (-s.a.maxRangeDb, s.a.maxRangeDb, d) + (s.a.autoGain ? s.a.outputDb : 0.0f);
            if (peakDb + g > s.a.peakCeilingDb) g = s.a.peakCeilingDb - peakDb;   // techo: solo baja la ganancia
            desired = g;
            staticHold = staticDb + (s.a.autoGain ? s.a.outputDb : 0.0f);
        }
        else if (! voice)
        {
            desired = staticHold;   // silencio: solo la ganancia de base
            inQuiet = false;
        }

        // cola fija (sin reservar memoria en el hilo de audio)
        decisions[decW] = { desired, open ? 0.0f : silenceDb, sib ? s.a.sGainDb : s.a.restGainDb, sib };
        decW = (decW + 1) % decisions.size();
        ++decCount;
        const size_t delayHops = std::min (decisionDelay, decisions.size() - 1);
        if (decCount > delayHops)
        {
            const auto& dd = decisions[(decW + decisions.size() - 1 - delayHops) % decisions.size()];
            curLevel = dd.level; curGate = dd.gate; curSib = dd.sib; curIsSib = dd.isSib;
        }
    }

    double fs = 48000.0;
    int channels = 2, hop = 240;
    bool recordProfile = false;
    juce::AudioBuffer<float> delay;
    std::vector<NoiseReducer> reducers[2];
    HighPass hp;

    int writePos = 0, hopPos = 0, hopZc = 0, voiceHold = 0, protectHold = 0;
    double hopE = 0, hopEh = 0, prevSample = 0, shortE = 0, fastE = 0, refE = 0;
    float hopPeak = 0, floorDb = -60, desired = 0, staticHold = 0;
    bool levelInit = false;
    float curLevel = 0, curGate = 0, curSib = 0, levelDbS = 0, gateDbS = 0, sibDbS = 0;
    bool curIsSib = false;
    std::array<Decision, 128> decisions {};
    size_t decW = 0, decCount = 0;
    std::vector<float> pkRing;              // |x| de las ultimas muestras (seguro del techo)
    std::vector<juce::int64> dq;            // indices de la ventana deslizante del maximo
    size_t dqHead = 0, dqSize = 0;
    juce::int64 sampleCount = 0;
    float capDbS = 60.0f;
    float lastWordDyn = 0.0f;               // ultimo ajuste de una palabra (para las colas)
    int hopsSinceWord = 100000;
    float quietHold = 0.0f;                 // ganancia que mantiene el tramo bajo actual
    bool inQuiet = false;
    float voicedSec = 0.0f;                 // segundos de voz escuchados desde el arranque (aprendizaje)
    std::atomic<float> referenceDb { -10.5f }, noiseFloorShared { -90.0f }, currentGainDb { 0.0f }, nowBright { -1.0f };
    std::atomic<bool> relearn { false };
};
} // namespace uvp
