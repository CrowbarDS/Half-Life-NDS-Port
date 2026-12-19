#include "data/RoomKeeper.hpp"

#ifndef HLDS_CHILD
#include "Global.hpp"
#include "Guard.hpp"
#include "audio/Sound.hpp"
#endif

namespace hlrt::room
{
#ifndef HLDS_CHILD
    namespace
    {
        bool on_ = false;
        bool lean_ = false;
        bool told_ = false;
        Counts counts_;
        /// Live bytes past which sounds go (beginPlay); 0: not in play.
        std::uint32_t ceiling_ = 0;
        /// Live bytes when there was nothing left to let go: not looked for
        /// again until the heap has changed.
        std::uint32_t stuckAt_ = 0;
        /// What is kept free in play, past what is live.
        constexpr std::uint32_t kKeepFree = 48 * 1024;
        /// The most let go in one frame (each is a walk of the map's sounds).
        constexpr int kMostAFrame = 4;

        bool letGoSound()
        {
            if (!sound.letGoOne())
                return false;
            ++counts_.soundsLetGo;
            return true;
        }

        /// The guard's hook: a block refused.
        bool shed(std::size_t)
        {
            return letGoSound();
        }
    } // namespace

    void setUp()
    {
        if (Global::hasRoom())
            return;
        on_ = true;
        guard::setShedHook(shed);
    }

    bool on() { return on_; }

    void beginLoad(bool lean)
    {
        lean_ = on_ && lean;
        told_ = false;
        counts_ = Counts();
        counts_.lean = lean_;
        ceiling_ = 0;
        stuckAt_ = 0;
    }

    bool lean() { return lean_; }

    void beginPlay()
    {
        if (!on_)
            return;
        const guard::HeapRoom room = guard::heapRoom();
        const std::uint32_t free = room.top + room.inHoles;
        const std::uint32_t live = guard::liveBytes();
        ceiling_ = free > kKeepFree ? live + (free - kKeepFree) : live;
        stuckAt_ = 0;
    }

    void frameTick()
    {
        if (ceiling_ == 0)
            return;
        const guard::ReserveState reserve = guard::reserveState();
        bool out = reserve.kept && !reserve.held;
        if (!out && guard::liveBytes() <= ceiling_)
            return;
        for (int n = 0; n < kMostAFrame; ++n)
        {
            // The guard's last room first, if the heap has it again.
            if (out && guard::takeReserveBack())
            {
                out = false;
                ++counts_.reserveTaken;
            }
            const std::uint32_t live = guard::liveBytes();
            if (!out && live <= ceiling_)
                return;
            if (live == stuckAt_ || !letGoSound())
            {
                stuckAt_ = live;
                return;
            }
        }
    }

    Counts counts() { return counts_; }

    const char *sayOnce()
    {
        if (told_ || (!counts_.lean && counts_.soundsLetGo == 0))
            return nullptr;
        told_ = true;
        return counts_.lean ? "lights fixed, no debris" : "some sounds left out";
    }
#endif
} // namespace hlrt::room
