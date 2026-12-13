// LuhGeekyTune - keys, scales and note sets (12-bit pitch-class masks).
#pragma once

#include "DspCommon.h"

namespace yt::dsp
{
using NoteMask = uint16_t; // bit n set = pitch class n (C = 0) allowed
constexpr NoteMask kAllNotes = 0x0FFF;

enum class ScaleId : int
{
    Chromatic = 0,
    Major,
    Minor,
    HarmonicMinor,
    MelodicMinor,
    Dorian,
    Phrygian,
    Lydian,
    Mixolydian,
    Locrian,
    MajorPentatonic,
    MinorPentatonic,
    Blues,
    PhrygianDominant,
    HungarianMinor,
    DoubleHarmonic,
    Count
};

struct ScaleDefinition
{
    const char* name;
    const char* shortName;
    NoteMask intervals; // relative to C
};

const ScaleDefinition& getScaleDefinition (ScaleId id) noexcept;
int getNumScales() noexcept;

const char* noteName (int pitchClass) noexcept;      // "C", "C#", ...
const char* noteNameFlat (int pitchClass) noexcept;  // "C", "Db", ...

NoteMask rotateMask (NoteMask relative, int root) noexcept;
NoteMask scaleMask (int root, ScaleId scale) noexcept;
inline bool maskHas (NoteMask m, int midiNote) noexcept { return (m >> (((midiNote % 12) + 12) % 12)) & 1; }
inline int countNotes (NoteMask m) noexcept
{
    int c = 0;
    for (int i = 0; i < 12; ++i)
        c += (m >> i) & 1;
    return c;
}

// Nearest allowed MIDI note to a fractional MIDI pitch. An empty mask means chromatic.
int nearestNote (double midi, NoteMask mask) noexcept;

// Move `steps` allowed notes up (positive) or down from `note` (snapped to the mask first).
int stepInScale (int note, int steps, NoteMask mask) noexcept;

} // namespace yt::dsp
