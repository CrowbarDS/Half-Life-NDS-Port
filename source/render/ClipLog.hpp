#pragma once

// A development aid (HLDS_CLIPLOG=1 HLDS_DEV=1 ./make.sh, tools/emu/clipflips.py):
// the camera turned by a script, the same way every run, and what each pass
// left out of the picture written down -- to see whether the world's close
// zone and far surfaces, the brushes and the models' levels hold still under
// quick turns, or flicker.
//
// debug_start.txt's lines "look <passes> <yaw degrees> <pitch degrees>" turn
// the view by so much, spread evenly over so many passes, one line after
// another (a turn of 0 holds still). Counted in passes, not in time, so that
// two runs see the same pictures. A line "stand <passes> <x> <y> <z> <yaw>
// <pitch>" puts the eye there instead, looking that way, and holds it: a
// place seen from all round. The first line is a lead-in, not logged
// (the map settling). While the rest run, each pass is logged in
// RAM; when the last has run, the log is written to the card's clip.bin (and
// clip.done beside it, for the emulator's script to wait on). Nothing of it
// is in another build.

#include <cstdint>

#if defined(HLDS_CLIPLOG) && defined(HLDS_DEV) && !defined(HLDS_CHILD)
#define HLDS_CLIPLOG_ON 1
#endif

namespace hlrt
{
    namespace cliplog
    {
        /// model()'s `level` for one found behind a wall.
        static constexpr int kBehindWall = 14;
#ifdef HLDS_CLIPLOG_ON
        /// A "look" line read from debug_start.txt (in order; false: no room).
        bool addLook(int passes, int yawDegrees, int pitchDegrees);
        /// A "stand" line, likewise: the eye held at a place (whole units, degrees).
        bool addStand(int passes, const int *eye, int yawDegrees, int pitchDegrees);
        /// This pass's share of the script's turn, added to the camera, and
        /// a new log record begun. False once the script is over (or there
        /// is none): nothing is logged.
        bool beginPass();
        /// A world surface left out for want of room (`close`: in the close
        /// zone).
        void surfaceCut(std::uint32_t surface, bool close);
        /// A brush entity drawn (`cut`: left out, or cut short).
        void brush(std::uint32_t index, bool cut);
        /// A model drawn at `level`, counted as `polygons`; or left out
        /// (`level` -1), or found behind a wall (kBehindWall). `kind` its class
        /// (kDraw*), `levels` how many it has, `close` close to the eye.
        void model(int actor, int level, int polygons, int kind, int levels, bool close);
        /// The pass's record closed: the surfaces drawn, from WorldDraw's
        /// bits, and the flags.
        /// `figures`: the pass's budget, as clipflips.py names them
        /// (kFigures of them).
        static constexpr int kFigures = 18;
        void endPass(const std::uint32_t *chosen, std::uint32_t words, bool budgetHit, bool brushCut, int pressure,
                     const int *figures);
#else
        inline bool addLook(int, int, int) { return false; }
        inline bool addStand(int, const int *, int, int) { return false; }
        inline bool beginPass() { return false; }
        inline void surfaceCut(std::uint32_t, bool) {}
        inline void brush(std::uint32_t, bool) {}
        inline void model(int, int, int, int, int, bool) {}
        inline void endPass(const std::uint32_t *, std::uint32_t, bool, bool, int, const int *) {}
#endif
    }
}
