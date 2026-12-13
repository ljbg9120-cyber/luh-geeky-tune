// LuhGeekyTune - pitch-synchronous analysis marks (one per glottal period) for TD-PSOLA.
#pragma once

#include "HistoryBuffer.h"
#include "PitchDetector.h"


namespace yt::dsp
{
struct PitchMark
{
    double pos = 0.0;         // absolute input-sample position (fractional)
    float period = 0.0f;      // measured local period (voiced) or spacing (unvoiced), input samples
    float confidence = 0.0f;  // normalized cross-correlation of the alignment (voiced)
    bool voiced = false;
};

class PitchMarker
{
public:
    struct Settings
    {
        double unvoicedSpacingSeconds = 0.0025;
        double searchFraction = 0.12;  // +/- search range around the predicted period
        float minConfidence = 0.35f;   // below this the alignment is not trusted (nominal spacing)
        float unvoicedConfidence = 0.2f; // below this the waveform is not periodic: unvoiced mark
    };

    void prepare (double sampleRate, double minPeriodSamples, double maxPeriodSamples);
    void prepare (double sampleRate, double minPeriodSamples, double maxPeriodSamples, const Settings& settings);
    void reset();

    // Extend marks as far as the data allows. `signal` is the high-passed mono analysis signal at
    // the input rate; marks are only placed where the pitch track has information (<= trackLimit)
    // and where the alignment windows fit inside the signal history.
    void update (const HistoryBuffer& signal, const PitchTrack& track, double trackLimit);

    // Marks have monotonically increasing global ids; ids below firstId() were pruned.
    int64_t firstId() const noexcept { return baseId; }
    int64_t endId() const noexcept { return baseId + (int64_t) marks.size(); }
    bool empty() const noexcept { return marks.empty(); }
    const PitchMark& get (int64_t id) const noexcept { return marks[(size_t) (id - baseId)]; }
    bool valid (int64_t id) const noexcept { return id >= baseId && id < endId(); }

    // Id of the last mark with pos <= t, or firstId() - 1 if none.
    int64_t lastAtOrBefore (double t) const noexcept;
    // Id of the mark nearest to t (-1 when empty).
    int64_t nearest (double t) const noexcept;

    double horizon() const noexcept { return marks.empty() ? -1.0e18 : marks.back().pos; }
    double getUnvoicedSpacing() const noexcept { return unvoicedSpacing; }

    void pruneBefore (double t);

private:
    bool placeContinuation (const HistoryBuffer& signal, const PitchMark& last, float trackPeriod);
    bool placeOnset (const HistoryBuffer& signal, const PitchMark& last, float period, double probe);

    Settings settings;
    double fs = 48000.0;
    double minPeriod = 30.0, maxPeriod = 700.0, unvoicedSpacing = 240.0;
    int stride = 2;
    std::vector<float> refScratch;
    std::vector<double> nccScratch;
    Timeline<PitchMark> marks;
    int64_t baseId = 0;
};

} // namespace yt::dsp
