#pragma once

// HELD PLACES: where a map keeps the player still or shut in, so that what is
// around them there is looked at closely for a long time.
//
// A place is held when:
// - it is a trigger_camera: the view is the camera's, and the player can do
//   nothing about it;
// - it is where the player starts (info_player_start) or is sent to
//   (info_teleport_destination), and from there the player cannot walk far:
//   the standing hull, flooded from there through the world, stays within
//   kHeldReach on every axis (brush entities are not in it: a door counts as
//   a way out, so a room is never held for its doors);
// - it is the start, and the map freezes the player as it begins (a
//   trigger_auto fires a trigger_playerfreeze, at once or through a
//   multi_manager).
//
// Opposing Force's opening flight is one: the Osprey's cabin, the rooms the
// player waits in between scenes and the scenes' camera. An ordinary map has
// none.

#include <vector>

#include "hlds/BspFile.hpp"
#include "hlds/EntityParser.hpp"

namespace hlds
{
    /// How far from where it starts the flood may get, on each axis, and the
    /// place still be held.
    inline constexpr double kHeldReach = 512.0;

    enum class HeldWhy
    {
        Camera,      ///< a trigger_camera
        Start,       ///< info_player_start, shut in
        FrozenStart, ///< info_player_start, frozen as the map begins
        Destination, ///< an info_teleport_destination, shut in
    };

    struct HeldPlace
    {
        double eye[3] = {}; ///< where the view is: a player's eye, or the camera
        HeldWhy why = HeldWhy::Start;
        int entity = -1; ///< the entity it comes from
    };

    /// Every held place in the map, in entity order.
    std::vector<HeldPlace> heldPlaces(const BspFile &bsp, const std::vector<Entity> &entities);

    /// True when the standing player at `origin` (the middle of their box)
    /// cannot get further than kHeldReach from it through the world. False
    /// also when they could not stand there at all.
    bool shutIn(const BspFile &bsp, const double *origin);
} // namespace hlds
