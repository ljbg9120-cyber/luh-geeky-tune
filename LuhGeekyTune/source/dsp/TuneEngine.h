// LuhGeekyTune - tuning engine: shared analysis (detector -> track -> marks -> tuner) feeding a
// stereo main PSOLA voice and up to kMaxLayers mono layer voices (octaves, harmonies,
// doubles, throws, crowd).
#pragma once

#include "PsolaVoice.h"
#include "Tuner.h"
#include <memory>

namespace yt::dsp
{
struct EngineConfig
{
    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    int numChannels = 2;
    double minHz = 80.0;        // lowest expected input pitch (voice range)
    double maxHz = 1100.0;
    float stabilizerMs = 0.0f;  // Note Stabilizer window (structural: sets latency)
    bool live = false;
};

struct MainVoiceSettings
{
    float formantSemis = 0.0f;   // formant shift
    float formantFollow = 0.0f;  // 0 = formants preserved, 1 = formants follow the pitch shift
    float gain = 1.0f;
};

struct LayerSettings
{
    enum class Interval { Semitones, ScaleSteps };
    bool enabled = false;
    Interval intervalMode = Interval::Semitones;
    float semitones = 0.0f;
    int scaleSteps = 0;
    float detuneCents = 0.0f;
    float driftCents = 0.0f;      // slow random pitch wander
    float driftRateHz = 1.2f;
    float delayMs = 0.0f;         // constant lag behind the main voice
    float timingDriftMs = 0.0f;   // slow random timing wander (re-sung feel)
    float formantSemis = 0.0f;
    float formantFollow = 0.0f;
    float gain = 1.0f;
    uint32_t seed = 1;
};

class TuneEngine
{
public:
    static constexpr int kMaxLayers = 16;
    static constexpr int kChunk = 256;

    TuneEngine();
    ~TuneEngine();

    void prepare (const EngineConfig& config);
    void reset();
    const EngineConfig& getConfig() const noexcept { return config; }

    int getLatencySamples() const noexcept { return latency; }
    static int computeLatencySamples (const EngineConfig& config);

    void setTunerSettings (const TunerSettings& s) noexcept { tuner.setSettings (s); }
    const TunerSettings& getTunerSettings() const noexcept { return tuner.getSettings(); }
    void setMainVoice (const MainVoiceSettings& s) noexcept { mainSettings = s; }
    void setLayer (int index, const LayerSettings& s) noexcept;
    void setDetectorSensitivity (float voicingThreshold, float gateDb) noexcept;

    // in/out: numChannels channels of n samples. layerOut: kMaxLayers mono buffers of n samples
    // (may be nullptr when no layers are used). Inactive layers are filled with zeros.
    void process (const float* const* in, float* const* mainOut, float* const* layerOut, int n);

    bool isLayerActive (int index) const noexcept;

    // Analysis access for the UI / key detection / diagnostics.
    const Tuner& getTuner() const noexcept { return tuner; }
    const PitchTrack& getTrack() const noexcept { return track; }
    const PitchMarker& getMarker() const noexcept { return marker; }
    int64_t getInputPosition() const noexcept { return inputPos; }      // samples received
    int64_t getOutputPosition() const noexcept { return inputPos - latency; } // timeline being output
    int64_t getUnderruns() const noexcept;
    int64_t getLateSamples() const noexcept;

private:
    class MainProvider;
    class LayerProvider;
    struct LayerState;

    void processChunk (const float* const* in, float* const* mainOut, float* const* layerOut, int offset, int n);
    void prune(bool renderedMain);

    EngineConfig config;
    int latency = 0;
    int64_t inputPos = 0;

    std::vector<HistoryBuffer> rawHistory; // per channel
    HistoryBuffer monoHistory, analysisHistory;
    Biquad hp1, hp2;
    std::vector<float> monoScratch;
    std::vector<PitchFrame> frameScratch;

    PitchDetector detector;
    PitchTrack track;
    PitchMarker marker;
    Tuner tuner;

    LinearSmoother neutral;
    MainVoiceSettings mainSettings;
    PsolaVoice mainVoice;
    std::unique_ptr<MainProvider> mainProvider;
    std::vector<std::unique_ptr<LayerState>> layers;
};

} // namespace yt::dsp
