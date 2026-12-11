#pragma once

#include <JuceHeader.h>
#include <array>
#include <vector>
#include <cmath>
#include "DSPConstants.h"

namespace ai_dsp
{
    /**
     * Stage 2: Bark-Band Adaptive Spectral Attenuator (Real-time STFT Overlap-Add)
     * - FFT Size: 2048, Hop Size: 512 (75% overlap, Hann window)
     * - Stereo-linked magnitude mask (preserves inter-channel phase)
     * - Bark critical-band local envelope (O(N) prefix sum)
     * - Spectral flux transient protection + temporal instability + spectral flatness
     * - 3-bin frequency smoothing (eliminates STFT musical noise)
     * - Residual reconstruction subtracted from latency-aligned Dry signal
     * - Zero heap allocation in process()
     */
    class SpectralDeHarsh
    {
    public:
        static constexpr int kFFTOrder = 11;              // 2048
        static constexpr int kFFTSize  = 1 << kFFTOrder;  // 2048
        static constexpr int kNumBins  = kFFTSize / 2 + 1;// 1025
        static constexpr int kHopSize  = kFFTSize / 4;    // 512 (75% overlap)

        SpectralDeHarsh() : fft(kFFTOrder) {}

        int getLatencySamples() const noexcept { return kFFTSize; }

        void prepare(double sampleRate)
        {
            sr = std::max(8000.0, sampleRate);

            // Precompute Hann window (COLOLA gain normalization for 75% overlap Hann^2 = 1.5)
            // Synthesis gain = 1 / 1.5 = 2/3 when using analysis + synthesis Hann windows
            for (int i = 0; i < kFFTSize; ++i)
            {
                window[i] = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * static_cast<float>(i) / static_cast<float>(kFFTSize)));
            }

            // Precompute Bark lookup ranges and frequency weights
            const double binHz = sr / static_cast<double>(kFFTSize);
            std::array<double, kNumBins> barks{};
            for (int k = 0; k < kNumBins; ++k)
            {
                const double f = k * binHz;
                freqs[k] = f;
                barks[k] = hzToBark(f);

                // Stage 1 weight (narrow metallic peaks 4.5 - 13 kHz)
                const double hiEnd = std::min(15500.0, sr * 0.48);
                if (f >= 4500.0 && f <= 13000.0)
                    weight1[k] = 1.0;
                else if (f > 3400.0 && f < 4500.0)
                    weight1[k] = 0.5 * (1.0 - std::cos(kPi * (f - 3400.0) / 1100.0));
                else if (f > 13000.0 && f < hiEnd)
                    weight1[k] = 0.5 * (1.0 + std::cos(kPi * (f - 13000.0) / std::max(1.0, hiEnd - 13000.0)));
                else
                    weight1[k] = 0.0;

                // Stage 2 weight (micro-dynamic grain 6 - 12 kHz)
                double w2 = std::exp(-0.5 * std::pow((f - 8200.0) / 2300.0, 2.0));
                if (f < 4800.0)
                    w2 *= juce::jlimit(0.0, 1.0, (f - 3800.0) / 1000.0);
                weight2[k] = w2;
            }

            for (int k = 0; k < kNumBins; ++k)
            {
                int lo = k;
                while (lo > 0 && barks[lo - 1] >= barks[k] - 0.60) --lo;
                int hi = k + 1;
                while (hi < kNumBins && barks[hi] <= barks[k] + 0.60) ++hi;
                if (hi - lo < 3)
                {
                    lo = std::max(0, k - 1);
                    hi = std::min(kNumBins, k + 2);
                }
                barkLo[k] = lo;
                barkHi[k] = hi;
            }

            hfBinStart = static_cast<int>(std::ceil(3500.0 / binHz));
            hfBinEnd   = std::min(kNumBins - 1, static_cast<int>(std::floor(std::min(14000.0, sr * 0.47) / binHz)));

            const double hopSec = static_cast<double>(kHopSize) / sr;
            alphaAtt = std::exp(-hopSec / 0.012);
            alphaRel = std::exp(-hopSec / 0.075);

