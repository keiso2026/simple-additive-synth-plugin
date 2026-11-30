#pragma once

#include <JuceHeader.h>

//==============================================================================
// SimpleADSR: a small linear ADSR that is safe to retune while a note sounds.
// (Same design as TrialSynth v1.1+ / Simple FM Synth, where it replaced
// juce::ADSR.)
//
// juce::ADSR derives its release rate from the *sustain* level, so lowering
// sustain while a note sounds can stretch the release tail almost forever.
// This class instead:
//  - derives the release rate from the envelope value at note-off, never
//    from sustain, so the tail is always bounded by the release time;
//  - recomputes that rate from the *current* envelope value if the release
//    time is changed mid-release;
//  - computes attack/decay steps per sample from the live parameters.
class SimpleADSR
{
public:
    struct Parameters
    {
        float attack = 0.05f, decay = 0.20f, sustain = 0.80f, release = 0.30f;
    };

    void setSampleRate (double newSampleRate) noexcept { sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0; }
    double getSampleRate() const noexcept { return sampleRate; }

    void setParameters (const Parameters& newParameters) noexcept
    {
        parameters = newParameters;
        if (state == State::release)
            releaseRate = computeReleaseRate();
    }

    const Parameters& getParameters() const noexcept { return parameters; }
    bool isActive() const noexcept { return state != State::idle; }
    float getCurrentValue() const noexcept { return envelopeVal; }
    void setCurrentValue (float value) noexcept { envelopeVal = juce::jlimit (0.0f, 1.0f, value); }

    void reset() noexcept
    {
        envelopeVal = 0.0f;
        releaseRate = 0.0f;
        state = State::idle;
    }

    void noteOn() noexcept
    {
        if (parameters.attack > 0.0f && envelopeVal < 1.0f)
        {
            state = State::attack;
        }
        else if (parameters.decay > 0.0f && parameters.sustain < 1.0f)
        {
            envelopeVal = 1.0f;
            state = State::decay;
        }
        else
        {
            envelopeVal = parameters.sustain;
            state = State::sustain;
        }
    }

    void noteOff() noexcept
    {
        if (state == State::idle)
            return;

        if (parameters.release > 0.0f && envelopeVal > 0.0f)
        {
            releaseRate = computeReleaseRate();
            state = State::release;
        }
        else
        {
            reset();
        }
    }

    float getNextSample() noexcept
    {
        switch (state)
        {
            case State::idle:
                return 0.0f;

            case State::attack:
            {
                envelopeVal += (float) (1.0 / (juce::jmax (0.001f, parameters.attack) * sampleRate));
                if (envelopeVal >= 1.0f)
                {
                    envelopeVal = 1.0f;
                    state = (parameters.decay > 0.0f && parameters.sustain < 1.0f) ? State::decay : State::sustain;
                }
                break;
            }

            case State::decay:
            {
                if (parameters.sustain >= 1.0f || parameters.decay <= 0.0f)
                {
                    envelopeVal = parameters.sustain;
                    state = State::sustain;
                    break;
                }
                envelopeVal -= (float) ((1.0f - parameters.sustain) / (parameters.decay * sampleRate));
                if (envelopeVal <= parameters.sustain)
                {
                    envelopeVal = parameters.sustain;
                    state = State::sustain;
                }
                break;
            }

            case State::sustain:
                envelopeVal = parameters.sustain;
                break;

            case State::release:
            {
                envelopeVal -= releaseRate;
                if (envelopeVal <= 0.0f)
                {
                    reset();
                    return 0.0f;
                }
                break;
            }
        }
        return envelopeVal;
    }

private:
    float computeReleaseRate() const noexcept
    {
        if (parameters.release <= 0.0f || envelopeVal <= 0.0f)
            return 0.0f;
        return (float) (envelopeVal / (parameters.release * sampleRate));
    }

    enum class State { idle, attack, decay, sustain, release };

    State state = State::idle;
    Parameters parameters;
    double sampleRate = 44100.0;
    float envelopeVal = 0.0f, releaseRate = 0.0f;
};

//==============================================================================
constexpr int numHarmonics = 8;

// Harmonic level parameter IDs, H1..H8.
inline const char* harmonicParamID (int harmonicIndex) // 0-based
{
    static const char* ids[numHarmonics] = { "harm1", "harm2", "harm3", "harm4",
                                             "harm5", "harm6", "harm7", "harm8" };
    return ids[juce::jlimit (0, numHarmonics - 1, harmonicIndex)];
}

