#include "VocalEngine.h"

namespace yt::dsp
{
namespace
{
    inline void panGains (float pan, float& gl, float& gr) noexcept
    {
        const float a = (clampValue (pan, -1.0f, 1.0f) + 1.0f) * 0.25f * (float) kPi; // equal power
        gl = std::cos (a) * 1.41421356f;
        gr = std::sin (a) * 1.41421356f;
    }

    bool isMinorFamily (int scale) noexcept
    {
        switch ((ScaleId) scale)
        {
            case ScaleId::Minor: case ScaleId::HarmonicMinor: case ScaleId::MelodicMinor: case ScaleId::Dorian:
            case ScaleId::Phrygian: case ScaleId::Locrian: case ScaleId::MinorPentatonic: case ScaleId::Blues:
            case ScaleId::HungarianMinor:
                return true;
            default:
                return false;
        }
    }

    bool isMajorFamily (int scale) noexcept
    {
        switch ((ScaleId) scale)
        {
            case ScaleId::Major: case ScaleId::Lydian: case ScaleId::Mixolydian: case ScaleId::MajorPentatonic:
                return true;
            default:
                return false;
        }
    }

    // Crowd voices: interval, formant, pan, delay (ms).
    struct CrowdVoice { float semis, formant, pan, delayMs; };
    constexpr CrowdVoice kCrowd[8] = {
        { 0.0f, 1.5f, -0.9f, 17.0f },  { 12.0f, 3.0f, 0.75f, 29.0f }, { -12.0f, -3.0f, -0.4f, 23.0f }, { 7.0f, 1.0f, 0.95f, 41.0f },
        { 0.0f, -1.5f, -0.7f, 53.0f }, { 5.0f, 2.0f, 0.35f, 35.0f },  { -5.0f, -2.0f, -0.2f, 47.0f },  { 12.0f, 4.0f, 0.55f, 61.0f },
    };
} // namespace

VocalEngine::VocalEngine() = default;

NoteMask VocalEngine::scaleFor (int root, int scale, NoteMask toggles)
{
    const auto id = (ScaleId) clampValue (scale, 0, getNumScales() - 1);
    if (id == ScaleId::Chromatic)
    {
        const NoteMask m = (NoteMask) (kAllNotes ^ (toggles & kAllNotes));
        return m != 0 ? m : kAllNotes;
    }
    const NoteMask m = (NoteMask) (scaleMask (root, id) ^ (toggles & kAllNotes));
    return m != 0 ? m : scaleMask (root, id); // never allow an empty note set
}

int VocalEngine::familyScale (int userScale, bool minor)
{
    if (minor)
        return isMinorFamily (userScale) ? userScale : (int) ScaleId::Minor;
    return isMajorFamily (userScale) ? userScale : (int) ScaleId::Major;
}

int VocalEngine::computeLatencySamples (double sampleRate, const VocalStructure& s)
{
    if (s.route!=0) return 0;
    EngineConfig c;
    c.sampleRate = sampleRate;
    c.minHz = s.minHz();
    c.stabilizerMs = s.stabilizerMs();
    return (s.live?Live::latency(sampleRate,VocalDrive::kLatency):TuneEngine::computeLatencySamples(c)) + VocalDrive::kLatency;
}

void VocalEngine::prepare (double sampleRate, int maxBlockSize, const VocalStructure& s)
{
    fs = sampleRate;
    maxBlock = std::max (1, maxBlockSize);
    structure = s;

    EngineConfig c;
    c.sampleRate = fs;
    c.maxBlockSize = kChunk;
    c.numChannels = 2;
    c.minHz = s.minHz();
    c.stabilizerMs = s.stabilizerMs();
    c.live = s.live;
    tune.prepare (c);
    driveLatency = VocalDrive::kLatency;
    live.prepare(fs,driveLatency); vocoder.prepare(fs);
    latency = s.route!=0 ? 0 : (s.live?Live::latency(fs,driveLatency):tune.getLatencySamples()) + driveLatency;
    dryDelaySamples = latency; // whole samples: bypass is bit-exact and aligned with the host's PDC

    keys.prepare (fs);
    tone.prepare (fs, 2);
    comp.prepare (fs);
    deEss.prepare (fs, 2);
    drive.prepare (fs, 2);
    filter.prepare (fs);
    stutter.prepare (fs);
    autoPan.prepare (fs);
    delay.prepare (fs);
    throws.prepare (fs);
    reverb.prepare (fs);
    widthFx.prepare (fs);
    for (auto& d : dryHistory)
        d.prepare (latency + kChunk + 64);
    for (int ch = 0; ch < 2; ++ch)
    {
        octDownLp[(size_t) ch].setCoeffs (BiquadCoeffs::lowPass (fs, 3500.0, 0.7071));
        octUpHp[(size_t) ch].setCoeffs (BiquadCoeffs::highPass (fs, 260.0, 0.7071));
    }

    auto alloc = [] (std::vector<std::vector<float>>& v, int ch) { v.assign ((size_t) ch, std::vector<float> ((size_t) kChunk, 0.0f)); };
    alloc (inScratch, 2);
    alloc (mainOut, 2);
    alloc (layerOut, TuneEngine::kMaxLayers);
    alloc (bus, 2);
    alloc (wet, 2);
    monoScratch.assign ((size_t) kChunk, 0.0f);
    sideMono.assign ((size_t) kChunk, 0.0f);
    throwSource.assign ((size_t) kChunk, 0.0f);
    layerPtrs.clear();
    for (auto& l : layerOut)
        layerPtrs.push_back (l.data());

    wetGain.reset (fs, 0.03, 1.0f);
    outGain.reset (fs, 0.03, 1.0f);
    reset();
}

void VocalEngine::reset()
{
    tune.reset();
    telemetry.listening=false; telemetry.listenRoot=-1;
    leadCursor=0;
    for(auto& d:leadDelay)d.fill(0.f);
    soloGain.reset(fs,.012,0.f);
    returnPos=0;
    quiet=0; flip=inPhrase=false; firstBlock=true; morph=0;
    live.reset(); vocoder.reset();
    keys.reset();
    tone.reset();
    comp.reset();
    deEss.reset();
    drive.reset();
    filter.reset();
    crusher.reset();
    stutter.reset();
    autoPan.reset();
    delay.reset();
    throws.reset();
    reverb.reset();
    widthFx.reset();
    for (auto& d : dryHistory)
        d.clear();
    for (int ch = 0; ch < 2; ++ch)
    {
        octDownLp[(size_t) ch].reset();
        octUpHp[(size_t) ch].reset();
    }
    lastPointTime = lastVocalObsTime = -1.0e18;
    listening = false;
}

void VocalEngine::configureLayers (const VocalParams& p)
{
    LayerSettings l;
    l.enabled = p.octDownLevel > 0.001f;
    l.semitones = -12.0f;
    l.formantSemis = p.octDownFormant;
    l.gain = p.octDownLevel;
    l.seed = 11;
    tune.setLayer (OctDown, l);

    l = LayerSettings {};
    l.enabled = p.octUpLevel > 0.001f;
    l.semitones = 12.0f;
    l.formantSemis = p.octUpFormant;
    l.gain = p.octUpLevel;
    l.seed = 12;
    tune.setLayer (OctUp, l);

    for (int h = 0; h < 2; ++h)
    {
        l = LayerSettings {};
        const float level = h == 0 ? p.harm1Level : p.harm2Level;
        l.enabled = level > 0.001f;
        l.intervalMode = LayerSettings::Interval::ScaleSteps;
        l.scaleSteps = h == 0 ? p.harm1Steps : p.harm2Steps;
        l.detuneCents = h == 0 ? 4.0f : -4.0f;
        l.delayMs = h == 0 ? 7.0f : 11.0f;
        l.driftCents = 3.0f;
        l.gain = level;
        l.seed = (uint32_t) (21 + h);
        tune.setLayer (Harm1 + h, l);
    }

    for (int d = 0; d < 2; ++d)
    {
        l = LayerSettings {};
        const float amt = clampValue (p.doubleAmount, 0.0f, 1.0f);
        l.enabled = amt > 0.001f;
        l.detuneCents = (d == 0 ? 1.0f : -1.0f) * (5.0f + 9.0f * amt);
        l.delayMs = d == 0 ? 14.0f : 21.0f;
        l.timingDriftMs = 8.0f;
        l.driftCents = 6.0f;
        l.driftRateHz = d == 0 ? 1.3f : 1.7f;
        l.formantSemis = d == 0 ? 0.25f : -0.25f;
        l.gain = 0.55f * amt;
        l.seed = (uint32_t) (31 + d);
        tune.setLayer (DoubleL + d, l);
    }

    l = LayerSettings {};
    l.enabled = p.throwMix > 0.001f && std::abs (p.throwPitch) > 0.01f;
    l.semitones = p.throwPitch;
    l.formantFollow = 1.0f; // pitched throws keep the squeaky / demonic character
    l.gain = 1.0f;
    l.seed = 41;
    tune.setLayer (ThrowVoice, l);

    const int crowdCount = (int) std::lround (clampValue (p.crowd, 0.0f, 1.0f) * kCrowdVoices);
    for (int i = 0; i < kCrowdVoices; ++i)
    {
        l = LayerSettings {};
        l.enabled = i < crowdCount;
        l.semitones = kCrowd[i].semis;
        l.formantSemis = kCrowd[i].formant;
        l.delayMs = kCrowd[i].delayMs;
        l.timingDriftMs = 18.0f;
        l.detuneCents = (i % 2 ? 1.0f : -1.0f) * (6.0f + 3.0f * (float) i);
        l.driftCents = 10.0f;
        l.driftRateHz = 0.9f + 0.23f * (float) i;
        l.gain = 0.55f / std::sqrt ((float) std::max (1, crowdCount));
        l.seed = (uint32_t) (51 + i);
        tune.setLayer (CrowdFirst + i, l);
    }
}

void VocalEngine::process (const float* const* in, int numIn, const float* const* sidechain, int numSide,
                           float* const* out, int numOut, int n, const VocalParams& params, const HostInfo& host,
                           NoteMask midiHeld, int midiLastNote)
{
    // Limit control lag on large host blocks, even when the host uses 4096 frames.
    const int span=structure.live && !structure.route ? std::min(kChunk,int(fs*.0015)+1) : kChunk;
    for (int offset = 0; offset < n; offset += span)
        processChunk (in, numIn, sidechain, numSide, out, numOut, offset, std::min (span, n - offset), params, host, midiHeld, midiLastNote);
}

void VocalEngine::processChunk (const float* const* in, int numIn, const float* const* sidechain, int numSide,
                                float* const* out, int numOut, int offset, int n, const VocalParams& initial, const HostInfo& host,
                                NoteMask midiHeld, int midiLastNote)
{
    // ---- input -------------------------------------------------------------------------------
    float inPeak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* src = in[std::min (ch, numIn - 1)] + offset;
        auto& dst = inScratch[(size_t) ch];
        for (int i = 0; i < n; ++i)
        {
            const float x = std::isfinite (src[i]) ? src[i] : 0.0f;
            dst[(size_t) i] = x;
            inPeak = std::max (inPeak, std::abs (x));
        }
    }

