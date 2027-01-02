#include "platform/HomePause.hpp"

// (Sent the game, a console has no such menu: HomePause.hpp.)
#ifndef HLDS_CHILD

#include <cstdint>

#include <nds.h>

#include "Global.hpp"
#include "Hot.hpp"
#include "audio/Sound.hpp"

namespace hlrt::homepause
{
    namespace
    {
        // Two cache lines: the tag and what is kept for later, and the words.
        // (Looked at where it is not cached: the ARM7 writes there.)
        struct alignas(32) Notice
        {
            char tag[16];
            std::uint32_t later[4];
            volatile std::uint32_t ask;    ///< the menu's: not 0, it is about to stop the game
            volatile std::uint32_t answer; ///< the game's: not 0, it is ready
            std::uint32_t pad[6];
        };
        static_assert(sizeof(Notice) == 64);

        [[gnu::used]] Notice notice = {
            {'H', 'O', 'M', 'E', '-', 'P', 'A', 'U', 'S', 'E', '-', 'A', 'S', 'K', 'E', 'D'}, {}, 0, 0, {}};

        bool away = false; ///< the sound is put away
        std::uint32_t since = 0;

        HL_TWL_CODE void look()
        {
            Notice &seen = *static_cast<Notice *>(memUncached(&notice));
            if (seen.ask == 0)
            {
                if (away)
                {
                    away = false;
                    seen.answer = 0;
                    sound.lend(false);
                }
                return;
            }
            if (!away)
            {
                away = true;
                since = Global::vblanks();
                sound.lend(true);
                return;
            }
            // (The speakers' rate is changed by the ARM7, in a thread of its
            // own: given a picture or two before the answer.)
            if (Global::vblanks() - since >= 2)
                seen.answer = 1;
        }
    } // namespace

    void frame()
    {
        if (isDSiMode())
            look();
    }
} // namespace hlrt::homepause

#endif
