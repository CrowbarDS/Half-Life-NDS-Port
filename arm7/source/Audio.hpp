#pragma once

// The game's sound on the ARM7 (Audio.cpp).

#include <cstdint>

namespace hlaudio
{
    /// The block timer and the handler that is told where the shared block
    /// is (the ARM9 sends its address once: FIFO_USER_01).
    void install();
    /// Waits for the next block (2 ms) and does it: the ARM9's commands, the
    /// sounds that ended, the music, the counters.
    void waitAndRun();
    /// (Diagnostic) what the ARM7 is about to do, for the ARM9 to see if it
    /// never comes back (HlAudioLink.hpp, where).
    void mark(unsigned what);
    unsigned marked();
    /// (Diagnostic) the stacks' depths, for the ARM9 to log.
    void stacks(std::uint32_t used, std::uint32_t irqUsed, std::uint32_t wifiUsed);
    /// The player asks to leave: the ARM9 told (HlAudioLink.hpp's
    /// leaveAsked), which leaves from its own loop. False if it cannot be
    /// told (no shared block yet).
    bool askLeave();
    /// Blocks done since askLeave (0 before it): the ARM9 has not answered
    /// if this grows on (its Shutdown stops the blocks).
    std::uint32_t blocksSinceAsked();
} // namespace hlaudio
