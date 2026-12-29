// Unity Vocal Pro - Peace Audio Labs
// Interfaz premium: misma distribucion del diseno aprobado (1280 x 840), escalable.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "gui/Components.h"

class UnityVocalProAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                              #if JucePlugin_Enable_ARA
                                                public juce::AudioProcessorEditorARAExtension,
                                              #endif
                                                private juce::Timer
{
public:
    explicit UnityVocalProAudioProcessorEditor (UnityVocalProAudioProcessor&);
    ~UnityVocalProAudioProcessorEditor() override;

    void resized() override;

    static constexpr int kWidth = 1280, kHeight = 840;

private:
    class Canvas;
    void timerCallback() override;
    void fitInsideHostWindow();      // Mac: ocupa siempre el espacio real que da el DAW, para que nunca quede cortado

    juce::uint32 lastFitMs = 0;      // Mac: ultimo ajuste al espacio del DAW
    int fitAttempts = 0;             // Mac: ajustes seguidos sin quedar estable (seguro anti-bucle)

    UnityVocalProAudioProcessor& proc;
    uvp::LookAndFeel3D laf;
    std::unique_ptr<Canvas> canvas;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnityVocalProAudioProcessorEditor)
};
