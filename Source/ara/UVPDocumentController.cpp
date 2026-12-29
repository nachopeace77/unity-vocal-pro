#include <cstring>
// Unity Vocal Pro - Peace Audio Labs
#include "UVPDocumentController.h"

#if JucePlugin_Enable_ARA

namespace uvp
{
// Al renderizar/exportar (no en tiempo real) se espera a que el audio de la pista este leido.
// Antes se esperaban solo 100 ms: en Mac el render iba mas rapido que la lectura por adelantado
// (bloques de 32768 muestras) y, si un bloque no llegaba a tiempo, ese pedazo salia en silencio
// (huecos de ~43 ms en el archivo exportado). Tope de seguridad para no colgar nunca el DAW.
static constexpr int kOfflineReadTimeoutMs = 5000;

//==============================================================================
class UVPAudioSource::AnalysisThread final : public juce::Thread
{
public:
    AnalysisThread (UVPAudioSource& ownerIn, std::unique_ptr<juce::AudioFormatReader> readerIn, double targetRateIn)
        : juce::Thread ("UVP ARA analysis"), reader (std::move (readerIn)), targetRate (targetRateIn), owner (ownerIn) {}

    std::unique_ptr<juce::AudioFormatReader> reader;

    void run() override
    {
        const auto total = (int64_t) reader->lengthInSamples;
        const int ch = juce::jmax (1, (int) reader->numChannels);
        const double srcRate = reader->sampleRate;
        const bool convert = targetRate > 0.0 && srcRate > 0.0 && std::abs (targetRate - srcRate) > 0.5;

        // toma completa (todos los canales solo si hay que convertir; si no, basta la mezcla mono)
        juce::AudioBuffer<float> raw (convert ? ch : 1, convert ? (int) juce::jmax<int64_t> (1, total) : 1);
        std::vector<float> mono ((size_t) juce::jmax<int64_t> (0, total), 0.0f);
        // pico del canal mas alto (para el techo: en estereo un canal puede pasar a la mezcla mono)
        std::vector<float> peak (ch > 1 && ! convert ? (size_t) juce::jmax<int64_t> (0, total) : 0, 0.0f);
        juce::AudioBuffer<float> chunk (ch, 65536);

        for (int64_t pos = 0; pos < total; pos += chunk.getNumSamples())
        {
            if (threadShouldExit()) return;
            const int num = (int) juce::jmin<int64_t> (chunk.getNumSamples(), total - pos);
            chunk.clear();
            if (! reader->read (chunk.getArrayOfWritePointers(), ch, pos, num))
                return;
            for (int c = 0; c < ch; ++c)
            {
                const auto* src = chunk.getReadPointer (c);
                for (int i = 0; i < num; ++i) mono[(size_t) (pos + i)] += src[i] / (float) ch;
                if (! peak.empty())
                    for (int i = 0; i < num; ++i) peak[(size_t) (pos + i)] = std::max (peak[(size_t) (pos + i)], std::abs (src[i]));
                if (convert) raw.copyFrom (c, (int) pos, chunk, c, 0, num);
            }
        }

        if (! convert)
        {
            auto f = std::make_shared<VocalFeatures> (computeFeatures (mono.data(), total, srcRate,
                                                                       [this] { return threadShouldExit(); },
                                                                       peak.empty() ? nullptr : peak.data()));
            if (! threadShouldExit() && ! f->frames.empty())
                owner.setResult (std::move (f), nullptr, 0.0);
            return;
        }

        // ---- conversion profesional (sinc + ventana Kaiser) de la toma entera, una sola vez
        SincResampler rs;
        rs.prepare (srcRate, targetRate);
        const int halfW = rs.getHalfWidth();
        const double step = srcRate / targetRate;
        const auto outLen = (int64_t) std::floor ((double) total / step);
        auto conv = std::make_shared<juce::AudioBuffer<float>> (ch, (int) juce::jmax<int64_t> (1, outLen));
        std::vector<float> padded ((size_t) (total + 2 * halfW + 2), 0.0f);   // con ceros a los lados
        for (int c = 0; c < ch; ++c)
        {
            std::fill (padded.begin(), padded.end(), 0.0f);
            std::copy (raw.getReadPointer (c), raw.getReadPointer (c) + total, padded.begin() + halfW);
            auto* out = conv->getWritePointer (c);
            for (int64_t k = 0; k < outLen; ++k)
            {
                if ((k & 65535) == 0 && threadShouldExit()) return;
                out[k] = rs.interpolate (padded.data(), -halfW, (double) k * step);
            }
        }
        raw.setSize (1, 1);

        std::vector<float> monoOut ((size_t) juce::jmax<int64_t> (0, outLen), 0.0f);
        std::vector<float> peakOut (ch > 1 ? (size_t) juce::jmax<int64_t> (0, outLen) : 0, 0.0f);
        for (int c = 0; c < ch; ++c)
        {
            const auto* src = conv->getReadPointer (c);
            for (int64_t i = 0; i < outLen; ++i) monoOut[(size_t) i] += src[i] / (float) ch;
            if (! peakOut.empty())
                for (int64_t i = 0; i < outLen; ++i) peakOut[(size_t) i] = std::max (peakOut[(size_t) i], std::abs (src[i]));
        }
        auto f = std::make_shared<VocalFeatures> (computeFeatures (monoOut.data(), outLen, targetRate,
                                                                   [this] { return threadShouldExit(); },
                                                                   peakOut.empty() ? nullptr : peakOut.data()));
        if (! threadShouldExit() && ! f->frames.empty())
            owner.setResult (std::move (f), std::move (conv), targetRate);
    }

