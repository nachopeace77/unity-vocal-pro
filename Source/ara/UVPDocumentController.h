// Unity Vocal Pro - Peace Audio Labs
// Integracion ARA: el plugin ve la pista de voz completa, la analiza en segundo plano
// y la reproduce con la curva de ganancia aplicada (latencia cero).
#pragma once
#include "../dsp/SincResampler.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "dsp/SourceRenderer.h"
#include "dsp/VocalAnalysis.h"

#include <atomic>
#include <map>
#include <memory>

#if JucePlugin_Enable_ARA

namespace uvp
{
//==============================================================================
/** Fuente de audio ARA: cuando el DAW permite leer sus muestras, la analiza entera. */
class UVPAudioSource final : public juce::ARAAudioSource,
                             private juce::ARAAudioSource::Listener
{
public:
    UVPAudioSource (juce::ARADocument* document, ARA::ARAAudioSourceHostRef hostRef);
    ~UVPAudioSource() override;

    std::shared_ptr<const VocalFeatures> getFeatures() const;
    int getFeaturesVersion() const noexcept { return featuresVersion.load(); }
    bool isAnalysing() const noexcept { return analysing.load(); }

    /** Boton ANALIZAR PISTA: vuelve a leer y analizar la toma (hilo de mensajes). */
    void reanalyse() { if (isSampleAccessEnabled()) startAnalysis(); }

    /** Hilo de mensajes: frecuencia del proyecto. Si la toma tiene otra, se convierte UNA vez, entera, en
        segundo plano (sinc + Kaiser) y se vuelve a analizar ya convertida. */
    void setProjectRate (double rate);
    /** Toma convertida a la frecuencia del proyecto (nullptr mientras no este lista o si no hace falta). */
    std::shared_ptr<const juce::AudioBuffer<float>> getConverted (double& rate) const;
    /** 0 = no hace falta, 1 = convirtiendo, 2 = convertida. */
    int getConvertState() const noexcept { return convertState.load(); }

private:
    class AnalysisThread;

    void willEnableAudioSourceSamplesAccess (juce::ARAAudioSource*, bool enable) override;
    void didEnableAudioSourceSamplesAccess (juce::ARAAudioSource*, bool enable) override;
    void doUpdateAudioSourceContent (juce::ARAAudioSource*, juce::ARAContentUpdateScopes scopeFlags) override;

    void startAnalysis();
    void stopAnalysis();
    void setFeatures (std::shared_ptr<const VocalFeatures>);

    mutable juce::SpinLock featuresLock;
    std::shared_ptr<const VocalFeatures> features;
    std::shared_ptr<const juce::AudioBuffer<float>> converted;   // protegido por featuresLock
    double convertedRate = 0.0;                                   // protegido por featuresLock
    std::atomic<double> projectRate { 0.0 };
    std::atomic<bool> pendingConvert { false };
    std::atomic<int> convertState { 0 };
    void setResult (std::shared_ptr<const VocalFeatures>, std::shared_ptr<const juce::AudioBuffer<float>>, double rate);
    std::atomic<int> featuresVersion { 0 };
    std::atomic<bool> analysing { false };
    std::unique_ptr<AnalysisThread> thread;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UVPAudioSource)
};

//==============================================================================
/** Reproduce las regiones de la voz con nivel, silencios, limpieza y S aplicados. */
class UVPPlaybackRenderer final : public juce::ARAPlaybackRenderer
{
public:
    using juce::ARAPlaybackRenderer::ARAPlaybackRenderer;

    void prepareToPlay (double sampleRate, int maximumSamplesPerBlock, int numChannels,
                        juce::AudioProcessor::ProcessingPrecision, AlwaysNonRealtime alwaysNonRealtime) override;
    void releaseResources() override;
    bool processBlock (juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                       const juce::AudioPlayHead::PositionInfo& positionInfo) noexcept override;
    using juce::ARAPlaybackRenderer::processBlock;

    /** Hilo de mensajes: entrega un plan nuevo para una fuente. */
    void setPlan (juce::ARAAudioSource* source, std::shared_ptr<const GainPlan> plan,
                  std::shared_ptr<const VocalFeatures> features,
                  std::shared_ptr<const juce::AudioBuffer<float>> converted = nullptr, double convertedRate = 0.0);

    /** Hilo de audio: opciones de limpieza / escuchar S / bypass del procesador. */
    void setRenderOptions (const RenderOptions& o) noexcept { options = o; }

    /** Ganancia aplicada en el ultimo bloque (para el medidor GAIN). */
    float getLastGainDb() const noexcept { return lastGainDb.load(); }

    /** Cabezal: posicion dentro de la toma en segundos (-1 si el cabezal esta fuera de la region). */
    double getPlayheadSec() const noexcept { return playheadSec.load(); }
    /** Brillo de la voz que suena ahora (-1 = nada sonando) y brillo calibrado de esa toma. */
    float getNowBrightness() const noexcept { return nowBright.load(); }
    float getAutoBrightness() const noexcept { return autoBright.load(); }

private:
    struct SourceState
    {
        std::unique_ptr<juce::AudioFormatReader> reader;
        SourceRenderer renderer;

        // archivo con otra frecuencia de muestreo que la sesion (p. ej. 44.1 kHz en una sesion de 48 kHz):
        // se procesa a la frecuencia del archivo y se convierte al reproducir
        double sourceRate = 0.0;
        bool resample = false;
        SincResampler resampler;            // sinc + ventana Kaiser (calidad de conversor profesional)
        SourceRenderer hostRenderer;        // para la toma ya convertida (a la frecuencia del proyecto)
        juce::AudioBuffer<float> history;   // muestras ya procesadas, a la frecuencia del archivo
        juce::int64 historyStart = 0;
        int historyLength = 0;
    };

    struct PlanEntry
    {
        std::shared_ptr<const GainPlan> plan;
        std::shared_ptr<const VocalFeatures> features;
        std::shared_ptr<const juce::AudioBuffer<float>> converted;   // toma ya convertida (o nullptr)
        double convertedRate = 0.0;
    };

    struct ReadAheadThread : juce::TimeSliceThread { ReadAheadThread() : juce::TimeSliceThread ("UVP read-ahead") { startThread (juce::Thread::Priority::high); } };
    juce::SharedResourcePointer<ReadAheadThread> readAheadThread;
    std::map<juce::ARAAudioSource*, std::unique_ptr<SourceState>> sources;
    juce::SpinLock planLock;
    std::map<juce::ARAAudioSource*, PlanEntry> plans;
    RenderOptions options;
    std::atomic<float> lastGainDb { 0.0f };
    std::atomic<double> playheadSec { -1.0 };
    std::atomic<float> nowBright { -1.0f }, autoBright { 0.35f };
    double sampleRate = 48000.0;
    int maxBlock = 512, numChannels = 2;
    juce::AudioBuffer<float> mixBuffer;
};

//==============================================================================
class UVPDocumentController final : public juce::ARADocumentControllerSpecialisation
{
public:
    using juce::ARADocumentControllerSpecialisation::ARADocumentControllerSpecialisation;

protected:
    juce::ARAAudioSource* doCreateAudioSource (juce::ARADocument* document,
                                               ARA::ARAAudioSourceHostRef hostRef) noexcept override;
    juce::ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override;
    bool doRestoreObjectsFromStream (juce::ARAInputStream&, const juce::ARARestoreObjectsFilter*) noexcept override;
    bool doStoreObjectsToStream (juce::ARAOutputStream&, const juce::ARAStoreObjectsFilter*) noexcept override;
};
} // namespace uvp

#endif
