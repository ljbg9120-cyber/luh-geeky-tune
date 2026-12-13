#include "Tuner.h"

namespace yt::dsp
{
namespace
{
    constexpr double kGapResetSeconds = 0.150;  // unvoiced gap that ends a note
    constexpr double kOnsetGapSeconds = 0.060;  // gap after which correction restarts
    constexpr double kSustainRampSeconds = 0.35;
} // namespace

void Tuner::prepare (double sampleRate)
{
    fs = sampleRate;
    reset();
}

void Tuner::reset()
{
    pendingNote = -1;
    nextMarkId = 0;
    infos.clear();
    decidedCount = outputCount = 0;
    outputs.clear();
    currentNote = -1;
    lastVoicedB = -1.0e18;
    correction = 0.0f;
    lastTarget = -1;
    noteStart = 0.0;
    lastVoicedC = -1.0e18;
    lastOutTime = 0.0;
    springPos = springVel = 0.0f;
    springInit = false;
    underruns = 0;
    maxOvershoot = 0.0;
}

double Tuner::getRequiredLookaheadSamples (float stabilizerMs) const noexcept
{
    return (std::max (0.0f, stabilizerMs) * 0.001 + kMaxAnticipationMs * 0.001) * fs;
}

NoteMask Tuner::effectiveMask() const noexcept
{
    if (settings.midiMask != 0)
        return settings.midiMask;
    return settings.mask == 0 ? kAllNotes : settings.mask;
}

void Tuner::update (const PitchMarker& marks, double markHorizon)
{
    stageA (marks);
    stageB (markHorizon);
    const double anticip = settings.speedMs < 0.0f ? std::min ((double) -settings.speedMs, kMaxAnticipationMs) * 0.001 * fs : 0.0;
    const double decisionHorizon = decidedCount > 0 ? infos[decidedCount - 1].time : -1.0e18;
    stageC (decisionHorizon - anticip);
}

void Tuner::stageA (const PitchMarker& marks)
{
    if (nextMarkId < marks.firstId())
        nextMarkId = marks.firstId();

    const NoteMask mask = effectiveMask();
    for (; nextMarkId < marks.endId(); ++nextMarkId)
    {
        const PitchMark& m = marks.get (nextMarkId);
        MarkInfo info;
        info.time = m.pos;
        info.voiced = m.voiced && m.period > 1.0f;
        if (info.voiced)
        {
            const double hz = fs / (double) m.period;
            info.midiShifted = (float) (hzToMidi (hz, settings.a4) + settings.transpose);
            info.candidate = nearestNote (info.midiShifted, mask);
            info.allowed = mask;
            info.exact = settings.midiExactNote;
            const NoteMask guide = mask & settings.chordMask;
            if (!settings.midiMask && guide && !maskHas(guide,info.candidate)) {
                int chord = nearestNote(info.midiShifted, guide);
                if (std::abs(info.midiShifted-chord) < std::abs(info.midiShifted-info.candidate)+.54f)
                    info.candidate=chord;
            }
        }
        infos.push_back (info);
    }
}

void Tuner::stageB (double markHorizon)
{
    const double window = std::max (0.0f, settings.stabilizerMs) * 0.001 * fs;
    // Anticipation lookahead is only needed while Speed is negative.
    const double anticip = settings.speedMs < 0.0f ? kMaxAnticipationMs * 0.001 * fs : 0.0;
    const double gapReset = kGapResetSeconds * fs;

    while (decidedCount < infos.size())
    {
        MarkInfo& info = infos[decidedCount];
        if (info.time + window + anticip > markHorizon)
            break; // not enough lookahead yet

        if (! info.voiced)
        {
            pendingNote = -1;
            if (info.time - lastVoicedB > gapReset)
                currentNote = -1;
            info.decided = -1;
            ++decidedCount;
            continue;
        }

        // Reacquire after a break. Do not carry a stale target into a new syllable.
        if(info.time-lastVoicedB > kOnsetGapSeconds*fs) currentNote=-1;
        if(info.candidate==currentNote || info.exact>=0 || currentNote<0 || !maskHas(info.allowed,currentNote))
            pendingNote=-1;
        lastVoicedB = info.time;

        if (info.exact >= 0)
        {
            currentNote = info.exact;
        }
        else if (currentNote < 0 || !maskHas(info.allowed,currentNote))
        {
            currentNote = info.candidate;
        }
        else if (info.candidate != currentNote)
        {
            const float dCur = std::abs (info.midiShifted - (float) currentNote);
            const float dNew = std::abs (info.midiShifted - (float) info.candidate);
            const float favor = settings.chordMask && !settings.midiMask ? .54f *
                (int(maskHas(settings.chordMask,info.candidate))-int(maskHas(settings.chordMask,currentNote))) : 0;
            bool accept = (dCur - dNew + favor) >= settings.hysteresis;

            // Only debounce close calls. Far targets and explicit MIDI have no
            // additional wait. The margin shrinks once a candidate persists.
            if(accept && settings.grip>0 && !settings.midiMask && !favor){
                if(pendingNote!=info.candidate){
                    pendingNote=info.candidate;
                    pendingSince=info.time;
                }
                const double g=settings.grip;
                const double evidence=dCur-dNew-settings.hysteresis;
                const double wait=.058*g*g*clampValue(1.-evidence/(.14+.62*g),0.,1.);
                // A consistent approach across the boundary is an intentional
                // slide. Compare with a local line, rejecting alternating motion.
                bool slide=false;
                size_t first=decidedCount;
                while(first>0 && infos[first-1].voiced && info.time-infos[first-1].time<fs*.046
                        && first+36>decidedCount) --first;
                double span=info.time-infos[first].time;
                double rise=info.midiShifted-infos[first].midiShifted;
                if(span>fs*.028 && first+3<=decidedCount && rise*(info.candidate-currentNote)>0
                      && std::abs(rise)>.115 && std::abs(rise)<1.55){
                    slide=true;
                    for(size_t m=first+1;m<decidedCount;++m){
                        const double estimate=infos[first].midiShifted+rise*(infos[m].time-infos[first].time)/span;
                        if(std::abs(estimate-infos[m].midiShifted)>.031){slide=false;break;}
                    }
                }
                accept=slide || info.time-pendingSince >= wait*fs;
            } else pendingNote=-1;

            if (accept && window > 0.0)
            {
                // Note Stabilizer: the new note must hold for the whole window.
                double lastV = info.time;
                for (size_t j = decidedCount + 1; j < infos.size() && infos[j].time <= info.time + window; ++j)
                {
                    const MarkInfo& f = infos[j];
                    if (! f.voiced)
                    {
                        if (f.time - lastV > gapReset)
                        {
                            accept = false; // the phrase ended before the note reached the minimum length
                            break;
                        }
                        continue;
                    }
                    lastV = f.time;
                    if (std::abs (f.midiShifted - (float) info.candidate) >= std::abs (f.midiShifted - (float) currentNote))
                    {
                        accept = false;
                        break;
                    }
                }
            }

            if (accept){
                pendingNote=-1;
                currentNote = info.candidate;
            }
        }

        info.decided = currentNote;
        ++decidedCount;
    }
}

float Tuner::tauSeconds (double heldSeconds) const noexcept
{
    const double base = std::max (0.0f, settings.speedMs) * 0.001 / 3.0; // ~95% settled after speedMs
    const double ramp = clampValue (heldSeconds / kSustainRampSeconds, 0.0, 1.0);
    const double s = clampValue ((double) settings.sustain, -1.0, 1.0);
    double tau = base;
    if (s > 0.0)
        tau = base * (1.0 - 0.85 * s * ramp);
    else if (s < 0.0)
        tau = base * (1.0 + 1.5 * -s * ramp) + 0.030 * -s * ramp;
    return (float) tau;
}

float Tuner::springStep (float target, double dt) noexcept
{
    if (! springInit)
    {
        springPos = target;
        springVel = 0.0f;
        springInit = true;
        return target;
    }
    const double amt = clampValue ((double) settings.springAmount, 0.0, 1.0);
    const double zeta = 1.0 - 0.85 * amt; // 1 = critically damped, 0.15 = very bouncy
    const double w = kTwoPi * clampValue ((double) settings.springRateHz, 2.0, 30.0);
    const int steps = std::max (1, (int) std::ceil (dt / 0.0005));
    const double h = dt / steps;
    double x = springPos, v = springVel;
    for (int i = 0; i < steps; ++i)
    {
        const double a = w * w * (target - x) - 2.0 * zeta * w * v;
        v += a * h; // semi-implicit Euler (stable for h * w << 1)
        x += v * h;
    }
    springPos = (float) x;
    springVel = (float) v;
    return springPos;
}

void Tuner::stageC (double decisionHorizon)
{
    const double anticipSamples = settings.speedMs < 0.0f ? std::min ((double) -settings.speedMs, kMaxAnticipationMs) * 0.001 * fs : 0.0;

    while (outputCount < decidedCount)
    {
        const MarkInfo& info = infos[outputCount];
        if (info.time > decisionHorizon)
            break;

        TunerPoint p;
        p.time = info.time;
        p.voiced = info.voiced && info.decided >= 0;

        if (! p.voiced)
        {
            outputs.push_back (p);
            ++outputCount;
            continue;
        }

        // Negative speed: take the decision made slightly in the future (same voiced run).
        int target = info.decided;
        if (anticipSamples > 0.0)
        {
            for (size_t j = outputCount + 1; j < decidedCount; ++j)
            {
                const MarkInfo& f = infos[j];
                if (! f.voiced || f.decided < 0)
                    break;
                if (f.time >= info.time + anticipSamples)
                {
                    target = f.decided;
                    break;
                }
            }
        }

        const double dt = std::max (1.0, info.time - lastOutTime) / fs;
        const bool onset = (info.time - lastVoicedC) > kOnsetGapSeconds * fs;

        if (onset || target != lastTarget)
            noteStart = info.time;
        if (onset)
            springInit = false;

        float targetEff = (float) target;
        if (settings.springAmount > 0.001f)
            targetEff = springStep ((float) target, dt);
        else
            springInit = false;

        const float dev = targetEff - info.midiShifted;
        // Flex: 0 = correct everything (any distance, e.g. across whole-tone gaps in the scale);
        // higher values only correct notes that are already close to the target.
        float flexWeight = 1.0f;
        if (settings.flex > 0.0f && info.exact < 0)
        {
            const float f = clampValue (settings.flex, 0.0f, 1.0f);
            const float zone = 0.1f + 1.1f * (1.0f - f) * (1.0f - f); // semitones of full correction
            const float excess = std::abs (dev) - zone;
            flexWeight = excess <= 0.0f ? 1.0f : std::max (0.0f, 1.0f - excess / 0.25f);
        }
        const float wanted = dev * clampValue (settings.amount, 0.0f, 1.0f) * flexWeight;

        const double held = (info.time - noteStart) / fs;
        const float tau = info.exact >= 0 ? settings.glideMs / 3000.f : tauSeconds (held);
        if (onset)
            correction = (settings.speedMs <= 1.0f || info.exact >= 0) ? wanted : 0.0f;
        else if (tau <= 1.0e-5f)
            correction = wanted;
        else
            correction += (wanted - correction) * (float) (1.0 - std::exp (-dt / tau));

        float vibrato = 0.0f;
        if (settings.vibratoCents > 0.0f)
        {
            const double since = held - settings.vibratoDelayMs * 0.001;
            if (since > 0.0)
            {
                const double fade = clampValue (since / 0.15, 0.0, 1.0);
                vibrato = (float) (settings.vibratoCents * 0.01 * fade * std::sin (kTwoPi * settings.vibratoRateHz * since));
            }
        }

        p.midiIn = info.midiShifted;
        p.midiOut = info.midiShifted + correction + vibrato;
        p.targetNote = (int16_t) target;
        p.appliedSpeedMs = std::max (0.0f, tau * 3000.0f);
        outputs.push_back (p);

        lastTarget = target;
        lastVoicedC = info.time;
        lastOutTime = info.time;
        ++outputCount;
    }
}

const TunerPoint* Tuner::pointNear (double t) const noexcept
{
    if (outputs.empty())
        return nullptr;
    size_t lo = 0, hi = outputs.size();
    while (hi - lo > 1)
    {
        const size_t mid = (lo + hi) / 2;
        if (outputs[mid].time <= t)
            lo = mid;
        else
            hi = mid;
    }
    if (lo + 1 < outputs.size() && std::abs (outputs[lo + 1].time - t) < std::abs (outputs[lo].time - t))
        return &outputs[lo + 1];
    return &outputs[lo];
}

bool Tuner::outputAt (double t, float& midiOut) const noexcept
{
    if (outputs.empty())
        return false; // stream start: nothing analysed yet (input is silence before time 0)
    if (t > outputs.back().time + 1.0 && t > 0.0)
    {
        ++underruns; // synthesis asked beyond the tuner horizon: the latest point is held
        maxOvershoot = std::max (maxOvershoot, t - outputs.back().time);
    }

    size_t lo = 0, hi = outputs.size();
    while (hi - lo > 1)
    {
        const size_t mid = (lo + hi) / 2;
        if (outputs[mid].time <= t)
            lo = mid;
        else
            hi = mid;
    }
    const TunerPoint& a = outputs[lo];
    if (lo + 1 >= outputs.size() || t <= a.time)
    {
        midiOut = a.midiOut;
        return a.voiced;
    }
    const TunerPoint& b = outputs[lo + 1];
    if (a.voiced && b.voiced)
    {
        const double u = (t - a.time) / std::max (1e-9, b.time - a.time);
        midiOut = (float) (a.midiOut + u * (b.midiOut - a.midiOut));
        return true;
    }
    const TunerPoint& n = (t - a.time) <= (b.time - t) ? a : b;
    midiOut = n.midiOut;
    return n.voiced;
}

float Tuner::inputAt (double t) const noexcept
{
    if (outputs.empty())
        return 0.0f;
    size_t lo = 0, hi = outputs.size();
    while (hi - lo > 1)
    {
        const size_t mid = (lo + hi) / 2;
        if (outputs[mid].time <= t)
            lo = mid;
        else
            hi = mid;
    }
    const TunerPoint& a = outputs[lo];
    if (lo + 1 < outputs.size())
    {
        const TunerPoint& b = outputs[lo + 1];
        if (a.voiced && b.voiced && t > a.time)
        {
            const double u = (t - a.time) / std::max (1e-9, b.time - a.time);
            return (float) (a.midiIn + u * (b.midiIn - a.midiIn));
        }
        if (! a.voiced && b.voiced)
            return b.midiIn;
    }
    return a.midiIn;
}

void Tuner::pruneBefore (double t)
{
    while (outputs.size() > 4 && outputs[2].time < t)
        outputs.pop_front();
    // Keep mark infos that are still needed for decisions/outputs.
    while (infos.size() > 4 && outputCount > 3 && infos[2].time < t)
    {
        infos.pop_front();
        --decidedCount;
        --outputCount;
    }
}

} // namespace yt::dsp
