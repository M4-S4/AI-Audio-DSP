#pragma once

#include <JuceHeader.h>
#include <vector>
#include "DSPConstants.h"

namespace ai_dsp
{
    /**
     * Stages 4 & 5:
     *  - Sub Mono-Maker (< 100 Hz)
     *  - Shared Oversampling (4x or 8x) with Native Dry Retention (residual-only reinjection):
     *      * LF Push-Pull Harmonic Enhancer (< 130 Hz, balanced push-pull cancelling even harmonics)
     *      * Asymmetric Triode Stage (300B, 12AU7, 12AX7, 6SN7) with anti-IMD pre-filter (< 4.2 kHz),
     *        stereo-linked sag envelope (~45 ms), and band-limited post-filter (40 Hz - 10.5 kHz)
     *  - Phase-Coherent Mid/Side Stabilizer (> 2.4 kHz, strictly preserving arithmetic mono sum)
     */
    class NonlinearAndPhaseStage
    {
    public:
        void prepare(double sampleRate, int maxBlockSize)
        {
            sr = std::max(8000.0, sampleRate);
            maxBlock = maxBlockSize;

            // Oversamplers: 2^2 = 4x, 2^3 = 8x (half-band equiripple FIR linear-phase)
            os4 = std::make_unique<juce::dsp::Oversampling<double>>(
                2, 2, juce::dsp::Oversampling<double>::filterHalfBandFIREquiripple, true);
            os8 = std::make_unique<juce::dsp::Oversampling<double>>(
                2, 3, juce::dsp::Oversampling<double>::filterHalfBandFIREquiripple, true);

            os4->initProcessing(static_cast<size_t>(maxBlockSize));
            os8->initProcessing(static_cast<size_t>(maxBlockSize));

            // Pre-allocate buffers (zero allocation in processBlock)
            osWorkBuffer.setSize(2, maxBlockSize);
            dryDelay4.prepare({ sr, static_cast<juce::uint32>(maxBlockSize), 2 });
            dryDelay8.prepare({ sr, static_cast<juce::uint32>(maxBlockSize), 2 });
            dryDelay4.setMaximumDelayInSamples(static_cast<int>(std::ceil(os4->getLatencyInSamples())) + 32);
            dryDelay8.setMaximumDelayInSamples(static_cast<int>(std::ceil(os8->getLatencyInSamples())) + 32);
            dryDelay4.setDelay(os4->getLatencyInSamples());
            dryDelay8.setDelay(os8->getLatencyInSamples());

            // Native-rate crossovers (Linkwitz-Riley 4th order)
            subCrossover.prepare({ sr, static_cast<juce::uint32>(maxBlockSize), 2 });
            subCrossover.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);
            subCrossover.setCutoffFrequency(100.0);

            msCrossover.prepare({ sr, static_cast<juce::uint32>(maxBlockSize), 2 });
            msCrossover.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);
            msCrossover.setCutoffFrequency(2400.0);

            setupOversampledFilters(4, filters4);
            setupOversampledFilters(8, filters8);

            alphaCorr = std::exp(-1.0 / (0.030 * sr));
            alphaRms  = std::exp(-1.0 / (0.250 * sr));

