// LuhGeekyTune - 4x oversampled vocal saturation (tape / tube / fuzz).
// Live skips idle oversampling. Both paths retain the same 34-sample delay.
#pragma once

#include "../Biquad.h"

namespace yt::dsp
{
// Linear-phase half-band FIR (Kaiser-windowed sinc) used for 2x up/down sampling.
class HalfbandFir
{
public:
    static constexpr int kM = 23;                // taps span -kM..kM (odd kM keeps outer taps non-zero)
    static constexpr int kOddTaps = (kM + 1) / 2; // non-zero taps at odd offsets on one side

    HalfbandFir()
    {
        const double beta = 8.0;
        auto i0 = [] (double x) {
            double s = 1.0, t = 1.0;
            for (int k = 1; k < 40; ++k)
            {
                t *= (x / (2.0 * k)) * (x / (2.0 * k));
                s += t;
            }
            return s;
        };
        for (int j = 0; j < kOddTaps; ++j)
        {
            const int k = 2 * j + 1;                      // odd offset
            const double sinc = std::sin (kPi * k / 2.0) / (kPi * k / 2.0);
            const double r = (double) k / (kM + 1);
            const double w = i0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0 (beta);
            odd[(size_t) j] = (float) (0.5 * sinc * w);
        }
        // Normalise so the odd taps sum to 0.5 (DC gain of the half-band = 1 with centre 0.5).
        double sum = 0.0;
        for (float v : odd)
            sum += 2.0 * v;
        for (auto& v : odd)
            v = (float) (v * 0.5 / sum);
    }

    float tap (int j) const noexcept { return odd[(size_t) j]; }

private:
    std::array<float, kOddTaps> odd {};
};

// 2x interpolator (zero-stuffing + half-band, gain 2). With an odd half-length M the first
// output of each pair comes from the odd taps and the second is the input delayed by (M-1)/2.
class Upsampler2x
{
public:
    void reset() { hist.fill (0.0f); pos = 0; }
    void process (float x, float& first, float& second) noexcept
    {
        hist[(size_t) pos] = x;
        float acc = 0.0f;
        for (int d = 0; d < HalfbandFir::kOddTaps; ++d)
        {
            const float a = hist[(size_t) ((pos - d + kLen) % kLen)];
            const float b = hist[(size_t) ((pos - (HalfbandFir::kM - d) + kLen) % kLen)];
            acc += fir.tap (HalfbandFir::kOddTaps - 1 - d) * (a + b);
        }
        first = 2.0f * acc;
        second = hist[(size_t) ((pos - (HalfbandFir::kM - 1) / 2 + kLen) % kLen)];
        pos = (pos + 1) % kLen;
    }

private:
    static constexpr int kLen = HalfbandFir::kM + 2;
    HalfbandFir fir;
    std::array<float, kLen> hist {};
    int pos = 0;
};

// 2x decimator: filters the 2x stream and keeps every second sample.
class Downsampler2x
{
public:
    void reset() { hist.fill (0.0f); pos = 0; }
    float process (float even, float odd) noexcept
    {
        push (even);
        push (odd);
        // Output aligned to the centre tap (2*kM history at the 2x rate).
        const int centre = (pos - 1 - HalfbandFir::kM + 2 * kLen) % kLen;
        float acc = 0.5f * hist[(size_t) centre];
        for (int j = 0; j < HalfbandFir::kOddTaps; ++j)
        {
            const int k = 2 * j + 1;
            const float a = hist[(size_t) ((centre - k + 2 * kLen) % kLen)];
            const float b = hist[(size_t) ((centre + k) % kLen)];
            acc += fir.tap (j) * (a + b);
        }
        return acc;
    }

private:
    void push (float v) noexcept
    {
        hist[(size_t) pos] = v;
        pos = (pos + 1) % kLen;
    }
    static constexpr int kLen = 2 * HalfbandFir::kM + 2;
    HalfbandFir fir;
    std::array<float, kLen> hist {};
    int pos = 0;
};

class VocalDrive
{
public:
    enum class Mode { Tape = 0, Tube, Fuzz };

    void prepare (double fs, int numCh)
    {
        chans.assign ((size_t) numCh, Chan {});
        for (auto& c : chans)
            c.dc.setCoeffs (BiquadCoeffs::highPass (fs * 4.0, 12.0, 0.7071));
        amount.reset (fs, 0.03, 0.0f);
        reset();
    }
    void reset()
    {
        ready=2*kLatency;
        for (auto& c : chans)
        {
            c.up1.reset(); c.up2.reset();
            c.down2.reset(); c.down1.reset();
            c.carry = 0.0f; c.clean.fill(0); c.index=0;
            c.dc.reset();
        }
    }
    void setAmount (float a) noexcept { amount.setTarget (clampValue (a, 0.0f, 1.0f)); }
    void setMode (Mode m) noexcept { mode = m; }

