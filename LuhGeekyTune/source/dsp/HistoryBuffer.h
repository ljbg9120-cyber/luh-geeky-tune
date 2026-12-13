// LuhGeekyTune - absolute-indexed audio history and band-limited fractional reads.
#pragma once

#include "DspCommon.h"

namespace yt::dsp
{
// A ring buffer addressed by absolute sample index (int64). Index i is valid while
// end() - capacity <= i < end(). Reads outside that range return 0 so a logic error can
// never read garbage or crash; `outOfRangeReads` counts them so tests can assert on it.
class HistoryBuffer
{
public:
    void prepare (int minCapacity)
    {
        const int cap = nextPowerOfTwo (std::max (minCapacity, 64));
        data.assign ((size_t) cap, 0.0f);
        mask = cap - 1;
        capacity = cap;
        clear();
    }

    void clear() noexcept
    {
        std::fill (data.begin(), data.end(), 0.0f);
        writeIndex = 0;
        outOfRangeReads = 0;
    }

    void push (float x) noexcept
    {
        data[(size_t) (writeIndex & mask)] = x;
        ++writeIndex;
    }

    void push (const float* src, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
            push (src[i]);
    }

    int64_t end() const noexcept { return writeIndex; }
    int64_t begin() const noexcept { return std::max<int64_t> (0, writeIndex - capacity); }
    int getCapacity() const noexcept { return capacity; }

    bool contains (int64_t i) const noexcept { return i >= begin() && i < writeIndex; }

    float at (int64_t i) const noexcept
    {
        if (i < 0)
            return 0.0f; // before the stream started: silence by definition
        if (i >= writeIndex || i < writeIndex - capacity)
        {
            ++outOfRangeReads;
            return 0.0f;
        }
        return data[(size_t) (i & mask)];
    }

    // Fast unchecked access for hot loops whose range was validated by the caller.
    float atUnchecked (int64_t i) const noexcept { return data[(size_t) (i & mask)]; }

    mutable int64_t outOfRangeReads = 0;

private:
    std::vector<float> data;
    int64_t writeIndex = 0;
    int mask = 0, capacity = 0;
};

// 8-tap Kaiser-windowed sinc interpolator with a polyphase table. Used for every
// fractional read in the pitch shifters (grain placement, formant resampling).
class SincInterpolator
{
public:
    static constexpr int kTaps = 8;
    static constexpr int kHalf = kTaps / 2;
    static constexpr int kPhases = 512;

    static const SincInterpolator& get()
    {
        static const SincInterpolator instance;
        return instance;
    }

    // Compute the 8 taps for fractional position `pos`; returns the index of the first sample.
    // Lets callers apply one set of taps to several channels.
    int64_t computeTaps (double pos, float* taps) const noexcept
    {
        const double fl = std::floor (pos);
        const int64_t i = (int64_t) fl;
        const float phase = (float) (pos - fl) * (float) kPhases;
        const int p0 = std::min ((int) phase, kPhases - 1);
        const float t = phase - (float) p0;
        const float* h0 = &table[(size_t) p0 * kTaps];
        const float* h1 = h0 + kTaps;
        for (int k = 0; k < kTaps; ++k)
            taps[k] = h0[k] + t * (h1[k] - h0[k]);
        return i - (kHalf - 1);
    }

    static float apply (const HistoryBuffer& buf, int64_t first, const float* taps) noexcept
    {
        float acc = 0.0f;
        if (buf.contains (first) && buf.contains (first + kTaps - 1))
        {
            for (int k = 0; k < kTaps; ++k)
                acc += buf.atUnchecked (first + k) * taps[k];
        }
        else
        {
            for (int k = 0; k < kTaps; ++k)
                acc += buf.at (first + k) * taps[k];
        }
        return acc;
    }

    // Read buffer at fractional absolute position `pos`.
    float read (const HistoryBuffer& buf, double pos) const noexcept
    {
        const double fl = std::floor (pos);
        const int64_t i = (int64_t) fl;
        const float frac = (float) (pos - fl);
        const float phase = frac * (float) kPhases;
        const int p0 = std::min ((int) phase, kPhases - 1);
        const float t = phase - (float) p0;
        const float* h0 = &table[(size_t) p0 * kTaps];
        const float* h1 = h0 + kTaps;
        const int64_t first = i - (kHalf - 1);

        float acc = 0.0f;
        if (buf.contains (first) && buf.contains (first + kTaps - 1))
        {
            for (int k = 0; k < kTaps; ++k)
                acc += buf.atUnchecked (first + k) * (h0[k] + t * (h1[k] - h0[k]));
        }
        else
        {
            for (int k = 0; k < kTaps; ++k)
                acc += buf.at (first + k) * (h0[k] + t * (h1[k] - h0[k]));
        }
        return acc;
    }

private:
    std::vector<float> table;

    static double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            const double f = x / (2.0 * k);
            term *= f * f;
            sum += term;
            if (term < 1e-12 * sum)
                break;
        }
        return sum;
    }

    SincInterpolator()
    {
        // Row p holds the taps for fractional offset p / kPhases; an extra row (p = kPhases)
        // equals offset 1.0 so interpolation between rows never reads past the table.
        constexpr double beta = 7.0;
        constexpr double cutoff = 0.92; // fraction of Nyquist kept: limits imaging/aliasing
        table.assign ((size_t) (kPhases + 1) * kTaps, 0.0f);
        const double i0b = besselI0 (beta);
        for (int p = 0; p <= kPhases; ++p)
        {
            const double frac = (double) p / kPhases;
            double taps[kTaps];
            double sum = 0.0;
            for (int k = 0; k < kTaps; ++k)
            {
                // Tap k multiplies sample (i - kHalf + 1 + k); distance from read point:
                const double x = (double) (k - (kHalf - 1)) - frac;
                const double arg = kPi * cutoff * x;
                const double sinc = std::abs (x) < 1e-12 ? 1.0 : std::sin (arg) / arg;
                const double r = x / (double) kHalf;
                const double w = std::abs (r) >= 1.0 ? 0.0 : besselI0 (beta * std::sqrt (1.0 - r * r)) / i0b;
                taps[k] = cutoff * sinc * w;
                sum += taps[k];
            }
            for (int k = 0; k < kTaps; ++k)
                table[(size_t) p * kTaps + (size_t) k] = (float) (taps[k] / sum); // unity DC gain
        }
    }
};

} // namespace yt::dsp
