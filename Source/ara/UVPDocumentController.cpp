// Unity Vocal Pro - Peace Audio Labs
#include "UVPDocumentController.h"

#if JucePlugin_Enable_ARA

namespace uvp
{
//==============================================================================
class UVPAudioSource::AnalysisThread final : public juce::Thread
{
public:
    AnalysisThread (UVPAudioSource& ownerIn, std::unique_ptr<juce::AudioFormatReader> readerIn)
        : juce::Thread ("UVP ARA analysis"), reader (std::move (readerIn)), owner (ownerIn) {}

    std::unique_ptr<juce::AudioFormatReader> reader;

    void run() override
    {
        const auto total = (int64_t) reader->lengthInSamples;
        const int ch = juce::jmax (1, (int) reader->numChannels);
        std::vector<float> mono ((size_t) juce::jmax<int64_t> (0, total), 0.0f);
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
            }
        }

        auto f = std::make_shared<VocalFeatures> (computeFeatures (mono.data(), total, reader->sampleRate,
                                                                   [this] { return threadShouldExit(); }));
        if (! threadShouldExit() && ! f->frames.empty())
            owner.setFeatures (std::move (f));
    }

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
    {
        const juce::SpinLock::ScopedLockType sl (featuresLock);
        features = std::move (f);
    }
    ++featuresVersion;
    analysing = false;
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
    thread = std::make_unique<AnalysisThread> (*this, std::make_unique<juce::ARAAudioSourceReader> (this));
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
        state->renderer.prepare (sampleRate, maxBlock, (int) source->getChannelCount());
        sources.emplace (source, std::move (state));
    }
}

void UVPPlaybackRenderer::releaseResources()
{
    sources.clear();
}

void UVPPlaybackRenderer::setPlan (juce::ARAAudioSource* source, std::shared_ptr<const GainPlan> plan,
                                   std::shared_ptr<const VocalFeatures> features)
{
    const juce::SpinLock::ScopedLockType sl (planLock);
    plans[source] = { std::move (plan), std::move (features) };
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
                ph = (double) (timeInSamples - playbackRange.getStart() + region->getStartInAudioModificationSamples()) / sampleRate;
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

            const juce::Range<juce::int64> modRange { region->getStartInAudioModificationSamples(),
                                                      region->getEndInAudioModificationSamples() };
            const auto offset = modRange.getStart() - playbackRange.getStart();
            renderRange = renderRange.getIntersectionWith (modRange.movedToStartAt (playbackRange.getStart()));
            if (renderRange.isEmpty()) continue;

            auto* source = region->getAudioModification()->getAudioSource();
            auto it = sources.find (source);
            if (it == sources.end() || std::abs (source->getSampleRate() - sampleRate) > 0.5)
            {
                success = false;
                continue;
            }

            auto& st = *it->second;
            if (auto* b = dynamic_cast<juce::BufferingAudioReader*> (st.reader.get()))
                b->setReadTimeout (realtime == juce::AudioProcessor::Realtime::no ? 100 : 0);

            const GainPlan* plan = nullptr;
            if (planTry.isLocked())
            {
                auto p = plans.find (source);
                if (p != plans.end())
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
