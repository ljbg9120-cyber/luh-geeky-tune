#include "PitchDetector.h"

namespace yt::dsp
{
//==============================================================================
void PitchDetector::prepare (double sampleRate, const Settings& s)
{
    settings = s;
    fs = sampleRate;
    decimation = fs > 100000.0 ? 4 : (fs > 50000.0 ? 2 : 1);
    // Keep the Live detector near 24 kHz. Anti-alias before decimation.
    if(s.live && fs/decimation>=40000.)decimation*=2;
    fa = fs / decimation;

    tauMin = std::max (2, (int) std::floor (fa / std::max (50.0, s.maxHz)));
    tauMax = (int) std::ceil (fa / std::max (30.0, s.minHz)) + 2;
    window = tauMax;

    const int len = window + tauMax;
    fftSize = nextPowerOfTwo (len + 1);
    fftOrder = 0;
    while ((1 << fftOrder) < fftSize)
        ++fftOrder;
    hop = std::max (1, (int) std::lround (fa * s.hopSeconds));

    // 4th-order Butterworth high-pass at 45 Hz removes DC/rumble that would bias YIN.
    const auto qs = butterworthQs (4);
    highPass1.setCoeffs (BiquadCoeffs::highPass (fs, 45.0, qs[0]));
    highPass2.setCoeffs (BiquadCoeffs::highPass (fs, 45.0, qs[1]));

    antiAlias.clear();
    if (decimation > 1)
    {
        const auto lq = butterworthQs (8);
        for (double q : lq)
        {
            Biquad b;
            b.setCoeffs (BiquadCoeffs::lowPass (fs, 0.42 * fa, q));
            antiAlias.push_back (b);
        }
    }

    ring.assign ((size_t) len, 0.0f);
    fft.prepare (fftOrder);
    segA.assign ((size_t) fftSize, 0.0f);
    segB.assign ((size_t) fftSize, 0.0f);
    corr.assign ((size_t) fftSize, 0.0f);
    specA.assign ((size_t) fftSize / 2 + 1, {});
    specB.assign ((size_t) fftSize / 2 + 1, {});
    cmndf.assign ((size_t) tauMax + 2, 1.0f);
    diff.assign ((size_t) tauMax + 2, 0.0f);
    prefix.assign ((size_t) len + 1, 0.0);
    reset();
}

void PitchDetector::reset()
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    ringPos = 0;
    analysisCount = 0;
    samplesSinceFrame = 0;
    decimationPhase = 0;
    highPass1.reset();
    highPass2.reset();
    for (auto& b : antiAlias)
        b.reset();
    lastPeriodA = 0.0f;
    framesSinceVoiced = 1000;
}

void PitchDetector::process (const float* mono, int numSamples, std::vector<PitchFrame>& out)
{
    for (int i = 0; i < numSamples; ++i)
    {
        float y = highPass2.process (highPass1.process (mono[i]));
        if (decimation > 1)
        {
            for (auto& b : antiAlias)
                y = b.process (y);
            if (++decimationPhase < decimation)
                continue;
            decimationPhase = 0;
        }

        ring[(size_t) ringPos] = y;
        ringPos = (ringPos + 1) % (int) ring.size();
        ++analysisCount;

        if (++samplesSinceFrame >= hop)
        {
            samplesSinceFrame = 0;
            analyseFrame (out);
        }
    }
}

