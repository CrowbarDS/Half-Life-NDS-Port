// dspsim: the game's DSP program run in an emulated Teak (teakra), against
// its model (shared/dsp/hl_dsp.h) run on the host.
//
// A tick is a pair out of the speakers' port: two for each of the speakers'
// samples, 95,210 a second (hl_dsp_proto.h).
//
// It plays the same scene to both -- a room, noise and then quiet sent as
// the ARM7 makes it (16 samples every 64 of the speakers': 128 ticks) and
// passed on as the ARM9 does (every DSPSIM_PERIOD ticks, 249 by default: 2.6
// ms; give or take a little, as an interrupt is) -- and compares what comes
// out of the emulated speakers' port with what the model worked out, sample
// for sample. Then: a click in a room with an echo, to see when its first
// return leaves the port against when it should (the sound itself is played
// 512 of the speakers' samples, 1024 ticks, after it was captured; what is
// added after it, as late as the ARM7's own would be);
// the commands that ask; and how much of the processor the program uses.
//
// usage: dspsim build/teak.elf        (run.sh builds and runs it)

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <teakra/teakra.h>

extern "C"
{
#include "hl_dsp.h"
}

#include "HlDspRoom.hpp"

namespace
{
    bool loadElf(Teakra::Teakra &t, const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if (!f)
            return false;
        std::vector<uint8_t> d;
        uint8_t buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
            d.insert(d.end(), buf, buf + n);
        std::fclose(f);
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

    /// Where the program's variables are: its ELF's symbols, by name, as
    /// addresses in the DSP's data memory.
    std::vector<std::pair<std::string, uint16_t>> symbols;

    void loadSymbols(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if (!f)
            return;
        std::vector<uint8_t> d;
        uint8_t buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
            d.insert(d.end(), buf, buf + n);
        std::fclose(f);
        auto u16 = [&](size_t o) { return (uint32_t)d[o] | ((uint32_t)d[o + 1] << 8); };
        auto u32 = [&](size_t o) { return u16(o) | (u16(o + 2) << 16); };
        const uint32_t shoff = u32(0x20), shentsize = u16(0x2E), shnum = u16(0x30);
        for (uint32_t i = 0; i < shnum; i++)
        {
            const size_t sh = shoff + i * shentsize;
            if (u32(sh + 4) != 2) // SYMTAB
                continue;
            const uint32_t off = u32(sh + 16), size = u32(sh + 20), link = u32(sh + 24);
            const uint32_t strings = u32(shoff + link * shentsize + 16);
            for (uint32_t at = off; at + 16 <= off + size; at += 16)
            {
                const uint32_t value = u32(at + 4);
                const char *name = (const char *)&d[strings + u32(at)];
                if (value >= 0x10000000 && name[0] != '\0')
                    symbols.push_back({name, (uint16_t)((value - 0x10000000) / 2)});
            }
        }
    }

    int symbol(const std::string &name)
    {
        for (const auto &entry : symbols)
        {
            if (entry.first == name)
                return entry.second;
        }
        return -1;
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: dspsim teak.elf\n");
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
    std::vector<int16_t> heard; // left, right, left, right...
    t.SetAudioCallback([&](std::array<int16_t, 2> pair)
                       {
                           heard.push_back(pair[0]);
                           heard.push_back(pair[1]);
                       });
    t.Reset();
    if (!loadElf(t, argv[1]))
    {
        std::fprintf(stderr, "cannot load %s\n", argv[1]);
        return 2;
    }
    loadSymbols(argv[1]);
    // The stack's room above the send (data.s): painted, to see how deep the
    // stack ever goes.
    constexpr uint16_t kStackLow = HL_DSP_SEND_WORDS, kStackTop = 0x500, kPaint = 0x5AA5;
    for (uint16_t w = kStackLow; w < kStackTop; w++)
        t.DataWrite(w, kPaint, true);

    uint64_t cycles = 0;
    bool dead = false;
    auto run = [&](unsigned n)
    {
        t.Run(n);
        cycles += n;
    };
    // A command, as the ARM9 sends one; its answer and the tick it took
    // effect before.
    auto command = [&](uint16_t cmd, uint16_t a1, uint16_t a2, uint16_t &tick) -> uint16_t
    {
        uint64_t waited = 0;
        auto wait = [&]()
        {
            run(16);
            waited += 16;
        };
        while (!t.SendDataIsEmpty(1) && waited < 50000000)
            wait();
        t.SendData(1, a1);
        while (!t.SendDataIsEmpty(2) && waited < 50000000)
            wait();
        t.SendData(2, a2);
        while (!t.SendDataIsEmpty(0) && waited < 50000000)
            wait();
        t.SendData(0, cmd);
        while (!t.RecvDataIsReady(1) && waited < 50000000)
            wait();
        tick = t.RecvData(1);
        while (!t.RecvDataIsReady(0) && waited < 50000000)
            wait();
        if (waited >= 50000000)
            dead = true;
        return t.RecvData(0);
    };

    uint16_t tick = 0;
    const uint16_t magic = command(HL_DSP_CMD_PING, 0, 0, tick);
    if (dead || magic != HL_DSP_MAGIC)
    {
        std::printf("dspsim: FAIL: the program does not answer a ping (%04X)\n", magic);
        return 1;
    }
    const uint16_t sendAt = command(HL_DSP_CMD_INFO, HL_DSP_INFO_SEND, 0, tick);
    const uint16_t roomAt = command(HL_DSP_CMD_INFO, HL_DSP_INFO_ROOM, 0, tick);
    const uint16_t writeAt = command(HL_DSP_CMD_INFO, HL_DSP_INFO_SEND_WRITE, 0, tick);
    const int tickAt = symbol("hlTick"), readAt = symbol("hlOutRead"), outWriteAt = symbol("hlOutWrite");
    std::printf("dspsim: ping answered; send at %04X, room at %04X, its write place at %04X\n", sendAt, roomAt,
                writeAt);
    if (tickAt < 0 || readAt < 0 || outWriteAt < 0)
    {
        std::printf("dspsim: FAIL: the program has no hlTick/hlOutRead/hlOutWrite\n");
        return 1;
    }

    const char *scene = std::getenv("DSPSIM_SCENE");
    const bool loudScene = scene != nullptr && std::string(scene) == "loud";
    const int period = std::getenv("DSPSIM_PERIOD") ? std::atoi(std::getenv("DSPSIM_PERIOD")) : 249;
    // (Two ticks to each of the speakers' samples; the ARM7 makes a sample
    // of the room every HL_DSP_TICKS, so many every 64 of the speakers'.)
    const double tickRate = 47605.0 * 2;
    constexpr size_t kMadePerBlock = 128 / HL_DSP_TICKS;

    // What the ARM9 did, to be done to the model at the same ticks: a room,
    // or samples written and the write place moved on.
    struct Event
    {
        uint16_t tick;
        int room;                 ///< -1: samples
        std::vector<int16_t> words;
        uint16_t from, write;
    };
    std::vector<Event> events;
    // (Written while the program has nothing to do -- its ring to the port
    // full -- so that the tick it next works out is the one it sees them in.)
    auto idle = [&]()
    {
        for (int n = 0; n < 200000; n++)
        {
            const uint16_t read = t.DataRead((uint16_t)readAt, true), write = t.DataRead((uint16_t)outWriteAt, true);
            uint16_t next = (uint16_t)(write + 2);
            if (next >= HL_DSP_OUT_WORDS)
                next = 0;
            if (next == read)
                return;
            run(4);
        }
    };
    auto room = [&](int which)
    {
        uint16_t block[HL_DSP_ROOM_WORDS];
        hldata::dspRoomBlock(which, block);
        for (int i = 0; i < HL_DSP_ROOM_WORDS; i++)
            t.DataWrite((uint16_t)(roomAt + i), block[i], true);
        uint16_t when = 0;
        command(HL_DSP_CMD_ROOM, 0, 0, when);
        events.push_back({when, which, {}, 0, 0});
    };
    // The ARM7's send (all of it, made ahead) and the ARM9 passing it on.
    std::vector<int16_t> send;
    uint32_t delivered = 0;
    uint32_t seed = 99;
    auto random = [&]()
    {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    };
    auto feed = [&](size_t made)
    {
        if (made > send.size())
            made = send.size();
        if (made <= delivered)
            return;
        idle();
        Event e{(uint16_t)t.DataRead((uint16_t)tickAt, true), -1, {}, (uint16_t)(delivered & (HL_DSP_SEND_WORDS - 1)), 0};
        for (; delivered < made; delivered++)
        {
            t.DataWrite((uint16_t)(sendAt + (delivered & (HL_DSP_SEND_WORDS - 1))), (uint16_t)send[delivered], true);
            e.words.push_back(send[delivered]);
        }
        e.write = (uint16_t)(delivered & (HL_DSP_SEND_WORDS - 1));
        t.DataWrite(writeAt, e.write, true);
        events.push_back(e);
    };
    // Plays `pairs` more pairs at the port, the ARM7 making the send as it
    // goes (its blocks counted from `start`) and the ARM9 passing it on every
    // `period` ticks, a little late now and then.
    size_t startPair = 0;
    // (And, in the scene, the ARM7's mix held for a while in the middle of
    // the noise -- a card write: it makes nothing, and the DSP finds its
    // send empty, its last sample fading.)
    size_t gapFrom = 0, gapPairs = 0;
    auto play = [&](size_t pairs)
    {
        const size_t until = heard.size() / 2 + pairs;
        size_t nextFeed = heard.size() / 2;
        while (heard.size() / 2 < until && cycles < 8000000000ull)
        {
            const size_t now = heard.size() / 2;
            if (now >= nextFeed)
            {
                size_t at = now - startPair;
                if (gapPairs != 0 && at >= gapFrom)
                    at = at < gapFrom + gapPairs ? gapFrom : at - gapPairs;
                const size_t made = at / 128 * kMadePerBlock;
                feed(made);
                nextFeed = now + (size_t)period + (random() % 17) - 8;
            }
            run(256);
        }
    };

    // The scene: a large concrete room -- reverb and an echo 0.3 s off --
    // or, loud, weirdo 3, a reverb going round all but whole; a quarter of a
    // second of noise, then quiet.
    // (Long enough that the send never runs dry while it plays.)
    for (int i = 0; i < 18000; i++)
    {
        int16_t v = 0;
        if (i < 5952)
        {
            const uint32_t r = random();
            v = loudScene ? (int16_t)(r & 1 ? 32767 : -32768) : (int16_t)((int)(r & 0xFFFF) - 32768) / 2;
        }
        send.push_back(v);
    }
    idle();
    room(loudScene ? 28 : 19);
    startPair = heard.size() / 2;
    gapFrom = 6000;
    gapPairs = 4000;
    play(60000);
    gapPairs = 0;
    const size_t ticks = heard.size() / 2;

    // The same on the model.
    hlDspInit();
    std::vector<int16_t> model;
    size_t nextEvent = 0;
    for (uint32_t n = 0; n < ticks + 64; n++)
    {
        while (nextEvent < events.size() && events[nextEvent].tick == (uint16_t)n)
        {
            const Event &e = events[nextEvent++];
            if (e.room >= 0)
            {
                uint16_t block[HL_DSP_ROOM_WORDS];
                hldata::dspRoomBlock(e.room, block);
                for (int i = 0; i < HL_DSP_ROOM_WORDS; i++)
                    hlRoomBlock[i] = block[i];
                hlDspCommand(HL_DSP_CMD_ROOM, 0, 0);
            }
            else
            {
                for (size_t i = 0; i < e.words.size(); i++)
                    hlSendRing[(e.from + i) & (HL_DSP_SEND_WORDS - 1)] = e.words[i];
                hlSendWrite = e.write;
            }
        }
        hlDspTick();
        model.push_back(hlOutL);
        model.push_back(hlOutR);
    }
    if (nextEvent != events.size())
        std::printf("dspsim: (%zu of the ARM9's writes not played to the model)\n", events.size() - nextEvent);

    // The port holds a few pairs back: line the two up by the first one
    // that is not silence, then every pair has to be the same.
    auto firstSound = [](const std::vector<int16_t> &v, size_t from) -> long
    {
        for (size_t i = from * 2; i + 1 < v.size(); i += 2)
        {
            if (v[i] != 0 || v[i + 1] != 0)
                return (long)(i / 2);
        }
        return -1;
    };
    const long a = firstSound(heard, 0), b = firstSound(model, 0);
    if (a < 0 || b < 0)
    {
        std::printf("dspsim: FAIL: silence (program %ld, model %ld)\n", a, b);
        return 1;
    }
    long same = 0, differ = 0, firstBad = -1;
    int loudest = 0;
    for (long n = 0; a + n < (long)ticks && b + n < (long)model.size() / 2; n++)
    {
        const int16_t hl = heard[(a + n) * 2], hr = heard[(a + n) * 2 + 1];
        const int16_t ml = model[(b + n) * 2], mr = model[(b + n) * 2 + 1];
        loudest = std::max(loudest, std::abs((int)hl));
        if (hl == ml && hr == mr)
            ++same;
        else
        {
            ++differ;
            if (firstBad < 0)
                firstBad = n;
        }
    }
    std::printf("dspsim: %ld pairs compared from the first sound (program tick %ld, model tick %ld): "
                "%ld the same, %ld different; loudest %d\n",
                same + differ, a, b, same, differ, loudest);
    if (differ != 0)
    {
        for (long n = firstBad - 2; n < firstBad + 14; n++)
            std::printf("  %2ld: program %6d %6d   model %6d %6d\n", n, heard[(a + n) * 2], heard[(a + n) * 2 + 1],
                        model[(b + n) * 2], model[(b + n) * 2 + 1]);
        std::printf("dspsim: FAIL: first difference %ld pairs in: program %d %d, model %d %d\n", firstBad,
                    heard[(a + firstBad) * 2], heard[(a + firstBad) * 2 + 1], model[(b + firstBad) * 2],
                    model[(b + firstBad) * 2 + 1]);
        return 1;
    }
    if (same < 20000 || loudest < 500)
    {
        std::printf("dspsim: FAIL: too little was heard to mean anything\n");
        return 1;
    }

    // The commands that ask: the loudest sample sent is the model's, and
    // asked again, nothing since; the speakers went short, put out at the
    // limit, the send's lag put right -- and then not since.
    {
        uint16_t ignored;
        const uint16_t heardMost = command(HL_DSP_CMD_HEARD, 0, 0, ignored);
        const uint16_t again = command(HL_DSP_CMD_HEARD, 0, 0, ignored);
        const uint16_t shortOnce = command(HL_DSP_CMD_STATUS, 0, 0, ignored);
        command(HL_DSP_CMD_STATUS, 0, 0, ignored);
        const uint16_t clipped = command(HL_DSP_CMD_CLIPPED, 0, 0, ignored);
        const uint16_t clippedAgain = command(HL_DSP_CMD_CLIPPED, 0, 0, ignored);
        const uint16_t slips = command(HL_DSP_CMD_SLIPS, 0, 0, ignored);
        const uint16_t slipsAgain = command(HL_DSP_CMD_SLIPS, 0, 0, ignored);
        std::printf("dspsim: loudest sent %u (model %u), then %u; went short %u; at the limit %u (model %u); "
                    "lag put right %u (model %u)\n",
                    heardMost, hlHeard, again, shortOnce, clipped, hlClipped, slips, hlSlips);
        if (heardMost != hlHeard || again != 0 || clipped != hlClipped || clippedAgain != 0 || slipsAgain != 0)
        {
            std::printf("dspsim: FAIL: the commands' answers\n");
            return 1;
        }
    }

    // When: a click in a room with an echo (metal small: 20 ms, nothing
    // else), the send passed on as above. Its first return should leave the
    // port where the ARM7's own would be put out: the click's sample made at
    // tick 8L + 6, played 1024 later (the sound itself), the echo's line on
    // from there. (Played long enough first for the lag to be put right.)
    {
        room(2);
        const size_t before = heard.size() / 2;
        // (The send from here: what was made before is all passed on.)
        delivered = (uint32_t)send.size();
        send.clear();
        const size_t madeFrom = (before - startPair) / 128 * kMadePerBlock;
        send.assign(madeFrom, 0);
        delivered = (uint32_t)madeFrom;
        const size_t clickAt = madeFrom + 12000; // (half a second on)
        send.resize(clickAt + 4000, 0);
        send[clickAt] = 20000;
        play((size_t)tickRate * 2);
        // (Made when the last of its HL_DSP_TICKS / 2 samples of the sound is.)
        const long clickTick = (long)startPair + HL_DSP_TICKS * (long)clickAt + HL_DSP_TICKS - 2;
        const long echo =
            HL_DSP_TICKS * hldata::roomLines(2, hldata::kDspRoomRate, HL_DSP_RVB1_WORDS, HL_DSP_DLY_WORDS).dlyLen;
        const long should = clickTick + 1024 + echo;
        const long first = firstSound(heard, (size_t)clickTick);
        const double ms = (first - should) * 1000.0 / tickRate;
        std::printf("dspsim: every %d ticks: the echo's first return leaves the port %+.2f ms from when it "
                    "should\n",
                    period, ms);
        if (first < 0 || ms > 3 || ms < -3)
        {
            std::printf("dspsim: FAIL: more than 3 ms out\n");
            return 1;
        }
    }

    // How much of the processor the program uses, with a room with
    // something echoing in it. The main loop works a pair out whenever the
    // ring to the speakers has room for one, and only then: so it is at work
    // exactly while that ring is not full, which is looked at after every
    // step. (A step is what teakra counts: one instruction, near enough --
    // the chip's own cycles are not modelled. It is a measure to hold one
    // program against another, and against the 1408 or so cycles the chip
    // has to a pair: 134 MHz over 95,210.)
    {
        room(loudScene ? 28 : 19);
        send.resize(send.size() + 8000);
        for (size_t i = send.size() - 8000; i < send.size(); i++)
            send[i] = (int16_t)((int)(random() & 0xFFFF) - 32768) / 2;
        const size_t pairsBefore = heard.size() / 2;
        const unsigned steps = 3000000;
        unsigned busy = 0;
        size_t nextFeed = 0;
        for (unsigned n = 0; n < steps; n++)
        {
            const size_t now = heard.size() / 2;
            if (now >= nextFeed)
            {
                feed((now - startPair) / 128 * kMadePerBlock);
                nextFeed = now + (size_t)period;
            }
            run(1);
            const uint16_t read = t.DataRead((uint16_t)readAt, true), write = t.DataRead((uint16_t)outWriteAt, true);
            uint16_t next = (uint16_t)(write + 2);
            if (next >= HL_DSP_OUT_WORDS)
                next = 0;
            busy += next != read ? 1 : 0;
        }
        const size_t pairs = heard.size() / 2 - pairsBefore;
        const double perPair = pairs ? (double)busy / pairs : 0.0;
        const double load = 100.0 * perPair / 1408;
        std::printf("dspsim: load %.1f%% -- %.0f steps a pair at work, of the chip's 1408 a pair\n", load,
                    perPair);
        // (DSPSIM_BUDGET=<percent>: more than this is a failure.)
        const char *budget = std::getenv("DSPSIM_BUDGET");
        if (budget != nullptr && load > std::atof(budget))
        {
            std::printf("dspsim: FAIL: over the budget of %s%%\n", budget);
            return 1;
        }
    }
    // The stack never reached the send.
    {
        uint16_t deepest = kStackTop;
        for (uint16_t w = kStackLow; w < kStackTop; w++)
        {
            if (t.DataRead(w, true) != kPaint)
            {
                deepest = w;
                break;
            }
        }
        std::printf("dspsim: the stack went %u words deep, of the %u above the send\n", kStackTop - deepest,
                    kStackTop - kStackLow);
        if (deepest < kStackLow + 64)
        {
            std::printf("dspsim: FAIL: the stack comes within 64 words of the send\n");
            return 1;
        }
    }
    std::printf("dspsim: ok\n");
    return 0;
}