            reset();
        }

        void reset()
        {
            if (os4) os4->reset();
            if (os8) os8->reset();
            dryDelay4.reset();
            dryDelay8.reset();
            subCrossover.reset();
            msCrossover.reset();
            filters4.reset();
            filters8.reset();
            sigRmsSq = 0.02;
            bassRmsSq = 0.01;
            corrLL = 1.0e-6;
            corrRR = 1.0e-6;
            corrLR = 1.0e-6;
            lastSagAmount.store(0.0f, std::memory_order_relaxed);
        }

        int getLatencySamples(bool use8x) const noexcept
        {
            if (use8x && os8) return static_cast<int>(std::round(os8->getLatencyInSamples()));
            if (os4)          return static_cast<int>(std::round(os4->getLatencyInSamples()));
            return 0;
        }

        void process(double* left, double* right, int numSamples,
                     float lfPushPullAmt, float subCrossoverHz,
                     float tubeDriveAmt, int tubeModelIndex,
                     bool use8xOversampling) noexcept
        {
            const double lfAmt   = juce::jlimit(0.0, 1.0, static_cast<double>(lfPushPullAmt));
            const double tubeAmt = juce::jlimit(0.0, 1.0, static_cast<double>(tubeDriveAmt));

            subCrossover.setCutoffFrequency(juce::jlimit(60.0, 180.0, static_cast<double>(subCrossoverHz)));

            // 1. Sub Mono-Maker (< subCrossoverHz) at native rate
            for (int i = 0; i < numSamples; ++i)
            {
                double subL = 0.0, restL = 0.0, subR = 0.0, restR = 0.0;
                subCrossover.processSample(0, left[i],  subL, restL);
                subCrossover.processSample(1, right[i], subR, restR);

                const double monoStrength = juce::jlimit(0.0, 0.85, 0.55 * lfAmt * 1.4);
                const double sM = 0.5 * (subL + subR);
                const double sS = 0.5 * (subL - subR) * (1.0 - monoStrength);

                left[i]  = (sM + sS) + restL;
                right[i] = (sM - sS) + restR;

                // Track global & bass RMS smoothly
                const double instSig  = 0.5 * (left[i] * left[i] + right[i] * right[i]);
                const double instBass = 0.5 * (subL * subL + subR * subR);
                sigRmsSq  = alphaRms * sigRmsSq  + (1.0 - alphaRms) * instSig;
                bassRmsSq = alphaRms * bassRmsSq + (1.0 - alphaRms) * instBass;
            }

            // 2. Shared Oversampled Nonlinear Residual Path (4x or 8x)
            auto* osPtr = use8xOversampling ? os8.get() : os4.get();
            auto& dryDelay = use8xOversampling ? dryDelay8 : dryDelay4;
            auto& flt = use8xOversampling ? filters8 : filters4;

            // Copy native signal into work buffer for oversampling, and push native Dry into latency-aligned delay
            double* workL = osWorkBuffer.getWritePointer(0);
            double* workR = osWorkBuffer.getWritePointer(1);
            for (int i = 0; i < numSamples; ++i)
            {
                workL[i] = left[i];
                workR[i] = right[i];
            }

            juce::dsp::AudioBlock<double> nativeBlock(osWorkBuffer.getArrayOfWritePointers(), 2, static_cast<size_t>(numSamples));
            auto osBlock = osPtr->processSamplesUp(nativeBlock);

            const size_t osSamples = osBlock.getNumSamples();
            double* osL = osBlock.getChannelPointer(0);
            double* osR = osBlock.getChannelPointer(1);

            const double sigRms  = std::sqrt(sigRmsSq) + 1.0e-5;
            const double bassRms = std::sqrt(bassRmsSq) + 1.0e-5;

            const auto coeff = getTubeCoefficients(tubeModelIndex);
            const double driveB = 1.0 + 0.9 * lfAmt;
            const double biasB  = 0.25;
            const double ch = std::cosh(driveB * biasB);
            const double slope0 = driveB / (ch * ch);

            double maxSagBlock = 0.0;

            for (size_t s = 0; s < osSamples; ++s)
            {
                const double inL = osL[s];
                const double inR = osR[s];
                double resL = 0.0;
                double resR = 0.0;

                // --- 4A. Push-Pull Low-Frequency Harmonic Enhancer ---
                if (lfAmt > 0.0001)
                {
                    const double bL = flt.bassLp[0].processSample(inL);
                    const double bR = flt.bassLp[1].processSample(inR);

                    const double scaleB = bassRms * 3.5;
                    const double uL = juce::jlimit(-1.5, 1.5, bL / scaleB);
                    const double uR = juce::jlimit(-1.5, 1.5, bR / scaleB);

                    // Balanced push-pull: 0.5*(f(u) - f(-u)) cancels even harmonics -> pure 3rd harmonic
                    const double ppL = 0.5 * (std::tanh(driveB * (uL + biasB)) - std::tanh(driveB * (-uL + biasB)));
                    const double ppR = 0.5 * (std::tanh(driveB * (uR + biasB)) - std::tanh(driveB * (-uR + biasB)));

                    double bhL = (ppL / slope0 - uL) * scaleB;
                    double bhR = (ppR / slope0 - uR) * scaleB;

                    bhL = flt.bhLp[0].processSample(flt.bhHp[0].processSample(bhL));
                    bhR = flt.bhLp[1].processSample(flt.bhHp[1].processSample(bhR));

                    // Positive polarity reinforcement without IIR mid-bass cancellation
                    resL += (0.24 * lfAmt) * bhL;
                    resR += (0.24 * lfAmt) * bhR;
                }

                // --- 4B. Asymmetric Triode Stage (Band-Limited, Zero HF IMD) ---
                if (tubeAmt > 0.0001)
                {
                    const double dL = flt.driveLp[0].processSample(inL);
                    const double dR = flt.driveLp[1].processSample(inR);

                    const double scaleT = sigRms * 4.2;
                    const double uL = juce::jlimit(-1.8, 1.8, dL / scaleT);
                    const double uR = juce::jlimit(-1.8, 1.8, dR / scaleT);

                    const double monoAbs = 0.5 * (std::abs(uL) + std::abs(uR));
                    flt.sagEnv = flt.alphaSag * flt.sagEnv + (1.0 - flt.alphaSag) * monoAbs;
                    if (flt.sagEnv > maxSagBlock) maxSagBlock = flt.sagEnv;

                    const double dynBias = 1.0 + (coeff.sagDepth * 5.0 * tubeAmt) * flt.sagEnv;

                    double tL = ((uL * uL) * (coeff.k2Even * tubeAmt) * dynBias - (uL * uL * uL) * (coeff.k3Odd * tubeAmt)) * scaleT;
                    double tR = ((uR * uR) * (coeff.k2Even * tubeAmt) * dynBias - (uR * uR * uR) * (coeff.k3Odd * tubeAmt)) * scaleT;

                    tL = flt.tubeLp[0].processSample(flt.tubeHp[0].processSample(tL));
                    tR = flt.tubeLp[1].processSample(flt.tubeHp[1].processSample(tR));

                    resL += tL;
                    resR += tR;
                }

                // Overwrite oversampled buffer with RESIDUAL ONLY
                osL[s] = resL;
                osR[s] = resR;
            }

            lastSagAmount.store(static_cast<float>(juce::jlimit(0.0, 1.0, maxSagBlock * 2.5)), std::memory_order_relaxed);

            // Decimate RESIDUAL ONLY back to native rate
            osPtr->processSamplesDown(nativeBlock);

            // Recombine latency-aligned Native Dry + decimated Residual
            for (int i = 0; i < numSamples; ++i)
            {
                dryDelay.pushSample(0, left[i]);
                dryDelay.pushSample(1, right[i]);
                const double dryL = dryDelay.popSample(0);
                const double dryR = dryDelay.popSample(1);

                left[i]  = dryL + workL[i];
                right[i] = dryR + workR[i];
            }

            // 3. Phase-Coherent Mid/Side Stabilizer (> 2.4 kHz, preserves arithmetic mono sum strictly)
            if (tubeAmt > 0.0001)
            {
                for (int i = 0; i < numSamples; ++i)
                {
                    double lowL = 0.0, hiL = 0.0, lowR = 0.0, hiR = 0.0;
                    msCrossover.processSample(0, left[i],  lowL, hiL);
                    msCrossover.processSample(1, right[i], lowR, hiR);

                    corrLL = alphaCorr * corrLL + (1.0 - alphaCorr) * (hiL * hiL);
                    corrRR = alphaCorr * corrRR + (1.0 - alphaCorr) * (hiR * hiR);
                    corrLR = alphaCorr * corrLR + (1.0 - alphaCorr) * (hiL * hiR);

                    const double corr = juce::jlimit(-1.0, 1.0, corrLR / (std::sqrt(std::max(corrLL * corrRR, 1.0e-18)) + 1.0e-12));
                    const double instability = juce::jlimit(0.0, 1.0, (0.20 - corr) / 1.20);
                    const double sideGain = 1.0 - (0.35 * tubeAmt) * instability;

                    const double mH = 0.5 * (hiL + hiR);
                    const double sH = 0.5 * (hiL - hiR) * sideGain;

                    left[i]  = lowL + (mH + sH);
                    right[i] = lowR + (mH - sH);
                }
            }
        }

        float getSagMeter() const noexcept { return lastSagAmount.load(std::memory_order_relaxed); }

    private:
        struct OversampledFilterBank
        {
            juce::dsp::IIR::Filter<double> bassLp[2], bhHp[2], bhLp[2];
            juce::dsp::IIR::Filter<double> driveLp[2], tubeHp[2], tubeLp[2];
            double alphaSag = 0.999;
            double sagEnv = 0.0;

            void reset()
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    bassLp[ch].reset();
                    bhHp[ch].reset();
                    bhLp[ch].reset();
                    driveLp[ch].reset();
                    tubeHp[ch].reset();
                    tubeLp[ch].reset();
                }
                sagEnv = 0.0;
            }
        };

        void setupOversampledFilters(int factor, OversampledFilterBank& f)
        {
            const double srOs = sr * static_cast<double>(factor);
            auto cBassLp  = juce::dsp::IIR::Coefficients<double>::makeLowPass(srOs, 130.0, 0.7071);
            auto cBhHp    = juce::dsp::IIR::Coefficients<double>::makeHighPass(srOs, 40.0, 0.7071);
            auto cBhLp    = juce::dsp::IIR::Coefficients<double>::makeLowPass(srOs, 420.0, 0.7071);
            auto cDriveLp = juce::dsp::IIR::Coefficients<double>::makeLowPass(srOs, 4200.0, 0.7071);
            auto cTubeHp  = juce::dsp::IIR::Coefficients<double>::makeHighPass(srOs, 40.0, 0.7071);
            auto cTubeLp  = juce::dsp::IIR::Coefficients<double>::makeLowPass(srOs, 10500.0, 0.7071);

            for (int ch = 0; ch < 2; ++ch)
            {
                f.bassLp[ch].coefficients  = cBassLp;
                f.bhHp[ch].coefficients    = cBhHp;
                f.bhLp[ch].coefficients    = cBhLp;
                f.driveLp[ch].coefficients = cDriveLp;
                f.tubeHp[ch].coefficients  = cTubeHp;
                f.tubeLp[ch].coefficients  = cTubeLp;
            }
            f.alphaSag = std::exp(-1.0 / (0.045 * srOs));
        }

        double sr = 48000.0;
        int maxBlock = 512;

        std::unique_ptr<juce::dsp::Oversampling<double>> os4, os8;
        juce::AudioBuffer<double> osWorkBuffer;
        juce::dsp::DelayLine<double, juce::dsp::DelayLineInterpolationTypes::Linear> dryDelay4, dryDelay8;

        juce::dsp::LinkwitzRileyFilter<double> subCrossover, msCrossover;
        OversampledFilterBank filters4, filters8;

        double alphaCorr = 0.999;
        double alphaRms = 0.999;
        double sigRmsSq = 0.02;
        double bassRmsSq = 0.01;
        double corrLL = 1.0e-6, corrRR = 1.0e-6, corrLR = 1.0e-6;
        std::atomic<float> lastSagAmount { 0.0f };
    };
}
