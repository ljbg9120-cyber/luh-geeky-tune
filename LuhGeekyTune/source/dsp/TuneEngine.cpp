#include "TuneEngine.h"

namespace yt::dsp
{
//==============================================================================
namespace
{
    // How strictly the synthesis follows the absolute target curve: hard tune (fast speed, full
    // amount) is perfectly flat; slow or partial correction keeps the singer's micro-variation.
    float hardness (const TunerSettings& ts) noexcept
    {
        const float speedFactor = clampValue (1.0f - std::max (0.0f, ts.speedMs) / 20.0f, 0.0f, 1.0f);
        return clampValue (ts.amount, 0.0f, 1.0f) * speedFactor;
    }
} // namespace

class TuneEngine::MainProvider final : public VoiceTargetProvider
{
public:
    explicit MainProvider (TuneEngine& e) : engine (e) {}

    void reset() noexcept
    {
        formant = 1.0f;
        lastRatio = 1.0;
    }

    VoiceTarget targetAt (double t) override
    {
        VoiceTarget tg;
        const auto& ms = engine.mainSettings;
        const auto& ts = engine.tuner.getSettings();
        const double fs = engine.config.sampleRate;

        float midiOut = 0.0f;
        const bool voiced = engine.tuner.outputAt (t, midiOut);
        const TunerPoint* p = engine.tuner.pointNear (t);
        if (voiced && p != nullptr && p->voiced)
        {
            const double hzOut = midiToHz (midiOut, ts.a4);
            const double midiInActual = engine.tuner.inputAt (t) - ts.transpose;
            const double hzIn = midiToHz (midiInActual, ts.a4);
            tg.voiced = true;
            tg.outPeriod = fs / hzOut;
            tg.shiftSemis = midiOut - midiInActual;
            tg.hardness = hardness (ts);
            lastRatio = clampValue (hzOut / std::max (1.0, hzIn), 0.25, 4.0);
        }

        const double target = std::pow (2.0, ms.formantSemis / 12.0) * std::pow (lastRatio, (double) ms.formantFollow);
        formant += 0.25f * ((float) target - formant); // ~4 grains (about 20 ms) to settle
        tg.formant = formant;
        tg.gain = ms.gain;
        return tg;
    }

private:
    TuneEngine& engine;
    float formant = 1.0f;
    double lastRatio = 1.0;
};

//==============================================================================
class TuneEngine::LayerProvider final : public VoiceTargetProvider
{
public:
    LayerProvider (TuneEngine& e, const LayerSettings& s) : settings (s), engine (e) {}

    void reset (double t, uint32_t seed)
    {
        const double fs = engine.config.sampleRate;
        pitchDrift.prepare (fs, settings.driftRateHz, seed * 2654435761u + 1u);
        timeDrift.prepare (fs, settings.driftRateHz * 0.7, seed * 2246822519u + 7u);
        lastT = t;
        formant = (float) std::pow (2.0, settings.formantSemis / 12.0);
        lastRatio = 1.0;
    }

