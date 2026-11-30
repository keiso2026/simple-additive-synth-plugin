#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
SimpleAdditiveSynthAudioProcessor::SimpleAdditiveSynthAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    synth.addSound (new SimpleAdditiveSound());

    // 16 voices of polyphony (Poly mode).
    for (int i = 0; i < 16; ++i)
        synth.addVoice (new SimpleAdditiveVoice (apvts, &voiceSharedState));
}

juce::AudioProcessorValueTreeState::ParameterLayout SimpleAdditiveSynthAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto envRange = juce::NormalisableRange<float> (0.001f, 5.0f, 0.0005f, 0.5f);
    auto relRange = juce::NormalisableRange<float> (0.01f, 5.0f, 0.0005f, 0.5f);
    auto sustainRange = juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f);
    auto percentRange = juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f);

    // ---- Harmonic levels H1..H8 (Init = Sine shape: H1 only) ----
    const float defaultLevels[numHarmonics] = { 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    for (int i = 0; i < numHarmonics; ++i)
    {
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { harmonicParamID (i), 1 },
            "Harmonic " + juce::String (i + 1) + " Level",
            percentRange, defaultLevels[i]));
    }

    // ---- 3-anchor ADSR: Low (H1) / Mid (H4) / High (H8) ----
    // Defaults are the plain organ-like Init envelope for all three anchors.
    struct AnchorDefault { const char* prefix; const char* name; };
    for (const auto anchor : { AnchorDefault { "l", "Low" }, AnchorDefault { "m", "Mid" }, AnchorDefault { "h", "High" } })
    {
        const juce::String p = anchor.prefix;
        const juce::String n = anchor.name;
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p + "Attack", 1 }, n + " Attack", envRange, 0.005f));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p + "Decay", 1 }, n + " Decay", envRange, 0.30f));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p + "Sustain", 1 }, n + " Sustain", sustainRange, 0.80f));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p + "Release", 1 }, n + " Release", relRange, 0.50f));
    }

    // ---- Playing helpers / master ----
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "velBright", 1 }, "Velocity Brightness", percentRange, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "velSens", 1 }, "Velocity Volume", percentRange, 100.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterVol", 1 }, "Master Volume",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "voiceMode", 1 }, "Voice Mode",
        juce::StringArray { "Poly", "Mono" }, 0));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "portaTime", 1 }, "Portamento Time",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f, 0.5f), 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "portaVel", 1 }, "Portamento Velocity", percentRange, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "lfoRate", 1 }, "LFO Rate",
        juce::NormalisableRange<float> (1.0f, 10.0f, 0.01f, 0.5f), 5.0f));

    // ---- Preset (applies harmonic levels + envelopes when changed) ----
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "preset", 1 }, "Preset",
        juce::StringArray { "Init", "Organ", "Flute", "Bell", "Bright Pad" }, 0));

    return { params.begin(), params.end() };
}

SimpleADSR::Parameters SimpleAdditiveSynthAudioProcessor::getEnvParams (int anchorIndex) const
{
    const juce::String prefix = envPrefix (anchorIndex);
    SimpleADSR::Parameters params;
    params.attack  = *apvts.getRawParameterValue (prefix + "Attack");
    params.decay   = *apvts.getRawParameterValue (prefix + "Decay");
    params.sustain = *apvts.getRawParameterValue (prefix + "Sustain");
    params.release = *apvts.getRawParameterValue (prefix + "Release");
    return params;
}

//==============================================================================
// Presets. A preset sets the harmonic levels, the three anchor envelopes and
// Vel Bright only; Master Volume, Voice Mode, portamento, Vel Vol and LFO
// Rate are left alone. Applied only when the Preset choice actually changes
// (never on state load), following the Simple Haas "Mode" pattern.
void SimpleAdditiveSynthAudioProcessor::setParameterValue (const char* parameterID, float plainValue)
{
    if (auto* param = apvts.getParameter (parameterID))
        param->setValueNotifyingHost (param->convertTo0to1 (plainValue));
}

