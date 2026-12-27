// Unity Vocal Pro - Peace Audio Labs
#include "LookAndFeel3D.h"

namespace uvp
{
using namespace theme;

namespace
{
    constexpr float kStart = -0.75f * juce::MathConstants<float>::pi;
    constexpr float kEnd   =  0.75f * juce::MathConstants<float>::pi;

    juce::String styleOf (const juce::Component& c) { return c.getProperties()["style"].toString(); }

    void glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width)
    {
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (c.withAlpha (0.07f * (float) (4 - i)));
            g.strokePath (p, juce::PathStrokeType (width + (float) i * width * 0.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
}

LookAndFeel3D::LookAndFeel3D()
{
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff111a25));
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff1f3a47));
    setColour (juce::PopupMenu::highlightedTextColourId, mint);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff111a25));
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, border);
}

//==============================================================================
void LookAndFeel3D::drawKnob (juce::Graphics& g, juce::Rectangle<float> bounds, float p,
                              juce::Colour led, bool big, bool enabled)
{
    const auto sq = bounds.withSizeKeepingCentre (juce::jmin (bounds.getWidth(), bounds.getHeight()),
                                                  juce::jmin (bounds.getWidth(), bounds.getHeight()));
    const float d = sq.getWidth();
    const auto c = sq.getCentre();
    p = juce::jlimit (0.0f, 1.0f, p);
    const bool brand = led.isTransparent();
    const juce::Colour ledSolid = brand ? mint : led;

    juce::Graphics::ScopedSaveState save (g);
    if (! enabled) g.setOpacity (0.45f);

    // ---- anillo LED
    const float ringR = d * 0.44f, ringW = big ? d * 0.05f : d * 0.07f;
    juce::Path trackArc;
    trackArc.addCentredArc (c.x, c.y, ringR, ringR, 0.0f, kStart, kEnd, true);
    g.setColour (track);
    g.strokePath (trackArc, juce::PathStrokeType (ringW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float angle = kStart + p * (kEnd - kStart);
    if (p > 0.001f)
    {
        juce::Path valueArc;
        valueArc.addCentredArc (c.x, c.y, ringR, ringR, 0.0f, kStart, angle, true);
        glowStroke (g, valueArc, ledSolid, ringW);
        if (brand) g.setGradientFill (brandGradient (sq.getX(), sq.getBottom(), sq.getRight(), sq.getY()));
        else       g.setColour (led);
        g.strokePath (valueArc, juce::PathStrokeType (ringW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // ---- cuerpo de metal con sombra
    const float bodyR = d * 0.31f;
    juce::Path body;
    body.addEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2);
    juce::DropShadow (juce::Colours::black.withAlpha (0.75f), juce::roundToInt (d * 0.11f), { 0, juce::roundToInt (d * 0.06f) }).drawForPath (g, body);

    juce::ColourGradient metal (juce::Colour (0xff56626f), c.x - bodyR * 0.3f, c.y - bodyR * 0.5f,
                                juce::Colour (0xff10151b), c.x + bodyR * 0.9f, c.y + bodyR * 1.0f, true);
    metal.addColour (0.42, juce::Colour (0xff262e38));
    g.setGradientFill (metal);
    g.fillPath (body);

    // brillo del borde superior
    juce::ColourGradient rim (juce::Colours::white.withAlpha (0.32f), c.x, c.y - bodyR,
                              juce::Colours::transparentWhite, c.x, c.y + bodyR * 0.2f, false);
    g.setGradientFill (rim);
    g.drawEllipse (c.x - bodyR + 0.5f, c.y - bodyR + 0.5f, bodyR * 2 - 1, bodyR * 2 - 1, 1.0f);

    // ---- tapa cepillada (gradiente conico aproximado con sectores)
    const float capR = bodyR * 0.86f;
    const auto capRect = juce::Rectangle<float> (capR * 2, capR * 2).withCentre (c);
    const int wedges = 96;
    for (int i = 0; i < wedges; ++i)
    {
        const float a0 = juce::MathConstants<float>::twoPi * (float) i / wedges;
        const float a1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / wedges + 0.01f;
        const float t = 0.5f + 0.5f * std::cos (3.0f * a0 + 0.7f);
        juce::Path seg;
        seg.addPieSegment (capRect, a0, a1, 0.0f);
        g.setColour (juce::Colour (0xff1e252d).interpolatedWith (juce::Colour (0xff4c5764), t * 0.9f));
        g.fillPath (seg);
    }
    juce::ColourGradient capShade (juce::Colours::transparentBlack, c.x, c.y - capR,
                                   juce::Colours::black.withAlpha (0.35f), c.x, c.y + capR, false);
    g.setGradientFill (capShade);
    g.fillEllipse (capRect);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawEllipse (capRect.reduced (0.5f), 1.0f);

    if (big)
    {
        // disco central oscuro donde va el valor
        const float inR = bodyR * 0.56f;
        juce::ColourGradient inner (juce::Colour (0xff2a333d), c.x - inR * 0.2f, c.y - inR * 0.4f,
                                    juce::Colour (0xff12171d), c.x + inR, c.y + inR, true);
        g.setGradientFill (inner);
        g.fillEllipse (c.x - inR, c.y - inR, inR * 2, inR * 2);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawEllipse (c.x - inR, c.y - inR, inR * 2, inR * 2, 1.5f);
    }

    // ---- indicador con LED
    const float r0 = big ? bodyR * 0.72f : bodyR * 0.40f;
    const float r1 = bodyR * 0.90f;
    juce::Path ptr;
    ptr.startNewSubPath (c.x + r0 * std::sin (angle), c.y - r0 * std::cos (angle));
    ptr.lineTo (c.x + r1 * std::sin (angle), c.y - r1 * std::cos (angle));
    const float pw = big ? d * 0.024f : d * 0.045f;
    glowStroke (g, ptr, ledSolid, pw);
    g.setColour (ledSolid);
    g.strokePath (ptr, juce::PathStrokeType (pw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void LookAndFeel3D::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                      float, float, juce::Slider& s)
{
    const auto& props = s.getProperties();
    const float p = props.contains ("displayProportion") ? (float) props["displayProportion"] : pos;
    const juce::Colour led = props.contains ("led") ? juce::Colour::fromString (props["led"].toString()) : juce::Colour();
    drawKnob (g, juce::Rectangle<int> (x, y, w, h).toFloat(), p, led, (bool) props["big"], s.isEnabled());
}

void LookAndFeel3D::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                      juce::Slider::SliderStyle style, juce::Slider& s)
{
    const auto& props = s.getProperties();
    const juce::Colour led = props.contains ("led") ? juce::Colour::fromString (props["led"].toString()) : mint;
    const auto b = juce::Rectangle<int> (x, y, w, h).toFloat();

    auto metalCap = [&g] (juce::Rectangle<float> cap, bool vertical, juce::Colour ledC)
    {
        juce::Path capPath; capPath.addRoundedRectangle (cap, 6.0f);
        juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 12, { 0, 7 }).drawForPath (g, capPath);
        juce::ColourGradient m (juce::Colour (0xff5e6a77), cap.getX(), cap.getY(),
                                juce::Colour (0xff3a444f), vertical ? cap.getX() : cap.getRight(), vertical ? cap.getBottom() : cap.getY(), false);
        m.addColour (0.45, juce::Colour (0xff2b333c));
        m.addColour (0.55, juce::Colour (0xff1a2027));
        g.setGradientFill (m);
        g.fillPath (capPath);
        g.setColour (juce::Colour (0xff0a0e12));
        g.strokePath (capPath, juce::PathStrokeType (1.0f));
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        if (vertical) g.drawHorizontalLine ((int) cap.getY() + 1, cap.getX() + 4, cap.getRight() - 4);
        else          g.drawVerticalLine ((int) cap.getX() + 1, cap.getY() + 4, cap.getBottom() - 4);
        // linea LED central
        juce::Rectangle<float> line = vertical ? juce::Rectangle<float> (cap.getX() + 6, cap.getCentreY() - 1, cap.getWidth() - 12, 2)
                                               : juce::Rectangle<float> (cap.getCentreX() - 1, cap.getY() + 5, 2, cap.getHeight() - 10);
        for (int i = 3; i >= 1; --i) { g.setColour (ledC.withAlpha (0.10f * (float) (4 - i))); g.fillRoundedRectangle (line.expanded ((float) i * 1.5f), 2.0f); }
        g.setColour (ledC);
        g.fillRoundedRectangle (line, 1.0f);
    };

    juce::Graphics::ScopedSaveState save (g);
    if (! s.isEnabled()) g.setOpacity (0.45f);

    if (style == juce::Slider::LinearVertical && props.contains ("meterPos"))
    {
        // barra Bright/Dark estilo splitS: el brillo de lo que suena llena la propia ranura,
        // azul hasta el umbral (resto) y naranja por encima (S)
        // proporcion de splitS: ranura fina y alta (12 px), tirador fino que no tapa la barra
        const auto slot = juce::Rectangle<float> (b.getCentreX() - 6, b.getY() + 4, 12, b.getHeight() - 8);
        g.setColour (juce::Colour (0xff05080b));
        g.fillRoundedRectangle (slot, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (slot.translated (0, 1), 6.0f, 1.0f);
        const float mp = (float) (double) props["meterPos"];
        if (mp >= 0.0f)
        {
            auto bar = slot.reduced (2.0f).withTop (juce::jlimit (slot.getY() + 2.0f, slot.getBottom() - 2.0f, b.getY() + mp));
            auto restPart = bar.withTop (juce::jmax (bar.getY(), pos));
            auto sPart = bar.withBottom (juce::jmax (bar.getY(), juce::jmin (bar.getBottom(), pos)));
            g.setColour (cyan.withAlpha (0.25f)); g.fillRoundedRectangle (restPart.expanded (2.0f), 5.0f);
            g.setColour (cyan); g.fillRoundedRectangle (restPart, 4.0f);
            if (sPart.getHeight() > 0.5f)
            {
                g.setColour (amber.withAlpha (0.35f)); g.fillRoundedRectangle (sPart.expanded (2.0f), 5.0f);
                g.setColour (amber); g.fillRoundedRectangle (sPart, 4.0f);
            }
        }
        if (props.contains ("meterPeak"))
        {
            const float pk = (float) (double) props["meterPeak"];
            if (pk >= 0.0f)
            {
                const float y = juce::jlimit (slot.getY() + 2.0f, slot.getBottom() - 4.0f, b.getY() + pk);
                g.setColour (y < pos ? amber : cyan);
                g.fillRoundedRectangle (slot.getX() + 2.0f, y - 1.0f, slot.getWidth() - 4.0f, 2.0f, 1.0f);
            }
        }
        // umbral: tirador fino como el de splitS (una linea clara un poco mas ancha que la ranura),
        // asi la barra se ve entera por encima y por debajo
        {
            const auto cap = juce::Rectangle<float> (slot.getX() - 7, pos - 2.0f, slot.getWidth() + 14, 4.0f);
            juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 6, { 0, 2 }).drawForPath (g, [&] { juce::Path p; p.addRoundedRectangle (cap, 2.0f); return p; }());
            g.setColour (juce::Colour (0xffe9eef2)); g.fillRoundedRectangle (cap, 2.0f);
            g.setColour (led.withAlpha (0.9f)); g.fillRoundedRectangle (cap.reduced (5.0f, 1.25f), 1.0f);
        }
    }
    else if (style == juce::Slider::LinearVertical)
    {
        const auto slot = juce::Rectangle<float> (b.getCentreX() - 3, b.getY() + 4, 6, b.getHeight() - 8);
        g.setColour (juce::Colour (0xff05080b));
        g.fillRoundedRectangle (slot, 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawRoundedRectangle (slot.translated (0, 1), 3.0f, 1.0f);
        const auto fill = slot.withTop (pos);
        g.setColour (led.withAlpha (0.55f));
        g.fillRoundedRectangle (fill, 3.0f);
        metalCap (juce::Rectangle<float> (b.getX() + 6, pos - 17, b.getWidth() - 12, 34), true, led);
    }
    else
    {
        const auto slot = juce::Rectangle<float> (b.getX() + 4, b.getCentreY() - 3, b.getWidth() - 8, 6);
        g.setColour (juce::Colour (0xff05080b));
        g.fillRoundedRectangle (slot, 3.0f);
        const auto fill = slot.withRight (pos);
        for (int i = 3; i >= 1; --i) { g.setColour (mint.withAlpha (0.06f * (float) (4 - i))); g.fillRoundedRectangle (fill.expanded ((float) i * 1.5f), 4.0f); }
        g.setGradientFill (brandGradient (slot.getX(), 0, slot.getX() + slot.getWidth() * 0.6f, 0));
        g.fillRoundedRectangle (fill, 3.0f);
        metalCap (juce::Rectangle<float> (pos - 11, b.getY(), 22, b.getHeight()), false, led);
    }
}

//==============================================================================
void LookAndFeel3D::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto st = styleOf (b);
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();

    if (st == "segment")
    {
        if (on)
        {
            for (int i = 3; i >= 1; --i) { g.setColour (mint.withAlpha (0.05f * (float) (4 - i))); g.fillRoundedRectangle (r.expanded ((float) i), 8.0f); }
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1f3a47), 0, r.getY(), juce::Colour (0xff142730), 0, r.getBottom(), false));
            g.fillRoundedRectangle (r, 7.0f);
            g.setColour (juce::Colour (0xff2d4d5c));
            g.drawRoundedRectangle (r, 7.0f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.15f));
            g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 5, r.getRight() - 5);
        }
        else if (over)
        {
            g.setColour (juce::Colours::white.withAlpha (0.04f));
            g.fillRoundedRectangle (r, 7.0f);
        }
        return;
    }

    if (st == "chip")
    {
        g.setColour (on ? juce::Colour (0xff12303a) : juce::Colour (0xff111922));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (on ? juce::Colour (0xff2d5560) : juce::Colour (0xff243242));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        return;
    }

    // ---- botones 3D con relieve (normal, primario, ambar)
    const float lip = down ? 1.0f : 4.0f;
    auto face = r.withTrimmedBottom (4.0f).translated (0, down ? 3.0f : 0.0f);
    const float corner = 9.0f;

    juce::Colour top (0xff202c3a), bot (0xff131b25), edge (0xff2b3a4b), lipC (0xff05080b);
    if (st == "primary") { lipC = juce::Colour (0xff0b4b5a); edge = juce::Colour (0xff5fe9ff); }
    if (st == "amber")   { top = juce::Colour (0xff2c2416); bot = juce::Colour (0xff1a150d); edge = juce::Colour (0xff4a3a1c); }
    if (on && st.isEmpty()) edge = juce::Colour (0xff2d5560);
    if (on && st == "amber") { top = juce::Colour (0xff4a3a18); edge = amber; }

    // sombra y labio inferior (la "altura" del boton)
    juce::Path facePath; facePath.addRoundedRectangle (face, corner);
    juce::DropShadow (juce::Colours::black.withAlpha (0.45f), 14, { 0, 6 }).drawForPath (g, facePath);
    g.setColour (lipC);
    g.fillRoundedRectangle (face.translated (0, lip), corner);

    if (st == "primary")
    {
        for (int i = 6; i >= 1; --i) { g.setColour (mint.withAlpha (0.035f * (float) (7 - i))); g.fillRoundedRectangle (face.expanded ((float) i * 1.6f), corner + (float) i); }
        g.setGradientFill (brandGradient (face.getX(), face.getY(), face.getRight(), face.getBottom()));
        g.fillPath (facePath);
        g.setColour (juce::Colours::white.withAlpha (over ? 0.20f : 0.10f));
        g.fillRoundedRectangle (face.withHeight (face.getHeight() * 0.45f), corner);
    }
    else
    {
        g.setGradientFill (juce::ColourGradient (over ? top.brighter (0.12f) : top, 0, face.getY(), bot, 0, face.getBottom(), false));
        g.fillPath (facePath);
        if (on)
            for (int i = 3; i >= 1; --i) { g.setColour ((st == "amber" ? amber : mint).withAlpha (0.06f * (float) (4 - i))); g.drawRoundedRectangle (face.expanded ((float) i), corner + (float) i, 1.5f); }
    }
    g.setColour (edge);
    g.drawRoundedRectangle (face, corner, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (st == "primary" ? 0.55f : 0.12f));
    g.drawHorizontalLine ((int) face.getY() + 1, face.getX() + corner * 0.6f, face.getRight() - corner * 0.6f);
}

