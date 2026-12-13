// LuhGeekyTune - vocal dynamics: compressor, de-esser, output safety limiter.
#pragma once

#include "../Biquad.h"

namespace yt::dsp
{
// Envelope follower with separate attack / release (one-pole, linear domain).
class EnvelopeFollower
{
public:
    void prepare (double fs, float attackMs, float releaseMs) noexcept
    {
        sampleRate = fs;
        setTimes (attackMs, releaseMs);
        env = 0.0f;
    }
    void setTimes (float attackMs, float releaseMs) noexcept
    {
        att = onePoleCoeff (attackMs * 0.001, sampleRate);
        rel = onePoleCoeff (releaseMs * 0.001, sampleRate);
    }
    float process (float x) noexcept
    {
        const float a = std::abs (x);
        env += (a > env ? att : rel) * (a - env);
        return env;
    }
    float value() const noexcept { return env; }
    void reset() noexcept { env = 0.0f; }

private:
    double sampleRate = 48000.0;
    float att = 0.1f, rel = 0.01f, env = 0.0f;
};

// Feed-forward, stereo-linked compressor with soft knee and automatic makeup.
// One "amount" macro (0..1) maps to threshold/ratio like a vocal one-knob compressor.
class VocalCompressor
{
public:
    void prepare (double fs)
    {
        sampleRate = fs;
        detector.prepare (fs, 4.0f, 90.0f);
        gainSmooth = 1.0f;
        smoothCoeff = onePoleCoeff (0.002, fs);
    }
    void reset() { detector.reset(); gainSmooth = 1.0f; grDb = 0.0f; }

    void setAmount (float amount) noexcept
    {
        amt = clampValue (amount, 0.0f, 1.0f);
        thresholdDb = -6.0f - 26.0f * amt; // -6 .. -32 dBFS
        ratio = 1.5f + 6.5f * amt;         // 1.5:1 .. 8:1
        makeupDb = 0.45f * (-thresholdDb) * (1.0f - 1.0f / ratio) * 0.6f;
    }

    void process (float* const* ch, int numCh, int n) noexcept
    {
        if (amt <= 0.0001f)
        {
            grDb = 0.0f;
            return;
        }
        constexpr float knee = 6.0f;
        const float makeup = dbToGain (makeupDb);
        float maxGr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float peak = 0.0f;
            for (int c = 0; c < numCh; ++c)
                peak = std::max (peak, std::abs (ch[c][i]));
            const float levelDb = gainToDb (detector.process (peak), -100.0f);
            const float over = levelDb - thresholdDb;
            float gr = 0.0f;
            if (over > knee * 0.5f)
                gr = over * (1.0f - 1.0f / ratio);
            else if (over > -knee * 0.5f)
            {
                const float x = over + knee * 0.5f;
                gr = (1.0f - 1.0f / ratio) * x * x / (2.0f * knee);
            }
            const float target = dbToGain (-gr) * makeup;
            gainSmooth += smoothCoeff * (target - gainSmooth);
            for (int c = 0; c < numCh; ++c)
                ch[c][i] *= gainSmooth;
            maxGr = std::max (maxGr, gr);
        }
        grDb = maxGr;
    }

    float getGainReductionDb() const noexcept { return grDb; }

private:
    double sampleRate = 48000.0;
    EnvelopeFollower detector;
    float amt = 0.0f, thresholdDb = -18.0f, ratio = 3.0f, makeupDb = 0.0f;
    float gainSmooth = 1.0f, smoothCoeff = 0.01f, grDb = 0.0f;
};

