#include "../../source/dsp/KeyDetector.h"
#include "../../source/dsp/Scale.h"
#include "../tools/WavIO.h"
#include <cstdio>
using namespace yt;
int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        auto a = test::readWav(argv[i]);
        dsp::KeyDetector kd; kd.prepare(a.sampleRate);
        const int n = a.numSamples(); int firstValid = -1;
        for (int p = 0; p < n; p += 512) {
            kd.processBeat(a.channels[0].data() + p, std::min(512, n - p));
            auto r = kd.getResult(dsp::KeyDetector::Source::Beat);
            if (r.valid && firstValid < 0) firstValid = p;
        }
        auto r = kd.getResult(dsp::KeyDetector::Source::Beat);
        printf("%-40s -> %s %s conf=%.2f tuning=%+.1fc firstValid=%.2fs\n", argv[i], dsp::noteName(r.root), r.minor ? "minor" : "major", r.confidence, r.tuningCents, firstValid / a.sampleRate);
    }
}
