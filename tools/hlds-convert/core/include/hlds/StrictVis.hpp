#pragma once

// What a leaf can see, worked out again, and more closely than the map's own
// list has it. The compiler that made the list took whole chains of holes at
// a time and gave way wherever they were hard to tell apart; in a map of
// thousands of small leaves (HeavyMaps.hpp) most of what it lists for a leaf
// is behind a wall from every point in it, and a console goes through all of
// it in each frame.
//
// Whatever is seen of one leaf from another is seen through a hole of each.
// So for every two leaves the map lists for each other, straight lines are
// tried from the holes of one to the holes of the other, a few hundred at the
// most, until one meets no solid; a line that gets through also says so for
// each leaf it crosses. Two that no line joins are taken off each other's
// lists. Where a leaf next to one of them does see the other, there may be a
// crack that every line missed: more are tried, round the one that got
// through next door, until a round of it finds nothing.
//
// Nothing is ever added to what the map lists -- but for the little a leaf
// takes on where it shares a list with others that see nearly the same.

#include <cstddef>
#include <vector>

#include "hlds/BspFile.hpp"

namespace hlds
{
    struct StrictVisOptions
    {
        int lines = 48;     ///< the most that are tried for two leaves
        int linesNear = 24; ///< ... round each line of a neighbour's
        int rounds = 6;
        /// Leaves share one list if it is no longer than this much over the
        /// shortest of theirs, in hundredths.
        int shareWithin = 10;
    };
    struct StrictVisReport
    {
        long long before = 0, after = 0; ///< pairs listed, each way counted
        std::vector<std::size_t> rounds; ///< pairs found by each round after the first
    };
    StrictVisReport tightenVisibility(BspFile &bsp, const StrictVisOptions &options = {});
} // namespace hlds
