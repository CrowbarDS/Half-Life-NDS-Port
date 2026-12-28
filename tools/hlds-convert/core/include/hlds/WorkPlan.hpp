#pragma once

// How much of the computer a conversion takes: worked out from what the
// computer is, and from the memory it has free as the run goes on. What is
// made is the same whatever the plan; only the time it takes differs.
//
// Two things make an older computer unusable while it converts: every thread
// of a small processor kept busy, and more maps at once than its memory holds
// (it then swaps, and everything stands still). A map takes 200 to 300 MB as a
// rule, and a few take near 1 GB (ba_yard4), which is not known beforehand.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace hlds
{
    struct Computer
    {
        unsigned threads = 1;         ///< the processor's
        std::uint64_t memory = 0;     ///< bytes, in all (0: not known)
        std::uint64_t freeMemory = 0; ///< ... and to be had without swapping (0: not known)
    };
    /// The one this runs on, as it is now.
    Computer thisComputer();
    /// "4 threads, 7.7 GB of memory, 3.1 GB free".
    std::string describe(const Computer &computer);

    /// The threads a conversion keeps busy unless told how many: all but one
    /// of the processor's, which is left for whatever else is being done; a
    /// processor of one or two gives all it has (at a low priority: below).
    unsigned automaticThreads(unsigned threads);

    struct WorkPlan
    {
        unsigned threads = 1; ///< kept busy in all
        unsigned maps = 1;    ///< converted at once, at the most
        unsigned each = 1;    ///< the threads each of those has
    };
    /// For `maps` maps to convert, with `asked` threads (0: automatic).
    WorkPlan planWork(const Computer &computer, int asked, std::size_t maps);
    /// "3 threads kept busy, up to 2 maps at once".
    std::string describe(const WorkPlan &plan);

    /// About how long `maps` maps take with it, on a processor of these years:
    /// an older one may take twice that. (Measured: a map has 130 s of work
    /// for one thread, and takes 90 however many it has, as its steps follow
    /// one another: several at once is what saves time.)
    unsigned roughMinutes(const WorkPlan &plan, std::size_t maps);

    /// The threads one map's own work may use where it spreads over several
    /// (its lines of sight): all the plan's if it is converted alone. 0:
    /// automatic, as it is until this is called. For the whole process.
    void setMapThreads(unsigned threads);
    unsigned mapThreads();

    /// The maps' turns. Whoever would convert another waits, while any is
    /// being converted, until there is memory for one more: a first map never
    /// waits, so that the run always ends.
    class MapTurns
    {
    public:
        using Clock = std::chrono::steady_clock;
        /// What must be free for one more to begin...
        static constexpr std::uint64_t kRoom = 1024ull * 1024 * 1024;
        /// ... and for each begun so short a time ago, which has not taken
        /// what it will yet.
        static constexpr std::chrono::seconds kGrows{15};

        /// `freeMemory`, `now`: the computer's, but in a test.
        explicit MapTurns(std::function<std::uint64_t()> freeMemory = {}, std::function<Clock::time_point()> now = {});

        /// Whether another may begin now.
        bool room();
        /// Wait for it, and begin. False: `stop` was asked for meanwhile.
        bool begin(const std::atomic<bool> *stop);
        void end();

    private:
        bool roomLocked();
        std::function<std::uint64_t()> free_;
        std::function<Clock::time_point()> now_;
        std::mutex mutex_;
        std::condition_variable changed_;
        unsigned running_ = 0;
        Clock::time_point begun_[64] = {}; ///< when each of the last began
        unsigned count_ = 0;
    };

    /// This program gives way to any other that wants the processor, and so
    /// do those it starts. To be called before it starts a thread.
    void lowerPriority();
} // namespace hlds