void SimpleAdditiveSynthAudioProcessor::applyPresetIfChanged()
{
    const int preset = (int) *apvts.getRawParameterValue ("preset");
    if (lastPreset < 0) { lastPreset = preset; return; }
    if (preset == lastPreset) return;
    lastPreset = preset;

    struct PresetValues
    {
        float levels[numHarmonics];
        float low[4], mid[4], high[4]; // A, D, S, R
        float velBright;
    };

    static const PresetValues presets[] = {
        // Init: Sine shape, plain organ-like envelope on all anchors
        { { 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
          { 0.005f, 0.30f, 0.80f, 0.50f }, { 0.005f, 0.30f, 0.80f, 0.50f }, { 0.005f, 0.30f, 0.80f, 0.50f },
          0.0f },
        // Organ: Organ shape, fast attack, full sustain, short release everywhere
        { { 100.0f, 100.0f, 100.0f, 60.0f, 40.0f, 30.0f, 20.0f, 15.0f },
          { 0.005f, 0.10f, 1.00f, 0.10f }, { 0.005f, 0.10f, 1.00f, 0.10f }, { 0.005f, 0.10f, 1.00f, 0.10f },
          0.0f },
        // Flute: H1 strong + a little H2/H3, slow attack, high sustain
        { { 100.0f, 35.0f, 18.0f, 5.0f, 0.0f, 0.0f, 0.0f, 0.0f },
          { 0.12f, 0.30f, 0.85f, 0.40f }, { 0.18f, 0.30f, 0.70f, 0.40f }, { 0.005f, 0.20f, 0.50f, 0.30f },
          0.0f },
        // Bell: H1/H5/H8 strong, High decays in ~0.3 s, Low rings long, no sustain
        { { 100.0f, 25.0f, 0.0f, 15.0f, 60.0f, 0.0f, 20.0f, 45.0f },
          { 0.002f, 3.00f, 0.00f, 1.50f }, { 0.002f, 1.20f, 0.00f, 0.80f }, { 0.002f, 0.30f, 0.00f, 0.30f },
          50.0f },
        // Bright Pad: Saw-ish shape, Mid/High attack slowly, long release
        { { 100.0f, 50.0f, 33.0f, 25.0f, 20.0f, 17.0f, 14.0f, 13.0f },
          { 0.80f, 1.00f, 0.80f, 1.80f }, { 1.50f, 1.00f, 0.70f, 2.00f }, { 2.50f, 1.20f, 0.60f, 2.50f },
          30.0f },
    };

    const auto& v = presets[juce::jlimit (0, 4, preset)];

    for (int i = 0; i < numHarmonics; ++i)
        setParameterValue (harmonicParamID (i), v.levels[i]);

    const float* envs[3] = { v.low, v.mid, v.high };
    for (int a = 0; a < 3; ++a)
    {
        const juce::String prefix = envPrefix (a);
        setParameterValue ((prefix + "Attack").toRawUTF8(), envs[a][0]);
        setParameterValue ((prefix + "Decay").toRawUTF8(), envs[a][1]);
        setParameterValue ((prefix + "Sustain").toRawUTF8(), envs[a][2]);
        setParameterValue ((prefix + "Release").toRawUTF8(), envs[a][3]);
    }

    setParameterValue ("velBright", v.velBright);
}

//==============================================================================
void SimpleAdditiveSynthAudioProcessor::prepareToPlay (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    for (int a = 0; a < 3; ++a)
        monoAdsr[a].setSampleRate (sampleRate);
    resetMonoState();
    lastPreset = -1;
    lastMasterGain = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("masterVol")->load());
}

void SimpleAdditiveSynthAudioProcessor::releaseResources() {}

bool SimpleAdditiveSynthAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& output = layouts.getMainOutputChannelSet();
    return output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo();
}

void SimpleAdditiveSynthAudioProcessor::panicAllNotesOff()
{
    for (int channel = 1; channel <= 16; ++channel)
        synth.allNotesOff (channel, false);

    // Invalidate the voices' saved envelope values, so the next note after
    // a panic starts cleanly instead of click-free-retriggering from a
    // stale value.
    voiceSharedState.stopGeneration++;

    resetMonoState();
}

//==============================================================================
// Mono mode
//==============================================================================
void SimpleAdditiveSynthAudioProcessor::resetMonoState()
{
    monoHeldNotes.clear();
    for (int a = 0; a < 3; ++a)
        monoAdsr[a].reset();
    for (int i = 0; i < numHarmonics; ++i)
        monoPhase[i] = 0.0;
    monoGliding = false;
    glideTotalSamples = 0;
    glideElapsedSamples = 0;
    monoLevel = 0.0f;
    monoTargetLevel = 0.0f;
    monoSounding = false;
    monoLfoPhase = 0.0;
}

void SimpleAdditiveSynthAudioProcessor::startGlideTo (double targetPitch, float velocity)
{
    const float portaTime = *apvts.getRawParameterValue ("portaTime");
    const float portaVel = *apvts.getRawParameterValue ("portaVel");
    const double glideSeconds = effectivePortaTime ((double) portaTime, velocity, portaVel);

    if (glideSeconds <= 0.0005 || getSampleRate() <= 0.0)
    {
        monoPitch = targetPitch;
        glideTargetPitch = targetPitch;
        monoGliding = false;
        return;
    }

    glideStartPitch = monoPitch;
    glideTargetPitch = targetPitch;
    glideTotalSamples = juce::jmax (1, (int) std::round (glideSeconds * getSampleRate()));
    glideElapsedSamples = 0;
    monoGliding = true;
}

