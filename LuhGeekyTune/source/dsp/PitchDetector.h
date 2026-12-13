// LuhGeekyTune - monophonic pitch detection (YIN with an FFT difference function) and the
// post-processed pitch track that the pitch-mark generator and tuner query.
#pragma once

#include "Biquad.h"
#include "Fft.h"


namespace yt::dsp
{
struct PitchFrame
{
    double time = 0.0;          // absolute input-sample position of the analysis centre
    float period = 0.0f;        // period in input samples (0 = no estimate)
    float aperiodicity = 1.0f;  // YIN CMNDF value at the chosen lag (0 = perfectly periodic)
    float levelDb = -120.0f;    // frame RMS
    bool voiced = false;
};

class PitchDetector
{
public:
    struct Settings
    {
        double minHz = 70.0;
        double maxHz = 1100.0;
        float voicingThreshold = 0.30f; // max aperiodicity that still counts as pitched
        float pickThreshold = 0.12f;    // YIN absolute threshold (first-dip rule)
        float gateDb = -58.0f;          // frames quieter than this are unvoiced
        double hopSeconds = 0.0025;
        bool live = false;
    };

    void prepare (double sampleRate, const Settings& settings);
    void reset();

    // Runtime-adjustable (no reallocation).
    void setVoicingThreshold (float v) noexcept { settings.voicingThreshold = v; }
    void setGateDb (float db) noexcept { settings.gateDb = db; }

    // Feed full-rate mono input; completed raw frames are appended to `out`.
    void process (const float* mono, int numSamples, std::vector<PitchFrame>& out);

    int getHopInputSamples() const noexcept { return hop * decimation; }
    // Worst-case distance (input samples) from the newest input sample to a frame centre.
    double getMaxCentreDelay() const noexcept { return (double) (window + tauMax) * decimation * 0.5 + decimation; }
    double getSampleRate() const noexcept { return fs; }
    const Settings& getSettings() const noexcept { return settings; }

private:
    void analyseFrame (std::vector<PitchFrame>& out);
    void pushAnalysisSample (float x);

    Settings settings;
    double fs = 48000.0, fa = 48000.0;
    int decimation = 1, decimationPhase = 0;
    int tauMin = 20, tauMax = 700, window = 700, fftOrder = 11, fftSize = 2048, hop = 192;
    int samplesSinceFrame = 0;
    int64_t analysisCount = 0; // number of analysis-rate samples received

    Biquad highPass1, highPass2;
    std::vector<Biquad> antiAlias;

    std::vector<float> ring; // analysis-rate history, length = window + tauMax
    int ringPos = 0;

    RealFft fft;
    std::vector<float> segA, segB, corr, cmndf, diff;
    std::vector<double> prefix;
    std::vector<std::complex<float>> specA, specB;

    float lastPeriodA = 0.0f; // last voiced lag (analysis samples)
    int framesSinceVoiced = 1000;
};

// Smoothed, queryable pitch track. Applies median-of-3 smoothing to voiced runs and
// voicing hysteresis (fills one-frame dropouts, removes one-frame blips).
class PitchTrack
{
public:
    void reset();
    void setGapFillThreshold (float maxAperiodicity) noexcept { gapFillAperiodicity = maxAperiodicity; }

    // Push raw frames in time order. Processed frames become queryable one frame later.
    void push (const PitchFrame& raw);

    bool empty() const noexcept { return frames.empty(); }
    double horizon() const noexcept { return frames.empty() ? -1.0 : frames.back().time; }
    double firstTime() const noexcept { return frames.empty() ? 0.0 : frames.front().time; }

    // Queries (times beyond the horizon use the latest frame).
    bool voicedAt (double t) const noexcept;
    float periodAt (double t) const noexcept; // 0 when unvoiced
    const PitchFrame* frameNear (double t) const noexcept;
    float levelAt (double t) const noexcept;

    // Frames strictly newer than `t`, for UI/diagnostics.
    template <typename Fn>
    void forEachSince (double t, Fn&& fn) const
    {
        if (frames.empty())
            return;
        size_t i = frames.front().time > t ? 0 : lowerIndex (t) + 1;
        for (; i < frames.size(); ++i)
            fn (frames[i]);
    }

    void pruneBefore (double t);

private:
    size_t lowerIndex (double t) const noexcept; // index of last frame with time <= t
    Timeline<PitchFrame> frames;
    PitchFrame pending[3];
    int pendingCount = 0;
    float gapFillAperiodicity = 0.45f;
};

} // namespace yt::dsp
