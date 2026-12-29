// Unity Vocal Pro - Peace Audio Labs
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Parameters.h"
#include "dsp/BxRms.h"
#include "dsp/LiveProcessor.h"
#include "dsp/SourceRenderer.h"
#include "dsp/VocalAnalysis.h"

#include <atomic>
#include <map>

class UnityVocalProAudioProcessor final : public juce::AudioProcessor,
                                         #if JucePlugin_Enable_ARA
                                          public juce::AudioProcessorARAExtension,
                                         #endif
                                          private juce::Timer
{
public:
    UnityVocalProAudioProcessor();
    ~UnityVocalProAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorValueTreeState apvts;

    /** Lo que muestra la interfaz (se escribe en el hilo de mensajes o de audio, se lee en la GUI). */
    struct Status
    {
        std::atomic<int> state { 0 };          // ver StatusState
        std::atomic<float> referenceDb { -150.0f }, targetDb { -10.5f }, noiseFloorDb { -90.0f };
        std::atomic<float> inputDb { -150.0f }, outputDb { -150.0f };   // nivel tipico que entra / que sale
        std::atomic<float> brightnessThreshold { 0.35f }, autoBrightness { 0.35f };
        std::atomic<int> phrases { 0 }, sibilants { 0 }, latencySamples { 0 };
        std::atomic<bool> referenceFound { false }, araBound { false };
        std::atomic<double> playheadSec { -1.0 };            // cabezal dentro de la toma analizada
        std::atomic<float> nowBrightness { -1.0f };           // brillo de lo que suena ahora (-1 = nada)
        std::atomic<float> liveAutoBrightness { 0.35f };      // brillo calibrado que usa la barra
        std::atomic<double> sourceRate { 0.0 };              // > 0: la toma tiene otra frecuencia que el proyecto
        std::atomic<int> convertState { 0 };                  // 0 = no hace falta, 1 = convirtiendo, 2 = convertida
    } status;

    /** Lo que dibuja el editor de onda (se arma en el hilo de mensajes). */
    struct DisplayPhrase { double startSec, endSec; float levelDb, gainDb; bool isReference; };
    struct DisplayData
    {
        double durationSec = 0.0;
        std::vector<float> peakDb;      // pico por columna
        std::vector<float> rmsDb;       // RMS por columna (altura de las barras)
        bool cleanOn = false;
        float silenceDb = -10.0f;
        std::vector<float> gainDb;      // curva de ganancia total por columna
        std::vector<uint8_t> sibilant;  // columna con S
        std::vector<uint8_t> voiced;    // columna dentro de una frase
        std::vector<DisplayPhrase> phrases;
        float targetDb = -10.5f, referenceDb = -150.0f, inputDb = -150.0f, outputDb = -150.0f;
        bool referenceFound = false;
    };
    std::shared_ptr<const DisplayData> getDisplayData() const;
    std::atomic<int> displayVersion { 0 };

    /** Medidores (dB RMS estilo bx_meter, ganancia aplicada en dB). */
    std::atomic<float> meterInDb { -150.0f }, meterOutDb { -150.0f }, meterGainDb { 0.0f };

    /** Boton ANALIZAR PISTA: ARA vuelve a analizar, Transfer escucha / analiza, Live vuelve a aprender. */
    void analyseButtonPressed();

    /** Presets de fabrica y comparacion A/B (hilo de mensajes). */
    static juce::StringArray getFactoryPresetNames();
    void loadFactoryPreset (int index);
    void switchAB();
    int getActiveAB() const noexcept { return abActive; }

    enum StatusState { stateIdle = 0, stateAnalysing, stateReady, stateCapturing, stateLive, stateAraWaiting };

private:
    void timerCallback() override;
    uvp::AnalysisSettings readSettings() const;
    uvp::RenderOptions readRenderOptions (bool bypassed) const;
    void processTransfer (juce::AudioBuffer<float>&, bool bypassed);
    void runLive (juce::AudioBuffer<float>&, bool bypassed);
    void updateAraPlans (const uvp::AnalysisSettings&);
    void updateTransfer (const uvp::AnalysisSettings&);
    void publishPlanStatus (const uvp::GainPlan&);
    void publishDisplay (const uvp::VocalFeatures&, const uvp::GainPlan&);
    void updateMeters (const juce::AudioBuffer<float>& in, const juce::AudioBuffer<float>& out, float gainDb);

    mutable juce::SpinLock displayLock;
    std::shared_ptr<const DisplayData> displayData;
    uvp::BxRms inMeter, outMeter;
    juce::AudioBuffer<float> inputCopy;
    juce::ValueTree abStates[2];
    int abActive = 0;

    // punteros rapidos a los parametros
    std::atomic<float>* pMode = nullptr; std::atomic<float>* pLatency = nullptr; std::atomic<float>* pBypass = nullptr;
    std::atomic<float>* pCapture = nullptr;
    std::atomic<float>* pAutoGain = nullptr; std::atomic<float>* pTarget = nullptr; std::atomic<float>* pOutput = nullptr; std::atomic<float>* pAmount = nullptr;
    std::atomic<float>* pPeaks = nullptr; std::atomic<float>* pSpeed = nullptr; std::atomic<float>* pSmooth = nullptr; std::atomic<float>* pRange = nullptr;
    std::atomic<float>* pBright = nullptr; std::atomic<float>* pTone = nullptr; std::atomic<float>* pCross = nullptr; std::atomic<float>* pListenRest = nullptr;
    std::atomic<float>* pCeiling = nullptr; std::atomic<float>* pAtten = nullptr; std::atomic<float>* pFade = nullptr; std::atomic<float>* pProtect = nullptr;
    std::atomic<float>* pSilenceMode = nullptr; std::atomic<float>* pCleanOn = nullptr; std::atomic<float>* pClean = nullptr;
    std::atomic<float>* pRest = nullptr; std::atomic<float>* pS = nullptr; std::atomic<float>* pListen = nullptr;
    std::atomic<float>* pGateOn = nullptr; std::atomic<float>* pSibOn = nullptr;

    double currentSampleRate = 48000.0;
    int currentBlockSize = 512;

    // ---- Live
    uvp::LiveProcessor live;

    // ---- Transfer: la toma se guarda indexada por posicion de la linea de tiempo
    static constexpr double kMaxTransferSeconds = 600.0;
    // la toma se guarda en estereo (como ARA, que lee los canales del archivo): izquierdo en 'capture'
    // y derecho en 'captureR' (solo si la pista es estereo). El analisis usa la mezcla de los dos.
    std::vector<float> capture, captureR;
    bool stereoCapture = false;
    std::atomic<bool> captureReady { false };
    std::atomic<juce::int64> capStart { -1 }, capEnd { -1 };
    bool wasCapturing = false;
    juce::ThreadPool analysisPool { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };
    std::shared_ptr<const uvp::VocalFeatures> transferFeatures, pendingFeatures;
    juce::SpinLock pendingLock;
    std::atomic<bool> transferJobRunning { false };
    std::atomic<int> transferFeaturesVersion { 0 };
    int transferPlanVersion = -1;
    uvp::AnalysisSettings transferPlanSettings;
    juce::SpinLock transferLock;
    std::shared_ptr<const uvp::GainPlan> transferPlan;
    std::shared_ptr<const uvp::VocalFeatures> transferPlanFeatures;
    uvp::SourceRenderer transferRenderer;
    bool transferRendering = false;

    // ---- ARA: ultimo plan calculado por fuente
    struct AraPlanKey { int version = -1; uvp::AnalysisSettings settings; };
    std::map<void*, AraPlanKey> araPlanKeys;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnityVocalProAudioProcessor)
};
