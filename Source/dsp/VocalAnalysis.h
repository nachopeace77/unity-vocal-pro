// Unity Vocal Pro - Peace Audio Labs
// Analisis offline de la pista completa (modos ARA y Transfer).
//
// Paso 1 (pesado, una vez por toma): computeFeatures()
//   Mide cada 5 ms: RMS, pico, brillo (energia aguda) y ruido (planitud espectral).
//   Estima el piso de ruido, la huella del ruido de sala y calibra solo el umbral de las S.
//
// Paso 2 (ligero, cada vez que mueves una perilla): computePlan()
//   1) Ganancia de base: lleva la voz al objetivo (o la deja igual con AUTO GAIN).
//   2) Emparejado continuo: ventanas cortas bajan los gritos y suben lo debil (Cantidad).
//   3) Picos: frena los golpes que siguen sobresaliendo. Techo: protege el pico maximo.
//   4) Silencios suaves y S estilo splitS (tramos completos, fundidos cortos).
//   Todo es ganancia: nunca hay compresion ni limitacion.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace uvp
{
struct FrameFeature
{
    float rmsDb = -150.0f;    // dB RMS del bloque (sin +3 dB)
    float peakDb = -150.0f;   // dBFS
    float loudDb = -150.0f;   // energia con ponderacion K (la de LUFS): el volumen como lo siente el oido
    float hfRatio = 0.0f;     // brillo: energia sobre 4 kHz / energia total
    float flatness = 0.0f;    // ruido: planitud espectral entre 4 y 16 kHz (0 tonal .. 1 ruido)
    float hiPow = 0.0f, totPow = 0.0f;   // energia sobre 4 kHz y total (para el brillo promediado)
    float fullFlat = 0.0f;    // ruido de todo el espectro (200 Hz .. Nyquist): Tone/Noise como splitS
    float pitch = 0.0f;       // tono: autocorrelacion normalizada (0 sin tono .. 1 nota clara), como splitS
};

struct VocalFeatures
{
    double sampleRate = 48000.0;
    int hop = 240;                    // 5 ms
    int64_t numSamples = 0;
    std::vector<FrameFeature> frames; // el bloque i cubre [i*hop, i*hop + 2*hop)
    float noiseFloorDb = -90.0f;
    float sibGateDb = -88.0f;         // nivel minimo para que un bloque pueda ser S
    float autoBrightness = 0.35f;     // umbral de brillo calibrado solo con esta voz
    std::vector<float> noiseProfile;  // magnitud por banda (N = 1024) medida en los silencios
};

struct AnalysisSettings
{
    // Nivel
    float targetDb = -10.5f;          // objetivo (dB RMS) cuando AUTO GAIN esta apagado
    bool autoGain = false;            // la salida queda al mismo nivel que la entrada
    float outputDb = 0.0f;            // salida independiente (solo con AUTO GAIN)
    float amount = 0.7f;              // 0..1 cuanto se emparejan las partes altas y bajas
    float windowMs = 300.0f;          // ventana del emparejado (Velocidad)
    float peaks = 0.5f;               // 0..1 cuanto se frenan los golpes
    float smoothingMs = 40.0f;
    float maxRangeDb = 18.0f;         // limite del emparejado (no de la ganancia de base)
    float peakCeilingDb = -1.0f;

    // Silencios
    float attenuationDb = -10.0f;
    float fadeMs = 60.0f;
    float protectionMs = 80.0f;
    bool keepAmbience = true;
    bool hardCut = false;
    // Silencios apagado (voz ya mezclada, con reverb o delay): las colas no se suben y la vuelta a la
    // base en los silencios es lenta. Con Silencios encendido el nivelado es exactamente el de antes.
    bool protectTails = false;

    // S (estilo splitS)
    float restGainDb = 0.0f;
    float sGainDb = -6.0f;
    float brightness = 0.0f;          // -1 (oscuro: detecta mas) .. +1 (brillante: detecta menos); 0 = calibrado
    float tone = 0.45f;               // 0 tonal .. 1 ruido
    float crossfadeMs = 5.0f;

    bool operator== (const AnalysisSettings& o) const noexcept;
    bool operator!= (const AnalysisSettings& o) const noexcept { return ! (*this == o); }
};

struct Phrase
{
    int64_t start = 0, end = 0;  // en muestras de la fuente
    float levelDb = -150.0f;     // dB RMS de la frase (sin las S)
    float gainDb = 0.0f;         // ajuste medio del emparejado
    bool isReference = false;    // frase mas cercana al nivel tipico de la voz
};

/** Brillo (relacion de agudos) de la toma alrededor de una muestra, para la barra Bright/Dark en vivo.
    Devuelve 0 si ahi no hay voz (silencio). */
/** Brillo calibrado de referencia para Live (no hay toma completa para calibrar). */
constexpr float kLiveAutoBrightness = 0.13f;
/** Umbral de brillo fijo (centro de Bright/Dark), igualado a splitS en 10 voces y coros. */
constexpr float kSplitsBrightness = 0.114f;
/** Escala de la barra Bright/Dark: de punta a punta son +/- 2.4 decadas de brillo alrededor del
    punto calibrado (asi, como en splitS, la voz normal se ve abajo en azul y las S suben en naranja). */
constexpr float kBrightnessDecades = 2.4f;

struct GainPlan
{
    double sampleRate = 48000.0;
    int hop = 240;
    std::vector<float> gain;            // ganancia lineal por bloque (todo junto)
    std::vector<float> levelDb;         // curva de nivel (para dibujarla)
    std::vector<uint8_t> sibilant;      // 1 = bloque de S
    std::vector<Phrase> phrases;

    float inputDb = -150.0f;            // nivel tipico de la voz que entra
    float outputDb = -150.0f;           // nivel tipico que sale
    float staticGainDb = 0.0f;          // ganancia de base
    float referenceDb = -150.0f;        // (= inputDb, nombre usado por la interfaz)
    float targetDb = -10.5f;
    float noiseFloorDb = -90.0f;
    float brightnessThreshold = 0.35f;  // umbral de S usado (para la marca Bright/Dark)
    bool referenceFound = false;
    int numSibilants = 0;

    float gainAt (int64_t sample) const noexcept;
    bool isSibilantAt (int64_t sample) const noexcept;
};

/** channelPeak (opcional): por muestra, el mayor |x| de todos los canales. Si se da, el techo de picos se
    mide con el canal mas alto (en una voz estereo un canal puede sonar mas que la mezcla mono). */
VocalFeatures computeFeatures (const float* mono, int64_t numSamples, double sampleRate,
                               const std::function<bool()>& shouldExit = {},
                               const float* channelPeak = nullptr);

GainPlan computePlan (const VocalFeatures& features, const AnalysisSettings& settings);

/** Convierte el control Bright/Dark (-1..1) en el umbral de brillo a partir del calibrado. */
float brightnessThresholdFor (float autoThreshold, float brightness) noexcept;
/** Convierte Tone/Noise (0..1) en el umbral de planitud espectral. */
float flatnessThresholdFor (float tone) noexcept;

/** Brillo (relacion de agudos) de la toma alrededor de una muestra, para la barra Bright/Dark en vivo.
    Devuelve 0 si ahi no hay voz (silencio). */
inline float brightnessAt (const VocalFeatures& f, int64_t sample, int num) noexcept
{
    if (f.hop <= 0 || f.frames.empty() || sample < 0) return 0.0f;
    const auto a = (size_t) (sample / f.hop), b = (size_t) ((sample + std::max (1, num)) / f.hop) + 1;
    float best = 0.0f;
    for (size_t i = a; i < b && i < f.frames.size(); ++i)
        if (f.frames[i].rmsDb > f.sibGateDb)
            best = std::max (best, f.frames[i].hfRatio);
    return best;
}
} // namespace uvp
