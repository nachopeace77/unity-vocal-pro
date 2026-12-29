// Unity Vocal Pro - Peace Audio Labs
// Colores y fuentes de la marca (mismos valores que el diseno aprobado).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

namespace uvp::theme
{
inline const juce::Colour bg        { 0xff0b1118 };
inline const juce::Colour bgTop     { 0xff142030 };
inline const juce::Colour panelTop  { 0xff141e2a };
inline const juce::Colour panelBot  { 0xff0d141c };
inline const juce::Colour well      { 0xff070b10 };
inline const juce::Colour border    { 0xff1f2c3b };
inline const juce::Colour borderLo  { 0xff1c2836 };
inline const juce::Colour track     { 0xff1a2531 };
inline const juce::Colour blue      { 0xff3ba8ff };
inline const juce::Colour cyan      { 0xff3bc4ee };
inline const juce::Colour mint      { 0xff2ef2c9 };
inline const juce::Colour amber     { 0xfff48442 };   // naranja de las S (cercano al de splitS)
inline const juce::Colour text      { 0xffe8eef5 };
inline const juce::Colour textSoft  { 0xfff2f6fa };
inline const juce::Colour muted     { 0xffdbe4ed };
inline const juce::Colour dim       { 0xffb7c5d3 };
inline const juce::Colour silence   { 0xff3a4757 };

struct Fonts
{
    juce::Typeface::Ptr regular, semibold, bold, condensed, mono, script, brandSemi, brandRegular;

    static Fonts& get()
    {
        static Fonts f;
        return f;
    }

    juce::Font ui (float size, bool strong = false) const   { return juce::Font (juce::FontOptions (strong ? semibold : regular).withHeight (size)); }
    juce::Font heavy (float size) const                     { return juce::Font (juce::FontOptions (bold).withHeight (size)); }
    juce::Font label (float size) const                     { return juce::Font (juce::FontOptions (condensed).withHeight (size * 0.92f)); }
    /** Letra de la marca (logo UNITY / VOCAL PRO): se queda en Barlow. */
    juce::Font brand (float size) const                     { return juce::Font (juce::FontOptions (brandSemi).withHeight (size)); }
    /** Segunda palabra del logo de la serie Unity ("VOCAL PRO"): Barlow Regular (kit de logo). */
    juce::Font brandLight (float size) const                { return juce::Font (juce::FontOptions (brandRegular).withHeight (size)); }
    juce::Font number (float size) const                    { return juce::Font (juce::FontOptions (mono).withHeight (size)); }
    juce::Font signature (float size) const                 { return juce::Font (juce::FontOptions (script).withHeight (size)); }

private:
    Fonts()
    {
        auto load = [] (const void* d, int n) { return juce::Typeface::createSystemTypefaceFor (d, (size_t) n); };
        // textos de la interfaz en Inter (mas legible en tamanos chicos); la marca sigue en Barlow
        regular   = load (BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize);
        semibold  = load (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
        brandSemi = load (BinaryData::BarlowSemiBold_ttf, BinaryData::BarlowSemiBold_ttfSize);
        brandRegular = load (BinaryData::BarlowRegular_ttf, BinaryData::BarlowRegular_ttfSize);
        bold      = load (BinaryData::BarlowBold_ttf, BinaryData::BarlowBold_ttfSize);
        condensed = load (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
        mono      = load (BinaryData::JetBrainsMono_ttf, BinaryData::JetBrainsMono_ttfSize);
        script    = load (BinaryData::AlluraRegular_ttf, BinaryData::AlluraRegular_ttfSize);   // firma: misma letra que Unity Flow
    }
};

/** Texto con espaciado entre letras (las etiquetas del diseno van espaciadas). */
inline void drawSpaced (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> area,
                        const juce::Font& font, float tracking, juce::Justification just)
{
    // Inter es mas ancha que la condensada de antes: menos espacio entre letras en las etiquetas
    if (font.getTypefacePtr() == Fonts::get().condensed) tracking *= 0.55f;
    juce::GlyphArrangement ga;
    ga.addLineOfText (font, s, 0.0f, 0.0f);
    for (int i = 0; i < ga.getNumGlyphs(); ++i)
        ga.getGlyph (i).moveBy (tracking * (float) i, 0.0f);
    auto b = ga.getBoundingBox (0, -1, true);
    float x = area.getX();
    if (just.testFlags (juce::Justification::horizontallyCentred)) x = area.getCentreX() - b.getWidth() * 0.5f;
    else if (just.testFlags (juce::Justification::right))        x = area.getRight() - b.getWidth();
    const float y = area.getCentreY() + (font.getAscent() - font.getDescent()) * 0.5f;
    ga.moveRangeOfGlyphs (0, -1, x - b.getX(), y);
    ga.draw (g);
}

inline juce::ColourGradient brandGradient (float x0, float y0, float x1, float y1)
{
    return juce::ColourGradient (blue, x0, y0, mint, x1, y1, false);
}

/** Logo de la serie Unity, segun el kit de logo (igual que Unity Flow):
    "UNITY" en Barlow SemiBold blanco y, pegada sin espacio, la segunda palabra en Barlow Regular con
    el degradado azul -> menta; 0.1 em entre letras en las dos. Devuelve el ancho total.
    Con draw = false solo mide. */
inline float drawUnityName (juce::Graphics* g, const juce::String& second, float x, float baseline, float size, bool draw = true)
{
    const auto& f = Fonts::get();
    auto arrange = [size] (const juce::Font& font, const juce::String& t)
    {
        juce::GlyphArrangement ga; ga.addLineOfText (font, t, 0, 0);
        for (int i = 0; i < ga.getNumGlyphs(); ++i) ga.getGlyph (i).moveBy (0.1f * size * (float) i, 0);
        return ga;
    };
    auto gu = arrange (f.brand (size), "UNITY");
    auto gv = arrange (f.brandLight (size), second);
    // avance de "UNITY" con su espaciado (como textWidth de JUCE con kerning 0.1), menos 1 px: queda pegado
    const float uw = juce::GlyphArrangement::getStringWidth (f.brand (size), "UNITY") + 0.1f * size * 5.0f - 1.0f;
    const float wv = gv.getBoundingBox (0, -1, true).getRight();
    if (draw && g != nullptr)
    {
        gu.moveRangeOfGlyphs (0, -1, x, baseline);
        g->setColour (text); gu.draw (*g);
        gv.moveRangeOfGlyphs (0, -1, x + uw, baseline);
        juce::Path p; gv.createPath (p);
        g->setGradientFill (brandGradient (x + uw, 0, x + uw + wv, 0)); g->fillPath (p);
    }
    return uw + wv;
}
} // namespace uvp::theme
