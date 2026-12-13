#include "Scale.h"

namespace yt::dsp
{
namespace
{
    constexpr NoteMask bits (std::initializer_list<int> notes)
    {
        NoteMask m = 0;
        for (int n : notes)
            m = (NoteMask) (m | (1u << n));
        return m;
    }

    const ScaleDefinition scales[] = {
        { "Chromatic", "Chrom", kAllNotes },
        { "Major", "Maj", bits ({ 0, 2, 4, 5, 7, 9, 11 }) },
        { "Minor", "Min", bits ({ 0, 2, 3, 5, 7, 8, 10 }) },
        { "Harmonic Minor", "HMin", bits ({ 0, 2, 3, 5, 7, 8, 11 }) },
        { "Melodic Minor", "MMin", bits ({ 0, 2, 3, 5, 7, 9, 11 }) },
        { "Dorian", "Dor", bits ({ 0, 2, 3, 5, 7, 9, 10 }) },
        { "Phrygian", "Phry", bits ({ 0, 1, 3, 5, 7, 8, 10 }) },
        { "Lydian", "Lyd", bits ({ 0, 2, 4, 6, 7, 9, 11 }) },
        { "Mixolydian", "Mixo", bits ({ 0, 2, 4, 5, 7, 9, 10 }) },
        { "Locrian", "Loc", bits ({ 0, 1, 3, 5, 6, 8, 10 }) },
        { "Major Pentatonic", "MajPent", bits ({ 0, 2, 4, 7, 9 }) },
        { "Minor Pentatonic", "MinPent", bits ({ 0, 3, 5, 7, 10 }) },
        { "Blues", "Blues", bits ({ 0, 3, 5, 6, 7, 10 }) },
        { "Phrygian Dominant", "PhryDom", bits ({ 0, 1, 4, 5, 7, 8, 10 }) },
        { "Hungarian Minor", "HungMin", bits ({ 0, 2, 3, 6, 7, 8, 11 }) },
        { "Double Harmonic", "DblHarm", bits ({ 0, 1, 4, 5, 7, 8, 11 }) },
    };
    static_assert (sizeof (scales) / sizeof (scales[0]) == (size_t) ScaleId::Count, "scale table size");

    const char* sharpNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const char* flatNames[] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };

    inline int pc (int n) noexcept { return ((n % 12) + 12) % 12; }
} // namespace

const ScaleDefinition& getScaleDefinition (ScaleId id) noexcept
{
    const int i = clampValue ((int) id, 0, (int) ScaleId::Count - 1);
    return scales[i];
}

int getNumScales() noexcept { return (int) ScaleId::Count; }

const char* noteName (int pitchClass) noexcept { return sharpNames[pc (pitchClass)]; }
const char* noteNameFlat (int pitchClass) noexcept { return flatNames[pc (pitchClass)]; }

NoteMask rotateMask (NoteMask relative, int root) noexcept
{
    NoteMask out = 0;
    for (int i = 0; i < 12; ++i)
        if ((relative >> i) & 1)
            out = (NoteMask) (out | (1u << pc (i + root)));
    return out;
}

NoteMask scaleMask (int root, ScaleId scale) noexcept
{
    return rotateMask (getScaleDefinition (scale).intervals, root);
}

int nearestNote (double midi, NoteMask mask) noexcept
{
    if ((mask & kAllNotes) == 0 || (mask & kAllNotes) == kAllNotes)
        return (int) std::lround (midi);

    const int centre = (int) std::lround (midi);
    int best = centre;
    double bestDist = 1e9;
    for (int d = -7; d <= 7; ++d)
    {
        const int n = centre + d;
        if (! maskHas (mask, n))
            continue;
        const double dist = std::abs (midi - (double) n);
        if (dist < bestDist)
        {
            bestDist = dist;
            best = n;
        }
    }
    return best;
}

int stepInScale (int note, int steps, NoteMask mask) noexcept
{
    if ((mask & kAllNotes) == 0)
        mask = kAllNotes;
    int n = nearestNote ((double) note, mask);
    const int dir = steps > 0 ? 1 : -1;
    for (int s = 0; s != steps; s += dir)
    {
        int guard = 0;
        do
        {
            n += dir;
        } while (! maskHas (mask, n) && ++guard < 12);
    }
    return n;
}

} // namespace yt::dsp
