#pragma once

// One map face to one run of geometry-engine commands.
//
// A BSP face is a convex polygon of any number of sides; the DS draws
// triangles, quads and strips of either. Two limits decide how a face is cut
// up -- 2048 polygons and 6144 vertices a frame -- and on real maps it is the
// VERTICES that run out first (hlds-convert info). So the cut is chosen to
// spend as few vertices as possible:
//
//   3 sides           one triangle             3 vertices, 1 polygon
//   4 sides           one quad                 4 vertices, 1 polygon
//   even, 6 or more   one quad strip           n vertices, n/2 - 1 polygons
//   odd, 5 or more    a quad strip + triangle  n + 2 vertices
//
// A quad strip zig-zags across the polygon: rows (p0,p1), (p[n-1],p2),
// (p[n-2],p3)... Each quad is a slice of a convex polygon, so it is convex and
// planar, which is all the hardware asks of a quad.
//
// COLLINEAR POINTS. The map compiler adds vertices along a face's edges
// wherever a neighbouring face ends, so that edges match up exactly. Those
// points must stay -- removing them is what makes cracks -- but a cut that
// starts on the wrong one produces a sliver with no area. The starting vertex
// is therefore rotated to whichever makes the smallest piece largest.
//
// WINDING. GoldSrc lists a face's vertices clockwise seen from in front; the
// DS draws counter-clockwise polygons as front-facing. The axis change from
// Half-Life's coordinates to the DS's is a rotation, which keeps handedness,
// so the order is reversed here, once.

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "hlds/GxStream.hpp"
#include "hlds/TextureSize.hpp"

namespace hlds
{
    /// The light that changes at a point (the level's LightPatch): what it has
    /// with none of it, and what each style adds at its full. All of what is
    /// done to a point's colour -- blended along a side, held against its
    /// neighbours' -- is done to each of these: a wall is not only what it is
    /// as the map starts, its lights off.
    struct PointLight
    {
        struct Style
        {
            std::uint8_t style = 0xFF; ///< 0xFF: none (and none after it)
            bool on = false;           ///< as the map starts
            std::uint16_t add = 0;     ///< RGB555, each channel on its own
            bool operator==(const Style &) const = default;
        };
        std::uint16_t base = 0; ///< RGB555
        std::array<Style, 4> styles; ///< by number, rising; none that adds nothing
        bool changes() const { return styles[0].style != 0xFF; }
        /// What `style` adds (0: it does not reach the point).
        std::uint16_t adds(int style) const;
        /// The base with some of the styles added, by the console's own sum:
        /// those on as the map starts, or all of them.
        std::uint16_t sum(bool all) const;
        /// One more style (kept in order; nothing if it adds nothing).
        void put(int style, bool on, std::uint16_t add);
        bool operator==(const PointLight &) const = default;
    };

    struct FacePoint
    {
        double pos[3]; ///< Half-Life units
        double s, t;   ///< source texels
        std::uint16_t colour; ///< RGB555: what is sent, and what "same vertex" compares
        PointLight light{};   ///< ... and where that changes (it compares this too)
        /// Its colour with every light on.
        std::uint16_t lit() const { return light.changes() ? light.sum(true) : colour; }
    };

    /// The colour, and the light that changes, `f` of the way from `a` to
    /// `b`: into `out`.
    void blendLight(const FacePoint &a, const FacePoint &b, double f, FacePoint &out);

    /// A position on the grid the DS draws on: quarter units.
    using GridPoint = std::array<std::int64_t, 3>;

    /// Whether m is ON the side a -> c, between its ends, as far as the grid
    /// can say (see the definition for why that is a distance and not "exactly
    /// in line").
    bool onGridSide(const GridPoint &a, const GridPoint &m, const GridPoint &c);

    struct BuiltSurface
    {
        std::vector<std::uint32_t> words;
        int polygons = 0;
        int vertices = 0;
        double area = 0; ///< of the polygons sent, square units
        std::int16_t center[3] = {0, 0, 0};
        std::uint16_t radius = 0;
        bool texCoordsClamped = false; ///< the face spans more texels than 12.4 holds
        bool outOfRange = false;       ///< a vertex does not fit a 16-bit coordinate
        /// Each vertex sent, in order: its TEXCOORD's parameter word, and its
        /// texture coordinates as the face has them (source texels).
        struct Corner
        {
            std::uint32_t word;
            double s, t;
            PointLight light; ///< what of its colour changes
        };
        std::vector<Corner> corners;
    };

    /// The rotation of a polygon (index of the vertex to start the zig-zag from)
    /// that makes its smallest piece largest. `points` is 3 doubles a vertex.
    int bestStripStart(const std::vector<FacePoint> &polygon);

    /// The zig-zag's pieces for a polygon of `n` vertices started at vertex
    /// `start`, as index lists: quads of four, and for an odd polygon one
    /// triangle. Each piece keeps the polygon's winding.
    std::vector<std::vector<int>> zigzagPieces(int n, int start);

    /// Cut a convex polygon (in the DS's counter-clockwise order) into quads
    /// and triangles, as index lists.
    ///
    /// The zig-zag is used whenever it leaves no piece without area. When it
    /// cannot -- a polygon with several mid-edge vertices can defeat every
    /// starting point -- the polygon is cut by clipping ears instead, never an
    /// ear with no area, and the triangles are paired back into quads. What
    /// matters is the guarantee: no piece's edge runs past a vertex of the
    /// polygon without stopping at it, because the face on the other side of
    /// that vertex does stop there, and the mismatch is a crack.
    std::vector<std::vector<int>> decompose(const std::vector<FacePoint> &polygon);

    /// How far a cut of a polygon (pieces as decompose gives them) is drawn
    /// from the light it should have: less is better.
    using PieceScore = std::function<double(const std::vector<std::vector<int>> &)>;

    /// The same, but of the zig-zags fit to send, the one `score` likes best
    /// (decompose's own if none is better): the light, not only the shape,
    /// chooses where the cuts run.
    std::vector<std::vector<int>> decompose(const std::vector<FacePoint> &polygon, const PieceScore &score);

    /// Build the command run for one face. `polygon` is in the BSP's own
    /// (clockwise) order.
    BuiltSurface buildSurface(const std::vector<FacePoint> &polygon, TextureSize cooked,
                              std::uint32_t sourceWidth, std::uint32_t sourceHeight);
} // namespace hlds