// Split-band de-esser: a 4th-order Linkwitz-Riley split at 5 kHz; the high band is reduced when
// the sibilance band (6.5 kHz band-pass) rises above the full-band level by the threshold.
class DeEsser
{
public:
    void prepare (double fs, int numCh)
    {
        sampleRate = fs;
        const double fc = std::min (5000.0, fs * 0.2);
        lowA.assign ((size_t) numCh, {});
        lowB.assign ((size_t) numCh, {});
        highA.assign ((size_t) numCh, {});
        highB.assign ((size_t) numCh, {});
        for (int c = 0; c < numCh; ++c)
        {
            lowA[(size_t) c].setCoeffs (BiquadCoeffs::lowPass (fs, fc, 0.7071));
            lowB[(size_t) c].setCoeffs (BiquadCoeffs::lowPass (fs, fc, 0.7071));
            highA[(size_t) c].setCoeffs (BiquadCoeffs::highPass (fs, fc, 0.7071));
            highB[(size_t) c].setCoeffs (BiquadCoeffs::highPass (fs, fc, 0.7071));
        }
        sibBand.setCoeffs (BiquadCoeffs::bandPass (fs, std::min (6500.0, fs * 0.3), 1.1));
        sibEnv.prepare (fs, 0.5f, 60.0f);
        fullEnv.prepare (fs, 0.5f, 60.0f);
        gainCoeff = onePoleCoeff (0.0015, fs);
        reset();
    }
    void reset()
    {
        for (auto* v : { &lowA, &lowB, &highA, &highB })
            for (auto& b : *v)
                b.reset();
        sibBand.reset();
        sibEnv.reset();
        fullEnv.reset();
        gain = 1.0f;
        reduction = 0.0f;
    }
    void setAmount (float a) noexcept { amount = clampValue (a, 0.0f, 1.0f); }

    void process (float* const* ch, int numCh, int n) noexcept
    {
        if (amount <= 0.0001f)
        {
            reduction = 0.0f;
            return;
        }
        // Amount sets how far the sibilance band may exceed the full-band level and how deep we cut.
        const float thresholdDb = 2.0f - 12.0f * amount;
        const float maxCutDb = 4.0f + 14.0f * amount;
        float maxRed = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float mono = 0.0f;
            for (int c = 0; c < numCh; ++c)
                mono += ch[c][i];
            mono /= (float) numCh;
            const float s = sibEnv.process (sibBand.process (mono));
            const float f = fullEnv.process (mono);
            const float excessDb = gainToDb (s + 1e-9f) - gainToDb (f + 1e-9f) - thresholdDb;
            const float cut = f < 0.003f ? 0.0f : clampValue (excessDb * 1.5f, 0.0f, maxCutDb); // gate below -50 dBFS
            gain += gainCoeff * (dbToGain (-cut) - gain);
            maxRed = std::max (maxRed, cut);
            for (int c = 0; c < numCh; ++c)
            {
                const float x = ch[c][i];
                const float lo = lowB[(size_t) c].process (lowA[(size_t) c].process (x));
                const float hi = highB[(size_t) c].process (highA[(size_t) c].process (x));
                // Linkwitz-Riley 4th-order bands are in phase and sum to an all-pass (flat).
                ch[c][i] = lo + hi * gain;
            }
        }
        reduction = maxRed;
    }
    float getReductionDb() const noexcept { return reduction; }

private:
    double sampleRate = 48000.0;
    std::vector<Biquad> lowA, lowB, highA, highB;
    Biquad sibBand;
    EnvelopeFollower sibEnv, fullEnv;
    float amount = 0.0f, gain = 1.0f, gainCoeff = 0.01f, reduction = 0.0f;
};

// Output safety: transparent below -1 dBFS, smooth soft clip above, never exceeds 0 dBFS.
class SafetyClipper
{
public:
    static float process (float x) noexcept
    {
        constexpr float knee = 0.891f; // -1 dBFS
        const float a = std::abs (x);
        if (a <= knee || ! std::isfinite (x))
            return std::isfinite (x) ? x : 0.0f;
        const float over = (a - knee) / (1.0f - knee);
        const float shaped = knee + (1.0f - knee) * std::tanh (over);
        return std::copysign (shaped, x);
    }
};

} // namespace yt::dsp
