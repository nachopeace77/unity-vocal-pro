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
    pAutoGain = p (ids::autoGain); pTarget = p (ids::target); pOutput = p (ids::output); pAmount = p (ids::amount);
    pPeaks = p (ids::peaks); pSpeed = p (ids::speed); pSmooth = p (ids::smoothing); pRange = p (ids::maxRange);
    pBright = p (ids::brightness); pTone = p (ids::tone); pCross = p (ids::crossfade); pListenRest = p (ids::listenRest);
    pCeiling = p (ids::peakCeiling); pAtten = p (ids::attenuation); pFade = p (ids::fade); pProtect = p (ids::protection);
    pSilenceMode = p (ids::silenceMode); pCleanOn = p (ids::cleanOn); pClean = p (ids::cleanAmount);
    pRest = p (ids::restGain); pS = p (ids::sGain); pListen = p (ids::listenS);
    pGateOn = p (ids::gateOn); pSibOn = p (ids::sibOn);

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
    s.autoGain = pAutoGain->load() > 0.5f;
    s.targetDb = pTarget->load() - uvp::kAesRmsOffsetDb;   // la perilla esta en la escala de bx_meter / Peace Monitor
    s.outputDb = pOutput->load();
    s.amount = pAmount->load() / 100.0f;
    s.windowMs = speedToWindowMs (pSpeed->load());
    s.peaks = pPeaks->load() / 100.0f;
    s.smoothingMs = pSmooth->load();
    s.maxRangeDb = pRange->load();
    s.peakCeilingDb = pCeiling->load();
    s.attenuationDb = pAtten->load();
    s.fadeMs = pFade->load();
    s.protectionMs = pProtect->load();
    {
        const int sm = juce::roundToInt (pSilenceMode->load());
        s.hardCut = sm >= 1;
        s.keepAmbience = sm == 1;
    }
    s.restGainDb = pRest->load();
    s.sGainDb = pS->load();
    s.brightness = pBright->load() / 100.0f;
    s.tone = pTone->load() / 100.0f;
    s.crossfadeMs = pCross->load();

    // LED de cada modulo: apagado = el modulo no toca el audio (la deteccion sigue para el nivel)
    if (pGateOn->load() < 0.5f) { s.attenuationDb = 0.0f; s.hardCut = false; s.keepAmbience = false; s.protectTails = true; }
    if (pSibOn->load() < 0.5f)  { s.sGainDb = 0.0f; s.restGainDb = 0.0f; }
    return s;
}

RenderOptions UnityVocalProAudioProcessor::readRenderOptions (bool bypassed) const
{
    RenderOptions o;
    o.cleanOn = pCleanOn->load() > 0.5f;   // limpieza de sala: LED propio, independiente de Silencios
    o.cleanAmount = pClean->load() / 100.0f;
    const bool sibOn = pSibOn->load() > 0.5f;
    o.listenS = sibOn && pListen->load() > 0.5f;
    o.listenRest = sibOn && ! o.listenS && pListenRest->load() > 0.5f;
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
    inMeter.prepare (sampleRate);
    outMeter.prepare (sampleRate);
    inputCopy.setSize (juce::jmax (1, ch), samplesPerBlock);
    transferRenderer.prepare (sampleRate, samplesPerBlock, juce::jlimit (1, 2, ch));   // estereo, como ARA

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

    const int n = juce::jmin (buffer.getNumSamples(), inputCopy.getNumSamples());
    for (int c = 0; c < juce::jmin (buffer.getNumChannels(), inputCopy.getNumChannels()); ++c)
        inputCopy.copyFrom (c, 0, buffer, c, 0, n);

   #if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        float g = 0.0f;
        if (auto* renderer = getPlaybackRenderer<UVPPlaybackRenderer>())
        {
            renderer->setRenderOptions (readRenderOptions (bypassed));
            processBlockForARA (buffer, isRealtime(), getPlayHead());
            g = renderer->getLastGainDb();
            status.playheadSec = renderer->getPlayheadSec();
            status.nowBrightness = renderer->getNowBrightness();
            status.liveAutoBrightness = renderer->getAutoBrightness();
        }
        updateMeters (buffer, buffer, g);   // en ARA la entrada real es la toma: IN = OUT - GAIN
        return;
    }
   #endif

    const auto mode = (Mode) juce::roundToInt (pMode->load());
    float g = 0.0f;
    if (mode == Mode::transfer) { processTransfer (buffer, bypassed); g = transferRendering ? transferRenderer.getLastGainDb() : 0.0f; }
    else
    {
        runLive (buffer, bypassed); g = live.getCurrentGainDb();
        status.nowBrightness = live.getNowBrightness();
        status.liveAutoBrightness = uvp::kLiveAutoBrightness;
        status.playheadSec = -1.0;
    }
    updateMeters (inputCopy, buffer, g);
}

