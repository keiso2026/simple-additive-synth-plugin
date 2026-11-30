#include "PluginProcessor.h"
#include "PluginEditor.h"

// Shape presets (SPEC section 4): harmonic levels in percent, H1..H8.
// These set the level parameters only; the envelopes are not touched.
namespace
{
    const float shapeSine[numHarmonics]     = { 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    const float shapeSaw[numHarmonics]      = { 100.0f, 50.0f, 33.0f, 25.0f, 20.0f, 17.0f, 14.0f, 13.0f };
    const float shapeSquare[numHarmonics]   = { 100.0f, 0.0f, 33.0f, 0.0f, 20.0f, 0.0f, 14.0f, 0.0f };
    const float shapeTriangle[numHarmonics] = { 100.0f, 0.0f, 11.0f, 0.0f, 4.0f, 0.0f, 2.0f, 0.0f };
    const float shapeOrgan[numHarmonics]    = { 100.0f, 100.0f, 100.0f, 60.0f, 40.0f, 30.0f, 20.0f, 15.0f };
    const float shapeClarinet[numHarmonics] = { 100.0f, 0.0f, 60.0f, 0.0f, 30.0f, 10.0f, 15.0f, 0.0f };
}

//==============================================================================
SimpleAdditiveSynthAudioProcessorEditor::SimpleAdditiveSynthAudioProcessorEditor (SimpleAdditiveSynthAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    // GUI title is the plugin name only (no developer name, per user
    // request 2026-11-30; manufacturer metadata is unchanged).
    titleLabel.setText ("Simple Additive Synth", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);

    setupCombo (presetCombo, "Preset",
                { "Init", "Organ", "Flute", "Bell", "Bright Pad" });
    presetAttachment = std::make_unique<ComboBoxAttachment> (audioProcessor.apvts, "preset", presetCombo.box);

    setupCombo (voiceModeCombo, "Voice Mode", { "Poly", "Mono" });
    voiceModeAttachment = std::make_unique<ComboBoxAttachment> (audioProcessor.apvts, "voiceMode", voiceModeCombo.box);

    panicButton.setColour (juce::TextButton::buttonColourId, juce::Colours::darkred);
    panicButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    panicButton.onClick = [this] { audioProcessor.requestPanic(); };
    addAndMakeVisible (panicButton);

    // ---- Harmonic levels ----
    harmonicsLabel.setText ("Harmonics (sine levels)", juce::dontSendNotification);
    harmonicsLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    addAndMakeVisible (harmonicsLabel);

    for (int i = 0; i < numHarmonics; ++i)
    {
        setupVerticalSlider (harmSliders[i], "H" + juce::String (i + 1));
        harmAttachments[i] = std::make_unique<SliderAttachment> (audioProcessor.apvts,
                                                                 harmonicParamID (i),
                                                                 harmSliders[i].slider);
    }

    shapeLabel.setText ("Shape", juce::dontSendNotification);
    shapeLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (shapeLabel);

    const juce::String shapeNames[6] = { "Sine", "Saw", "Square", "Triangle", "Organ", "Clarinet" };
    const float* shapes[6] = { shapeSine, shapeSaw, shapeSquare, shapeTriangle, shapeOrgan, shapeClarinet };
    for (int i = 0; i < 6; ++i)
    {
        shapeButtons[i].setButtonText (shapeNames[i]);
        const float* shape = shapes[i];
        shapeButtons[i].onClick = [this, shape]
        {
            float levels[numHarmonics];
            for (int h = 0; h < numHarmonics; ++h)
                levels[h] = shape[h];
            applyShape (levels);
        };
        addAndMakeVisible (shapeButtons[i]);
    }

    // ---- 3-anchor ADSR ----
    adsrLabel.setText ("ADSR (3 anchors - harmonics in between are blended automatically)",
                       juce::dontSendNotification);
    adsrLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    addAndMakeVisible (adsrLabel);

    const juce::String anchorNames[3] = { "Low (H1)", "Mid (H4)", "High (H8)" };
    const juce::String stageNames[4] = { "Attack", "Decay", "Sustain", "Release" };
    const juce::String stageIDs[4] = { "Attack", "Decay", "Sustain", "Release" };

    for (int a = 0; a < 3; ++a)
    {
        anchorLabels[a].setText (anchorNames[a], juce::dontSendNotification);
        anchorLabels[a].setFont (juce::FontOptions (13.0f, juce::Font::bold));
        anchorLabels[a].setJustificationType (juce::Justification::centred);
        addAndMakeVisible (anchorLabels[a]);

        const juce::String prefix = envPrefix (a);
        for (int s = 0; s < 4; ++s)
        {
            setupVerticalSlider (envSliders[a][s], stageNames[s]);
            envAttachments[a][s] = std::make_unique<SliderAttachment> (audioProcessor.apvts,
                                                                       prefix + stageIDs[s],
                                                                       envSliders[a][s].slider);
        }
    }

    // ---- Bottom knobs ----
    setupKnob (velBrightKnob, "Vel Bright", " %");
    velBrightAttachment = std::make_unique<SliderAttachment> (audioProcessor.apvts, "velBright", velBrightKnob.slider);

    setupKnob (velSensKnob, "Vel Vol", " %");
    velSensAttachment = std::make_unique<SliderAttachment> (audioProcessor.apvts, "velSens", velSensKnob.slider);

    setupKnob (portaTimeKnob, "Porta Time", " s");
    portaTimeAttachment = std::make_unique<SliderAttachment> (audioProcessor.apvts, "portaTime", portaTimeKnob.slider);

    setupKnob (portaVelKnob, "Porta Vel", " %");
    portaVelAttachment = std::make_unique<SliderAttachment> (audioProcessor.apvts, "portaVel", portaVelKnob.slider);

    setupKnob (lfoRateKnob, "LFO Rate", " Hz");
    lfoRateAttachment = std::make_unique<SliderAttachment> (audioProcessor.apvts, "lfoRate", lfoRateKnob.slider);

    setupKnob (masterVolKnob, "Master Vol", " dB");
    masterVolAttachment = std::make_unique<SliderAttachment> (audioProcessor.apvts, "masterVol", masterVolKnob.slider);

    versionLabel.setText ("v" + juce::String (ProjectInfo::versionString), juce::dontSendNotification);
    versionLabel.setFont (juce::FontOptions (11.0f));
    versionLabel.setJustificationType (juce::Justification::bottomRight);
    versionLabel.setColour (juce::Label::textColourId, juce::Colours::grey);
    addAndMakeVisible (versionLabel);

    setSize (900, 660);
}

void SimpleAdditiveSynthAudioProcessorEditor::applyShape (const float (&levels)[numHarmonics])
{
    for (int i = 0; i < numHarmonics; ++i)
    {
        if (auto* param = audioProcessor.apvts.getParameter (harmonicParamID (i)))
            param->setValueNotifyingHost (param->convertTo0to1 (levels[i]));
    }
}

void SimpleAdditiveSynthAudioProcessorEditor::setupVerticalSlider (SliderWithLabel& item, const juce::String& name)
{
    item.slider.setSliderStyle (juce::Slider::LinearVertical);
    item.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 16);
    addAndMakeVisible (item.slider);