// Envelope anchor prefixes: l = Low (H1), m = Mid (H4), h = High (H8).
inline const char* envPrefix (int anchorIndex) // 0=Low, 1=Mid, 2=High
{
    static const char* prefixes[3] = { "l", "m", "h" };
    return prefixes[juce::jlimit (0, 2, anchorIndex)];
}

// Blend the three anchor envelope outputs into the 8 per-harmonic envelope
// values (SPEC section 3: outputs are blended, not parameters).
// highEnv must already have the Vel Bright velocity scaling applied.
inline void blendHarmonicEnvelopes (float lowEnv, float midEnv, float highEnv,
                                    float (&out)[numHarmonics]) noexcept
{
    out[0] = lowEnv;
    out[1] = lowEnv * (2.0f / 3.0f) + midEnv * (1.0f / 3.0f);
    out[2] = lowEnv * (1.0f / 3.0f) + midEnv * (2.0f / 3.0f);
    out[3] = midEnv;
    out[4] = midEnv * 0.75f + highEnv * 0.25f;
    out[5] = midEnv * 0.50f + highEnv * 0.50f;
    out[6] = midEnv * 0.25f + highEnv * 0.75f;
    out[7] = highEnv;
}

// Anti-aliasing fade: 1.0 up to 45% of the sample rate, then a linear fade
// to 0 at Nyquist (50%), instead of generating an aliasing harmonic.
inline double antiAliasFade (double freq, double sampleRate) noexcept
{
    const double fadeStart = 0.45 * sampleRate;
    const double nyquist = 0.50 * sampleRate;
    if (freq <= fadeStart)
        return 1.0;
    if (freq >= nyquist)
        return 0.0;
    return (nyquist - freq) / (nyquist - fadeStart);
}

// Velocity -> volume level (Vel Vol knob): 0 % = fixed, 100 % = full.
inline double velocityToLevel (float velocity, float velSensPercent)
{
    const double amount = juce::jlimit (0.0, 1.0, (double) velSensPercent / 100.0);
    return (1.0 - amount) + amount * (double) velocity;
}

// Velocity -> High-anchor (brightness) factor (Vel Bright knob):
// 0 % = factor 1 always; 100 % = velocity 127 -> x1.0, velocity 1 -> ~x0.2.
inline double velocityToBrightFactor (float velocity, float velBrightPercent)
{
    const double amount = juce::jlimit (0.0, 1.0, (double) velBrightPercent / 100.0);
    const double velScale = 0.2 + 0.8 * (double) velocity;
    return (1.0 - amount) + amount * velScale;
}

// Portamento time modulated by velocity (Porta Vel knob, as in TrialSynth):
// 0 % = as-is; at 100 % velocity 127 -> x0, 64 -> x1, 1 -> x2.
inline double effectivePortaTime (double baseSeconds, float velocity, float portaVelPercent)
{
    const double amount = juce::jlimit (0.0, 1.0, (double) portaVelPercent / 100.0);
    const double factor = (1.0 - amount) + amount * 2.0 * (1.0 - (double) velocity);
    return juce::jmax (0.0, baseSeconds * factor);
}

// Pitch bend for this synth: +/-2 semitones.
inline double pitchBendSemitones (int wheelValue)
{
    return ((double) wheelValue - 8192.0) / 8192.0 * 2.0;
}

// Mod wheel (CC1) vibrato depth at full wheel: +/-50 cents.
constexpr double modWheelMaxDepthSemitones = 0.5;

//==============================================================================
class SimpleAdditiveSound final : public juce::SynthesiserSound
{
public:
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

//==============================================================================
// Shared with the voices so a panic can be told apart from a voice steal
// (see TrialSynth): panicAllNotesOff() bumps stopGeneration after stopping.
struct AdditiveVoiceSharedState
{
    std::atomic<int> stopGeneration { 0 };
};

//==============================================================================
// One additive voice: 8 sine harmonics, each with its own level and a
// blended envelope from the 3 anchors. Used in Poly mode via juce::Synthesiser.
class SimpleAdditiveVoice final : public juce::SynthesiserVoice
{
public:
    SimpleAdditiveVoice (juce::AudioProcessorValueTreeState& stateToUse,
                         AdditiveVoiceSharedState* sharedStateToUse)
        : apvts (stateToUse), sharedState (sharedStateToUse)
    {
    }

    bool canPlaySound (juce::SynthesiserSound* sound) override
    {
        return dynamic_cast<SimpleAdditiveSound*> (sound) != nullptr;
    }

