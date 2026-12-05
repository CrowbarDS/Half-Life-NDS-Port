// Could the DSi's DSP make the lamp's light? (The lamp plan's B3.)
//
// The ARM9 makes the lamp's light surface by surface (shared/HlLampGrid.hpp):
// on a DSi in c1a2 standing in the dark, 9.7 ms a pass. This probe times
// what a DSP job would have to do against the ARM9 doing it, on the console:
//
//   - the ARM9's whole builder over test_ui's 3000 random surfaces, by kind
//     and grid: microseconds a surface (and test_ui's hash of everything
//     made, which must be the host's: the console's lamp is the tests');
//   - the light at a 13x13 grid's crossings (lampAdd), on both;
//   - where a side crosses a line (SideCut::run: a multiply and a rounded
//     divide), on both: the ARM9 in 32 and in 64 bits (the game's), the DSP
//     in 16 bits by its divide steps;
//   - PDATA, the only way the game gives the DSP data (tools/hwtest/dsp_bus:
//     it never jams the 3D's DMA): microseconds of the ARM9's for 1000
//     words each way.
//
// Each DSP answer is compared, word for word, with the ARM9's. The DSP's
// times are the command's round trip less a ping's. DSi only (the ARM9's
// half runs on a DS too).

#include <cstdio>
#include <cstring>

#include <nds.h>

#include "dsplamp_tlf.h"
#include "kernels.hpp"
#include "lamp.hpp"

namespace
{
    constexpr std::uint64_t kHostHash = 0xef1cd9fb8a5cd938ull; // test_ui's, on the host
    constexpr int kGridTimes = 200;
    constexpr int kCrossTimes = 40;
    constexpr int kPings = 16;
    constexpr int kPdataWords = 1000;
    constexpr int kSpin = 400000; // a transfer stopped moving, if this runs out

    // PDATA as libnds drives it (dspFifoSend, dspFifoRecv: the same register
    // order, the same short wait before each access; tools/hwtest/dsp_bus),
    // every wait bounded.
    inline void spinWait()
    {
        asm volatile("nop\n\tnop");
    }

    bool pdataWrite(const std::uint16_t *src, std::uint16_t dst, int count)
    {
        spinWait();
        REG_DSP_PCFG = (REG_DSP_PCFG & 0x0FFD) | DSP_PCFG_MEMSEL_DATA | DSP_PCFG_AUTOINC;
        REG_DSP_PADR = dst;
        bool ok = true;
        for (int i = 0; i < count && ok; ++i)
        {
            spinWait();
            int spin = 0;
            while ((REG_DSP_PSTS & DSP_PSTS_WR_FIFO_FULL) && ++spin < kSpin)
                ;
            ok = spin < kSpin;
            if (ok)
                REG_DSP_PDATA = src[i];
        }
        spinWait();
        REG_DSP_PCFG &= ~0xE;
        return ok;
    }

    bool pdataRead(std::uint16_t src, std::uint16_t *dst, int count)
    {
        REG_DSP_PADR = src;
        spinWait();
        REG_DSP_PCFG = (REG_DSP_PCFG & 0x0FFD) | DSP_PCFG_RLEN_FREE | DSP_PCFG_AUTOINC | DSP_PCFG_MEMSEL_DATA |
                       DSP_PCFG_RSTART;
        bool ok = true;
        for (int i = 0; i < count && ok; ++i)
        {
            spinWait();
            int spin = 0;
            while (!(REG_DSP_PSTS & DSP_PSTS_RD_FIFO_READY) && ++spin < kSpin)
                ;
            ok = spin < kSpin;
            if (ok)
                dst[i] = REG_DSP_PDATA;
        }
        spinWait();
        REG_DSP_PCFG &= ~0x1E;
        // (What the FIFO had read ahead, thrown away.)
        for (int spin = 0; spin < 64 && (REG_DSP_PSTS & DSP_PSTS_RD_FIFO_READY); ++spin)
            (void)REG_DSP_PDATA;
        return ok;
    }

