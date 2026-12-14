// The timed game code: the hull's point contents and traces, as the game
// runs them. Included by each of the three copies (kernels_*.arm.cpp), each
// with its own KERNELS namespace, after HL_HOT is made `static inline`: so
// each copy has its own hull functions, private to it, where the game's are
// inline and the linker would keep one of them for all three.

#include "HlHullTrace.hpp"

namespace KERNELS
{
    std::uint32_t pointContentsAll(const hldata::Hull &hull, const hldata::fx (*points)[3], int count)
    {
        std::uint32_t sum = 0;
        for (int i = 0; i < count; ++i)
            sum += static_cast<std::uint32_t>(hldata::hullPointContents(hull, hull.root, points[i]));
        return sum;
    }

    std::uint32_t traceAll(const hldata::Hull &hull, const hldata::fx (*from)[3], const hldata::fx (*to)[3], int count)
    {
        std::uint32_t sum = 0;
        for (int i = 0; i < count; ++i)
            sum += static_cast<std::uint32_t>(hldata::traceHull(hull, from[i], to[i]).fraction >> 10);
        return sum;
    }
} // namespace KERNELS