    VoiceTarget targetAt (double t) override
    {
        const double fs = engine.config.sampleRate;
        const auto& ts = engine.tuner.getSettings();
        const int adv = (int) clampValue (t - lastT, 0.0, fs);
        lastT = t;
        pitchDrift.setRate (settings.driftRateHz);
        const float pd = pitchDrift.advance (adv);
        const float td = timeDrift.advance (adv);

        // Down-shifted layers read slightly older audio so their longer output periods never
        // outrun the analysis lookahead (an octave down lags by about 0.75 of the longest period).
        const double maxPeriod = fs / engine.config.minHz;
        double autoOffset = 0.0;
        if (settings.intervalMode == LayerSettings::Interval::Semitones && settings.semitones < -0.5f)
            autoOffset = clampValue ((std::pow (2.0, -settings.semitones / 12.0) - 1.0) * 0.75 * maxPeriod, 0.0, maxPeriod);

        VoiceTarget tg;
        tg.timeOffset = std::max (0.0, (settings.delayMs + settings.timingDriftMs * (0.5 + 0.5 * td)) * 0.001 * fs + autoOffset);
        const double src = t - tg.timeOffset;

        float midiOut = 0.0f;
        const bool voiced = engine.tuner.outputAt (src, midiOut);
        const TunerPoint* p = engine.tuner.pointNear (src);
        if (voiced && p != nullptr && p->voiced)
        {
            double interval = settings.semitones;
            if (settings.intervalMode == LayerSettings::Interval::ScaleSteps && p->targetNote >= 0)
            {
                const NoteMask mask = ts.midiMask != 0 ? ts.midiMask : (ts.mask == 0 ? kAllNotes : ts.mask);
                interval = stepInScale (p->targetNote, settings.scaleSteps, mask) - p->targetNote;
            }
            const double cents = settings.detuneCents + settings.driftCents * pd;
            const double midiLayer = midiOut + interval + cents * 0.01;
            const double hzOut = midiToHz (midiLayer, ts.a4);
            const double midiInActual = engine.tuner.inputAt (src) - ts.transpose;
            const double hzIn = midiToHz (midiInActual, ts.a4);
            tg.voiced = true;
            tg.outPeriod = fs / hzOut;
            tg.shiftSemis = midiLayer - midiInActual;
            tg.hardness = hardness (ts);
            lastRatio = clampValue (hzOut / std::max (1.0, hzIn), 0.25, 4.0);
        }

        const double target = std::pow (2.0, settings.formantSemis / 12.0) * std::pow (lastRatio, (double) settings.formantFollow);
        formant += 0.25f * ((float) target - formant);
        tg.formant = formant;
        tg.gain = settings.gain;
        return tg;
    }

