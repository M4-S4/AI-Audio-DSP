#include "PluginProcessor.h"
#include "PluginEditor.h"

AIAudioDSPProcessor::AIAudioDSPProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input",  juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout AIAudioDSPProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("HPF_CUTOFF", 1), "Infrasonic HPF",
        juce::NormalisableRange<float>(10.0f, 60.0f, 0.5f), 20.0f, "Hz"));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("DEHARSH_AMOUNT", 1), "Spectral De-Harsh",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.45f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("DEHARSH_SENS", 1), "Bark Sensitivity",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.50f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("TRANSIENT_PROT", 1), "Transient Protection",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.75f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("MID_CONTOUR", 1), "Mid Contour",
        juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), -0.15f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("LF_PUSHPULL", 1), "LF Push-Pull",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.35f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("SUB_CROSSOVER", 1), "Sub Crossover",
        juce::NormalisableRange<float>(60.0f, 180.0f, 1.0f), 100.0f, "Hz"));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("TUBE_DRIVE", 1), "Triode Drive",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.30f));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("TUBE_MODEL", 1), "Triode Model",
        juce::StringArray{ "300B", "12AU7", "12AX7", "6SN7" }, 0));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("OVERSAMPLING", 1), "Oversampling",
        juce::StringArray{ "4x OS", "8x OS" }, 1));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("MIX", 1), "Dry/Wet Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("AUTO_GAIN", 1), "Auto LUFS Gain", true));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("DELTA_LISTEN", 1), "Delta Residual Listen", false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("BYPASS", 1), "Bypass", false));

    return { params.begin(), params.end() };
}

void AIAudioDSPProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    workBuffer.setSize(2, samplesPerBlock, false, true, true);
    dryAlignedBuffer.setSize(2, samplesPerBlock, false, true, true);

    infrasonicHPF.prepare(sampleRate, samplesPerBlock);
    spectralDeHarsh.prepare(sampleRate);
    midContour.prepare(sampleRate);
    nonlinearStage.prepare(sampleRate, samplesPerBlock);
    loudnessMeter.prepare(sampleRate);
    autoCalibrator.prepare(sampleRate);

    globalDryDelay.prepare({ sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2 });
    const int maxPossibleLat = spectralDeHarsh.getLatencySamples() + nonlinearStage.getLatencySamples(true) + 64;
    globalDryDelay.setMaximumDelayInSamples(maxPossibleLat);
    globalDryDelay.reset();

    const bool use8x = apvts.getRawParameterValue("OVERSAMPLING")->load() > 0.5f;
    updateTotalLatency(use8x);
}

void AIAudioDSPProcessor::releaseResources()
{
    infrasonicHPF.reset();
    spectralDeHarsh.reset();
    midContour.reset();
    nonlinearStage.reset();
    loudnessMeter.reset();
    globalDryDelay.reset();
}

void AIAudioDSPProcessor::updateTotalLatency(bool use8x)
{
    const int totalLat = spectralDeHarsh.getLatencySamples() + nonlinearStage.getLatencySamples(use8x);
    if (totalLat != lastReportedLatency)
    {
        lastReportedLatency = totalLat;
        globalDryDelay.setDelay(static_cast<double>(totalLat));
        setLatencySamples(totalLat);
    }
    lastUse8x = use8x;
}

bool AIAudioDSPProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    return (mainIn == juce::AudioChannelSet::stereo() && mainOut == juce::AudioChannelSet::stereo());
}

void AIAudioDSPProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples == 0 || buffer.getNumChannels() < 2)
        return;

    // Safeguard against unexpected host block size increases
    if (numSamples > workBuffer.getNumSamples())
    {
        workBuffer.setSize(2, numSamples, false, false, true);
        dryAlignedBuffer.setSize(2, numSamples, false, false, true);
    }

    // Read atomic parameters
    const float hpfCutoff    = apvts.getRawParameterValue("HPF_CUTOFF")->load();
    const float deharshAmt   = apvts.getRawParameterValue("DEHARSH_AMOUNT")->load();
    const float deharshSens  = apvts.getRawParameterValue("DEHARSH_SENS")->load();
    const float transProt    = apvts.getRawParameterValue("TRANSIENT_PROT")->load();
    const float midAmt       = apvts.getRawParameterValue("MID_CONTOUR")->load();
    const float lfAmt        = apvts.getRawParameterValue("LF_PUSHPULL")->load();
    const float subXover     = apvts.getRawParameterValue("SUB_CROSSOVER")->load();
    const float tubeAmt      = apvts.getRawParameterValue("TUBE_DRIVE")->load();
    const int   tubeModel    = static_cast<int>(apvts.getRawParameterValue("TUBE_MODEL")->load());
    const bool  use8x        = apvts.getRawParameterValue("OVERSAMPLING")->load() > 0.5f;
    const float mix          = apvts.getRawParameterValue("MIX")->load();
    const bool  autoGain     = apvts.getRawParameterValue("AUTO_GAIN")->load() > 0.5f;
    const bool  deltaListen  = apvts.getRawParameterValue("DELTA_LISTEN")->load() > 0.5f;
    const bool  bypassed     = apvts.getRawParameterValue("BYPASS")->load() > 0.5f;

    if (use8x != lastUse8x)
        updateTotalLatency(use8x);

    const float* inL = buffer.getReadPointer(0);
    const float* inR = buffer.getReadPointer(1);
    double* wL = workBuffer.getWritePointer(0);
    double* wR = workBuffer.getWritePointer(1);
    double* dL = dryAlignedBuffer.getWritePointer(0);
    double* dR = dryAlignedBuffer.getWritePointer(1);

    // Promote to float64 and push into latency-compensated Dry delay line
    for (int i = 0; i < numSamples; ++i)
    {
        const double sL = static_cast<double>(inL[i]);
        const double sR = static_cast<double>(inR[i]);
        wL[i] = sL;
        wR[i] = sR;

        globalDryDelay.pushSample(0, sL);
        globalDryDelay.pushSample(1, sR);
        dL[i] = globalDryDelay.popSample(0);
        dR[i] = globalDryDelay.popSample(1);
    }

    // Feed Input Loudness Meter & Auto-Calibrator (Learn mode)
    loudnessMeter.measureInput(dL, dR, numSamples);
    autoCalibrator.feed(wL, wR, numSamples);

    // Stage 1: Infrasonic High-Pass Filter (20 Hz, 24 dB/oct)
    infrasonicHPF.setCutoff(static_cast<double>(hpfCutoff));
    infrasonicHPF.process(wL, wR, numSamples);

    // Stage 2: Bark-Band Adaptive Spectral Attenuator (STFT)
    spectralDeHarsh.process(wL, wR, numSamples, deharshAmt, deharshSens, transProt, deltaListen);

    if (!deltaListen)
    {
        // Stage 3: Bipolar Mid-Band Processor
        midContour.process(wL, wR, numSamples, midAmt);

        // Stages 4 & 5: LF Push-Pull + Asymmetric Triode (4x/8x OS residual) + Mid/Side Stabilizer
        nonlinearStage.process(wL, wR, numSamples, lfAmt, subXover, tubeAmt, tubeModel, use8x);

        // Stage 6: K-Weighted Loudness Auto-Gain
        loudnessMeter.measureOutputAndCompensate(wL, wR, numSamples, autoGain);
    }

    // Write back to host buffer (sample-accurate Bypass or Dry/Wet Mix + -0.1 dBFS safety ceiling)
    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getWritePointer(1);
    constexpr double ceiling = 0.9885530946569389; // -0.1 dBFS

    for (int i = 0; i < numSamples; ++i)
    {
        double finalL = 0.0;
        double finalR = 0.0;

        if (bypassed)
        {
            finalL = dL[i];
            finalR = dR[i];
        }
        else if (deltaListen)
        {
            finalL = wL[i];
            finalR = wR[i];
        }
        else
        {
            finalL = (1.0 - mix) * dL[i] + mix * wL[i];
            finalR = (1.0 - mix) * dR[i] + mix * wR[i];
        }

        // Transparent soft safety ceiling only above -0.1 dBFS
        if (std::abs(finalL) > ceiling) finalL = std::copysign(ceiling, finalL);
        if (std::abs(finalR) > ceiling) finalR = std::copysign(ceiling, finalR);

        outL[i] = static_cast<float>(finalL);
        outR[i] = static_cast<float>(finalR);
    }
}

void AIAudioDSPProcessor::applyAutoCalibratedParams(const ai_dsp::AutoCalibrator::SuggestedParams& p)
{
    auto setParam = [this](const juce::String& id, float value)
    {
        if (auto* param = apvts.getParameter(id))
            param->setValueNotifyingHost(param->convertTo0to1(value));
    };

    setParam("DEHARSH_AMOUNT", p.spectralDeHarsh);
    setParam("MID_CONTOUR",    p.midContour);
    setParam("LF_PUSHPULL",    p.lfPushPull);
    setParam("TUBE_DRIVE",     p.tubeDrive);
    setParam("TUBE_MODEL",     static_cast<float>(p.tubeModel));
}

const juce::String AIAudioDSPProcessor::getProgramName(int index)
{
    switch (index)
    {
        case 0: return "AI Restoration — Balanced";
        case 1: return "AI Vocal Polish (Gentle)";
        case 2: return "Warm Analog Glue (300B)";
        case 3: return "Dense Mix De-Harsh (12AU7)";
        case 4: return "Sub & Phase Focus (6SN7)";
        default: return "AI Restoration — Balanced";
    }
}

void AIAudioDSPProcessor::setCurrentProgram(int index)
{
    currentPresetIndex = juce::jlimit(0, 4, index);
    ai_dsp::AutoCalibrator::SuggestedParams p;
    switch (currentPresetIndex)
    {
        case 0: p = { 0.45f, -0.15f, 0.35f, 0.30f, 0 }; break; // Balanced 300B
        case 1: p = { 0.30f, -0.10f, 0.25f, 0.22f, 0 }; break; // Vocal Polish
        case 2: p = { 0.40f, -0.35f, 0.45f, 0.45f, 0 }; break; // Warm Analog Glue
        case 3: p = { 0.65f,  0.20f, 0.40f, 0.25f, 1 }; break; // Dense Mix De-Harsh
        case 4: p = { 0.35f,  0.00f, 0.60f, 0.35f, 3 }; break; // Sub & Phase Focus
        default: break;
    }
    applyAutoCalibratedParams(p);
}

void AIAudioDSPProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void AIAudioDSPProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessorEditor* AIAudioDSPProcessor::createEditor()
{
    return new AIAudioDSPEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AIAudioDSPProcessor();
}
