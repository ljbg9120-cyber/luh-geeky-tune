#include "PitchMarker.h"

namespace yt::dsp
{
void PitchMarker::prepare (double sampleRate, double minP, double maxP)
{
    prepare (sampleRate, minP, maxP, Settings {});
}

void PitchMarker::prepare (double sampleRate, double minP, double maxP, const Settings& s)
{
    settings = s;
    fs = sampleRate;
    minPeriod = std::max (4.0, minP);
    maxPeriod = std::max (minPeriod * 2.0, maxP);
    unvoicedSpacing = std::max (16.0, std::round (s.unvoicedSpacingSeconds * fs));
    stride = std::max (1, (int) std::lround (fs / 24000.0));
    refScratch.assign ((size_t) (maxPeriod / stride) + 16, 0.0f);
    nccScratch.assign ((size_t) (maxPeriod * 1.2) + 16, 0.0);
    reset();
}

void PitchMarker::reset()
{
    marks.clear();
    baseId = 0;
}

void PitchMarker::update (const HistoryBuffer& signal, const PitchTrack& track, double trackLimit)
{
    if (track.empty())
        return;

    if (marks.empty())
    {
        const double start = std::max (track.firstTime(), (double) signal.begin() + maxPeriod + 16.0);
        if (start > trackLimit)
            return;
        marks.push_back ({ start, (float) unvoicedSpacing, 0.0f, false });
    }

    for (int guard = 0; guard < 8192; ++guard)
    {
        const PitchMark last = marks.back();
        const double step = last.voiced ? (double) last.period : unvoicedSpacing;
        const double probe = last.pos + step;

        // Voiced runs may continue past the confirmed track horizon: the cross-correlation
        // check itself rejects non-periodic signal (it then places an unvoiced mark).
        // Onsets and unvoiced stretches wait for the track to confirm voicing.
        const bool beyondTrack = probe > trackLimit;
        if (beyondTrack && ! last.voiced)
            break;

        const bool voiced = track.voicedAt (probe);
        const float period = voiced ? track.periodAt (probe) : 0.0f;

        if (voiced && period >= minPeriod && period <= maxPeriod)
        {
            const bool placed = last.voiced ? placeContinuation (signal, last, period)
                                            : placeOnset (signal, last, period, probe);
            if (! placed)
                break; // waiting for more input
        }
        else
        {
            if (beyondTrack)
                break; // the stale frame says unvoiced: wait for confirmation
            marks.push_back ({ last.pos + (last.voiced ? std::min ((double) last.period, unvoicedSpacing) : unvoicedSpacing),
                               (float) unvoicedSpacing, 0.0f, false });
        }
    }
}

bool PitchMarker::placeContinuation (const HistoryBuffer& signal, const PitchMark& last, float trackPeriod)
{
    const double sf = settings.searchFraction;
    const double lastPeriod = last.period;
    double lo, hi;
    if (std::abs (trackPeriod - lastPeriod) < 0.3 * lastPeriod)
    {
        lo = std::min ((double) trackPeriod, lastPeriod) * (1.0 - sf);
        hi = std::max ((double) trackPeriod, lastPeriod) * (1.0 + sf);
    }
    else
    {
        lo = trackPeriod * (1.0 - sf);
        hi = trackPeriod * (1.0 + sf);
    }
    lo = std::max (lo, minPeriod);
    hi = std::min (hi, maxPeriod);

    const int half = std::max (4, (int) std::lround (0.5 * trackPeriod));
    const int64_t rc = (int64_t) std::llround (last.pos);
    const int64_t cLo = (int64_t) std::ceil (last.pos + lo);
    const int64_t cHi = (int64_t) std::floor (last.pos + hi);

    if (cHi + half + 2 >= signal.end())
        return false;

    if (rc - half < signal.begin() || cHi < cLo || (size_t) (cHi - cLo + 3) > nccScratch.size())
    {
        marks.push_back ({ last.pos + trackPeriod, trackPeriod, 0.0f, true });
        return true;
    }

    // Cache the reference period (centred on the previous mark).
    int nRef = 0;
    double refEnergy = 0.0;
    for (int k = -half; k < half; k += stride)
    {
        const float r = signal.atUnchecked (rc + k);
        refScratch[(size_t) nRef++] = r;
        refEnergy += (double) r * r;
    }

    double best = -2.0;
    int64_t bestC = cLo;
    for (int64_t c = cLo - 1; c <= cHi + 1; ++c)
    {
        double dot = 0.0, energy = 0.0;
        int j = 0;
        for (int k = -half; k < half; k += stride, ++j)
        {
            const float s = signal.atUnchecked (c + k);
            dot += (double) refScratch[(size_t) j] * s;
            energy += (double) s * s;
        }
        const double ncc = dot / std::sqrt (refEnergy * energy + 1e-24);
        nccScratch[(size_t) (c - (cLo - 1))] = ncc;
        if (c >= cLo && c <= cHi && ncc > best)
        {
            best = ncc;
            bestC = c;
        }
    }

    if (best < settings.unvoicedConfidence)
    {
        // The waveform stopped repeating (consonant, breath, noise): treat as unvoiced so the
        // synthesis passes it through untouched instead of imposing a fake period on it.
        marks.push_back ({ last.pos + std::min ((double) trackPeriod, unvoicedSpacing), (float) unvoicedSpacing, 0.0f, false });
        return true;
    }

    double newPos;
    if (best < settings.minConfidence)
    {
        newPos = last.pos + trackPeriod;
    }
    else
    {
        const size_t i = (size_t) (bestC - (cLo - 1));
        const double y0 = nccScratch[i - 1], y1 = nccScratch[i], y2 = nccScratch[i + 1];
        const double denom = y0 - 2.0 * y1 + y2;
        const double delta = denom < -1e-12 ? clampValue (0.5 * (y0 - y2) / denom, -0.5, 0.5) : 0.0;
        newPos = (double) bestC + delta + (last.pos - (double) rc);
    }

    const double measured = clampValue (newPos - last.pos, minPeriod * 0.8, maxPeriod * 1.2);
    marks.push_back ({ last.pos + measured, (float) measured, (float) std::max (0.0, best), true });
    return true;
}

bool PitchMarker::placeOnset (const HistoryBuffer& signal, const PitchMark& last, float period, double probe)
{
    const double lo = std::max (last.pos + 0.5 * unvoicedSpacing, probe - 0.5 * period);
    const double hi = std::max (lo + 1.0, probe + 0.5 * period);
    const int h = std::max (2, (int) (period / 8.0f));
    const int64_t a = (int64_t) std::ceil (lo), b = (int64_t) std::floor (hi);

    if (b + h + 2 >= signal.end())
        return false;

    if (a - h < signal.begin())
    {
        marks.push_back ({ probe, period, 0.0f, true });
        return true;
    }

    // Place the first mark of a voiced run on the strongest local energy (the glottal pulse).
    double sum = 0.0;
    for (int64_t k = a - h; k <= a + h; ++k)
    {
        const double v = signal.atUnchecked (k);
        sum += v * v;
    }
    double bestSum = -1.0;
    int64_t bestC = a;
    for (int64_t c = a; c <= b; ++c)
    {
        if (sum > bestSum)
        {
            bestSum = sum;
            bestC = c;
        }
        const double add = signal.atUnchecked (c + h + 1), sub = signal.atUnchecked (c - h);
        sum += add * add - sub * sub;
    }

    marks.push_back ({ (double) bestC, period, 0.5f, true });
    return true;
}

int64_t PitchMarker::lastAtOrBefore (double t) const noexcept
{
    if (marks.empty() || marks.front().pos > t)
        return baseId - 1;
    size_t lo = 0, hi = marks.size();
    while (hi - lo > 1)
    {
        const size_t mid = (lo + hi) / 2;
        if (marks[mid].pos <= t)
            lo = mid;
        else
            hi = mid;
    }
    return baseId + (int64_t) lo;
}

int64_t PitchMarker::nearest (double t) const noexcept
{
    if (marks.empty())
        return -1;
    const int64_t i = lastAtOrBefore (t);
    if (i < baseId)
        return baseId;
    if (i + 1 < endId() && std::abs (get (i + 1).pos - t) < std::abs (get (i).pos - t))
        return i + 1;
    return i;
}

void PitchMarker::pruneBefore (double t)
{
    while (marks.size() > 3 && marks[2].pos < t)
    {
        marks.pop_front();
        ++baseId;
    }
}

} // namespace yt::dsp