    // Group delay of the linear-phase chain in base-rate samples, exactly 34 with the 4x-stage
    // re-pairing below (verified from the phase response by tests/unit/test_drive.cpp).
    static constexpr int kLatency = 34;

    // Latency (base-rate samples) introduced by the oversampling chain, measured at prepare time.
    static int measureLatency()
    {
        VocalDrive d;
        d.prepare (48000.0, 1);
        std::vector<float> x (256, 0.0f);
        x[0] = 1.0f;
        float* p[1] = { x.data() };
        d.process (p, 1, 256);
        int best = 0;
        for (int i = 1; i < 256; ++i)
            if (std::abs (x[(size_t) i]) > std::abs (x[(size_t) best]))
                best = i;
        return best;
    }

    void process (float* const* ch, int numCh, int n, bool live=false) noexcept
    {
        if(live && amount.getCurrent()==0.f && amount.getTarget()==0.f)
        {
            // Keep only the exact delay running on a clean recording channel.
            ready=0;
            for(int c=0;c<numCh;++c){
                auto& st=chans[(size_t)c];
                for(int i=0;i<n;++i){
                    std::swap(ch[c][i],st.clean[st.index]);
                    st.index=(st.index+1)%kLatency;
                }
            }
            return;
        }
        if(!ready){
            for(auto& st:chans){
                st.up1.reset(); st.up2.reset(); st.down1.reset(); st.down2.reset();
                st.carry=0.f; st.dc.reset();
            }
        }
        for (int i = 0; i < n; ++i)
        {
            // Refill FIR history before blending in a newly enabled drive.
            ready=std::min(2*kLatency,ready+1);
            const float a = amount.next();
            const float g = dbToGain (30.0f * a);              // up to +30 dB into the shaper
            const float ref = 0.25f;                            // level-matched at -12 dBFS
            const float norm = ref / shape (g * ref, a);
            const float blend = std::min (1.0f, a * 4.0f);
            for (int c = 0; c < numCh; ++c)
            {
                auto& st = chans[(size_t) c];
                float passthrough = st.clean[st.index];
                st.clean[st.index]=ch[c][i]; st.index=(st.index+1)%kLatency;
                float h0, h1;
                st.up1.process (ch[c][i], h0, h1);  // 2x stream: h0 then h1
                float q[4];
                st.up2.process (h0, q[0], q[1]);    // 4x stream: q0..q3 in time order
                st.up2.process (h1, q[2], q[3]);
                for (float& v : q)
                {
                    // Crossfade in the oversampled domain: exactly linear at zero amount.
                    // Only the saturated path is DC-blocked (the tube curve adds DC); the clean
                    // path stays untouched so zero drive is bit-for-bit linear phase.
                    const float wet = st.dc.process (shape (g * v, a) * norm);
                    v += blend * (wet - v);
                }
                // Re-pairing the 4x stream by one sample moves the decimator to the phase that makes
                // the chain's total latency exactly 34 samples (whole number), so dry/wet mixing
                // and bypass stay sample-aligned.
                const float d0 = st.down2.process (st.carry, q[0]);
                const float d1 = st.down2.process (q[1], q[2]);
                st.carry = q[3];
                const float colored=st.down1.process(d0,d1);
                const float fade=std::min(1.f,a*100.f)*float(std::max(0,ready-kLatency))/kLatency;
                ch[c][i]=fade==0 ? passthrough : passthrough+fade*(colored-passthrough);
            }
        }
    }

private:
    float shape (float u, float a) const noexcept
    {
        switch (mode)
        {
            case Mode::Tube:
            {
                const float bias = 0.25f * a;
                return std::tanh (u + bias) - std::tanh (bias);
            }
            case Mode::Fuzz:
            {
                const float v = clampValue (u, -1.5f, 1.5f);
                return v - v * v * v * (4.0f / 27.0f); // cubic soft clip, flat top at |u| >= 1.5
            }
            case Mode::Tape:
            default:
                return std::tanh (u);
        }
    }

    struct Chan
    {
        Upsampler2x up1, up2;
        Downsampler2x down2, down1;
        Biquad dc;
        std::array<float,kLatency> clean{};
        int index=0;
        float carry = 0.0f;
    };
    std::vector<Chan> chans;
    LinearSmoother amount;
    Mode mode = Mode::Tape;
    int ready=2*kLatency;
};

} // namespace yt::dsp
