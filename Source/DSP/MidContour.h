#pragma once

#include <JuceHeader.h>
#include "DSPConstants.h"

namespace ai_dsp
{
    /**
     * Stage 3: Bipolar Mid-Band Processor (-1.0 to +1.0)
     * - Negative (< 0): Band-limited 2nd/3rd harmonic warmth (250 Hz - 2.5 kHz in, < 5.5 kHz out)
     * - Positive (> 0): Dynamic upper-mid resonance attenuation around 2.9 kHz
     */
    class MidContour
    {
    public:
        void prepare(double sampleRate)
        {
            sr = std::max(8000.0, sampleRate);

            auto lp2500 = juce::dsp::IIR::Coefficients<double>::makeLowPass(sr, 2500.0, 0.7071);
            auto hp240  = juce::dsp::IIR::Coefficients<double>::makeHighPass(sr, 240.0, 0.7071);
            auto lp5500 = juce::dsp::IIR::Coefficients<double>::makeLowPass(sr, std::min(5500.0, sr * 0.45), 0.7071);
            auto bp2900 = juce::dsp::IIR::Coefficients<double>::makeBandPass(sr, 2900.0, 1.4);

            for (int ch = 0; ch < 2; ++ch)
            {
                inHp[ch].coefficients = hp240;
                inLp[ch].coefficients = lp2500;
                outLp[ch].coefficients = lp5500;
                detBp[ch].coefficients = bp2900;
                dcBlock[ch].coefficients = juce::dsp::IIR::Coefficients<double>::makeHighPass(sr, 35.0, 0.7071);
            }

            alphaEnvAtt = std::exp(-1.0 / (0.012 * sr));
            alphaEnvRel = std::exp(-1.0 / (0.085 * sr));
            alphaRms    = std::exp(-1.0 / (0.200 * sr));
            reset();
        }

        void reset()
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                inHp[ch].reset();
                inLp[ch].reset();
                outLp[ch].reset();
                detBp[ch].reset();
                dcBlock[ch].reset();
            }
            rmsState = 0.01;
            dynEnv = 0.0;
        }

        void process(double* left, double* right, int numSamples, float contourAmount) noexcept
        {
            const double amt = juce::jlimit(-1.0, 1.0, static_cast<double>(contourAmount));
            if (std::abs(amt) < 0.002)
                return;

            if (amt < 0.0)
            {
                // Harmonic warmth mode (residual-only, band-limited < 5.5 kHz)
                const double warmth = std::abs(amt);
                for (int i = 0; i < numSamples; ++i)
                {
                    const double mL = inLp[0].processSample(inHp[0].processSample(left[i]));
                    const double mR = inLp[1].processSample(inHp[1].processSample(right[i]));

                    const double instSq = 0.5 * (mL * mL + mR * mR);
                    rmsState = alphaRms * rmsState + (1.0 - alphaRms) * instSq;
                    const double normScale = std::sqrt(rmsState) * 5.0 + 1.0e-4;

                    const double uL = juce::jlimit(-1.5, 1.5, mL / normScale);
                    const double uR = juce::jlimit(-1.5, 1.5, mR / normScale);

                    double hL = ((0.04 * warmth) * (uL * uL) - (0.012 * warmth) * (uL * uL * uL)) * normScale;
                    double hR = ((0.04 * warmth) * (uR * uR) - (0.012 * warmth) * (uR * uR * uR)) * normScale;

                    hL = outLp[0].processSample(dcBlock[0].processSample(hL));
                    hR = outLp[1].processSample(dcBlock[1].processSample(hR));

                    left[i]  += hL;
                    right[i] += hR;
                }
            }
            else
            {
                // Dynamic upper-mid attenuation mode (~2.9 kHz)
                for (int i = 0; i < numSamples; ++i)
                {
                    const double bL = detBp[0].processSample(left[i]);
                    const double bR = detBp[1].processSample(right[i]);

                    const double monoAbs = 0.5 * (std::abs(bL) + std::abs(bR));
                    const double a = (monoAbs > dynEnv) ? alphaEnvAtt : alphaEnvRel;
                    dynEnv = a * dynEnv + (1.0 - a) * monoAbs;

                    // Soft dynamic attenuation up to -2.0 dB on harsh upper-mid peaks
                    const double excess = juce::jlimit(0.0, 1.0, (dynEnv - 0.03) * 8.0);
                    const double subGain = 0.22 * amt * excess;

                    left[i]  -= bL * subGain;
                    right[i] -= bR * subGain;
                }
            }
        }

    private:
        double sr = 48000.0;
        double alphaEnvAtt = 0.99;
        double alphaEnvRel = 0.999;
        double alphaRms = 0.999;
        double rmsState = 0.01;
        double dynEnv = 0.0;

        juce::dsp::IIR::Filter<double> inHp[2], inLp[2], outLp[2], detBp[2], dcBlock[2];
    };
}
