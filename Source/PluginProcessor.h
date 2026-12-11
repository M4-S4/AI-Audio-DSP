#pragma once

#include <JuceHeader.h>
#include "DSP/DSPConstants.h"
#include "DSP/InfrasonicHPF.h"
#include "DSP/SpectralDeHarsh.h"
#include "DSP/MidContour.h"
#include "DSP/NonlinearAndPhaseStage.h"
#include "DSP/LoudnessMeter.h"
#include "DSP/AutoCalibrator.h"

class AIAudioDSPProcessor : public juce::AudioProcessor
{
public:
    AIAudioDSPProcessor();
    ~AIAudioDSPProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "AI-Audio-DSP"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override { return 5; }
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    const ai_dsp::SpectralDeHarsh& getSpectralStage() const { return spectralDeHarsh; }
    const ai_dsp::LoudnessMeter& getLoudnessMeter() const { return loudnessMeter; }
    const ai_dsp::NonlinearAndPhaseStage& getNonlinearStage() const { return nonlinearStage; }
    ai_dsp::AutoCalibrator& getAutoCalibrator() { return autoCalibrator; }

    void applyAutoCalibratedParams(const ai_dsp::AutoCalibrator::SuggestedParams& p);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void updateTotalLatency(bool use8x);

    juce::AudioProcessorValueTreeState apvts;

    // Pre-allocated float64 internal buffers (zero allocation in processBlock)
    juce::AudioBuffer<double> workBuffer;
    juce::AudioBuffer<double> dryAlignedBuffer;
    juce::dsp::DelayLine<double, juce::dsp::DelayLineInterpolationTypes::Linear> globalDryDelay;

    ai_dsp::InfrasonicHPF          infrasonicHPF;
    ai_dsp::SpectralDeHarsh        spectralDeHarsh;
    ai_dsp::MidContour             midContour;
    ai_dsp::NonlinearAndPhaseStage nonlinearStage;
    ai_dsp::LoudnessMeter          loudnessMeter;
    ai_dsp::AutoCalibrator         autoCalibrator;

    int currentPresetIndex = 0;
    int lastReportedLatency = 0;
    bool lastUse8x = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AIAudioDSPProcessor)
};