void SimpleAdditiveSynthAudioProcessor::monoNoteOn (int midiNoteNumber, float velocity)
{
    const bool wasHeld = ! monoHeldNotes.empty();

    monoHeldNotes.erase (std::remove_if (monoHeldNotes.begin(), monoHeldNotes.end(),
                                         [midiNoteNumber] (const HeldNote& held) { return held.note == midiNoteNumber; }),
                         monoHeldNotes.end());
    monoHeldNotes.push_back ({ midiNoteNumber, velocity });

    if (! wasHeld)
    {
        monoPitch = (double) midiNoteNumber;
        glideTargetPitch = monoPitch;
        monoGliding = false;
        monoTargetLevel = (float) velocityToLevel (velocity, *apvts.getRawParameterValue ("velSens"));
        monoBrightFactor = velocityToBrightFactor (velocity, *apvts.getRawParameterValue ("velBright"));

        for (int a = 0; a < 3; ++a)
        {
            monoAdsr[a].setSampleRate (getSampleRate());
            monoAdsr[a].setParameters (getEnvParams (a));
        }

        if (monoAdsr[0].isActive() || monoAdsr[1].isActive() || monoAdsr[2].isActive())
        {
            // Release tail still sounding: attack again from the current
            // envelope values with phases kept running (no click).
            for (int a = 0; a < 3; ++a)
                monoAdsr[a].noteOn();
        }
        else
        {
            for (int i = 0; i < numHarmonics; ++i)
            {
                monoPhase[i] = 0.0;
                monoSmoothedLevels[i] = (double) *apvts.getRawParameterValue (harmonicParamID (i)) / 100.0;
            }
            monoLfoPhase = 0.0;
            monoLevel = monoTargetLevel;
            for (int a = 0; a < 3; ++a)
            {
                monoAdsr[a].reset();
                monoAdsr[a].noteOn();
            }
        }

        monoSounding = true;
    }
    else
    {
        // Legato: glide only; envelopes are not retriggered.
        startGlideTo ((double) midiNoteNumber, velocity);
        monoSounding = true;
    }
}

void SimpleAdditiveSynthAudioProcessor::monoNoteOff (int midiNoteNumber)
{
    const bool wasSounding = ! monoHeldNotes.empty() && monoHeldNotes.back().note == midiNoteNumber;

    monoHeldNotes.erase (std::remove_if (monoHeldNotes.begin(), monoHeldNotes.end(),
                                         [midiNoteNumber] (const HeldNote& held) { return held.note == midiNoteNumber; }),
                         monoHeldNotes.end());

    if (! wasSounding)
        return;

    if (! monoHeldNotes.empty())
    {
        const auto back = monoHeldNotes.back();
        startGlideTo ((double) back.note, back.velocity);
    }
    else
    {
        for (int a = 0; a < 3; ++a)
            monoAdsr[a].noteOff();
    }
}

