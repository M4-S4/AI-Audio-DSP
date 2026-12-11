#pragma once

#include <JuceHeader.h>
#include "DSPConstants.h"

namespace ai_dsp
{
    /**
     * Stage 1: 4th-order Butterworth High-Pass Filter (24 dB/oct)
     * Removes DC offset and useless infrasonic rumble below 15-40 Hz (default 20 Hz).
     */
    class InfrasonicHPF
    {
    public:
        void prepare(double sampleRate, int /*maxBlockSize*/)
        {
            sr = std::max(8000.0, sampleRate);
            reset();
            updateCoefficients(cutoffHz);
        }

        void reset()
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                stage1[ch].reset();
                stage2[ch].reset();
            }
        }

        void setCutoff(double newCutoffHz)
        {
            const double clamped = juce::jlimit(10.0, 60.0, newCutoffHz);
            if (std::abs(clamped - cutoffHz) > 0.05)
            {
                cutoffHz = clamped;
                updateCoefficients(cutoffHz);
            }
        }

        void process(double* left, double* right, int numSamples) noexcept
        {
            for (int i = 0; i < numSamples; ++i)
            {
                left[i]  = stage2[0].processSample(stage1[0].processSample(left[i]));
                right[i] = stage2[1].processSample(stage1[1].processSample(right[i]));
            }
        }

    private:
        void updateCoefficients(double fc)
        {
            // 4th-order Butterworth Q values: 0.54119610 and 1.30656296
            auto c1 = juce::dsp::IIR::Coefficients<double>::makeHighPass(sr, fc, 0.54119610);
            auto c2 = juce::dsp::IIR::Coefficients<double>::makeHighPass(sr, fc, 1.30656296);
            for (int ch = 0; ch < 2; ++ch)
            {
                stage1[ch].coefficients = c1;
                stage2[ch].coefficients = c2;
            }
        }

        double sr = 48000.0;
        double cutoffHz = 20.0;
        juce::dsp::IIR::Filter<double> stage1[2];
        juce::dsp::IIR::Filter<double> stage2[2];
    };
}