    // Dedicated post-limiter insert / parallel FX bus. No pitch detector,
    // oversampling, lookahead or keyed ducking is in this signal path.
    if(structure.route!=0)
    {
        const auto& p=initial;
        const bool wetOnly=structure.route==2;
        for(auto& w:wet)std::fill_n(w.data(),n,0.f);
        reverb.setSettings({p.bypass ? 0.f : p.reverbMix,p.reverbSize,p.reverbDamping,p.reverbPredelayMs,0.f});
        reverb.process(inScratch[0].data(),inScratch[1].data(),inScratch[0].data(),wet[0].data(),wet[1].data(),n);
        widthFx.setWidth(p.width);
        widthFx.process(wet[0].data(),wet[1].data(),n);
        wetGain.setTarget(p.bypass ? 0.f : 1.f);
        outGain.setTarget(p.bypass ? 1.f : dbToGain(clampValue(p.outputDb,-24.f,12.f)));
        if(firstBlock){outGain.snapToTarget();wetGain.snapToTarget();firstBlock=false;}
        float peak=0;
        for(int i=0;i<n;++i)
        {
            const float w=wetGain.next(),g=outGain.next();
            float pair[2];
            for(int c=0;c<2;++c){
                float y=g*((wetOnly?0.f:inScratch[c][i])+w*wet[c][i]);
                if(p.safetyClip && !p.bypass)y=SafetyClipper::process(y);
                pair[c]=std::isfinite(y)?y:0.f;
                peak=std::max(peak,std::abs(pair[c]));
            }
            out[0][offset+i]=numOut>=2?pair[0]:.5f*(pair[0]+pair[1]);
            if(numOut>=2)out[1][offset+i]=pair[1];
        }
        telemetry.inPeak.store(std::max(inPeak,telemetry.inPeak.load(std::memory_order_relaxed)),std::memory_order_relaxed);
        telemetry.outPeak.store(std::max(peak,telemetry.outPeak.load(std::memory_order_relaxed)),std::memory_order_relaxed);
        returnPos+=n;
        telemetry.outputTimeSeconds.store(double(returnPos)/fs,std::memory_order_relaxed);
        return;
    }
    VocalParams p=initial;
    if(inPeak<.003f) quiet+=n/fs;
    else if(inPeak>.011f){
        if(inPhrase && quiet>.24) flip=!flip;
        inPhrase=true; quiet=0;
    }
    bool alt=p.switchMode==1||(p.switchMode==2&&flip)||(p.switchMode==3&&midiHeld);
    if(firstBlock)morph=alt?1.f:0.f;
    morph+=float((alt?1.-morph:-morph)*(1.-std::exp(-3.*n/(fs*.001*std::max(8.f,p.morphMs)))));
    telemetry.persona.store(morph);
    p.transpose=clampValue(p.transpose+morph*p.altShift,-24.f,24.f);
    p.formantSemis=clampValue(p.formantSemis+morph*p.altColor,-12.f,12.f);
    p.presenceDb=clampValue(p.presenceDb+morph*p.altTone,-12.f,12.f);
    p.octDownLevel=std::min(1.f,p.octDownLevel+morph*p.altLayer);