    const double targetRate;

private:
    UVPAudioSource& owner;
};

//==============================================================================
UVPAudioSource::UVPAudioSource (juce::ARADocument* document, ARA::ARAAudioSourceHostRef hostRef)
    : juce::ARAAudioSource (document, hostRef)
{
    addListener (this);
}

UVPAudioSource::~UVPAudioSource()
{
    stopAnalysis();
    removeListener (this);
}

std::shared_ptr<const VocalFeatures> UVPAudioSource::getFeatures() const
{
    const juce::SpinLock::ScopedLockType sl (featuresLock);
    return features;
}

void UVPAudioSource::setFeatures (std::shared_ptr<const VocalFeatures> f)
{
    setResult (std::move (f), nullptr, 0.0);
}

void UVPAudioSource::setResult (std::shared_ptr<const VocalFeatures> f, std::shared_ptr<const juce::AudioBuffer<float>> conv, double rate)
{
    const bool isConverted = conv != nullptr;
    {
        const juce::SpinLock::ScopedLockType sl (featuresLock);
        features = std::move (f);
        converted = std::move (conv);
        convertedRate = rate;
    }
    convertState = isConverted ? 2 : 0;
    ++featuresVersion;
    analysing = false;
}

std::shared_ptr<const juce::AudioBuffer<float>> UVPAudioSource::getConverted (double& rate) const
{
    const juce::SpinLock::ScopedLockType sl (featuresLock);
    rate = convertedRate;
    return converted;
}

void UVPAudioSource::setProjectRate (double rate)
{
    if (rate <= 0.0) return;
    if (std::abs (rate - projectRate.load()) >= 0.5) { projectRate = rate; pendingConvert = true; }
    if (! pendingConvert.load()) return;
    // el lector de la toma solo se crea en el hilo de mensajes
    auto* mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || ! mm->isThisTheMessageThread()) return;
    pendingConvert = false;
    const bool needs = std::abs (getSampleRate() - rate) > 0.5;
    double have = 0.0, featuresRate = 0.0;
    {
        const juce::SpinLock::ScopedLockType sl (featuresLock);
        have = convertedRate;
        featuresRate = features != nullptr ? features->sampleRate : 0.0;
    }
    if (needs && std::abs (have - rate) > 0.5 && isSampleAccessEnabled())
        startAnalysis();   // se analiza y se convierte de nuevo a la frecuencia del proyecto
    else if (! needs && featuresRate > 0.0 && std::abs (featuresRate - getSampleRate()) > 0.5 && isSampleAccessEnabled())
        startAnalysis();   // la sesion paso a la frecuencia de la toma: el analisis estaba hecho convertido a la
                           // frecuencia anterior y sus tiempos ya no coinciden; se vuelve a analizar sin convertir
}

