#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

//==============================================================================
class SimpleAdditiveSynthAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit SimpleAdditiveSynthAudioProcessorEditor (SimpleAdditiveSynthAudioProcessor& processor);
    ~SimpleAdditiveSynthAudioProcessorEditor() override = default;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    struct SliderWithLabel
    {
        juce::Slider slider;
        juce::Label label;
    };

    struct ComboWithLabel
    {
        juce::ComboBox box;
        juce::Label label;
    };

    void setupVerticalSlider (SliderWithLabel& item, const juce::String& name);
    void setupKnob (SliderWithLabel& item, const juce::String& name, const juce::String& suffix);
    void setupCombo (ComboWithLabel& item, const juce::String& name, const juce::StringArray& items);
    void applyShape (const float (&levels)[numHarmonics]);

    SimpleAdditiveSynthAudioProcessor& audioProcessor;

    juce::Label titleLabel, harmonicsLabel, adsrLabel, versionLabel;
    ComboWithLabel presetCombo, voiceModeCombo;

    SliderWithLabel harmSliders[numHarmonics];
    juce::TextButton shapeButtons[6];
    juce::Label shapeLabel;

    juce::Label anchorLabels[3];
    SliderWithLabel envSliders[3][4]; // [anchor][A,D,S,R]

    SliderWithLabel velBrightKnob, velSensKnob, portaTimeKnob, portaVelKnob, lfoRateKnob, masterVolKnob;

    juce::TextButton panicButton { "PANIC - All Notes Off" };

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<ComboBoxAttachment> presetAttachment, voiceModeAttachment;
    std::unique_ptr<SliderAttachment> harmAttachments[numHarmonics];
    std::unique_ptr<SliderAttachment> envAttachments[3][4];
    std::unique_ptr<SliderAttachment> velBrightAttachment, velSensAttachment;
    std::unique_ptr<SliderAttachment> portaTimeAttachment, portaVelAttachment, lfoRateAttachment, masterVolAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleAdditiveSynthAudioProcessorEditor)
};
