#include "hlds/WorkPlan.hpp"

#include <algorithm>
#include <iterator>
#include <thread>
#include <utility>

#include "hlds/SystemMemory.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/resource.h>
#endif

namespace hlds
{
    namespace
    {
        constexpr std::uint64_t kMB = 1024 * 1024;
        /// What a map is reckoned to take when the run is planned: between
        /// most maps' 300 MB and the largest's 1 GB. (MapTurns looks again
        /// before each.)
        constexpr std::uint64_t kMapBytes = 600 * kMB;
        /// No more maps at once whatever the computer is. (Fewer in a 32-bit
        /// program, which has 2 GB in all on a 32-bit Windows.)
        constexpr unsigned kMostMaps = sizeof(void *) < 8 ? 3u : 6u;

        std::atomic<unsigned> threadsOfOne{0};
    } // namespace

    Computer thisComputer()
    {
        Computer computer;
        computer.threads = std::max(1u, std::thread::hardware_concurrency());
        computer.memory = totalMemoryBytes();
        computer.freeMemory = freeMemoryBytes();
        return computer;
    }

    std::string describe(const Computer &computer)
    {
        std::string out = std::to_string(computer.threads) + (computer.threads == 1 ? " thread" : " threads");
        const auto gigabytes = [](std::uint64_t bytes)
        {
            // (In tenths, by integers: the same with any locale.)
            const std::uint64_t tenths = (bytes * 10 + 512 * kMB) / (1024 * kMB);
            return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " GB";
        };
        if (computer.memory != 0)
            out += ", " + gigabytes(computer.memory) + " of memory";
        if (computer.freeMemory != 0)
            out += ", " + gigabytes(computer.freeMemory) + " free";
        return out;
    }

    unsigned automaticThreads(unsigned threads)
    {
        return threads <= 2 ? std::max(1u, threads) : threads - 1;
    }

    WorkPlan planWork(const Computer &computer, int asked, std::size_t maps)
    {
        WorkPlan plan;
        plan.threads = asked > 0 ? static_cast<unsigned>(asked) : automaticThreads(computer.threads);
        plan.maps = std::min(plan.threads, kMostMaps);
        if (computer.freeMemory != 0)
            plan.maps = static_cast<unsigned>(std::min<std::uint64_t>(plan.maps, computer.freeMemory / kMapBytes));
        plan.maps = std::max(1u, static_cast<unsigned>(std::min<std::size_t>(plan.maps, maps)));
        plan.each = std::max(1u, plan.threads / plan.maps);
        return plan;
    }

    std::string describe(const WorkPlan &plan)
    {
        return std::to_string(plan.threads) + (plan.threads == 1 ? " thread" : " threads") + " kept busy, " +
               (plan.maps == 1 ? "one map at a time" : "up to " + std::to_string(plan.maps) + " maps at once");
    }

    unsigned roughMinutes(const WorkPlan &plan, std::size_t maps)
    {
        const std::uint64_t work = 130ull * maps / std::max(1u, plan.threads);
        const std::uint64_t steps = 90ull * maps / std::max(1u, plan.maps);
        return static_cast<unsigned>((std::max(work, steps) + 59) / 60);
    }

    void setMapThreads(unsigned threads) { threadsOfOne.store(threads); }

    unsigned mapThreads()
    {
        const unsigned set = threadsOfOne.load();
        return set != 0 ? set : automaticThreads(std::thread::hardware_concurrency());
    }

    MapTurns::MapTurns(std::function<std::uint64_t()> freeMemory, std::function<Clock::time_point()> now)
        : free_(freeMemory ? std::move(freeMemory) : freeMemoryBytes), now_(now ? std::move(now) : Clock::now)
    {
    }

    bool MapTurns::roomLocked()
    {
        if (running_ == 0)
            return true;
        const std::uint64_t free = free_();
        if (free == 0)
            return true; // (not known: as planned)
        const Clock::time_point now = now_();
        std::uint64_t wanted = kRoom;
        const unsigned kept = std::min<unsigned>(count_, static_cast<unsigned>(std::size(begun_)));
        for (unsigned n = 0; n < kept; ++n)
            wanted += now - begun_[n] < kGrows ? kRoom : 0;
        return free >= wanted;
    }

    bool MapTurns::room()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return roomLocked();
    }

    bool MapTurns::begin(const std::atomic<bool> *stop)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!roomLocked())
        {
            if (stop != nullptr && stop->load())
                return false;
            changed_.wait_for(lock, std::chrono::milliseconds(250));
        }
        ++running_;
        begun_[count_++ % std::size(begun_)] = now_();
        return true;
    }

    void MapTurns::end()
    {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            --running_;
        }
        changed_.notify_all();
    }

    void lowerPriority()
    {
#if defined(_WIN32)
        SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
#else
        // (Already lower, by whoever started it: left so.)
        constexpr int kLower = 10;
        if (getpriority(PRIO_PROCESS, 0) < kLower)
            (void)setpriority(PRIO_PROCESS, 0, kLower);
#endif
    }
} // namespace hlds
