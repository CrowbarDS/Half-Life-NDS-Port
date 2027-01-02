#pragma once

// The DSi's DSP, as the game uses it: the room's reverb and echo, the room
// effects' Enhanced (the program is teak/, assembly; its model
// shared/dsp/hl_dsp.h). The ARM7 keeps the rest of the room.
//
// Nothing here exists on a DS, or on a DSi running the game without DSi
// rights: start() says no, and everything else does nothing. Sound then plays
// as it does on a DS.
//
// The DSP cannot hear the sixteen ordinary channels. What it works on is a
// copy of their mix the ARM7's sound program sends (its pipeline captures
// it: Arm7Audio::send); every 4 ms a timer's interrupt passes the new part
// of it on to the DSP -- through the port, never its own bus
// (tools/hwtest/dsp_bus), straight into its memory, with no command -- which
// reads it as far behind as it must for what it adds to come out on time,
// and puts out only that. (The music is the ARM7's, not the DSP's.)

#include <cstdint>
#include <cstdio>

#include "HlSound.hpp"

namespace hlrt
{
    /// The ARM9's side of the feed, for the log: how long it has run, the
    /// interrupts, the words sent the DSP, the interrupts that had fallen too
    /// far behind and took only the latest, and what the ARM7 made all told;
    /// and, read back from the DSP, its write place (against the ARM9's
    /// last), its read place and the most behind in its window.
    struct DspFeedCounts
    {
        std::uint32_t ms = 0, calls = 0, words = 0, caught = 0, made = 0;
        std::uint16_t ours = 0, theirs = 0, read = 0, most = 0;
    };

#ifdef HLDS_CHILD
    // Sent the game, a console stays in DS mode, which has no DSP (and has not
    // the speakers' mix it would need: dsiSpeakers): every call does nothing,
    // and none of the DSP's code is in its program.
    class DspAudio
    {
    public:
        static bool available() { return false; }
        bool start() { return false; }
        void stop() {}
        bool up() const { return false; }
        bool failed() const { return false; }
        void room(int) {}
        void frame() {}
        std::uint32_t dry() const { return 0; }
        int heard() const { return 0; }
        int heardMost() const { return 0; }
        std::uint32_t tickRate() const { return 0; }
        std::uint32_t clipped() const { return 0; }
        std::uint32_t slips() const { return 0; }
        DspFeedCounts feedCounts() const { return {}; }
    };
    inline DspAudio dspAudio;
#else
    class DspAudio
    {
    public:
        /// Whether there is a DSP to be had at all: a DSi, run with DSi
        /// rights, and a ROM built with the DSP program in it.
        static bool available();
        /// Load the program and see that it answers. After the sound hardware
        /// is on.
        bool start();
        /// Silence it and switch it off: the speakers go back to the
        /// ordinary channels alone.
        void stop();
        bool up() const { return up_; }
        /// It has gone wrong too often (or stopped answering) to be used
        /// again this session: the caller goes back to the DS's way.
        bool failed() const { return failed_ || (started_ && !up_); }

        /// The room from now on (the game's 0..28: HlDspRoom.hpp says how
        /// the DSP has it).
        void room(int room);

        /// Every pass of the main loop: asks how it is getting on, now and
        /// then. (It is fed by an interrupt: DspAudio.cpp.)
        void frame();

        /// For the overlay and the log: times a ring ran dry, in all.
        std::uint32_t dry() const { return dry_; }
        /// ... and the loudest sample the DSP was lately sent to echo (0 to
        /// 32767): that the sound is getting to it at all.
        int heard() const { return heard_; }
        /// ... the loudest of those, all told;
        int heardMost() const { return heardMost_; }
        /// ... and its pairs a second, measured as it started.
        std::uint32_t tickRate() const { return tickRate_; }
        /// ... samples it put out at the limit, all told;
        std::uint32_t clipped() const { return clipped_; }
        /// ... and times it found the send empty, or put its lag right.
        std::uint32_t slips() const { return slips_; }
        /// ... and the ARM9's side of it.
        DspFeedCounts feedCounts() const;

    private:
        // (The DSi's alone, in its memory: DspAudio.cpp.)
        bool startDsi();
        bool load();
        void powerOff();
        void roomDsi(int room);
        void frameDsi();
        bool command(std::uint16_t cmd, std::uint16_t a1, std::uint16_t a2, std::uint16_t &answer);
        void feedStart();
        void feedStop();
        void frameStatus();

        bool up_ = false;
        bool failed_ = false;
        bool started_ = false;
        std::uint16_t sendAt_ = 0, roomAt_ = 0, sendWriteAt_ = 0;
        std::uint32_t dry_ = 0, clipped_ = 0, slips_ = 0;
        int heard_ = 0, heardMost_ = 0;
        std::uint16_t tickAnswer_ = 0; ///< the DSP's tick, as its last answer gave it
        std::uint32_t tickRate_ = 0;
        int statusDue_ = 0;
        int room_ = -1; ///< the room it was last given (-1: none yet)
    };

    extern DspAudio dspAudio;
#endif
} // namespace hlrt
