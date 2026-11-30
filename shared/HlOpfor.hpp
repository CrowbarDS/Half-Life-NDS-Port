#pragma once

// Opposing Force's own (the family kFamilyOpfor: dll/family/, loaded with
// each Opposing Force map and with nothing else; a DSi's only). What of it
// the core reaches is what it sets as it comes -- its kinds' tables
// (aiFamilyKind), its schedules (aiFamilySchedules, in the save's block of
// its own: HlAiSave.hpp) and the hooks (expansionHooks, HlLogic.hpp) -- and
// clears as it goes; the core names none of its code, and none of it is in
// the program.
//
// Its people (the grunts on the player's side, their medic and engineer,
// Otis, the drill sergeant), Race X, its weapons and its map rules come in
// one at a time (the Opposing Force plan's map blocks).
//
// Included at the end of HlMonsters.hpp.

#include "HlGame.hpp"
#include "HlSkillOpfor.hpp"

namespace hldata::opfor
{
    /// The family's tables and hooks set (or, gone, cleared).
    inline void familyRegister(bool on)
    {
        (void)on;
    }
} // namespace hldata::opfor
