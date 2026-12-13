// LuhGeekyTune - every user-facing processing value in one plain struct. The plugin layer fills it
// from its parameters once per block; the DSP never touches framework types.
#pragma once

#include "Scale.h"

namespace yt::dsp
{
struct VocalParams
{
    // ---- Tune ------------------------------------------------------------------------------
    float speedMs = 0.0f;          // -4 .. 400
    float amount = 1.0f;           // 0 .. 1
    float sustain = 0.0f;          // -1 .. 1
    float flex = 0.0f;             // 0 .. 1
    float grip = .24f, clarity = .85f;
    int keyRoot = 9;               // 0 = C
    int scale = (int) ScaleId::Minor;
    NoteMask noteToggles = 0;      // pitch classes flipped on/off on the keyboard (manual key only)
    int keyMode = 0;               // 0 manual, 1 auto (BEAT LOCK: sidechain, else vocal)
    int midiMode = 0;              // 0 off, 1 held notes are the targets, 2 melody (exact notes)
    float transpose = 0.0f;        // semitones
    float fineCents = 0.0f;        // -100 .. 100
    float a4 = 440.0f;             // reference pitch
    float vibratoCents = 0.0f, vibratoRateHz = 5.5f, vibratoDelayMs = 250.0f;
    float springAmount = 0.0f;     // "warble" (surprise): spring overshoot on note changes
    float springRateHz = 9.0f;

    // ---- Voice -----------------------------------------------------------------------------
    float formantSemis = 0.0f;     // -12 .. 12
    float formantFollow = 0.0f;    // 0 .. 1 (1 = formants move with the pitch: chipmunk/demon)
    float octDownLevel = 0.0f, octDownFormant = -2.0f;
    float octUpLevel = 0.0f, octUpFormant = 2.0f;
    int harm1Steps = 2;            // scale steps (+2 = a third up in the scale)
    float harm1Level = 0.0f;
    int harm2Steps = -3;
    float harm2Level = 0.0f;
    float doubleAmount = 0.0f;     // 0 .. 1
    float doubleWidth = 0.8f;      // 0 .. 1
    float crowd = 0.0f;            // 0 .. 1 (surprise: ad-lib crowd multiplier)

    // ---- Chain -----------------------------------------------------------------------------
    float lowCutHz = 90.0f;
    float bodyDb = 0.0f, presenceDb = 2.0f, airDb = 2.5f;
    float deEss = 0.35f, comp = 0.45f;
    float drive = 0.0f;
    int driveMode = 0;             // 0 tape, 1 tube, 2 fuzz

    // ---- Space -----------------------------------------------------------------------------
    float delayMix = 0.0f, delayFeedback = 0.35f;
    int delayDivision = 5;
    bool delayPingPong = true;
    float throwMix = 0.0f;
    int throwDivision = 8;
    float throwPitch = 0.0f;       // semitones (0 = the vocal itself)
    float reverbMix = 0.12f, reverbSize = 0.45f, reverbDamping = 0.5f, reverbPredelayMs = 20.0f;

    // ---- Ad-lib FX -------------------------------------------------------------------------
    float stutterAmount = 0.0f;
    int stutterDivision = 2, stutterRepeats = 2;
    float filterMix = 0.0f;
    int filterType = 1;
    float filterCutoffHz = 1200.0f, filterResonance = 0.4f, filterLfoDepth = 0.0f;
    int filterLfoDivision = 8;
    float crushMix = 0.0f, crushBits = 8.0f, crushDownsample = 4.0f;
    float panDepth = 0.0f;
    int panDivision = 6;
    bool tremolo = false;

    // ---- Output ----------------------------------------------------------------------------
    float width = 1.0f;            // 0 .. 2
    float mix = 1.0f;              // dry/wet
    float outputDb = 0.0f;
    bool tuneOnly = false;
    bool bypass = false;
    bool safetyClip = true;

    bool chordLock = false;
    int switchMode = 0; // manual, alternate, per-phrase, held MIDI
    float altColor = -3, altShift = -5, altLayer = .22f, altTone = -2, morphMs = 65;
    float vocoder = 0, glideMs = 0;

    // ---- Detection -------------------------------------------------------------------------
    float sensitivity = 0.5f;      // 0 .. 1: how eagerly breathy/noisy sounds count as pitched
};

// Structural settings: changing them re-prepares the engine and changes the latency.
struct VocalStructure
{
    int voiceRange = 1;            // 0 high (100 Hz+), 1 mid (80 Hz+), 2 low (60 Hz+)
    int stabilizer = 0;            // 0 off, 1 short 40 ms, 2 mid 80 ms, 3 long 200 ms

    bool live = false;
    int route = 0;            // 0 vocal, 1 post-limiter dry + reverb, 2 wet-only FX return
    double minHz() const noexcept { return voiceRange == 0 ? 100.0 : (voiceRange == 2 ? 60.0 : 80.0); }
    float stabilizerMs() const noexcept
    {
        static const float ms[4] = { 0.0f, 40.0f, 80.0f, 200.0f };
        return live ? 0.0f : ms[stabilizer < 0 || stabilizer > 3 ? 0 : stabilizer];
    }
    bool operator== (const VocalStructure& o) const noexcept { return route==o.route && (route!=0 || (voiceRange==o.voiceRange && live==o.live && (live || stabilizer==o.stabilizer))); }
    bool operator!= (const VocalStructure& o) const noexcept { return ! (*this == o); }
};

// Host transport information used by the tempo-synced effects.
struct HostInfo
{
    double bpm = 120.0;
    bool playing = false;
};

} // namespace yt::dsp
