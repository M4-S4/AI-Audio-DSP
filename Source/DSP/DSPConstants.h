#pragma once

#include <cmath>
#include <array>

namespace ai_dsp
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kTwoPi = 6.28318530717958647692;
    constexpr double kEps = 1.0e-12;

    enum class TubeModel : int
    {
        Model_300B  = 0,
        Model_12AU7 = 1,
        Model_12AX7 = 2,
        Model_6SN7  = 3
    };

    struct TubeCoefficients
    {
        double k2Even;
        double k3Odd;
        double sagDepth;
    };

    inline TubeCoefficients getTubeCoefficients(int modelIndex) noexcept
    {
        switch (static_cast<TubeModel>(modelIndex))
        {
            case TubeModel::Model_12AU7: return { 0.018, 0.006, 0.015 };
            case TubeModel::Model_12AX7: return { 0.028, 0.012, 0.025 };
            case TubeModel::Model_6SN7:  return { 0.024, 0.010, 0.020 };
            case TubeModel::Model_300B:
            default:                     return { 0.034, 0.005, 0.028 };
        }
    }

    inline double hzToBark(double f) noexcept
    {
        return 13.0 * std::atan(0.00076 * f) + 3.5 * std::atan(std::pow(f / 7500.0, 2.0));
    }

    inline double dbToLinear(double db) noexcept
    {
        return std::pow(10.0, db * 0.05);
    }

    inline double linearToDb(double lin) noexcept
    {
        return 20.0 * std::log10(std::max(lin, kEps));
    }
}
