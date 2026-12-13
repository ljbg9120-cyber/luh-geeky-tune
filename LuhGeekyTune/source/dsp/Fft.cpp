#include "Fft.h"

namespace yt::dsp
{
void ComplexFft::prepare (int order)
{
    size = 1 << order;
    twiddles.resize ((size_t) std::max (1, size / 2));
    for (int k = 0; k < size / 2; ++k)
    {
        const double a = -kTwoPi * (double) k / (double) size;
        twiddles[(size_t) k] = { (float) std::cos (a), (float) std::sin (a) };
    }
    bitReverse.resize ((size_t) size);
    for (int i = 0; i < size; ++i)
    {
        int r = 0;
        for (int b = 0; b < order; ++b)
            if (i & (1 << b))
                r |= 1 << (order - 1 - b);
        bitReverse[(size_t) i] = r;
    }
}

void ComplexFft::transform (std::complex<float>* a, bool inverse) const noexcept
{
    for (int i = 0; i < size; ++i)
    {
        const int r = bitReverse[(size_t) i];
        if (r > i)
            std::swap (a[i], a[r]);
    }

    for (int len = 2; len <= size; len <<= 1)
    {
        const int halfLen = len >> 1;
        const int step = size / len;
        for (int i = 0; i < size; i += len)
        {
            for (int j = 0; j < halfLen; ++j)
            {
                std::complex<float> w = twiddles[(size_t) (j * step)];
                if (inverse)
                    w = std::conj (w);
                const std::complex<float> u = a[i + j];
                const std::complex<float> v = a[i + j + halfLen] * w;
                a[i + j] = u + v;
                a[i + j + halfLen] = u - v;
            }
        }
    }
}

void RealFft::prepare (int order)
{
    size = 1 << order;
    half = size / 2;
    fft.prepare (order - 1);
    work.resize ((size_t) half);
    phase.resize ((size_t) half + 1);
    for (int k = 0; k <= half; ++k)
    {
        const double a = -kTwoPi * (double) k / (double) size;
        phase[(size_t) k] = { (float) std::cos (a), (float) std::sin (a) };
    }
}

void RealFft::forward (const float* in, std::complex<float>* out) noexcept
{
    for (int m = 0; m < half; ++m)
        work[(size_t) m] = { in[2 * m], in[2 * m + 1] };

    fft.forward (work.data());

    const std::complex<float> minusHalfI (0.0f, -0.5f);
    for (int k = 0; k <= half; ++k)
    {
        const std::complex<float> zk = work[(size_t) (k == half ? 0 : k)];
        const std::complex<float> zmk = std::conj (work[(size_t) (k == 0 ? 0 : half - k)]);
        const std::complex<float> even = 0.5f * (zk + zmk);
        const std::complex<float> odd = minusHalfI * (zk - zmk);
        out[k] = even + phase[(size_t) k] * odd;
    }
}

void RealFft::inverse (const std::complex<float>* in, float* out) noexcept
{
    const std::complex<float> i1 (0.0f, 1.0f);
    for (int k = 0; k < half; ++k)
    {
        const std::complex<float> xk = in[k];
        const std::complex<float> xmk = std::conj (in[half - k]);
        const std::complex<float> even = 0.5f * (xk + xmk);
        const std::complex<float> odd = 0.5f * (xk - xmk) * std::conj (phase[(size_t) k]);
        work[(size_t) k] = even + i1 * odd;
    }

    fft.inverse (work.data());

    const float scale = 1.0f / (float) half;
    for (int m = 0; m < half; ++m)
    {
        out[2 * m] = work[(size_t) m].real() * scale;
        out[2 * m + 1] = work[(size_t) m].imag() * scale;
    }
}

} // namespace yt::dsp
