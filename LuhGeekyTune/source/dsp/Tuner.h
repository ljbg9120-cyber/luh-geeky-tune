// LuhGeekyTune - the tuning "brain": decides target notes per pitch mark and produces the
// output pitch curve (MetaTune-style Speed / Amount / Sustain / Note Stabilizer, plus Flex,
// negative-speed anticipation, vibrato, spring "warble" transitions and MIDI targets).
#pragma once

#include "PitchMarker.h"
#include "Scale.h"


namespace yt::dsp
{
struct TunerSettings
{
    float speedMs = 0.0f;        // -4 .. 400. Negative = anticipate note changes (harder than hard)
    float amount = 1.0f;         // 0 .. 1
    float sustain = 0.0f;        // -1 .. 1 (held notes retune slower .. faster)
    float flex = 0.0f;           // 0 .. 1 (only correct notes already close to the target)
    float stabilizerMs = 0.0f;   // 0 = off, else minimum note length that may become a target
    float transpose = 0.0f;      // semitones, applied before snapping (output stays in key)
    float a4 = 440.0f;           // reference pitch
    NoteMask mask = kAllNotes;   // allowed pitch classes (scale + keyboard toggles)
    float grip = 0;
    float hysteresis = 0.12f;    // semitones of hysteresis between neighbouring targets
    float vibratoCents = 0.0f;
    float vibratoRateHz = 5.5f;
    float vibratoDelayMs = 250.0f;
    float springAmount = 0.0f;   // 0 .. 1 : damped-spring overshoot on note changes
    float springRateHz = 9.0f;   // natural frequency of that spring
    NoteMask chordMask = 0;
    float glideMs = 0;
    NoteMask midiMask = 0;       // held MIDI pitch classes (0 = none) override the scale
    int midiExactNote = -1;      // >= 0 : exact MIDI target note (melody mode)
};

struct TunerPoint
{
    double time = 0.0;           // input-timeline position (a pitch mark)
    float midiIn = 0.0f;         // detected pitch + transpose (MIDI)
    float midiOut = 0.0f;        // corrected output pitch (MIDI)
    float appliedSpeedMs = 0.0f; // effective retune time after Sustain (for the UI gauge)
    int16_t targetNote = -1;
    bool voiced = false;
};

class Tuner
{
public:
    static constexpr double kMaxAnticipationMs = 4.0; // MetaTune goes to -3 ms; we allow -4

    void prepare (double sampleRate);
    void reset();
    void setSettings (const TunerSettings& s) noexcept { settings = s; }
    const TunerSettings& getSettings() const noexcept { return settings; }

    // Consume newly placed marks. Decisions are made only once the required lookahead
    // (stabilizer window + anticipation) is covered by marks up to markHorizon.
    void update (const PitchMarker& marks, double markHorizon);

    // Output pitch at time t. Returns false when t falls in an unvoiced region.
    bool outputAt (double t, float& midiOut) const noexcept;
    // Interpolated detected input pitch (+ transpose) at t; uses the nearest voiced point.
    float inputAt (double t) const noexcept;
    const TunerPoint* pointNear (double t) const noexcept;

    double horizon() const noexcept { return outputs.empty() ? -1.0e18 : outputs.back().time; }
    int64_t getUnderruns() const noexcept { return underruns; }
    double getMaxOvershoot() const noexcept { return maxOvershoot; } // samples

    // Lookahead (input samples) the tuner needs beyond a mark before it can output it.
    double getRequiredLookaheadSamples (float stabilizerMs) const noexcept;

    template <typename Fn>
    void forEachOutputSince (double t, Fn&& fn) const
    {
        size_t i=outputs.size();
        while (i && outputs[i-1].time>t) --i;
        for (;i<outputs.size();++i) fn(outputs[i]);
    }

    void pruneBefore (double t);

private:
    struct MarkInfo
    {
        double time = 0.0;
        float midiShifted = 0.0f; // input pitch + transpose
        int candidate = -1;       // nearest allowed note (no hysteresis)
        int exact = -1;
        NoteMask allowed = 0;
        int decided = -1;         // stabilised target note
        bool voiced = false;
    };

    NoteMask effectiveMask() const noexcept;
    void stageA (const PitchMarker& marks);
    void stageB (double markHorizon);
    void stageC (double decisionHorizon);
    float springStep (float target, double dtSeconds) noexcept;
    float tauSeconds (double heldSeconds) const noexcept;

    TunerSettings settings;
    double fs = 48000.0;
    int64_t nextMarkId = 0;
    Timeline<MarkInfo> infos;
    size_t decidedCount = 0, outputCount = 0; // indices into infos
    Timeline<TunerPoint> outputs;

    // Stage B state
    int pendingNote = -1;
    double pendingSince = 0.;
    int currentNote = -1;
    double lastVoicedB = -1.0e18;

    // Stage C state
    float correction = 0.0f;
    int lastTarget = -1;
    double noteStart = 0.0, lastVoicedC = -1.0e18, lastOutTime = 0.0;
    float springPos = 0.0f, springVel = 0.0f;
    bool springInit = false;
    mutable int64_t underruns = 0;
    mutable double maxOvershoot = 0.0;
};

} // namespace yt::dsp