    // ---- key ---------------------------------------------------------------------------------
    const int req = listenRequest.exchange (0);
    if (req == 1)
    {
        keys.startListen();
        listening = true;
    }
    else if (req == 2)
    {
        keys.stopListen();
        listening = false;
    }

    if (sidechain != nullptr && numSide > 0)
    {
        for (int i = 0; i < n; ++i)
        {
            float s = 0.0f;
            for (int ch = 0; ch < numSide; ++ch)
                if(const float a=sidechain[ch][offset+i];std::isfinite(a)) s+=a;
            sideMono[(size_t) i] = s / (float) numSide;
        }
        keys.processBeat (sideMono.data(), n);
    }

    const KeyResult beatKey = keys.getResult (KeyDetector::Source::Beat);
    const KeyResult vocalKey = keys.getResult (KeyDetector::Source::Vocal);
    const bool beatActive = numSide>0 && keys.getBeatActivity() > 1.5f && beatKey.valid;
    const KeyResult& detected = beatActive ? beatKey : vocalKey;

    int root = clampValue (p.keyRoot, 0, 11), scale = p.scale, keySource = 0;
    NoteMask mask;
    if (p.keyMode == 1 && detected.valid)
    {
        root = detected.root;
        scale = familyScale (p.scale, detected.minor);
        keySource = beatActive ? 1 : 2;
        mask = scaleFor (root, scale, 0);
    }
    else
    {
        mask = scaleFor (root, scale, p.noteToggles);
    }

