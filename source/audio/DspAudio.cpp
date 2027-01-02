#include "audio/DspAudio.hpp"

// (Sent the game, a console has none of this: DspAudio.hpp.)
#ifndef HLDS_CHILD

#include <cstdlib>
#include <malloc.h>
#include <cstring>
#include <string>

#include <nds.h>


#include "Global.hpp"
#include "HlDspRoom.hpp"
#include "Hot.hpp"
#include "audio/Arm7Audio.hpp"
#include "platform/Deadline.hpp"
#include "platform/NwSlots.hpp"

extern "C"
{
// Only the numbers: the arithmetic in this header is the DSP's, not ours.
#include "dsp/hl_dsp_proto.h"
}

extern const std::uint32_t hlDspProgramBytes;
extern const std::uint8_t hlDspProgram[];

namespace hlrt
{
    DspAudio dspAudio;

    namespace
    {
        using namespace hldata;

        // The feed: every so often (HLDS_DSP_FEED_US, 4 ms unless a build
        // says otherwise) timer 1's interrupt passes on what the ARM7 has
        // sent since, straight into the DSP's ring, then where it has written
        // to -- through the port (PDATA), word by word, as libnds does it,
        // with no command: the DSP reads that word itself. (Timers 2 and 3
        // are libnds's; 0 and 1 nobody else's.) The period is in the timer's
        // ticks (the bus's over 64), made odd: no whole number of the
        // ARM7's blocks (704 of them), so that over a while the feed comes
        // just after one, which the DSP's lag is measured from
        // (hl_dsp_proto.h).
#ifndef HLDS_DSP_FEED_US
#define HLDS_DSP_FEED_US 4000
#endif
        constexpr int kFeedTimer = 1;
        constexpr std::uint32_t kFeedTicks = ((HLDS_DSP_FEED_US * 523656u / 1000000u) | 1u);
        static_assert(kFeedTicks > 64 && kFeedTicks < 0x10000, "the feed's period");

        struct Feed
        {
            const volatile std::int16_t *ring = nullptr; ///< the ARM7's send
            const volatile std::uint32_t *made = nullptr; ///< ... how much it has put in, all told
            std::uint32_t passed = 0;                     ///< ... how much of it has been passed on
            std::uint16_t write = 0;                      ///< where in the DSP's ring the next goes
            std::uint16_t ringAt = 0, writeAt = 0;        ///< the DSP's addresses
            volatile bool stuck = false;                  ///< the port stopped taking words: given up
            // (For the log: DspFeedCounts.)
            volatile std::uint32_t calls = 0, words = 0, caught = 0;
            std::uint32_t madeBefore = 0, madeSince = 0; ///< the ARM7's, counted from the main loop
            std::uint64_t onTicks = 0, onSince = 0; ///< the system counter's: time it has run
            bool on = false;
        };
        Feed feed;

        // PDATA as libnds's dspFifoSend drives it -- its waits, in its order
        // -- a word at a time into the DSP's data memory from `to` on.
        [[gnu::always_inline]] inline void pdataTo(std::uint16_t to)
        {
            dspSpinWait();
            std::uint16_t config = REG_DSP_PCFG;
            config &= ~(DSP_PCFG_MEMSEL_MASK | DSP_PCFG_AUTOINC);
            config |= DSP_PCFG_MEMSEL_DATA | DSP_PCFG_AUTOINC;
            REG_DSP_PCFG = config;
            REG_DSP_PADR = to;
        }
        // (Never for ever, in an interrupt: a port that takes nothing for
        // some milliseconds is given up, and the main loop told.)
        [[gnu::always_inline]] inline bool pdataWord(std::uint16_t word)
        {
            dspSpinWait();
            for (int n = 0; REG_DSP_PSTS & DSP_PSTS_WR_FIFO_FULL; ++n)
            {
                if (n > 100000)
                {
                    feed.stuck = true;
                    return false;
                }
            }
            REG_DSP_PDATA = word;
            return true;
        }
        [[gnu::always_inline]] inline void pdataDone()
        {
            dspSpinWait();
            REG_DSP_PCFG &= ~(DSP_PCFG_RLEN_MASK | DSP_PCFG_AUTOINC);
        }

