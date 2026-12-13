// LuhGeekyTune - time-based effects: tempo-synced ducking delay, phrase-end throws, FDN reverb.
#pragma once

#include "../Biquad.h"
#include "Dynamics.h"

namespace yt::dsp
{
// Note divisions shared by the synced effects (index stored in parameters).
struct NoteDivision
{
    static constexpr int kCount = 12;
    static const char* name (int i) noexcept
    {
        static const char* names[kCount] = { "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2", "1 bar" };
        return names[clampValue (i, 0, kCount - 1)];
    }
    // Length in quarter notes.
    static double beats (int i) noexcept
    {
        static const double b[kCount] = { 0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0 };
        return b[clampValue (i, 0, kCount - 1)];
    }
    static double seconds (int i, double bpm) noexcept { return beats (i) * 60.0 / clampValue (bpm, 20.0, 400.0); }
};

// Simple fractional delay line (linear interpolation; delay times are smoothed so they glide).
class DelayLine
{
public:
    void prepare (int maxSamples)
    {
        size = nextPowerOfTwo (maxSamples + 4);
        buf.assign ((size_t) size, 0.0f);
        mask = size - 1;
        w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
    void push (float x) noexcept
    {
        buf[(size_t) w] = x;
        w = (w + 1) & mask;
    }
    float read (double delay) const noexcept
    {
        const double pos = (double) w - 1.0 - delay;
        const double fl = std::floor (pos);
        const float t = (float) (pos - fl);
        const int i0 = (int) fl & mask, i1 = (i0 + 1) & mask;
        return buf[(size_t) i0] + t * (buf[(size_t) i1] - buf[(size_t) i0]);
    }

private:
    std::vector<float> buf;
    int size = 0, mask = 0, w = 0;
};

struct DelaySettings
{
    float mix = 0.0f;        // 0..1
    float feedback = 0.35f;  // 0..0.95
    int division = 5;        // NoteDivision index (1/8)
    bool pingPong = true;
    float duck = 0.6f;       // 0..1: how much the echoes dip while the vocal is active
};

class SyncedDelay
{
public:
    void prepare (double fs)
    {
        sampleRate = fs;
        for (auto* d : { &dl, &dr })
            d->prepare ((int) (fs * 4.2));
        for (int c = 0; c < 2; ++c)
        {
            hp[c].setCoeffs (BiquadCoeffs::highPass (fs, 280.0, 0.7071));
            lp[c].setCoeffs (BiquadCoeffs::lowPass (fs, 6500.0, 0.7071));
        }
        env.prepare (fs, 5.0f, 220.0f);
        timeSmooth = onePoleCoeff (0.12, fs);
        reset();
    }
    void reset()
    {
        dl.clear();
        dr.clear();
        for (int c = 0; c < 2; ++c) { hp[c].reset(); lp[c].reset(); }
        env.reset();
        delaySamples = -1.0;
    }
    void setSettings (const DelaySettings& s, double bpm) noexcept
    {
        settings = s;
        targetDelay = std::min (NoteDivision::seconds (s.division, bpm), 4.0) * sampleRate;
        if (delaySamples < 0.0)
            delaySamples = targetDelay;
    }

