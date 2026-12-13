// Minimal WAV reader/writer for the offline test tools (PCM 16/24/32 and float32).
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace yt::test
{
struct Audio
{
    double sampleRate = 48000.0;
    std::vector<std::vector<float>> channels;
    int numChannels() const { return (int) channels.size(); }
    int numSamples() const { return channels.empty() ? 0 : (int) channels[0].size(); }
};

inline Audio readWav (const std::string& path)
{
    FILE* f = std::fopen (path.c_str(), "rb");
    if (! f)
        throw std::runtime_error ("cannot open " + path);
    auto rd = [&] (void* p, size_t n) {
        if (std::fread (p, 1, n, f) != n)
            throw std::runtime_error ("truncated wav " + path);
    };
    char riff[4], wave[4];
    uint32_t sz;
    rd (riff, 4);
    rd (&sz, 4);
    rd (wave, 4);
    if (std::memcmp (riff, "RIFF", 4) || std::memcmp (wave, "WAVE", 4))
        throw std::runtime_error ("not a wav " + path);

    uint16_t fmtTag = 0, ch = 0, bits = 0;
    uint32_t rate = 0;
    std::vector<uint8_t> data;
    while (true)
    {
        char id[4];
        uint32_t len;
        if (std::fread (id, 1, 4, f) != 4)
            break;
        rd (&len, 4);
        if (! std::memcmp (id, "fmt ", 4))
        {
            std::vector<uint8_t> b (len);
            rd (b.data(), len);
            std::memcpy (&fmtTag, &b[0], 2);
            std::memcpy (&ch, &b[2], 2);
            std::memcpy (&rate, &b[4], 4);
            std::memcpy (&bits, &b[14], 2);
            if (fmtTag == 0xFFFE && len >= 26)
                std::memcpy (&fmtTag, &b[24], 2);
        }
        else if (! std::memcmp (id, "data", 4))
        {
            data.resize (len);
            rd (data.data(), len);
        }
        else
        {
            std::fseek (f, (long) (len + (len & 1)), SEEK_CUR);
        }
    }
    std::fclose (f);

    Audio a;
    a.sampleRate = rate;
    const int bps = bits / 8;
    const size_t frames = data.size() / (size_t) (bps * ch);
    a.channels.assign (ch, std::vector<float> (frames));
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < ch; ++c)
        {
            const uint8_t* p = &data[(i * ch + (size_t) c) * (size_t) bps];
            float v = 0;
            if (fmtTag == 3 && bits == 32)
                std::memcpy (&v, p, 4);
            else if (bits == 16)
                v = (float) (int16_t) (p[0] | (p[1] << 8)) / 32768.0f;
            else if (bits == 24)
                v = (float) ((int32_t) ((uint32_t) p[0] << 8 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 24) >> 8) / 8388608.0f;
            else if (bits == 32)
                v = (float) ((double) (int32_t) (p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24) / 2147483648.0);
            a.channels[(size_t) c][i] = v;
        }
    return a;
}

inline void writeWav (const std::string& path, const Audio& a)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (! f)
        throw std::runtime_error ("cannot write " + path);
    const uint16_t ch = (uint16_t) a.numChannels(), bits = 32, tag = 3;
    const uint32_t rate = (uint32_t) a.sampleRate, frames = (uint32_t) a.numSamples();
    const uint32_t dataLen = frames * ch * 4, byteRate = rate * ch * 4;
    const uint16_t align = (uint16_t) (ch * 4);
    const uint32_t riffLen = 36 + dataLen, fmtLen = 16;
    std::fwrite ("RIFF", 1, 4, f);
    std::fwrite (&riffLen, 4, 1, f);
    std::fwrite ("WAVEfmt ", 1, 8, f);
    std::fwrite (&fmtLen, 4, 1, f);
    std::fwrite (&tag, 2, 1, f);
    std::fwrite (&ch, 2, 1, f);
    std::fwrite (&rate, 4, 1, f);
    std::fwrite (&byteRate, 4, 1, f);
    std::fwrite (&align, 2, 1, f);
    std::fwrite (&bits, 2, 1, f);
    std::fwrite ("data", 1, 4, f);
    std::fwrite (&dataLen, 4, 1, f);
    for (uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < ch; ++c)
            std::fwrite (&a.channels[(size_t) c][i], 4, 1, f);
    std::fclose (f);
}

} // namespace yt::test