    // ---- tuner -------------------------------------------------------------------------------
    TunerSettings ts;
    ts.speedMs = p.speedMs;
    ts.amount = p.amount;
    ts.sustain = p.sustain;
    ts.flex = p.flex;
    ts.grip = p.grip;
    ts.stabilizerMs = structure.stabilizerMs();
    ts.transpose = p.transpose + p.fineCents * 0.01f;
    ts.a4 = clampValue (p.a4, 400.0f, 480.0f);
    ts.mask = mask;
    ts.glideMs=p.glideMs;
    int chord=numSide>0?keys.getChord():-1;
    telemetry.chord.store(chord);
    if(p.chordLock && chord>=0)
        ts.chordMask=rotateMask(NoteMask(1|(1<<(chord>=12?3:4))|(1<<7)),chord%12);
    ts.vibratoCents = p.vibratoCents;
    ts.vibratoRateHz = p.vibratoRateHz;
    ts.vibratoDelayMs = p.vibratoDelayMs;
    ts.springAmount = p.springAmount;
    ts.springRateHz = p.springRateHz;
    if (p.midiMode == 1 && midiHeld != 0)
        ts.midiMask = midiHeld;
    if (p.midiMode == 2 && midiLastNote >= 0)
        ts.midiExactNote = midiLastNote;
    tune.setTunerSettings (ts);

