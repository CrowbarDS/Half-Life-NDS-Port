// roomrender: the port's rooms (shared/HlRoomDsp.hpp, as the ARM7 runs them)
// played the way tools/ref/rooms.sh plays the real game's: one sound in room
// 0, 1, ... 28 and 0 again, a gap apart, written to a WAV for
// tools/ref/roomfit.py to measure.
//
//   roomrender <sound.wav> <out.wav> <rate> <factor> [gap seconds]
//
// (32728 3: the standard quality; 47605 4: a DSi's high.) Built with
// g++ -O2 -std=c++17 -Ishared -o build/ref/roomrender tools/ref/roomrender.cpp

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "HlRoomDsp.hpp"

namespace
{
    bool readWav(const char *path, std::vector<double> &out, int &rate)
    {
        FILE *f = std::fopen(path, "rb");
        if (!f)
            return false;
        std::vector<std::uint8_t> d;
        std::uint8_t buf[4096];
        std::size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
            d.insert(d.end(), buf, buf + n);
        std::fclose(f);
        auto u16 = [&](std::size_t o) { return static_cast<unsigned>(d[o] | d[o + 1] << 8); };
        auto u32 = [&](std::size_t o) { return u16(o) | u16(o + 2) << 16; };
        if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) != 0)
            return false;
        int channels = 1, bits = 16;
        for (std::size_t at = 12; at + 8 <= d.size();)
        {
            const unsigned size = u32(at + 4);
            if (std::memcmp(&d[at], "fmt ", 4) == 0)
            {
                channels = static_cast<int>(u16(at + 10));
                rate = static_cast<int>(u32(at + 12));
                bits = static_cast<int>(u16(at + 22));
            }
            else if (std::memcmp(&d[at], "data", 4) == 0)
            {
                const std::size_t step = static_cast<std::size_t>(channels * bits / 8);
                for (std::size_t o = at + 8; o + step <= at + 8 + size && o + step <= d.size(); o += step)
                {
                    double v = bits == 8 ? (d[o] - 128.0) * 256.0 : static_cast<std::int16_t>(u16(o));
                    out.push_back(v);
                }
                return true;
            }
            at += 8 + size + (size & 1);
        }
        return false;
    }

    void writeWav(const char *path, const std::vector<std::int16_t> &lr, int rate)
    {
        FILE *f = std::fopen(path, "wb");
        if (!f)
            return;
        auto w32 = [&](std::uint32_t v) { std::fwrite(&v, 4, 1, f); };
        auto w16 = [&](std::uint16_t v) { std::fwrite(&v, 2, 1, f); };
        const std::uint32_t bytes = static_cast<std::uint32_t>(lr.size() * 2);
        std::fwrite("RIFF", 1, 4, f);
        w32(36 + bytes);
        std::fwrite("WAVEfmt ", 1, 8, f);
        w32(16);
        w16(1);
        w16(2);
        w32(static_cast<std::uint32_t>(rate));
        w32(static_cast<std::uint32_t>(rate * 4));
        w16(4);
        w16(16);
        std::fwrite("data", 1, 4, f);
        w32(bytes);
        std::fwrite(lr.data(), 2, lr.size(), f);
        std::fclose(f);
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 5)
    {
        std::fprintf(stderr, "usage: roomrender <sound.wav> <out.wav> <rate> <factor> [gap]\n");
        return 2;
    }
    std::vector<double> src;
    int srcRate = 0;
    if (!readWav(argv[1], src, srcRate) || src.empty())
    {
        std::fprintf(stderr, "roomrender: cannot read %s\n", argv[1]);
        return 1;
    }
    const int rate = std::atoi(argv[3]), factor = std::atoi(argv[4]);
    const double gap = argc > 5 ? std::atof(argv[5]) : 8.0;
    // The sound at the room's rate (straight lines between its samples).
    std::vector<std::int16_t> sound;
    for (double t = 0; t < static_cast<double>(src.size() - 1); t += static_cast<double>(srcRate) / rate)
    {
        const std::size_t i = static_cast<std::size_t>(t);
        const double v = src[i] + (src[i + 1] - src[i]) * (t - static_cast<double>(i));
        sound.push_back(static_cast<std::int16_t>(v * 0.5));
    }
    // (A factor of 2: the DSi's DSP's rooms, at 23.8 kHz -- the ARM7's part
    // and the DSP's together, which are this.)
    static hldata::RoomDsp coarse;
    static hldata::RoomDspFine fine;
    if (factor <= 2)
        fine.init(rate, factor);
    else
        coarse.init(rate, factor);
    const int each = static_cast<int>(gap * rate);
    const int lead = rate / 50; // (the room is taken a few ms after it is asked for)
    std::vector<std::int16_t> out;
    std::vector<std::int16_t> inL(64), inR(64), outL(64), outR(64);
    for (int n = 0; n < 30; ++n)
    {
        if (factor <= 2)
            fine.setRoom(n < 29 ? n : 0);
        else
            coarse.setRoom(n < 29 ? n : 0);
        for (int at = 0; at < each; at += 64)
        {
            for (int i = 0; i < 64; ++i)
            {
                const int k = at + i - lead;
                inL[i] = inR[i] = k >= 0 && k < static_cast<int>(sound.size()) ? sound[k] : 0;
            }
            if (factor <= 2)
                fine.process(inL.data(), inR.data(), outL.data(), outR.data(), 64);
            else
                coarse.process(inL.data(), inR.data(), outL.data(), outR.data(), 64);
            for (int i = 0; i < 64; ++i)
            {
                out.push_back(outL[i]);
                out.push_back(outR[i]);
            }
        }
    }
    writeWav(argv[2], out, rate);
    return 0;
}
