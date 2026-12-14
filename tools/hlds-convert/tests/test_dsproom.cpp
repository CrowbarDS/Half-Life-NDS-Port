// The DSi's DSP's rooms (Enhanced): the numbers each of the game's rooms is
// given (shared/HlDspRoom.hpp) fit the DSP's lines; its model
// (shared/dsp/hl_dsp.h), which its program matches sample for sample
// (tools/dspsim), works out what the ARM7's own rooms would
// (shared/HlRoomDsp.hpp), to the bit, in every room and from one to another;
// the ARM7's part (the lines left out) with the DSP's added is Classic's,
// sample for sample; the left side is late on what the DSP adds too; and
// fed in bursts every few milliseconds, the DSP reads the send as far behind
// as it should, and stays there.

#include <cstdio>
#include <cstdlib>
#include <vector>

#include "HlDspRoom.hpp"
#include "HlRoomDsp.hpp"
#include "TestBspBuilder.hpp"

extern "C"
{
#include "dsp/hl_dsp.h"
}

using namespace hldata;
using namespace hldstest;

namespace
{
    // The DSP's ticks a second: two for each of the speakers' samples
    // (hl_dsp_proto.h).
    constexpr int kTickRate = 47605 * 2;
    // Classic at the DSP's rate, and the ARM7's part (not on the stack).
    RoomDspFine classic;
    RoomDsp arm7;

    void dspRoom(int room)
    {
        std::uint16_t block[HL_DSP_ROOM_WORDS];
        dspRoomBlock(room, block);
        for (int i = 0; i < HL_DSP_ROOM_WORDS; ++i)
            hlRoomBlock[i] = block[i];
        hlDspCommand(HL_DSP_CMD_ROOM, 0, 0);
    }

    std::uint32_t seed = 1;
    std::int16_t noise(int most)
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<std::int16_t>((static_cast<int>(seed >> 16) - 32768) * most / 32768);
    }
} // namespace

