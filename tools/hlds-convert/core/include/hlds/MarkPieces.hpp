#pragma once

// A map's decal (an infodecal) as the game lays it: on what, and in which
// pieces.
//
// What it is on: the game draws a short line through the decal's place,
// from five units short of it on every axis to five beyond, and the decal is
// whatever that line meets first -- the world, or one brush entity -- and
// that one's only. On a brush entity it goes where the brush goes.
//
// Where on it: on every face of that model whose plane passes within four
// units of the decal's place, either side, other than sky, water and
// scrolling faces. On each such face the decal's picture lies along the
// face's own texture axes (a texel of it a unit), centred where the place
// falls on the face, and is cut to the face's outline: one piece a face,
// never folded round a corner. A face across a corner from the one it is on
// takes its own piece only if its plane too passes within four units.
//
// Host tool only: doubles are fine here.

#include <string>
#include <vector>

#include "hlds/BrushInfo.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/EntityParser.hpp"

namespace hlds
{
    /// How close a face's plane must pass to a decal's place for the decal
    /// to lie on it (the game's own: either side).
    inline constexpr double kMarkFaceReach = 4.0;
    /// How far the line that finds what a decal is on reaches, on each axis,
    /// either side of its place.
    inline constexpr double kMarkOwnerReach = 5.0;

    /// A brush entity a decal's line can meet: solid, there from the start,
    /// where it is when the map begins.
    struct MarkOwner
    {
        int entity = -1;
        int model = 0;
        double origin[3] = {0, 0, 0};
        bool pivot = false; ///< built to turn (it has an origin brush)
        bool drawn = true;  ///< seen at all
        /// How it begins turned (pitch, yaw, roll, degrees), if it does.
        double angles[3] = {0, 0, 0};
        bool turned = false;
        std::string className;
    };

    /// The brush entities a decal can be on: solid ones that are there from
    /// the start (a func_wall_toggle begun off, a monster clip, anything not
    /// solid, is passed through by the line).
    std::vector<MarkOwner> markOwners(const std::vector<BrushInfo> &brushes, const std::vector<Entity> &entities);

    struct MarkPoint
    {
        double at[3] = {0, 0, 0}; ///< in the world, the owner where it begins
        double u = 0, v = 0;      ///< across the picture, 0..1 (v down it)
    };

    struct MarkPiece
    {
        int face = -1;              ///< the BSP face it lies on
        double normal[3] = {0, 0, 0}; ///< the way that face looks
        std::vector<MarkPoint> points; ///< a convex outline, as the face winds
    };

    struct MarkFit
    {
        /// What it is on: -1 the world, else an index into the owners.
        int owner = -1;
        /// Faces whose plane passed within reach (before the texture-extent
        /// test and the cut).
        int nearFaces = 0;
        std::vector<MarkPiece> pieces;
    };

    /// Where a decal `width` x `height` units at `origin` lies, by the
    /// game's rule. `owners`: markOwners(). No pieces if it is on nothing.
    MarkFit fitMark(const BspFile &bsp, const std::vector<MarkOwner> &owners, const double *origin, double width,
                    double height);
} // namespace hlds
