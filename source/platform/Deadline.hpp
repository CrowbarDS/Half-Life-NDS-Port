#pragma once

// A time limit on a wait for something no lock can be waited on for: the
// ARM7, the DSP. By libnds's system counter (timer 3, a 64th of the bus
// clock), so the same on a DS and a DSi at either speed -- not a count of
// turns round a loop, which a DSi's faster ARM9 goes round twice as often.

#include <cstdint>

#include <nds/system_counter.h>

namespace hlrt
{
    class Deadline
    {
    public:
        explicit Deadline(std::uint32_t micros)
            : at_(systemCounterGetTicks() + systemCounterUsecsToTicks(micros))
        {
        }
        bool passed() const { return systemCounterGetTicks() >= at_; }

    private:
        std::uint64_t at_;
    };
} // namespace hlrt
