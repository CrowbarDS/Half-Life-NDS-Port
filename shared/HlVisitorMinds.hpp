#pragma once

// What those who come along think, carried across a level change whole.
//
// The game carries each of them as it is: the zombie that was after the
// player is after them still on the other side, as hurt as it was, in the
// middle of what it was doing. The Arrival (HlTransition.hpp) is what a save
// keeps of a level change, and keeps its form; so what a monster thinks goes
// beside it, for the length of the load only: taken as the old map is left
// (visitorMindsCarry), and given to each who found a place in the new one
// (visitorMindsArrive) in the place of the little the Arrival has of it:
// HlVisitorCarry.hpp, beside the minds' save, whose schedule ids they use.
//
// Made over to the new map as the game's own save and restore does: where
// it means to go and where it last saw its enemy moved with the landmark;
// its clocks set to the new map's; whom it means by those it knows -- its
// enemy, its squad, whom it follows -- still them if they came along too,
// the player still the player, anyone left behind no one. What belongs to
// the old map (what it heard, saw, the way it had planned) is let go, and
// what it was doing begun again from here.
//
// std-only and inline: the host tests run it.

#include <vector>

#include "HlTransition.hpp"

namespace hldata
{
    /// One who comes along: which of the Arrival's visitors, and its mind.
    struct VisitorMind
    {
        int visitor = -1;
        std::int16_t health = 0; ///< whole (the Arrival keeps up to 63 of it)
        std::uint8_t ai = 0;     ///< ActorState::ai
        AiMonster mind;          ///< its schedule by id (scheduleId), not by pointer
    };

    /// All of them, and what they are carried from.
    struct VisitorMinds
    {
        std::vector<VisitorMind> minds;
        std::int32_t now = 0;           ///< the old map's AiWorld::now
        fx landmark[3] = {0, 0, 0};     ///< the old map's landmark
        std::int16_t from[kMaxVisitors] = {-1, -1, -1, -1, -1, -1, -1, -1}; ///< each visitor's actor there
    };
    static_assert(kMaxVisitors == 8, "VisitorMinds::from has one -1 for each");
} // namespace hldata