    const float sens = clampValue (p.sensitivity, 0.0f, 1.0f);
    tune.setDetectorSensitivity (0.18f + 0.24f * sens, -64.0f + 14.0f * (1.0f - sens));

    MainVoiceSettings mv;
    mv.formantSemis = p.formantSemis;
    mv.formantFollow = p.formantFollow;
    tune.setMainVoice (mv);
    configureLayers (p);

    const float* inPtrs[2] = { inScratch[0].data(), inScratch[1].data() };
    float* mainPtrs[2] = { mainOut[0].data(), mainOut[1].data() };
    tune.process (inPtrs, structure.live ? nullptr : mainPtrs, layerPtrs.data(), n);
    if (structure.live) live.run(inPtrs,mainPtrs,n,tune.getTuner(),p.clarity);
    // Keep a clean tap hot even while processing the full chain, aligned to the
    // oversampled path. No FX buffers are flushed or restarted when auditioning.
    for(int i=0;i<n;++i){
        for(int ch=0;ch<2;++ch){
            lead[ch][i]=leadDelay[ch][leadCursor];
            leadDelay[ch][leadCursor]=mainPtrs[ch][i];
        }
        leadCursor=(leadCursor+1)%VocalDrive::kLatency;
    }
    auto& curve=tune.getTuner();
    auto* now=curve.pointNear(structure.live?curve.horizon():double(tune.getOutputPosition())-.5*n);
    vocoder.process(mainPtrs[0],mainPtrs[1],n,now && now->voiced?midiToHz(now->midiOut,p.a4):0.,p.vocoder);

    // ---- layers -> stereo bus ----------------------------------------------------------------
    for (int ch = 0; ch < 2; ++ch)
        std::copy (mainOut[(size_t) ch].begin(), mainOut[(size_t) ch].begin() + n, bus[(size_t) ch].begin());

    auto addMono = [&] (int layer, float pan, int filterKind) {
        if (! tune.isLayerActive (layer))
            return;
        float gl, gr;
        panGains (pan, gl, gr);
        const auto& src = layerOut[(size_t) layer];
        for (int i = 0; i < n; ++i)
        {
            float x = src[(size_t) i];
            float xl = x, xr = x;
            if (filterKind == 1) { xl = octDownLp[0].process (x); xr = xl; }
            if (filterKind == 2) { xl = octUpHp[0].process (x); xr = xl; }
            bus[0][(size_t) i] += xl * gl;
            bus[1][(size_t) i] += xr * gr;
        }
    };
    addMono (OctDown, 0.0f, 1);
    addMono (OctUp, 0.0f, 2);
    addMono (Harm1, -0.3f, 0);
    addMono (Harm2, 0.3f, 0);
    const float dw = 0.3f + 0.7f * clampValue (p.doubleWidth, 0.0f, 1.0f);
    addMono (DoubleL, -dw, 0);
    addMono (DoubleR, dw, 0);
    for (int i = 0; i < kCrowdVoices; ++i)
        addMono (CrowdFirst + i, kCrowd[i].pan, 0);

