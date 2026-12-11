#pragma once

#include <JuceHeader.h>
#include "DSPConstants.h"

namespace ai_dsp
{
    /**
     * ITU-R BS.1770 K-Weighted Loudness Meter (Input & Output) + Smooth Auto-Gain
     * + Peak & Stereo Correlation metering for the UI.
     */
    class LoudnessMeter
    {
    public:
        void prepare(double sampleRate)
        {
            sr = std::max(8000.0, sampleRate);
            configureKWeighting(inK1, inK2);
            configureKWeighting(outK1, outK2);

            alphaLufs  = std::exp(-1.0 / (0.600 * sr)); // ~600 ms short-term window
            alphaGain  = std::exp(-1.0 / (0.350 * sr)); // smooth gain compensation
            alphaCorr  = std::exp(-1.0 / (0.150 * sr));
            reset();
        }

        void reset()
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                inK1[ch].reset();  inK2[ch].reset();
                outK1[ch].reset(); outK2[ch].reset();
            }
            inMeanSq = 1.0e-7;
            outMeanSq = 1.0e-7;
            smoothedGain = 1.0;
            corrLL = 1.0e-6; corrRR = 1.0e-6; corrLR = 1.0e-6;
            lufsIn.store(-60.0f);
            lufsOut.store(-60.0f);
            peakInDb.store(-60.0f);
            peakOutDb.store(-60.0f);
            correlation.store(1.0f);
        }

        void measureInput(const double* left, const double* right, int numSamples) noexcept
        {
            double pk = 0.0;
            for (int i = 0; i < numSamples; ++i)
            {
                const double kL = inK2[0].processSample(inK1[0].processSample(left[i]));
                const double kR = inK2[1].processSample(inK1[1].processSample(right[i]));
                inMeanSq = alphaLufs * inMeanSq + (1.0 - alphaLufs) * (kL * kL + kR * kR);
                pk = std::max(pk, std::max(std::abs(left[i]), std::abs(right[i])));
            }
            const float curLufs = (inMeanSq > 1.0e-11) ? static_cast<float>(-0.691 + 10.0 * std::log10(inMeanSq)) : -70.0f;
            lufsIn.store(curLufs, std::memory_order_relaxed);
            peakInDb.store(static_cast<float>(linearToDb(pk)), std::memory_order_relaxed);
        }

        void measureOutputAndCompensate(double* left, double* right, int numSamples, bool enableAutoGain) noexcept
        {
            double pk = 0.0;
            for (int i = 0; i < numSamples; ++i)
            {
                const double kL = outK2[0].processSample(outK1[0].processSample(left[i]));
                const double kR = outK2[1].processSample(outK1[1].processSample(right[i]));
                outMeanSq = alphaLufs * outMeanSq + (1.0 - alphaLufs) * (kL * kL + kR * kR);

                double targetGain = 1.0;
                if (enableAutoGain && inMeanSq > 1.0e-8 && outMeanSq > 1.0e-8)
                {
                    targetGain = juce::jlimit(0.5, 2.0, std::sqrt(inMeanSq / outMeanSq));
                }
                smoothedGain = alphaGain * smoothedGain + (1.0 - alphaGain) * targetGain;

                left[i]  *= smoothedGain;
                right[i] *= smoothedGain;

                pk = std::max(pk, std::max(std::abs(left[i]), std::abs(right[i])));

                corrLL = alphaCorr * corrLL + (1.0 - alphaCorr) * (left[i] * left[i]);
                corrRR = alphaCorr * corrRR + (1.0 - alphaCorr) * (right[i] * right[i]);
                corrLR = alphaCorr * corrLR + (1.0 - alphaCorr) * (left[i] * right[i]);
            }

            const double postMeanSq = outMeanSq * (smoothedGain * smoothedGain);
            const float curLufs = (postMeanSq > 1.0e-11) ? static_cast<float>(-0.691 + 10.0 * std::log10(postMeanSq)) : -70.0f;
            lufsOut.store(curLufs, std::memory_order_relaxed);
            peakOutDb.store(static_cast<float>(linearToDb(pk)), std::memory_order_relaxed);

            const float c = static_cast<float>(juce::jlimit(-1.0, 1.0, corrLR / (std::sqrt(std::max(corrLL * corrRR, 1.0e-18)) + 1.0e-12)));
            correlation.store(c, std::memory_order_relaxed);
        }

        float getLufsIn() const noexcept       { return lufsIn.load(std::memory_order_relaxed); }
        float getLufsOut() const noexcept      { return lufsOut.load(std::memory_order_relaxed); }
        float getPeakInDb() const noexcept     { return peakInDb.load(std::memory_order_relaxed); }
        float getPeakOutDb() const noexcept    { return peakOutDb.load(std::memory_order_relaxed); }
        float getCorrelation() const noexcept  { return correlation.load(std::memory_order_relaxed); }

    private:
        void configureKWeighting(juce::dsp::IIR::Filter<double> k1[2], juce::dsp::IIR::Filter<double> k2[2])
        {
            // Stage 1: High-Shelf +4 dB @ ~1682 Hz
            auto c1 = juce::dsp::IIR::Coefficients<double>::makeHighShelf(sr, 1681.97445, 0.707175, dbToLinear(4.0));
            // Stage 2: High-Pass RLB @ ~38.1 Hz
            auto c2 = juce::dsp::IIR::Coefficients<double>::makeHighPass(sr, 38.13547, 0.500327);
            for (int ch = 0; ch < 2; ++ch)
            {
                k1[ch].coefficients = c1;
                k2[ch].coefficients = c2;
            }
        }

        double sr = 48000.0;
        double alphaLufs = 0.999;
        double alphaGain = 0.999;
        double alphaCorr = 0.999;

        double inMeanSq = 1.0e-7, outMeanSq = 1.0e-7;
        double smoothedGain = 1.0;
        double corrLL = 1.0e-6, corrRR = 1.0e-6, corrLR = 1.0e-6;

        juce::dsp::IIR::Filter<double> inK1[2], inK2[2], outK1[2], outK2[2];

        std::atomic<float> lufsIn { -60.0f }, lufsOut { -60.0f };
        std::atomic<float> peakInDb { -60.0f }, peakOutDb { -60.0f };
        std::atomic<float> correlation { 1.0f };
    };
}
