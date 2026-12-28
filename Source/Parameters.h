// Unity Vocal Pro - Peace Audio Labs
// Identificadores y rangos de todos los parametros.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

namespace uvp
{
namespace ids
{
    // Barra superior
    inline constexpr const char* mode            = "mode";            // ARA / Transfer / Live
    inline constexpr const char* latencyProfile  = "latencyProfile";  // Live: Mezcla / Grabacion
    inline constexpr const char* bypass          = "bypass";
    inline constexpr const char* transferCapture = "transferCapture"; // Transfer: escuchar la pista

    // Nivel (solo ganancia)
    inline constexpr const char* autoGain    = "autoGain";     // misma salida que entrada
    inline constexpr const char* target      = "target";       // dB RMS (sin AUTO GAIN)
    inline constexpr const char* output      = "output";       // dB (con AUTO GAIN)
    inline constexpr const char* amount      = "amount";       // % de emparejado
    inline constexpr const char* speed       = "speed";        // % (ventana 1000..150 ms)
    inline constexpr const char* peaks       = "peaks";        // % freno de golpes
    inline constexpr const char* smoothing   = "smoothing";    // ms
    inline constexpr const char* maxRange    = "maxRange";     // +/- dB del emparejado
    inline constexpr const char* peakCeiling = "peakCeiling";  // dBFS
    inline constexpr const char* healthyMin  = "healthyMin";   // zona de referencia en la pantalla
    inline constexpr const char* healthyMax  = "healthyMax";

    // Silencios y ruido
    inline constexpr const char* gateOn       = "gateOn";        // LED de Silencios (la limpieza de sala tiene su propio LED: cleanOn)
    inline constexpr const char* attenuation  = "attenuation";
    inline constexpr const char* fade         = "fade";
    inline constexpr const char* protection   = "protection";
    inline constexpr const char* silenceMode  = "silenceMode";   // 0 suave (Atenuacion), 1 corte + ambiente (-30 dB), 2 corte total
    inline constexpr const char* cleanOn      = "cleanOn";
    inline constexpr const char* cleanAmount  = "cleanAmount";

    // Sibilancias (estilo splitS, solo volumen)
    inline constexpr const char* sibOn       = "sibOn";        // LED del modulo: S encendidas
    inline constexpr const char* restGain    = "restGain";
    inline constexpr const char* sGain       = "sGain";
    inline constexpr const char* brightness  = "brightness";   // -100 oscuro .. +100 brillante (0 = calibrado)
    inline constexpr const char* tone        = "tone";         // 0 tonal .. 100 ruido
    inline constexpr const char* crossfade   = "crossfade";    // ms
    inline constexpr const char* listenS     = "listenS";      // solo S
    inline constexpr const char* listenRest  = "listenRest";   // solo resto
}

enum class Mode { ara = 0, transfer = 1, live = 2 };
enum class LatencyProfile { mix = 0, record = 1 };

/** Velocidad (0..100 %) -> ventana del emparejado en ms (lento 1000 ms .. rapido 150 ms). */
inline float speedToWindowMs (float speedPct) { return 1000.0f * std::pow (0.15f, juce::jlimit (0.0f, 100.0f, speedPct) / 100.0f); }

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto pct = [] (float v, int) { return String (roundToInt (v)) + " %"; };
    auto db1 = [] (float v, int) { return String (v, 1) + " dB"; };
    auto sdb = [] (float v, int) { return (v > 0.05f ? "+" : "") + String (v, 1) + " dB"; };
    auto ms  = [] (float v, int) { return String (roundToInt (v)) + " ms"; };
    auto attr = [] (auto fn) { return AudioParameterFloatAttributes().withStringFromValueFunction (fn); };