        // The interrupt. Short: no FIFO, no locks, nothing that waits but
        // the port; it touches nothing of the game's.
        HL_ARM HL_ITCM_IRQ void feedTick()
        {
            const std::uint32_t made = *feed.made;
            std::uint32_t count = made - feed.passed;
            feed.calls = feed.calls + 1;
            if (count == 0 || feed.stuck)
                return;
            // (Fallen a long way behind -- the interrupt was held off: from
            // near now; the DSP puts its lag right. Half the DSP's ring at
            // most, so that nothing it has yet to read is written over.)
            if (count > HL_DSP_SEND_WORDS / 2)
            {
                feed.caught = feed.caught + 1;
                feed.passed = made - HL_DSP_SEND_WORDS / 8;
                count = HL_DSP_SEND_WORDS / 8;
            }
            feed.words = feed.words + count;
            // Round the end of the ring, in two pieces if it must be.
            std::uint32_t at = feed.write;
            while (count != 0)
            {
                const std::uint32_t room = HL_DSP_SEND_WORDS - at;
                const std::uint32_t piece = count < room ? count : room;
                pdataTo(static_cast<std::uint16_t>(feed.ringAt + at));
                for (std::uint32_t i = 0; i < piece; ++i)
                {
                    if (!pdataWord(static_cast<std::uint16_t>(feed.ring[(feed.passed + i) & (AudioLink::kSendRing - 1)])))
                    {
                        pdataDone();
                        return;
                    }
                }
                // (Each piece a whole transfer, ended as libnds ends one,
                // before the port is sent elsewhere: moved on in the middle
                // of one, a real DSi took the next word where the last went.)
                pdataDone();
                feed.passed += piece;
                count -= piece;
                at = (at + piece) & (HL_DSP_SEND_WORDS - 1);
            }
            feed.write = static_cast<std::uint16_t>(at);
            // Then where it has written to: after the samples, in the
            // port's order, a transfer of its own.
            pdataTo(feed.writeAt);
            pdataWord(feed.write);
            pdataDone();
        }
    } // namespace

    // What only a DSi with its DSP up does is in the DSi's memory alone
    // (HL_TWL_CODE): a DS has none of it in its own, nor of the DSP's
    // program. The calls a DS makes too (available, start, stop, room,
    // frame) stop at their checks before any of it.