    /// A command and its answer (register 1 first, then 0), each wait bounded
    /// (a kernel run many times over takes a while: a generous bound).
    bool command(std::uint16_t cmd, std::uint16_t a1, std::uint16_t a2, std::uint16_t &answer)
    {
        auto wait = [](bool (*ready)(int), int id)
        {
            for (int spin = 0; spin < 20000000; ++spin)
            {
                if (ready(id))
                    return true;
            }
            return false;
        };
        if (!wait(dspSendDataReady, 1))
            return false;
        dspSendData(1, a1);
        if (!wait(dspSendDataReady, 2))
            return false;
        dspSendData(2, a2);
        if (!wait(dspSendDataReady, 0))
            return false;
        dspSendData(0, cmd);
        if (!wait(dspReceiveDataReady, 1))
            return false;
        dspReceiveData(1);
        if (!wait(dspReceiveDataReady, 0))
            return false;
        answer = dspReceiveData(0);
        return true;
    }

    /// A command, timed (timer ticks), or 0 if it went unanswered.
    std::uint32_t timed(std::uint16_t cmd, std::uint16_t a1, std::uint16_t a2)
    {
        std::uint16_t answer = 0;
        cpuStartTiming(0);
        const bool ok = command(cmd, a1, a2, answer);
        const std::uint32_t ticks = cpuEndTiming();
        return ok ? (ticks > 0 ? ticks : 1) : 0;
    }

    /// Ticks as tenths of a microsecond.
    std::uint32_t tenths(std::uint64_t ticks)
    {
        return static_cast<std::uint32_t>(ticks * 10000000ull / BUS_CLOCK);
    }

    struct Results
    {
        bool dspUp = false;
        const char *dspWhy = "";
        std::uint32_t pingTenths = 0;
        std::uint32_t armGridTenths = 0, dspGridTenths = 0; // a 13x13 grid
        std::uint32_t arm32Ns = 0, arm64Ns = 0, dspCrossNs = 0; // a crossing
        std::uint32_t writeUs = 0, readUs = 0; // 1000 words
        int gridDiffer = -1, crossDiffer = -1, pdataDiffer = -1;
        int armWidthDiffer = 0; // 32 against 64 bits on the ARM9
    };

    std::uint16_t gridInAt, gridOutAt, crossInAt, crossOutAt;

    bool startDsp()
    {
        if (dlTeakProgramBytes == 0)
            return false;
        if (dspExecuteDefaultTLF(dlTeakProgram) != DSP_EXEC_OK)
            return false;
        std::uint16_t answer = 0;
        return command(DL_CMD_PING, 0, 0, answer) && answer == DL_MAGIC &&
               command(DL_CMD_INFO, DL_INFO_GRID_IN, 0, gridInAt) &&
               command(DL_CMD_INFO, DL_INFO_GRID_OUT, 0, gridOutAt) &&
               command(DL_CMD_INFO, DL_INFO_CROSS_IN, 0, crossInAt) &&
               command(DL_CMD_INFO, DL_INFO_CROSS_OUT, 0, crossOutAt);
    }

    std::int16_t gridIn[DL_GRID_IN_WORDS], armGridOut[DL_GRID_OUT_WORDS], dspGridOut[DL_GRID_OUT_WORDS];
    std::int16_t items[DL_CROSS_IN_WORDS], arm32Out[DL_CROSS_MOST], arm64Out[DL_CROSS_MOST], dspCrossOut[DL_CROSS_MOST];
    std::uint16_t pdataOut[kPdataWords], pdataBack[kPdataWords];

