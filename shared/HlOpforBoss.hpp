#pragma once

// Opposing Force's great beasts (the family kFamilyOpforBoss: loaded only
// with the maps that have one of them; a DSi's only): the pit worm, the gene
// worm and what goes with them. As the family kFamilyOpfor (HlOpfor.hpp), it
// sets what the core reaches of it as it comes and clears it as it goes.
//
// Included at the end of HlMonsters.hpp.

#include "HlGame.hpp"

namespace hldata::opforboss
{
    /// The family's tables and hooks set (or, gone, cleared).
    inline void familyRegister(bool on)
    {
        (void)on;
    }
} // namespace hldata::opforboss
