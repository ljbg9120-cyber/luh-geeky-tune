// LuhGeekyTune - the complete vocal processor: tuning engine + layers + chain + ad-lib FX + space.
#pragma once

#include "KeyDetector.h"
#include "Live.h"
#include "fx/ExtraVoices.h"
#include "SpscQueue.h"
#include "TuneEngine.h"
#include "VocalParams.h"
#include "fx/AdlibFx.h"
#include "fx/Drive.h"
#include "fx/Dynamics.h"
#include "fx/TimeFx.h"
#include "fx/Tone.h"
#include <atomic>

namespace yt::dsp
{
// One point of the pitch display (sent to the UI).
struct PitchSnapshot
{
    double time = 0.0;      // seconds on the output timeline
    float midiIn = 0.0f;    // what was sung (+ transpose)
    float midiOut = 0.0f;   // what comes out
    float speedMs = 0.0f;   // retune time actually applied (Sustain gauge)
    int16_t target = -1;
    bool voiced = false;
};

// Values the UI reads (written by the audio thread, relaxed atomics).
struct EngineTelemetry
{
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, compGrDb { 0.0f }, deEssDb { 0.0f };
    std::atomic<double> outputTimeSeconds { 0.0 };
    std::atomic<int> keyRoot { -1 }, keySource { 0 };  // source: 0 manual, 1 beat, 2 vocal
    std::atomic<bool> keyMinor { true }, listening { false };
    std::atomic<float> keyConfidence { 0.0f }, beatActivity { 0.0f }, beatTuningCents { 0.0f };
    std::atomic<int> chord {-1};
    std::atomic<float> persona {0};
    std::atomic<int> listenRoot { -1 };
    std::atomic<bool> listenMinor { true };
    std::atomic<float> listenConfidence { 0.0f };
    std::atomic<int> activeNoteMask { 0 };              // effective allowed notes (for the keyboard)
    std::array<std::atomic<float>, 12> chroma {};
};

class VocalEngine
{
public:
    VocalEngine();

    void prepare (double sampleRate, int maxBlockSize, const VocalStructure& structure);
    void reset();
    const VocalStructure& getStructure() const noexcept { return structure; }
    int getLatencySamples() const noexcept { return latency; }
    static int computeLatencySamples (double sampleRate, const VocalStructure& structure);

    // in: numIn channels (1 or 2). sidechain may be nullptr. out: numOut channels (1 or 2).
    void process (const float* const* in, int numIn, const float* const* sidechain, int numSide,
                  float* const* out, int numOut, int n, const VocalParams& params, const HostInfo& host,
                  NoteMask midiHeld, int midiLastNote);

    // UI access (thread-safe).
    SpscQueue<PitchSnapshot>& getPitchQueue() noexcept { return pitchQueue; }
    EngineTelemetry& getTelemetry() noexcept { return telemetry; }
    int64_t underruns() const {return tune.getUnderruns();}
    int64_t late() const {return tune.getLateSamples();}
    void requestListen (bool start) noexcept { listenRequest.store (start ? 1 : 2); }

    // Effective scale mask for the given params and detected key (also used by the UI).
    static NoteMask scaleFor (int root, int scale, NoteMask toggles);
    static int familyScale (int userScale, bool minor);

private:
    void processChunk (const float* const* in, int numIn, const float* const* sidechain, int numSide,
                       float* const* out, int numOut, int offset, int n, const VocalParams& p, const HostInfo& host,
                       NoteMask midiHeld, int midiLastNote);
    void configureLayers (const VocalParams& p);
    void publishPitch (const VocalParams& p);

    static constexpr int kChunk = 256;
    static constexpr int kCrowdVoices = 8;
    enum Layer { OctDown = 0, OctUp, Harm1, Harm2, DoubleL, DoubleR, ThrowVoice, CrowdFirst };

    double fs = 48000.0;
    int maxBlock = 512, latency = 0, driveLatency = 0;
    VocalStructure structure;

    int64_t returnPos=0;
    Live live;
    ChannelVocoder vocoder;
    double quiet = 0;
    bool flip=false, inPhrase=false, firstBlock=true;
    float morph=0;
    TuneEngine tune;
    KeyDetector keys;
    ToneEq tone;
    VocalCompressor comp;
    DeEsser deEss;
    VocalDrive drive;
    SweepFilter filter;
    Crusher crusher;
    Stutter stutter;
    AutoPan autoPan;
    SyncedDelay delay;
    PhraseThrow throws;
    FdnReverb reverb;
    StereoWidth widthFx;
    std::array<HistoryBuffer, 2> dryHistory; // latency-aligned dry path (sub-sample exact)
    double dryDelaySamples = 0.0;
    std::array<Biquad, 2> octDownLp, octUpHp;

    std::vector<std::vector<float>> inScratch, mainOut, layerOut, bus, wet;
    std::vector<float> monoScratch, sideMono, throwSource;
    std::vector<float*> layerPtrs;

    LinearSmoother wetGain, outGain, soloGain;
    std::array<std::array<float,VocalDrive::kLatency>,2> leadDelay{};
    int leadCursor=0;
    std::array<std::array<float,kChunk>,2> lead{};
    double lastPointTime = -1.0e18, lastVocalObsTime = -1.0e18;
    std::atomic<int> listenRequest { 0 };
    bool listening = false;

    SpscQueue<PitchSnapshot> pitchQueue { 8192 };
    EngineTelemetry telemetry;
};

} // namespace yt::dsp
