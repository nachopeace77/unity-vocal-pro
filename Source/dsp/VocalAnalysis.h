// Unity Vocal Pro - Peace Audio Labs
// Analisis offline de la pista completa (modos ARA y Transfer).
//
// Paso 1 (pesado, una vez por toma): computeFeatures()
//   Mide cada 5 ms: RMS, pico, proporcion de agudos (S) y cruces por cero.
//   Estima el piso de ruido de la sala y la huella espectral del ruido en los silencios.
//
// Paso 2 (ligero, cada vez que mueves una perilla): computePlan()
//   Detecta voz / silencio / S, arma frases o silabas, busca la frase "sana"
//   de referencia (-12 a -9 dB RMS) y calcula la curva de ganancia final.
//   Todo es ganancia: nunca hay compresion ni limitacion.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace uvp
{
struct FrameFeature
{
    float rmsDb = -150.0f;   // dB RMS del bloque (sin +3 dB)
    float peakDb = -150.0f;  // dBFS
    float hfRatio = 0.0f;    // energia sobre 4.5 kHz / energia total
    float zcr = 0.0f;        // cruces por cero por muestra
};

struct VocalFeatures
{
    double sampleRate = 48000.0;
    int hop = 240;                    // 5 ms
    int64_t numSamples = 0;
    std::vector<FrameFeature> frames; // el bloque i cubre [i*hop, i*hop + 2*hop)
    float noiseFloorDb = -90.0f;
    std::vector<float> noiseProfile;  // magnitud por banda (N = 1024) medida en los silencios
};

struct AnalysisSettings
{
    bool autoTarget = true;
    float manualTargetDb = -10.5f;
    float healthyMinDb = -12.0f, healthyMaxDb = -9.0f;
    bool syllable = false;            // false = Frase, true = Silaba
    float speed = 0.6f;               // 0..1
    float smoothingMs = 45.0f;
    float maxRangeDb = 12.0f;
    float peakCeilingDb = -1.0f;

    float attenuationDb = -10.0f;
    float fadeMs = 60.0f;
    float protectionMs = 80.0f;
    bool keepAmbience = true;
    bool hardCut = false;

    float restGainDb = 0.0f;
    float sGainDb = -4.5f;
    float sensitivity = 0.65f;        // 0..1

    bool operator== (const AnalysisSettings& o) const noexcept;
    bool operator!= (const AnalysisSettings& o) const noexcept { return ! (*this == o); }
};

struct Phrase
{
    int64_t start = 0, end = 0;  // en muestras de la fuente
    float levelDb = -150.0f;     // dB RMS de la frase (sin las S)
    float gainDb = 0.0f;         // ajuste aplicado
    bool isReference = false;
};

struct GainPlan
{
    double sampleRate = 48000.0;
    int hop = 240;
    std::vector<float> gain;            // ganancia lineal por bloque (nivel + silencios + S)
    std::vector<float> levelDb;         // solo la curva de nivel (para dibujarla)
    std::vector<uint8_t> sibilant;      // 1 = bloque de S
    std::vector<Phrase> phrases;

    float referenceDb = -150.0f;
    float targetDb = -10.5f;
    float noiseFloorDb = -90.0f;
    bool referenceFound = false;
    int numSibilants = 0;

    /** Ganancia lineal en una muestra de la fuente (interpolada entre bloques). */
    float gainAt (int64_t sample) const noexcept;
    bool isSibilantAt (int64_t sample) const noexcept;
};

VocalFeatures computeFeatures (const float* mono, int64_t numSamples, double sampleRate,
                               const std::function<bool()>& shouldExit = {});

GainPlan computePlan (const VocalFeatures& features, const AnalysisSettings& settings);
} // namespace uvp
