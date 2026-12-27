// Unity Vocal Pro - Peace Audio Labs
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ara/UVPDocumentController.h"

using namespace uvp;

UnityVocalProAudioProcessor::UnityVocalProAudioProcessor()
    : AudioProcessor (BusesProperties().withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "UnityVocalPro", createParameterLayout())
{
    auto p = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    pMode = p (ids::mode); pLatency = p (ids::latencyProfile); pBypass = p (ids::bypass); pCapture = p (ids::transferCapture);
    pAuto = p (ids::autoTarget); pTarget = p (ids::target); pHMin = p (ids::healthyMin); pHMax = p (ids::healthyMax);
    pRes = p (ids::resolution); pSpeed = p (ids::speed); pSmooth = p (ids::smoothing); pRange = p (ids::maxRange);
    pCeiling = p (ids::peakCeiling); pAtten = p (ids::attenuation); pFade = p (ids::fade); pProtect = p (ids::protection);
    pAmbience = p (ids::keepAmbience); pHardCut = p (ids::hardCut); pCleanOn = p (ids::cleanOn); pClean = p (ids::cleanAmount);
    pRest = p (ids::restGain); pS = p (ids::sGain); pSens = p (ids::sensitivity); pListen = p (ids::listenS);

    startTimerHz (10);
}

UnityVocalProAudioProcessor::~UnityVocalProAudioProcessor()
{
    stopTimer();
    analysisPool.removeAllJobs (true, 10000);
}

//==============================================================================
AnalysisSettings UnityVocalProAudioProcessor::readSettings() const
{
    AnalysisSettings s;
    s.autoTarget = pAuto->load() > 0.5f;
    s.manualTargetDb = pTarget->load();
    s.healthyMinDb = juce::jmin (pHMin->load(), pHMax->load());
    s.healthyMaxDb = juce::jmax (pHMin->load(), pHMax->load());
    s.syllable = pRes->load() > 0.5f;
    s.speed = pSpeed->load() / 100.0f;
    s.smoothingMs = pSmooth->load();
    s.maxRangeDb = pRange->load();
    s.peakCeilingDb = pCeiling->load();
    s.attenuationDb = pAtten->load();
    s.fadeMs = pFade->load();
    s.protectionMs = pProtect->load();
    s.keepAmbience = pAmbience->load() > 0.5f;
    s.hardCut = pHardCut->load() > 0.5f;
    s.restGainDb = pRest->load();
    s.sGainDb = pS->load();
    s.sensitivity = pSens->load() / 100.0f;
    return s;
}

RenderOptions UnityVocalProAudioProcessor::readRenderOptions (bool bypassed) const
{
    RenderOptions o;
    o.cleanOn = pCleanOn->load() > 0.5f;
    o.cleanAmount = pClean->load() / 100.0f;
    o.listenS = pListen->load() > 0.5f;
    o.bypass = bypassed;
    return o;
}

//==============================================================================
void UnityVocalProAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    currentBlockSize = samplesPerBlock;
    const int ch = getTotalNumOutputChannels();

    live.prepare (sampleRate, samplesPerBlock, ch);
    transferRenderer.prepare (sampleRate, samplesPerBlock, 1);

   #if JucePlugin_Enable_ARA
    prepareToPlayForARA (sampleRate, samplesPerBlock, ch, getProcessingPrecision());
   #endif

    timerCallback(); // fija la latencia correcta antes de empezar
}

void UnityVocalProAudioProcessor::releaseResources()
{
   #if JucePlugin_Enable_ARA
    releaseResourcesForARA();
   #endif
}

bool UnityVocalProAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

double UnityVocalProAudioProcessor::getTailLengthSeconds() const
{
   #if JucePlugin_Enable_ARA
    double tail = 0.0;
    if (getTailLengthSecondsForARA (tail)) return tail;
   #endif
    return 0.0;
}

juce::AudioProcessorParameter* UnityVocalProAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter (ids::bypass);
}

//==============================================================================
void UnityVocalProAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const bool bypassed = pBypass->load() > 0.5f;

    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

   #if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        if (auto* renderer = getPlaybackRenderer<UVPPlaybackRenderer>())
            renderer->setRenderOptions (readRenderOptions (bypassed));
        processBlockForARA (buffer, isRealtime(), getPlayHead());
        return;
    }
   #endif

    const auto mode = (Mode) juce::roundToInt (pMode->load());
    if (mode == Mode::transfer) processTransfer (buffer, bypassed);
    else                        runLive (buffer, bypassed);   // Live, o ARA en un DAW sin ARA
}

void UnityVocalProAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // en Live el audio sigue pasando por el retardo para que no se descuadre con el resto
    const auto mode = (Mode) juce::roundToInt (pMode->load());
   #if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        if (auto* renderer = getPlaybackRenderer<UVPPlaybackRenderer>())
            renderer->setRenderOptions (readRenderOptions (true));
        processBlockForARA (buffer, isRealtime(), getPlayHead());
        return;
    }
   #endif
    if (mode != Mode::transfer) runLive (buffer, true);
}

void UnityVocalProAudioProcessor::runLive (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    LiveProcessor::Settings ls;
    ls.a = readSettings();
    const auto ro = readRenderOptions (bypassed);
    ls.cleanOn = ro.cleanOn; ls.cleanAmount = ro.cleanAmount; ls.listenS = ro.listenS;
    live.process (buffer, ls, juce::roundToInt (pLatency->load()) == (int) LatencyProfile::record, bypassed);
}

void UnityVocalProAudioProcessor::processTransfer (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    const int num = buffer.getNumSamples();
    auto pos = juce::AudioPlayHead::PositionInfo{};
    if (auto* ph = getPlayHead()) pos = ph->getPosition().orFallback (juce::AudioPlayHead::PositionInfo{});
    const bool playing = pos.getIsPlaying();
    const auto t = pos.getTimeInSamples().orFallback (0);
    const bool isCapturing = pCapture->load() > 0.5f;

    if (isCapturing)
    {
        // escucha la pista: guarda la toma en mono (la salida es la entrada sin tocar)
        if (playing && captureReady.load() && t >= 0)
        {
            const int nCh = juce::jmax (1, getTotalNumInputChannels());
            const auto size = (juce::int64) capture.size();
            for (int i = 0; i < num; ++i)
            {
                const auto idx = t + i;
                if (idx >= size) break;
                float m = 0.0f;
                for (int c = 0; c < nCh; ++c) m += buffer.getSample (c, i);
                capture[(size_t) idx] = m / (float) nCh;
            }
            const auto end = std::min<juce::int64> (size, (juce::int64) t + num);
            if (capStart.load() < 0 || t < capStart.load()) capStart = t;
            if (end > capEnd.load()) capEnd = end;
        }
        return;
    }

    const juce::SpinLock::ScopedTryLockType tl (transferLock);
    if (! tl.isLocked() || transferPlan == nullptr || ! playing)
        return; // sin plan: pasa la entrada tal cual

    const auto a = std::max<juce::int64> ((juce::int64) t, capStart.load());
    const auto b = std::min<juce::int64> ((juce::int64) t + num, capEnd.load());
    if (b <= a) return;

    if (transferPlanFeatures != nullptr)
        transferRenderer.setNoiseProfile (&transferPlanFeatures->noiseProfile);

    const auto* cap = capture.data();
    const auto capSize = (juce::int64) capture.size();
    SourceRenderer::ReadFn read = [cap, capSize] (juce::AudioBuffer<float>& dest, int destStart, int n, int64_t srcStart)
    {
        auto* d = dest.getWritePointer (0, destStart);
        for (int i = 0; i < n; ++i)
        {
            const auto idx = srcStart + i;
            d[i] = (idx >= 0 && idx < capSize) ? cap[idx] : 0.0f;
        }
        return true;
    };

    // la parte capturada se reproduce desde la toma (latencia cero); el resto pasa sin tocar
    transferRenderer.render (read, a, (int) (b - a), buffer, (int) (a - t), false,
                             transferPlan.get(), readRenderOptions (bypassed));
}

//==============================================================================
void UnityVocalProAudioProcessor::timerCallback()
{
    const auto s = readSettings();
    const auto mode = (Mode) juce::roundToInt (pMode->load());
    const bool record = juce::roundToInt (pLatency->load()) == (int) LatencyProfile::record;

    bool bound = false;
   #if JucePlugin_Enable_ARA
    bound = isBoundToARA();
   #endif
    status.araBound = bound;

    const int wantedLatency = (! bound && mode != Mode::transfer) ? LiveProcessor::latencyFor (record, currentSampleRate) : 0;
    if (wantedLatency != getLatencySamples())
        setLatencySamples (wantedLatency);
    status.latencySamples = wantedLatency;

    if (bound)
    {
        updateAraPlans (s);
        return;
    }

    if (mode == Mode::transfer)
    {
        updateTransfer (s);
        return;
    }

    status.state = stateLive;
    status.referenceDb = live.getReferenceDb();
    status.targetDb = s.autoTarget ? live.getReferenceDb() : s.manualTargetDb;
    status.noiseFloorDb = live.getNoiseFloorDb();
    status.referenceFound = true;
}

