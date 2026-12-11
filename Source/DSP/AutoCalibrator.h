#pragma once

#include <JuceHeader.h>
#include <atomic>
#include "DSPConstants.h"

namespace ai_dsp
{
    /**
     * Real-time Auto-Calibrate ("Learn") Engine:
     * Accumulates 4 seconds of audio metrics lock-free on the audio thread
     * (HF harshness ratio, Sub Side/Mid ratio, Loudness) and computes
     * balanced starting parameters for the UI thread to apply.
     */
    class AutoCalibrator
    {
    public:
        struct SuggestedParams
        {
            float spectralDeHarsh = 0.45f;
            float midContour      = -0.15f;
            float lfPushPull      = 0.35f;
            float tubeDrive       = 0.30f;
            int   tubeModel       = 0; // 300B
        };

        void prepare(double sampleRate)
        {
            sr = std::max(8000.0, sampleRate);
            targetSamples = static_cast<int>(4.0 * sr);

            auto cSub = juce::dsp::IIR::Coefficients<double>::makeLowPass(sr, 100.0, 0.7071);
            auto cHf  = juce::dsp::IIR::Coefficients<double>::makeBandPass(sr, 7500.0, 0.9);
            auto cMid = juce::dsp::IIR::Coefficients<double>::makeBandPass(sr, 1200.0, 0.7);
            for (int ch = 0; ch < 2; ++ch)
            {
                subLp[ch].coefficients = cSub;
                hfBp[ch].coefficients  = cHf;
                midBp[ch].coefficients = cMid;
            }
            cancel();
        }

        void startLearning()
        {
            samplesCollected = 0;
            sumSubM = sumSubS = sumHf = sumMid = sumFull = 0.0;
            readyToApply.store(false, std::memory_order_release);
            learning.store(true, std::memory_order_release);
        }

        void cancel()
        {
            learning.store(false, std::memory_order_release);
            readyToApply.store(false, std::memory_order_release);
        }

        bool isLearning() const noexcept { return learning.load(std::memory_order_acquire); }
        float getProgress() const noexcept
        {
            return juce::jlimit(0.0f, 1.0f, static_cast<float>(samplesCollected) / static_cast<float>(std::max(1, targetSamples)));
        }

        void feed(const double* left, const double* right, int numSamples) noexcept
        {
            if (!learning.load(std::memory_order_acquire))
                return;

            for (int i = 0; i < numSamples; ++i)
            {
                const double sL = subLp[0].processSample(left[i]);
                const double sR = subLp[1].processSample(right[i]);
                const double sM = 0.5 * (sL + sR);
                const double sS = 0.5 * (sL - sR);

                const double hL = hfBp[0].processSample(left[i]);
                const double hR = hfBp[1].processSample(right[i]);

                const double mL = midBp[0].processSample(left[i]);
                const double mR = midBp[1].processSample(right[i]);

                sumSubM += sM * sM;
                sumSubS += sS * sS;
                sumHf   += 0.5 * (hL * hL + hR * hR);
                sumMid  += 0.5 * (mL * mL + mR * mR);
                sumFull += left[i] * left[i] + right[i] * right[i];

                if (++samplesCollected >= targetSamples)
                {
                    finalize();
                    break;
                }
            }
        }

        bool fetchResult(SuggestedParams& out) noexcept
        {
            if (!readyToApply.exchange(false, std::memory_order_acq_rel))
                return false;
            out = result;
            return true;
        }

    private:
        void finalize() noexcept
        {
            const double n = std::max(1.0, static_cast<double>(samplesCollected));
            const double hfRatioDb = 10.0 * std::log10((sumHf + 1.0e-12) / (sumMid + 1.0e-12));
            const double subSmDb   = 10.0 * std::log10((sumSubS + 1.0e-12) / (sumSubM + 1.0e-12));
            const double approxLufs = -0.691 + 10.0 * std::log10((sumFull / n) + 1.0e-12);

            result.spectralDeHarsh = static_cast<float>(juce::jlimit(0.25, 0.65, 0.45 + (hfRatioDb + 12.0) * 0.03));
            result.midContour      = (hfRatioDb > -9.0) ? 0.15f : -0.15f;
            result.lfPushPull      = static_cast<float>(juce::jlimit(0.25, 0.60, 0.30 + (subSmDb + 24.0) * 0.025));
            result.tubeDrive       = static_cast<float>(juce::jlimit(0.22, 0.48, (-7.0 - approxLufs) / 22.0));
            result.tubeModel       = (approxLufs < -11.0) ? 0 : 1; // 300B vs 12AU7

            learning.store(false, std::memory_order_release);
            readyToApply.store(true, std::memory_order_release);
        }

        double sr = 48000.0;
        int targetSamples = 192000;
        int samplesCollected = 0;

        double sumSubM = 0.0, sumSubS = 0.0, sumHf = 0.0, sumMid = 0.0, sumFull = 0.0;
        juce::dsp::IIR::Filter<double> subLp[2], hfBp[2], midBp[2];

        std::atomic<bool> learning { false };
        std::atomic<bool> readyToApply { false };
        SuggestedParams result;
    };
}
