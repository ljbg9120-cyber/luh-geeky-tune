// LuhGeekyTune - shared DSP utilities.
// Pure C++17, no framework dependencies, so the engine can be tested offline.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace yt::dsp
{
// Ring backed by storage allocated at construction. Less than one second
// of marks can be live at once at the maximum supported 1100 Hz pitch.
template<class T> class Timeline {
    static constexpr size_t capacity=4096;
    std::vector<T> data = std::vector<T>(capacity);
    size_t first=0, count=0;
public:
    void clear(){first=count=0;}
    bool empty() const noexcept {return count==0;}
    size_t size() const noexcept {return count;}
    T& operator[](size_t i) noexcept {return data[(first+i)&(capacity-1)];}
    const T& operator[](size_t i) const noexcept {return data[(first+i)&(capacity-1)];}
    const T& front() const noexcept {return (*this)[0];}
    const T& back() const noexcept {return (*this)[count-1];}
    void pop_front() noexcept {if(count){first=(first+1)&(capacity-1);--count;}}
    void push_back(const T& value) noexcept {
        if(count==capacity) pop_front();
        (*this)[count]=value; ++count;
    }
};

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

template <typename T>
constexpr T clampValue (T v, T lo, T hi) noexcept
{
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }

inline float gainToDb (float gain, float floorDb = -120.0f) noexcept
{
    return gain > 0.0f ? std::max (floorDb, 20.0f * std::log10 (gain)) : floorDb;
}

inline double midiToHz (double midi, double a4 = 440.0) noexcept
{
    return a4 * std::pow (2.0, (midi - 69.0) / 12.0);
}

inline double hzToMidi (double hz, double a4 = 440.0) noexcept
{
    return 69.0 + 12.0 * std::log2 (hz / a4);
}

inline bool isFiniteSample (float v) noexcept { return std::isfinite (v); }

// Coefficient for a one-pole smoother reaching ~63% in `timeSeconds`.
inline float onePoleCoeff (double timeSeconds, double sampleRate) noexcept
{
    if (timeSeconds <= 0.0 || sampleRate <= 0.0)
        return 1.0f;
    return (float) (1.0 - std::exp (-1.0 / (timeSeconds * sampleRate)));
}

inline int nextPowerOfTwo (int v) noexcept
{
    int p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

// Linear ramp smoother used for parameters inside DSP blocks (avoids zipper noise).
class LinearSmoother
{
public:
    void reset (double sampleRate, double rampSeconds, float initial) noexcept
    {
        rampSamples = std::max (1, (int) std::round (sampleRate * rampSeconds));
        current = target = initial;
        remaining = 0;
        step = 0.0f;
    }

    void setTarget (float newTarget) noexcept
    {
        if (newTarget == target)
            return;
        target = newTarget;
        remaining = rampSamples;
        step = (target - current) / (float) remaining;
    }

    void snapToTarget() noexcept
    {
        current = target;
        remaining = 0;
    }

    float next() noexcept
    {
        if (remaining > 0)
        {
            current += step;
            if (--remaining == 0)
                current = target;
        }
        return current;
    }

    // Advance by n samples at once (for parameters only read once per block).
    float skip (int n) noexcept
    {
        if (remaining <= 0)
            return current;
        if (n >= remaining)
        {
            current = target;
            remaining = 0;
        }
        else
        {
            current += step * (float) n;
            remaining -= n;
        }
        return current;
    }

    float getCurrent() const noexcept { return current; }
    float getTarget() const noexcept { return target; }
    bool isSmoothing() const noexcept { return remaining > 0; }

private:
    float current = 0.0f, target = 0.0f, step = 0.0f;
    int rampSamples = 1, remaining = 0;
};

// Deterministic, allocation-free random generator (xorshift32) for drift / jitter.
class FastRandom
{
public:
    explicit FastRandom (uint32_t seed = 0x9E3779B9u) noexcept : state (seed ? seed : 1u) {}
    void seed (uint32_t s) noexcept { state = s ? s : 1u; }

    uint32_t nextUInt() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    // Uniform in [-1, 1).
    float nextBipolar() noexcept { return (float) ((double) nextUInt() / 2147483648.0 - 1.0); }
    // Uniform in [0, 1).
    float nextUnipolar() noexcept { return (float) ((double) nextUInt() / 4294967296.0); }

private:
    uint32_t state;
};

// Smooth random walk ("drift") used to humanize doubles: band-limited noise via two
// cascaded one-pole filters on a slow random target.
class SmoothDrift
{
public:
    void prepare (double sampleRate, double rateHz, uint32_t seed) noexcept
    {
        rng.seed (seed);
        fs = sampleRate;
        setRate (rateHz);
        a = b = 0.0f;
        target = rng.nextBipolar();
        counter = 0;
    }

    void setRate (double rateHz) noexcept
    {
        rate = std::max (0.01, rateHz);
        holdSamples = std::max (1, (int) (fs / rate));
        coeff = onePoleCoeff (0.35 / rate, fs);
    }

    // Advance n samples, return current value in [-1, 1].
    float advance (int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            if (++counter >= holdSamples)
            {
                counter = 0;
                target = rng.nextBipolar();
            }
            a += coeff * (target - a);
            b += coeff * (a - b);
        }
        return b;
    }

    float value() const noexcept { return b; }

private:
    FastRandom rng;
    double fs = 48000.0, rate = 1.0;
    int holdSamples = 48000, counter = 0;
    float coeff = 0.001f, a = 0.0f, b = 0.0f, target = 0.0f;
};

// Raised-cosine half window lookup: w(x) = 0.5 * (1 + cos(pi * x)) for x in [0, 1].
class RaisedCosineTable
{
public:
    static const RaisedCosineTable& get()
    {
        static const RaisedCosineTable table;
        return table;
    }

    // x is |distance from grain centre| / half-length, clamped to [0, 1].
    float operator() (float x) const noexcept
    {
        if (x >= 1.0f)
            return 0.0f;
        if (x <= 0.0f)
            return 1.0f;
        const float pos = x * (float) kSize;
        const int i = (int) pos;
        const float t = pos - (float) i;
        return values[(size_t) i] + t * (values[(size_t) i + 1] - values[(size_t) i]);
    }

private:
    static constexpr int kSize = 2048;
    std::array<float, kSize + 2> values {};

    RaisedCosineTable()
    {
        for (int i = 0; i <= kSize + 1; ++i)
        {
            const double x = std::min (1.0, (double) i / kSize);
            values[(size_t) i] = (float) (0.5 * (1.0 + std::cos (kPi * x)));
        }
    }
};

} // namespace yt::dsp
