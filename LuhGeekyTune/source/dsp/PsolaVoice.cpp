#include "PsolaVoice.h"

namespace yt::dsp
{
void PsolaVoice::prepare (int channels, double sampleRate, double maxPeriodSamples, int maxBlockSize)
{
    numChannels = std::max (1, channels);
    fs = sampleRate;
    maxPeriod = std::max (8.0, maxPeriodSamples);
    maxExtent = 2.5 * maxPeriod;
    unvoicedSpacing = std::max (8.0, std::round (0.0025 * fs));
    const int size = nextPowerOfTwo (maxBlockSize + (int) (4.0 * maxExtent) + 1024);
    acc.assign ((size_t) numChannels, std::vector<float> ((size_t) size, 0.0f));
    accMask = size - 1;
    reset (0.0);
}

void PsolaVoice::reset (double startTime)
{
    for (auto& ch : acc)
        std::fill (ch.begin(), ch.end(), 0.0f);
    // A virtual silent grain at startTime; the first real grain fades in from there.
    lastAdded = Grain {};
    lastAdded.centre = startTime;
    lastAdded.src = startTime;
    lastAdded.right = unvoicedSpacing;
    lastAdded.nextCentre = startTime + unvoicedSpacing;
    lastAdded.voiced = false;
    nextCentre = startTime + unvoicedSpacing;
    pendingMade = false;
    emittedUpTo = (int64_t) std::floor (startTime);
    underruns = lateSamples = 0;
}

double PsolaVoice::getOldestNeededTime() const noexcept
{
    const double ref = pendingMade ? std::min (pending.src, lastAdded.src) : lastAdded.src;
    return ref - 2.0 * maxExtent - 64.0;
}

double PsolaVoice::nextCentreAfter (const Grain& g, const PitchMarker& marks) const
{
    if (g.voiced)
        return g.centre + g.outPeriod;

    // Unvoiced: if a voiced run starts within the next spacing, start exactly on its first mark
    // so the first pitched grain continues the identity signal without a phase jump.
    // Windows of consecutive identity grains tile the timeline without gaps:
    // (src + m, src + spacing + m] with m = minimum spacing.
    const double m = 0.3 * unvoicedSpacing;
    const double srcFrom = g.src + m;
    const double srcTo = g.src + unvoicedSpacing + m;
    for (int64_t id = marks.lastAtOrBefore (srcFrom) + 1; marks.valid (id) && marks.get (id).pos <= srcTo; ++id)
        if (marks.get (id).voiced)
            return g.centre + (marks.get (id).pos - g.src);
    return g.centre + unvoicedSpacing;
}

PsolaVoice::Grain PsolaVoice::makeGrain (double centre, const Grain& prev, const PitchMarker& marks, VoiceTargetProvider& provider)
{
    const VoiceTarget tg = provider.targetAt (centre);
    Grain g;
    g.centre = centre;
    g.gain = tg.gain;
    g.formant = clampValue (tg.formant, 0.25f, 4.0f);
    g.timeOffset = std::max (0.0, tg.timeOffset);

    if (tg.voiced && tg.outPeriod > 1.0 && ! marks.empty())
    {
        const double srcTime = centre - g.timeOffset;
        const int64_t id = marks.lastAtOrBefore (srcTime + 0.5);
        if (marks.valid (id) && marks.valid (id - 1) && marks.get (id).voiced)
        {
            const PitchMark& a = marks.get (id);
            const double leftA = clampValue (a.pos - marks.get (id - 1).pos, 2.0, 1.25 * maxPeriod);
            double rightA = a.period;
            if (marks.valid (id + 1))
                rightA = marks.get (id + 1).pos - a.pos;
            else
                ++underruns; // analysis not that far yet: assume the period continues
            rightA = clampValue (rightA, 2.0, 1.25 * maxPeriod);
            const double spacing = centre - prev.centre;

            g.voiced = true;
            g.src = a.pos;

            // Output period: absolute target (exact, flat) blended with the local input period
            // shifted by the requested amount (natural). Hardness 0 with no shift reproduces the
            // analysis period exactly.
            const double absolute = clampValue (tg.outPeriod, fs / 2500.0, 3.0 * maxPeriod);
            const double relative = clampValue (rightA * std::pow (2.0, -tg.shiftSemis / 12.0), fs / 2500.0, 3.0 * maxPeriod);
            const double h = clampValue ((double) tg.hardness, 0.0, 1.0);
            g.outPeriod = h >= 0.999 ? absolute : (h <= 0.001 ? relative : std::exp (h * std::log (absolute) + (1.0 - h) * std::log (relative)));
            g.left = prev.voiced ? std::min (spacing, leftA / g.formant) : spacing;
            g.right = std::min (g.outPeriod, rightA / g.formant);
            g.left = clampValue (g.left, 2.0, maxExtent);
            g.right = clampValue (g.right, 2.0, maxExtent);
            g.nextCentre = g.centre + g.outPeriod;

            // Mark lock: when this grain sits on its own mark and keeps the analysis period, chain
            // the next grain onto the next mark exactly, so in-tune passages are reconstructed
            // sample-for-sample instead of drifting by fractions of a sample per period.
            if (marks.valid (id + 1) && g.formant == 1.0f && std::abs (g.outPeriod - rightA) <= 0.001 * rightA)
            {
                const double displacement = srcTime - a.pos; // in [-0.5, period)
                if (std::abs (displacement) < 0.01)
                {
                    g.locked = true;
                    g.outPeriod = rightA;
                    g.right = std::min (g.right, rightA);
                    g.nextCentre = marks.get (id + 1).pos + g.timeOffset;
                }
                else
                {
                    // No correction needed but the grains drifted off the marks (e.g. after a
                    // corrected passage): glide back by at most 0.2 % of a period per grain
                    // (about 3 cents) until the lock re-engages.
                    const double toNext = marks.get (id + 1).pos - srcTime;
                    const double nearestOffset = displacement <= toNext ? displacement : -toNext;
                    const double nudge = clampValue (nearestOffset, -0.002 * g.outPeriod, 0.002 * g.outPeriod);
                    g.nextCentre = g.centre + g.outPeriod - nudge;
                }
            }

            // Keep loudness constant: more (or fewer) pulses per second at the same pulse energy.
            const double inPeriod = 0.5 * (leftA + rightA);
            g.gain *= (float) std::sqrt (clampValue (g.outPeriod / inPeriod, 0.25, 4.0));
            return g;
        }
    }

    // Identity grain: reads the input at its own position, windows are complementary with the
    // neighbours so consecutive identity grains reconstruct the input exactly.
    g.voiced = false;
    if (prev.voiced)
        g.centre = prev.centre + prev.right; // exact crossfade partner of the last pitched grain
    g.src = g.centre - g.timeOffset;
    g.left = std::max (2.0, g.centre - prev.centre);
    g.nextCentre = nextCentreAfter (g, marks);
    g.right = std::max (2.0, g.nextCentre - g.centre);
    return g;
}

void PsolaVoice::addGrain (const Grain& g, const HistoryBuffer* const* inputs)
{
    int64_t lo = (int64_t) std::ceil (g.centre - g.left + 1e-9);
    const int64_t hi = (int64_t) std::floor (g.centre + g.right - 1e-9);
    if (lo < emittedUpTo)
    {
        lateSamples += emittedUpTo - lo; // would only happen if the scheduling logic were wrong
        lo = emittedUpTo;
    }
    if (hi < lo)
        return;

    const auto& window = RaisedCosineTable::get();
    const auto& sinc = SincInterpolator::get();
    const double invL = 1.0 / g.left, invR = 1.0 / g.right;
    float taps[SincInterpolator::kTaps];

    for (int64_t k = lo; k <= hi; ++k)
    {
        const double u = (double) k - g.centre;
        const float w = u < 0.0 ? window ((float) (-u * invL)) : window ((float) (u * invR));
        if (w <= 0.0f)
            continue;
        const float gw = g.gain * w;
        const int64_t first = sinc.computeTaps (g.src + u * g.formant, taps);
        const size_t idx = (size_t) (k & accMask);
        for (int ch = 0; ch < numChannels; ++ch)
            acc[(size_t) ch][idx] += gw * SincInterpolator::apply (*inputs[ch], first, taps);
    }
}

void PsolaVoice::render (int64_t t0, int n, const HistoryBuffer* const* inputs, const PitchMarker& marks,
                         VoiceTargetProvider& provider, float* const* out)
{
    const int64_t t1 = t0 + n;

    if (emittedUpTo < t0)
    {
        // Timeline jumped forward (should not happen in normal streaming): discard stale data.
        for (int64_t k = emittedUpTo; k < t0 && k < emittedUpTo + (accMask + 1); ++k)
            for (auto& ch : acc)
                ch[(size_t) (k & accMask)] = 0.0f;
        emittedUpTo = t0;
    }

    for (int guard = 0; guard < (1 << 20); ++guard)
    {
        if (! pendingMade)
        {
            // The next grain's left edge is at least nextCentre - (its spacing): defer creating it
            // (and querying the analysis) until it can affect this block.
            const double leftBound = std::min (nextCentre - lastAdded.centre, maxExtent);
            if (nextCentre - leftBound >= (double) t1)
                break;
            pending = makeGrain (nextCentre, lastAdded, marks, provider);
            pendingMade = true;
        }

        if (pending.centre - pending.left >= (double) t1)
            break;

        addGrain (pending, inputs);
        lastAdded = pending;
        nextCentre = pending.nextCentre;
        pendingMade = false;
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& a = acc[(size_t) ch];
        float* o = out[ch];
        for (int i = 0; i < n; ++i)
        {
            const size_t idx = (size_t) ((t0 + i) & accMask);
            o[i] = a[idx];
            a[idx] = 0.0f;
        }
    }
    emittedUpTo = t1;
}

} // namespace yt::dsp