void UVPAudioSource::willEnableAudioSourceSamplesAccess (juce::ARAAudioSource*, bool enable)
{
    if (! enable) stopAnalysis();
}

void UVPAudioSource::didEnableAudioSourceSamplesAccess (juce::ARAAudioSource*, bool enable)
{
    if (enable) startAnalysis();
}

void UVPAudioSource::doUpdateAudioSourceContent (juce::ARAAudioSource*, juce::ARAContentUpdateScopes scopeFlags)
{
    if (scopeFlags.affectSamples() && isSampleAccessEnabled())
    {
        stopAnalysis();
        startAnalysis();
    }
}

void UVPAudioSource::startAnalysis()
{
    stopAnalysis();
    // el lector se crea y se destruye en el hilo de mensajes (registra un listener en la fuente)
    const double target = projectRate.load();
    const bool needs = target > 0.0 && std::abs (getSampleRate() - target) > 0.5;
    convertState = needs ? 1 : 0;
    thread = std::make_unique<AnalysisThread> (*this, std::make_unique<juce::ARAAudioSourceReader> (this), needs ? target : 0.0);
    analysing = true;
    thread->startThread (juce::Thread::Priority::low);
}

void UVPAudioSource::stopAnalysis()
{
    if (thread != nullptr)
    {
        thread->stopThread (10000);
        thread.reset();
    }
    analysing = false;
}

//==============================================================================
void UVPPlaybackRenderer::prepareToPlay (double sampleRateIn, int maximumSamplesPerBlock, int numChannelsIn,
                                         juce::AudioProcessor::ProcessingPrecision, AlwaysNonRealtime alwaysNonRealtime)
{
    sampleRate = sampleRateIn;
    maxBlock = maximumSamplesPerBlock;
    numChannels = numChannelsIn;
    mixBuffer.setSize (numChannels, maxBlock);
    sources.clear();

    const bool buffered = alwaysNonRealtime == AlwaysNonRealtime::no;

    for (auto* region : getPlaybackRegions())
    {
        auto* source = region->getAudioModification()->getAudioSource();
        if (sources.count (source) != 0) continue;

        auto state = std::make_unique<SourceState>();
        std::unique_ptr<juce::AudioFormatReader> reader = std::make_unique<juce::ARAAudioSourceReader> (source);
        if (buffered)
        {
            // lee por adelantado: suficiente para el bloque + la precarga de la limpieza (1024)
            const auto readAhead = juce::jmax (4 * maxBlock + 4096, juce::roundToInt (2.0 * sampleRate));
            reader = std::make_unique<juce::BufferingAudioReader> (reader.release(), *readAheadThread, readAhead);
        }
        state->reader = std::move (reader);
        state->sourceRate = source->getSampleRate();
        state->resample = state->sourceRate > 0.0 && std::abs (state->sourceRate - sampleRate) > 0.5;
        if (state->resample)
        {
            // archivo con otra frecuencia que la sesion: se procesa a su frecuencia y se convierte
            // con sinc + ventana Kaiser (calidad de conversor profesional)
            state->resampler.prepare (state->sourceRate, sampleRate);
            const int margin = 2 * state->resampler.getHalfWidth() + 4;
            const int srcBlock = (int) std::ceil (maxBlock * state->sourceRate / sampleRate) + margin;
            state->renderer.prepare (state->sourceRate, srcBlock, (int) source->getChannelCount());
            state->hostRenderer.prepare (sampleRate, maxBlock, (int) source->getChannelCount());
            state->history.setSize (juce::jmax (1, numChannels), 2 * srcBlock + margin);
            state->historyLength = 0;
        }
        else
            state->renderer.prepare (sampleRate, maxBlock, (int) source->getChannelCount());
        sources.emplace (source, std::move (state));
    }
}

void UVPPlaybackRenderer::releaseResources()
{
    sources.clear();
}

