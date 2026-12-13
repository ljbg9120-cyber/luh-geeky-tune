// Offline renderer for the tuning engine: reads a WAV, processes it with the given settings,
// writes the result (latency-compensated) and optional diagnostics.
//
// usage: render in.wav out.wav [key=value ...]
//   key=C scale=minor speed=0 amount=1 sustain=0 flex=0 stab=0 transpose=0 formant=0 follow=0
//   minhz=80 block=512 a4=440 points=points.csv spring=0 vibrato=0
//   layer0="semis=-12;gain=0.7;formant=-2;delay=0;detune=0;drift=0;tdrift=0;steps=0;follow=0"
#include "../../source/dsp/TuneEngine.h"
#include "WavIO.h"
#include <chrono>
#include <cstdlib>
#include <map>
#include <sstream>

using namespace yt;

static std::map<std::string, std::string> parseArgs (int argc, char** argv, int first)
{
    std::map<std::string, std::string> m;
    for (int i = first; i < argc; ++i)
    {
        std::string a = argv[i];
        const auto eq = a.find ('=');
        if (eq != std::string::npos)
            m[a.substr (0, eq)] = a.substr (eq + 1);
    }
    return m;
}

static float num (const std::map<std::string, std::string>& m, const std::string& k, float def)
{
    auto it = m.find (k);
    return it == m.end() ? def : std::strtof (it->second.c_str(), nullptr);
}

static int keyIndex (const std::string& k)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 12; ++i)
        if (k == names[i])
            return i;
    return 0;
}

static dsp::ScaleId scaleIndex (const std::string& s)
{
    for (int i = 0; i < dsp::getNumScales(); ++i)
    {
        std::string n = dsp::getScaleDefinition ((dsp::ScaleId) i).name;
        for (auto& c : n)
            c = (char) std::tolower (c);
        if (n == s)
            return (dsp::ScaleId) i;
    }
    return dsp::ScaleId::Chromatic;
}

