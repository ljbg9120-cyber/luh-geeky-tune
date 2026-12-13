// LuhGeekyTune - musical key detection ("BEAT LOCK").
// Beat audio (sidechain) -> peak-picked, tuning-compensated chromagram -> Krumhansl-Kessler key
// profile correlation. Without a sidechain, the sung notes (from the tuner) build the chromagram.
#pragma once

#include "Biquad.h"
#include "Fft.h"
#include <array>

namespace yt::dsp
{
struct KeyResult
{
    bool valid = false;
    int root = 0;            // 0 = C
    bool minor = true;
    float confidence = 0.0f; // 0..1 (score margin over the runner-up, normalised)
    float tuningCents = 0.0f; // estimated detuning of the beat relative to A440
    std::array<float, 12> chroma {};
};

class KeyDetector
{
public:
    enum class Source { Beat, Vocal };

    void prepare (double sampleRate);
    void reset();

    void setMemorySeconds (float seconds) noexcept { memorySeconds = std::max (1.0f, seconds); }
    // Start a fresh one-shot listen (no decay) for both sources.
    void startListen() noexcept;
    void stopListen() noexcept { listening = false; }
    bool isListening() const noexcept { return listening; }

    // Sidechain beat audio (mono).
    void processBeat (const float* mono, int n);
    // A sung note observation: fractional MIDI pitch held for `seconds`, weight 0..1.
    void addVocalObservation (float midi, float seconds, float weight) noexcept;

    // Seconds of musically active sidechain audio seen recently (0 when no sidechain signal).
    int getChord() const noexcept { return currentChord; } // 0..11 major, 12..23 minor
    float getBeatActivity() const noexcept { return beatActivity; }
    // Current decision for a source, with hysteresis applied (updated as data arrives).
    KeyResult getResult (Source source) const noexcept { return source == Source::Beat ? beatStable : vocalStable; }

private:
    void analyseFrame();
    static KeyResult score (const std::array<float, 12>& chroma);
    void updateStable (KeyResult& stable, const KeyResult& fresh, double& candidateSince, int& candidateKey, double now);

    double fs = 48000.0, fa = 12000.0;
    int decimation = 4, phase = 0;
    std::vector<Biquad> antiAlias;
    static constexpr int kOrder = 12, kSize = 1 << kOrder;
    RealFft fft;
    std::vector<float> ring, frame, window, mags;
    std::vector<std::complex<float>> spec;
    int ringPos = 0, sinceFrame = 0, filled = 0;

    std::array<double, 12> beatChroma {}, vocalChroma {};
    double tuningSin = 0.0, tuningCos = 0.0;
    float memorySeconds = 20.0f;
    bool listening = false;
    float beatActivity = 0.0f;
    double clock = 0.0; // seconds of processed beat audio

    KeyResult beatStable, vocalStable;
    double beatCandSince = 0.0, vocalCandSince = 0.0;
    int currentChord = -1;
    int beatCand = -1, vocalCand = -1;
    double vocalClock = 0.0;
};

} // namespace yt::dsp
