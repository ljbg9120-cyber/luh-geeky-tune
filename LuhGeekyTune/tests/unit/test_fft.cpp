#include "../../source/dsp/Fft.h"
#include <cstdio>
#include <random>
using namespace yt::dsp;
int main() { int fails=0;
    for (int order = 2; order <= 13; ++order) {
        RealFft f; f.prepare(order); int N = 1 << order;
        std::vector<float> x(N), y(N); std::vector<std::complex<float>> X(N/2+1);
        std::mt19937 rng(order); std::uniform_real_distribution<float> d(-1,1);
        for (auto& v : x) v = d(rng);
        f.forward(x.data(), X.data());
        // naive DFT check on a few bins
        double maxErr = 0;
        for (int k : {0, 1, N/4, N/2 - 1, N/2}) {
            std::complex<double> s = 0;
            for (int n = 0; n < N; ++n) s += (double)x[n] * std::polar(1.0, -2*M_PI*k*n/N);
            maxErr = std::max(maxErr, std::abs(s - std::complex<double>(X[k])));
        }
        f.inverse(X.data(), y.data());
        double rt = 0; for (int n = 0; n < N; ++n) rt = std::max(rt, (double)std::abs(x[n]-y[n]));
        if (!(maxErr < 1e-3*sqrt(N) && rt < 1e-5)) ++fails;
        printf("N=%5d dftErr=%.2e roundTrip=%.2e %s\n", N, maxErr, rt, (maxErr < 1e-3*sqrt(N) && rt < 1e-5) ? "OK" : "FAIL");
    }
    return fails;
}
