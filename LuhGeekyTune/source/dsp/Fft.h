// LuhGeekyTune - real FFT (power-of-two sizes) built on an iterative radix-2 complex FFT.
#pragma once

#include "DspCommon.h"
#include <complex>

namespace yt::dsp
{
class ComplexFft
{
public:
    void prepare (int order);
    int getSize() const noexcept { return size; }
    // In-place unscaled forward (sign -1) / inverse (sign +1) transforms.
    void forward (std::complex<float>* data) const noexcept { transform (data, false); }
    void inverse (std::complex<float>* data) const noexcept { transform (data, true); }

private:
    void transform (std::complex<float>* data, bool inverse) const noexcept;
    int size = 0;
    std::vector<std::complex<float>> twiddles; // e^{-2 pi i k / size}, k < size / 2
    std::vector<int> bitReverse;
};

// Real-input FFT of size N using one complex FFT of size N/2.
// Spectrum layout: N/2 + 1 complex bins (DC .. Nyquist).
class RealFft
{
public:
    void prepare (int order);
    int getSize() const noexcept { return size; }
    int getNumBins() const noexcept { return size / 2 + 1; }

    // in: N reals. out: N/2 + 1 complex bins. Unscaled.
    void forward (const float* in, std::complex<float>* out) noexcept;
    // in: N/2 + 1 bins. out: N reals. Scaled by 1/N (true inverse of forward).
    void inverse (const std::complex<float>* in, float* out) noexcept;

private:
    int size = 0, half = 0;
    ComplexFft fft;
    std::vector<std::complex<float>> work, phase; // phase[k] = e^{-2 pi i k / N}
};

} // namespace yt::dsp