void PitchDetector::analyseFrame (std::vector<PitchFrame>& out)
{
    const int len = window + tauMax;

    // Anchor the Live comparison to the newest audio so onsets need less history.
    for (int j = 0; j < len; ++j)
        segB[(size_t) j] = ring[(size_t) ((ringPos + (settings.live ? len-1-j : j)) % len)];

    double energy = 0.0;
    prefix[0] = 0.0;
    for (int j = 0; j < len; ++j)
    {
        const double v = segB[(size_t) j];
        prefix[(size_t) j + 1] = prefix[(size_t) j] + v * v;
        energy += v * v;
    }

    PitchFrame frame;
    frame.levelDb = (float) (10.0 * std::log10 (energy / len + 1e-24));

    // Analysis index of segB[0]; analysis sample j maps to input index j * D + (D - 1).
    const double startA = (double) (analysisCount - len);
    auto toInputTime = [this] (double analysisIndex) { return analysisIndex * decimation + (decimation - 1); };

    if (frame.levelDb < settings.gateDb - 6.0f)
    {
        frame.time = toInputTime (startA + len * 0.5);
        out.push_back (frame);
        ++framesSinceVoiced;
        return;
    }

    std::fill (segB.begin() + len, segB.end(), 0.0f);
    std::copy (segB.begin(), segB.begin() + window, segA.begin());
    std::fill (segA.begin() + window, segA.end(), 0.0f);

    fft.forward (segA.data(), specA.data());
    fft.forward (segB.data(), specB.data());
    for (size_t k = 0; k < specA.size(); ++k)
        specA[k] = std::conj (specA[k]) * specB[k];
    fft.inverse (specA.data(), corr.data());

    const double eA = prefix[(size_t) window];
    diff[0] = 0.0f;
    cmndf[0] = 1.0f;
    double running = 0.0;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        const double eB = prefix[(size_t) (tau + window)] - prefix[(size_t) tau];
        const double d = std::max (0.0, eA + eB - 2.0 * (double) corr[(size_t) tau]);
        diff[(size_t) tau] = (float) d;
        running += d;
        cmndf[(size_t) tau] = running > 1e-20 ? (float) (d * tau / running) : 1.0f;
    }
    cmndf[(size_t) tauMax + 1] = 1.0f;

    int firstBelow = -1, globalMin = -1;
    float globalVal = 1e9f;
    auto isLocalMin = [this] (int tau) {
        const float v = cmndf[(size_t) tau];
        return v <= cmndf[(size_t) tau - 1] && v <= cmndf[(size_t) tau + 1];
    };

    for (int tau = tauMin; tau < tauMax; ++tau)
    {
        if (! isLocalMin (tau))
            continue;
        const float v = cmndf[(size_t) tau];
        if (firstBelow < 0 && v < settings.pickThreshold)
            firstBelow = tau;
        if (v < globalVal)
        {
            globalVal = v;
            globalMin = tau;
        }
    }

    int pick = firstBelow;
    if (pick < 0 && globalMin >= 0)
    {
        // No dip under the absolute threshold (jittery or breathy voice): take the shortest lag
        // whose dip is about as deep as the best one. Multiples of the period are almost as deep
        // as the period itself, so the plain global minimum would invite octave-down errors.
        const float tolerance = std::max (0.03f, 0.15f * globalVal);
        for (int tau = tauMin; tau < tauMax; ++tau)
        {
            if (isLocalMin (tau) && cmndf[(size_t) tau] <= globalVal + tolerance)
            {
                pick = tau;
                break;
            }
        }
    }
    if (pick < 0)
    {
        frame.time = toInputTime (startA + len * 0.5);
        out.push_back (frame);
        ++framesSinceVoiced;
        return;
    }

    // If a partial dominates, YIN can stop at its half- or third-period.
    // Compare fractional-lag minima so integer quantisation by itself cannot
    // win the comparison. Require both absolute and relative improvements.
    auto score = [&](int lag) {
        const double a=cmndf[lag-1], b=cmndf[lag], c=cmndf[lag+1];
        double d=a+c-2*b;
        return std::max(0., b-(d>1.e-12 ? (c-a)*(c-a)/(8*d):0.));
    };
    const int shortLag=pick;
    double bestScore=score(pick);
    // A dominant third partial above the upper limit can first appear
    // at two-thirds of the real period. Check the 3:2 relation as well.
    for(int k:{3,4,6}){
        const int centre=(k*shortLag+1)/2;
        if(centre>=tauMax+3)break;
        for(int j=std::max(tauMin,centre-3);j<=std::min(centre+3,tauMax-1);++j){
            if(!isLocalMin(j))continue;
            const double trial=score(j);
            if(trial<bestScore*.46 && bestScore-trial>.018){
                pick=j;
                bestScore=trial;
            }
        }
    }

    // Continuity: resolve octave errors in favour of the previous voiced period.
    if (lastPeriodA > 0.0f && framesSinceVoiced <= 10)
    {
        int best = -1;
        float bestDist = 1e9f;
        const float tol = 0.15f * lastPeriodA;
        const int lo = std::max (tauMin, (int) std::floor (lastPeriodA - tol));
        const int hi = std::min (tauMax - 1, (int) std::ceil (lastPeriodA + tol));
        for (int tau = lo; tau <= hi; ++tau)
        {
            if (! isLocalMin (tau))
                continue;
            const float dist = std::abs ((float) tau - lastPeriodA);
            if (dist < bestDist)
            {
                bestDist = dist;
                best = tau;
            }
        }

        if (best > 0 && best != pick)
        {
            const float vb = cmndf[(size_t) best], vp = cmndf[(size_t) pick];
            if (best < pick && vb < settings.voicingThreshold && vb <= vp + 0.07f && (score(best)<score(pick)+.018 || score(pick)>.46*score(best)))
                pick = best; // picked a sub-harmonic: go back up
            else if (best > pick && vb < vp - 0.02f)
                pick = best; // picked a harmonic: the previous period is clearly better
        }
    }

    // Parabolic refinement on the raw difference function.
    float delta = 0.0f;
    if (pick > 1 && pick < tauMax)
    {
        const double y0 = diff[(size_t) pick - 1], y1 = diff[(size_t) pick], y2 = diff[(size_t) pick + 1];
        const double denom = y0 - 2.0 * y1 + y2;
        if (denom > 1e-20)
            delta = (float) clampValue (0.5 * (y0 - y2) / denom, -0.5, 0.5);
    }

    const float lagA = (float) pick + delta;
    frame.aperiodicity = cmndf[(size_t) pick];
    frame.voiced = frame.aperiodicity < settings.voicingThreshold && frame.levelDb > settings.gateDb;
    frame.period = (frame.voiced || frame.aperiodicity < settings.voicingThreshold + 0.2f) ? lagA * (float) decimation : 0.0f;
    // Voiced frames are stamped at the centre of the region YIN actually compared (window + lag).
    // Unvoiced frames use the nominal centre so their (meaningless) lag cannot make the track
    // jitter in time.
    const double mid = (window + lagA) * 0.5;
    frame.time = toInputTime (startA + (frame.voiced ? (settings.live ? len-1-mid : mid) : len*.5));

    if (frame.voiced)
    {
        lastPeriodA = lagA;
        framesSinceVoiced = 0;
    }
    else
    {
        ++framesSinceVoiced;
    }
    out.push_back (frame);
}

