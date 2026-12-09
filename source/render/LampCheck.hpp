#pragma once

// A check of what the hardware drew (HLDS_LAMPCHECK=1 HLDS_DEV=1 ./make.sh,
// a DSi): whether the lamp's light landed where it should -- no holes in it,
// nothing in front of its wall lit with the wall's texture -- and whether
// liquids (water, slime) meet what is round them with no crack between.
//
// Neither the geometry engine's box test nor its position test sees the
// depth buffer, so they cannot say what won a pixel. A capture of the 3D
// picture can, when what is drawn says whose each pixel is: the pass is
// drawn again four times, every surface in a flat colour of its own (its
// ID), with no texture and no fog, and each picture captured into memory
// (through bank D, lent as for a map's picture). shared/HlLampCheck.hpp says
// what the four are and how their pixels are sorted. The box test is asked
// what is round each hole found: a projection that blows a few pixels round
// it up to the whole view, and each liquid surface's box tested against it.
//
// When it runs: L, R and Select held together; or by debug_start.txt's
// lines "check <x> <y> <z> <yaw> <pitch>" (the player put there, the lamp on
// and full, 60 passes to settle, then checked; the next, ...; lampcheck.done
// written after the last). "pull <percent>" scales the lamp's pull toward
// the eye (lampPull), in play as in the check: wrong on purpose, to see the
// check see it.
//
// What it writes, in the card's data folder: lampcheck.txt (a block for
// each check) and lampcheck-NNN.bmp (its picture: grey the surfaces, green
// the light where it should be, yellow its holes, magenta the gaps between
// its pieces, red what it lit in front of its wall, cyan cracks, blue other
// holes). Not what models stand in front of: they are not drawn.
//
// A DSi's only (its memory holds the pictures); on a DS it says so. Nothing
// of it is in another build.

#include <cstdint>

#if defined(HLDS_LAMPCHECK) && defined(HLDS_DEV) && !defined(HLDS_CHILD)
#define HLDS_LAMPCHECK_ON 1
#endif

namespace hlrt
{
    namespace lampcheck
    {
        /// The pictures drawn (shared/HlLampCheck.hpp: P0 to P3), and the
        /// self-test's.
        enum Pass : int
        {
            kPassFull = 0,
            kPassOpaque = 1,
            kPassLamp = 2,
            kPassLampOver = 3,
        };

#ifdef HLDS_LAMPCHECK_ON
        /// A "check" line read from debug_start.txt (false: no room).
        bool addView(int x, int y, int z, int yawDegrees, int pitchDegrees);
        /// A "pull" line.
        void setPull(int percent);
        /// The lamp's pull toward the eye, as "pull" scales it.
        int pull(int lampPull);
        /// After each pass is drawn: the button, the script, and a check
        /// when either says so.
        void afterPass(const char *map);
        /// The colour surface `index` is drawn in.
        std::uint16_t surfaceColour(std::uint32_t index);
        /// A surface's packed commands sent with every colour in them made
        /// `colour` (and one before them).
        void send(const std::uint32_t *words, int count, std::uint16_t colour);
#else
        inline bool addView(int, int, int, int, int) { return false; }
        inline void setPull(int) {}
        inline int pull(int lampPull) { return lampPull; }
        inline void afterPass(const char *) {}
#endif
    } // namespace lampcheck
} // namespace hlrt
