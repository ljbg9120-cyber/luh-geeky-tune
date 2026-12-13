// LuhGeekyTune - tone shaping (low cut, body, presence, air) and stereo width.
#pragma once

#include "../Biquad.h"

namespace yt::dsp
{
struct ToneSettings
{
    float lowCutHz = 80.0f;   // 20 = off
    float bodyDb = 0.0f;      // peak @ 220 Hz
    float presenceDb = 0.0f;  // peak @ 3.4 kHz
    float airDb = 0.0f;       // high shelf @ 11 kHz
};

class ToneEq
{
public:
    void prepare (double fs, int numCh)
    {
        sampleRate = fs;
        chans.assign ((size_t) numCh, Chan {});
        current = ToneSettings { -1.0f, 99.0f, 99.0f, 99.0f }; // force first update
        update (ToneSettings {});
    }
    void reset()
    {
        for (auto& c : chans)
            for (auto* b : { &c.hp1, &c.hp2, &c.body, &c.presence, &c.air })
                b->reset();
    }

    void update (const ToneSettings& s)
    {
        constexpr double qs[]={0.541196100146197,1.30656296487638};
        if (s.lowCutHz != current.lowCutHz)
            for (auto& c : chans)
            {
                c.hp1.setCoeffs (BiquadCoeffs::highPass (sampleRate, std::max (10.0f, s.lowCutHz), qs[0]));
                c.hp2.setCoeffs (BiquadCoeffs::highPass (sampleRate, std::max (10.0f, s.lowCutHz), qs[1]));
            }
        if (s.bodyDb != current.bodyDb)
            for (auto& c : chans)
                c.body.setCoeffs (BiquadCoeffs::peak (sampleRate, 220.0, 0.8, s.bodyDb));
        if (s.presenceDb != current.presenceDb)
            for (auto& c : chans)
                c.presence.setCoeffs (BiquadCoeffs::peak (sampleRate, 3400.0, 0.9, s.presenceDb));
        if (s.airDb != current.airDb)
            for (auto& c : chans)
                c.air.setCoeffs (BiquadCoeffs::highShelf (sampleRate, std::min (11000.0, sampleRate * 0.4), 0.7, s.airDb));
        current = s;
    }

    void processLowCutAndBody (float* const* ch, int numCh, int n) noexcept
    {
        const bool cut = current.lowCutHz > 20.5f;
        for (int c = 0; c < numCh; ++c)
        {
            auto& st = chans[(size_t) c];
            for (int i = 0; i < n; ++i)
            {
                float x = ch[c][i];
                if (cut)
                    x = st.hp2.process (st.hp1.process (x));
                if (current.bodyDb != 0.0f)
                    x = st.body.process (x);
                ch[c][i] = x;
            }
        }
    }

    void processPresenceAndAir (float* const* ch, int numCh, int n) noexcept
    {
        for (int c = 0; c < numCh; ++c)
        {
            auto& st = chans[(size_t) c];
            for (int i = 0; i < n; ++i)
            {
                float x = ch[c][i];
                if (current.presenceDb != 0.0f)
                    x = st.presence.process (x);
                if (current.airDb != 0.0f)
                    x = st.air.process (x);
                ch[c][i] = x;
            }
        }
    }

private:
    struct Chan { Biquad hp1, hp2, body, presence, air; };
    double sampleRate = 48000.0;
    std::vector<Chan> chans;
    ToneSettings current;
};

// Mid/side width with the low end kept mono (below ~140 Hz) so widened vocals stay solid.
class StereoWidth
{
public:
    void prepare (double fs)
    {
        lowS.setCoeffs (BiquadCoeffs::lowPass (fs, 140.0, 0.7071));
        smoothed.reset (fs, 0.03, 1.0f);
    }
    void reset() { lowS.reset(); }
    void setWidth (float w) noexcept { smoothed.setTarget (clampValue (w, 0.0f, 2.0f)); }

    void process (float* l, float* r, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const float w = smoothed.next();
            const float m = 0.5f * (l[i] + r[i]);
            float s = 0.5f * (l[i] - r[i]);
            const float sLow = lowS.process (s);
            if(w==1.f)continue;
            s = sLow * std::min (1.0f, w) + (s - sLow) * w;
            l[i] = m + s;
            r[i] = m - s;
        }
    }

private:
    Biquad lowS;
    LinearSmoother smoothed;
};

} // namespace yt::dsp