            reset();
        }

        void reset()
        {
            inputFifoL.fill(0.0f);
            inputFifoR.fill(0.0f);
            outputAccumL.fill(0.0f);
            outputAccumR.fill(0.0f);
            dryDelayL.fill(0.0f);
            dryDelayR.fill(0.0f);
            prevMagDb.fill(-120.0);
            prevPrevMagDb.fill(-120.0);
            smoothCutDb.fill(0.0);
            uiGainReductionDb.fill(0.0f);
            uiSpectrumMagDb.fill(-100.0f);
            fifoWritePos = 0;
            dryWritePos = 0;
            hopCounter = 0;
            runningFluxBaseline = 1.5;
        }

        void process(double* left, double* right, int numSamples, float amount, float sensitivity, float transientProt, bool deltaListen) noexcept
        {
            const double amt = juce::jlimit(0.0, 1.0, static_cast<double>(amount));
            const double sensOffset = (0.5 - juce::jlimit(0.0, 1.0, static_cast<double>(sensitivity))) * 3.0; // -1.5 to +1.5 dB
            const double tProt = juce::jlimit(0.0, 1.0, static_cast<double>(transientProt));

            for (int i = 0; i < numSamples; ++i)
            {
                const float inL = static_cast<float>(left[i]);
                const float inR = static_cast<float>(right[i]);

                // Store into circular input FIFO and latency-matched dry delay line
                inputFifoL[fifoWritePos] = inL;
                inputFifoR[fifoWritePos] = inR;

                const float delayedDryL = dryDelayL[dryWritePos];
                const float delayedDryR = dryDelayR[dryWritePos];
                dryDelayL[dryWritePos] = inL;
                dryDelayR[dryWritePos] = inR;

                // Read accumulated residual sample and clear slot
                const float resL = outputAccumL[fifoWritePos];
                const float resR = outputAccumR[fifoWritePos];
                outputAccumL[fifoWritePos] = 0.0f;
                outputAccumR[fifoWritePos] = 0.0f;

                if (deltaListen)
                {
                    left[i]  = static_cast<double>(resL);
                    right[i] = static_cast<double>(resR);
                }
                else
                {
                    left[i]  = static_cast<double>(delayedDryL - resL);
                    right[i] = static_cast<double>(delayedDryR - resR);
                }

                fifoWritePos = (fifoWritePos + 1) & (kFFTSize - 1);
                dryWritePos  = (dryWritePos + 1) & (kFFTSize - 1);

                if (++hopCounter >= kHopSize)
                {
                    hopCounter = 0;
                    processFrame(amt, sensOffset, tProt);
                }
            }
        }

        // Thread-safe snapshot helpers for UI visualization
        void copyVisualizerData(std::array<float, 128>& outSpecDb, std::array<float, 128>& outGrDb) const noexcept
        {
            for (int i = 0; i < 128; ++i)
            {
                outSpecDb[i] = uiSpectrumMagDb[i];
                outGrDb[i]   = uiGainReductionDb[i];
            }
        }

        float getLastMaxReductionDb() const noexcept { return lastMaxGrDb.load(std::memory_order_relaxed); }

    private:
        void processFrame(double amt, double sensOffset, double tProt) noexcept
        {
            // 1. Copy windowed frame from circular FIFO
            for (int i = 0; i < kFFTSize; ++i)
            {
                const int idx = (fifoWritePos + i) & (kFFTSize - 1);
                fftBufL[i] = inputFifoL[idx] * window[i];
                fftBufR[i] = inputFifoR[idx] * window[i];
            }
            std::fill(fftBufL.begin() + kFFTSize, fftBufL.end(), 0.0f);
            std::fill(fftBufR.begin() + kFFTSize, fftBufR.end(), 0.0f);

            fft.performRealOnlyForwardTransform(fftBufL.data(), true);
            fft.performRealOnlyForwardTransform(fftBufR.data(), true);

            // 2. Stereo-linked magnitude in dB + prefix sum for Bark envelope
            prefixSum[0] = 0.0;
            double hfFluxSum = 0.0;
            double hfLogPowSum = 0.0;
            double hfPowSum = 0.0;
            int hfCount = 0;

            for (int k = 0; k < kNumBins; ++k)
            {
                const double reL = fftBufL[2 * k];
                const double imL = fftBufL[2 * k + 1];
                const double reR = fftBufR[2 * k];
                const double imR = fftBufR[2 * k + 1];

                const double powStereo = 0.5 * (reL * reL + imL * imL + reR * reR + imR * imR) + 1.0e-18;
                const double mDb = 10.0 * std::log10(powStereo) - 66.22; // normalize roughly to dBFS
                magDb[k] = mDb;
                prefixSum[k + 1] = prefixSum[k] + mDb;

                if (k >= hfBinStart && k <= hfBinEnd)
                {
                    hfFluxSum += std::max(0.0, mDb - prevMagDb[k]);
                    hfLogPowSum += std::log(powStereo);
                    hfPowSum += powStereo;
                    ++hfCount;
                }
            }

            // 3. Transient protection & Spectral Flatness
            const double frameFlux = (hfCount > 0) ? (hfFluxSum / hfCount) : 0.0;
            runningFluxBaseline = 0.96 * runningFluxBaseline + 0.04 * frameFlux;
            const double fluxExcess = std::max(0.0, frameFlux - (runningFluxBaseline + 1.5));
            const double transientProtectFactor = 1.0 - (0.75 * tProt) * juce::jlimit(0.0, 1.0, fluxExcess / 6.0);

            const double flatness = (hfCount > 0)
                ? juce::jlimit(0.0, 1.0, std::exp(hfLogPowSum / hfCount) / (hfPowSum / hfCount + 1.0e-18))
                : 0.0;
            const double flatnessFactor = juce::jlimit(0.55, 1.20, 0.55 + flatness * 1.1);

            // 4. Bark-band excess & 2-stage gain reduction calculation
            for (int k = 0; k < kNumBins; ++k)
            {
                const int lo = barkLo[k];
                const int hi = barkHi[k];
                const double barkEnv = (prefixSum[hi] - prefixSum[lo]) / static_cast<double>(hi - lo);

                const double tempAvg = (prevPrevMagDb[k] + prevMagDb[k] + magDb[k]) / 3.0;
                const double tempInstab = std::abs(magDb[k] - tempAvg);
                const double instabWeight = juce::jlimit(0.45, 1.25, 0.45 + tempInstab / 5.0);

                const double narrowExcess = std::max(0.0, magDb[k] - barkEnv - (3.4 + sensOffset));
                const double cut1 = std::min(4.0, narrowExcess * (0.50 * amt) * weight1[k] * instabWeight);

                const double grainExcess = std::max(0.0, magDb[k] - barkEnv - (2.4 + sensOffset));
                const double cut2 = std::min(1.5, grainExcess * (0.20 * amt) * weight2[k] * flatnessFactor);

                rawCutDb[k] = std::min(5.5, (cut1 + cut2) * transientProtectFactor);

                prevPrevMagDb[k] = prevMagDb[k];
                prevMagDb[k] = magDb[k];
            }

            // 5. 3-bin frequency smoothing + temporal smoothing + residual mask
            float maxGr = 0.0f;
            for (int k = 0; k < kNumBins; ++k)
            {
                const double leftBin  = (k > 0) ? rawCutDb[k - 1] : rawCutDb[k];
                const double rightBin = (k < kNumBins - 1) ? rawCutDb[k + 1] : rawCutDb[k];
                const double freqSmoothed = 0.25 * leftBin + 0.50 * rawCutDb[k] + 0.25 * rightBin;

                const double a = (freqSmoothed > smoothCutDb[k]) ? alphaAtt : alphaRel;
                smoothCutDb[k] = a * smoothCutDb[k] + (1.0 - a) * freqSmoothed;

                if (static_cast<float>(smoothCutDb[k]) > maxGr)
                    maxGr = static_cast<float>(smoothCutDb[k]);

                const float resMask = (amt > 0.0001)
                    ? static_cast<float>(1.0 - std::pow(10.0, -smoothCutDb[k] / 20.0))
                    : 0.0f;

                fftBufL[2 * k]     *= resMask;
                fftBufL[2 * k + 1] *= resMask;
                fftBufR[2 * k]     *= resMask;
                fftBufR[2 * k + 1] *= resMask;
            }
            lastMaxGrDb.store(maxGr, std::memory_order_relaxed);

            // Update 128 log-spaced bins for the UI spectrum analyzer
            updateUiArrays();

            // 6. Inverse FFT & Overlap-Add of the residual ONLY
            fft.performRealOnlyInverseTransform(fftBufL.data());
            fft.performRealOnlyInverseTransform(fftBufR.data());

            constexpr float olaNorm = 2.0f / 3.0f; // 75% overlap Hann^2 normalization
            for (int i = 0; i < kFFTSize; ++i)
            {
                const int idx = (fifoWritePos + i) & (kFFTSize - 1);
                outputAccumL[idx] += fftBufL[i] * window[i] * olaNorm;
                outputAccumR[idx] += fftBufR[i] * window[i] * olaNorm;
            }
        }

        void updateUiArrays() noexcept
        {
            const double minF = 20.0;
            const double maxF = std::min(20000.0, sr * 0.49);
            const double ratio = std::log(maxF / minF);
            const double binHz = sr / static_cast<double>(kFFTSize);

            for (int i = 0; i < 128; ++i)
            {
                const double f = minF * std::exp(ratio * static_cast<double>(i) / 127.0);
                const int bin = juce::jlimit(1, kNumBins - 1, static_cast<int>(std::round(f / binHz)));
                uiSpectrumMagDb[i]   = 0.7f * uiSpectrumMagDb[i] + 0.3f * static_cast<float>(magDb[bin]);
                uiGainReductionDb[i] = 0.7f * uiGainReductionDb[i] + 0.3f * static_cast<float>(smoothCutDb[bin]);
            }
        }

        juce::dsp::FFT fft;
        double sr = 48000.0;

        std::array<float, kFFTSize> window{};
        std::array<float, kFFTSize> inputFifoL{}, inputFifoR{};
        std::array<float, kFFTSize> outputAccumL{}, outputAccumR{};
        std::array<float, kFFTSize> dryDelayL{}, dryDelayR{};
        std::array<float, kFFTSize * 2> fftBufL{}, fftBufR{};

        std::array<double, kNumBins> freqs{}, weight1{}, weight2{};
        std::array<int, kNumBins> barkLo{}, barkHi{};
        std::array<double, kNumBins> magDb{}, prevMagDb{}, prevPrevMagDb{}, rawCutDb{}, smoothCutDb{};
        std::array<double, kNumBins + 1> prefixSum{};

        std::array<float, 128> uiSpectrumMagDb{};
        std::array<float, 128> uiGainReductionDb{};
        std::atomic<float> lastMaxGrDb { 0.0f };

        int hfBinStart = 0;
        int hfBinEnd = 0;
        double alphaAtt = 0.5;
        double alphaRel = 0.9;
        double runningFluxBaseline = 1.5;

        int fifoWritePos = 0;
        int dryWritePos = 0;
        int hopCounter = 0;
    };
}
