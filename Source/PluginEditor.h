// Unity Vocal Pro - Peace Audio Labs
// Interfaz provisional: todos los parametros + estado del analisis.
// La interfaz premium (perillas 3D, onda completa) se hace sobre esta base en la fase 2.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

class UnityVocalProAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                              #if JucePlugin_Enable_ARA
                                                public juce::AudioProcessorEditorARAExtension,
                                              #endif
                                                private juce::Timer
{
public:
    explicit UnityVocalProAudioProcessorEditor (UnityVocalProAudioProcessor&);
    ~UnityVocalProAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    UnityVocalProAudioProcessor& proc;
    juce::GenericAudioProcessorEditor generic;
    juce::String statusText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnityVocalProAudioProcessorEditor)
};
