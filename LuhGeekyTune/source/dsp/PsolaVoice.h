// LuhGeekyTune - TD-PSOLA synthesis voice.
//
// A voice re-synthesises the input from pitch-synchronous grains taken at the analysis
// marks. Voiced grains are placed one *output* period apart, which sets the output pitch
// exactly. Unvoiced grains read the input at their own position ("identity" grains) with
// complementary windows, so consonants and breaths pass through untouched. Several voices
// (main, octave layers, harmonies, doubles) share one analysis.
#pragma once

#include "HistoryBuffer.h"
#include "PitchMarker.h"

namespace yt::dsp
{
struct VoiceTarget
{
    bool voiced = false;      // false = identity grain (no pitch change)
    double outPeriod = 0.0;   // absolute output period in samples (voiced)
    double shiftSemis = 0.0;  // pitch shift relative to the input at this point (voiced)
    float hardness = 1.0f;    // 1 = use outPeriod exactly (flat hard tune); 0 = shift the local
                              // input period by shiftSemis (keeps natural micro-variation)
    float formant = 1.0f;     // formant factor: >1 raises formants (grain resampling)
    float gain = 1.0f;        // linear gain applied to this grain
    double timeOffset = 0.0;  // read the input this many samples in the past (>= 0)
};

class VoiceTargetProvider
{
public:
    virtual ~VoiceTargetProvider() = default;
    // Called once per grain, in increasing time order, with the grain's output-timeline centre.
    virtual VoiceTarget targetAt (double t) = 0;
};

class PsolaVoice
{
public:
    void prepare (int numChannels, double sampleRate, double maxPeriodSamples, int maxBlockSize);
    void reset (double startTime);

    // Render the output timeline [t0, t0 + n). `inputs` holds one history per channel.
    // Output is written (not added) to out[ch][0..n).
    void render (int64_t t0, int n, const HistoryBuffer* const* inputs, const PitchMarker& marks,
                 VoiceTargetProvider& provider, float* const* out);

    int getNumChannels() const noexcept { return numChannels; }
    // Earliest input position this voice may still read (for pruning shared analysis data).
    double getOldestNeededTime() const noexcept;
    int64_t getUnderruns() const noexcept { return underruns; }
    int64_t getLateSamples() const noexcept { return lateSamples; }
    double getMaxExtent() const noexcept { return maxExtent; }

private:
    struct Grain
    {
        double centre = 0.0;      // output timeline
        double src = 0.0;         // input position read at the grain centre
        double left = 2.0, right = 2.0; // window half-lengths (output samples)
        double outPeriod = 0.0;
        double timeOffset = 0.0;
        double nextCentre = 0.0;  // where the following grain is centred
        float formant = 1.0f;
        float gain = 1.0f;
        bool voiced = false;
        bool locked = false;      // sits exactly on its analysis mark with the analysis period
    };

    Grain makeGrain (double centre, const Grain& previous, const PitchMarker& marks, VoiceTargetProvider& provider);
    double nextCentreAfter (const Grain& g, const PitchMarker& marks) const;
    void addGrain (const Grain& g, const HistoryBuffer* const* inputs);

    int numChannels = 1;
    double fs = 48000.0, maxPeriod = 700.0, maxExtent = 1750.0, unvoicedSpacing = 240.0;
    std::vector<std::vector<float>> acc;
    int64_t accMask = 0;
    int64_t emittedUpTo = 0;

    Grain lastAdded, pending;
    double nextCentre = 0.0;
    bool pendingMade = false;
    int64_t underruns = 0, lateSamples = 0;
};

} // namespace yt::dsp
