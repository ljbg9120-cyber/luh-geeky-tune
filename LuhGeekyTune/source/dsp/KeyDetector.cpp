#include "KeyDetector.h"

namespace yt::dsp
{
namespace
{
    // Krumhansl-Kessler key profiles (major / minor), tonic first.
    constexpr double kMajor[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    constexpr double kMinor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    constexpr double kMinorPrior = 0.06; // trap / rage beats are overwhelmingly minor
    constexpr double kSwitchSeconds = 2.0;

    double correlation (const double* a, const double* b)
    {
        double ma = 0, mb = 0;
        for (int i = 0; i < 12; ++i)
        {
            ma += a[i];
            mb += b[i];
        }
        ma /= 12.0;
        mb /= 12.0;
        double num = 0, da = 0, db = 0;
        for (int i = 0; i < 12; ++i)
        {
            num += (a[i] - ma) * (b[i] - mb);
            da += (a[i] - ma) * (a[i] - ma);
            db += (b[i] - mb) * (b[i] - mb);
        }
        return num / std::sqrt (da * db + 1e-30);
    }

    void addToChroma (std::array<double, 12>& chroma, double midi, double weight)
    {
        // Spread over the two nearest pitch classes with a raised-cosine kernel (+-1 semitone).
        const double base = std::floor (midi);
        const double frac = midi - base;
        const int pc0 = (((int) base % 12) + 12) % 12;
        const int pc1 = (pc0 + 1) % 12;
        const double w1 = 0.5 - 0.5 * std::cos (kPi * frac);
        chroma[(size_t) pc0] += weight * (1.0 - w1);
        chroma[(size_t) pc1] += weight * w1;
    }
} // namespace

void KeyDetector::prepare (double sampleRate)
{
    fs = sampleRate;
    decimation = std::max (1, (int) std::lround (fs / 11025.0));
    fa = fs / decimation;
    antiAlias.clear();
    for (double q : butterworthQs (4))
    {
        Biquad b;
        b.setCoeffs (BiquadCoeffs::lowPass (fs, 0.42 * fa, q));
        antiAlias.push_back (b);
    }
    fft.prepare (kOrder);
    ring.assign ((size_t) kSize, 0.0f);
    frame.assign ((size_t) kSize, 0.0f);
    window.resize ((size_t) kSize);
    for (int i = 0; i < kSize; ++i)
        window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (kTwoPi * i / (kSize - 1)));
    spec.assign ((size_t) kSize / 2 + 1, {});
    mags.assign ((size_t) kSize / 2 + 1, 0.0f);
    reset();
}

void KeyDetector::reset()
{
    for (auto& b : antiAlias)
        b.reset();
    std::fill (ring.begin(), ring.end(), 0.0f);
    ringPos = sinceFrame = filled = phase = 0;
    beatChroma.fill (0.0);
    vocalChroma.fill (0.0);
    tuningSin = tuningCos = 0.0;
    beatActivity = 0.0f;
    clock = vocalClock = 0.0;
    beatStable = vocalStable = KeyResult {};
    currentChord = beatCand = vocalCand = -1;
    listening = false;
}

void KeyDetector::startListen() noexcept
{
    // Exclude any audio still in the FFT buffer from a previous capture.
    reset();
    listening = true;
}

void KeyDetector::processBeat (const float* mono, int n)
{
    for (int i = 0; i < n; ++i)
    {
        float y = std::isfinite (mono[i]) ? mono[i] : 0.0f;
        for (auto& b : antiAlias)
            y = b.process (y);
        if (++phase < decimation)
            continue;
        phase = 0;
        ring[(size_t) ringPos] = y;
        ringPos = (ringPos + 1) % kSize;
        filled = std::min (filled + 1, kSize);
        if (++sinceFrame >= kSize / 2 && filled == kSize)
        {
            sinceFrame = 0;
            analyseFrame();
        }
    }
}

void KeyDetector::analyseFrame()
{
    const double hopSeconds = (kSize / 2) / fa;
    clock += hopSeconds;

    double energy = 0.0;
    for (int i = 0; i < kSize; ++i)
    {
        const float v = ring[(size_t) ((ringPos + i) % kSize)];
        frame[(size_t) i] = v * window[(size_t) i];
        energy += (double) v * v;
    }
    const double rmsDb = 10.0 * std::log10 (energy / kSize + 1e-20);

    // Decay (memory) unless a one-shot listen is running.
    if (! listening)
    {
        const double decay = std::exp (-hopSeconds / memorySeconds);
        for (auto& c : beatChroma)
            c *= decay;
        tuningSin *= decay;
        tuningCos *= decay;
    }
    beatActivity = (float) std::max (0.0, beatActivity * std::exp (-hopSeconds / 4.0));

    currentChord = -1;
    if (rmsDb < -60.0)
        return; // silence: no evidence

    beatActivity += (float) hopSeconds;
    fft.forward (frame.data(), spec.data());
    const int bins = kSize / 2 + 1;
    for (int k = 0; k < bins; ++k)
        mags[(size_t) k] = std::abs (spec[(size_t) k]);

    const double binHz = fa / kSize;
    const int kLo = std::max (2, (int) (50.0 / binHz)), kHi = std::min (bins - 2, (int) (2100.0 / binHz));

    // Peak picking against a local (+-1/3 octave) mean; tuning-tolerant pitch-class mapping.
    std::array<double, 12> frameChroma {};
    for (int k = kLo; k <= kHi; ++k)
    {
        const float m = mags[(size_t) k];
        if (m <= mags[(size_t) k - 1] || m < mags[(size_t) k + 1])
            continue;
        const int span = std::max (3, (int) (k * 0.12));
        double local = 0.0;
        int count = 0;
        for (int j = std::max (1, k - span); j <= std::min (bins - 1, k + span); ++j, ++count)
            local += mags[(size_t) j];
        local /= std::max (1, count);
        if (m < 2.5 * local)
            continue;

        const double a = std::log (mags[(size_t) k - 1] + 1e-12), b = std::log (m + 1e-12), c = std::log (mags[(size_t) k + 1] + 1e-12);
        const double den = a - 2 * b + c;
        const double delta = den < 0 ? 0.5 * (a - c) / den : 0.0;
        const double hz = (k + delta) * binHz;
        const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
        double weight = (m - local) * (hz < 260.0 ? 1.6 : 1.0); // bass notes define the key strongly

        // Track detuning (circular mean of the cents offset of strong peaks).
        const double cents = (midi - std::round (midi)) * 100.0;
        tuningSin += weight * std::sin (kTwoPi * cents / 100.0);
        tuningCos += weight * std::cos (kTwoPi * cents / 100.0);
        const double tuning = std::atan2 (tuningSin, tuningCos) / kTwoPi; // semitones, -0.5..0.5

        addToChroma (frameChroma, midi - tuning, weight);
    }

    double sum = 0.0;
    for (double v : frameChroma)
        sum += v;
    if (sum <= 0.0)
        return;
    double best=0, second=0;
    for(int id=0;id<24;++id) {
        const double r=frameChroma[id%12]/sum;
        const double third=frameChroma[(id+(id>=12?3:4))%12]/sum;
        const double fifth=frameChroma[(id+7)%12]/sum;
        double value=1.12*r+third+.95*fifth+.4*std::min({r,third,fifth});
        if(r<.08 || third<.045 || fifth<.04)continue;
        if(value>best){second=best;best=value;currentChord=id;}else second=std::max(second,value);
    }
    if(best<.48 || best-second<.035)currentChord=-1;
    for (int i = 0; i < 12; ++i)
        beatChroma[(size_t) i] += frameChroma[(size_t) i] / sum; // each frame votes equally

    std::array<float, 12> chroma {};
    for (int i = 0; i < 12; ++i)
        chroma[(size_t) i] = (float) beatChroma[(size_t) i];
    KeyResult fresh = score (chroma);
    fresh.tuningCents = (float) (100.0 * std::atan2 (tuningSin, tuningCos) / kTwoPi);
    updateStable (beatStable, fresh, beatCandSince, beatCand, clock);
}

void KeyDetector::addVocalObservation (float midi, float seconds, float weight) noexcept
{
    if (! (seconds > 0.0f) || ! std::isfinite (midi) || weight <= 0.0f)
        return;
    vocalClock += seconds;
    if (! listening)
    {
        const double decay = std::exp (-(double) seconds / memorySeconds);
        for (auto& c : vocalChroma)
            c *= decay;
    }
    addToChroma (vocalChroma, midi, (double) seconds * weight);

    std::array<float, 12> chroma {};
    for (int i = 0; i < 12; ++i)
        chroma[(size_t) i] = (float) vocalChroma[(size_t) i];
    updateStable (vocalStable, score (chroma), vocalCandSince, vocalCand, vocalClock);
}

KeyResult KeyDetector::score (const std::array<float, 12>& chroma)
{
    double c[12];
    double total = 0.0;
    for (int i = 0; i < 12; ++i)
        total += (c[i] = chroma[(size_t) i]);

    KeyResult r;
    r.chroma = chroma;
    if (total <= 1e-9)
        return r;

    double best = -2.0, second = -2.0;
    int bestKey = 0;
    for (int key = 0; key < 24; ++key)
    {
        const bool minor = key >= 12;
        const int root = key % 12;
        double profile[12];
        for (int i = 0; i < 12; ++i)
            profile[(i + root) % 12] = minor ? kMinor[i] : kMajor[i];
        const double s = correlation (c, profile) + (minor ? kMinorPrior : 0.0);
        if (s > best)
        {
            second = best;
            best = s;
            bestKey = key;
        }
        else if (s > second)
        {
            second = s;
        }
    }
    r.valid = best > 0.3;
    r.root = bestKey % 12;
    r.minor = bestKey >= 12;
    r.confidence = (float) clampValue ((best - second) / 0.15, 0.0, 1.0) * (float) clampValue ((best - 0.3) / 0.5, 0.0, 1.0);
    return r;
}

void KeyDetector::updateStable (KeyResult& stable, const KeyResult& fresh, double& candidateSince, int& candidateKey, double now)
{
    if (! fresh.valid)
        return;
    const int key = fresh.root + (fresh.minor ? 12 : 0);
    const int current = stable.valid ? stable.root + (stable.minor ? 12 : 0) : -1;
    if (key == current)
    {
        const float tuning = stable.tuningCents;
        stable = fresh;
        stable.tuningCents = fresh.tuningCents != 0.0f ? fresh.tuningCents : tuning;
        candidateKey = -1;
        return;
    }
    if (key != candidateKey)
    {
        candidateKey = key;
        candidateSince = now;
    }
    // Switch only after the new key has been the best for a while (or nothing was set yet).
    if (current < 0 || now - candidateSince >= kSwitchSeconds)
    {
        stable = fresh;
        candidateKey = -1;
    }
    else
    {
        stable.chroma = fresh.chroma; // keep the display live even while holding the key
    }
}

} // namespace yt::dsp
