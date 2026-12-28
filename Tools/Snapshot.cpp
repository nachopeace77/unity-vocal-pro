// Herramienta de desarrollo: genera una captura de la interfaz con una voz de prueba analizada.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <random>

struct FakePlayHead : juce::AudioPlayHead
{
    juce::int64 pos = 0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setTimeInSamples (pos); p.setIsPlaying (playing); return p;
    }
};

static std::unique_ptr<juce::AudioProcessor> gBase;
static std::unique_ptr<juce::AudioProcessorEditor> gEd;
static FakePlayHead gPh;
static std::vector<float> gX;
static juce::String gOut;
static float gScale = 1.0f;

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    gOut = argc > 1 ? argv[1] : "snapshot.png";
    if (argc > 2) gScale = (float) juce::String (argv[2]).getDoubleValue();
    const double fs = 48000.0; const int block = 512;
    gBase.reset (createPluginFilter());
    auto* proc = dynamic_cast<UnityVocalProAudioProcessor*> (gBase.get());
    proc->setPlayHead (&gPh);
    proc->setPlayConfigDetails (1, 1, fs, block);
    proc->prepareToPlay (fs, block);
    auto set = [proc] (const char* id, float v) { auto* p = proc->apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };

    std::mt19937 rng (3); std::normal_distribution<float> gs (0, 1);
    auto& x = gX;
    auto noise = [&] (double s) { for (int i = 0; i < (int) (s * fs); ++i) x.push_back (0.002f * gs (rng)); };
    auto phrase = [&] (double s, float db)
    {
        const float a = std::pow (10.0f, db / 20.0f) * 1.2f; size_t st = x.size();
        for (int i = 0; i < (int) (s * fs); ++i) { double t = i / fs, v = 0; double env = 0.55 + 0.45 * std::abs (std::sin (3.14159 * 2.2 * t)); for (int h = 1; h <= 6; ++h) v += std::sin (2 * 3.14159 * 190 * h * t) / h; x.push_back ((float) (a * env * v * 0.75) + 0.002f * gs (rng)); }
        juce::dsp::IIR::Filter<float> hp; hp.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass (fs, 5500.0);
        for (double fr : { 0.3, 0.7 }) { size_t s0 = st + (size_t) (s * fs * fr); for (size_t i = s0; i < s0 + (size_t) (0.08 * fs) && i < x.size(); ++i) x[i] = hp.processSample (gs (rng) * a); }
    };
    if (argc > 3)
    {
        // voz real: archivo de muestras float mono a 48 kHz
        juce::MemoryBlock mb; juce::File (argv[3]).loadFileAsData (mb);
        const float* src = (const float*) mb.getData();
        x.assign (src, src + mb.getSize() / sizeof (float));
    }
    else
    {
        noise (1.5);
        const float lv[] = { -16, -10.5f, -21, -6.5f, -13, -18, -10, -8 };
        for (float l : lv) { phrase (2.2 + 0.6 * (l > -12), l); noise (0.9); }
    }

    set (uvp::ids::mode, 1);
    set (uvp::ids::transferCapture, 1);

    juce::MessageManager::callAsync ([=]
    {
        juce::Timer::callAfterDelay (400, [=]
        {
            juce::AudioBuffer<float> buf (1, block); juce::MidiBuffer midi;
            for (size_t p = 0; p + block <= gX.size(); p += block)
            {
                for (int i = 0; i < block; ++i) buf.setSample (0, i, gX[p + (size_t) i]);
                gPh.pos = (juce::int64) p; proc->processBlock (buf, midi);
            }
            set (uvp::ids::transferCapture, 0);
            juce::Timer::callAfterDelay (gX.size() > (size_t) (100 * fs) ? 6000 : 3000, [=]
            {
                juce::AudioBuffer<float> b2 (1, block); juce::MidiBuffer m2;
                const size_t from = gX.size() > (size_t) (100 * fs) ? (size_t) (95.0 * fs) : (size_t) (9.0 * fs);
                for (size_t p = from; p < from + (size_t) (2.5 * fs) && p + block <= gX.size(); p += block)
                {
                    for (int i = 0; i < block; ++i) b2.setSample (0, i, gX[p + (size_t) i]);
                    gPh.pos = (juce::int64) p; proc->processBlock (b2, m2);
                }
                if (auto sr = juce::SystemStats::getEnvironmentVariable ("UVP_SNAP_SR", ""); sr.isNotEmpty()) proc->status.sourceRate = sr.getDoubleValue();
                if (auto cv = juce::SystemStats::getEnvironmentVariable ("UVP_SNAP_CONV", ""); cv.isNotEmpty()) proc->status.convertState = cv.getIntValue();
                if (juce::SystemStats::getEnvironmentVariable ("UVP_SNAP_SROK", "0") == "1") proc->apvts.state.setProperty ("rateNoticeOk", proc->status.sourceRate.load(), nullptr);
                if (juce::SystemStats::getEnvironmentVariable ("UVP_SNAP_ADV", "0") == "1") proc->apvts.state.setProperty ("showAdvancedS", true, nullptr);
                if (auto hv = juce::SystemStats::getEnvironmentVariable ("UVP_SNAP_HF", ""); hv.isNotEmpty()) { proc->status.nowBrightness = hv.getFloatValue(); proc->status.liveAutoBrightness = 0.134f; }
                // UVP_SNAP_SET="sibOn=0,gateOn=0": fija parametros para la foto
                for (auto kv : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("UVP_SNAP_SET", ""), ",", ""))
                    if (auto* prm = proc->apvts.getParameter (kv.upToFirstOccurrenceOf ("=", false, false).trim()))
                        prm->setValueNotifyingHost (prm->convertTo0to1 (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
                gEd.reset (proc->createEditor());
                const int sw = juce::SystemStats::getEnvironmentVariable ("UVP_SNAP_W", "1280").getIntValue();
                const int sh = juce::SystemStats::getEnvironmentVariable ("UVP_SNAP_H", "840").getIntValue();
                gEd->setSize (sw, sh);
                juce::Timer::callAfterDelay (1500, [=]
                {
                    auto img = gEd->createComponentSnapshot (gEd->getLocalBounds(), true, gScale);
                    juce::File out (gOut); out.deleteFile();
                    { juce::FileOutputStream os (out); juce::PNGImageFormat png; png.writeImageToStream (img, os); }
                    std::printf ("guardado  estado=%d ref=%.1f frases=%d\n", proc->status.state.load(), proc->status.referenceDb.load(), proc->status.phrases.load());
                    gEd.reset(); proc->releaseResources(); gBase.reset();
                    juce::MessageManager::getInstance()->stopDispatchLoop();
                });
            });
        });
    });
    juce::MessageManager::getInstance()->runDispatchLoop();
    return 0;
}
