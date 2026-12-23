#pragma once

#ifdef HLDS_CHILD
namespace hlrt
{
    /// Mounts the SD of a console sent the game ("sd:"): on a DSi in DSi mode
    /// alone (Global::twlChild), whose part of the program the card's code is
    /// in. False: no card, or none it can read. Once, at start-up.
    bool mountGuestCard();
}
#endif
