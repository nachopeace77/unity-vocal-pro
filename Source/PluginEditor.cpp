// Unity Vocal Pro - Peace Audio Labs
#include "PluginEditor.h"

namespace
{
    const juce::Colour bg     { 0xff0b1118 };
    const juce::Colour panel  { 0xff111a25 };
    const juce::Colour blue   { 0xff3ba8ff };
    const juce::Colour mint   { 0xff2ef2c9 };
    const juce::Colour text   { 0xffe8eef5 };
    const juce::Colour muted  { 0xff8fa3b8 };
}

UnityVocalProAudioProcessorEditor::UnityVocalProAudioProcessorEditor (UnityVocalProAudioProcessor& p)
    : AudioProcessorEditor (&p),
     #if JucePlugin_Enable_ARA
      AudioProcessorEditorARAExtension (&p),
     #endif
      proc (p), generic (p)
{
    addAndMakeVisible (generic);
    setResizable (true, true);
    setResizeLimits (640, 480, 1600, 1200);
    setSize (900, 720);
    startTimerHz (8);
}

UnityVocalProAudioProcessorEditor::~UnityVocalProAudioProcessorEditor() = default;

void UnityVocalProAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    auto header = getLocalBounds().removeFromTop (88).reduced (20, 12);

    // titulo con el degradado de la marca
    juce::ColourGradient grad (blue, (float) header.getX(), 0.0f, mint, (float) header.getX() + 320.0f, 0.0f, false);
    g.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    g.setColour (text);
    g.drawText ("UNITY", header.removeFromTop (32).withWidth (100), juce::Justification::centredLeft);
    g.setGradientFill (grad);
    g.drawText ("VOCAL PRO", juce::Rectangle<int> (header.getX() + 96, header.getY() - 32, 260, 32), juce::Justification::centredLeft);

    g.setColour (muted);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Ganancia pura - Sin compresion - Sin limitacion   |   Peace Audio Labs",
                header.removeFromTop (18), juce::Justification::centredLeft);

    g.setColour (panel);
    auto statusArea = header.removeFromTop (24);
    g.fillRoundedRectangle (statusArea.toFloat(), 6.0f);
    g.setColour (mint);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (statusText, statusArea.reduced (10, 0), juce::Justification::centredLeft);
}

void UnityVocalProAudioProcessorEditor::resized()
{
    generic.setBounds (getLocalBounds().withTrimmedTop (92).reduced (12, 8));
}

void UnityVocalProAudioProcessorEditor::timerCallback()
{
    auto& s = proc.status;
    juce::String state;
    switch (s.state.load())
    {
        case UnityVocalProAudioProcessor::stateAnalysing:  state = "Analizando la pista..."; break;
        case UnityVocalProAudioProcessor::stateReady:      state = "Listo"; break;
        case UnityVocalProAudioProcessor::stateCapturing:  state = "Transfer: escuchando la pista (dale Play)"; break;
        case UnityVocalProAudioProcessor::stateLive:       state = "Live (tiempo real)"; break;
        case UnityVocalProAudioProcessor::stateAraWaiting: state = "ARA: esperando la pista"; break;
        default:                                      state = "Transfer: activa 'escuchar pista' y dale Play"; break;
    }

    const double fs = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
    const auto latMs = 1000.0 * s.latencySamples.load() / fs;

    juce::String t;
    t << (s.araBound.load() ? "ARA  |  " : "") << state
      << "   |   Ref " << juce::String (s.referenceDb.load(), 1) << " dB RMS"
      << (s.referenceFound.load() ? "" : " (estimada)")
      << "   |   Objetivo " << juce::String (s.targetDb.load(), 1)
      << "   |   Frases " << s.phrases.load() << "   S " << s.sibilants.load()
      << "   |   Ruido " << juce::String (s.noiseFloorDb.load(), 0) << " dB"
      << "   |   Latencia " << juce::String (latMs, 1) << " ms";

    if (t != statusText)
    {
        statusText = t;
        repaint (0, 0, getWidth(), 92);
    }
}
