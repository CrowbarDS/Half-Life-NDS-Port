#pragma once

// Maps made for a PC's reach, which a DS console cannot draw as they are: the
// four that came with the game's anniversary update, a leaf of which sees
// about ten times what one of the older maps' does, with up to half their
// faces furniture kept as entities; and six of Decay's twelve.
//
// Decay's are built as the campaign's maps are, only larger, and were chosen
// by the clock: each of the twelve was timed on a DSi in the emulator from
// its start and from two of its worst views. These are the ones with a view
// that misses 60 pictures a second more than one time in four (the worst
// first: dorms, accident1, uplink, accident2, focus, dampen).
//
// For these alone the converter goes further than what cannot be seen:
//
//   - fixed furniture (func_wall, func_illusionary) becomes part of the world
//     (mergedModels), so that the walk that finds the walls finds it, and it
//     is not looked at one entity at a time each frame;
//   - each part of the map has a simpler copy, drawn when it is far
//     (FarCells.hpp);
//   - glows as good as on top of each other become one, and each is left out
//     where hardly anything of it is left to see (thinGlows).
//
// What is solid is not touched by any of it: a merged func_wall is still in
// the way as it was.

#include <string_view>
#include <vector>

#include "hlds/BrushInfo.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/EntityParser.hpp"

namespace hlds
{
    /// Whether the converter treats a map (its name, no path) as one of those.
    bool isHeavyMap(std::string_view name);

    /// Which models are drawn as part of the world, by model: a func_wall or
    /// a func_illusionary that nothing in the map can name, standing where it
    /// was built, drawn solid or with holes, and of no liquid.
    std::vector<char> mergedModels(const BspFile &bsp, const std::vector<Entity> &entities,
                                   const std::vector<BrushInfo> &brushes);

    /// The glows and still sprites nothing in the map can name. Two alike
    /// within kGlowsApart units, with nothing solid between them, become one
    /// halfway, as strong as both were; and each is given the distance from
    /// which it is not drawn (kSpriteFarKey, in units): where a glow is down
    /// to the faintest there is, or a sprite is a few pixels across. How many
    /// became part of another.
    int thinGlows(const BspFile &bsp, std::vector<Entity> &entities);
    inline constexpr double kGlowsApart = 64;
    inline constexpr std::string_view kSpriteFarKey = "hlds_far";

    /// Whether a texture is one the game's renderer warps: a liquid's.
    bool isWarpedTexture(std::string_view name);

    /// The leaves a face is met in, lowest first: every one, solid ones
    /// aside, that some of it lies in or against. Empty: it is buried in
    /// solid.
    std::vector<int> leavesOfFace(const BspFile &bsp, const BspFace &face);

    /// Whether nothing can be in front of a face: all of it lies against the
    /// world's solid (the underside of a table's leg).
    bool facesSolid(const BspFile &bsp, const BspFace &face);
} // namespace hlds
