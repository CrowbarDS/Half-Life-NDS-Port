#pragma once

// What is asked of the loader, a thread that reads the card so that the
// frame's need not wait for it (source/data/CardLoader.cpp, a DSi's): a few
// fixed slots, each one read into memory that whoever asks keeps.
//
// Two sides, and two queues between them that carry a slot's number, one
// each way. A slot is the frame's until its number is posted, the loader's
// until its number is posted back, and the frame's again: neither side looks
// at what the other may be writing. A queue holds as many numbers as there
// are slots, so posting one back never waits.
//
// A read no longer wanted is not waited for: the frame marks the slot, and
// has it back when the loader is done with it -- until then what it reads
// into is not to be used for anything else (out(), for that). The file goes
// with it, to be closed once it is back: never under the read.
//
// Std-only, for the host tests.

#include <atomic>
#include <cstdint>

namespace hldata
{
    class LoadSlots
    {
    public:
        static constexpr int kSlots = 4;

        struct Request
        {
            void *file = nullptr; ///< stood where the read begins; the loader's until it is back
            void *to = nullptr;
            std::uint32_t bytes = 0;
        };
        enum class Answer : std::uint8_t
        {
            Pending,
            Done,
            Failed, ///< not all of it was read: nothing is to be made of what was
        };

        // The frame's side.

        /// A slot for `request`, whose number is then to be posted; -1: all
        /// of them are taken.
        int ask(const Request &request)
        {
            for (int i = 0; i < kSlots; ++i)
            {
                Slot &slot = slots_[i];
                if (slot.hold != Hold::Free)
                    continue;
                slot = Slot();
                slot.request = request;
                slot.hold = Hold::Out;
                return i;
            }
            return -1;
        }
        /// ask()'s slot whose number could not be posted.
        void unask(int i) { slots_[i] = Slot(); }

        /// The loader has posted slot `i` back. The file to be closed, if
        /// the read was given up meanwhile (the slot is free then).
        void *back(int i)
        {
            Slot &slot = slots_[i];
            slot.hold = Hold::Back;
            return slot.dropped ? drop(slot) : nullptr;
        }

        /// How ask()'s slot stands; the slot is free again once it is not
        /// Pending.
        Answer take(int i)
        {
            Slot &slot = slots_[i];
            if (slot.hold != Hold::Back)
                return Answer::Pending;
            const Answer answer = slot.ok ? Answer::Done : Answer::Failed;
            slot = Slot();
            return answer;
        }

        /// A read given up, and its file with it: the file to be closed now,
        /// or nullptr -- back() gives it later.
        void *cancel(int i)
        {
            Slot &slot = slots_[i];
            std::atomic_ref<bool>(slot.dropped).store(true, std::memory_order_relaxed);
            return slot.hold == Hold::Back ? drop(slot) : nullptr;
        }

        /// How many the loader has, given up or not.
        int out() const
        {
            int n = 0;
            for (const Slot &slot : slots_)
                n += slot.hold == Hold::Out;
            return n;
        }

        // The loader's, of a slot whose number it was given.

        /// What to read; nullptr: given up before it was begun.
        const Request *begin(int i)
        {
            Slot &slot = slots_[i];
            return std::atomic_ref<bool>(slot.dropped).load(std::memory_order_relaxed) ? nullptr : &slot.request;
        }
        /// The slot's number is to be posted back after this.
        void end(int i, bool ok) { slots_[i].ok = ok; }

    private:
        enum class Hold : std::uint8_t
        {
            Free,
            Out,
            Back,
        };
        struct Slot
        {
            Request request;
            Hold hold = Hold::Free; ///< the frame's alone
            /// Set by the frame, looked at by the loader as it begins (the
            /// one thing both may touch at once): seen late, the read is made
            /// for nothing, no more.
            bool dropped = false;
            bool ok = false; ///< the loader's, until it is back
        };
        void *drop(Slot &slot)
        {
            void *const file = slot.request.file;
            slot = Slot();
            return file;
        }
        Slot slots_[kSlots];
    };
} // namespace hldata