    void runKernels(Results &r, std::uint32_t &seed)
    {
        // The grid: the largest the game makes, 13 lines each way.
        dsplamp::makeGridInput(seed, gridIn);
        gridIn[DL_GRID_COLUMNS] = gridIn[DL_GRID_ROWS] = DL_LINES;
        r.armGridTenths = tenths(dsplamp::armGrid(gridIn, armGridOut, kGridTimes)) / kGridTimes;
        dsplamp::makeCrossInput(seed, items, DL_CROSS_MOST);
        r.arm32Ns = tenths(dsplamp::armCross32(items, DL_CROSS_MOST, arm32Out, kCrossTimes)) * 100 /
                    (kCrossTimes * DL_CROSS_MOST);
        r.arm64Ns = tenths(dsplamp::armCross64(items, DL_CROSS_MOST, arm64Out, kCrossTimes)) * 100 /
                    (kCrossTimes * DL_CROSS_MOST);
        r.armWidthDiffer = 0;
        for (int i = 0; i < DL_CROSS_MOST; ++i)
            r.armWidthDiffer += arm32Out[i] != arm64Out[i];
        if (!r.dspUp)
            return;

        std::uint32_t ping = 0xFFFFFFFF;
        for (int n = 0; n < kPings; ++n)
        {
            const std::uint32_t t = timed(DL_CMD_PING, 0, 0);
            ping = t != 0 && t < ping ? t : ping;
        }
        r.pingTenths = tenths(ping);

        // The grid on the DSP.
        r.gridDiffer = -1;
        if (pdataWrite(reinterpret_cast<const std::uint16_t *>(gridIn), gridInAt, DL_GRID_IN_WORDS))
        {
            const std::uint32_t t = timed(DL_CMD_GRID, kGridTimes, 0);
            if (t != 0 && pdataRead(gridOutAt, reinterpret_cast<std::uint16_t *>(dspGridOut), DL_GRID_OUT_WORDS))
            {
                r.dspGridTenths = tenths(t > ping ? t - ping : 0) / kGridTimes;
                r.gridDiffer = 0;
                for (int i = 0; i < DL_GRID_OUT_WORDS; ++i)
                    r.gridDiffer += dspGridOut[i] != armGridOut[i];
            }
        }

        // The crossings on the DSP.
        r.crossDiffer = -1;
        if (pdataWrite(reinterpret_cast<const std::uint16_t *>(items), crossInAt, DL_CROSS_IN_WORDS))
        {
            const std::uint32_t t = timed(DL_CMD_CROSS, DL_CROSS_MOST, kCrossTimes);
            if (t != 0 && pdataRead(crossOutAt, reinterpret_cast<std::uint16_t *>(dspCrossOut), DL_CROSS_MOST))
            {
                r.dspCrossNs = tenths(t > ping ? t - ping : 0) * 100 / (kCrossTimes * DL_CROSS_MOST);
                r.crossDiffer = 0;
                for (int i = 0; i < DL_CROSS_MOST; ++i)
                    r.crossDiffer += dspCrossOut[i] != arm64Out[i];
            }
        }

        // PDATA: 1000 words each way (into the crossings' room, which has
        // 1024), and back as they went.
        for (int i = 0; i < kPdataWords; ++i)
            pdataOut[i] = static_cast<std::uint16_t>(dsplamp::nextRandom(seed));
        cpuStartTiming(0);
        const bool wrote = pdataWrite(pdataOut, crossInAt, kPdataWords);
        const std::uint32_t writeTicks = cpuEndTiming();
        cpuStartTiming(0);
        const bool read = wrote && pdataRead(crossInAt, pdataBack, kPdataWords);
        const std::uint32_t readTicks = cpuEndTiming();
        r.pdataDiffer = -1;
        if (read)
        {
            r.writeUs = tenths(writeTicks) / 10;
            r.readUs = tenths(readTicks) / 10;
            r.pdataDiffer = 0;
            for (int i = 0; i < kPdataWords; ++i)
                r.pdataDiffer += pdataOut[i] != pdataBack[i];
        }
    }

    const char *sameOf(int differ)
    {
        static char text[24];
        if (differ < 0)
            return "FAILED";
        if (differ == 0)
            return "same";
        std::snprintf(text, sizeof(text), "%d DIFFER", differ);
        return text;
    }
} // namespace