    item.label.setText (name, juce::dontSendNotification);
    item.label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (item.label);
}

void SimpleAdditiveSynthAudioProcessorEditor::setupKnob (SliderWithLabel& item, const juce::String& name,
                                                         const juce::String& suffix)
{
    item.label.setText (name, juce::dontSendNotification);
    item.label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (item.label);

    item.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    item.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 16);
    item.slider.setTextValueSuffix (suffix);
    addAndMakeVisible (item.slider);
}

void SimpleAdditiveSynthAudioProcessorEditor::setupCombo (ComboWithLabel& item, const juce::String& name,
                                                          const juce::StringArray& items)
{
    item.label.setText (name, juce::dontSendNotification);
    item.label.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (item.label);

    for (int i = 0; i < items.size(); ++i)
        item.box.addItem (items[i], i + 1);
    addAndMakeVisible (item.box);
}

//==============================================================================
void SimpleAdditiveSynthAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void SimpleAdditiveSynthAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16);

    titleLabel.setBounds (area.removeFromTop (28));
    area.removeFromTop (8);

    // Top row: Preset | Voice Mode | Panic
    auto topRow = area.removeFromTop (26);
    presetCombo.label.setBounds (topRow.removeFromLeft (55));
    presetCombo.box.setBounds (topRow.removeFromLeft (150));
    topRow.removeFromLeft (20);
    voiceModeCombo.label.setBounds (topRow.removeFromLeft (85));
    voiceModeCombo.box.setBounds (topRow.removeFromLeft (110));
    panicButton.setBounds (topRow.removeFromRight (190).withSizeKeepingCentre (190, 26));
    area.removeFromTop (14);

    // Harmonics: 8 level sliders on the left, shape buttons on the right.
    harmonicsLabel.setBounds (area.removeFromTop (20));
    area.removeFromTop (4);

    auto harmArea = area.removeFromTop (170);
    auto shapeArea = harmArea.removeFromRight (120);
    shapeLabel.setBounds (shapeArea.removeFromTop (20));
    for (int i = 0; i < 6; ++i)
    {
        shapeButtons[i].setBounds (shapeArea.removeFromTop (22).withSizeKeepingCentre (110, 20));
        shapeArea.removeFromTop (3);
    }

    const int harmWidth = harmArea.getWidth() / numHarmonics;
    for (int i = 0; i < numHarmonics; ++i)
    {
        auto column = harmArea.removeFromLeft (harmWidth);
        harmSliders[i].label.setBounds (column.removeFromTop (20));
        harmSliders[i].slider.setBounds (column.withSizeKeepingCentre (64, column.getHeight()));
    }
    area.removeFromTop (14);

    // Reserve the bottom knob row first so the ADSR block cannot overlap it.
    area.removeFromBottom (8);
    auto knobRow = area.removeFromBottom (110);
    area.removeFromBottom (12);

    // ADSR: three anchor groups side by side, 4 sliders each.
    adsrLabel.setBounds (area.removeFromTop (20));
    area.removeFromTop (4);

    const int groupWidth = area.getWidth() / 3;
    for (int a = 0; a < 3; ++a)
    {
        auto group = (a < 2) ? area.removeFromLeft (groupWidth) : area;
        anchorLabels[a].setBounds (group.removeFromTop (18));
        group.removeFromTop (2);

        const int columnWidth = group.getWidth() / 4;
        for (int s = 0; s < 4; ++s)
        {
            auto column = group.removeFromLeft (columnWidth);
            envSliders[a][s].label.setBounds (column.removeFromTop (18));
            envSliders[a][s].slider.setBounds (column.withSizeKeepingCentre (56, column.getHeight()));
        }
    }
    const int knobWidth = knobRow.getWidth() / 6;
    for (auto* item : { &velBrightKnob, &velSensKnob, &portaTimeKnob,
                        &portaVelKnob, &lfoRateKnob, &masterVolKnob })
    {
        auto column = knobRow.removeFromLeft (knobWidth);
        item->label.setBounds (column.removeFromTop (20));
        item->slider.setBounds (column.withSizeKeepingCentre (84, 88));
    }

    versionLabel.setBounds (getLocalBounds().reduced (8).removeFromBottom (18).removeFromRight (70));
}
