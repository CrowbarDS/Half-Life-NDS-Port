#pragma once

// A map too heavy to draw as it was made (HeavyMaps.hpp), cut into parts
// that are each drawn one of two ways: as they are, near; or, farther off
// than a set distance, as a simpler copy. A part is a whole branch of the
// render tree, no wider than kCellSize: far, its copy stands in the branch's
// place and nothing inside it is even walked.
//
// A copy is a leaf added after the map's own (kLeafFar) -- a part may have
// more than one, simpler with the distance -- which lists:
//
//   - the large faces, as they are, with their textures: the same surface,
//     whichever of the parts it borders is near;
//   - the small ones, thinned together (meshoptimizer) to within what a
//     pixel is at that distance, each corner in its light's colour times its
//     texture's average. A corner a changing light reaches still changes.
//
// And, near or far: small surfaces side by side that wear one texture are
// joined into one (joinSmall), which costs one look instead of one each; the
// hardware leaves out the faces that look away.

#include <functional>
#include <string>

#include "hlds/LevelWriter.hpp"

namespace hlds
{
    struct FarCellReport
    {
        int joinedFrom = 0, joinedInto = 0; ///< surfaces before and after joinSmall
        int cells = 0;                      ///< parts with a copy
        int nearPolygons = 0, farPolygons = 0; ///< of all of those, each way
        int smallPolygons = 0, thinPolygons = 0; ///< of that, what was thinned: before, after
        /// Of the parts' surfaces, by the square of their size: all of them,
        /// and what the nearest copy and the farthest draw in one colour.
        double size = 0, flatSize[2] = {0, 0};
    };

    struct FarCellOptions
    {
        /// No part is a branch of the tree wider than this, units.
        int cellSize = 256;
        /// The copies of a part, nearest first.
        struct Step
        {
            int distance; ///< how far the eye is before it is drawn, units
            double error; ///< the most a thinned corner may be off, units
            int textured; ///< surfaces of this radius and over stay as they are
            /// How many units off a corner's colour counts as, black to white.
            double colour = 10;
        };
        std::vector<Step> steps = {{400, 8, 64, 3}, {1000, 16, 128, 3}};
        /// The average colour of a texture by its name (RGB555).
        std::function<std::uint16_t(const std::string &)> average;
    };

    /// The surfaces each leaf lists and each node has on its plane, before
    /// they are the level's marks: a map can have more of them, until its
    /// small surfaces are joined, than the level can hold.
    struct MarkLists
    {
        std::vector<std::vector<int>> leaves;
        std::vector<std::vector<int>> nodes;
    };
    /// Into the level (Marks, NodeMarks). False: there are too many.
    bool packMarks(const MarkLists &lists, CookedLevel &level, std::string &error);

    /// On a level that has its surfaces and its tree, and `lists` beside it.
    /// What names a surface by its index -- the lists, light patches, a DSi's
    /// light, water -- is brought along. (`front`: a plane every eye is in
    /// front of, for a surface that has no one plane.)
    void joinSmall(CookedLevel &level, MarkLists &lists, const FarCellOptions &options, std::uint16_t front,
                   FarCellReport &report);
    /// On one that has its marks.
    bool addFarCells(CookedLevel &level, const FarCellOptions &options, std::uint16_t front, FarCellReport &report,
                     std::string &error);

    /// For each leaf, the first copy (a leaf) that may stand in for the part
    /// it is of, or -1; and what is drawn for a leaf seen from `eye`: itself
    /// or a copy, `copy` being that first one.
    std::vector<int> farLeafOf(const CookedLevel &level);
    const hldata::Leaf *drawnFor(const CookedLevel &level, int leaf, int copy, const double *eye);
} // namespace hlds