    // dryForDuck: the dry vocal (mono) that keys the ducking. Adds the echoes into l/r.
    void process (const float* inL, const float* inR, const float* dryForDuck, float* outL, float* outR, int n) noexcept
    {
        if (settings.mix <= 0.0001f)
        {
            // keep the lines flowing silently so turning it up later has no stale tail
            for (int i = 0; i < n; ++i) { dl.push (0.0f); dr.push (0.0f); }
            return;
        }
        const float fb = clampValue (settings.feedback, 0.0f, 0.95f);
        for (int i = 0; i < n; ++i)
        {
            delaySamples += timeSmooth * (targetDelay - delaySamples);
            const float yl = dl.read (delaySamples), yr = dr.read (delaySamples);
            const float in = 0.5f * (inL[i] + inR[i]);
            float fl = lp[0].process (hp[0].process (yl)), fr = lp[1].process (hp[1].process (yr));
            if (settings.pingPong)
            {
                dl.push (in + fb * fr);
                dr.push (fb * fl);
            }
            else
            {
                dl.push (inL[i] + fb * fl);
                dr.push (inR[i] + fb * fr);
            }
            const float e = env.process (dryForDuck[i]);
            const float duckGain = 1.0f - clampValue (settings.duck, 0.0f, 1.0f) * clampValue (e * 6.0f, 0.0f, 1.0f) * 0.85f;
            outL[i] += settings.mix * duckGain * yl;
            outR[i] += settings.mix * duckGain * yr;
        }
    }

private:
    double sampleRate = 48000.0, delaySamples = -1.0, targetDelay = 12000.0;
    float timeSmooth = 0.001f;
    DelaySettings settings;
    DelayLine dl, dr;
    Biquad hp[2], lp[2];
    EnvelopeFollower env;
};

// Phrase-end throws: when a phrase ends, its last word is thrown back as tempo-synced echoes
// (alternating sides, darker each time). The source can be the vocal or a pitched layer.
struct ThrowSettings
{
    float mix = 0.0f;       // 0..1 (0 = off)
    int division = 8;       // echo spacing (NoteDivision)
    float feedback = 0.55f; // level of each following echo
    float wordMs = 320.0f;  // length captured from the end of the phrase
};

class PhraseThrow
{
public:
    void prepare (double fs)
    {
        sampleRate = fs;
        capture.assign ((size_t) (fs * 1.2), 0.0f);
        env.prepare (fs, 3.0f, 25.0f);
        for (auto& v : voices)
            v.sample.assign ((size_t) (fs * 0.8), 0.0f);
        for (int c = 0; c < 2; ++c)
            hp[c].setCoeffs (BiquadCoeffs::highPass (fs, 300.0, 0.7071));
        reset();
    }
    void reset()
    {
        std::fill (capture.begin(), capture.end(), 0.0f);
        capPos = 0;
        activeSamples = silentSamples = 0;
        inPhrase = false;
        env.reset();
        for (auto& v : voices)
            v.active = false;
        for (int c = 0; c < 2; ++c)
            hp[c].reset();
        throwsFired = 0;
    }
    void setSettings (const ThrowSettings& s, double bpm) noexcept
    {
        settings = s;
        spacing = std::max (1, (int) (NoteDivision::seconds (s.division, bpm) * sampleRate));
    }
    int64_t getThrowCount() const noexcept { return throwsFired; }

    // level: the vocal used for phrase detection; source: what gets thrown (mono).
    void process (const float* level, const float* source, float* outL, float* outR, int n) noexcept
    {
        const int capLen = (int) capture.size();
        const int minPhrase = (int) (0.12 * sampleRate), endGap = (int) (0.09 * sampleRate);
        for (int i = 0; i < n; ++i)
        {
            capture[(size_t) capPos] = source[i];
            capPos = (capPos + 1) % capLen;

            const float e = env.process (level[i]);
            if (e > 0.012f) // about -38 dBFS
            {
                activeSamples=std::min(activeSamples+1,minPhrase+1);
                silentSamples = 0;
                if (activeSamples > minPhrase)
                    inPhrase = true;
            }
            else
            {
                silentSamples=std::min(silentSamples+1,endGap+1);
                if (silentSamples < endGap)
                    activeSamples=std::min(activeSamples+1,minPhrase+1); // short dips (consonants) stay inside the phrase
                else
                {
                    if (inPhrase && settings.mix > 0.0001f)
                        fire();
                    inPhrase = false;
                    activeSamples = 0;
                }
            }

            float l = 0.0f, r = 0.0f;
            for (auto& v : voices)
                if (v.active)
                    renderVoice (v, l, r);
            outL[i] += settings.mix * hp[0].process (l);
            outR[i] += settings.mix * hp[1].process (r);
        }
    }

private:
    struct Voice
    {
        std::vector<float> sample;
        int length = 0, pos = 0, gapCounter = 0, repeat = 0;
        bool active = false, playing = false;
        float lpState = 0.0f;
    };

