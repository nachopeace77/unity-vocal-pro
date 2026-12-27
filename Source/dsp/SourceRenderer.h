// Unity Vocal Pro - Peace Audio Labs
// Reproduce una fuente de audio con acceso libre (ARA o la toma capturada en Transfer)
// aplicando la curva de ganancia y la limpieza de sala con LATENCIA CERO:
// como podemos leer el futuro de la fuente, el reductor de ruido se "adelanta" N muestras.
#pragma once

#include "NoiseReducer.h"
#include "VocalAnalysis.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>

namespace uvp
{
struct RenderOptions
{
    bool cleanOn = false;
    float cleanAmount = 0.35f;  // 0..1
    bool listenS = false;
    bool listenRest = false;
    bool bypass = false;
};

class SourceRenderer
{
public:
    /** Lee numSamples de la fuente desde sourceStart en dest (canales 0..numChannels-1).
        Fuera de la fuente debe escribir ceros. Devuelve false si la lectura fallo. */
    using ReadFn = std::function<bool (juce::AudioBuffer<float>& dest, int destStart, int numSamples, int64_t sourceStart)>;

    void prepare (double sampleRate, int maxBlock, int numChannels)
    {
        channels = juce::jmax (1, numChannels);
        reducers.clear();
        for (int c = 0; c < channels; ++c)
        {
            reducers.emplace_back();
            reducers.back().prepare (NoiseReducer::kProfileOrder, sampleRate);
        }
        latency = reducers.front().getLatency();
        scratch.setSize (channels, juce::jmax (maxBlock, latency), false, true, false);
        nextPos = -1;
        profileSet = nullptr;
    }

    void setNoiseProfile (const std::vector<float>* profile)
    {
        if (profile == profileSet || profile == nullptr || profile->empty()) return;
        for (auto& r : reducers) r.setProfile (*profile);
        profileSet = profile;
    }

    /** Escribe en out[startInOut, startInOut+num) la fuente procesada desde sourceStart. */
    bool render (const ReadFn& read, int64_t sourceStart, int num,
                 juce::AudioBuffer<float>& out, int startInOut, bool addToOutput,
                 const GainPlan* plan, const RenderOptions& opt)
    {
        if (num <= 0) return true;
        bool ok = true;
        const int outCh = out.getNumChannels();

        if (opt.cleanOn && ! opt.bypass && profileSet != nullptr)
        {
            for (auto& r : reducers) r.setAmount (opt.cleanAmount);

            if (nextPos != sourceStart)
            {
                // salto en la linea de tiempo: se reinicia y se "precarga" con N muestras
                for (auto& r : reducers) r.reset();
                ok &= read (scratch, 0, latency, sourceStart);
                for (int c = 0; c < channels; ++c)
                    for (int i = 0; i < latency; ++i)
                        reducers[(size_t) c].processSample (scratch.getSample (c, i));
            }

            ok &= read (scratch, 0, num, sourceStart + latency);
            for (int c = 0; c < channels; ++c)
            {
                auto* d = scratch.getWritePointer (c);
                for (int i = 0; i < num; ++i) d[i] = reducers[(size_t) c].processSample (d[i]);
            }
            nextPos = sourceStart + num;
        }
        else
        {
            ok &= read (scratch, 0, num, sourceStart);
            nextPos = -1;
        }

        for (int c = 0; c < outCh; ++c)
        {
            const auto* src = scratch.getReadPointer (juce::jmin (c, channels - 1));
            auto* dst = out.getWritePointer (c, startInOut);
            for (int i = 0; i < num; ++i)
            {
                float g = 1.0f;
                if (plan != nullptr && ! opt.bypass)
                {
                    const auto pos = sourceStart + i;
                    g = plan->gainAt (pos);
                    if (opt.listenS)         g = plan->isSibilantAt (pos) ? 1.0f : 0.0f;   // lo que se esta quitando
                    else if (opt.listenRest) g = plan->isSibilantAt (pos) ? 0.0f : g;
                }
                const float y = src[i] * g;
                dst[i] = addToOutput ? dst[i] + y : y;
            }
        }
        lastGainDb = (plan != nullptr && ! opt.bypass) ? 20.0f * std::log10 (std::max (1.0e-6f, plan->gainAt (sourceStart + num - 1))) : 0.0f;
        return ok;
    }

    float getLastGainDb() const noexcept { return lastGainDb; }

private:
    float lastGainDb = 0.0f;
    int channels = 2, latency = 1024;
    std::vector<NoiseReducer> reducers;
    juce::AudioBuffer<float> scratch;
    int64_t nextPos = -1;
    const std::vector<float>* profileSet = nullptr;
};
} // namespace uvp