    // ---- chain -------------------------------------------------------------------------------
    float* busPtrs[2] = { bus[0].data(), bus[1].data() };
    tone.update ({ p.lowCutHz, p.bodyDb, p.presenceDb, p.airDb });
    tone.processLowCutAndBody (busPtrs, 2, n);
    comp.setAmount (p.comp);
    comp.process (busPtrs, 2, n);
    deEss.setAmount (p.deEss);
    deEss.process (busPtrs, 2, n);
    drive.setMode ((VocalDrive::Mode) clampValue (p.driveMode, 0, 2));
    drive.setAmount (p.drive);
    drive.process (busPtrs, 2, n, structure.live);
    tone.processPresenceAndAir (busPtrs, 2, n);

    FilterSettings fset { p.filterMix, p.filterType, p.filterCutoffHz, p.filterResonance, p.filterLfoDivision, p.filterLfoDepth };
    filter.setSettings (fset, host.bpm);
    filter.process (bus[0].data(), bus[1].data(), n);
    crusher.setSettings ({ p.crushMix, p.crushBits, p.crushDownsample });
    crusher.process (bus[0].data(), bus[1].data(), n);
    stutter.setSettings ({ p.stutterAmount, p.stutterDivision, p.stutterRepeats }, host.bpm);
    stutter.process (bus[0].data(), bus[1].data(), n);
    autoPan.setSettings ({ p.panDepth, p.panDivision, p.tremolo }, host.bpm);
    autoPan.process (bus[0].data(), bus[1].data(), n);

    // ---- space (sends) -----------------------------------------------------------------------
    for (int i = 0; i < n; ++i)
        monoScratch[(size_t) i] = 0.5f * (bus[0][(size_t) i] + bus[1][(size_t) i]);
    for (auto& w : wet)
        std::fill (w.begin(), w.begin() + n, 0.0f);

    delay.setSettings ({ p.delayMix, p.delayFeedback, p.delayDivision, p.delayPingPong, 0.6f }, host.bpm);
    delay.process (bus[0].data(), bus[1].data(), monoScratch.data(), wet[0].data(), wet[1].data(), n);

    const bool pitchedThrow = tune.isLayerActive (ThrowVoice);
    for (int i = 0; i < n; ++i)
        throwSource[(size_t) i] = pitchedThrow ? layerOut[ThrowVoice][(size_t) i] : monoScratch[(size_t) i];
    throws.setSettings ({ p.throwMix, p.throwDivision, 0.55f, 320.0f }, host.bpm);
    throws.process (monoScratch.data(), throwSource.data(), wet[0].data(), wet[1].data(), n);