    LayerSettings settings;

private:
    TuneEngine& engine;
    SmoothDrift pitchDrift, timeDrift;
    double lastT = 0.0, lastRatio = 1.0;
    float formant = 1.0f;
};

struct TuneEngine::LayerState
{
    LayerSettings settings;
    PsolaVoice voice;
    std::unique_ptr<LayerProvider> provider;
    bool active = false;
    bool needsReset = true;
    float fade = 0.0f;
    std::vector<float> scratch;
};

//==============================================================================
TuneEngine::TuneEngine() = default;
TuneEngine::~TuneEngine() = default;

int TuneEngine::computeLatencySamples (const EngineConfig& c)
{
    const double fs = c.sampleRate;
    const double tMax = fs / c.minHz;
    const int d = fs > 100000.0 ? 4 : (fs > 50000.0 ? 2 : 1);
    const double fa = fs / d;
    const double tauMax = std::ceil (fa / c.minHz) + 2.0;
    const double detDelay = tauMax * d + d;                          // (window + tauMax) / 2 with window = tauMax
    const double hop = std::max (1.0, std::round (fa * 0.0025)) * d;
    const double stab = std::max (0.0f, c.stabilizerMs) * 0.001 * fs;
    const double anticip = Tuner::kMaxAnticipationMs * 0.001 * fs;
    const double unvoicedSpacing = std::max (8.0, std::round (0.0025 * fs));
    // Voiced runs: marks run ahead of the track (cross-correlation only needs ~0.6 period), the
    // grain chain needs ~2.5 periods of marks past the output point -> 3.2 x longest period.
    // Onsets after unvoiced stretches: track delay + mark/tuner/voice step granularity + lookahead.
    const double voicedNeed = 3.4 * tMax;
    const double onsetNeed = detDelay + 2.0 * hop + 3.0 * unvoicedSpacing + anticip + stab + 0.5 * tMax; // 0.5 T: down-shifted output periods
    return (int) std::ceil (std::max (voicedNeed, onsetNeed) + 0.003 * fs);
}

void TuneEngine::prepare (const EngineConfig& c)
{
    // Construct both tables before the first real-time callback.
    (void) SincInterpolator::get();
    (void) RaisedCosineTable::get();
    config = c;
    config.numChannels = std::max (1, c.numChannels);
    config.minHz = clampValue (c.minHz, 40.0, 300.0);
    const double fs = config.sampleRate;
    latency = computeLatencySamples (config);

    const double maxPeriod = fs / config.minHz;
    const int historySize = (int) (latency + 6.0 * maxPeriod + 0.25 * fs + config.maxBlockSize + 4096);

    rawHistory.resize ((size_t) config.numChannels);
    for (auto& h : rawHistory)
        h.prepare (historySize);
    monoHistory.prepare (historySize);
    analysisHistory.prepare (historySize);

    const auto qs = butterworthQs (4);
    hp1.setCoeffs (BiquadCoeffs::highPass (fs, 45.0, qs[0]));
    hp2.setCoeffs (BiquadCoeffs::highPass (fs, 45.0, qs[1]));

    monoScratch.assign ((size_t) kChunk, 0.0f);
    frameScratch.reserve (64);

    PitchDetector::Settings ds;
    ds.minHz = config.minHz;
    ds.maxHz = config.maxHz;
    ds.live = config.live;
    if(ds.live) ds.hopSeconds = .0015;
    detector.prepare (fs, ds);
    marker.prepare (fs, fs / config.maxHz, maxPeriod);
    tuner.prepare (fs);

    mainVoice.prepare (config.numChannels, fs, maxPeriod, kChunk);
    mainProvider = std::make_unique<MainProvider> (*this);

    layers.clear();
    for (int i = 0; i < kMaxLayers; ++i)
    {
        auto st = std::make_unique<LayerState>();
        st->voice.prepare (1, fs, maxPeriod, kChunk);
        st->provider = std::make_unique<LayerProvider> (*this, st->settings);
        st->scratch.assign ((size_t) kChunk, 0.0f);
        layers.push_back (std::move (st));
    }

    reset();
}

void TuneEngine::reset()
{
    for (auto& h : rawHistory)
        h.clear();
    monoHistory.clear();
    analysisHistory.clear();
    hp1.reset();
    hp2.reset();
    detector.reset();
    track.reset();
    marker.reset();
    tuner.reset();
    inputPos = 0;
    neutral.reset(config.sampleRate,.012,0);
    mainVoice.reset ((double) -latency);
    mainProvider->reset();
    for (auto& l : layers)
    {
        l->active = false;
        l->needsReset = true;
        l->fade = 0.0f;
    }
}

void TuneEngine::setLayer (int index, const LayerSettings& s) noexcept
{
    if (index < 0 || index >= (int) layers.size())
        return;
    auto& l = *layers[(size_t) index];
    l.settings = s;
    l.provider->settings = s;
}

void TuneEngine::setDetectorSensitivity (float voicingThreshold, float gateDb) noexcept
{
    detector.setVoicingThreshold (voicingThreshold);
    detector.setGateDb (gateDb);
}

bool TuneEngine::isLayerActive (int index) const noexcept
{
    return index >= 0 && index < (int) layers.size() && layers[(size_t) index]->active;
}

int64_t TuneEngine::getUnderruns() const noexcept
{
    int64_t u = mainVoice.getUnderruns() + tuner.getUnderruns();
    for (const auto& l : layers)
        u += l->voice.getUnderruns();
    return u;
}

int64_t TuneEngine::getLateSamples() const noexcept
{
    int64_t u = mainVoice.getLateSamples();
    for (const auto& l : layers)
        u += l->voice.getLateSamples();
    return u;
}

void TuneEngine::process (const float* const* in, float* const* mainOut, float* const* layerOut, int n)
{
    for (int offset = 0; offset < n; offset += kChunk)
        processChunk (in, mainOut, layerOut, offset, std::min (kChunk, n - offset));
}

void TuneEngine::processChunk (const float* const* in, float* const* mainOut, float* const* layerOut, int offset, int n)
{
    const int numCh = config.numChannels;

    for (int i = 0; i < n; ++i)
    {
        float m = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            float x = in[ch][offset + i];
            if (! std::isfinite (x))
                x = 0.0f; // never let NaN/Inf into the analysis or the histories
            if(mainOut!=nullptr) rawHistory[(size_t) ch].push (x);
            m += x;
        }
        m /= (float) numCh;
        monoScratch[(size_t) i] = m;
        monoHistory.push (m);
        analysisHistory.push (hp2.process (hp1.process (m)));
    }