static dsp::LayerSettings parseLayer (const std::string& spec, uint32_t seed)
{
    dsp::LayerSettings l;
    l.enabled = true;
    l.seed = seed;
    std::stringstream ss (spec);
    std::string item;
    while (std::getline (ss, item, ';'))
    {
        const auto eq = item.find ('=');
        if (eq == std::string::npos)
            continue;
        const std::string k = item.substr (0, eq);
        const float v = std::strtof (item.substr (eq + 1).c_str(), nullptr);
        if (k == "semis") l.semitones = v;
        else if (k == "steps") { l.intervalMode = dsp::LayerSettings::Interval::ScaleSteps; l.scaleSteps = (int) v; }
        else if (k == "gain") l.gain = v;
        else if (k == "formant") l.formantSemis = v;
        else if (k == "follow") l.formantFollow = v;
        else if (k == "delay") l.delayMs = v;
        else if (k == "detune") l.detuneCents = v;
        else if (k == "drift") l.driftCents = v;
        else if (k == "tdrift") l.timingDriftMs = v;
    }
    return l;
}

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf (stderr, "usage: render in.wav out.wav [key=value ...]\n");
        return 1;
    }
    const auto args = parseArgs (argc, argv, 3);
    test::Audio in = test::readWav (argv[1]);
    const int numCh = in.numChannels();
    const int total = in.numSamples();

    dsp::EngineConfig cfg;
    cfg.sampleRate = in.sampleRate;
    cfg.numChannels = numCh;
    cfg.minHz = num (args, "minhz", 80.0f);
    cfg.stabilizerMs = num (args, "stab", 0.0f);
    const int block = (int) num (args, "block", 512.0f);
    cfg.maxBlockSize = block;

    dsp::TuneEngine engine;
    engine.prepare (cfg);

    dsp::TunerSettings ts;
    const std::string key = args.count ("key") ? args.at ("key") : "C";
    const std::string scale = args.count ("scale") ? args.at ("scale") : "chromatic";
    ts.mask = dsp::scaleMask (keyIndex (key), scaleIndex (scale));
    ts.speedMs = num (args, "speed", 0.0f);
    ts.amount = num (args, "amount", 1.0f);
    ts.sustain = num (args, "sustain", 0.0f);
    ts.grip = num (args,"grip",0.f);
    ts.flex = num (args, "flex", 0.0f);
    ts.stabilizerMs = cfg.stabilizerMs;
    ts.transpose = num (args, "transpose", 0.0f);
    ts.a4 = num (args, "a4", 440.0f);
    ts.springAmount = num (args, "spring", 0.0f);
    ts.vibratoCents = num (args, "vibrato", 0.0f);
    engine.setTunerSettings (ts);

    dsp::MainVoiceSettings ms;
    ms.formantSemis = num (args, "formant", 0.0f);
    ms.formantFollow = num (args, "follow", 0.0f);
    ms.gain = num (args, "maingain", 1.0f);
    engine.setMainVoice (ms);

    int numLayers = 0;
    for (int i = 0; i < dsp::TuneEngine::kMaxLayers; ++i)
    {
        const std::string k = "layer" + std::to_string (i);
        if (args.count (k))
        {
            engine.setLayer (i, parseLayer (args.at (k), (uint32_t) (i + 1)));
            numLayers = i + 1;
        }
    }

    const int latency = engine.getLatencySamples();
    const int padded = total + latency;
    test::Audio out;
    out.sampleRate = in.sampleRate;
    out.channels.assign ((size_t) numCh, std::vector<float> ((size_t) padded, 0.0f));

    std::vector<std::vector<float>> layerBuf ((size_t) dsp::TuneEngine::kMaxLayers, std::vector<float> ((size_t) block, 0.0f));
    std::vector<float*> layerPtrs;
    for (auto& b : layerBuf)
        layerPtrs.push_back (b.data());
    std::vector<std::vector<float>> inBlock ((size_t) numCh, std::vector<float> ((size_t) block, 0.0f));
    std::vector<std::vector<float>> outBlock ((size_t) numCh, std::vector<float> ((size_t) block, 0.0f));

    FILE* pts = args.count ("points") ? std::fopen (args.at ("points").c_str(), "w") : nullptr;
    if (pts)
        std::fprintf (pts, "time,midiIn,midiOut,target,speed,voiced\n");
    double lastPointTime = -1e18;

    const auto start = std::chrono::steady_clock::now();
    for (int pos = 0; pos < padded; pos += block)
    {
        const int n = std::min (block, padded - pos);
        std::vector<const float*> ip;
        std::vector<float*> op;
        for (int c = 0; c < numCh; ++c)
        {
            for (int i = 0; i < n; ++i)
                inBlock[(size_t) c][(size_t) i] = pos + i < total ? in.channels[(size_t) c][(size_t) (pos + i)] : 0.0f;
            ip.push_back (inBlock[(size_t) c].data());
            op.push_back (outBlock[(size_t) c].data());
        }
        engine.process (ip.data(), op.data(), layerPtrs.data(), n);
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
            {
                float v = outBlock[(size_t) c][(size_t) i];
                for (int l = 0; l < numLayers; ++l)
                    v += layerBuf[(size_t) l][(size_t) i];
                out.channels[(size_t) c][(size_t) (pos + i)] = v;
            }

        if (pts)
        {
            engine.getTuner().forEachOutputSince (lastPointTime, [&] (const dsp::TunerPoint& p) {
                std::fprintf (pts, "%.1f,%.4f,%.4f,%d,%.2f,%d\n", p.time, p.midiIn, p.midiOut, (int) p.targetNote, p.appliedSpeedMs, p.voiced ? 1 : 0);
                lastPointTime = p.time;
            });
        }
    }
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
    if (pts)
        std::fclose (pts);

    // Remove the latency so the output lines up with the input.
    test::Audio aligned;
    aligned.sampleRate = in.sampleRate;
    aligned.channels.assign ((size_t) numCh, std::vector<float> ((size_t) total, 0.0f));
    for (int c = 0; c < numCh; ++c)
        for (int i = 0; i < total; ++i)
            aligned.channels[(size_t) c][(size_t) i] = out.channels[(size_t) c][(size_t) (i + latency)];
    test::writeWav (argv[2], aligned);

    std::printf ("{\"latency\": %d, \"latencyMs\": %.2f, \"underruns\": %lld, \"maxOvershootMs\": %.2f, \"late\": %lld, \"rtf\": %.4f}\n",
                 latency, 1000.0 * latency / in.sampleRate, (long long) engine.getUnderruns(),
                 1000.0 * engine.getTuner().getMaxOvershoot() / in.sampleRate, (long long) engine.getLateSamples(),
                 secs / (total / in.sampleRate));
    return 0;
}