void UnityVocalProAudioProcessor::publishPlanStatus (const GainPlan& plan)
{
    status.referenceDb = plan.referenceDb;
    status.targetDb = plan.targetDb;
    status.noiseFloorDb = plan.noiseFloorDb;
    status.phrases = (int) plan.phrases.size();
    status.sibilants = plan.numSibilants;
    status.referenceFound = plan.referenceFound;
}

void UnityVocalProAudioProcessor::updateAraPlans (const AnalysisSettings& s)
{
   #if JucePlugin_Enable_ARA
    auto* renderer = getPlaybackRenderer<UVPPlaybackRenderer>();
    if (renderer == nullptr) { status.state = stateAraWaiting; return; }

    bool anyAnalysing = false, anyReady = false;
    for (auto* region : renderer->getPlaybackRegions())
    {
        auto* source = dynamic_cast<UVPAudioSource*> (region->getAudioModification()->getAudioSource());
        if (source == nullptr) continue;
        anyAnalysing |= source->isAnalysing();

        auto features = source->getFeatures();
        if (features == nullptr) continue;
        anyReady = true;

        auto& key = araPlanKeys[source];
        if (key.version == source->getFeaturesVersion() && key.settings == s) continue;

        auto plan = std::make_shared<GainPlan> (computePlan (*features, s));
        publishPlanStatus (*plan);
        renderer->setPlan (source, std::move (plan), features);
        key.version = source->getFeaturesVersion();
        key.settings = s;
    }
    status.state = anyAnalysing ? stateAnalysing : (anyReady ? stateReady : stateAraWaiting);
   #else
    juce::ignoreUnused (s);
   #endif
}

void UnityVocalProAudioProcessor::updateTransfer (const AnalysisSettings& s)
{
    // reserva la memoria de la toma solo cuando se usa Transfer
    if (! captureReady.load())
    {
        capture.assign ((size_t) (kMaxTransferSeconds * currentSampleRate), 0.0f);
        captureReady = true;
    }

    const bool isCapturing = pCapture->load() > 0.5f;
    if (isCapturing)
    {
        if (! wasCapturing)
        {
            // nueva toma: se borra la anterior y se suelta el plan
            const juce::SpinLock::ScopedLockType sl (transferLock);
            transferPlan.reset();
            std::fill (capture.begin(), capture.end(), 0.0f);
            capStart = -1; capEnd = -1;
        }
        wasCapturing = true;
        status.state = stateCapturing;
        return;
    }

    if (wasCapturing)
    {
        wasCapturing = false;
        const auto end = capEnd.load();
        if (end > 0)
        {
            transferJobRunning = true;
            const double fs = currentSampleRate;
            const float* data = capture.data();
            analysisPool.addJob ([this, data, end, fs]
            {
                auto f = std::make_shared<VocalFeatures> (computeFeatures (data, end, fs));
                {
                    const juce::SpinLock::ScopedLockType sl (pendingLock);
                    pendingFeatures = std::move (f);
                }
                transferJobRunning = false;
            });
        }
    }

    {
        const juce::SpinLock::ScopedLockType sl (pendingLock);
        if (pendingFeatures != nullptr)
        {
            transferFeatures = std::move (pendingFeatures);
            ++transferFeaturesVersion;
        }
    }

    if (transferFeatures != nullptr
        && (transferPlanVersion != transferFeaturesVersion.load() || transferPlanSettings != s))
    {
        auto plan = std::make_shared<GainPlan> (computePlan (*transferFeatures, s));
        publishPlanStatus (*plan);
        {
            const juce::SpinLock::ScopedLockType sl (transferLock);
            transferPlan = std::move (plan);
            transferPlanFeatures = transferFeatures;
        }
        transferPlanVersion = transferFeaturesVersion.load();
        transferPlanSettings = s;
    }

    status.state = transferJobRunning.load() ? stateAnalysing : (transferPlan != nullptr ? stateReady : stateIdle);
}

//==============================================================================
juce::AudioProcessorEditor* UnityVocalProAudioProcessor::createEditor()
{
    return new UnityVocalProAudioProcessorEditor (*this);
}

void UnityVocalProAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void UnityVocalProAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new UnityVocalProAudioProcessor();
}