void UnityVocalProAudioProcessor::updateMeters (const juce::AudioBuffer<float>& in, const juce::AudioBuffer<float>& out, float gainDb)
{
    const int n = juce::jmin (in.getNumSamples(), out.getNumSamples());
    const int ci = juce::jmax (1, in.getNumChannels()), co = juce::jmax (1, out.getNumChannels());
    const bool sameBuffer = &in == &out;
    for (int i = 0; i < n; ++i)
    {
        double a = 0.0, b = 0.0;
        for (int c = 0; c < co; ++c) b += out.getSample (c, i);
        outMeter.push (b / co);
        if (! sameBuffer)
        {
            for (int c = 0; c < ci; ++c) a += in.getSample (c, i);
            inMeter.push (a / ci);
        }
    }
    // medidores en la escala de bx_meter (Standard) y Peace Monitor: RMS + 3.01 dB
    meterOutDb = outMeter.getDb() + uvp::kAesRmsOffsetDb;
    meterInDb = (sameBuffer ? outMeter.getDb() - gainDb : inMeter.getDb()) + uvp::kAesRmsOffsetDb;
    meterGainDb = gainDb;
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
    ls.cleanOn = ro.cleanOn; ls.cleanAmount = ro.cleanAmount; ls.listenS = ro.listenS; ls.listenRest = ro.listenRest;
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
    transferRendering = false;
    // la toma de Transfer empieza en el segundo 0 de la cancion
    status.playheadSec = (! isCapturing && capEnd.load() > 0 && t >= 0 && t < capEnd.load()) ? (double) t / getSampleRate() : -1.0;
    status.nowBrightness = -1.0f;

    if (isCapturing)
    {
        // escucha la pista: guarda la toma en mono (la salida es la entrada sin tocar)
        if (playing && captureReady.load() && t >= 0)
        {
            const auto size = (juce::int64) capture.size();
            const bool st = stereoCapture && buffer.getNumChannels() > 1 && (juce::int64) captureR.size() == size;
            const auto* inL = buffer.getReadPointer (0);
            const auto* inR = st ? buffer.getReadPointer (1) : nullptr;
            for (int i = 0; i < num; ++i)
            {
                const auto idx = t + i;
                if (idx >= size) break;
                capture[(size_t) idx] = inL[i];
                if (st) captureR[(size_t) idx] = inR[i];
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
    // la toma se capturo a otra frecuencia (se cambio la frecuencia de la sesion): sus tiempos ya no coinciden;
    // no se aplica (pasa la entrada tal cual) hasta volver a pulsar ANALIZAR PISTA
    if (std::abs (transferPlan->sampleRate - getSampleRate()) > 0.5)
        return;

    const auto a = std::max<juce::int64> ((juce::int64) t, capStart.load());
    const auto b = std::min<juce::int64> ((juce::int64) t + num, capEnd.load());
    if (b <= a) return;

    if (transferPlanFeatures != nullptr)
    {
        transferRenderer.setNoiseProfile (&transferPlanFeatures->noiseProfile);
        status.nowBrightness = uvp::brightnessAt (*transferPlanFeatures, a, (int) (b - a));
        status.liveAutoBrightness = transferPlanFeatures->autoBrightness;
    }

    const auto capSize = (juce::int64) capture.size();
    const float* caps[2] = { capture.data(), (stereoCapture && (juce::int64) captureR.size() == capSize) ? captureR.data() : capture.data() };
    SourceRenderer::ReadFn read = [caps, capSize] (juce::AudioBuffer<float>& dest, int destStart, int n, int64_t srcStart)
    {
        for (int c = 0; c < dest.getNumChannels(); ++c)
        {
            const float* cap = caps[juce::jmin (c, 1)];
            auto* d = dest.getWritePointer (c, destStart);
            for (int i = 0; i < n; ++i)
            {
                const auto idx = srcStart + i;
                d[i] = (idx >= 0 && idx < capSize) ? cap[idx] : 0.0f;
            }
        }
        return true;
    };

    // la parte capturada se reproduce desde la toma (latencia cero); el resto pasa sin tocar
    transferRenderer.render (read, a, (int) (b - a), buffer, (int) (a - t), false,
                             transferPlan.get(), readRenderOptions (bypassed));
    transferRendering = true;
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
    status.referenceDb = live.getReferenceDb() + uvp::kAesRmsOffsetDb;
    status.inputDb = live.getReferenceDb() + uvp::kAesRmsOffsetDb;
    status.outputDb = (s.autoGain ? live.getReferenceDb() + s.outputDb : s.targetDb) + uvp::kAesRmsOffsetDb;
    status.targetDb = s.targetDb + uvp::kAesRmsOffsetDb;
    status.brightnessThreshold = uvp::brightnessThresholdFor (uvp::kLiveAutoBrightness, s.brightness);
    status.noiseFloorDb = live.getNoiseFloorDb();
    status.referenceFound = true;
}

void UnityVocalProAudioProcessor::publishPlanStatus (const GainPlan& plan)
{
    status.referenceDb = plan.referenceDb + uvp::kAesRmsOffsetDb;
    status.targetDb = plan.targetDb + uvp::kAesRmsOffsetDb;
    status.noiseFloorDb = plan.noiseFloorDb;
    status.phrases = (int) plan.phrases.size();
    status.sibilants = plan.numSibilants;
    status.referenceFound = plan.referenceFound;
    status.inputDb = plan.inputDb + uvp::kAesRmsOffsetDb;
    status.outputDb = plan.outputDb + uvp::kAesRmsOffsetDb;
    status.brightnessThreshold = plan.brightnessThreshold;
}

void UnityVocalProAudioProcessor::updateAraPlans (const AnalysisSettings& s)
{
   #if JucePlugin_Enable_ARA
    auto* renderer = getPlaybackRenderer<UVPPlaybackRenderer>();
    if (renderer == nullptr) { status.state = stateAraWaiting; return; }

    bool anyAnalysing = false, anyReady = false;
    double otherRate = 0.0;
    bool allConverted = true;
    for (auto* region : renderer->getPlaybackRegions())
    {
        auto* source = dynamic_cast<UVPAudioSource*> (region->getAudioModification()->getAudioSource());
        if (source == nullptr) continue;
        if (getSampleRate() > 0.0)
            source->setProjectRate (getSampleRate());   // siempre: tambien cuando la sesion pasa a la frecuencia de la toma
        if (getSampleRate() > 0.0 && std::abs (source->getSampleRate() - getSampleRate()) > 0.5)
        {
            otherRate = source->getSampleRate();   // se convierte con sinc + Kaiser (una vez, en segundo plano)
            allConverted &= source->getConvertState() == 2;
        }
        anyAnalysing |= source->isAnalysing();

        auto features = source->getFeatures();
        if (features == nullptr) continue;
        anyReady = true;

        auto& key = araPlanKeys[source];
        if (key.version == source->getFeaturesVersion() && key.settings == s) continue;

        auto plan = std::make_shared<GainPlan> (computePlan (*features, s));
        publishPlanStatus (*plan);
        publishDisplay (*features, *plan);
        status.autoBrightness = features->autoBrightness;
        double convRate = 0.0;
        auto conv = source->getConverted (convRate);
        renderer->setPlan (source, std::move (plan), features, std::move (conv), convRate);
        key.version = source->getFeaturesVersion();
        key.settings = s;
    }
    status.sourceRate = otherRate;
    status.convertState = otherRate > 0.0 ? (allConverted ? 2 : 1) : 0;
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
        const auto len = (size_t) (kMaxTransferSeconds * currentSampleRate);
        capture.assign (len, 0.0f);
        stereoCapture = getTotalNumInputChannels() > 1;
        if (stereoCapture) captureR.assign (len, 0.0f); else captureR.clear();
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
            std::fill (captureR.begin(), captureR.end(), 0.0f);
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
            const float* dataL = capture.data();
            const float* dataR = (stereoCapture && captureR.size() == capture.size()) ? captureR.data() : nullptr;
            analysisPool.addJob ([this, dataL, dataR, end, fs]
            {
                // mezcla mono de los canales, igual que el analisis de ARA
                std::vector<float> mono, peak;
                const float* data = dataL;
                if (dataR != nullptr)
                {
                    mono.resize ((size_t) end);
                    peak.resize ((size_t) end);   // canal mas alto, para el techo de picos (igual que ARA)
                    for (juce::int64 i = 0; i < end; ++i)
                    {
                        mono[(size_t) i] = 0.5f * (dataL[i] + dataR[i]);
                        peak[(size_t) i] = std::max (std::abs (dataL[i]), std::abs (dataR[i]));
                    }
                    data = mono.data();
                }
                auto f = std::make_shared<VocalFeatures> (computeFeatures (data, end, fs, {}, peak.empty() ? nullptr : peak.data()));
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
        publishDisplay (*transferFeatures, *plan);
        status.autoBrightness = transferFeatures->autoBrightness;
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
std::shared_ptr<const UnityVocalProAudioProcessor::DisplayData> UnityVocalProAudioProcessor::getDisplayData() const
{
    const juce::SpinLock::ScopedLockType sl (displayLock);
    return displayData;
}

void UnityVocalProAudioProcessor::publishDisplay (const VocalFeatures& f, const GainPlan& plan)
{
    auto d = std::make_shared<DisplayData>();
    const size_t frames = f.frames.size();
    if (frames == 0) return;
    const size_t cols = std::min<size_t> (frames, 2400);
    d->durationSec = (double) f.numSamples / f.sampleRate;
    d->peakDb.assign (cols, -150.0f); d->rmsDb.assign (cols, -150.0f); d->gainDb.assign (cols, 0.0f);
    d->cleanOn = pCleanOn->load() > 0.5f;
    d->silenceDb = pAtten->load();
    d->sibilant.assign (cols, 0); d->voiced.assign (cols, 0);

    for (size_t c = 0; c < cols; ++c)
    {
        const size_t a = c * frames / cols, b = std::max (a + 1, (c + 1) * frames / cols);
        float pk = -150.0f; double g = 0.0, pw = 0.0; uint8_t sb = 0;
        for (size_t i = a; i < b && i < frames; ++i)
        {
            pk = std::max (pk, f.frames[i].peakDb);
            pw += std::pow (10.0, f.frames[i].rmsDb / 10.0);
            g += i < plan.levelDb.size() ? plan.levelDb[i] : 0.0f;
            if (i < plan.sibilant.size() && plan.sibilant[i]) sb = 1;
        }
        d->peakDb[c] = pk;
        d->rmsDb[c] = uvp::powerToDb (pw / (double) (b - a));
        d->gainDb[c] = (float) (g / (double) (b - a));
        d->sibilant[c] = sb;
    }

    for (auto& ph : plan.phrases)
    {
        d->phrases.push_back ({ ph.start / f.sampleRate, ph.end / f.sampleRate, ph.levelDb, ph.gainDb, ph.isReference });
        const auto c0 = (size_t) (ph.start / f.sampleRate / d->durationSec * (double) cols);
        const auto c1 = (size_t) (ph.end / f.sampleRate / d->durationSec * (double) cols);
        for (size_t c = c0; c < std::min (cols, c1 + 1); ++c) d->voiced[c] = 1;
    }
    d->targetDb = plan.targetDb + uvp::kAesRmsOffsetDb;
    d->inputDb = plan.inputDb + uvp::kAesRmsOffsetDb;
    d->outputDb = plan.outputDb + uvp::kAesRmsOffsetDb;
    d->referenceDb = plan.referenceDb + uvp::kAesRmsOffsetDb;
    d->referenceFound = plan.referenceFound;

    {
        const juce::SpinLock::ScopedLockType sl (displayLock);
        displayData = std::move (d);
    }
    ++displayVersion;
}

void UnityVocalProAudioProcessor::analyseButtonPressed()
{
   #if JucePlugin_Enable_ARA
    if (isBoundToARA())
    {
        if (auto* renderer = getPlaybackRenderer<UVPPlaybackRenderer>())
            for (auto* region : renderer->getPlaybackRegions())
                if (auto* src = dynamic_cast<UVPAudioSource*> (region->getAudioModification()->getAudioSource()))
                    src->reanalyse();
        araPlanKeys.clear();
        return;
    }
   #endif

    const auto mode = (Mode) juce::roundToInt (pMode->load());
    if (mode == Mode::transfer)
    {
        auto* p = apvts.getParameter (ids::transferCapture);
        p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f); // escuchar <-> analizar
    }
    else
    {
        live.requestRelearn();
    }
}

juce::StringArray UnityVocalProAudioProcessor::getFactoryPresetNames()
{
    return { "Rap / Hip hop", juce::String::fromUTF8 ("Mel\xc3\xb3" "dica con gritos"), "Balada - Intimo", "Coros y dobles", "Podcast" };
}

void UnityVocalProAudioProcessor::loadFactoryPreset (int index)
{
    struct V { const char* id; float value; };
    static const std::vector<std::vector<V>> presets {
        // Rap / hip hop: emparejado fuerte y rapido, golpes frenados
        { { ids::amount, 80 }, { ids::speed, 75 }, { ids::peaks, 65 }, { ids::smoothing, 30 },
          { ids::attenuation, -12 }, { ids::fade, 50 }, { ids::protection, 70 }, { ids::sGain, -6 }, { ids::restGain, 0 }, { ids::brightness, 0 }, { ids::tone, 45 } },
        // Melodica con gritos: emparejado medio, natural, mucho freno de golpes
        { { ids::amount, 70 }, { ids::speed, 55 }, { ids::peaks, 75 }, { ids::smoothing, 45 },
          { ids::attenuation, -8 }, { ids::fade, 90 }, { ids::protection, 100 }, { ids::sGain, -5 }, { ids::restGain, 0 }, { ids::brightness, 0 }, { ids::tone, 45 } },
        // Balada intima: suave, respira
        { { ids::amount, 55 }, { ids::speed, 40 }, { ids::peaks, 40 }, { ids::smoothing, 70 },
          { ids::attenuation, -6 }, { ids::fade, 110 }, { ids::protection, 120 }, { ids::sGain, -4 }, { ids::restGain, 0 }, { ids::brightness, 0 }, { ids::tone, 45 } },
        // Coros y dobles: muy parejos
        { { ids::amount, 85 }, { ids::speed, 60 }, { ids::peaks, 60 }, { ids::smoothing, 40 },
          { ids::attenuation, -14 }, { ids::fade, 70 }, { ids::protection, 80 }, { ids::sGain, -8 }, { ids::restGain, 0 }, { ids::brightness, 0 }, { ids::tone, 45 } },
        // Podcast / dialogo
        { { ids::amount, 75 }, { ids::speed, 60 }, { ids::peaks, 50 }, { ids::smoothing, 45 },
          { ids::attenuation, -15 }, { ids::fade, 60 }, { ids::protection, 90 }, { ids::sGain, -5 }, { ids::restGain, 0 }, { ids::brightness, 0 }, { ids::tone, 45 },
          { ids::cleanOn, 1 }, { ids::cleanAmount, 40 } },
    };
    if (index < 0 || index >= (int) presets.size()) return;
    for (auto& v : presets[(size_t) index])
        if (auto* p = apvts.getParameter (v.id))
            p->setValueNotifyingHost (p->convertTo0to1 (v.value));
}

void UnityVocalProAudioProcessor::switchAB()
{
    abStates[abActive] = apvts.copyState();
    abActive = 1 - abActive;
    if (abStates[abActive].isValid())
        apvts.replaceState (abStates[abActive].createCopy());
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