void SimpleAdditiveSynthAudioProcessor::renderMonoBlock (juce::AudioBuffer<float>& buffer,
                                                         juce::MidiBuffer& midiMessages)
{
    const int numSamples = buffer.getNumSamples();
    const double sampleRate = getSampleRate();

    for (int a = 0; a < 3; ++a)
    {
        monoAdsr[a].setSampleRate (sampleRate);
        monoAdsr[a].setParameters (getEnvParams (a));
    }

    double targetLevels[numHarmonics];
    for (int i = 0; i < numHarmonics; ++i)
        targetLevels[i] = (double) *apvts.getRawParameterValue (harmonicParamID (i)) / 100.0;

    const double levelAlpha = 1.0 - std::exp (-1.0 / (0.004 * sampleRate));
    const double harmAlpha  = 1.0 - std::exp (-1.0 / (0.010 * sampleRate));

    int currentSample = 0;

    auto renderSegment = [&] (int fromSample, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            if (monoGliding)
            {
                ++glideElapsedSamples;
                if (glideElapsedSamples >= glideTotalSamples)
                {
                    monoPitch = glideTargetPitch;
                    monoGliding = false;
                }
                else
                {
                    const double t = (double) glideElapsedSamples / (double) glideTotalSamples;
                    monoPitch = glideStartPitch + (glideTargetPitch - glideStartPitch) * t;
                }
            }

            const float lowEnv  = monoSounding ? monoAdsr[0].getNextSample() : 0.0f;
            const float midEnv  = monoSounding ? monoAdsr[1].getNextSample() : 0.0f;
            const float highEnv = monoSounding ? monoAdsr[2].getNextSample() * (float) monoBrightFactor : 0.0f;

            if (! monoAdsr[0].isActive() && ! monoAdsr[1].isActive() && ! monoAdsr[2].isActive())
                monoSounding = false;

            float harmEnv[numHarmonics];
            blendHarmonicEnvelopes (lowEnv, midEnv, highEnv, harmEnv);

            monoLevel += (float) (((double) monoTargetLevel - (double) monoLevel) * levelAlpha);

            double sumLevels = 0.0;
            for (int h = 0; h < numHarmonics; ++h)
            {
                monoSmoothedLevels[h] += (targetLevels[h] - monoSmoothedLevels[h]) * harmAlpha;
                sumLevels += monoSmoothedLevels[h];
            }
            const double normScale = 1.0 / juce::jmax (1.0, sumLevels);

            double pitchOffset = pitchBendSemitones (monoPitchWheel);
            if (monoModWheel > 0.0f)
                pitchOffset += std::sin (monoLfoPhase) * (double) monoModWheel * modWheelMaxDepthSemitones;

            monoLfoPhase += juce::MathConstants<double>::twoPi
                            * (double) *apvts.getRawParameterValue ("lfoRate") / sampleRate;
            if (monoLfoPhase >= juce::MathConstants<double>::twoPi)
                monoLfoPhase -= juce::MathConstants<double>::twoPi;

            const double fundamental = 440.0 * std::pow (2.0, (monoPitch + pitchOffset - 69.0) / 12.0);

            double sample = 0.0;
            for (int h = 0; h < numHarmonics; ++h)
            {
                const double freq = fundamental * (double) (h + 1);
                const double fade = antiAliasFade (freq, sampleRate);

                if (fade > 0.0 && monoSmoothedLevels[h] > 0.0005)
                    sample += std::sin (monoPhase[h]) * (double) harmEnv[h] * monoSmoothedLevels[h] * fade;

                monoPhase[h] += juce::MathConstants<double>::twoPi * freq / sampleRate;
                if (monoPhase[h] >= juce::MathConstants<double>::twoPi)
                    monoPhase[h] -= juce::MathConstants<double>::twoPi;
            }
            const float outSample = (float) (sample * normScale * (double) monoLevel * 0.8);

            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                buffer.addSample (channel, fromSample + i, outSample);
        }
    };

    for (const auto metadata : midiMessages)
    {
        const auto message = metadata.getMessage();
        const int eventSample = juce::jlimit (0, numSamples, metadata.samplePosition);

        if (eventSample > currentSample)
        {
            renderSegment (currentSample, eventSample - currentSample);
            currentSample = eventSample;
        }

        if (message.isNoteOn())
            monoNoteOn (message.getNoteNumber(), message.getFloatVelocity());
        else if (message.isNoteOff())
            monoNoteOff (message.getNoteNumber());
        else if (message.isPitchWheel())
            monoPitchWheel = message.getPitchWheelValue();
        else if (message.isController() && message.getControllerNumber() == 1)
            monoModWheel = (float) message.getControllerValue() / 127.0f;
        else if (message.isAllNotesOff() || message.isAllSoundOff())
            resetMonoState();
    }

    if (currentSample < numSamples)
        renderSegment (currentSample, numSamples - currentSample);
}

//==============================================================================
void SimpleAdditiveSynthAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                                      juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    applyPresetIfChanged();

    const bool monoMode = (int) *apvts.getRawParameterValue ("voiceMode") == 1;

    if (! monoModeInitialised || monoMode != lastMonoMode)
    {
        panicAllNotesOff();
        monoModeInitialised = true;
        lastMonoMode = monoMode;
    }

    if (panicRequested.exchange (false))
        panicAllNotesOff();

    for (const auto metadata : midiMessages)
    {
        const auto message = metadata.getMessage();
        if (message.isController()
            && (message.getControllerNumber() == 120 || message.getControllerNumber() == 123))
        {
            panicAllNotesOff();
        }
    }

    buffer.clear();

    if (monoMode)
        renderMonoBlock (buffer, midiMessages);
    else
        synth.renderNextBlock (buffer, midiMessages, 0, buffer.getNumSamples());

    // Master volume, ramped over the block so knob moves do not click.
    const float targetGain = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("masterVol")->load());
    buffer.applyGainRamp (0, buffer.getNumSamples(), lastMasterGain, targetGain);
    lastMasterGain = targetGain;
}

//==============================================================================
juce::AudioProcessorEditor* SimpleAdditiveSynthAudioProcessor::createEditor()
{
    return new SimpleAdditiveSynthAudioProcessorEditor (*this);
}

void SimpleAdditiveSynthAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto state = apvts.copyState().createXml())
        copyXmlToBinary (*state, destData);
}

void SimpleAdditiveSynthAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));

    // A loaded state must not be overwritten by its own Preset value.
    lastPreset = -1;
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SimpleAdditiveSynthAudioProcessor();
}