//==============================================================================
void PitchTrack::reset()
{
    frames.clear();
    pendingCount = 0;
}

void PitchTrack::push (const PitchFrame& raw)
{
    // pending[0] = last emitted (processed) frame, pending[1] = current raw, pending[2] = next raw.
    if (pendingCount == 0)
    {
        PitchFrame silent;
        silent.time = raw.time - 1.0;
        pending[0] = silent;
        pending[1] = raw;
        pendingCount = 2;
        return;
    }

    pending[2] = raw;
    PitchFrame cur = pending[1];
    const PitchFrame& prev = pending[0];
    const PitchFrame& next = pending[2];

    // Keep times monotonic even if lag-dependent centres would cross.
    if (cur.time <= prev.time)
        cur.time = prev.time + 1.0;

    if (! cur.voiced && prev.voiced && next.voiced && cur.aperiodicity < gapFillAperiodicity && prev.period > 0 && next.period > 0)
    {
        const float geo = std::sqrt (prev.period * next.period);
        cur.voiced = true;
        if (! (cur.period > 0.0f && std::abs (cur.period - geo) < 0.15f * geo))
            cur.period = geo;
    }
    else if (cur.voiced && ! prev.voiced && ! next.voiced)
    {
        cur.voiced = false; // single-frame blip
    }
    else if (cur.voiced && prev.voiced && next.voiced && prev.period > 0 && next.period > 0)
    {
        float a = prev.period, b = cur.period, c = next.period;
        if (a > b) std::swap (a, b);
        if (b > c) std::swap (b, c);
        if (a > b) std::swap (a, b);
        cur.period = b;
    }

    frames.push_back (cur);
    pending[0] = cur;
    pending[1] = pending[2];
    pendingCount = 2;
}

size_t PitchTrack::lowerIndex (double t) const noexcept
{
    // Largest index with frames[i].time <= t (0 if none).
    size_t lo = 0, hi = frames.size();
    while (hi - lo > 1)
    {
        const size_t mid = (lo + hi) / 2;
        if (frames[mid].time <= t)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

const PitchFrame* PitchTrack::frameNear (double t) const noexcept
{
    if (frames.empty())
        return nullptr;
    const size_t i = lowerIndex (t);
    if (i + 1 < frames.size() && std::abs (frames[i + 1].time - t) < std::abs (frames[i].time - t))
        return &frames[i + 1];
    return &frames[i];
}

bool PitchTrack::voicedAt (double t) const noexcept
{
    const auto* f = frameNear (t);
    return f != nullptr && f->voiced && f->period > 0.0f;
}

float PitchTrack::levelAt (double t) const noexcept
{
    const auto* f = frameNear (t);
    return f != nullptr ? f->levelDb : -120.0f;
}

float PitchTrack::periodAt (double t) const noexcept
{
    if (frames.empty())
        return 0.0f;
    const size_t i = lowerIndex (t);
    const PitchFrame& a = frames[i];
    if (i + 1 >= frames.size() || t <= a.time)
        return a.voiced ? a.period : 0.0f;

    const PitchFrame& b = frames[i + 1];
    if (a.voiced && b.voiced && a.period > 0 && b.period > 0)
    {
        const double u = (t - a.time) / std::max (1e-9, b.time - a.time);
        return (float) std::exp (std::log (a.period) + u * (std::log (b.period) - std::log (a.period)));
    }
    const PitchFrame& n = (t - a.time) < (b.time - t) ? a : b;
    return n.voiced ? n.period : 0.0f;
}

void PitchTrack::pruneBefore (double t)
{
    while (frames.size() > 2 && frames[1].time < t)
        frames.pop_front();
}

} // namespace yt::dsp