int main()
{
    // Every room's numbers within the DSP's lines.
    {
        bool fits = true;
        for (int room = 0; room < kRoomCount; ++room)
        {
            std::uint16_t b[HL_DSP_ROOM_WORDS];
            dspRoomBlock(room, b);
            fits = fits && b[HL_DSP_ROOM_RVB_LEN1] <= HL_DSP_RVB1_WORDS && b[HL_DSP_ROOM_RVB_LEN2] <= HL_DSP_RVB2_WORDS &&
                   b[HL_DSP_ROOM_DLY_LEN] <= HL_DSP_DLY_WORDS && b[HL_DSP_ROOM_LEFT_LEN] < HL_DSP_LEFT_WORDS &&
                   b[HL_DSP_ROOM_RVB_NEW] <= 256 && b[HL_DSP_ROOM_DLY_LOW] <= 1;
            // (Nor are any shorter than the game's: the lines hold the
            // longest room.)
            const RoomLines whole = roomLines(room, kDspRoomRate, 1 << 20, 1 << 20);
            fits = fits && b[HL_DSP_ROOM_RVB_LEN1] == whole.rvbLen1 && b[HL_DSP_ROOM_DLY_LEN] == whole.dlyLen;
        }
        check(fits, "every room's numbers fit the DSP's lines");
    }

    // The same reverb and echo as the ARM7's would be at the DSP's rate, to
    // the bit: every room, a burst of noise as loud as it goes and then
    // quiet, and on to the next room while it still rings.
    {
        classic.init(47605, 2);
        hlDspInit();
        long differ = 0, compared = 0;
        for (int room = 0; room <= kRoomCount; ++room)
        {
            const int which = room % kRoomCount;
            classic.setRoom(which);
            dspRoom(which);
            for (int n = 0; n < kDspRoomRate; ++n)
            {
                const std::int16_t m = n < 3000 ? noise(32767) : 0;
                const int a = classic.lowSample(m), b = hlLowSample(m);
                ++compared;
                if (a != b && differ++ < 5)
                    std::printf("test_dsproom: room %d sample %d: ARM7 %d, DSP %d\n", which, n, a, b);
            }
        }
        check(differ == 0 && compared > 600000, "the DSP's reverb and echo are the ARM7's, to the bit");
    }

    // The ARM7's part with the lines left out, and the DSP's (a quarter of
    // the speakers: four times as loud), are Classic's at the DSP's rate
    // (the ARM7's own lines at half the speakers'): the right side,
    // sample for sample, a room's change in the middle. (The send kept as
    // far behind as it is meant to be, which it then reads as it is.)
    {
        const int rooms[] = {5, 19, 24, 7};
        const int total = 47616; // (whole blocks of 64)
        std::vector<std::int16_t> l(total), r(total), cl(total), cr(total), el(total), er(total);
        for (int i = 0; i < total; ++i)
        {
            l[i] = noise(i < total / 3 ? 6000 : 300);
            r[i] = noise(i < total / 3 ? 6000 : 300);
        }
        long differ = 0;
        for (int which : rooms)
        {
            classic.init(47605, 2);
            arm7.init(47605, 2);
            arm7.setLines(false);
            hlDspInit();
            classic.setRoom(which);
            arm7.setRoom(which);
            dspRoom(which);
            std::vector<std::int16_t> sent;
            std::int16_t buffer[64];
            for (int at = 0; at < total; at += 64)
            {
                if (at == total / 2)
                {
                    classic.setRoom(which + 1);
                    arm7.setRoom(which + 1);
                }
                classic.process(&l[at], &r[at], &cl[at], &cr[at], 64);
                const int n = arm7.process(&l[at], &r[at], &el[at], &er[at], 64, buffer);
                sent.insert(sent.end(), buffer, buffer + n);
            }
            // (Classic's first sample of the room comes when its second of
            // the sound has. The DSP ticks twice for each of the speakers'
            // samples, four to a sample of the room: its odd ticks are
            // Classic's halves -- (2c + 2) quarters, c + 1 halves -- tick 1
            // its sample 1; and the room changed before Classic's sample
            // total / 2 is, for the DSP, before tick total.)
            const int ticks = (total - 8) * 2;
            for (int t = 0; t < ticks; ++t)
            {
                if (t == total)
                    dspRoom(which + 1);
                if ((t & (HL_DSP_TICKS - 1)) == 0)
                {
                    // (Rewritten as the low samples are used: the ring is
                    // smaller than the whole.)
                    const int low = t / HL_DSP_TICKS;
                    for (int s = low; s < low + HL_DSP_SEND_LAG + 1 && s < static_cast<int>(sent.size()); ++s)
                        hlSendRing[s & (HL_DSP_SEND_WORDS - 1)] = sent[s];
                    hlSendWrite = static_cast<std::uint16_t>((low + HL_DSP_SEND_LAG) & (HL_DSP_SEND_WORDS - 1));
                }
                hlDspTick();
                if ((t & 1) == 0)
                    continue;
                const int i = (t - 1) / 2 + 1;
                const int sum = er[i] + hlOutR / 4;
                if (sum != cr[i] && differ++ < 5)
                    std::printf("test_dsproom: room %d sample %d: Classic %d, ARM7 %d + DSP %d/4\n", which, i, cr[i],
                                er[i], hlOutR);
            }
            if (hlSlips != 0)
                std::printf("test_dsproom: room %d: %u slips\n", which, hlSlips);
            differ += hlSlips;
        }
        check(differ == 0, "the ARM7's part and the DSP's together are Classic's");
    }

    // The left side late on what the DSP adds: a click in tunnel large (40
    // ms late), its echo's first return on the right at 15 ms, on the left
    // at 55.
    {
        hlDspInit();
        dspRoom(7);
        std::vector<int> outL, outR;
        for (int t = 0; t < kTickRate / 4; ++t)
        {
            if ((t & (HL_DSP_TICKS - 1)) == 0)
            {
                const int low = t / HL_DSP_TICKS;
                hlSendRing[(low + HL_DSP_SEND_LAG) & (HL_DSP_SEND_WORDS - 1)] = low == 100 ? 20000 : 0;
                hlSendWrite = static_cast<std::uint16_t>((low + HL_DSP_SEND_LAG) & (HL_DSP_SEND_WORDS - 1));
            }
            hlDspTick();
            outL.push_back(hlOutL);
            outR.push_back(hlOutR);
        }
        auto loudest = [](const std::vector<int> &s, int from, int to)
        {
            int best = from;
            for (int i = from; i < to; ++i)
                best = std::abs(s[i]) > std::abs(s[best]) ? i : best;
            return best;
        };
        // (Sent at its low sample 100 + the lag; read at that low sample's tick.)
        const int click = HL_DSP_TICKS * (100 + HL_DSP_SEND_LAG);
        const double ms = 1000.0 / kTickRate;
        const double right = (loudest(outR, click + 16, click + 2400) - click) * ms;
        const double left = (loudest(outL, click + 16, click + 7600) - click) * ms;
        check(right > 14 && right < 16.5 && left > 54 && left < 56.5, "the left side late on what the DSP adds");
        if (!(right > 14 && right < 16.5 && left > 54 && left < 56.5))
            std::printf("test_dsproom: first return right %.1f ms, left %.1f ms\n", right, left);
    }

    // Fed in bursts, as the ARM9 does (every 1.3, 2.6 and 4 ms: no whole
    // number of the ARM7's blocks), the DSP comes to read the send as far
    // behind as it should and stays there.
    {
        for (int period : {123, 249, 381})
        {
            hlDspInit();
            dspRoom(5);
            int produced = 0, delivered = 0;
            int most = 0, least = 1 << 20;
            for (int t = 0; t < kTickRate * 3; ++t)
            {
                // (The ARM7 makes 32 low samples every 64 of the speakers'
                // samples, 128 ticks; the ARM9 passes on what there is every
                // `period` ticks.)
                if ((t & 127) == 127)
                    produced += 32;
                if (t % period == 0)
                {
                    for (; delivered < produced; ++delivered)
                        hlSendRing[delivered & (HL_DSP_SEND_WORDS - 1)] = noise(3000);
                    hlSendWrite = static_cast<std::uint16_t>(delivered & (HL_DSP_SEND_WORDS - 1));
                }
                if (t == kTickRate * 2)
                    hlSlips = 0;
                hlDspTick();
                if (t > kTickRate * 2 && (t & (HL_DSP_TICKS - 1)) == 0)
                {
                    // How far behind what the ARM7 has made the read is.
                    const int b = (produced - static_cast<int>(hlSendRead)) & (HL_DSP_SEND_WORDS - 1);
                    most = b > most ? b : most;
                    least = b < least ? b : least;
                }
            }
            // Behind the newest made by the lag, give or take a block of
            // the ARM7's and the slack of one sample.
            const bool held = most <= HL_DSP_SEND_LAG + 2 && least >= HL_DSP_SEND_LAG - 32 - 2 && hlSlips == 0;
            check(held, "fed in bursts, the send read as far behind as it should, and steadily");
            if (!held)
                std::printf("test_dsproom: every %d: behind %d..%d, %u slips in the last second\n", period, least,
                            most, hlSlips);
        }
    }

    // Normal: nothing.
    {
        hlDspInit();
        dspRoom(0);
        double sum = 0;
        for (int t = 0; t < kTickRate; ++t)
        {
            if ((t & (HL_DSP_TICKS - 1)) == 0)
            {
                const int low = t / HL_DSP_TICKS;
                hlSendRing[(low + HL_DSP_SEND_LAG) & (HL_DSP_SEND_WORDS - 1)] = noise(20000);
                hlSendWrite = static_cast<std::uint16_t>((low + HL_DSP_SEND_LAG) & (HL_DSP_SEND_WORDS - 1));
            }
            hlDspTick();
            sum += std::abs(hlOutL) + std::abs(hlOutR);
        }
        check(sum == 0, "a normal room adds nothing");
    }

    if (g_failures == 0)
        std::printf("test_dsproom: ok\n");
    return g_failures == 0 ? 0 : 1;
}