    void fire() noexcept
    {
        Voice* v = nullptr;
        for (auto& c : voices)
            if (! c.active) { v = &c; break; }
        if (v == nullptr)
            v = &voices[0]; // steal the oldest slot
        const int capLen = (int) capture.size();
        const int endGap = (int) (0.09 * sampleRate);
        const int len = std::min ((int) v->sample.size(), (int) (settings.wordMs * 0.001 * sampleRate));
        // The word ends where the silence started (endGap ago).
        const int end = (capPos - endGap + capLen) % capLen;
        const int fade = std::max (1, (int) (0.008 * sampleRate));
        for (int k = 0; k < len; ++k)
        {
            float g = 1.0f;
            if (k < fade) g = (float) k / fade;
            if (k > len - fade) g = (float) (len - k) / fade;
            v->sample[(size_t) k] = capture[(size_t) ((end - len + k + 2 * capLen) % capLen)] * g;
        }
        v->length = std::min(len, std::max(1,spacing));
        if (v->length<len) {
            const int skip=len-v->length;
            for (int i=0;i<v->length;++i) v->sample[i]=v->sample[skip+i]*std::min(1.f,float(i)/fade);
        }
        v->pos = 0;
        v->repeat = 0;
        v->gapCounter = std::max (0, spacing - endGap); // first echo lands one division after the word
        v->playing = false;
        v->active = true;
        v->lpState = 0.0f;
        ++throwsFired;
    }

    void renderVoice (Voice& v, float& l, float& r) noexcept
    {
        if (! v.playing)
        {
            if (--v.gapCounter > 0)
                return;
            v.playing = true;
            v.pos = 0;
        }
        const float gain = std::pow (clampValue (settings.feedback, 0.0f, 0.95f), (float) v.repeat);
        const float lpCoeff = clampValue (0.55f - 0.08f * (float) v.repeat, 0.12f, 0.9f); // darker each repeat
        const float x = v.sample[(size_t) v.pos] * gain;
        v.lpState += lpCoeff * (x - v.lpState);
        const float pan = (v.repeat % 2 == 0) ? -0.6f : 0.6f;
        l += v.lpState * (1.0f - std::max (0.0f, pan));
        r += v.lpState * (1.0f + std::min (0.0f, pan));
        if (++v.pos >= v.length)
        {
            v.playing = false;
            ++v.repeat;
            v.gapCounter = std::max (1, spacing - v.length);
            if (gain * settings.feedback < 0.006f || v.repeat >= 10)
                v.active = false;
        }
    }

    double sampleRate = 48000.0;
    ThrowSettings settings;
    int spacing = 24000;
    std::vector<float> capture;
    int capPos = 0, activeSamples = 0, silentSamples = 0;
    bool inPhrase = false;
    EnvelopeFollower env;
    std::array<Voice, 3> voices;
    Biquad hp[2];
    int64_t throwsFired = 0;
};

// 8-line feedback delay network reverb with input diffusion, modulation, damping and ducking.
struct ReverbSettings
{
    float mix = 0.0f;       // 0..1
    float size = 0.5f;      // 0..1 -> decay 0.4 .. 6 s and longer lines
    float damping = 0.5f;   // 0..1 high-frequency decay
    float predelayMs = 20.0f;
    float duck = 0.3f;      // 0..1
};

class FdnReverb
{
public:
    void prepare (double fs)
    {
        sampleRate = fs;
        predelay.prepare ((int) (fs * 0.25));
        for (auto& d : diffusers)
            d.line.prepare ((int) (fs * 0.03));
        const double diffMs[4] = { 4.7, 3.6, 12.7, 9.3 };
        for (int i = 0; i < 4; ++i)
            diffusers[(size_t) i].delay = diffMs[i] * 0.001 * fs;
        for (auto& l : lines)
            l.line.prepare ((int) (fs * 0.2));
        hp[0].setCoeffs (BiquadCoeffs::highPass (fs, 220.0, 0.7071));
        hp[1].setCoeffs (BiquadCoeffs::highPass (fs, 220.0, 0.7071));
        lp[0].setCoeffs (BiquadCoeffs::lowPass (fs, 9500.0, 0.7071));
        lp[1].setCoeffs (BiquadCoeffs::lowPass (fs, 9500.0, 0.7071));
        env.prepare (fs, 10.0f, 300.0f);
        reset();
        setSettings (ReverbSettings {});
    }
    void reset()
    {
        predelay.clear(); idleSamples=int(12.0*sampleRate);
        send.reset(sampleRate,.012,0.f); firstSend=true;
        for (auto& d : diffusers) d.line.clear();
        for (auto& l : lines) { l.line.clear(); l.damp = 0.0f; }
        for (int c = 0; c < 2; ++c) { hp[c].reset(); lp[c].reset(); }
        env.reset();
        lfoPhase = 0.0;
    }
    void setSettings (const ReverbSettings& s) noexcept
    {
        settings = s;
        static const double baseMs[8] = { 23.7, 29.3, 31.9, 37.1, 41.3, 43.9, 47.3, 53.1 };
        const double scale = 0.6 + 1.2 * clampValue ((double) s.size, 0.0, 1.0);
        const double rt60 = 0.4 + 5.6 * std::pow (clampValue ((double) s.size, 0.0, 1.0), 1.6);
        for (int i = 0; i < 8; ++i)
        {
            auto& l = lines[(size_t) i];
            l.delay = baseMs[i] * scale * 0.001 * sampleRate;
            l.gain = (float) std::pow (10.0, -3.0 * l.delay / (rt60 * sampleRate));
            l.dampCoeff = 0.08f + 0.85f * (1.0f - clampValue (s.damping, 0.0f, 1.0f)); // one-pole LP coefficient
        }
        predelaySamples = clampValue ((double) s.predelayMs, 0.0, 200.0) * 0.001 * sampleRate;
    }