    HL_TWL_CODE __attribute__((flatten)) bool DspAudio::command(std::uint16_t cmd, std::uint16_t a1,
                                                                std::uint16_t a2, std::uint16_t &answer)
    {
        // Never for ever: a DSP that has stopped answering is done without
        // (20 ms a step: a DSP at work answers within its block).
        auto wait = [](bool (*ready)(int), int id)
        {
            if (ready(id))
                return true;
            const Deadline limit(20000);
            while (!limit.passed())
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
        tickAnswer_ = dspReceiveData(1); // the tick it took effect before: for the tests, and its rate
        if (!wait(dspReceiveDataReady, 0))
            return false;
        answer = dspReceiveData(0);
        return true;
    }

    bool DspAudio::available()
    {
        return hlDspProgramBytes != 0 && nwramIsAvailable();
    }

    void DspAudio::stop()
    {
        if (started_)
            feedStop();
        if (up_)
            powerOff();
        up_ = false;
        started_ = false;
        room_ = -1;
        arm7Audio.setDsiRatio(8);
    }

    // (Its two slots the ARM9's again, as the console starts with them: a home
    // menu takes the DSP for its own sound only where it finds it so,
    // HomePause.hpp.)
    HL_TWL_CODE void DspAudio::powerOff()
    {
        dspPowerOff();
        std::uint32_t *code, *data;
        nw::dspSlotsToArm9(code, data);
    }

    bool DspAudio::start()
    {
        if (up_)
            return true;
        if (!available())
            return false;
        return startDsi();
    }

    // The program, into B0 and C0 alone (NwSlots.hpp): libnds's loader
    // clears all sixteen slots and gives them to the DSP, and takes the
    // ARM9's windows away after, which would leave none of NWRAM to the
    // ARM9 -- and wipe what it keeps there each time the room effects are
    // set on.
    HL_TWL_CODE bool DspAudio::load()
    {
        const auto *header = reinterpret_cast<const tlf_header *>(hlDspProgram);
        if (header->magic != TLF_MAGIC || header->version != 0)
            return false;
        dspPowerOff();
        std::uint32_t *code, *data;
        if (!nw::dspSlotsToArm9(code, data))
            return false;
        // (Cleared: the program's memory starts at nought -- its start-up
        // clears nothing.)
        std::memset(code, 0, NWRAM_BC_SLOT_SIZE);
        std::memset(data, 0, NWRAM_BC_SLOT_SIZE);
        for (int i = 0; i < header->num_sections; ++i)
        {
            const tlf_section_header &section = header->section[i];
            const std::uint32_t at = DSP_MEM_ADDR_TO_CPU(section.address);
            if (at + section.size > NWRAM_BC_SLOT_SIZE)
                return false; // (more than the one slot each: not this program)
            std::memcpy(reinterpret_cast<std::uint8_t *>(section.type == TLF_SEGMENT_CODE ? code : data) + at,
                        hlDspProgram + section.data_offset, section.size);
        }
        // (All of it in the slots before they change hands.)
        CP15_DrainWriteBuffer();
        if (!nw::dspSlotsToDsp())
            return false;
        dspPowerOn();
        dspSetCoreResetOff(0);
        dspSetSemaphoreMask(0);
        return true;
    }

    HL_TWL_CODE bool DspAudio::startDsi()
    {
        if (!load())
            return false;
        std::uint16_t answer = 0;
        if (!command(HL_DSP_CMD_PING, 0, 0, answer) || answer != HL_DSP_MAGIC ||
            !command(HL_DSP_CMD_INFO, HL_DSP_INFO_SEND, 0, sendAt_) ||
            !command(HL_DSP_CMD_INFO, HL_DSP_INFO_ROOM, 0, roomAt_) ||
            !command(HL_DSP_CMD_INFO, HL_DSP_INFO_SEND_WRITE, 0, sendWriteAt_))
        {
            powerOff();
            return false;
        }
        // Its rate, for the log (once: started again, it is the same): the
        // ticks it counts over a tenth of a second -- the speakers' port's
        // pairs, two for each of their
        // samples (hl_dsp_proto.h): 65,456 a second, at this point at the
        // speakers' 32,728 Hz.
        if (tickRate_ == 0)
        {
            std::uint16_t ignored = 0;
            const std::uint64_t from = systemCounterGetTicks();
            if (command(HL_DSP_CMD_PING, 0, 0, ignored))
            {
                const std::uint16_t first = tickAnswer_;
                const Deadline tenth(100000);
                while (!tenth.passed())
                {
                }
                if (command(HL_DSP_CMD_PING, 0, 0, ignored))
                {
                    const std::uint64_t ticks = systemCounterGetTicks() - from;
                    const std::uint16_t counted = static_cast<std::uint16_t>(tickAnswer_ - first);
                    tickRate_ = ticks != 0 ? static_cast<std::uint32_t>(counted * 523656ull / ticks) : 0;
                }
            }
        }
        up_ = true;
        started_ = true;
        failed_ = false;
        feedStart();
        // Three quarters of the speakers to the ordinary channels -- the
        // ARM7 makes up the rest: Pipeline.arm.cpp -- and a quarter to the
        // DSP's echo, which is all it puts out. (Half and half, the game was
        // quieter by half.)
        arm7Audio.setDsiRatio(6);
        return true;
    }

    // The feed set going: from what the ARM7 sends from here on.
    HL_TWL_CODE void DspAudio::feedStart()
    {
        feed.ring = arm7Audio.send();
        feed.made = arm7Audio.sendWrittenAt();
        if (feed.ring == nullptr || feed.made == nullptr)
            return;
        feed.passed = *feed.made;
        feed.write = 0;
        feed.stuck = false;
        feed.ringAt = sendAt_;
        feed.writeAt = sendWriteAt_;
        TIMER_CR(kFeedTimer) = 0;
        irqSet(IRQ_TIMER(kFeedTimer), feedTick);
        TIMER_DATA(kFeedTimer) = static_cast<std::uint16_t>(0x10000 - kFeedTicks);
        TIMER_CR(kFeedTimer) = TIMER_ENABLE | TIMER_DIV_64 | TIMER_IRQ_REQ;
        irqEnable(IRQ_TIMER(kFeedTimer));
        feed.onSince = systemCounterGetTicks();
        feed.madeSince = feed.passed;
        feed.on = true;
    }

    HL_TWL_CODE void DspAudio::feedStop()
    {
        irqDisable(IRQ_TIMER(kFeedTimer));
        TIMER_CR(kFeedTimer) = 0;
        irqClear(IRQ_TIMER(kFeedTimer));
        if (feed.on)
        {
            feed.onTicks += systemCounterGetTicks() - feed.onSince;
            feed.madeBefore += *feed.made - feed.madeSince;
        }
        feed.on = false;
    }

    HL_TWL_CODE DspFeedCounts DspAudio::feedCounts() const
    {
        // (The DSP's own words beside the ARM9's, read back through the port
        // -- the interrupt's own writes held off: hl_dsp_proto.h's order,
        // data.s's.)
        DspFeedCounts c;
        if (up_)
        {
            std::uint16_t words[3] = {};
            const int ime = enterCriticalSection();
            dspFifoReadData(sendWriteAt_, words, 3);
            c.ours = feed.write;
            leaveCriticalSection(ime);
            c.theirs = words[0];
            c.read = words[1];
            c.most = words[2];
        }
        const std::uint64_t ticks = feed.onTicks + (feed.on ? systemCounterGetTicks() - feed.onSince : 0);
        c.ms = static_cast<std::uint32_t>(ticks * 1000u / 523656u); // (its ticks: the bus's over 64)
        c.calls = feed.calls;
        c.words = feed.words;
        c.caught = feed.caught;
        c.made = feed.madeBefore + (feed.on ? *feed.made - feed.madeSince : 0);
        return c;
    }

    void DspAudio::room(int which)
    {
        if (up_ && which != room_)
            roomDsi(which);
    }

    // (Flattened: the room's numbers, a shared header's inline, made here
    // and not as a function of the program's own.)
    HL_TWL_CODE __attribute__((flatten)) void DspAudio::roomDsi(int which)
    {
        room_ = which;
        // Its numbers written where the DSP keeps them, then taken (once
        // what the last room adds has faded out). (The port is the feed's
        // too: not while it might be at it.)
        std::uint16_t block[HL_DSP_ROOM_WORDS];
        hldata::dspRoomBlock(which, block);
        const int ime = enterCriticalSection();
        dspFifoWriteData(block, roomAt_, HL_DSP_ROOM_WORDS);
        leaveCriticalSection(ime);
        std::uint16_t answer;
        up_ = command(HL_DSP_CMD_ROOM, 0, 0, answer);
    }

    void DspAudio::frame()
    {
        if (up_)
            frameDsi();
    }

    // (Its feed given up: done without, as when it stops answering.)
    HL_TWL_CODE void DspAudio::frameDsi()
    {
        if (feed.stuck)
        {
            feedStop();
            up_ = false;
            return;
        }
        frameStatus();
    }

    HL_TWL_CODE void DspAudio::frameStatus()
    {
        // Twice a second: how it is getting on.
        if (++statusDue_ >= 30)
        {
            statusDue_ = 0;
            std::uint16_t status = 0;
            if (command(HL_DSP_CMD_STATUS, 0, 0, status))
                dry_ += status & 0x7FFF;
            std::uint16_t heard = 0;
            if (command(HL_DSP_CMD_HEARD, 0, 0, heard))
            {
                heard_ = heard;
                if (heard > heardMost_)
                    heardMost_ = heard;
            }
            std::uint16_t clipped = 0;
            if (command(HL_DSP_CMD_CLIPPED, 0, 0, clipped))
                clipped_ += clipped & 0x7FFF;
            std::uint16_t slips = 0;
            up_ = command(HL_DSP_CMD_SLIPS, 0, 0, slips);
            slips_ += slips & 0x7FFF;
            if (!up_)
                feedStop();
        }
    }
} // namespace hlrt

#endif
