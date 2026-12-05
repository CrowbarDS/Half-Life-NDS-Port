// The probe's DSP program run in an emulated Teak (teakra), against the
// ARM9's arithmetic run on the host: the same inputs, every word compared,
// and how many of the DSP's cycles each kernel took (teakra's count, not a
// console's: tools/hwtest/dsplamp on a DSi is the measure).
//
// usage: sim build/teak.elf        (run.sh builds and runs it)

#include <cstdint>
#include <cstdio>
#include <vector>

#include <teakra/teakra.h>

extern "C"
{
#include "proto.h"
}

#include "HlLampGrid.hpp"
#include "../source/kernels.hpp"

namespace
{
    std::vector<uint8_t> readFile(const char *path)
    {
        std::vector<uint8_t> d;
        FILE *f = std::fopen(path, "rb");
        if (!f)
            return d;
        uint8_t buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
            d.insert(d.end(), buf, buf + n);
        std::fclose(f);
        return d;
    }

    bool loadElf(Teakra::Teakra &t, const std::vector<uint8_t> &d)
    {
        if (d.size() < 0x34)
            return false;
        auto u16 = [&](size_t o) { return (uint32_t)d[o] | ((uint32_t)d[o + 1] << 8); };
        auto u32 = [&](size_t o) { return u16(o) | (u16(o + 2) << 16); };
        const uint32_t shoff = u32(0x20), shentsize = u16(0x2E), shnum = u16(0x30);
        for (uint32_t i = 0; i < shnum; i++)
        {
            const size_t sh = shoff + i * shentsize;
            const uint32_t type = u32(sh + 4), flags = u32(sh + 8), addr = u32(sh + 12);
            const uint32_t off = u32(sh + 16), size = u32(sh + 20);
            if (type != 1 || !(flags & 2) || size == 0) // PROGBITS + ALLOC
                continue;
            for (uint32_t w = 0; w < size / 2; w++)
            {
                const uint16_t v = (uint16_t)u16(off + w * 2);
                if (addr >= 0x10000000)
                    t.DataWrite((uint16_t)((addr - 0x10000000) / 2 + w), v, true);
                else
                    t.ProgramWrite(addr / 2 + w, v);
            }
        }
        return true;
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: sim teak.elf\n");
        return 2;
    }
    Teakra::UserConfig config;
    Teakra::Teakra t(config);
    Teakra::AHBMCallback none;
    none.read8 = [](uint32_t) { return (uint8_t)0; };
    none.write8 = [](uint32_t, uint8_t) {};
    none.read16 = [](uint32_t) { return (uint16_t)0; };
    none.write16 = [](uint32_t, uint16_t) {};
    none.read32 = [](uint32_t) { return (uint32_t)0; };
    none.write32 = [](uint32_t, uint32_t) {};
    t.SetAHBMCallback(none);
    t.SetAudioCallback([](std::array<int16_t, 2>) {});
    t.Reset();
    if (!loadElf(t, readFile(argv[1])))
    {
        std::fprintf(stderr, "cannot load %s\n", argv[1]);
        return 2;
    }

    // A command as the ARM9 sends one: its answer, and the cycles from the
    // command's word to the answer's (to 16).
    bool dead = false;
    auto command = [&](uint16_t cmd, uint16_t a1, uint16_t a2, uint64_t *cycles = nullptr) -> uint16_t
    {
        uint64_t waited = 0;
        auto step = [&]()
        {
            t.Run(16);
            waited += 16;
        };
        while (!t.SendDataIsEmpty(1) && waited < 200000000)
            step();
        t.SendData(1, a1);
        while (!t.SendDataIsEmpty(2) && waited < 200000000)
            step();
        t.SendData(2, a2);
        while (!t.SendDataIsEmpty(0) && waited < 200000000)
            step();
        const uint64_t from = waited;
        t.SendData(0, cmd);
        while (!t.RecvDataIsReady(1) && waited < 200000000)
            step();
        (void)t.RecvData(1);
        while (!t.RecvDataIsReady(0) && waited < 200000000)
            step();
        if (cycles != nullptr)
            *cycles = waited - from;
        dead = dead || waited >= 200000000;
        return t.RecvData(0);
    };