void LookAndFeel3D::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    const auto st = styleOf (b);
    const bool on = b.getToggleState();
    auto r = b.getLocalBounds().toFloat();
    if (st.isEmpty() || st == "primary" || st == "amber")
        r = r.withTrimmedBottom (4.0f).translated (0, down ? 3.0f : 0.0f);

    juce::Colour c = textSoft;
    if (st == "primary")      c = juce::Colour (0xff06141a);
    else if (st == "segment") c = on ? mint : juce::Colour (0xff7e93a8);
    else if (st == "chip")    c = on ? mint : muted;
    else if (st == "amber")   c = amber;
    else if (on)              c = mint;
    if (! b.isEnabled()) c = c.withAlpha (0.4f);

    const auto& f = Fonts::get();
    const float size = (float) b.getProperties().getWithDefault ("fontSize", 13.0f);
    g.setColour (c);
    drawSpaced (g, b.getButtonText(), r, st == "chip" ? f.ui (size, true) : f.heavy (size),
                (float) b.getProperties().getWithDefault ("tracking", 1.5f), juce::Justification::centred);
}

void LookAndFeel3D::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    const auto r = b.getLocalBounds().toFloat();
    const bool on = b.getToggleState();
    const auto& f = Fonts::get();

    g.setColour (on ? textSoft : muted);
    g.setFont (f.ui (13.0f));
    g.drawText (b.getButtonText(), r.withTrimmedRight (48), juce::Justification::centredLeft);

    const auto sw = juce::Rectangle<float> (r.getRight() - 40, r.getCentreY() - 10, 38, 20);
    g.setColour (on ? juce::Colour (0xff12303a) : juce::Colour (0xff0a0f15));
    g.fillRoundedRectangle (sw, 10.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawRoundedRectangle (sw.translated (0, 1), 10.0f, 1.0f);
    g.setColour (on ? juce::Colour (0xff2d5560) : juce::Colour (0xff243242));
    g.drawRoundedRectangle (sw, 10.0f, 1.0f);

    const auto knob = juce::Rectangle<float> (16, 16).withCentre ({ on ? sw.getRight() - 10 : sw.getX() + 10, sw.getCentreY() });
    if (on)
    {
        for (int i = 3; i >= 1; --i) { g.setColour (mint.withAlpha (0.10f * (float) (4 - i))); g.fillEllipse (knob.expanded ((float) i * 1.5f)); }
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff7fffe4), 0, knob.getY(), juce::Colour (0xff2ec9a8), 0, knob.getBottom(), false));
    }
    else
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5a6673), 0, knob.getY(), juce::Colour (0xff2c343d), 0, knob.getBottom(), false));
    g.fillEllipse (knob);
}

void LookAndFeel3D::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&)
{
    // el marco 3D y la palabra PRESET los dibuja la pantalla; aqui solo la flecha
    juce::Path arrow;
    const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
    arrow.startNewSubPath (ax - 4, ay - 2); arrow.lineTo (ax, ay + 2); arrow.lineTo (ax + 4, ay - 2);
    g.setColour (muted);
    g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font LookAndFeel3D::getComboBoxFont (juce::ComboBox&) { return Fonts::get().ui (14.0f, true); }
juce::Font LookAndFeel3D::getPopupMenuFont()                { return Fonts::get().ui (15.0f); }

void LookAndFeel3D::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (0, 0, box.getWidth() - 26, box.getHeight());
    label.setFont (getComboBoxFont (box));
}
} // namespace uvp