    void process (const float* inL, const float* inR, const float* dryForDuck, float* outL, float* outR, int n) noexcept
    {
        // The knob controls excitation. Closing the send stops new reflections
        // while previous words continue to decay through the entire network.
        const float level=clampValue(settings.mix,0.f,1.f);
        send.setTarget(level);
        if(firstSend){send.snapToTarget();firstSend=false;}
        if (level==0.f && idleSamples >= int(12.0*sampleRate)) return;
        idleSamples = level==0.f ? idleSamples+n : 0;
        const double lfoInc = kTwoPi * 0.37 / sampleRate;
        const double modDepth = 0.0006 * sampleRate;
        for (int i = 0; i < n; ++i)
        {
            predelay.push (send.next() * 0.5f * (inL[i] + inR[i]));
            float x = predelay.read (predelaySamples);
            for (auto& d : diffusers) // Schroeder all-pass diffusion
            {
                const float delayed = d.line.read (d.delay);
                const float v = x + 0.6f * delayed;
                d.line.push (v);
                x = delayed - 0.6f * v;
            }

            lfoPhase += lfoInc;
            if (lfoPhase > kTwoPi) lfoPhase -= kTwoPi;
            float y[8];
            for (int k = 0; k < 8; ++k)
            {
                auto& l = lines[(size_t) k];
                const double mod = (k % 3 == 0) ? modDepth * std::sin (lfoPhase + k) : 0.0;
                float v = l.line.read (l.delay + mod);
                l.damp += l.dampCoeff * (v - l.damp);
                y[k] = l.damp * l.gain;
            }
            // Householder feedback matrix: y - (2/N) * sum(y)
            float sum = 0.0f;
            for (float v : y) sum += v;
            const float h = sum * 0.25f;
            for (int k = 0; k < 8; ++k)
                lines[(size_t) k].line.push (flushDenormal (y[k] - h + ((k & 1) ? -x : x)));

            const float l = (y[0] - y[1] + y[2] - y[3] + y[4] - y[5] + y[6] - y[7]) * 0.5f;
            const float r = (y[0] + y[1] - y[2] - y[3] + y[4] + y[5] - y[6] - y[7]) * 0.5f;
            const float e = env.process (dryForDuck[i]);
            const float duckGain = 1.0f - clampValue (settings.duck, 0.0f, 1.0f) * clampValue (e * 5.0f, 0.0f, 1.0f) * 0.8f;
            outL[i] += duckGain * lp[0].process (hp[0].process (l));
            outR[i] += duckGain * lp[1].process (hp[1].process (r));
        }
    }

private:
    static float flushDenormal (float v) noexcept { return std::abs (v) < 1e-18f ? 0.0f : v; }
    struct Diffuser { DelayLine line; double delay = 100.0; };
    struct Line { DelayLine line; double delay = 1000.0; float gain = 0.5f, damp = 0.0f, dampCoeff = 0.5f; };

    double sampleRate = 48000.0, predelaySamples = 0.0, lfoPhase = 0.0;
    int idleSamples=0;
    LinearSmoother send;
    bool firstSend=true;
    ReverbSettings settings;
    DelayLine predelay;
    std::array<Diffuser, 4> diffusers;
    std::array<Line, 8> lines;
    Biquad hp[2], lp[2];
    EnvelopeFollower env;
};

} // namespace yt::dsp