    uint64_t pingCycles = 0;
    const uint16_t magic = command(DL_CMD_PING, 0, 0, &pingCycles);
    if (dead || magic != DL_MAGIC)
    {
        std::printf("sim: FAIL: no answer to a ping (%04X)\n", magic);
        return 1;
    }
    const uint16_t gridIn = command(DL_CMD_INFO, DL_INFO_GRID_IN, 0);
    const uint16_t gridOut = command(DL_CMD_INFO, DL_INFO_GRID_OUT, 0);
    const uint16_t crossIn = command(DL_CMD_INFO, DL_INFO_CROSS_IN, 0);
    const uint16_t crossOut = command(DL_CMD_INFO, DL_INFO_CROSS_OUT, 0);
    std::printf("sim: ping %llu cycles; grid in %04X out %04X, crossings in %04X out %04X\n",
                (unsigned long long)pingCycles, gridIn, gridOut, crossIn, crossOut);

    int bad = 0;
    std::uint32_t seed = 12345;
    for (int round = 0; round < 64; ++round)
    {
        // The grid's light: inputs as the probe makes them.
        std::int16_t in[DL_GRID_IN_WORDS], want[DL_GRID_OUT_WORDS];
        dsplamp::makeGridInput(seed, in);
        dsplamp::gridLight(in, want);
        for (int i = 0; i < DL_GRID_IN_WORDS; ++i)
            t.DataWrite(gridIn + i, (uint16_t)in[i]);
        uint64_t gridCycles = 0;
        command(DL_CMD_GRID, 1, 0, &gridCycles);
        for (int m = 0; m < in[DL_GRID_COLUMNS]; ++m)
            for (int k = 0; k < in[DL_GRID_ROWS]; ++k)
            {
                const int at = m * DL_LINES + k;
                if ((std::int16_t)t.DataRead(gridOut + at) != want[at] && bad++ < 8)
                    std::printf("sim: grid round %d (%d, %d): DSP %d, ARM9 %d\n", round, m, k,
                                (std::int16_t)t.DataRead(gridOut + at), want[at]);
            }

        // The crossings.
        std::int16_t items[DL_CROSS_IN_WORDS], wantCross[DL_CROSS_MOST];
        dsplamp::makeCrossInput(seed, items, DL_CROSS_MOST);
        dsplamp::crossings32(items, DL_CROSS_MOST, wantCross);
        std::int16_t wide[DL_CROSS_MOST];
        dsplamp::crossings64(items, DL_CROSS_MOST, wide);
        for (int i = 0; i < DL_CROSS_MOST; ++i)
        {
            if (wide[i] != wantCross[i] && bad++ < 8)
                std::printf("sim: crossing %d: 64-bit %d, 32-bit %d\n", i, wide[i], wantCross[i]);
        }
        for (int i = 0; i < DL_CROSS_IN_WORDS; ++i)
            t.DataWrite(crossIn + i, (uint16_t)items[i]);
        uint64_t crossCycles = 0;
        command(DL_CMD_CROSS, DL_CROSS_MOST, 1, &crossCycles);
        for (int i = 0; i < DL_CROSS_MOST; ++i)
        {
            if ((std::int16_t)t.DataRead(crossOut + i) != wantCross[i] && bad++ < 8)
                std::printf("sim: crossing round %d item %d (%d %d %d %d): DSP %d, ARM9 %d\n", round, i,
                            items[4 * i], items[4 * i + 1], items[4 * i + 2], items[4 * i + 3],
                            (std::int16_t)t.DataRead(crossOut + i), wantCross[i]);
        }
        if (round == 0)
            std::printf("sim: grid of %dx%d: %llu cycles; %d crossings: %llu cycles (%.1f each), less a ping's %llu\n",
                        in[DL_GRID_COLUMNS], in[DL_GRID_ROWS], (unsigned long long)(gridCycles - pingCycles),
                        DL_CROSS_MOST, (unsigned long long)(crossCycles - pingCycles),
                        (double)(crossCycles - pingCycles) / DL_CROSS_MOST, (unsigned long long)pingCycles);
    }
    if (dead)
    {
        std::printf("sim: FAIL: the program stopped answering\n");
        return 1;
    }
    std::printf("sim: %s (%d words differ)\n", bad == 0 ? "ok: the DSP's words are the ARM9's" : "FAIL", bad);
    return bad == 0 ? 0 : 1;
}