int main()
{
    consoleDemoInit();
    std::printf("DSP lamp probe\n\nThe ARM9's lamp builder over\n3000 surfaces: about two minutes\n");

    dsplamp::SurfaceTimes surfaces;
    dsplamp::runSurfaces(surfaces);

    Results r;
    const bool dsi = isDSiMode();
    r.dspUp = dsi && startDsp();
    r.dspWhy = !dsi ? "not a DSi" : (dlTeakProgramBytes == 0 ? "no DSP program" : "did not start");
    std::uint32_t seed = 12345;
    runKernels(r, seed);
    unsigned runs = 1;

    for (;;)
    {
        swiWaitForVBlank();
        scanKeys();
        if (keysDown() & KEY_A)
        {
            runKernels(r, seed);
            ++runs;
        }

        char line[64];
        int row = 0;
        auto say = [&](const char *text)
        {
            std::printf("\x1b[%d;0H%-32.32s", row++, text);
        };
        std::snprintf(line, sizeof(line), "DSP lamp probe   run %u (A: again)", runs);
        say(line);
        say("ARM9: the lamp's whole builder");
        std::snprintf(line, sizeof(line), " hash %08lx%08lx", static_cast<unsigned long>(surfaces.hash >> 32),
                      static_cast<unsigned long>(surfaces.hash & 0xFFFFFFFF));
        say(line);
        say(surfaces.hash == kHostHash ? " = the host's test_ui: same" : " NOT the host's test_ui");
        say(" us a surface     16tx   32tx");
        static const char *const kKinds[4] = {"ordinary", "tiny", "long, thin", "on lines"};
        for (int k = 0; k < 4; ++k)
        {
            std::uint32_t each[2];
            for (int s = 0; s < 2; ++s)
                each[s] = surfaces.count[k][s] > 0 ? tenths(surfaces.ticks[k][s]) / surfaces.count[k][s] : 0;
            std::snprintf(line, sizeof(line), " %-12s %4lu.%lu %4lu.%lu", kKinds[k],
                          static_cast<unsigned long>(each[0] / 10), static_cast<unsigned long>(each[0] % 10),
                          static_cast<unsigned long>(each[1] / 10), static_cast<unsigned long>(each[1] % 10));
            say(line);
        }
        std::snprintf(line, sizeof(line), " words a surface: in %lu, out %lu",
                      static_cast<unsigned long>(surfaces.words / (surfaces.surfaces ? surfaces.surfaces : 1)),
                      static_cast<unsigned long>(surfaces.packedWords / (surfaces.surfaces ? surfaces.surfaces : 1)));
        say(line);
        if (r.dspUp)
        {
            std::snprintf(line, sizeof(line), "DSP up; a ping %lu.%lu us", static_cast<unsigned long>(r.pingTenths / 10),
                          static_cast<unsigned long>(r.pingTenths % 10));
        }
        else
            std::snprintf(line, sizeof(line), "DSP: %s", r.dspWhy);
        say(line);
        say("Grid light 13x13, us each:");
        std::snprintf(line, sizeof(line), " ARM9 %lu.%lu  DSP %lu.%lu  %s", static_cast<unsigned long>(r.armGridTenths / 10),
                      static_cast<unsigned long>(r.armGridTenths % 10), static_cast<unsigned long>(r.dspGridTenths / 10),
                      static_cast<unsigned long>(r.dspGridTenths % 10), r.dspUp ? sameOf(r.gridDiffer) : "-");
        say(line);
        say("A side's crossing, ns each:");
        std::snprintf(line, sizeof(line), " ARM9 32-bit %lu, 64-bit %lu%s", static_cast<unsigned long>(r.arm32Ns),
                      static_cast<unsigned long>(r.arm64Ns), r.armWidthDiffer != 0 ? " DIFF" : "");
        say(line);
        std::snprintf(line, sizeof(line), " DSP 16-bit %lu  %s", static_cast<unsigned long>(r.dspCrossNs),
                      r.dspUp ? sameOf(r.crossDiffer) : "-");
        say(line);
        say("PDATA, ARM9 us for 1000 words:");
        std::snprintf(line, sizeof(line), " write %lu, read %lu  %s", static_cast<unsigned long>(r.writeUs),
                      static_cast<unsigned long>(r.readUs), r.dspUp ? sameOf(r.pdataDiffer) : "-");
        say(line);
        say("");
        say("A photo of this screen, please,");
        say("after a few presses of A.");
    }
}
