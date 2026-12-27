// Unity Vocal Pro - Peace Audio Labs
// Idioma de la interfaz: espanol / ingles (como Unity Flow).
#pragma once

#include <juce_core/juce_core.h>
#include <atomic>

namespace uvp
{
/** 0 = espanol, 1 = ingles. Lo comparten todas las ventanas del plugin. */
inline std::atomic<int>& uiLanguage() { static std::atomic<int> l { 0 }; return l; }
inline bool english() { return uiLanguage().load() == 1; }

/** Texto en el idioma elegido (las dos versiones en UTF-8). */
inline juce::String T (const char* es, const char* en)
{
    return juce::String::fromUTF8 (english() ? en : es);
}
} // namespace uvp
