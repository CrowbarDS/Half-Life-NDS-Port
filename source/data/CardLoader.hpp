#pragma once

// A thread that reads the card, for what is wanted a little later than now:
// the frame asks, goes on, and finds it read some frames after. A DSi's,
// where the card's work is not the ARM9's: while the ARM7 reads, the frame
// goes on. (With the driver on the ARM9, and on a DS, a thread's read stops
// the frame as its own would; the Download Play child has no card.)
//
// It reads and nothing else: no heap, no video memory, no Nitro Engine, no
// divider or root unit, nothing of the world. Files are opened and closed by
// the frame, and are the loader's from ask() until the answer is taken.

#include <cstdint>
#include <cstdio>

#include "HlLoadSlots.hpp"

namespace hlrt
{
    class CardLoader
    {
    public:
        using Answer = hldata::LoadSlots::Answer;

        /// Made once, before play (its stack and queues are the heap's, and
        /// kept). Without it, who would ask reads for itself. Called, as all
        /// below but settle() and the stack's, in DSi mode only.
        void start();
        bool up() const { return up_; }

        /// `bytes` (kCardPiece at most) of `file`, from where it stands, to
        /// `to`: the read's number, or -1, not now.
        int ask(std::FILE *file, void *to, std::uint32_t bytes);
        /// How it stands: once not Pending, the number is no longer good.
        Answer take(int read);
        /// Not wanted any more, and `file` to be closed when it is over: not
        /// waited for (idle() tells when nothing is being read into).
        void cancel(int read);
        /// Nothing asked for that is not back.
        bool idle();
        /// It is in the card now: what the frame reads there would wait.
        bool reading() const { return reading_; }
        /// Waited for until idle: before the console sleeps, the game is
        /// left, a map's own reads begin. (The answers are kept.)
        void settle()
        {
            if (up_)
                waitIdle();
        }

        /// The read itself, whoever makes it: all of it, and out of the
        /// cache for the ARM7.
        static bool read(std::FILE *file, void *to, std::uint32_t bytes);

        const void *stackOverflowed() const { return up_ ? stackBroken() : nullptr; }
        std::uint32_t stackPeak() const { return up_ ? stackUsed() : 0; }

    private:
        // (All of the thread's code is a DSi's, and not there on a DS: what a
        // DS calls too asks up() first, here.)
        void waitIdle();
        const void *stackBroken() const;
        std::uint32_t stackUsed() const;
        void collect();
        static int work(void *self);
        hldata::LoadSlots slots_;
        bool up_ = false;
        volatile bool reading_ = false; ///< (set by its thread, looked at by the frame's)
    };

    extern CardLoader cardLoader;
} // namespace hlrt
