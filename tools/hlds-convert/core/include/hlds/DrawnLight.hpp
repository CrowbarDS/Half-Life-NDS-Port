#pragma once

// The light of a face as the console DRAWS it, held against the game's
// lightmap: what chooses where a face is cut (decompose's scored form).
//
// HOW THE CONSOLE FILLS A POLYGON. Not by triangles: it walks the polygon's
// left and right sides down the screen, blending each side's colour from
// corner to corner, and fills each line between them by blending the two.
// A triangle comes out the same however it is turned (its blend is one plane
// of colour). A quad does not, unless its colour is one plane too: it blends
// "bilinearly" only while two of its sides lie level on the screen; seen as a
// diamond, the line through its left and right corners splits it, and it is
// two triangles cut on that diagonal. In between, the crease is a line of the
// screen through whichever corner lies between the top and the bottom, and it
// turns as the view turns. How far a quad's colour is from one plane -- its
// twist, |c0 - c1 + c2 - c3| / 4 -- is how far that crease can be off.
//
// So a cut is judged by filling each piece as the console would, seen from
// eight directions in its own plane (no perspective), at each of the
// lightmap's samples inside it, and keeping the worst of the eight.

#include <array>
#include <vector>

#include "hlds/BspFile.hpp"
#include "hlds/LightBake.hpp"
#include "hlds/MeshOptimize.hpp"

namespace hlds
{
    /// The value the console fills a convex polygon with at (x, y), its
    /// lines running at `angle` (radians) across it: corners `xy`, values
    /// `value`. False if the line through (x, y) misses it.
    bool scanlineFill(const std::vector<std::array<double, 2>> &xy, const std::vector<double> &value, double angle,
                      double x, double y, double &out);

    /// The brightness of a sent 5-bit colour, of 255.
    double drawnLuma(std::uint16_t colour);

    /// The lightmap's samples of one surface's faces, to hold what is drawn
    /// against.
    class DrawnMeasure
    {
    public:
        /// `members` all of one surface (one plane, one texture mapping),
        /// their model put at `origin`. Samples inside the world's solid,
        /// which the game never shows, are left out.
        DrawnMeasure(const std::vector<const MeshFace *> &members, const BspFile &bsp, const LightBake &light,
                     const double *origin);

        /// No sample of the surface is seen (nothing to measure).
        bool empty() const { return samples_.empty(); }

        /// How far `pieces` (convex polygons with positions and colours) are
        /// drawn from the lightmap at the samples inside them -- only those
        /// inside `cell` (texels: s0, t0, s1, t1, sides in), if given: the
        /// sum and the worst of each sample's worst of the eight directions
        /// (of 255, in brightness after the light curve), and how many
        /// samples that was.
        void cellError(const std::vector<std::vector<FacePoint>> &pieces, const double *cell, double &sum,
                       double &worst, int &samples) const;

    private:
        struct Sample
        {
            double s, t;  ///< texels
            double u, v;  ///< in the plane, units
            double value; ///< luma of the lightmap there
        };
        void uvOf(const FacePoint &p, double &u, double &v) const;
        std::vector<Sample> samples_;
        double axisU_[3] = {0, 0, 0}, axisV_[3] = {0, 0, 0};
        /// (s, t) -> (u, v): u = a0 + a1 s + a2 t, v = b0 + b1 s + b2 t
        double toU_[3] = {0, 0, 0}, toV_[3] = {0, 0, 0};
        bool mapped_ = false;
    };
} // namespace hlds
