// Unity Vocal Pro - Peace Audio Labs
// Identificadores y rangos de todos los parametros (los mismos del diseno de la interfaz).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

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
    inline constexpr const char* autoTarget  = "autoTarget";
    inline constexpr const char* target      = "target";       // dB RMS (manual)
    inline constexpr const char* healthyMin  = "healthyMin";   // dB RMS
    inline constexpr const char* healthyMax  = "healthyMax";   // dB RMS
    inline constexpr const char* resolution  = "resolution";   // Frase / Silaba
    inline constexpr const char* speed       = "speed";        // %
    inline constexpr const char* smoothing   = "smoothing";    // ms
    inline constexpr const char* maxRange    = "maxRange";     // +/- dB
    inline constexpr const char* peakCeiling = "peakCeiling";  // dBFS

    // Silencios y ruido
    inline constexpr const char* attenuation  = "attenuation";  // dB
    inline constexpr const char* fade         = "fade";         // ms
    inline constexpr const char* protection   = "protection";   // ms
    inline constexpr const char* keepAmbience = "keepAmbience";
    inline constexpr const char* hardCut      = "hardCut";
    inline constexpr const char* cleanOn      = "cleanOn";
    inline constexpr const char* cleanAmount  = "cleanAmount";  // %

    // Sibilancias (solo volumen)
    inline constexpr const char* restGain    = "restGain";     // dB
    inline constexpr const char* sGain       = "sGain";        // dB
    inline constexpr const char* sensitivity = "sensitivity";  // %
    inline constexpr const char* listenS     = "listenS";
}

enum class Mode { ara = 0, transfer = 1, live = 2 };
enum class LatencyProfile { mix = 0, record = 1 };

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto pct = [] (float v, int) { return String (roundToInt (v)) + " %"; };
    auto db1 = [] (float v, int) { return String (v, 1) + " dB"; };
    auto ms  = [] (float v, int) { return String (roundToInt (v)) + " ms"; };

    auto top = std::make_unique<AudioProcessorParameterGroup> ("top", "General", "|");
    top->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ids::mode, 1 }, "Modo",
                                                           StringArray { "ARA", "Transfer", "Live" }, 0));
    top->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ids::latencyProfile, 1 }, "Latencia (Live)",
                                                           StringArray { "Mezcla", "Grabacion" }, 0));
    top->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::bypass, 1 }, "Bypass", false));
    top->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::transferCapture, 1 }, "Transfer: escuchar pista", false));

    auto level = std::make_unique<AudioProcessorParameterGroup> ("level", "Nivel", "|");
    level->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::autoTarget, 1 }, "Objetivo automatico", true));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::target, 1 }, "Objetivo manual",
        NormalisableRange<float> (-30.0f, -3.0f, 0.1f), -10.5f, AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB RMS"; })));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::healthyMin, 1 }, "Rango sano minimo",
        NormalisableRange<float> (-30.0f, -3.0f, 0.1f), -12.0f, AudioParameterFloatAttributes().withStringFromValueFunction (db1)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::healthyMax, 1 }, "Rango sano maximo",
        NormalisableRange<float> (-30.0f, -3.0f, 0.1f), -9.0f, AudioParameterFloatAttributes().withStringFromValueFunction (db1)));
    level->addChild (std::make_unique<AudioParameterChoice> (ParameterID { ids::resolution, 1 }, "Resolucion",
                                                             StringArray { "Frase", "Silaba" }, 0));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::speed, 1 }, "Velocidad",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 60.0f, AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::smoothing, 1 }, "Suavizado",
        NormalisableRange<float> (5.0f, 300.0f, 1.0f, 0.5f), 45.0f, AudioParameterFloatAttributes().withStringFromValueFunction (ms)));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::maxRange, 1 }, "Rango maximo",
        NormalisableRange<float> (1.0f, 24.0f, 0.5f), 12.0f, AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String::fromUTF8 ("\xc2\xb1") + String (v, 1) + " dB"; })));
    level->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::peakCeiling, 1 }, "Techo de picos",
        NormalisableRange<float> (-12.0f, 0.0f, 0.1f), -1.0f, AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dBFS"; })));

    auto gate = std::make_unique<AudioProcessorParameterGroup> ("gate", "Silencios y ruido", "|");
    gate->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::attenuation, 1 }, "Atenuacion",
        NormalisableRange<float> (-40.0f, 0.0f, 0.5f), -10.0f, AudioParameterFloatAttributes().withStringFromValueFunction (db1)));
    gate->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::fade, 1 }, "Fundido",
        NormalisableRange<float> (5.0f, 250.0f, 1.0f, 0.5f), 60.0f, AudioParameterFloatAttributes().withStringFromValueFunction (ms)));
    gate->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::protection, 1 }, "Proteccion",
        NormalisableRange<float> (0.0f, 250.0f, 1.0f, 0.5f), 80.0f, AudioParameterFloatAttributes().withStringFromValueFunction (ms)));
    gate->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::keepAmbience, 1 }, "Mantener ambiente", true));
    gate->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::hardCut, 1 }, "Corte total", false));
    gate->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::cleanOn, 1 }, "Limpieza de sala", false));
    gate->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::cleanAmount, 1 }, "Limpieza (cantidad)",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 35.0f, AudioParameterFloatAttributes().withStringFromValueFunction (pct)));

    auto sib = std::make_unique<AudioProcessorParameterGroup> ("sib", "Sibilancias", "|");
    sib->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::restGain, 1 }, "Resto",
        NormalisableRange<float> (-24.0f, 6.0f, 0.1f), 0.0f, AudioParameterFloatAttributes().withStringFromValueFunction (db1)));
    sib->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::sGain, 1 }, "S",
        NormalisableRange<float> (-24.0f, 6.0f, 0.1f), -4.5f, AudioParameterFloatAttributes().withStringFromValueFunction (db1)));
    sib->addChild (std::make_unique<AudioParameterFloat> (ParameterID { ids::sensitivity, 1 }, "Sensibilidad",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 65.0f, AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
    sib->addChild (std::make_unique<AudioParameterBool> (ParameterID { ids::listenS, 1 }, "Escuchar S", false));

    layout.add (std::move (top), std::move (level), std::move (gate), std::move (sib));
    return layout;
}
} // namespace uvp
