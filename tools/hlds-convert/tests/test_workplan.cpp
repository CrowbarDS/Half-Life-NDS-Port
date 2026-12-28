// How much of the computer a conversion takes (hlds/WorkPlan.hpp): the
// threads and maps at once for computers of several sizes, and the maps'
// turns as the memory free comes and goes (a made-up memory and clock).

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>

#include "TestBspBuilder.hpp"
#include "hlds/SystemMemory.hpp"
#include "hlds/WorkPlan.hpp"

using namespace hlds;
using namespace hldstest;

#define CHECK(what) check((what), #what)

namespace
{
    constexpr std::uint64_t kGB = 1024ull * 1024 * 1024;

    Computer computerOf(unsigned threads, std::uint64_t memory, std::uint64_t free)
    {
        Computer computer;
        computer.threads = threads;
        computer.memory = memory;
        computer.freeMemory = free;
        return computer;
    }

    void testThreads()
    {
        std::printf("-- the threads left to themselves\n");
        CHECK(automaticThreads(0) == 1);
        CHECK(automaticThreads(1) == 1);
        CHECK(automaticThreads(2) == 2);
        CHECK(automaticThreads(4) == 3);
        CHECK(automaticThreads(16) == 15);
    }

    void testPlans()
    {
        std::printf("-- the plan for a computer\n");
        // An old one: two threads, 4 GB with 1.5 free.
        WorkPlan plan = planWork(computerOf(2, 4 * kGB, kGB * 3 / 2), 0, 90);
        CHECK(plan.threads == 2 && plan.maps == 2 && plan.each == 1);
        // ... with hardly any memory free: one map at a time, with both.
        plan = planWork(computerOf(2, 2 * kGB, kGB / 4), 0, 90);
        CHECK(plan.threads == 2 && plan.maps == 1 && plan.each == 2);
        // Four threads and plenty of memory: one is left alone.
        plan = planWork(computerOf(4, 8 * kGB, 5 * kGB), 0, 90);
        CHECK(plan.threads == 3 && plan.maps == 3 && plan.each == 1);
        // A large one: as many maps as there may be, all the threads shared.
        const unsigned most = sizeof(void *) < 8 ? 3u : 6u;
        plan = planWork(computerOf(16, 32 * kGB, 20 * kGB), 0, 90);
        CHECK(plan.threads == 15 && plan.maps == most && plan.each == 15 / most);
        // One map: all of them are its own.
        plan = planWork(computerOf(16, 32 * kGB, 20 * kGB), 0, 1);
        CHECK(plan.maps == 1 && plan.each == 15);
        // Told how many: that many, but still no more maps than fit.
        plan = planWork(computerOf(16, 32 * kGB, 20 * kGB), 4, 90);
        CHECK(plan.threads == 4 && plan.each == 4 / plan.maps);
        plan = planWork(computerOf(8, 4 * kGB, kGB), 8, 90);
        CHECK(plan.threads == 8 && plan.maps == 1 && plan.each == 8);
        // The memory not known, and no map at all.
        plan = planWork(computerOf(4, 0, 0), 0, 90);
        CHECK(plan.maps == 3);
        plan = planWork(computerOf(4, 0, 0), 0, 0);
        CHECK(plan.maps == 1 && plan.each == 3);

        setMapThreads(5);
        CHECK(mapThreads() == 5);
        setMapThreads(0);
        CHECK(mapThreads() >= 1);
    }

    void testTime()
    {
        std::printf("-- how long, about\n");
        const auto minutes = [](unsigned threads, std::uint64_t free, std::size_t maps)
        {
            return roughMinutes(planWork(computerOf(threads, 32 * kGB, free), 0, maps), maps);
        };
        CHECK(minutes(16, 20 * kGB, 0) == 0);
        CHECK(minutes(16, 20 * kGB, 1) == 2);
        // A whole game: under an hour on a large one, more on a small one,
        // and more still if its memory holds one map at a time.
        const unsigned large = minutes(16, 20 * kGB, 96), small = minutes(4, 5 * kGB, 96), tight = minutes(4, kGB / 2, 96);
        CHECK(large >= 20 && large < 60);
        CHECK(small > large && small < 120);
        CHECK(tight > small);
    }

    void testWords()
    {
        std::printf("-- and in words\n");
        CHECK(describe(computerOf(4, 8 * kGB, 3 * kGB + kGB / 4)) == "4 threads, 8.0 GB of memory, 3.3 GB free");
        CHECK(describe(computerOf(1, 0, 0)) == "1 thread");
        WorkPlan plan;
        CHECK(describe(plan) == "1 thread kept busy, one map at a time");
        plan.threads = 7;
        plan.maps = 6;
        CHECK(describe(plan) == "7 threads kept busy, up to 6 maps at once");
    }

    void testTurns()
    {
        std::printf("-- a map's turn\n");
        std::atomic<std::uint64_t> free{kGB / 8};
        std::atomic<int> seconds{100};
        MapTurns turns([&] { return free.load(); },
                       [&] { return MapTurns::Clock::time_point(std::chrono::seconds(seconds.load())); });
        // The first never waits, however little is free.
        CHECK(turns.room());
        CHECK(turns.begin(nullptr));
        CHECK(!turns.room());
        // A second: 1 GB for itself, and 1 for the first, which has not grown.
        free = 2 * kGB - 1;
        CHECK(!turns.room());
        free = 2 * kGB;
        CHECK(turns.room());
        // ... which it has, some time later.
        free = kGB;
        CHECK(!turns.room());
        seconds = 100 + static_cast<int>(MapTurns::kGrows.count());
        CHECK(turns.room());
        CHECK(turns.begin(nullptr));
        CHECK(!turns.room());

        // Stopped while it waits: it has no turn.
        std::atomic<bool> stop{true};
        CHECK(!turns.begin(&stop));

        // One that waits begins as soon as the others have ended.
        free = 0 + kGB / 8;
        std::atomic<bool> begun{false};
        std::thread waiting([&]
                            { begun = turns.begin(nullptr); });
        turns.end();
        CHECK(!turns.room());
        turns.end();
        waiting.join();
        CHECK(begun.load());
        turns.end();

        // Memory that can't be told holds nobody back.
        free = 0;
        CHECK(turns.begin(nullptr));
        CHECK(turns.begin(nullptr));
        turns.end();
        turns.end();
    }

    void testThisOne()
    {
        const Computer computer = thisComputer();
        std::printf("-- this computer: %s\n", describe(computer).c_str());
        CHECK(computer.threads >= 1);
        CHECK(computer.memory == 0 || computer.freeMemory <= computer.memory);
#if defined(__linux__) || defined(_WIN32) || defined(__APPLE__)
        CHECK(computer.memory >= 256ull * 1024 * 1024);
#endif
        lowerPriority();
        lowerPriority(); // (twice is as once)
    }
} // namespace

int main()
{
    testThreads();
    testPlans();
    testTime();
    testWords();
    testTurns();
    testThisOne();
    if (g_failures == 0)
        std::printf("test_workplan: ok\n");
    return g_failures == 0 ? 0 : 1;
}
