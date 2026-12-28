#pragma once

// The computer's memory, and how much of it is free for the converter to
// take: to cook no more maps at once than there is room for (WorkPlan.hpp).

#include <cstdint>

namespace hlds
{
    /// Bytes of memory free to be taken now (what the system would give
    /// without swapping); 0 if it cannot say.
    std::uint64_t freeMemoryBytes();
    /// Bytes of memory the computer has in all; 0 if it cannot say.
    std::uint64_t totalMemoryBytes();
} // namespace hlds
