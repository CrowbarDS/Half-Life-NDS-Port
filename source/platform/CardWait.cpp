// The card's lock, waited on. A thread in one of FatFs's calls holds it: the
// save thread (game/SaveGame.cpp) writing while the frame reads, or the other
// way about. libnds gives up on it after a second, and the call then fails as
// if the card had: a save lost, a halt over an overlay not read, music cut
// off, NitroFS reading from where it was last (it does not look at its seek).
// A slow card is a second in one call: a DSpico takes 200 ms a write, and
// closing a file is five. So the lock is asked for again (build.py wraps
// libnds's function), as long as the frame waits for a save before it calls
// it stuck. (The child's waits by itself: NoCard.cpp.)

#ifndef HLDS_CHILD

#include "platform/CardWait.hpp"

#ifdef HLDS_CARD_TEST
#include <cstdio>
#include <nds.h>

#include "Global.hpp"
#include "game/SaveGame.hpp"
#endif

namespace
{
    constexpr int kCardWaitSeconds = 60;
}

extern "C" int __real_libnds_ff_mutex_take(int volume);
extern "C" int __wrap_libnds_ff_mutex_take(int volume)
{
    for (int second = 0; second < kCardWaitSeconds; ++second)
    {
        if (__real_libnds_ff_mutex_take(volume) != 0)
            return 1;
#ifdef HLDS_CARD_TEST
        ++hlrt::cardtest::timeouts;
#if HLDS_CARD_TEST == 2
        return 0; // (as libnds alone: what goes wrong without this file)
#endif
#endif
    }
    return 0;
}

#ifdef HLDS_CARD_TEST
namespace hlrt::cardtest
{
    int timeouts = 0;
    int failReads = 0;
    int loaderFails = 0;
    namespace
    {
        cothread_t loaderThread = -1;
        char lines[1024];
        int used = 0;
    }
    void say(const char *what, int a, int b)
    {
        const int room = static_cast<int>(sizeof(lines)) - used;
        const int n = std::snprintf(lines + used, room, "%lu %s %d %d, timeouts %d\n",
                                    static_cast<unsigned long>(Global::vblanks()), what, a, b, timeouts);
        used += n < room ? n : 0;
    }
    void loaderBegins()
    {
        static int count = 0;
        loaderThread = cothread_get_current();
        for (int blanks = ++count % 4 == 0 ? 60 : 0; blanks > 0; --blanks)
            cothread_yield_irq(IRQ_VBLANK);
    }
    void loaderEnds() { loaderFails = 0; }
    bool failsNow()
    {
        if (cothread_get_current() == loaderThread)
            return loaderFails > 0 && loaderFails-- > 0;
        // (The save thread's go through: the two wait for one another here.)
        return failReads > 0 && !SaveGame::cardInUse() && failReads-- > 0;
    }
    void write()
    {
        if (used == 0 || SaveGame::cardInUse())
            return;
        if (std::FILE *file = std::fopen(global.dataPath("cardtest.txt").c_str(), "a"))
        {
            std::fwrite(lines, 1, used, file);
            std::fclose(file);
            used = 0;
        }
    }
}
// (The music's reads that fail, as a bad sector's would: one at the track's
// 40th block, and all of them from its 200th on.)
extern "C" int __real_libnds_disk_read(unsigned char drive, unsigned char *to, unsigned long sector, unsigned int count);
extern "C" int __wrap_libnds_disk_read(unsigned char drive, unsigned char *to, unsigned long sector, unsigned int count)
{
    if (hlrt::cardtest::failsNow())
        return 1; // (RES_ERROR)
    return __real_libnds_disk_read(drive, to, sector, count);
}
// (Each of the save thread's writes a second and a half long, the lock held
// meanwhile and the game going on: a card slower than any.)
extern "C" int __real_libnds_disk_write(unsigned char drive, const unsigned char *from, unsigned long sector,
                                        unsigned int count);
extern "C" int __wrap_libnds_disk_write(unsigned char drive, const unsigned char *from, unsigned long sector,
                                        unsigned int count)
{
    for (int blanks = 0; blanks < 90 && hlrt::SaveGame::cardInUse(); ++blanks)
        cothread_yield_irq(IRQ_VBLANK);
    return __real_libnds_disk_write(drive, from, sector, count);
}
#endif

#endif
