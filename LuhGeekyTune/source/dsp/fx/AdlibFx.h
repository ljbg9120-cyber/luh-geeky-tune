// LuhGeekyTune - ad-lib effects: tempo-synced stutter, resonant filter with LFO, crusher, auto-pan.
#pragma once

#include "TimeFx.h"

namespace yt::dsp
{
// Tempo-synced slice repeater: at each slice boundary it may freeze the slice just played and
// repeat it, with short crossfades so every edit is click-free.
struct StutterSettings
{
    float amount = 0.0f; // 0 = off; also the probability that a slice gets repeated
    int division = 2;    // slice length (NoteDivision, 1/16)
    int repeats = 2;     // how many times a frozen slice repeats
};

class Stutter
{
public:
    void prepare (double fs)
    {
        sampleRate = fs;
        for (auto& b : slice)
            b.assign ((size_t) (fs * 2.1), 0.0f);
        rng.seed (0x51u);
        reset();
    }
    void reset()
    {
        counter = 0;
        repeatLeft = 0;
        playPos = 0;
        sliceLen = 1;
        release=0; recorded=false; rng.seed(0x51u);
    }
    void setSettings (const StutterSettings& s, double bpm) noexcept
    {
        settings = s;
        targetLen = clampValue ((int) (NoteDivision::seconds (s.division, bpm) * sampleRate), 64, (int) slice[0].size() - 1);
    }

