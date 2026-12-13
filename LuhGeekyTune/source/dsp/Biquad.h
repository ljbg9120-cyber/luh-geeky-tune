// LuhGeekyTune - biquad filters (RBJ cookbook), transposed direct form II, double state.
#pragma once

#include "DspCommon.h"

namespace yt::dsp
{
struct BiquadCoeffs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    static BiquadCoeffs lowPass (double fs, double fc, double q)
    {
        const auto p = prewarp (fs, fc, q);
        BiquadCoeffs c;
        c.b0 = (1.0 - p.cosw) * 0.5 / p.a0;
        c.b1 = (1.0 - p.cosw) / p.a0;
        c.b2 = c.b0;
        c.a1 = -2.0 * p.cosw / p.a0;
        c.a2 = (1.0 - p.alpha) / p.a0;
        return c;
    }

    static BiquadCoeffs highPass (double fs, double fc, double q)
    {
        const auto p = prewarp (fs, fc, q);
        BiquadCoeffs c;
        c.b0 = (1.0 + p.cosw) * 0.5 / p.a0;
        c.b1 = -(1.0 + p.cosw) / p.a0;
        c.b2 = c.b0;
        c.a1 = -2.0 * p.cosw / p.a0;
        c.a2 = (1.0 - p.alpha) / p.a0;
        return c;
    }

    static BiquadCoeffs bandPass (double fs, double fc, double q) // constant 0 dB peak gain
    {
        const auto p = prewarp (fs, fc, q);
        BiquadCoeffs c;
        c.b0 = p.alpha / p.a0;
        c.b1 = 0.0;
        c.b2 = -p.alpha / p.a0;
        c.a1 = -2.0 * p.cosw / p.a0;
        c.a2 = (1.0 - p.alpha) / p.a0;
        return c;
    }

    static BiquadCoeffs peak (double fs, double fc, double q, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = kTwoPi * clampValue (fc, 1.0, fs * 0.49) / fs;
        const double alpha = std::sin (w) / (2.0 * q);
        const double cosw = std::cos (w);
        const double a0 = 1.0 + alpha / A;
        BiquadCoeffs c;
        c.b0 = (1.0 + alpha * A) / a0;
        c.b1 = -2.0 * cosw / a0;
        c.b2 = (1.0 - alpha * A) / a0;
        c.a1 = -2.0 * cosw / a0;
        c.a2 = (1.0 - alpha / A) / a0;
        return c;
    }

    static BiquadCoeffs lowShelf (double fs, double fc, double slope, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = kTwoPi * clampValue (fc, 1.0, fs * 0.49) / fs;
        const double cosw = std::cos (w), sinw = std::sin (w);
        const double alpha = sinw / 2.0 * std::sqrt ((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
        const double sq = 2.0 * std::sqrt (A) * alpha;
        const double a0 = (A + 1.0) + (A - 1.0) * cosw + sq;
        BiquadCoeffs c;
        c.b0 = A * ((A + 1.0) - (A - 1.0) * cosw + sq) / a0;
        c.b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosw) / a0;
        c.b2 = A * ((A + 1.0) - (A - 1.0) * cosw - sq) / a0;
        c.a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosw) / a0;
        c.a2 = ((A + 1.0) + (A - 1.0) * cosw - sq) / a0;
        return c;
    }

    static BiquadCoeffs highShelf (double fs, double fc, double slope, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = kTwoPi * clampValue (fc, 1.0, fs * 0.49) / fs;
        const double cosw = std::cos (w), sinw = std::sin (w);
        const double alpha = sinw / 2.0 * std::sqrt ((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
        const double sq = 2.0 * std::sqrt (A) * alpha;
        const double a0 = (A + 1.0) - (A - 1.0) * cosw + sq;
        BiquadCoeffs c;
        c.b0 = A * ((A + 1.0) + (A - 1.0) * cosw + sq) / a0;
        c.b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cosw) / a0;
        c.b2 = A * ((A + 1.0) + (A - 1.0) * cosw - sq) / a0;
        c.a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cosw) / a0;
        c.a2 = ((A + 1.0) - (A - 1.0) * cosw - sq) / a0;
        return c;
    }

private:
    struct Prewarp { double cosw, alpha, a0; };
    static Prewarp prewarp (double fs, double fc, double q)
    {
        const double w = kTwoPi * clampValue (fc, 1.0, fs * 0.49) / fs;
        const double alpha = std::sin (w) / (2.0 * std::max (q, 0.05));
        return { std::cos (w), alpha, 1.0 + alpha };
    }
};

class Biquad
{
public:
    void setCoeffs (const BiquadCoeffs& c) noexcept { k = c; }
    void reset() noexcept { s1 = s2 = 0.0; }

    float process (float x) noexcept
    {
        const double y = k.b0 * x + s1;
        s1 = k.b1 * x - k.a1 * y + s2;
        s2 = k.b2 * x - k.a2 * y;
        return (float) y;
    }

    void process (float* data, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
            data[i] = process (data[i]);
    }

    // Magnitude response at frequency f (for UI curves and tests).
    double magnitudeAt (double fs, double f) const noexcept
    {
        const double w = kTwoPi * f / fs;
        const double cr = std::cos (w), ci = -std::sin (w), c2r = std::cos (2 * w), c2i = -std::sin (2 * w);
        const double nr = k.b0 + k.b1 * cr + k.b2 * c2r, ni = k.b1 * ci + k.b2 * c2i;
        const double dr = 1.0 + k.a1 * cr + k.a2 * c2r, di = k.a1 * ci + k.a2 * c2i;
        return std::sqrt ((nr * nr + ni * ni) / std::max (1e-30, dr * dr + di * di));
    }

private:
    BiquadCoeffs k;
    double s1 = 0.0, s2 = 0.0;
};

// Butterworth cascade helper: Q values for an order-N (even) Butterworth design.
inline std::vector<double> butterworthQs (int order)
{
    std::vector<double> qs;
    for (int k = 0; k < order / 2; ++k)
    {
        const double theta = kPi * (2.0 * k + 1.0) / (2.0 * order);
        qs.push_back (1.0 / (2.0 * std::cos (theta)));
    }
    return qs;
}

} // namespace yt::dsp
