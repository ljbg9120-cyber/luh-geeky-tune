// Offline renderer for the complete VocalEngine (tuning + layers + chain + FX).
// usage: render_full in.wav out.wav [side=beat.wav] [param=value ...]
#include "../../source/dsp/VocalEngine.h"
#include "WavIO.h"
#include <chrono>
#include <cstdlib>
#include <map>
using namespace yt;
int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: render_full in.wav out.wav [k=v...]\n"); return 1; }
    std::map<std::string, std::string> a;
    for (int i = 3; i < argc; ++i) { std::string s = argv[i]; auto e = s.find ('='); if (e != std::string::npos) a[s.substr (0, e)] = s.substr (e + 1); }
    auto f = [&] (const char* k, float d) { return a.count (k) ? std::strtof (a[k].c_str(), nullptr) : d; };
    auto in = test::readWav (argv[1]);
    test::Audio side; bool hasSide = a.count ("side") > 0; if (hasSide) side = test::readWav (a["side"]);
    dsp::VocalStructure st; st.voiceRange = (int) f ("range", 1); st.stabilizer = (int) f ("stab", 0);
    st.live = f("live",0)>.5f; st.route=(int)f("route",0);
    dsp::VocalEngine eng; const int block = (int) f ("block", 512); eng.prepare (in.sampleRate, block, st);
    dsp::VocalParams p;
#define P(name) p.name = f (#name, p.name)
#define PI(name) p.name = (int) f (#name, (float) p.name)
    P(grip); P(clarity); P(speedMs); P(amount); P(sustain); P(flex); PI(keyRoot); PI(scale); PI(keyMode); P(transpose); P(formantSemis); P(formantFollow);
    P(octDownLevel); P(octUpLevel); P(harm1Level); P(harm2Level); P(doubleAmount); P(crowd); P(lowCutHz); P(bodyDb); P(presenceDb); P(airDb);
    P(deEss); P(comp); P(drive); PI(driveMode); P(delayMix); P(delayFeedback); PI(delayDivision); P(throwMix); P(throwPitch); P(reverbMix); P(reverbSize);
    P(stutterAmount); P(filterMix); P(filterLfoDepth); P(crushMix); P(panDepth); P(width); P(mix); P(outputDb); P(springAmount); P(vibratoCents);
    P(vocoder);PI(switchMode);P(altShift);P(altLayer);P(altColor);P(morphMs);P(altTone);
    p.tuneOnly=f("tuneOnly",0)>.5f;
    p.bypass = f ("bypass", 0) > 0.5f;
    const int L = eng.getLatencySamples(), total = in.numSamples(), padded = total + L;
    test::Audio out; out.sampleRate = in.sampleRate; out.channels.assign (2, std::vector<float> ((size_t) padded, 0.0f));
    std::vector<std::vector<float>> ib (2, std::vector<float> ((size_t) block)), sb (2, std::vector<float> ((size_t) block)), ob (2, std::vector<float> ((size_t) block));
    dsp::HostInfo host; host.bpm = f ("bpm", 140.0f);
    auto t0 = std::chrono::steady_clock::now();
    for (int pos = 0; pos < padded; pos += block)
    {
        const int n = std::min (block, padded - pos);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i)
        {
            ib[c][i] = pos + i < total ? in.channels[std::min (c, in.numChannels() - 1)][pos + i] : 0.0f;
            sb[c][i] = hasSide && pos + i < side.numSamples() ? side.channels[std::min (c, side.numChannels() - 1)][pos + i] : 0.0f;
        }
        const float* ip[2] = { ib[0].data(), ib[1].data() }; const float* sp[2] = { sb[0].data(), sb[1].data() }; float* op[2] = { ob[0].data(), ob[1].data() };
        eng.process (ip, 2, hasSide ? sp : nullptr, 2, op, 2, n, p, host, 0, -1);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) out.channels[c][pos + i] = ob[c][i];
    }
    double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    test::Audio al; al.sampleRate = in.sampleRate; al.channels.assign (2, std::vector<float> ((size_t) total));
    for (int c = 0; c < 2; ++c) for (int i = 0; i < total; ++i) al.channels[c][i] = out.channels[c][i + L];
    test::writeWav (argv[2], al);
    auto& t = eng.getTelemetry();
    std::printf ("{\"latency\": %d, \"latencyMs\": %.2f, \"rtf\": %.4f, \"key\": %d, \"minor\": %d, \"keySource\": %d, \"conf\": %.2f}\n", L, 1000.0 * L / in.sampleRate, secs / (total / in.sampleRate),
                 t.keyRoot.load(), (int) t.keyMinor.load(), t.keySource.load(), t.keyConfidence.load());
}