    void startNote (int midiNoteNumber, float velocity,
                    juce::SynthesiserSound*, int currentPitchWheelPosition) override
    {
        noteNumber = midiNoteNumber;
        pitchWheel = currentPitchWheelPosition;

        for (int i = 0; i < numHarmonics; ++i)
            currentTargetLevels[i] = (double) *apvts.getRawParameterValue (harmonicParamID (i)) / 100.0;

        level = velocityToLevel (velocity, *apvts.getRawParameterValue ("velSens"));
        brightFactor = velocityToBrightFactor (velocity, *apvts.getRawParameterValue ("velBright"));
        tailOff = false;

        for (int a = 0; a < 3; ++a)
        {
            adsr[a].setSampleRate (getSampleRate());
            adsr[a].setParameters (getEnvParams (a));
        }

        // Click-free stealing (TrialSynth v1.3 behaviour): if this voice
        // was stopped to be stolen while still audible, resume all three
        // envelopes from their current values and keep all harmonic
        // phases running, so there is no step in the output.
        const bool softRetrigger = hasEnvAtStop
            && sharedState != nullptr
            && generationAtStop == sharedState->stopGeneration.load()
            && envAtStop[0] > 0.003f;

        if (softRetrigger)
        {
            for (int a = 0; a < 3; ++a)
            {
                adsr[a].setCurrentValue (envAtStop[a]);
                adsr[a].noteOn();
            }
        }
        else
        {
            for (int i = 0; i < numHarmonics; ++i)
            {
                phase[i] = 0.0;
                smoothedLevels[i] = currentTargetLevels[i];
            }
            lfoPhase = 0.0;
            smoothedLevel = level;
            for (int a = 0; a < 3; ++a)
            {
                adsr[a].reset();
                adsr[a].noteOn();
            }
        }

        hasEnvAtStop = false;
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff)
        {
            for (int a = 0; a < 3; ++a)
                adsr[a].noteOff();
            tailOff = true;
        }
        else
        {
            for (int a = 0; a < 3; ++a)
                envAtStop[a] = adsr[a].getCurrentValue();
            generationAtStop = sharedState != nullptr ? sharedState->stopGeneration.load() : -1;
            hasEnvAtStop = true;

            for (int a = 0; a < 3; ++a)
                adsr[a].reset();
            clearCurrentNote();
        }
    }

    void pitchWheelMoved (int newPitchWheelValue) override { pitchWheel = newPitchWheelValue; }

    void controllerMoved (int controllerNumber, int controllerValue) override
    {
        if (controllerNumber == 1)
            modWheel = (float) controllerValue / 127.0f;
    }

    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer,
                          int startSample, int numSamples) override
    {
        if (! isVoiceActive())
            return;

        for (int a = 0; a < 3; ++a)
            adsr[a].setParameters (getEnvParams (a));

        const double sampleRate = getSampleRate();
        const double baseFreq = juce::MidiMessage::getMidiNoteInHertz (noteNumber);

        for (int i = 0; i < numHarmonics; ++i)
            currentTargetLevels[i] = (double) *apvts.getRawParameterValue (harmonicParamID (i)) / 100.0;

        const double bendSemitones = pitchBendSemitones (pitchWheel);
        const double lfoRate = (double) *apvts.getRawParameterValue ("lfoRate");
        const double lfoPhaseDelta = juce::MathConstants<double>::twoPi * lfoRate / sampleRate;
        const bool lfoActive = modWheel > 0.0f;
        const double levelAlpha = 1.0 - std::exp (-1.0 / (0.004 * sampleRate));   // ~4 ms (velocity)
        const double harmAlpha  = 1.0 - std::exp (-1.0 / (0.010 * sampleRate));   // ~10 ms (harmonic levels)

        for (int i = 0; i < numSamples; ++i)
        {
            const float lowEnv  = adsr[0].getNextSample();
            const float midEnv  = adsr[1].getNextSample();
            const float highEnv = adsr[2].getNextSample() * (float) brightFactor;

            float harmEnv[numHarmonics];
            blendHarmonicEnvelopes (lowEnv, midEnv, highEnv, harmEnv);

            smoothedLevel += (level - smoothedLevel) * levelAlpha;

            double sumLevels = 0.0;
            for (int h = 0; h < numHarmonics; ++h)
            {
                smoothedLevels[h] += (currentTargetLevels[h] - smoothedLevels[h]) * harmAlpha;
                sumLevels += smoothedLevels[h];
            }
            const double normScale = 1.0 / juce::jmax (1.0, sumLevels);

            double pitchOffset = bendSemitones;
            if (lfoActive)
                pitchOffset += std::sin (lfoPhase) * (double) modWheel * modWheelMaxDepthSemitones;
            lfoPhase += lfoPhaseDelta;
            if (lfoPhase >= juce::MathConstants<double>::twoPi)
                lfoPhase -= juce::MathConstants<double>::twoPi;

            const double pitchFactor = std::exp2 (pitchOffset / 12.0);
            const double fundamental = baseFreq * pitchFactor;

            double sample = 0.0;
            for (int h = 0; h < numHarmonics; ++h)
            {
                const double freq = fundamental * (double) (h + 1);
                const double fade = antiAliasFade (freq, sampleRate);

                if (fade > 0.0 && smoothedLevels[h] > 0.0005)
                    sample += std::sin (phase[h]) * (double) harmEnv[h] * smoothedLevels[h] * fade;

                phase[h] += juce::MathConstants<double>::twoPi * freq / sampleRate;
                if (phase[h] >= juce::MathConstants<double>::twoPi)
                    phase[h] -= juce::MathConstants<double>::twoPi;
            }
            sample *= normScale * smoothedLevel * 0.8;

            for (int channel = 0; channel < outputBuffer.getNumChannels(); ++channel)
                outputBuffer.addSample (channel, startSample + i, (float) sample);

            if (tailOff && ! adsr[0].isActive() && ! adsr[1].isActive() && ! adsr[2].isActive())
            {
                clearCurrentNote();
                break;
            }
        }

        if (! adsr[0].isActive() && ! adsr[1].isActive() && ! adsr[2].isActive())
            clearCurrentNote();
    }

