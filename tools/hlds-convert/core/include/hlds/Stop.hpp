#pragma once

// A cook asked to stop (Converter's cancel), seen from anywhere in the core:
// the long loops of a map's cook -- its lighting, the views it is measured
// from, its models -- look at it as they go and give up, and the Converter
// throws away what they leave half done. (The stop of the cook in progress:
// one for the program, which cooks for one run at a time.)

#include <atomic>

namespace hlds
{
    /// The flag of the cook in progress; null when there is none to stop.
    inline std::atomic<const std::atomic<bool> *> &stopFlag()
    {
        static std::atomic<const std::atomic<bool> *> flag{nullptr};
        return flag;
    }

    /// Whether the cook in progress has been asked to stop.
    inline bool stopAsked()
    {
        const std::atomic<bool> *flag = stopFlag().load(std::memory_order_acquire);
        return flag != nullptr && flag->load(std::memory_order_relaxed);
    }
}