void UVPPlaybackRenderer::setPlan (juce::ARAAudioSource* source, std::shared_ptr<const GainPlan> plan,
                                   std::shared_ptr<const VocalFeatures> features,
                                   std::shared_ptr<const juce::AudioBuffer<float>> converted, double convertedRate)
{
    const juce::SpinLock::ScopedLockType sl (planLock);
    plans[source] = { std::move (plan), std::move (features), std::move (converted), convertedRate };
}

bool UVPPlaybackRenderer::processBlock (juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                                        const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept
{
    const int numSamples = buffer.getNumSamples();
    const auto timeInSamples = positionInfo.getTimeInSamples().orFallback (0);
    bool success = true, didRender = false;

    const juce::SpinLock::ScopedTryLockType planTry (planLock);

    // cabezal (tambien con el transporte detenido): donde cae dentro de la toma
    {
        double ph = -1.0;
        for (auto* region : getPlaybackRegions())
        {
            const auto playbackRange = region->getSampleRange (sampleRate, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
            if (timeInSamples >= playbackRange.getStart() && timeInSamples < playbackRange.getEnd())
            {
                ph = (double) (timeInSamples - playbackRange.getStart()) / sampleRate + region->getStartInAudioModificationTime();
                break;
            }
        }
        playheadSec.store (ph);
    }
    float bright = -1.0f;

    if (positionInfo.getIsPlaying() && numSamples <= maxBlock)
    {
        const auto blockRange = juce::Range<juce::int64>::withStartAndLength (timeInSamples, numSamples);

        for (auto* region : getPlaybackRegions())
        {
            const auto playbackRange = region->getSampleRange (sampleRate, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
            auto renderRange = blockRange.getIntersectionWith (playbackRange);
            if (renderRange.isEmpty()) continue;

            auto* source = region->getAudioModification()->getAudioSource();
            auto it = sources.find (source);
            if (it == sources.end())
            {
                success = false;
                continue;
            }

            auto& st = *it->second;
            if (st.resample)
            {
                // ---- archivo con otra frecuencia de muestreo: se procesa a su frecuencia y se convierte
                const auto blockStart = blockRange.getIntersectionWith (playbackRange);
                if (blockStart.isEmpty()) continue;
                const double step = st.sourceRate / sampleRate;
                const double pos0 = (region->getStartInAudioModificationTime()
                                     + (double) (blockStart.getStart() - playbackRange.getStart()) / sampleRate) * st.sourceRate;
                const double modEnd = region->getEndInAudioModificationTime() * st.sourceRate;
                const int numOut = (int) blockStart.getLength();
                const int halfW = st.resampler.getHalfWidth();
                const auto first = (juce::int64) std::floor (pos0) - halfW;
                const auto last  = (juce::int64) std::floor (pos0 + (numOut - 1) * step) + halfW + 1;

                // ---- toma ya convertida (una vez, en segundo plano): se reproduce directo, sin conversion en vivo
                if (planTry.isLocked())
                {
                    auto p = plans.find (source);
                    if (p != plans.end() && p->second.converted != nullptr && std::abs (p->second.convertedRate - sampleRate) < 0.5
                        && p->second.plan != nullptr && std::abs (p->second.plan->sampleRate - sampleRate) < 0.5)
                    {
                        const auto& convBuf = *p->second.converted;
                        const auto modStart = (juce::int64) std::llround (region->getStartInAudioModificationTime() * sampleRate);
                        const auto modEndH  = (juce::int64) std::llround (region->getEndInAudioModificationTime() * sampleRate);
                        const auto offsetH = modStart - playbackRange.getStart();
                        auto rr = blockStart.getIntersectionWith (juce::Range<juce::int64> (modStart, modEndH).movedToStartAt (playbackRange.getStart()));
                        if (rr.isEmpty()) continue;
                        if (p->second.features != nullptr)
                        {
                            st.hostRenderer.setNoiseProfile (&p->second.features->noiseProfile);
                            bright = std::max (bright, brightnessAt (*p->second.features, rr.getStart() + offsetH, (int) rr.getLength()));
                            autoBright.store (p->second.features->autoBrightness);
                        }
                        SourceRenderer::ReadFn readConv = [&convBuf] (juce::AudioBuffer<float>& dest, int destStart, int num, int64_t srcStart)
                        {
                            const int len = convBuf.getNumSamples(), srcCh = convBuf.getNumChannels();
                            for (int c = 0; c < dest.getNumChannels(); ++c)
                            {
                                auto* d = dest.getWritePointer (c, destStart);
                                const auto* sp = convBuf.getReadPointer (juce::jmin (c, srcCh - 1));
                                for (int i = 0; i < num; ++i)
                                {
                                    const auto j = srcStart + i;
                                    d[i] = (j >= 0 && j < len) ? sp[j] : 0.0f;
                                }
                            }
                            return true;
                        };
                        if (! didRender)
                        {
                            buffer.clear();
                            didRender = true;
                        }
                        success &= st.hostRenderer.render (readConv, rr.getStart() + offsetH, (int) rr.getLength(), buffer,
                                                           (int) (rr.getStart() - blockRange.getStart()), true, p->second.plan.get(), options);
                        lastGainDb.store (st.hostRenderer.getLastGainDb());
                        st.historyLength = 0;   // si se vuelve al modo en vivo, empieza limpio
                        continue;
                    }
                }

                if (auto* b = dynamic_cast<juce::BufferingAudioReader*> (st.reader.get()))
                    b->setReadTimeout (realtime == juce::AudioProcessor::Realtime::no ? kOfflineReadTimeoutMs : 0);

                // ---- mientras se convierte: conversion en vivo (el plan debe estar a la frecuencia del archivo)
                const GainPlan* plan = nullptr;
                if (planTry.isLocked())
                {
                    auto p = plans.find (source);
                    if (p != plans.end() && p->second.plan != nullptr && std::abs (p->second.plan->sampleRate - st.sourceRate) < 0.5)
                    {
                        plan = p->second.plan.get();
                        if (p->second.features != nullptr)
                        {
                            st.renderer.setNoiseProfile (&p->second.features->noiseProfile);
                            bright = std::max (bright, brightnessAt (*p->second.features, (juce::int64) pos0, (int) (numOut * step) + 1));
                            autoBright.store (p->second.features->autoBrightness);
                        }
                    }
                }

                auto& hist = st.history;
                const int histCh = hist.getNumChannels();
                // historial: empieza en 'first' y sigue sin huecos (si hubo un salto, se empieza de nuevo)
                if (st.historyLength == 0 || first < st.historyStart || first > st.historyStart + st.historyLength)
                {
                    st.historyStart = first;
                    st.historyLength = 0;
                }
                else if (first > st.historyStart)
                {
                    const int drop = (int) (first - st.historyStart);
                    const int keep = st.historyLength - drop;
                    for (int c = 0; c < histCh; ++c)
                    {
                        auto* d = hist.getWritePointer (c);
                        std::memmove (d, d + drop, (size_t) keep * sizeof (float));
                    }
                    st.historyStart = first;
                    st.historyLength = keep;
                }
                const auto need = (int) (last + 1 - (st.historyStart + st.historyLength));
                if (need > 0)
                {
                    if (st.historyLength + need > hist.getNumSamples())
                    {
                        success = false;
                        continue;
                    }
                    auto& rd = *st.reader;
                    SourceRenderer::ReadFn readSrc = [&rd] (juce::AudioBuffer<float>& dest, int destStart, int num, int64_t srcStart)
                    {
                        const int ch = juce::jmin (dest.getNumChannels(), (int) rd.numChannels, 8);
                        float* ptrs[8] {};
                        for (int c = 0; c < ch; ++c) ptrs[c] = dest.getWritePointer (c, destStart);
                        return rd.read (ptrs, ch, srcStart, num);
                    };
                    success &= st.renderer.render (readSrc, st.historyStart + st.historyLength, need, hist,
                                                   st.historyLength, false, plan, options);
                    st.historyLength += need;
                    lastGainDb.store (st.renderer.getLastGainDb());
                }

                if (! didRender)
                {
                    buffer.clear();
                    didRender = true;
                }
                // conversion sinc + ventana Kaiser a la frecuencia de la sesion
                const int startInBuffer = (int) (blockStart.getStart() - blockRange.getStart());
                for (int c = 0; c < buffer.getNumChannels(); ++c)
                {
                    const auto* h = hist.getReadPointer (juce::jmin (c, histCh - 1));
                    auto* out = buffer.getWritePointer (c, startInBuffer);
                    for (int k = 0; k < numOut; ++k)
                    {
                        const double pos = pos0 + k * step;
                        if (pos >= modEnd) break;
                        out[k] += st.resampler.interpolate (h, st.historyStart, pos);
                    }
                }
                continue;
            }

            // misma frecuencia: las muestras de la modificacion y las del proyecto coinciden
            // (con otra frecuencia esto NO vale: ese caso ya se resolvio arriba, por tiempo)
            const juce::Range<juce::int64> modRange { region->getStartInAudioModificationSamples(),
                                                      region->getEndInAudioModificationSamples() };
            const auto offset = modRange.getStart() - playbackRange.getStart();
            renderRange = renderRange.getIntersectionWith (modRange.movedToStartAt (playbackRange.getStart()));
            if (renderRange.isEmpty()) continue;

            if (auto* b = dynamic_cast<juce::BufferingAudioReader*> (st.reader.get()))
                b->setReadTimeout (realtime == juce::AudioProcessor::Realtime::no ? kOfflineReadTimeoutMs : 0);

            const GainPlan* plan = nullptr;
            if (planTry.isLocked())
            {
                auto p = plans.find (source);
                // la curva tiene que estar hecha a ESTA frecuencia: una curva de otra frecuencia (la sesion acaba de
                // cambiar y se esta volviendo a analizar) pondria las ganancias fuera de lugar y podria saturar
                if (p != plans.end() && p->second.plan != nullptr && std::abs (p->second.plan->sampleRate - sampleRate) < 0.5)
                {
                    plan = p->second.plan.get();
                    if (p->second.features != nullptr)
                    {
                        st.renderer.setNoiseProfile (&p->second.features->noiseProfile);
                        bright = std::max (bright, brightnessAt (*p->second.features, renderRange.getStart() + offset, (int) renderRange.getLength()));
                        autoBright.store (p->second.features->autoBrightness);
                    }
                }
            }

            auto& reader = *st.reader;
            SourceRenderer::ReadFn read = [&reader] (juce::AudioBuffer<float>& dest, int destStart, int num, int64_t srcStart)
            {
                const int ch = juce::jmin (dest.getNumChannels(), (int) reader.numChannels, 8);
                float* ptrs[8] {};
                for (int c = 0; c < ch; ++c) ptrs[c] = dest.getWritePointer (c, destStart);
                return reader.read (ptrs, ch, srcStart, num);
            };

            const int num = (int) renderRange.getLength();
            const int startInBuffer = (int) (renderRange.getStart() - blockRange.getStart());
            const auto startInSource = renderRange.getStart() + offset;

            if (! didRender)
            {
                buffer.clear();
                didRender = true;
            }
            success &= st.renderer.render (read, startInSource, num, buffer, startInBuffer, true, plan, options);
            lastGainDb.store (st.renderer.getLastGainDb());
        }
    }

    if (! didRender)
        buffer.clear();

    nowBright.store (bright);
    return success;
}

//==============================================================================
juce::ARAAudioSource* UVPDocumentController::doCreateAudioSource (juce::ARADocument* document,
                                                                  ARA::ARAAudioSourceHostRef hostRef) noexcept
{
    return new UVPAudioSource (document, hostRef);
}

juce::ARAPlaybackRenderer* UVPDocumentController::doCreatePlaybackRenderer() noexcept
{
    return new UVPPlaybackRenderer (getDocumentController());
}

bool UVPDocumentController::doRestoreObjectsFromStream (juce::ARAInputStream&, const juce::ARARestoreObjectsFilter*) noexcept
{
    return true; // los ajustes viven en los parametros del plugin; el analisis se rehace al abrir
}

bool UVPDocumentController::doStoreObjectsToStream (juce::ARAOutputStream&, const juce::ARAStoreObjectsFilter*) noexcept
{
    return true;
}
} // namespace uvp

//==============================================================================
const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    return juce::ARADocumentControllerSpecialisation::createARAFactory<uvp::UVPDocumentController>();
}

#endif
