#pragma once

#include <cstddef>
#include <cstdint>

#include <nds/cothread.h>

namespace hlrt
{
    /// A thread on a stack of its own, its registers kept in DTCM, where
    /// putting them away and back at each switch costs no main-RAM bus
    /// cycles; in main RAM when DTCM has no room left for them. Negative: no
    /// thread.
    inline cothread_t threadMake(cothread_entrypoint_t entry, void *arg, void *stack, std::size_t bytes,
                                 std::int8_t priority)
    {
        const cothread_t thread =
            cothread_create_priority_manual(entry, arg, stack, bytes, priority, COTHREAD_CONTEXT_IN_DTCM);
        return thread >= 0 ? thread : cothread_create_priority_manual(entry, arg, stack, bytes, priority, 0);
    }
} // namespace hlrt
