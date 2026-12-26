// The loader's thread (CardLoader.hpp; the slots, shared/HlLoadSlots.hpp).

#ifndef HLDS_CHILD

#include "data/CardLoader.hpp"

#include <cstdlib>

#include <nds.h>
#include <nds/cothread.h>

#include "Global.hpp"
#include "Guard.hpp"
#include "ThreadMake.hpp"
#include "platform/CardWait.hpp"

namespace hlrt
{
    CardLoader cardLoader;

    namespace
    {
        // Under the frame, which it never cuts into, and level with the
        // think worker: a thread in the card holds the lock on it, and under
        // the worker it would keep it until the worker had nothing left to
        // do -- so not with the save thread either (Think.cpp, SaveGame.cpp).
        // It costs the worker little: it nearly always waits for the card.
        constexpr int kLoaderPriority = -1;
        // (Its first words are a pattern the guard looks at every frame.)
        constexpr std::size_t kStackBytes = 6 * 1024;
        std::uint32_t *stack = nullptr;
        constexpr std::uint32_t kGuardWords = 16;
        constexpr std::uint32_t kGuardMark = 0x4C4F4144u; // "LOAD"
#ifdef HLDS_PROFILE
        constexpr std::uint32_t kStackPaint = 0x7E1A5B3Du;
#endif
        // The slots' numbers: asked for, and back.
        comq_t asked = 0, over = 0;
        // As long as a save is waited for (SaveGame.cpp): past it the loader
        // is stuck in the card, and the crash screen says so.
        constexpr std::uint32_t kStuckMicros = 60000000;
    } // namespace

    HL_TWL_CODE void CardLoader::start()
    {
        if (up_ || stack != nullptr || !isDSiMode() || !global.hasFat || global.cardOnArm9())
            return;
        stack = static_cast<std::uint32_t *>(std::malloc(kStackBytes));
        if (stack == nullptr)
            return;
#ifdef HLDS_PROFILE
        for (std::size_t i = 0; i < kStackBytes / 4; ++i)
            stack[i] = kStackPaint;
#endif
        for (std::uint32_t i = 0; i < kGuardWords; ++i)
            stack[i] = kGuardMark ^ i;
        if (comq_init(&asked, hldata::LoadSlots::kSlots) != COTHREAD_OK ||
            comq_init(&over, hldata::LoadSlots::kSlots) != COTHREAD_OK)
            return;
        up_ = threadMake(work, this, stack, kStackBytes, kLoaderPriority) >= 0;
    }

    HL_TWL_CODE bool CardLoader::read(std::FILE *file, void *to, std::uint32_t bytes)
    {
        if (std::fread(to, 1, bytes, file) != bytes)
            return false;
        DC_FlushRange(to, bytes);
        return true;
    }

    HL_TWL_CODE int CardLoader::work(void *self)
    {
        CardLoader &loader = *static_cast<CardLoader *>(self);
        for (;;)
        {
            std::uintptr_t slot = 0;
            if (comq_fetch(&asked, &slot) != COTHREAD_OK)
                continue;
            const hldata::LoadSlots::Request *const request = loader.slots_.begin(static_cast<int>(slot));
            bool ok = false;
            if (request != nullptr)
            {
                loader.reading_ = true;
#ifdef HLDS_CARD_TEST
                cardtest::loaderBegins();
#endif
                ok = read(static_cast<std::FILE *>(request->file), request->to, request->bytes);
#ifdef HLDS_CARD_TEST
                cardtest::loaderEnds();
#endif
                loader.reading_ = false;
            }
            loader.slots_.end(static_cast<int>(slot), ok);
            comq_post(&over, slot); // (there is room: as many as there are slots)
        }
        return 0;
    }

    HL_TWL_CODE int CardLoader::ask(std::FILE *file, void *to, std::uint32_t bytes)
    {
        if (!up_)
            return -1;
        const int slot = slots_.ask({file, to, bytes});
        if (slot >= 0 && comq_try_post(&asked, static_cast<std::uintptr_t>(slot)) != COTHREAD_OK)
        {
            slots_.unask(slot);
            return -1;
        }
        return slot;
    }

    HL_TWL_CODE void CardLoader::collect()
    {
        std::uintptr_t slot = 0;
        while (comq_try_fetch(&over, &slot) == COTHREAD_OK)
        {
            if (void *const file = slots_.back(static_cast<int>(slot)))
                std::fclose(static_cast<std::FILE *>(file));
        }
    }

    HL_TWL_CODE CardLoader::Answer CardLoader::take(int read)
    {
        collect();
        return slots_.take(read);
    }

    HL_TWL_CODE void CardLoader::cancel(int read)
    {
        if (void *const file = slots_.cancel(read))
            std::fclose(static_cast<std::FILE *>(file));
    }

    HL_TWL_CODE bool CardLoader::idle()
    {
        collect();
        return slots_.out() == 0;
    }

    HL_TWL_CODE void CardLoader::waitIdle()
    {
        while (!idle())
        {
            std::uintptr_t slot = 0;
            if (comq_fetch_timeout(&over, &slot, kStuckMicros) != COTHREAD_OK)
                guard::crash("Loader stuck", static_cast<std::uint32_t>(slots_.out()), reading_);
            if (void *const file = slots_.back(static_cast<int>(slot)))
                std::fclose(static_cast<std::FILE *>(file));
        }
    }

    HL_TWL_CODE const void *CardLoader::stackBroken() const
    {
        for (std::uint32_t i = 0; i < kGuardWords; ++i)
        {
            if (stack[i] != (kGuardMark ^ i))
                return stack;
        }
        return nullptr;
    }

    HL_TWL_CODE std::uint32_t CardLoader::stackUsed() const
    {
#ifdef HLDS_PROFILE
        std::size_t untouched = kGuardWords;
        while (untouched < kStackBytes / 4 && stack[untouched] == kStackPaint)
            ++untouched;
        return static_cast<std::uint32_t>(kStackBytes - untouched * 4);
#else
        return 0;
#endif
    }
} // namespace hlrt

#endif