    void process (float* l, float* r, int n) noexcept
    {
        if(settings.amount<=.0001f) {
            if(!repeatLeft){counter=0;recorded=false;return;}
            // Fade out an active slice quickly on bypass or a preset change.
            float* channels[2]={l,r};
            const int fadeLength=std::max(1,int(.004*sampleRate));
            for(int i=0;i<n&&playPos<sliceLen&&release<fadeLength;++i,++playPos,++release)
                for(int c=0;c<2;++c) {
                    float& x=channels[c][i];
                    const float gain=1.f-float(release)/fadeLength;
                    x+=gain*(gDecay*slice[c][playPos]-x);
                }
            if(playPos>=sliceLen||release>=fadeLength){counter=repeatLeft=release=0;recorded=false;}
            return;
        }
        if(release>0){counter=playPos;release=0;}
        const int fade = std::max (8, (int) (0.003 * sampleRate));
        for (int i = 0; i < n; ++i)
        {
            if (counter == 0)
            {
                if (repeatLeft > 0)
                    --repeatLeft;
                else if (recorded && rng.nextUnipolar() < settings.amount)
                {
                    repeatLeft = std::max (1, settings.repeats); // freeze the slice just recorded
                    repeatTotal = repeatLeft;
                }
                if (!repeatLeft){ sliceLen=targetLen; recorded=true; }
                gDecay=std::pow(.84f,float(repeatTotal-repeatLeft));
                playPos = 0;
            }

            const int writeIdx = counter;
            float yl = l[i], yr = r[i];
            if (repeatLeft > 0)
            {
                // Replay the frozen slice. Fade in from the live signal on the first repeat,
                // back into it on the last, and through silence between repeats: no clicks.
                const bool first = repeatLeft == repeatTotal, last = repeatLeft == 1;
                const float sl = slice[0][(size_t) playPos], sr = slice[1][(size_t) playPos];
                float g = 1.0f;
                float otherL = 0.0f, otherR = 0.0f;
                if (playPos < fade)
                {
                    g = (float) playPos / (float) fade;
                    if (first) { otherL = l[i]; otherR = r[i]; }
                }
                else if (playPos > sliceLen - fade)
                {
                    g = (float) (sliceLen - playPos) / (float) fade;
                    if (last) { otherL = l[i]; otherR = r[i]; }
                }
                yl = sl * gDecay * g + otherL * (1.0f - g);
                yr = sr * gDecay * g + otherR * (1.0f - g);
                ++playPos;
            }
            else
            {
                slice[0][(size_t) writeIdx] = l[i];
                slice[1][(size_t) writeIdx] = r[i];
            }
            l[i] = yl;
            r[i] = yr;
            if (++counter >= sliceLen)
                counter = 0;
        }
    }

private:
    double sampleRate = 48000.0;
    StutterSettings settings;
    std::array<std::vector<float>, 2> slice;
    int counter = 0, repeatLeft = 0, repeatTotal = 1, playPos = 0, sliceLen = 1, targetLen = 6000;
    int release=0;
    bool recorded=false;
    float gDecay=1;
    FastRandom rng;
};

// Zero-delay-feedback state-variable filter (Simper / Zavalishin TPT) with a synced LFO.
struct FilterSettings
{
    float mix = 0.0f;        // 0 = off
    int type = 1;            // 0 low-pass, 1 band-pass, 2 high-pass
    float cutoffHz = 1200.0f;
    float resonance = 0.4f;  // 0..0.95
    int lfoDivision = 8;     // NoteDivision
    float lfoDepth = 0.0f;   // octaves (0..4)
};

class SweepFilter
{
public:
    void prepare (double fs) { sampleRate = fs; reset(); }
    void reset() { for (auto& s : st) s = {}; phase = 0.0; }
    void setSettings (const FilterSettings& s, double bpm) noexcept
    {
        settings = s;
        lfoInc = 1.0 / std::max (1.0, NoteDivision::seconds (s.lfoDivision, bpm) * sampleRate);
    }
    void process (float* l, float* r, int n) noexcept
    {
        if (settings.mix <= 0.0001f)
            return;
        const float k = 2.0f - 2.0f * clampValue (settings.resonance, 0.0f, 0.95f);
        float* ch[2] = { l, r };
        for (int i = 0; i < n; ++i)
        {
            phase += lfoInc;
            if (phase >= 1.0) phase -= 1.0;
            const double lfo = std::sin (kTwoPi * phase);
            const double fc = clampValue (settings.cutoffHz * std::pow (2.0, settings.lfoDepth * lfo), 30.0, sampleRate * 0.45);
            const float g = (float) std::tan (kPi * fc / sampleRate);
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            for (int c = 0; c < 2; ++c)
            {
                auto& s = st[(size_t) c];
                const float v0 = ch[c][i];
                const float v3 = v0 - s.ic2;
                const float v1 = a1 * s.ic1 + a2 * v3;
                const float v2 = s.ic2 + a2 * s.ic1 + a3 * v3;
                s.ic1 = 2.0f * v1 - s.ic1;
                s.ic2 = 2.0f * v2 - s.ic2;
                float out = settings.type == 0 ? v2 : (settings.type == 1 ? v1 * k : v0 - k * v1 - v2);
                ch[c][i] = v0 + settings.mix * (out - v0);
            }
        }
    }

private:
    struct State { float ic1 = 0.0f, ic2 = 0.0f; };
    double sampleRate = 48000.0, phase = 0.0, lfoInc = 0.0;
    FilterSettings settings;
    std::array<State, 2> st;
};

struct CrushSettings
{
    float mix = 0.0f;   // 0 = off
    float bits = 8.0f;  // 3..16
    float downsample = 4.0f; // 1..32 (sample-and-hold factor)
};

class Crusher
{
public:
    void reset() { held[0] = held[1] = 0.0f; phase = 0.0f; }
    void setSettings (const CrushSettings& s) noexcept { settings = s; }
    void process (float* l, float* r, int n) noexcept
    {
        if (settings.mix <= 0.0001f)
            return;
        const float levels = std::pow (2.0f, clampValue (settings.bits, 3.0f, 16.0f) - 1.0f);
        const float step = 1.0f / clampValue (settings.downsample, 1.0f, 32.0f);
        for (int i = 0; i < n; ++i)
        {
            phase += step;
            if (phase >= 1.0f)
            {
                phase -= 1.0f;
                held[0] = std::round (l[i] * levels) / levels;
                held[1] = std::round (r[i] * levels) / levels;
            }
            l[i] += settings.mix * (held[0] - l[i]);
            r[i] += settings.mix * (held[1] - r[i]);
        }
    }

private:
    CrushSettings settings;
    float held[2] = { 0.0f, 0.0f }, phase = 1.0f;
};

struct PanSettings
{
    float depth = 0.0f; // 0 = off
    int division = 6;   // NoteDivision
    bool tremolo = false;
};

class AutoPan
{
public:
    void prepare (double fs) { sampleRate = fs; phase = 0.0; }
    void reset() { phase = 0.0; }
    void setSettings (const PanSettings& s, double bpm) noexcept
    {
        settings = s;
        inc = 1.0 / std::max (1.0, NoteDivision::seconds (s.division, bpm) * 2.0 * sampleRate); // one cycle = 2 divisions
    }
    void process (float* l, float* r, int n) noexcept
    {
        if (settings.depth <= 0.0001f)
            return;
        for (int i = 0; i < n; ++i)
        {
            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
            // Smoothed square wave: punchy but click-free.
            const float s = (float) std::tanh (4.0 * std::sin (kTwoPi * phase)) * settings.depth;
            if (settings.tremolo)
            {
                const float g = 1.0f - 0.5f * (1.0f + s);
                l[i] *= 1.0f - settings.depth + settings.depth * (1.0f - g);
                r[i] *= 1.0f - settings.depth + settings.depth * (1.0f - g);
            }
            else
            {
                const float m = 0.5f * (l[i] + r[i]);
                const float side = 0.5f * (l[i] - r[i]);
                l[i] = (m + side) * (1.0f - s);
                r[i] = (m - side) * (1.0f + s);
            }
        }
    }

private:
    double sampleRate = 48000.0, phase = 0.0, inc = 0.0;
    PanSettings settings;
};

} // namespace yt::dsp
