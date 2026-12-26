// The loader's slots (shared/HlLoadSlots.hpp): all of them taken, a read that
// fails, one given up while it waits its turn, while it is made and once it
// is back, a map left with reads out, a slot used again; then the two sides
// on two threads, as on the console, with reads given up at random -- no
// answer lost or given twice, no file closed under its read or left open.

#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "HlLoadSlots.hpp"
#include "TestBspBuilder.hpp"

using namespace hldata;
using namespace hldstest;
using Answer = LoadSlots::Answer;

namespace
{
    /// libnds's queue, as far as the loader uses it.
    class Queue
    {
    public:
        bool post(int slot)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (slots_.size() >= LoadSlots::kSlots)
                return false;
            slots_.push_back(slot);
            some_.notify_one();
            return true;
        }
        bool tryFetch(int &slot)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (slots_.empty())
                return false;
            slot = slots_.front();
            slots_.pop_front();
            return true;
        }
        int fetch()
        {
            std::unique_lock<std::mutex> lock(mutex_);
            some_.wait(lock, [this] { return !slots_.empty(); });
            const int slot = slots_.front();
            slots_.pop_front();
            return slot;
        }

    private:
        std::mutex mutex_;
        std::condition_variable some_;
        std::deque<int> slots_;
    };

    void byHand()
    {
        LoadSlots slots;
        int files[8] = {}, to = 0;
        const auto ask = [&](int file) { return slots.ask({&files[file], &to, 8192}); };

        // All of them taken.
        int got[LoadSlots::kSlots];
        bool distinct = true;
        for (int i = 0; i < LoadSlots::kSlots; ++i)
        {
            got[i] = ask(i);
            for (int k = 0; k < i; ++k)
                distinct = distinct && got[k] != got[i];
            distinct = distinct && got[i] >= 0;
        }
        check(distinct && slots.out() == LoadSlots::kSlots, "each read asked for has a slot of its own");
        check(ask(4) == -1, "with all of them taken, none is given");

        // Read, and back; a slot is given again only once its answer is taken.
        const LoadSlots::Request *request = slots.begin(got[0]);
        check(request != nullptr && request->file == &files[0] && request->bytes == 8192, "the loader has what was asked");
        slots.end(got[0], true);
        check(slots.take(got[0]) == Answer::Pending, "not the frame's until its number is back");
        check(slots.back(got[0]) == nullptr && ask(4) == -1, "back, it is kept until its answer is taken");
        check(slots.take(got[0]) == Answer::Done && slots.out() == LoadSlots::kSlots - 1, "read");
        check(ask(4) == got[0], "and used again");

        // A read that fails.
        slots.begin(got[1]);
        slots.end(got[1], false);
        slots.back(got[1]);
        check(slots.take(got[1]) == Answer::Failed, "one that fails says so");

        // Given up while it waits its turn: not read, its file closed after.
        check(slots.cancel(got[2]) == nullptr, "given up in the queue, its file is not closed yet");
        check(slots.begin(got[2]) == nullptr, "and it is not read");
        slots.end(got[2], false);
        check(slots.back(got[2]) == &files[2] && slots.take(got[2]) == Answer::Pending, "back, its file is to be closed");

        // While it is made.
        check(slots.begin(got[3]) != nullptr && slots.cancel(got[3]) == nullptr, "nor under its read");
        check(slots.out() == 2, "what it reads into is still in use");
        slots.end(got[3], true);
        check(slots.back(got[3]) == &files[3] && slots.out() == 1, "closed when that is over");

        // Back already, its answer never looked at.
        slots.begin(got[0]);
        slots.end(got[0], true);
        slots.back(got[0]);
        check(slots.cancel(got[0]) == &files[4] && slots.out() == 0, "given up once back: closed at once");

        // A slot whose number could not be posted; and none keeps a mark of
        // the read before.
        const int again = ask(5);
        slots.unask(again);
        check(slots.out() == 0, "one not posted is free");
        for (int i = 0; i < LoadSlots::kSlots; ++i)
        {
            const int slot = ask(i);
            check(slots.begin(slot) != nullptr, "used again, it is not given up");
        }
    }

    void onTwoThreads()
    {
        constexpr int kReads = 20000;
        LoadSlots slots;
        Queue asked, over;
        // (Each read's file: how it stands. One is closed once, by the frame,
        // never while it is read.)
        struct File
        {
            bool reading = false, closed = false;
            std::uint32_t read = 0;
        };
        std::vector<File> files(kReads);
        std::vector<std::uint32_t> into(kReads);
        bool under = false, loaderUnder = false; // (each side its own)

        std::thread loader([&] {
            for (;;)
            {
                const int slot = asked.fetch();
                if (slot < 0)
                    return;
                const LoadSlots::Request *request = slots.begin(slot);
                bool ok = false;
                if (request != nullptr)
                {
                    auto *file = static_cast<File *>(request->file);
                    file->reading = true;
                    *static_cast<std::uint32_t *>(request->to) = request->bytes;
                    std::this_thread::yield();
                    loaderUnder = loaderUnder || file->closed;
                    file->reading = false;
                    ok = request->bytes % 7 != 0;
                }
                slots.end(slot, ok);
                if (!over.post(slot))
                    loaderUnder = true;
            }
        });

        std::uint32_t seed = 77;
        const auto dice = [&](std::uint32_t n) {
            seed = seed * 1664525u + 1013904223u;
            return (seed >> 16) % n;
        };
        const auto close = [&](void *file) {
            if (file == nullptr)
                return;
            auto *f = static_cast<File *>(file);
            under = under || f->reading || f->closed;
            f->closed = true;
        };
        int now[LoadSlots::kSlots];
        for (int &read : now)
            read = -1;
        int patience[LoadSlots::kSlots] = {}; // (looks until it is given up; -1: never)
        int next = 0, answers = 0, dropped = 0;
        bool right = true;
        const auto collect = [&] {
            int slot = 0;
            while (over.tryFetch(slot))
                close(slots.back(slot));
        };
        while (next < kReads || answers + dropped < kReads)
        {
            collect();
            for (int slot = 0; slot < LoadSlots::kSlots; ++slot)
            {
                const int read = now[slot];
                if (read < 0)
                    continue;
                if (patience[slot] >= 0 && patience[slot]-- == 0)
                {
                    now[slot] = -1;
                    ++dropped;
                    close(slots.cancel(slot));
                    continue;
                }
                const Answer answer = slots.take(slot);
                if (answer == Answer::Pending)
                    continue;
                now[slot] = -1;
                ++answers;
                const std::uint32_t bytes = static_cast<std::uint32_t>(read) + 1;
                right = right && into[read] == bytes && (answer == Answer::Done) == (bytes % 7 != 0);
                close(&files[read]);
            }
            if (next < kReads)
            {
                const int slot = slots.ask({&files[next], &into[next], static_cast<std::uint32_t>(next) + 1});
                if (slot >= 0)
                {
                    if (!asked.post(slot))
                        under = true;
                    now[slot] = next++;
                    patience[slot] = dice(3) == 0 ? static_cast<int>(dice(4)) : -1;
                }
            }
            else
                std::this_thread::yield();
        }
        while (slots.out() != 0)
        {
            collect();
            std::this_thread::yield();
        }
        // (No slot has this number: the thread's word to stop.)
        while (!asked.post(-1))
            std::this_thread::yield();
        loader.join();
        bool closed = true;
        for (const File &file : files)
            closed = closed && file.closed;
        check(right, "each answer is its own read's");
        check(!under && !loaderUnder, "no file is closed under its read, or twice, and every number goes back");
        check(closed, "none is left open");
        check(answers >= kReads / 2 && dropped > 0, "reads both answered and given up");
        std::printf("%d reads: %d answered, %d given up\n", kReads, answers, dropped);
    }
} // namespace

int main()
{
    byHand();
    onTwoThreads();
    if (g_failures == 0)
        std::printf("test_loadslots: ok\n");
    return g_failures == 0 ? 0 : 1;
}