    auto top = std::make_unique<AudioProcessorParameterGroup> ("top", "General", "|");
    top->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ids::mode, 1 }, "Modo", StringArray { "ARA", "Transfer", "Live" }, 0));
    top->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ids::latencyProfile, 1 }, "Latencia (Live)", StringArray { "Mezcla", "Grabacion" }, 0));
    top->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::bypass, 1 }, "Bypass", false));
    top->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::transferCapture, 1 }, "Transfer: escuchar pista", false));

    auto level = std::make_unique<AudioProcessorParameterGroup> ("level", "Nivel", "|");
    level->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::autoGain, 1 }, "Auto Gain", false));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::target, 1 }, "Objetivo",
        NormalisableRange<float> (-30.0f, -3.0f, 0.1f), -13.5f, attr ([] (float v, int) { return String (v, 1) + " dB RMS"; })));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::output, 1 }, "Salida",
        NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, attr (sdb)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::amount, 1 }, "Cantidad",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 70.0f, attr (pct)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::speed, 1 }, "Velocidad",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 60.0f, attr (pct)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::peaks, 1 }, "Picos",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f, attr (pct)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::smoothing, 1 }, "Suavizado",
        NormalisableRange<float> (5.0f, 200.0f, 1.0f, 0.5f), 40.0f, attr (ms)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::maxRange, 1 }, "Rango maximo",
        NormalisableRange<float> (3.0f, 24.0f, 0.5f), 18.0f, attr ([] (float v, int) { return String::fromUTF8 ("\xc2\xb1") + String (v, 1) + " dB"; })));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::peakCeiling, 1 }, "Techo de picos",
        NormalisableRange<float> (-12.0f, 0.0f, 0.1f), -1.0f, attr ([] (float v, int) { return String (v, 1) + " dBFS"; })));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::healthyMin, 1 }, "Zona sana minimo",
        NormalisableRange<float> (-30.0f, -3.0f, 0.1f), -12.0f, attr (db1)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::healthyMax, 1 }, "Zona sana maximo",
        NormalisableRange<float> (-30.0f, -3.0f, 0.1f), -9.0f, attr (db1)));

    auto gate = std::make_unique<AudioProcessorParameterGroup> ("gate", "Silencios y ruido", "|");
    gate->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::gateOn, 1 }, "Silencios", true));
    gate->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::attenuation, 1 }, "Atenuacion",
        NormalisableRange<float> (-40.0f, 0.0f, 0.5f), -10.0f, attr (db1)));
    gate->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::fade, 1 }, "Fundido",
        NormalisableRange<float> (5.0f, 250.0f, 1.0f, 0.5f), 60.0f, attr (ms)));
    gate->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::protection, 1 }, "Proteccion",
        NormalisableRange<float> (0.0f, 250.0f, 1.0f, 0.5f), 80.0f, attr (ms)));
    gate->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ids::silenceMode, 1 }, "Silencios", StringArray { "Suave", "Corte + ambiente", "Corte total" }, 0));
    gate->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::cleanOn, 1 }, "Limpieza de sala", false));
    gate->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::cleanAmount, 1 }, "Limpieza (cantidad)",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 35.0f, attr (pct)));

    auto sib = std::make_unique<AudioProcessorParameterGroup> ("sib", "Sibilancias", "|");
    sib->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::sibOn, 1 }, "Sibilancias", true));
    sib->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::restGain, 1 }, "Resto",
        NormalisableRange<float> (-60.0f, 12.0f, 0.1f, 1.8f), 0.0f, attr (sdb)));
    sib->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::sGain, 1 }, "S",
        NormalisableRange<float> (-60.0f, 12.0f, 0.1f, 1.8f), -6.0f, attr (sdb)));
    sib->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::brightness, 1 }, "Bright/Dark",
        NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f, attr ([] (float v, int) { return std::abs (v) < 0.5f ? String ("AUTO") : (v > 0 ? "+" : "") + String (roundToInt (v)); })));
    sib->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::tone, 1 }, "Tone/Noise",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 45.0f, attr ([] (float v, int) { return String (roundToInt (v)); })));
    sib->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::crossfade, 1 }, "Crossfade",
        NormalisableRange<float> (1.0f, 30.0f, 0.5f), 5.0f, attr (ms)));
    sib->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::listenS, 1 }, "Solo S", false));
    sib->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::listenRest, 1 }, "Solo Resto", false));

    layout.add (std::move (top), std::move (level), std::move (gate), std::move (sib));
    return layout;
}
} // namespace uvp