    frameScratch.clear();
    detector.process (monoScratch.data(), n, frameScratch);
    for (const auto& f : frameScratch)
        track.push (f);

    marker.update (analysisHistory, track, track.horizon());
    tuner.update (marker, marker.horizon());
    inputPos += n;

    const int64_t t0 = inputPos - n - latency;

    if (mainOut!=nullptr)
    {
        const HistoryBuffer* rawPtrs[16];
        float* outPtrs[16];
        for (int ch = 0; ch < numCh && ch < 16; ++ch)
        {
            rawPtrs[ch] = &rawHistory[(size_t) ch];
            outPtrs[ch] = mainOut[ch] + offset;
        }
        mainVoice.render (t0, n, rawPtrs, marker, *mainProvider, outPtrs);

        // Crossfade into an exact, latency-aligned copy when no shift is
        // requested. Pitch analysis, graph and auxiliary layers continue running.
        const auto& settings=tuner.getSettings();
        neutral.setTarget(settings.amount==0 && settings.transpose==0 && settings.vibratoCents==0
            && mainSettings.formantSemis==0 && mainSettings.gain==1 ? 1.f : 0.f);
        for(int i=0;i<n;++i){
            float u=neutral.next();
            if(u>0)for(int c=0;c<numCh;++c){
                float dry=rawHistory[c].at(t0+i);
                float& x=outPtrs[c][i]; x=u==1.f?dry:x+(dry-x)*u;
            }
        }
    }

    const HistoryBuffer* monoPtr[1] = { &monoHistory };
    const float fadeStep = 1.0f / (float) std::max (1.0, 0.02 * config.sampleRate);
    for (size_t li = 0; li < layers.size(); ++li)
    {
        auto& l = *layers[li];
        float* dst = layerOut != nullptr && layerOut[li] != nullptr ? layerOut[li] + offset : nullptr;
        const bool want = l.settings.enabled;

        if (! l.active && want)
        {
            l.voice.reset ((double) t0);
            l.provider->reset ((double) t0, l.settings.seed);
            l.active = true;
            l.fade = 0.0f;
        }

        if (! l.active)
        {
            if (dst != nullptr)
                std::fill (dst, dst + n, 0.0f);
            continue;
        }

        float* scratchPtr[1] = { l.scratch.data() };
        l.voice.render (t0, n, monoPtr, marker, *l.provider, scratchPtr);

        for (int i = 0; i < n; ++i)
        {
            l.fade = want ? std::min (1.0f, l.fade + fadeStep) : std::max (0.0f, l.fade - fadeStep);
            const float v = l.scratch[(size_t) i] * l.fade;
            if (dst != nullptr)
                dst[i] = v;
        }
        if (! want && l.fade <= 0.0f)
            l.active = false;
    }

    prune(mainOut!=nullptr);
}

void TuneEngine::prune(bool renderedMain)
{
    // Live still needs analysis for delayed harmonies, including a freshly enabled layer.
    double oldest = renderedMain ? mainVoice.getOldestNeededTime() : double(inputPos-latency)-.125*config.sampleRate;
    for (const auto& l : layers)
        if (l->active)
            oldest = std::min (oldest, l->voice.getOldestNeededTime());
    marker.pruneBefore (oldest);
    tuner.pruneBefore (oldest - 0.25 * config.sampleRate); // keep ~250 ms for the UI and key detection
    track.pruneBefore (oldest - 0.25 * config.sampleRate);
}

} // namespace yt::dsp