    reverb.setSettings ({ p.reverbMix, p.reverbSize, p.reverbDamping, p.reverbPredelayMs, 0.3f });
    reverb.process (bus[0].data(), bus[1].data(), monoScratch.data(), wet[0].data(), wet[1].data(), n);

    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < n; ++i)
            bus[(size_t) ch][(size_t) i] += wet[(size_t) ch][(size_t) i];
    widthFx.setWidth (p.width);
    widthFx.process (bus[0].data(), bus[1].data(), n);

    // ---- output: latency-aligned dry/wet, bypass, gain, safety -------------------------------
    soloGain.setTarget(p.tuneOnly?1.f:0.f);
    if(firstBlock)soloGain.snapToTarget();
    wetGain.setTarget (p.bypass ? 0.0f : clampValue (p.mix, 0.0f, 1.0f));
    outGain.setTarget (p.bypass?1.0f:dbToGain (clampValue (p.outputDb, -24.0f, 24.0f)));
    if(firstBlock){outGain.snapToTarget();wetGain.snapToTarget();firstBlock=false;}
    float outPeak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float wg = wetGain.next(), solo=soloGain.next();
        const float og = outGain.next();
        float o[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& h = dryHistory[(size_t) ch];
            h.push (inScratch[(size_t) ch][(size_t) i]);
            const double pos = (double) (h.end() - 1) - dryDelaySamples;
            const float dry = pos == std::floor (pos) ? h.at ((int64_t) pos) : SincInterpolator::get().read (h, pos);
            const float fx=bus[ch][i];
            const float signal=solo==1.f?lead[ch][i]:fx+solo*(lead[ch][i]-fx);
            float v = wg==1.f?signal:dry + wg * (signal-dry);
            v *= og;
            if (p.safetyClip && ! p.bypass)
                v = SafetyClipper::process (v);
            o[ch] = std::isfinite (v) ? v : 0.0f;
            outPeak = std::max (outPeak, std::abs (o[ch]));
        }
        if (numOut >= 2)
        {
            out[0][offset + i] = o[0];
            out[1][offset + i] = o[1];
        }
        else
        {
            out[0][offset + i] = 0.5f * (o[0] + o[1]);
        }
    }

    // ---- telemetry ---------------------------------------------------------------------------
    telemetry.inPeak.store (std::max (inPeak, telemetry.inPeak.load (std::memory_order_relaxed)), std::memory_order_relaxed);
    telemetry.outPeak.store (std::max (outPeak, telemetry.outPeak.load (std::memory_order_relaxed)), std::memory_order_relaxed);
    telemetry.compGrDb.store (comp.getGainReductionDb(), std::memory_order_relaxed);
    telemetry.deEssDb.store (deEss.getReductionDb(), std::memory_order_relaxed);
    telemetry.outputTimeSeconds.store ((double) (tune.getInputPosition()-latency) / fs, std::memory_order_relaxed);
    telemetry.keyRoot.store (root, std::memory_order_relaxed);
    telemetry.keyMinor.store (p.keyMode == 1 && detected.valid ? detected.minor : isMinorFamily (scale), std::memory_order_relaxed);
    telemetry.keySource.store (keySource, std::memory_order_relaxed);
    telemetry.keyConfidence.store (keySource ? detected.confidence : 1.0f, std::memory_order_relaxed);
    telemetry.beatActivity.store (keys.getBeatActivity(), std::memory_order_relaxed);
    telemetry.beatTuningCents.store (beatKey.tuningCents, std::memory_order_relaxed);
    telemetry.activeNoteMask.store (ts.midiMask != 0 ? ts.midiMask : mask, std::memory_order_relaxed);
    telemetry.listening.store (listening, std::memory_order_relaxed);
    if (listening)
    {
        telemetry.listenRoot.store (detected.valid ? detected.root : -1, std::memory_order_relaxed);
        telemetry.listenMinor.store (detected.minor, std::memory_order_relaxed);
        telemetry.listenConfidence.store (detected.valid ? detected.confidence : 0.0f, std::memory_order_relaxed);
    }
    const auto& chroma = beatActive ? beatKey.chroma : vocalKey.chroma;
    float cmax = 1e-9f;
    for (float c : chroma)
        cmax = std::max (cmax, c);
    for (int i = 0; i < 12; ++i)
        telemetry.chroma[(size_t) i].store (chroma[(size_t) i] / cmax, std::memory_order_relaxed);

    publishPitch (p);
}

void VocalEngine::publishPitch (const VocalParams& p)
{
    const auto& tuner = tune.getTuner();
    const double transpose = p.transpose + p.fineCents * 0.01;
    tuner.forEachOutputSince (lastPointTime, [&] (const TunerPoint& tp) {
        PitchSnapshot s;
        s.time = tp.time / fs;
        s.midiIn = tp.midiIn - float(transpose);
        s.midiOut = tp.midiOut;
        s.speedMs = tp.appliedSpeedMs;
        s.target = tp.targetNote;
        s.voiced = tp.voiced;
        pitchQueue.push (s);
        lastPointTime = tp.time;

        // Sung notes feed the vocal key detector (stable, voiced points only).
        if (tp.voiced)
        {
            const double dt = (tp.time - lastVocalObsTime) / fs;
            if (dt > 0.0 && dt < 0.05)
                keys.addVocalObservation ((float) (tp.midiIn - transpose), (float) dt, 1.0f);
            lastVocalObsTime = tp.time;
        }
    });
}

} // namespace yt::dsp