private:
    SimpleADSR::Parameters getEnvParams (int anchorIndex) const
    {
        const juce::String prefix = envPrefix (anchorIndex);
        SimpleADSR::Parameters params;
        params.attack  = *apvts.getRawParameterValue (prefix + "Attack");
        params.decay   = *apvts.getRawParameterValue (prefix + "Decay");
        params.sustain = *apvts.getRawParameterValue (prefix + "Sustain");
        params.release = *apvts.getRawParameterValue (prefix + "Release");
        return params;
    }

    juce::AudioProcessorValueTreeState& apvts;
    AdditiveVoiceSharedState* sharedState;
    SimpleADSR adsr[3];
    double phase[numHarmonics] = {};
    double currentTargetLevels[numHarmonics] = {};
    double smoothedLevels[numHarmonics] = {};
    int noteNumber = 69;
    double level = 0.0, smoothedLevel = 0.0, brightFactor = 1.0;
    bool tailOff = false;

    int pitchWheel = 8192;
    float modWheel = 0.0f;
    double lfoPhase = 0.0;

    float envAtStop[3] = {};
    int generationAtStop = -1;
    bool hasEnvAtStop = false;
};

//==============================================================================
class SimpleAdditiveSynthAudioProcessor final : public juce::AudioProcessor
{
public:
    SimpleAdditiveSynthAudioProcessor();
    ~SimpleAdditiveSynthAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void requestPanic() { panicRequested.store (true); }
    void panicAllNotesOff();

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    void setParameterValue (const char* parameterID, float plainValue);
    void applyPresetIfChanged();
    int lastPreset = -1;

    // ---- Mono mode engine (single voice, last-note priority) ----
    struct HeldNote { int note; float velocity; };

    void resetMonoState();
    void monoNoteOn (int midiNoteNumber, float velocity);
    void monoNoteOff (int midiNoteNumber);
    void startGlideTo (double targetPitch, float velocity);
    void renderMonoBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);

    SimpleADSR::Parameters getEnvParams (int anchorIndex) const;

    juce::Synthesiser synth;
    AdditiveVoiceSharedState voiceSharedState;
    std::atomic<bool> panicRequested { false };

    bool lastMonoMode = false;
    bool monoModeInitialised = false;
    float lastMasterGain = 1.0f;

    // Mono state (audio thread only)
    std::vector<HeldNote> monoHeldNotes;
    int monoPitchWheel = 8192;
    float monoModWheel = 0.0f;
    double monoLfoPhase = 0.0;
    SimpleADSR monoAdsr[3];
    double monoPhase[numHarmonics] = {};
    double monoSmoothedLevels[numHarmonics] = {};
    double monoPitch = 69.0;
    double glideStartPitch = 69.0, glideTargetPitch = 69.0;
    int glideTotalSamples = 0, glideElapsedSamples = 0;
    bool monoGliding = false;
    float monoLevel = 0.0f, monoTargetLevel = 0.0f;
    double monoBrightFactor = 1.0;
    bool monoSounding = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleAdditiveSynthAudioProcessor)
};
