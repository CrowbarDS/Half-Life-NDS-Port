#include "HlLevelReader.hpp"
#include "HlLightStyle.hpp"
#include "HlSound.hpp"
#include "hlds/SoundCook.hpp"
#include "hlds/NumberText.hpp"
#include "hlds/PathNodes.hpp"
#include "hlds/Cooker.hpp"
#include "hlds/HeavyMaps.hpp"
#include "hlds/Portals.hpp"
#include "hlds/Materials.hpp"

#include "hlds/TextureFamily.hpp"

#include <cstdlib>
#include <functional>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <numeric>
#include <tuple>

#include "hlds/BrushInfo.hpp"
#include "hlds/EntityCook.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/FaceBuilder.hpp"
#include "hlds/DrawnLight.hpp"
#include "hlds/LightFit.hpp"
#include "hlds/LightRefine.hpp"
#include "hlds/MapStats.hpp"
#include "hlds/MeshOptimize.hpp"
#include "hlds/WaterGrid.hpp"
#include "hlds/TextureCook.hpp"
#include "hlds/Stop.hpp"

namespace hlds
{
    using namespace hldata;

    /// Whether the game's renderer warps a face of this texture as a
    /// liquid: what it draws only the top of on a brush entity
    /// (shownAsLiquidTop).
    bool isWarpedTexture(std::string_view name)
    {
        return !name.empty() && (name[0] == '!' || name[0] == '*' || name.rfind("water", 0) == 0 ||
                                 name.rfind("laser", 0) == 0);
    }

    namespace
    {
        constexpr int kNone = -1;
        /// The first of the light styles a map switches (its named lights).
        constexpr int kSwitchedStyleFirst = 32;
        /// A face of no more light-map samples than this is a lamp's size:
        /// what a switched light gives it is given to all of it.
        constexpr int kLampSamples = 16;

        /// Whether a TEXCOORD word is still one the console takes once a
        /// DSi has made it as fine as a finer texture of `flags`
        /// (texCoordDoubled): each side it doubles inside half the range.
        bool finerInRange(std::uint32_t word, std::uint32_t flags)
        {
            const auto u = static_cast<std::int16_t>(word & 0xFFFF);
            const auto v = static_cast<std::int16_t>(word >> 16);
            const bool uFar = u >= 0x4000 || u < -0x4000;
            const bool vFar = v >= 0x4000 || v < -0x4000;
            return !(uFar && finerShiftS(flags) != 0) && !(vFar && finerShiftT(flags) != 0);
        }

        /// A face of a brush entity's liquid that the game draws: only one
        /// that faces up or down and is above the model's bottom -- its
        /// renderer passes over the sides and the floor of a body of water,
        /// which would otherwise show through its surface and through the
        /// glass of a tank, and slide through the walls as it rises.
        bool shownAsLiquidTop(const BspFile &bsp, const BspModel &model, const BspFace &face)
        {
            const BspPlane &plane = bsp.planes[face.plane];
            return plane.type == 2 && plane.dist > model.mins[2] + 1.0f;
        }

        /// Hands out new, dense indices to the planes something actually uses.
        class PlaneTable
        {
        public:
            explicit PlaneTable(const BspFile &bsp) : bsp_(bsp), remap_(bsp.planes.size(), kNone) {}

            std::uint16_t use(int bspPlane)
            {
                if (remap_[bspPlane] == kNone)
                {
                    remap_[bspPlane] = static_cast<int>(planes.size());
                    const BspPlane &src = bsp_.planes[bspPlane];
                    Plane plane{};
                    std::uint8_t type = kPlaneOther;
                    for (int a = 0; a < 3; ++a)
                    {
                        plane.normal[a] = normalFromDouble(src.normal[a]);
                        // "Axial" lets the DS skip three multiplies, so it has
                        // to be exactly true and not merely what the file says.
                        if (src.normal[a] == 1.0f && src.normal[(a + 1) % 3] == 0.0f &&
                            src.normal[(a + 2) % 3] == 0.0f)
                            type = static_cast<std::uint8_t>(a);
                    }
                    plane.dist = fxFromDouble(src.dist);
                    planes.push_back(plane);
                    types.push_back(type);
                }
                return static_cast<std::uint16_t>(remap_[bspPlane]);
            }

            /// A plane every eye is in front of, for a surface that has no
            /// one plane (FarCells.hpp).
            std::uint16_t front()
            {
                if (front_ == kNone)
                {
                    front_ = static_cast<int>(planes.size());
                    Plane plane{};
                    plane.normal[2] = normalFromDouble(1);
                    plane.dist = hldata::kPlaneBelowAll;
                    planes.push_back(plane);
                    types.push_back(kPlaneAxisZ);
                }
                return static_cast<std::uint16_t>(front_);
            }

            std::vector<Plane> planes;
            std::vector<std::uint8_t> types;

        private:
            int front_ = kNone;
            const BspFile &bsp_;
            std::vector<int> remap_;
        };

        std::int16_t clampI16(double v)
        {
            return static_cast<std::int16_t>(std::clamp(v, -32768.0, 32767.0));
        }

        /// Copy the clip nodes reachable from `root` into `out`, renumbered, and
        /// return the new root. Shared subtrees are copied once.
        std::int32_t compactClipHull(const BspFile &bsp, std::int32_t root, PlaneTable &planes,
                                     std::vector<int> &remap, std::vector<ClipNode> &out)
        {
            if (root < 0)
                return root; // a contents value: BspFile::clipHullRoot settled it

            // Iterative, parents before children: a hull can be tens of
            // thousands of nodes deep in the worst case.
            std::vector<std::int32_t> pending = {root};
            std::vector<std::int32_t> order;
            while (!pending.empty())
            {
                const std::int32_t node = pending.back();
                pending.pop_back();
                if (remap[node] != kNone)
                    continue;
                remap[node] = static_cast<int>(out.size()) + static_cast<int>(order.size());
                order.push_back(node);
                for (std::int16_t child : bsp.clipNodes[node].children)
                {
                    if (child >= 0 && remap[child] == kNone)
                        pending.push_back(child);
                }
            }
            // A node pushed twice before being visited would have been skipped
            // above, so `order` holds each node once, in the order it was
            // numbered.
            for (std::int32_t node : order)
            {
                const BspClipNode &src = bsp.clipNodes[node];
                ClipNode clip{};
                clip.plane = planes.use(src.plane);
                for (int c = 0; c < 2; ++c)
                {
                    clip.children[c] = src.children[c] >= 0
                                           ? static_cast<std::int16_t>(remap[src.children[c]])
                                           : src.children[c];
                }
                out.push_back(clip);
            }
            return remap[root];
        }

        void cookEntities(const std::vector<Entity> &entities, CookedLevel &level)
        {
            for (const Entity &entity : entities)
            {
                const std::string_view cls = entity.className();
                EntityRecord record{};
                if (cls == "worldspawn")
                    record.classId = static_cast<std::uint16_t>(EntityClass::Worldspawn);
                else if (cls == "info_player_start")
                    record.classId = static_cast<std::uint16_t>(EntityClass::InfoPlayerStart);
                else if (cls == "info_player_deathmatch")
                    record.classId = static_cast<std::uint16_t>(EntityClass::InfoPlayerDeathmatch);
                else if (cls == "info_intermission")
                    record.classId = static_cast<std::uint16_t>(EntityClass::InfoIntermission);
                else if (cls == "info_displacer_xen_target")
                {
                    record.classId = static_cast<std::uint16_t>(EntityClass::DisplacerXenTarget);
                    // (Decay's: which of its two players it is for.)
                    if (activeGame == kGameDecay)
                        record.flags = static_cast<std::uint16_t>(
                            std::clamp(std::lround(readNumber(std::string(entity.value("player_index", "0")))), 0L, 2L));
                }
                else if (cls == "info_displacer_earth_target")
                    record.classId = static_cast<std::uint16_t>(EntityClass::DisplacerEarthTarget);
                else if (cls == "info_ctfspawn" || cls == "info_ctfspawn_powerup")
                {
                    // (A team's, or either's: 1 Black Mesa, 2 Opposing Force.)
                    record.classId = static_cast<std::uint16_t>(
                        cls == "info_ctfspawn" ? EntityClass::CtfSpawn : EntityClass::CtfPowerupSpawn);
                    const long team = std::lround(readNumber(std::string(entity.value("team_no", "0"))));
                    record.flags = static_cast<std::uint16_t>(team == 1 || team == 2 ? team : 0);
                }
                else if (cls == "info_ctfdetect")
                {
                    // The map's rules, the game's own where it says none: a
                    // dropped flag home after 30 s, a power-up back after 30.
                    record.classId = static_cast<std::uint16_t>(EntityClass::CtfDetect);
                    auto seconds = [&](const char *key)
                    {
                        const std::string text(entity.value(key, ""));
                        const long s = text.empty() ? 30 : std::lround(readNumber(text));
                        return static_cast<std::uint32_t>(std::clamp(s, 1L, 600L));
                    };
                    record.reserved[0] = seconds("flagreturntime") | seconds("poweruprespawntime") << 16;
                    const long most = std::lround(readNumber(std::string(entity.value("map_score_max", "0"))));
                    record.flags = static_cast<std::uint16_t>(std::clamp(most, 0L, 255L));
                    // ... and what counts for points, the game's where it
                    // says none: a flag defended within 192 units of its
                    // stand, a carrier within 10 s of being shot, a capture
                    // helped within 10 s of its flag sent home.
                    auto number = [&](const char *key, long none, long most)
                    {
                        const std::string text(entity.value(key, ""));
                        const long n = text.empty() ? none : std::lround(readNumber(text));
                        return static_cast<std::uint32_t>(std::clamp(n, 0L, most));
                    };
                    record.reserved[1] = number("basedefenddist", 192, 0xFFFF) |
                                         number("defendcarriertime", 10, 255) << 16 |
                                         number("captureassisttime", 10, 255) << 24;
                }
                else
                    continue; // everything else arrives with the milestone that runs it

                double v[3];
                if (entity.vec3("origin", v))
                {
                    for (int a = 0; a < 3; ++a)
                        record.origin[a] = fxFromDouble(v[a]);
                }
                if (entity.vec3("angles", v))
                {
                    for (int a = 0; a < 3; ++a)
                        record.angles[a] = angleFromDegrees(v[a]);
                }
                else
                {
                    // The older single-number form: a yaw.
                    const std::string yaw(entity.value("angle", "0"));
                    record.angles[1] = angleFromDegrees(readNumber(yaw));
                }
                // An intermission looks at what it targets, if it does (the
                // game's CInfoIntermission::Think: UTIL_VecToAngles to it),
                // whatever its own angles say.
                const std::string_view target = entity.value("target", "");
                if (record.classId == static_cast<std::uint16_t>(EntityClass::InfoIntermission) && !target.empty())
                {
                    double from[3], to[3];
                    for (const Entity &other : entities)
                    {
                        if (other.value("targetname", "") != target || !entity.vec3("origin", from) ||
                            !other.vec3("origin", to))
                            continue;
                        const double d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
                        const double across = std::sqrt(d[0] * d[0] + d[1] * d[1]);
                        constexpr double kDegrees = 180.0 / 3.14159265358979;
                        record.angles[0] = angleFromDegrees(-std::atan2(d[2], across) * kDegrees);
                        record.angles[1] = angleFromDegrees(std::atan2(d[1], d[0]) * kDegrees);
                        record.angles[2] = 0;
                        break;
                    }
                }
                level.entities.push_back(record);
            }
        }
        // ----------------------------------------------- a brush's reach
        //
        // How far a brush's clip hulls -- what stops the player -- reach past
        // the box its model is drawn in: a clip brush in front of a pane of
        // glass (c1a0d's suit case) stops the player well before it. The
        // game, which skips a brush the player is nowhere near by that box,
        // is told this much more (Brush::pad).

        using Point = std::array<double, 3>;
        using Polygon = std::vector<Point>;
        using Solid = std::vector<Polygon>; ///< a convex region, as its faces

        /// `in` cut to one side of the plane n.x = d (side 0: n.x >= d, in
        /// front; 1: n.x <= d, behind), into `out`; false if nothing is left.
        bool cutSolid(const Solid &in, const Point &n, double d, int side, Solid &out)
        {
            constexpr double kOn = 1e-6;
            const double sign = side == 0 ? 1.0 : -1.0;
            out.clear();
            // (Something of it strictly on that side, or nothing: a region that
            // only touches the plane is not on its side, however thin.)
            bool inside = false;
            for (const Polygon &face : in)
                for (const Point &a : face)
                    inside = inside || sign * (n[0] * a[0] + n[1] * a[1] + n[2] * a[2] - d) > kOn;
            if (!inside)
                return false;
            std::vector<Point> rim; // (the new face's corners: where faces cross the plane)
            for (const Polygon &face : in)
            {
                Polygon kept;
                for (std::size_t i = 0; i < face.size(); ++i)
                {
                    const Point &a = face[i];
                    const Point &b = face[(i + 1) % face.size()];
                    const double da = sign * (n[0] * a[0] + n[1] * a[1] + n[2] * a[2] - d);
                    const double db = sign * (n[0] * b[0] + n[1] * b[1] + n[2] * b[2] - d);
                    if (da >= -kOn)
                        kept.push_back(a);
                    if (std::fabs(da) <= kOn)
                        rim.push_back(a);
                    if ((da > kOn && db < -kOn) || (da < -kOn && db > kOn))
                    {
                        const double t = da / (da - db);
                        const Point x = {a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])};
                        kept.push_back(x);
                        rim.push_back(x);
                    }
                }
                if (kept.size() >= 3)
                    out.push_back(std::move(kept));
            }
            if (out.empty())
                return false;
            if (rim.size() >= 3)
            {
                // The new face: the rim's corners, in order round their middle.
                Point mid = {0, 0, 0};
                for (const Point &p : rim)
                    for (int k = 0; k < 3; ++k)
                        mid[k] += p[k] / static_cast<double>(rim.size());
                // Two directions in the plane.
                const int big = std::fabs(n[0]) > std::fabs(n[1]) ? (std::fabs(n[0]) > std::fabs(n[2]) ? 0 : 2)
                                                                  : (std::fabs(n[1]) > std::fabs(n[2]) ? 1 : 2);
                Point u = {0, 0, 0};
                u[(big + 1) % 3] = 1;
                const double along = u[0] * n[0] + u[1] * n[1] + u[2] * n[2];
                for (int k = 0; k < 3; ++k)
                    u[k] -= along * n[k];
                const Point v = {n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0]};
                std::sort(rim.begin(), rim.end(), [&](const Point &a, const Point &b)
                {
                    const double aa = std::atan2((a[0] - mid[0]) * v[0] + (a[1] - mid[1]) * v[1] + (a[2] - mid[2]) * v[2],
                                                 (a[0] - mid[0]) * u[0] + (a[1] - mid[1]) * u[1] + (a[2] - mid[2]) * u[2]);
                    const double ab = std::atan2((b[0] - mid[0]) * v[0] + (b[1] - mid[1]) * v[1] + (b[2] - mid[2]) * v[2],
                                                 (b[0] - mid[0]) * u[0] + (b[1] - mid[1]) * u[1] + (b[2] - mid[2]) * u[2]);
                    return aa < ab;
                });
                out.push_back(std::move(rim));
            }
            return true;
        }

        /// How thin a convex region is at its thinnest: the spread of its
        /// corners along each of its faces' normals, the least of them (a
        /// sheet between two planes all but parallel is that thin, however
        /// wide, and however it is tilted).
        double thinnest(const Solid &s)
        {
            double least = 1e30;
            for (const Polygon &face : s)
            {
                if (face.size() < 3)
                    continue;
                // (Newell's normal: sound for any polygon.)
                Point n = {0, 0, 0};
                for (std::size_t i = 0; i < face.size(); ++i)
                {
                    const Point &a = face[i];
                    const Point &b = face[(i + 1) % face.size()];
                    n[0] += (a[1] - b[1]) * (a[2] + b[2]);
                    n[1] += (a[2] - b[2]) * (a[0] + b[0]);
                    n[2] += (a[0] - b[0]) * (a[1] + b[1]);
                }
                const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (length < 1e-9)
                    continue;
                double low = 1e30, high = -1e30;
                for (const Polygon &other : s)
                    for (const Point &p : other)
                    {
                        const double d = (n[0] * p[0] + n[1] * p[1] + n[2] * p[2]) / length;
                        low = std::min(low, d);
                        high = std::max(high, d);
                    }
                least = std::min(least, high - low);
            }
            return least;
        }

        /// The solid of the clip hull from `node` down, within `region`: its
        /// corners' bounds, into lo/hi (`any` once there is one). The level's
        /// own clip nodes and planes, read as the game reads them
        /// (planeDistance): along an axis, that coordinate; else the normal.
        /// `near`: the model's box grown by the player and 64 units more. A
        /// solid region counts in full within it; beyond it, a slice of
        /// kSlice units at a time, and only a slice at least 2 units thick
        /// (thinnest): a hull's bevels make wedges and sheets between planes
        /// all but parallel that run on, thinner and thinner, for thousands
        /// of units, where nothing can stand -- while a brush grown by the
        /// player is never that thin anywhere.
        void solidBounds(const CookedLevel &level, int node, const Solid &region, const Point &nearLo,
                         const Point &nearHi, bool &any, Point &lo, Point &hi, int depth)
        {
            if (node < 0)
            {
                if (node != kContentsSolid)
                    return;
                constexpr double kSlice = 32;
                const auto boundsOf = [](const Solid &s, Point &bl, Point &bh)
                {
                    bool first = true;
                    for (const Polygon &face : s)
                        for (const Point &p : face)
                        {
                            for (int k = 0; k < 3; ++k)
                            {
                                bl[k] = first || p[k] < bl[k] ? p[k] : bl[k];
                                bh[k] = first || p[k] > bh[k] ? p[k] : bh[k];
                            }
                            first = false;
                        }
                };
                const auto take = [&](const Point &bl, const Point &bh)
                {
                    for (int k = 0; k < 3; ++k)
                    {
                        lo[k] = any ? std::min(lo[k], bl[k]) : bl[k];
                        hi[k] = any ? std::max(hi[k], bh[k]) : bh[k];
                    }
                    any = true;
                };
                Point rl, rh;
                boundsOf(region, rl, rh);
                // Within the near box: all of it (its box, clamped there).
                {
                    Point bl = rl, bh = rh;
                    bool there = true;
                    for (int k = 0; k < 3; ++k)
                    {
                        bl[k] = std::max(bl[k], nearLo[k]);
                        bh[k] = std::min(bh[k], nearHi[k]);
                        there = there && bl[k] <= bh[k];
                    }
                    if (there)
                        take(bl, bh);
                }
                // Beyond it, each way: slice by slice.
                for (int k = 0; k < 3; ++k)
                {
                    for (int way = 0; way < 2; ++way)
                    {
                        const double from = way == 0 ? nearHi[k] : nearLo[k];
                        const double to = way == 0 ? rh[k] : rl[k];
                        if (way == 0 ? to <= from : to >= from)
                            continue;
                        Point axis = {0, 0, 0};
                        axis[k] = 1;
                        for (double at = from; way == 0 ? at < to : at > to; at += way == 0 ? kSlice : -kSlice)
                        {
                            const double a = way == 0 ? at : at - kSlice, b = way == 0 ? at + kSlice : at;
                            Solid lower, slice;
                            if (!cutSolid(region, axis, a, 0, lower) || !cutSolid(lower, axis, b, 1, slice))
                                continue;
                            if (thinnest(slice) < 2.0)
                                continue;
                            Point bl, bh;
                            boundsOf(slice, bl, bh);
                            take(bl, bh);
                        }
                    }
                }
                return;
            }
            if (depth > 256 || node >= static_cast<int>(level.clipNodes.size()))
            {
                // (Deeper than any map goes: all of the region, to be safe.)
                solidBounds(level, kContentsSolid, region, nearLo, nearHi, any, lo, hi, depth);
                return;
            }
            const ClipNode &clip = level.clipNodes[static_cast<std::size_t>(node)];
            const Plane &plane = level.planes[clip.plane];
            const std::uint8_t type = level.planeTypes[clip.plane];
            Point n = {0, 0, 0};
            if (type < kPlaneOther)
                n[type] = 1.0;
            else
                for (int k = 0; k < 3; ++k)
                    n[k] = static_cast<double>(plane.normal[k]) / static_cast<double>(1 << kNormalShift);
            const double d = static_cast<double>(plane.dist) / static_cast<double>(kFxOne);
            for (int side = 0; side < 2; ++side)
            {
                Solid part;
                if (cutSolid(region, n, d, side, part))
                    solidBounds(level, clip.children[side], part, nearLo, nearHi, any, lo, hi, depth + 1);
            }
        }

        /// How far (whole units, and one more) model `model`'s clip hulls
        /// reach past its box, the player's size taken off: at most
        /// kBrushReachMost.
        int clipReach(const CookedLevel &level, int model)
        {
            const Model &m = level.models[static_cast<std::size_t>(model)];
            constexpr double kLook = kBrushReachMost + 64;
            int most = 0;
            const std::int32_t roots[2] = {m.clipStanding, m.clipCrouched};
            const double high[2] = {36, 18};
            for (int h = 0; h < 2; ++h)
            {
                if (roots[h] < 0)
                    continue;
                const double half[3] = {16, 16, high[h]};
                Point a, b;
                for (int k = 0; k < 3; ++k)
                {
                    a[k] = m.mins[k] - kLook - half[k];
                    b[k] = m.maxs[k] + kLook + half[k];
                }
                const Solid box = {
                    {{a[0], a[1], a[2]}, {a[0], b[1], a[2]}, {b[0], b[1], a[2]}, {b[0], a[1], a[2]}},
                    {{a[0], a[1], b[2]}, {b[0], a[1], b[2]}, {b[0], b[1], b[2]}, {a[0], b[1], b[2]}},
                    {{a[0], a[1], a[2]}, {b[0], a[1], a[2]}, {b[0], a[1], b[2]}, {a[0], a[1], b[2]}},
                    {{a[0], b[1], a[2]}, {a[0], b[1], b[2]}, {b[0], b[1], b[2]}, {b[0], b[1], a[2]}},
                    {{a[0], a[1], a[2]}, {a[0], a[1], b[2]}, {a[0], b[1], b[2]}, {a[0], b[1], a[2]}},
                    {{b[0], a[1], a[2]}, {b[0], b[1], a[2]}, {b[0], b[1], b[2]}, {b[0], a[1], b[2]}},
                };
                Point nearLo, nearHi;
                for (int k = 0; k < 3; ++k)
                {
                    nearLo[k] = m.mins[k] - half[k] - 64;
                    nearHi[k] = m.maxs[k] + half[k] + 64;
                }
                bool any = false;
                Point lo = {0, 0, 0}, hi = {0, 0, 0};
                solidBounds(level, roots[h], box, nearLo, nearHi, any, lo, hi, 0);
                if (!any)
                    continue;
                for (int k = 0; k < 3; ++k)
                {
                    const double below = m.mins[k] - (lo[k] + half[k]);
                    const double above = (hi[k] - half[k]) - m.maxs[k];
                    const int reach = static_cast<int>(std::ceil(std::max(below, above) - 1e-3));
                    most = std::max(most, reach);
                }
            }
            if (most <= 0)
                return 0;
            return most + 1 > kBrushReachMost ? kBrushReachMost : most + 1;
        }

        /// The floor under `feet` -- the world's face that looks up, at most
        /// `deepest` below, with the point inside it -- and where on it, in
        /// its texture; nullptr: none, or it has no light.
        const BspFace *floorUnder(const BspFile &bsp, const double *feet, double deepest, double &s, double &t)
        {
            if (bsp.models.empty())
                return nullptr;
            const BspModel &world = bsp.models[0];
            const BspFace *best = nullptr;
            double bestGap = 1e30;
            for (int f = world.firstFace; f < world.firstFace + world.faceCount; ++f)
            {
                const BspFace &face = bsp.faces[static_cast<std::size_t>(f)];
                const BspPlane &plane = bsp.planes[face.plane];
                const double sign = face.side ? -1.0 : 1.0;
                const double n[3] = {plane.normal[0] * sign, plane.normal[1] * sign, plane.normal[2] * sign};
                if (n[2] < 0.7 || face.edgeCount < 3)
                    continue;
                const double dist = plane.dist * sign;
                const double z = (dist - n[0] * feet[0] - n[1] * feet[1]) / n[2];
                const double gap = feet[2] - z;
                if (gap < -2.0 || gap > deepest || gap >= bestGap)
                    continue;
                // (Inside it, seen from above: on the same side of each
                // edge, the face's vertices going round the one way.)
                bool inside = true;
                int turn = 0;
                for (int i = 0; i < face.edgeCount && inside; ++i)
                {
                    const BspVertex &a = bsp.faceVertex(face, i);
                    const BspVertex &b = bsp.faceVertex(face, (i + 1) % face.edgeCount);
                    const double cross = (b.point[0] - a.point[0]) * (feet[1] - a.point[1]) -
                                         (b.point[1] - a.point[1]) * (feet[0] - a.point[0]);
                    const int side = cross > 1e-6 ? 1 : (cross < -1e-6 ? -1 : 0);
                    if (side != 0 && turn != 0 && side != turn)
                        inside = false;
                    if (side != 0)
                        turn = side;
                }
                if (!inside)
                    continue;
                best = &face;
                bestGap = gap;
            }
            if (best == nullptr || best->lightOfs < 0)
                return nullptr;
            const BspTexInfo &ti = bsp.texInfos[static_cast<std::size_t>(best->texInfo)];
            const double at[3] = {feet[0], feet[1], feet[2] - bestGap};
            s = at[0] * ti.vecs[0][0] + at[1] * ti.vecs[0][1] + at[2] * ti.vecs[0][2] + ti.vecs[0][3];
            t = at[0] * ti.vecs[1][0] + at[1] * ti.vecs[1][1] + at[2] * ti.vecs[1][2] + ti.vecs[1][3];
            return best;
        }

        /// The level (kActorLightLevel) of an actor who stays at `feet`: a
        /// tint when the floor there is lit in one strong colour, as the game
        /// lights a model by the floor under it; else `plain`.
        std::uint8_t tintUnder(const BspFile &bsp, const LightBake &light, const double *feet, std::uint8_t plain)
        {
            double s = 0, t = 0;
            const BspFace *floor = floorUnder(bsp, feet, 64.0, s, t);
            if (floor == nullptr)
                return plain;
            const Rgb rgb = light.sample(*floor, s, t);
            const int channels[3] = {rgb.r, rgb.g, rgb.b};
            const int most = std::max({channels[0], channels[1], channels[2]});
            const int least = std::min({channels[0], channels[1], channels[2]});
            if (most < 24 || least * 3 >= most)
                return plain;
            std::uint8_t tint = 0;
            for (int k = 0; k < 3; ++k)
            {
                if (channels[k] * 2 >= most)
                    tint |= static_cast<std::uint8_t>(1u << k);
            }
            return tint;
        }

        /// The light that changes -- switched (style 32 on) or flickering by
        /// itself (1 to 12) -- that lights the floor under `feet` most, or
        /// -1: what a roach measures as the light it stands in
        /// (GETENTITYILLUM), as far as that can change.
        int changingStyleUnder(const BspFile &bsp, const LightBake &light, const double *feet)
        {
            double s = 0, t = 0;
            const BspFace *best = floorUnder(bsp, feet, 24.0, s, t);
            if (best == nullptr)
                return -1;
            int style = -1, most = 4; // (a glimmer is no light to run from)
            for (int layer = 0; layer < 4; ++layer)
            {
                const int which = best->styles[layer];
                if (which == 255)
                    break;
                if (which < 1 || which >= kLightStyles)
                    continue;
                const Rgb rgb = light.sampleLayers(*best, s, t, 1u << layer);
                const int bright = std::max({static_cast<int>(rgb.r), static_cast<int>(rgb.g), static_cast<int>(rgb.b)});
                if (bright > most)
                {
                    most = bright;
                    style = which;
                }
            }
            return style;
        }

        /// The game's rule for what is drawn as liquid: the name.
        bool liquidName(const std::string &name)
        {
            return !name.empty() && (name[0] == '!' || name.rfind("water", 0) == 0);
        }

        /// For each leaf of the map, the texture (into bsp.textures) whose
        /// fog the game lays over the view while the eye is in it, or -1.
        /// In the world: the liquid leaf nearest it in the tree that has a
        /// liquid surface -- its own, else one under its parent, else under
        /// its parent's parent, and so on (the GL renderer's search). In a
        /// brush of liquid (func_water, `liquidModels`): the first liquid
        /// surface of its own model, for all its leaves but the shared
        /// solid one.
        std::vector<int> liquidLeafTextures(const BspFile &bsp, const std::vector<int> &liquidModels)
        {
            std::vector<int> out(bsp.leaves.size(), -1);
            const int nodes = static_cast<int>(bsp.nodes.size());
            const int leaves = static_cast<int>(bsp.leaves.size());
            auto liquid = [](int contents)
            { return contents == kContentsWater || contents == kContentsSlime || contents == kContentsLava; };
            auto faceTexture = [&](int face) -> int
            {
                if (face < 0 || face >= static_cast<int>(bsp.faces.size()))
                    return -1;
                const int info = bsp.faces[face].texInfo;
                if (info < 0 || info >= static_cast<int>(bsp.texInfos.size()))
                    return -1;
                const int tex = bsp.texInfos[info].miptex;
                return tex >= 0 && tex < static_cast<int>(bsp.textures.size()) && liquidName(bsp.textures[tex].name)
                           ? tex
                           : -1;
            };
            auto leafTexture = [&](int leaf) -> int
            {
                const BspLeaf &l = bsp.leaves[leaf];
                if (!liquid(l.contents))
                    return -1;
                for (int k = 0; k < l.markSurfaceCount; ++k)
                {
                    const std::size_t at = static_cast<std::size_t>(l.firstMarkSurface) + k;
                    if (at < bsp.markSurfaces.size())
                        if (const int tex = faceTexture(bsp.markSurfaces[at]); tex >= 0)
                            return tex;
                }
                return -1;
            };
            // (Children as the tree has them: a node, or -(leaf + 1).)
            std::vector<int> nodeParent(nodes, -1), leafParent(leaves, -1);
            for (int n = 0; n < nodes; ++n)
                for (const std::int16_t child : bsp.nodes[n].children)
                {
                    if (child >= 0 && child < nodes)
                        nodeParent[child] = n;
                    else if (child < 0 && -1 - child < leaves)
                        leafParent[-1 - child] = n;
                }
            // Down from `child`, skipping `ignore` (encoded as a child).
            std::function<int(int)> down = [&](int child) -> int
            {
                if (child < 0)
                {
                    const int leaf = -1 - child;
                    return leaf < leaves && bsp.leaves[leaf].contents != kContentsSolid ? leafTexture(leaf) : -1;
                }
                if (child >= nodes)
                    return -1;
                for (const std::int16_t next : bsp.nodes[child].children)
                    if (const int tex = down(next); tex >= 0)
                        return tex;
                return -1;
            };
            const int worldLeaves = bsp.models.empty() ? 0 : bsp.models[0].visLeafs + 1;
            for (int leaf = 1; leaf < worldLeaves && leaf < leaves; ++leaf)
            {
                if (!liquid(bsp.leaves[leaf].contents))
                    continue;
                int node = leafParent[leaf];
                int ignore = 0x7FFFFFFF; // (the first step looks at the leaf itself too)
                int found = -1;
                while (node >= 0 && found < 0)
                {
                    for (const std::int16_t child : bsp.nodes[node].children)
                    {
                        if (child == ignore)
                            continue;
                        if ((found = down(child)) >= 0)
                            break;
                    }
                    ignore = node;
                    node = nodeParent[node];
                }
                out[leaf] = found;
            }
            for (const int m : liquidModels)
            {
                if (m <= 0 || m >= static_cast<int>(bsp.models.size()))
                    continue;
                const BspModel &model = bsp.models[m];
                int tex = -1;
                for (int f = 0; f < model.faceCount && tex < 0; ++f)
                    tex = faceTexture(model.firstFace + f);
                if (tex < 0)
                    continue;
                std::vector<int> todo = {model.headNode[0]};
                while (!todo.empty())
                {
                    const int child = todo.back();
                    todo.pop_back();
                    if (child < 0)
                    {
                        const int leaf = -1 - child;
                        if (leaf > 0 && leaf < leaves && bsp.leaves[leaf].contents != kContentsEmpty)
                            out[leaf] = tex;
                        continue;
                    }
                    if (child < nodes)
                        for (const std::int16_t next : bsp.nodes[child].children)
                            todo.push_back(next);
                }
            }
            return out;
        }
    } // namespace

    bool cookLevel(const BspFile &bsp, const CookOptions &options, const TexturePlan &plan,
                   CookedLevel &level, CookReport &report, std::string &error)
    {
        level = CookedLevel();
        report = CookReport();
        // Stopped (Stop.hpp): between two faces as they are lit, and between
        // the long steps after. What it leaves half done is not a level.
        const auto stopped = [&]
        {
            if (!stopAsked())
                return false;
            error = "stopped";
            return true;
        };

        std::vector<Entity> entities;
        if (!parseEntities(bsp.entities, entities, error))
            return false;
        standInEntities(entities);
        addStartDark(entities);
        addStartMusic(entities);
        addHungerEnd(entities);
        if (options.heavyMap)
            report.joinedGlows = thinGlows(bsp, entities);

        // The cooked format indexes these with 16 bits.
        if (bsp.faces.size() > 0xFFFF || bsp.nodes.size() > 0x7FFF ||
            bsp.leaves.size() > 0x7FFF || bsp.clipNodes.size() > 0x7FFF ||
            bsp.models.size() > 0xFFFF)
        {
            error = "the map is too large for the cooked level format";
            return false;
        }

        const BspModel &world = bsp.models[0];
        for (int a = 0; a < 3; ++a)
        {
            level.mins[a] = clampI16(std::floor(world.mins[a]));
            level.maxs[a] = clampI16(std::ceil(world.maxs[a]));
        }
        level.visLeafCount = static_cast<std::uint16_t>(bsp.visLeafCount());

        PlaneTable planes(bsp);
        const LightBake light(bsp, entities, options.lightScale, options.lightPower);

        const std::vector<BrushInfo> brushes = analyseBrushes(bsp, entities);
        const std::vector<const BrushInfo *> brushOwner = brushOfModel(bsp, brushes);
        // (Of a map too heavy as it is: which brush entities are drawn as
        // the world's own. HeavyMaps.hpp.)
        const std::vector<char> merged =
            options.heavyMap ? mergedModels(bsp, entities, brushes) : std::vector<char>(bsp.models.size(), 0);
        // The light of each corner, fitted to its face's lightmap
        // (LightFit.hpp): of the world, and of each brush entity that is
        // drawn lit, where it was put.
        static const double kWorldOrigin[3] = {0, 0, 0};
        std::vector<const double *> litOrigins(bsp.models.size(), nullptr);
        for (std::size_t m = 0; m < bsp.models.size(); ++m)
        {
            const BrushInfo *owner = brushOwner[m];
            if (m == 0)
                litOrigins[m] = kWorldOrigin;
            else if (owner != nullptr && owner->drawn() && !owner->fullBright() &&
                     owner->renderClass != RenderClass::Colour)
                litOrigins[m] = owner->origin;
        }
        const LightFit fitted(bsp, light, litOrigins);

        // --- Textures: only the ones a drawn face names, in the form it
        // wears them (kFormOpaque, kFormHoles, kFormLight). A '{' texture can
        // be in the table twice.
        constexpr int kFormOpaque = 0, kFormHoles = 1, kFormLight = 2;
        std::map<std::tuple<int, int, bool>, int> textureRemap;
        auto sizesOf = [&](int form) -> const std::vector<TextureSize> &
        {
            return form == kFormLight ? plan.lightSizes : form == kFormHoles ? plan.alphaSizes : plan.sizes;
        };
        auto sizeOf = [&](int bspTexture, int form)
        {
            const std::vector<TextureSize> &sizes = sizesOf(form);
            const BspTexture &src = bsp.textures[bspTexture];
            return sizes.empty() ? defaultTextureSize(src.width, src.height) : sizes[bspTexture];
        };
        auto addTexture = [&](int bspTexture, int form)
        {
            const bool a3i5 = form != kFormOpaque;
            const BspTexture &src = bsp.textures[bspTexture];
            const TextureSize size = sizeOf(bspTexture, form);
            TextureRef ref{};
            std::strncpy(ref.name, src.name.c_str(), sizeof(ref.name) - 1);
            ref.width = size.width;
            ref.height = size.height;
            ref.sourceWidth = static_cast<std::uint16_t>(src.width);
            ref.sourceHeight = static_cast<std::uint16_t>(src.height);
            // (A liquid's coordinates are 64 to the texture, whatever its
            // size, as the game draws them: WaterGrid.hpp.)
            if (isWarpedTexture(src.name))
                ref.sourceWidth = ref.sourceHeight = hldata::kWaterRepeat;
            if (!src.name.empty() && src.name[0] == '{')
                ref.flags |= kTextureColourKey;
            if (a3i5)
                ref.flags |= kTextureA3I5;
            if (form == kFormLight)
                ref.flags |= kTextureLight;
            if (!a3i5 && !plan.streamed.empty() && plan.streamed[bspTexture])
                ref.flags |= kTextureStreamed;
            // (Twice as fine on a DSi: its file beside this one. On the
            // sides its picture has that much on: the others kept.)
            if (!a3i5 && static_cast<std::size_t>(bspTexture) < plan.finerSizes.size() &&
                plan.finerSizes[bspTexture].width != 0)
            {
                const TextureSize &finer = plan.finerSizes[bspTexture];
                ref.flags |= kTextureDsiFiner;
                if (finer.width == ref.width)
                    ref.flags |= kTextureDsiFinerKeepS;
                if (finer.height == ref.height)
                    ref.flags |= kTextureDsiFinerKeepT;
            }
            // The game's own rule for what is drawn as liquid: the name.
            if (!src.name.empty() && (src.name[0] == '!' || src.name.rfind("water", 0) == 0))
                ref.flags |= kTextureLiquid;
            // What it is made of, for the sound of a step on it.
            if (options.materials != nullptr)
                ref.flags |= static_cast<std::uint32_t>(options.materials->of(src.name)) << kTextureMaterialShift;
            ref.frames = 1;
            ref.other = kNoTexture;
            ref.average = 0x7FFF;
            // (How much smaller a guest has it: halvings of each side.)
            if (!a3i5 && options.guestPlan != nullptr &&
                static_cast<std::size_t>(bspTexture) < options.guestPlan->sizes.size())
            {
                const TextureSize guest = options.guestPlan->sizes[bspTexture];
                int across = 0, down = 0;
                while (guest.width != 0 && (size.width >> across) > guest.width && across < 15)
                    ++across;
                while (guest.height != 0 && (size.height >> down) > guest.height && down < 15)
                    ++down;
                ref.guestHalvings = static_cast<std::uint8_t>(across | down << 4);
            }
            level.textures.push_back(ref);
            return static_cast<std::uint16_t>(level.textures.size() - 1);
        };
        // A texture that is one picture of several goes in with the rest of
        // its cycle straight after it, and its other face after those: what
        // a surface names is the first, and the console shows whichever is
        // due (TextureCache).
        // (A "scroll" texture on a conveyor slides with its belt; the same
        // texture on anything else stays still, as in the game, where the
        // speed is the entity's. So it may be in the table twice.)
        auto useTexture = [&](int bspTexture, int form, bool belt)
        {
            const TextureFamily family = textureFamily(bsp, bspTexture);
            belt = belt && bsp.textures[bspTexture].name.rfind("scroll", 0) == 0;
            const auto key = std::make_tuple(family.frames[0], form, belt);
            const auto found = textureRemap.find(key);
            if (found != textureRemap.end())
                return static_cast<std::uint16_t>(found->second);
            const std::uint16_t first = addTexture(family.frames[0], form);
            textureRemap[key] = first;
            if (belt)
                level.textures[first].flags |= kTextureScroll;
            for (std::size_t n = 1; n < family.frames.size(); ++n)
                addTexture(family.frames[n], form);
            level.textures[first].frames = static_cast<std::uint8_t>(family.frames.size());
            if (!family.other.empty())
            {
                const std::uint16_t other = addTexture(family.other[0], form);
                for (std::size_t n = 1; n < family.other.size(); ++n)
                    addTexture(family.other[n], form);
                level.textures[first].other = other;
                level.textures[first].otherFrames = static_cast<std::uint8_t>(family.other.size());
            }
            return first;
        };

        // --- Surfaces. Each model's drawn faces become mesh faces, are merged
        // and thinned where that is provably invisible, and are then grouped
        // by plane and texture: one group, one surface. Groups are stored
        // sorted by texture, so that walking surfaces in index order changes
        // texture as rarely as possible. The world comes first because it is
        // model 0.
        std::vector<int> surfaceOfFace(bsp.faces.size(), kNone);
        bool clampedTexCoords = false;

        // Faces may share a group only with the same texture MAPPING, which is
        // more than the same texture: two texinfos are one mapping when their
        // vectors and texture agree.
        std::vector<int> mappingOf(bsp.texInfos.size());
        for (std::size_t i = 0; i < bsp.texInfos.size(); ++i)
        {
            mappingOf[i] = static_cast<int>(i);
            for (std::size_t j = 0; j < i; ++j)
            {
                if (bsp.texInfos[j].miptex == bsp.texInfos[i].miptex &&
                    std::memcmp(bsp.texInfos[j].vecs, bsp.texInfos[i].vecs,
                                sizeof(bsp.texInfos[i].vecs)) == 0)
                {
                    mappingOf[i] = mappingOf[j];
                    break;
                }
            }
        }

        // The first leaf that lists each face: what a world face is grouped
        // by (CookOptions::groupByLeaf).
        std::vector<int> faceLeaf(bsp.faces.size(), 0);
        {
            for (std::size_t leaf = bsp.leaves.size(); leaf-- > 1;)
            {
                const BspLeaf &l = bsp.leaves[leaf];
                for (int k = 0; k < l.markSurfaceCount; ++k)
                {
                    const std::uint32_t face = bsp.markSurfaces[l.firstMarkSurface + k];
                    if (face < faceLeaf.size())
                        faceLeaf[face] = static_cast<int>(leaf);
                }
            }
        }
        // The faces drawn as the world's: its own, and those of the brushes
        // that are part of it, with the brush each is of. Those are listed by
        // the leaves they are met in, which the map does not say.
        std::vector<int> worldList;
        std::vector<const BrushInfo *> wornBy(bsp.faces.size(), nullptr);
        std::vector<std::vector<int>> mergedIn(bsp.leaves.size()); // by leaf: the faces
        for (std::size_t m = 0; m < bsp.models.size(); ++m)
        {
            if (m != 0 && !merged[m])
                continue;
            for (int f = bsp.models[m].firstFace; f < bsp.models[m].firstFace + bsp.models[m].faceCount; ++f)
            {
                if (m != 0)
                {
                    const std::vector<int> leaves = leavesOfFace(bsp, bsp.faces[f]);
                    if (leaves.empty() || facesSolid(bsp, bsp.faces[f]))
                    {
                        ++report.buriedFaces;
                        continue;
                    }
                    wornBy[f] = brushOwner[m];
                    faceLeaf[f] = leaves[0];
                    for (const int leaf : leaves)
                        mergedIn[leaf].push_back(f);
                    ++report.mergedFaces;
                }
                worldList.push_back(f);
            }
            report.mergedBrushes += m != 0 ? 1 : 0;
        }

        // The world's floors as the DS draws them -- each polygon it is sent,
        // after the strips are made -- for a see-through sheet over them to
        // be cut along (cutOverFloors). (The world is first.)
        std::vector<MeshFace> worldFaces;

        // Where one model goes on from another in the same plane, each side
        // is given the other's corners on it (weldTJunctions), as the
        // world's sides are given each other's: a func_wall or a breakable
        // panel set flush in a wall, a window's frame -- else a crack of
        // background shows along the join. (Not where they meet at an
        // angle: a door in its frame, a box against a wall. Measured, that
        // cost 3 to 7% more of a map's polygons; in the same plane, 0.3 to
        // 2.6%.) For the brush entities that
        // stand where they were built: not one built to turn (its corners
        // are round its pivot) nor a train (it starts anywhere). One that
        // moves later only has a corner or two on a straight side then,
        // which draws the same.
        auto stands = [&](std::size_t m)
        {
            const BrushInfo *b = brushOwner[m];
            return m != 0 && !merged[m] && b != nullptr && b->drawn() && !b->hasPivot && !b->rides && b->origin[0] == 0 &&
                   b->origin[1] == 0 && b->origin[2] == 0;
        };
        std::vector<MeshEdge> entitySides;        // of every brush that stands, each way round
        std::vector<std::size_t> entitySideModel; // ... whose they are
        for (std::size_t m = 1; m < bsp.models.size(); ++m)
        {
            if (!stands(m))
                continue;
            const BspModel &src = bsp.models[m];
            for (int f = src.firstFace; f < src.firstFace + src.faceCount; ++f)
            {
                const BspFace &face = bsp.faces[f];
                const BspTexture &tex = bsp.textures[wornTexture(bsp, face)];
                if (tex.missing || isUndrawnTexture(tex.name))
                    continue;
                for (int i = 0; i < face.edgeCount; ++i)
                {
                    const float *p = bsp.faceVertex(face, i).point;
                    const float *q = bsp.faceVertex(face, (i + 1) % face.edgeCount).point;
                    const MeshPlace a{p[0], p[1], p[2]}, b{q[0], q[1], q[2]};
                    const BspPlane &plane = bsp.planes[face.plane];
                    const double sign = face.side != 0 ? -1 : 1;
                    const MeshPlace facing{sign * plane.normal[0], sign * plane.normal[1], sign * plane.normal[2]};
                    entitySides.push_back({a, b, facing});
                    entitySides.push_back({b, a, facing});
                    entitySideModel.push_back(m);
                    entitySideModel.push_back(m);
                }
            }
        }
        std::vector<MeshEdge> worldSides; // as the world was cooked (it is first), each way round

        for (std::size_t m = 0; m < bsp.models.size(); ++m)
        {
            const BspModel &src = bsp.models[m];

            // The world is drawn as it is. Any other model is drawn the way
            // the entity that owns it says -- and not at all if that entity is
            // never visible, or if nothing owns it.
            // (One that is part of the world has been drawn with it.)
            const BrushInfo *brush = brushOwner[m];
            const bool modelDrawn = m == 0 || (brush != nullptr && brush->drawn() && !merged[m]);
            const bool flatColour =
                brush != nullptr && brush->renderClass == RenderClass::Colour;
            const bool fullBright = brush != nullptr && brush->fullBright();
            // (Where it was put, to tell which of its light lies in the
            // world's solid: LightBake::sample.)
            const double zero[3] = {0, 0, 0};
            const double *placed = brush != nullptr ? brush->origin : zero;

            std::vector<MeshFace> meshFaces;
            std::map<std::tuple<int, int, int, int, int, int>, int> keys; // (plane, side, mapping, texture, leaf, lamp) -> key
            std::vector<int> keyPlane, keySide, keyTexture;
            std::vector<char> keyForm;
            std::vector<int> faceList = m == 0 ? worldList : std::vector<int>();
            for (int f = src.firstFace; m != 0 && !merged[m] && f < src.firstFace + src.faceCount; ++f)
                faceList.push_back(f);
            for (const int f : faceList)
            {
                if (stopped())
                    return false;
                const BspFace &face = bsp.faces[f];
                const BrushInfo *const worn = m == 0 ? wornBy[f] : brush;
                // (What it wears: one of a '-' texture's variants, by where
                // the face is.)
                const int bspTexture = wornTexture(bsp, face);
                const BspTexture &tex = bsp.textures[bspTexture];
                const bool holes = worn != nullptr && worn->cutsHoles() && !tex.name.empty() &&
                                   tex.name[0] == '{';
                const int form = worn != nullptr && worn->asLight() ? kFormLight
                                 : holes                              ? kFormHoles
                                                                      : kFormOpaque;
                const bool planned = flatColour || sizesOf(form).empty() || sizesOf(form)[bspTexture].width != 0;
                if (!modelDrawn || tex.missing || isUndrawnTexture(tex.name) || !planned ||
                    (m != 0 && isWarpedTexture(tex.name) && !shownAsLiquidTop(bsp, src, face)))
                {
                    ++report.droppedFaces;
                    continue;
                }

                MeshFace mesh;
                mesh.sources = {f};
                // (A small face a switched light falls on -- a lamp, a lit
                // board -- keeps to itself: merged into its neighbours, it
                // would lose the corners its light is given at.)
                bool lamp = false;
                for (int layer = 0; layer < 4 && face.styles[layer] != 255; ++layer)
                    lamp = lamp || (face.styles[layer] >= kSwitchedStyleFirst && face.styles[layer] < kLightStyles);
                if (lamp)
                {
                    const LightExtents lx = light.extents(face);
                    lamp = lx.width * lx.height <= kLampSamples;
                }
                const auto keyId = std::make_tuple(static_cast<int>(face.plane),
                                                   face.side != 0 ? 1 : 0,
                                                   mappingOf[face.texInfo], bspTexture * 4 + form,
                                                   m == 0 && options.groupByLeaf ? faceLeaf[f] : 0, lamp ? f : -1);
                auto found = keys.find(keyId);
                if (found == keys.end())
                {
                    found = keys.insert({keyId, static_cast<int>(keyPlane.size())}).first;
                    keyPlane.push_back(face.plane);
                    keySide.push_back(face.side != 0 ? 1 : 0);
                    keyTexture.push_back(bspTexture);
                    keyForm.push_back(static_cast<char>(form));
                }
                mesh.key = found->second;
                const BspPlane &plane = bsp.planes[face.plane];
                for (int a = 0; a < 3; ++a)
                    mesh.normal[a] = face.side != 0 ? -plane.normal[a] : plane.normal[a];

                mesh.points.resize(face.edgeCount);
                for (int i = 0; i < face.edgeCount; ++i)
                {
                    FacePoint &p = mesh.points[i];
                    const float *pos = bsp.faceVertex(face, i).point;
                    for (int a = 0; a < 3; ++a)
                        p.pos[a] = pos[a];
                    light.texCoords(face, i, p.s, p.t);
                    // Blended and coloured brushes are not lit: the engine
                    // draws them at full brightness, or in their own colour.
                    Rgb c{255, 255, 255};
                    if (!fullBright && !fitted.corner(f, i, c))
                        c = light.sample(face, p.s, p.t, placed);
                    p.colour = flatColour ? brush->colour : rgb555Near(c.r, c.g, c.b);
                }
                const FaceCost baseline = faceCost(face.edgeCount);
                ++report.faces;
                report.facePolygons += baseline.polygons;
                report.faceVertices += baseline.vertices;
                meshFaces.push_back(std::move(mesh));
            }

            // A see-through sheet that can be walked through -- a puddle, a
            // spill -- lying just over the floor: cut along the floor's own
            // polygons under it, each piece kept apart from the others (its
            // own key: not merged back into one), so that the DS's depth
            // across each is out as the floor's under it is, and the floor
            // does not show through it in patches (ba_canal1's, two units
            // over its floor).
            const bool sheet = brush != nullptr && !brush->solid && !brush->hasPivot &&
                               (brush->renderClass == RenderClass::Blend || brush->renderClass == RenderClass::Colour);
            if (sheet && !worldFaces.empty())
            {
                constexpr double kSheetReach = 4; // units over the floor
                std::vector<MeshFace> cut;
                std::map<std::pair<int, int>, int> pieceKeys; // (key, floor) -> key
                for (const MeshFace &face : meshFaces)
                {
                    for (auto &piece : cutOverFloors(face, worldFaces, kSheetReach))
                    {
                        if (piece.second >= 0)
                        {
                            auto found = pieceKeys.find({face.key, piece.second});
                            if (found == pieceKeys.end())
                            {
                                found = pieceKeys.insert({{face.key, piece.second}, static_cast<int>(keyPlane.size())}).first;
                                keyPlane.push_back(keyPlane[face.key]);
                                keySide.push_back(keySide[face.key]);
                                keyTexture.push_back(keyTexture[face.key]);
                                keyForm.push_back(keyForm[face.key]);
                            }
                            piece.first.key = found->second;
                            ++report.sheetPieces;
                        }
                        cut.push_back(std::move(piece.first));
                    }
                }
                meshFaces.swap(cut);
            }

            // (The sides of what it meets: of the brushes for the world;
            // for a brush, the world's and the other brushes', round it.)
            std::vector<MeshEdge> meets;
            if (m == 0)
                meets = entitySides;
            else if (stands(m))
            {
                auto near = [&](const MeshEdge &e)
                {
                    for (int a = 0; a < 3; ++a)
                    {
                        if (e.from[a] < src.mins[a] - 1 || e.from[a] > src.maxs[a] + 1)
                            return false;
                    }
                    return true;
                };
                for (const MeshEdge &e : worldSides)
                {
                    if (near(e))
                        meets.push_back(e);
                }
                for (std::size_t i = 0; i < entitySides.size(); ++i)
                {
                    if (entitySideModel[i] != m && near(entitySides[i]))
                        meets.push_back(entitySides[i]);
                }
            }
            std::vector<MeshPlace> taken;
            report.weldedVertices += weldTJunctions(meshFaces, meets, &taken);

            if (options.guardedMerges)
            {
                OptimizeReport optimized;
                optimizeFaces(meshFaces, optimized, taken);
                report.merges += optimized.merges;
                report.removedVertices += optimized.removedVertices;
            }
            if (m == 0)
            {
                for (const MeshFace &face : meshFaces)
                {
                    const std::size_t n = face.points.size();
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        const double *p = face.points[i].pos, *q = face.points[(i + 1) % n].pos;
                        const MeshPlace a{p[0], p[1], p[2]}, b{q[0], q[1], q[2]};
                        const MeshPlace facing{face.normal[0], face.normal[1], face.normal[2]};
                        worldSides.push_back({a, b, facing});
                        worldSides.push_back({b, a, facing});
                    }
                }
            }

            std::vector<std::vector<int>> groups = groupFaces(meshFaces);
            // (What spans two leaves, for the report: none, grouped by leaf.)
            for (const std::vector<int> &group : groups)
            {
                if (m != 0)
                    break;
                int first = -1;
                bool spans = false;
                for (const int i : group)
                {
                    for (const int f : meshFaces[i].sources)
                    {
                        if (first < 0)
                            first = faceLeaf[f];
                        spans = spans || faceLeaf[f] != first;
                    }
                }
                report.surfacesSpanningLeaves += spans ? 1 : 0;
            }
            std::stable_sort(groups.begin(), groups.end(),
                             [&](const std::vector<int> &a, const std::vector<int> &b)
            {
                const int ka = meshFaces[a[0]].key;
                const int kb = meshFaces[b[0]].key;
                if (keyTexture[ka] != keyTexture[kb])
                    return keyTexture[ka] < keyTexture[kb];
                return keyPlane[ka] < keyPlane[kb];
            });

            Model model{};
            for (int a = 0; a < 3; ++a)
            {
                model.mins[a] = clampI16(std::floor(src.mins[a]));
                model.maxs[a] = clampI16(std::ceil(src.maxs[a]));
                model.origin[a] = fxFromDouble(src.origin[a]);
            }
            model.headNode = src.headNode[0];
            model.firstSurface = static_cast<std::uint16_t>(level.surfaces.size());
            model.surfaceCount = static_cast<std::uint16_t>(groups.size());
            level.models.push_back(model);

            for (const std::vector<int> &group : groups)
            {
                const int key = meshFaces[group[0]].key;
                const int bspTexture = keyTexture[key];
                const int form = keyForm[key];
                const BspTexture &tex = bsp.textures[bspTexture];
                const std::uint16_t texture =
                    flatColour ? kNoTexture
                               : useTexture(bspTexture, form, brush != nullptr && brush->className == "func_conveyor");

                std::vector<const MeshFace *> members;
                for (int index : group)
                    members.push_back(&meshFaces[index]);
                // Each face cut where its light is drawn nearest the
                // lightmap (DrawnLight.hpp), unless it is not lit.
                std::unique_ptr<DrawnMeasure> drawn;
                if (!flatColour && !fullBright)
                    drawn = std::make_unique<DrawnMeasure>(members, bsp, light, placed);
                // (A liquid at 64 of its coordinates to the texture,
                // whatever its size: the game's renderer has them so.)
                const bool warped = isWarpedTexture(tex.name);
                const std::uint32_t sourceWidth = warped ? hldata::kWaterRepeat : tex.width;
                const std::uint32_t sourceHeight = warped ? hldata::kWaterRepeat : tex.height;
                BuiltSurface built = buildGroupSurface(
                    members, sizeOf(bspTexture, form), sourceWidth, sourceHeight, drawn.get());
                if (m == 0 && meshFaces[group[0]].normal[2] > 0.7)
                {
                    std::vector<GxRun> runs;
                    std::string why;
                    if (decodeGxStream(built.words.data(), built.words.size(), runs, why))
                    {
                        auto polygon = [&](std::initializer_list<const GxVertex *> corners) {
                            MeshFace floor;
                            for (int a = 0; a < 3; ++a)
                                floor.normal[a] = meshFaces[group[0]].normal[a];
                            for (const GxVertex *v : corners)
                            {
                                FacePoint p{};
                                p.pos[0] = v->x / 4.0;
                                p.pos[1] = v->y / 4.0;
                                p.pos[2] = v->z / 4.0;
                                floor.points.push_back(p);
                            }
                            worldFaces.push_back(std::move(floor));
                        };
                        for (const GxRun &run : runs)
                        {
                            const auto &v = run.vertices;
                            if (run.type == GxPrimitive::Triangles)
                                for (std::size_t i = 0; i + 2 < v.size(); i += 3)
                                    polygon({&v[i], &v[i + 1], &v[i + 2]});
                            else if (run.type == GxPrimitive::Quads)
                                for (std::size_t i = 0; i + 3 < v.size(); i += 4)
                                    polygon({&v[i], &v[i + 1], &v[i + 2], &v[i + 3]});
                            else if (run.type == GxPrimitive::QuadStrip)
                                for (std::size_t i = 0; i + 3 < v.size(); i += 2)
                                    polygon({&v[i], &v[i + 1], &v[i + 3], &v[i + 2]});
                            else
                                for (std::size_t i = 0; i + 2 < v.size(); ++i)
                                    polygon({&v[i], &v[i + 1], &v[i + 2]});
                        }
                    }
                }
                // Light that changes reaches this surface: each of its
                // vertices gets a colour word of its own, and the level is
                // told what each changing light adds to it (LightPatch).
                std::vector<LightPatch> patches;
                bool changing = false;
                for (const MeshFace *member : members)
                {
                    for (int f : member->sources)
                        changing = changing || light.changingLayers(bsp.faces[f]) != 0;
                }
                if (changing && !flatColour && !fullBright)
                {
                    std::vector<GxRun> runs;
                    std::string why;
                    if (decodeGxStream(built.words.data(), built.words.size(), runs, why))
                    {
                        GxPacker packer;
                        packer.colourEvery(true);
                        std::vector<GxVertex *> order;
                        for (GxRun &run : runs)
                        {
                            for (GxVertex &v : run.vertices)
                            {
                                // Which of the faces this was made from the
                                // vertex is on: the one whose light map it
                                // falls in (or is nearest to).
                                const double at[3] = {v.x / 4.0, v.y / 4.0, v.z / 4.0};
                                const BspFace *best = nullptr;
                                double bestOut = 1e30, bestS = 0, bestT = 0;
                                for (const MeshFace *member : members)
                                {
                                    for (int f : member->sources)
                                    {
                                        const BspFace &face = bsp.faces[f];
                                        const BspTexInfo &ti = bsp.texInfos[face.texInfo];
                                        const double s = at[0] * ti.vecs[0][0] + at[1] * ti.vecs[0][1] +
                                                         at[2] * ti.vecs[0][2] + ti.vecs[0][3];
                                        const double t = at[0] * ti.vecs[1][0] + at[1] * ti.vecs[1][1] +
                                                         at[2] * ti.vecs[1][2] + ti.vecs[1][3];
                                        double lo[2] = {1e30, 1e30}, hi[2] = {-1e30, -1e30};
                                        for (int i = 0; i < face.edgeCount; ++i)
                                        {
                                            double st[2];
                                            light.texCoords(face, i, st[0], st[1]);
                                            for (int k = 0; k < 2; ++k)
                                            {
                                                lo[k] = std::min(lo[k], st[k]);
                                                hi[k] = std::max(hi[k], st[k]);
                                            }
                                        }
                                        const double out = std::max({lo[0] - s, s - hi[0], lo[1] - t, t - hi[1], 0.0});
                                        if (out < bestOut)
                                        {
                                            bestOut = out;
                                            best = &face;
                                            bestS = s;
                                            bestT = t;
                                        }
                                    }
                                }
                                if (best == nullptr)
                                    continue;
                                const unsigned moving = light.changingLayers(*best);
                                unsigned steady = 0;
                                for (int layer = 0; layer < 4 && best->styles[layer] != 255; ++layer)
                                {
                                    if (best->styles[layer] == 0)
                                        steady |= 1u << layer;
                                }
                                const Rgb base = light.sampleLayers(*best, bestS, bestT, steady, placed);
                                const std::uint16_t baseColour = rgb555Near(base.r, base.g, base.b);
                                // (The word is filled in once the vertices
                                // are packed: its number in order, for now.)
                                patches.push_back(LightPatch{static_cast<std::uint32_t>(order.size()), baseColour, kPatchBase, 0});
                                int now[3] = {baseColour & 31, (baseColour >> 5) & 31, (baseColour >> 10) & 31};
                                for (int layer = 0; layer < 4 && best->styles[layer] != 255; ++layer)
                                {
                                    if (!(moving & (1u << layer)) || best->styles[layer] >= kLightStyles)
                                        continue;
                                    // (A face of a few samples -- a lamp, a lit
                                    // board -- whose light falls inside it and
                                    // not on its corners: it is lit, all of it,
                                    // as its brightest sample is. Corners alone
                                    // would leave it dark.)
                                    double ls = bestS, lt = bestT;
                                    std::uint16_t from = baseColour;
                                    const LightExtents lx = light.extents(*best);
                                    if (lx.width * lx.height <= kLampSamples && light.brightest(*best, layer, ls, lt))
                                    {
                                        const Rgb under = light.sampleLayers(*best, ls, lt, steady, placed);
                                        from = rgb555Near(under.r, under.g, under.b);
                                    }
                                    const Rgb with = light.sampleLayers(*best, ls, lt, steady | (1u << layer), placed);
                                    const std::uint16_t lit = rgb555Near(with.r, with.g, with.b);
                                    const int more[3] = {std::max(0, (lit & 31) - (from & 31)),
                                                         std::max(0, ((lit >> 5) & 31) - ((from >> 5) & 31)),
                                                         std::max(0, ((lit >> 10) & 31) - ((from >> 10) & 31))};
                                    if (more[0] == 0 && more[1] == 0 && more[2] == 0)
                                        continue;
                                    patches.push_back(LightPatch{static_cast<std::uint32_t>(order.size()),
                                                                 static_cast<std::uint16_t>(more[0] | more[1] << 5 | more[2] << 10),
                                                                 best->styles[layer], 0});
                                    if (light.styleIsOn(best->styles[layer]))
                                    {
                                        for (int c = 0; c < 3; ++c)
                                            now[c] = std::min(31, now[c] + more[c]);
                                    }
                                }
                                // (As the map starts, by the same sum the
                                // console will do.)
                                v.colour = static_cast<std::uint16_t>(now[0] | now[1] << 5 | now[2] << 10);
                                order.push_back(&v);
                            }
                        }
                        for (GxRun &run : runs)
                        {
                            packer.begin(run.type);
                            for (const GxVertex &v : run.vertices)
                                packer.vertex(v);
                        }
                        built.words = packer.finish();
                        const std::vector<std::uint32_t> &where = packer.colourWords();
                        // A vertex nothing changing reaches needs no record.
                        std::vector<LightPatch> kept;
                        for (std::size_t n = 0; n < patches.size(); ++n)
                        {
                            const bool alone = patches[n].style == kPatchBase &&
                                               (n + 1 == patches.size() || patches[n + 1].style == kPatchBase);
                            if (alone || patches[n].word >= where.size())
                                continue;
                            LightPatch patch = patches[n];
                            patch.word = where[patch.word];
                            kept.push_back(patch);
                        }
                        patches = std::move(kept);
                    }
                }
                // What was sent must cover the faces it was made from. Held
                // group by group, on the grid, and one way only: a face a
                // fraction of a unit wide can fold over itself when snapped
                // and come out as slightly MORE than its outline encloses,
                // which nobody will see; less is a piece left out.
                double want = 0;
                for (const MeshFace *face : members)
                {
                    double sum[3] = {0, 0, 0};
                    auto grid = [](double v) { return std::round(v * 4) / 4; };
                    const std::size_t n = face->points.size();
                    for (std::size_t k = 1; k + 1 < n; ++k)
                    {
                        double e1[3], e2[3];
                        for (int a = 0; a < 3; ++a)
                        {
                            e1[a] = grid(face->points[k].pos[a]) - grid(face->points[0].pos[a]);
                            e2[a] = grid(face->points[k + 1].pos[a]) - grid(face->points[0].pos[a]);
                        }
                        sum[0] += e1[1] * e2[2] - e1[2] * e2[1];
                        sum[1] += e1[2] * e2[0] - e1[0] * e2[2];
                        sum[2] += e1[0] * e2[1] - e1[1] * e2[0];
                    }
                    const double area =
                        0.5 * std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
                    // A face about half a unit wide or less is not held to
                    // account: on the grid it is a line with a kink in it, and
                    // whether the kink is drawn makes no picture.
                    double around = 0;
                    for (std::size_t k = 0; k < n; ++k)
                    {
                        double d2 = 0;
                        for (int a = 0; a < 3; ++a)
                        {
                            const double d = grid(face->points[(k + 1) % n].pos[a]) -
                                             grid(face->points[k].pos[a]);
                            d2 += d * d;
                        }
                        around += std::sqrt(d2);
                    }
                    if (area >= 0.3 * around)
                        want += area;
                }
                report.sourceArea += want;
                if (want - built.area > 0.5)
                    report.lostArea += want - built.area;
                if (built.outOfRange)
                {
                    error = "the map reaches beyond +-8191 units, which a DS vertex cannot hold";
                    return false;
                }
                if (built.polygons > 0xFFFF || built.vertices > 0xFFFF ||
                    built.words.size() > 0xFFFF || level.surfaces.size() >= 0xFFFF)
                {
                    error = "a group of faces is too large for one surface";
                    return false;
                }
                clampedTexCoords = clampedTexCoords || built.texCoordsClamped;

                // A DSi's light laid over it, where light its corners cannot
                // carry falls inside its faces (LightRefine.hpp): steady light
                // only -- a LightPatch names words of the plain run, and the
                // overlay's light would not change with it.
                if (!changing && !warped && !flatColour && !fullBright && options.dsiRefine)
                {
                    auto texelsOf = [](const MeshFace &f)
                    {
                        double size = 0;
                        const std::vector<FacePoint> &p = f.points;
                        for (std::size_t k = 1; k + 1 < p.size(); ++k)
                            size += std::fabs((p[k].s - p[0].s) * (p[k + 1].t - p[0].t) - (p[k + 1].s - p[0].s) * (p[k].t - p[0].t)) / 2;
                        return size;
                    };
                    const LightRefine how;
                    bool needs = false;
                    double wrong = 0, texels = 0;
                    for (const MeshFace *member : members)
                    {
                        const double off = cornerLightError(*member, bsp, light, placed);
                        const double size = texelsOf(*member);
                        needs = needs || (member->points.size() >= 3 && off > how.limit);
                        wrong += off * size;
                        texels += size;
                    }
                    const LightOverlay overlay =
                        needs ? lightOverlay(members, bsp, light, placed, how) : LightOverlay();
                    const double left = overlay.error * texels;
                    if (!overlay.pieces.empty() && left < wrong)
                    {
                        std::vector<const MeshFace *> pieces;
                        for (const MeshFace &piece : overlay.pieces)
                            pieces.push_back(&piece);
                        const BuiltSurface over = buildGroupSurface(pieces, sizeOf(bspTexture, form), tex.width, tex.height);
                        if (!over.outOfRange && over.polygons > 0 && over.words.size() <= 0xFFFF &&
                            built.polygons + over.polygons <= 0xFFFF && built.vertices + over.vertices <= 0xFFFF)
                        {
                            CookedLevel::FineSurface entry;
                            entry.surface = static_cast<std::uint16_t>(level.surfaces.size());
                            entry.words = over.words;
                            entry.polygons = over.polygons;
                            entry.vertices = over.vertices;
                            entry.worth = (wrong - left) / over.polygons;
                            entry.before = wrong;
                            entry.after = left;
                            entry.texels = texels;
                            level.dsiFine.push_back(std::move(entry));
                        }
                    }
                }

                // A liquid cut on the game's grid, for water that ripples:
                // steady light only, as the DSi's overlay (a LightPatch names
                // words of the plain run).
                if (warped && !changing && !flatColour && texture != kNoTexture)
                {
                    CookedLevel::WaterRun run;
                    run.surface = static_cast<std::uint16_t>(level.surfaces.size());
                    if (buildWaterSurface(members, sizeOf(bspTexture, form), run))
                    {
                        report.waterSurfaces += 1;
                        report.waterPolygons += run.polygons - built.polygons;
                        report.waterVertices += run.vertices - built.vertices;
                        level.water.push_back(std::move(run));
                    }
                    else
                        report.waterRefused += 1;
                }

                Surface surface{};
                surface.gxOfs = static_cast<std::uint32_t>(level.gxStream.size());
                surface.gxWords = static_cast<std::uint16_t>(built.words.size());
                surface.planeRef = planes.use(keyPlane[key]);
                if (keySide[key] != 0)
                    surface.planeRef |= kSurfacePlaneBack;
                for (int a = 0; a < 3; ++a)
                    surface.center[a] = built.center[a];
                surface.radius = built.radius;
                surface.texture = texture;
                surface.polygons = static_cast<std::uint16_t>(built.polygons);
                surface.vertices = static_cast<std::uint16_t>(built.vertices);

                for (const MeshFace *member : members)
                {
                    for (int f : member->sources)
                        surfaceOfFace[f] = static_cast<int>(level.surfaces.size());
                }
                level.surfaces.push_back(surface);
                for (LightPatch patch : patches)
                {
                    patch.word += surface.gxOfs;
                    level.lightPatches.push_back(patch);
                }
                level.gxStream.insert(level.gxStream.end(), built.words.begin(),
                                      built.words.end());
                report.polygons += built.polygons;
                report.vertices += built.vertices;
            }
        }
        report.surfaces = static_cast<int>(level.surfaces.size());
        // A DSi doubles the coordinates of what wears a finer texture
        // (useFinerTextures): each must still be one the console can take.
        {
            std::vector<char> tooFar(level.textures.size(), 0);
            for (const Surface &surface : level.surfaces)
            {
                if (surface.texture >= level.textures.size() ||
                    (level.textures[surface.texture].flags & kTextureDsiFiner) == 0)
                    continue;
                const std::uint32_t flags = level.textures[surface.texture].flags;
                eachTexCoordWord(level.gxStream.data(), surface, [&](std::uint32_t word)
                                 {
                                     if (!finerInRange(level.gxStream[word], flags))
                                         tooFar[surface.texture] = 1;
                                 });
            }
            for (const CookedLevel::FineSurface &entry : level.dsiFine)
            {
                const std::uint16_t texture = level.surfaces[entry.surface].texture;
                if (texture >= level.textures.size() || (level.textures[texture].flags & kTextureDsiFiner) == 0)
                    continue;
                const std::uint32_t flags = level.textures[texture].flags;
                eachTexCoordWord(entry.words.data(), 0, static_cast<std::uint32_t>(entry.words.size()),
                                 [&](std::uint32_t word)
                                 {
                                     if (!finerInRange(entry.words[word], flags))
                                         tooFar[texture] = 1;
                                 });
            }
            for (std::size_t t = 0; t < level.textures.size(); ++t)
            {
                if (!tooFar[t])
                    continue;
                level.textures[t].flags &= ~kTextureDsiFinerBits;
                report.warnings.push_back(std::string("texture ") + level.textures[t].name +
                                          " is not finer on a DSi: its faces span too many texels");
            }
        }
        if (report.lostArea > 4.0)
        {
            report.warnings.push_back("the surfaces do not cover the map's faces (" +
                                      std::to_string(static_cast<long>(report.lostArea)) +
                                      " square units missing); part of it will not be drawn");
        }
        if (planes.planes.size() > kSurfacePlaneMask)
        {
            error = "the map uses more planes than a surface can name";
            return false;
        }
        if (clampedTexCoords)
            report.warnings.push_back("a face spans more texels than the DS can address; "
                                      "its texture will be distorted");

        // --- The render tree, with parent links for marking visible branches.
        level.nodes.resize(bsp.nodes.size());
        std::vector<std::uint16_t> leafParent(bsp.leaves.size(), kNoParent);
        for (std::size_t i = 0; i < bsp.nodes.size(); ++i)
            level.nodes[i].parent = kNoParent;
        for (std::size_t i = 0; i < bsp.nodes.size(); ++i)
        {
            const BspNode &src = bsp.nodes[i];
            Node &node = level.nodes[i];
            node.plane = planes.use(src.plane);
            for (int c = 0; c < 2; ++c)
            {
                node.children[c] = src.children[c];
                if (src.children[c] >= 0)
                    level.nodes[src.children[c]].parent = static_cast<std::uint16_t>(i);
                else
                    leafParent[-1 - src.children[c]] = static_cast<std::uint16_t>(i);
            }
            for (int a = 0; a < 3; ++a)
            {
                node.mins[a] = src.mins[a];
                node.maxs[a] = src.maxs[a];
            }
        }

        // --- Leaves and their marks, with undrawn faces dropped from the lists.
        // (As lists of their own until they are whole: MarkLists.)
        MarkLists lists{std::vector<std::vector<int>>(bsp.leaves.size()), std::vector<std::vector<int>>(bsp.nodes.size())};
        const auto listed = [](std::vector<int> &marks, int surface)
        {
            if (surface != kNone && std::find(marks.begin(), marks.end(), surface) == marks.end())
                marks.push_back(surface);
        };
        level.leaves.resize(bsp.leaves.size());
        std::vector<char> leafHasSky(bsp.leaves.size(), 0);
        for (std::size_t i = 0; i < bsp.leaves.size(); ++i)
        {
            const BspLeaf &src = bsp.leaves[i];
            Leaf &leaf = level.leaves[i];
            // Leaf 0 is all the solid there is. The compiler leaves its row at
            // offset 0, which is some other leaf's; an eye that ends up in a
            // wall should see everything rather than that.
            leaf.visOfs = (src.visOfs < 0 || i == 0) ? -1 : src.visOfs;
            for (int a = 0; a < 3; ++a)
            {
                leaf.mins[a] = src.mins[a];
                leaf.maxs[a] = src.maxs[a];
            }
            // Several of a leaf's faces may now be one surface: list it once.
            for (int k = 0; k < src.markSurfaceCount; ++k)
            {
                const int faceIndex = bsp.markSurfaces[src.firstMarkSurface + k];
                // A face of sky is not drawn, but it is why the sky box is:
                // remembered here, spread to every leaf that can see this one
                // further down.
                if (bsp.textures[bsp.texInfos[bsp.faces[faceIndex].texInfo].miptex].name == "sky")
                    leafHasSky[i] = 1;
                listed(lists.leaves[i], surfaceOfFace[faceIndex]);
            }
            for (const int faceIndex : mergedIn[i])
                listed(lists.leaves[i], surfaceOfFace[faceIndex]);
            leaf.parent = leafParent[i];
            leaf.contents = static_cast<std::int8_t>(std::clamp(src.contents, -128, 127));
        }
        // --- Each node's own surfaces: what lies on its plane (the BSP's
        // node faces), which the game draws whenever it goes through the
        // node -- whether or not a leaf that can be seen lists them.
        level.nodeSpans.resize(bsp.nodes.size());
        for (std::size_t i = 0; i < bsp.nodes.size(); ++i)
        {
            const BspNode &src = bsp.nodes[i];
            for (int f = src.firstFace; f < src.firstFace + src.faceCount; ++f)
            {
                if (f >= 0 && f < static_cast<int>(surfaceOfFace.size()))
                    listed(lists.nodes[i], surfaceOfFace[f]);
            }
        }
        if (options.heavyMap)
            joinSmall(level, lists, options.farCells, planes.front(), report.farCells);
        if (!packMarks(lists, level, error))
            return false;
        if (options.heavyMap)
        {
            // (What a level can hold may leave no room for all of them: then
            // fewer, of larger parts; and with none the map is as it is near.)
            const CookedLevel bare = level;
            const FarCellReport joined = report.farCells;
            FarCellOptions farCells = options.farCells;
            for (int tries = 0;; ++tries)
            {
                if (stopped())
                    return false;
                if (addFarCells(level, farCells, planes.front(), report.farCells, error))
                    break;
                level = bare;
                report.farCells = joined;
                error.clear();
                if (tries == 3)
                    break;
                if (tries == 1 && farCells.steps.size() > 1)
                    farCells.steps.erase(farCells.steps.begin() + 1, farCells.steps.end());
                else
                    farCells.cellSize *= 2;
            }
        }

        // --- The changing lights' patches: what the same styles reach
        // together, so that a console works out again only what the ones that
        // changed do (lightRuns, HlLightStyle.hpp).
        {
            struct Group
            {
                std::uint64_t styles;
                std::size_t first, count;
            };
            std::vector<Group> groups;
            const std::vector<LightPatch> &from = level.lightPatches;
            for (std::size_t i = 0; i < from.size();)
            {
                const std::size_t first = i;
                for (++i; i < from.size() && from[i].style != kPatchBase; ++i)
                {
                }
                groups.push_back({lightStylesUsed(from.data() + first, static_cast<std::uint32_t>(i - first)), first,
                                  i - first});
            }
            std::stable_sort(groups.begin(), groups.end(),
                             [](const Group &a, const Group &b) { return a.styles < b.styles; });
            std::vector<LightPatch> sorted;
            sorted.reserve(from.size());
            for (const Group &group : groups)
                sorted.insert(sorted.end(), from.begin() + static_cast<std::ptrdiff_t>(group.first),
                              from.begin() + static_cast<std::ptrdiff_t>(group.first + group.count));
            level.lightPatches.swap(sorted);
        }

        // --- The holes between the leaves (Portals.cpp): what the worst
        // view and the far distance are worked out by, as they are seen
        // (seenWorst, below). Not in the level.
        CookedPortals portals;
        if (stopped() || !cookPortals(buildPortals(bsp), level.leaves.size(), portals, error))
            return false;
        report.portals = static_cast<int>(portals.portals.size());
        level.vis = bsp.visibility;

        // --- Clip hulls 1 (standing) and 3 (crouched); and of the world,
        // hull 2, which says where something large (a bullsquid) has room.
        // In a map with a box wider than 36 (a func_pushable the engine meets
        // by hull 2, laid at its lower corner: boxWorld), the solid brushes'
        // hull 2 too, which is what that box meets them by: of1a4b's cart
        // rides rails 2 units wide that way, the hull 66 wide.
        bool wideBox = false;
        for (const BrushInfo &info : brushes)
        {
            if (info.className == "func_pushable" && info.model > 0 &&
                static_cast<std::size_t>(info.model) < bsp.models.size())
            {
                const BspModel &box = bsp.models[static_cast<std::size_t>(info.model)];
                wideBox = wideBox || box.maxs[0] - box.mins[0] > 36.0f;
            }
        }
        std::vector<char> largeOf(bsp.models.size(), 0);
        largeOf[0] = 1;
        for (const BrushInfo &info : brushes)
        {
            if (wideBox && info.solid && info.model > 0 && static_cast<std::size_t>(info.model) < bsp.models.size())
                largeOf[static_cast<std::size_t>(info.model)] = 1;
        }
        std::vector<int> clipRemap(bsp.clipNodes.size(), kNone);
        for (std::size_t m = 0; m < bsp.models.size(); ++m)
        {
            level.models[m].clipStanding = compactClipHull(
                bsp, bsp.clipHullRoot(static_cast<int>(m), 1), planes, clipRemap, level.clipNodes);
            level.models[m].clipCrouched = compactClipHull(
                bsp, bsp.clipHullRoot(static_cast<int>(m), 3), planes, clipRemap, level.clipNodes);
            level.models[m].clipLarge =
                largeOf[m] ? compactClipHull(bsp, bsp.clipHullRoot(static_cast<int>(m), 2), planes, clipRemap,
                                             level.clipNodes)
                           : kContentsEmpty;
        }
        report.droppedClipNodes =
            static_cast<int>(bsp.clipNodes.size() - level.clipNodes.size());

        // --- Brush records: every brush entity that is seen, is in the way,
        // or is USEd (its box is what USE looks for), or that a camera looks
        // at (it rides, and the camera turns after it), every train (its
        // corners fire what they name as it reaches them), and every
        // func_rotating that is heard (BrushInfo::heard). A volume that is
        // none of these -- a trigger, a ladder -- has nothing for the
        // renderer or the collision to know yet.
        std::vector<int> brushRecordOfEntity(entities.size(), -1);
        std::vector<std::array<double, 3>> restLo, restHi; // each brush's box where it was built
        for (const BrushInfo &info : brushes)
        {
            const bool inWorld = merged[info.model] != 0;
            if ((!info.drawn() || inWorld) && !info.solid && !info.usable && !info.looked && !info.rides && !info.heard &&
                !info.monsterClip)
                continue;
            brushRecordOfEntity[info.entity] = static_cast<int>(level.brushes.size());
            const BspModel &src = bsp.models[info.model];
            Brush record{};
            record.model = static_cast<std::uint16_t>(info.model);
            record.renderClass = static_cast<std::uint8_t>(info.renderClass);
            record.alpha = static_cast<std::uint8_t>(info.alpha);
            record.colour = info.colour;
            record.flags = static_cast<std::uint8_t>((info.solid ? kBrushSolid : 0) |
                                                     (info.hasPivot ? kBrushHasPivot : 0) |
                                                     (info.startsOff ? kBrushStartsOff : 0) |
                                                     (info.startsUnseen ? kBrushStartsUnseen : 0) |
                                                     (info.monsterClip ? kBrushMonsterClip : 0) |
                                                     (inWorld ? kBrushInWorld : 0));
            record.logic = kNoLogic;
            // A func_water is a door whose "skin" says what it is full of
            // (-3 water, -4 slime, -5 lava) -- and so is anything else made
            // of brushes that can be walked through and has such a "skin":
            // the engine takes it for that much water wherever it is, and
            // maps flood a tunnel with a train of it.
            if (info.className == "func_water" || !info.solid)
            {
                const int skin = std::atoi(std::string(entities[info.entity].value("skin")).c_str());
                if (skin <= kContentsWater && skin >= kContentsLava)
                    record.kind = static_cast<std::uint8_t>(static_cast<std::int8_t>(skin));
            }
            double lo[3], hi[3];
            for (int a = 0; a < 3; ++a)
            {
                record.origin[a] = fxFromDouble(info.origin[a]);
                lo[a] = src.mins[a] + info.origin[a];
                hi[a] = src.maxs[a] + info.origin[a];
                record.mins[a] = clampI16(std::floor(lo[a]));
                record.maxs[a] = clampI16(std::ceil(hi[a]));
            }

            restLo.push_back({lo[0], lo[1], lo[2]});
            restHi.push_back({hi[0], hi[1], hi[2]});
            level.brushes.push_back(record);
            ++report.brushes;
            if (!info.drawn())
                ++report.hiddenBrushes;
        }

        // --- Logic: the entities that do something, and which brush each
        // one drives.
        {
            LogicCook logic;
            cookLogic(bsp, entities, brushRecordOfEntity, options.models, logic, options.sentences, options.titles,
                      options.chapter, options.lazyModels, options.decals);
            report.marksLaid = logic.marksLaid;
            report.marksNowhere = logic.marksNowhere;
            report.marksCut = logic.marksCut;
            report.markPieces = logic.markPieces;
            report.markPolygons = logic.markPolygons;
            report.markBytes = logic.markBytes;
            if (logic.records.size() > 0x7FFF || logic.aux.size() > 0xFFFF)
            {
                error = "the map has more logic entities than the cooked format holds";
                return false;
            }
            for (std::size_t e = 0; e < entities.size(); ++e)
            {
                if (brushRecordOfEntity[e] >= 0 && logic.recordOfEntity[e] >= 0)
                    level.brushes[brushRecordOfEntity[e]].logic =
                        static_cast<std::uint16_t>(logic.recordOfEntity[e]);
            }
            // A wire's segments: as long as its models' (else eight units).
            for (LogicRecord &rec : logic.records)
            {
                if (rec.kind != static_cast<std::uint8_t>(LogicKind::Wire))
                    continue;
                for (int end = 0; end < 2; ++end)
                {
                    const std::uint32_t ref = (rec.extra[0] >> (16 * end)) & 0xFFFF;
                    const double reach = ref > 0 && ref <= options.modelReach.size() ? options.modelReach[ref - 1] : 0;
                    const auto sixteenths = static_cast<std::uint32_t>(
                        std::clamp(std::lround((reach > 0 ? reach : 8.0) * 16), 16L, 65535L));
                    rec.extra[2] |= sixteenths << (16 * end);
                }
            }
            // A brush that turns about anything but the vertical is boxed as
            // a ball round its pivot, here and on the DS.
            for (const LogicRecord &rec : logic.records)
            {
                const bool turns = rec.kind == static_cast<std::uint8_t>(LogicKind::DoorRotating) ||
                                   rec.kind == static_cast<std::uint8_t>(LogicKind::Rotating) ||
                                   rec.kind == static_cast<std::uint8_t>(LogicKind::MomentaryButton);
                if (turns && rec.brush != kNoBrush && rec.extra[0] != kYaw)
                    level.brushes[rec.brush].flags |= kBrushTumbles;
                // A gun on a mount tips up and down as it aims.
                if (rec.kind == static_cast<std::uint8_t>(LogicKind::Tank) && rec.brush != kNoBrush)
                    level.brushes[rec.brush].flags |= kBrushTumbles | kBrushHasPivot;
                // A track train goes wherever its track does, and into the
                // next map; a platform that turns as it sinks has a pivot.
                if (rec.kind == static_cast<std::uint8_t>(LogicKind::TrackTrain) &&
                    rec.brush != kNoBrush)
                    level.brushes[rec.brush].flags |= kBrushRoams | kBrushHasPivot;
                // A lift known by name in the next map goes on along that
                // map's route, which need not be its own (c1a3a's goes nowhere
                // past halfway): it is seen wherever it is.
                if (rec.kind == static_cast<std::uint8_t>(LogicKind::Train) && rec.extra[3] != 0 &&
                    rec.brush != kNoBrush)
                    level.brushes[rec.brush].flags |= kBrushRoams;
                // A box goes wherever it is pushed.
                if (rec.kind == static_cast<std::uint8_t>(LogicKind::Pushable) &&
                    rec.brush != kNoBrush)
                    level.brushes[rec.brush].flags |= kBrushRoams;
                if (rec.kind == static_cast<std::uint8_t>(LogicKind::TrackChange) &&
                    rec.brush != kNoBrush)
                    level.brushes[rec.brush].flags |= kBrushRoams | kBrushHasPivot;
            }
            // Whose fog each leaf has, for the eye in it (Converter: the
            // fogs themselves, from the textures' palettes).
            {
                std::vector<int> liquidModels;
                for (const Brush &brush : level.brushes)
                {
                    const int contents = static_cast<std::int8_t>(brush.kind);
                    if (contents == kContentsWater || contents == kContentsSlime || contents == kContentsLava)
                        liquidModels.push_back(brush.model);
                }
                const std::vector<int> found = liquidLeafTextures(bsp, liquidModels);
                level.leafLiquid.assign(found.size(), std::string());
                for (std::size_t leaf = 0; leaf < found.size(); ++leaf)
                    if (found[leaf] >= 0)
                        level.leafLiquid[leaf] = bsp.textures[found[leaf]].name;
            }
            level.markNames = std::move(logic.markNames);
            level.markFallbacks = std::move(logic.markFallbacks);
            level.hudIcons = std::move(logic.hudIcons);
            level.logic = std::move(logic.records);
            level.logicAux = std::move(logic.aux);
            level.corners = std::move(logic.corners);
            level.nameHashes = std::move(logic.nameHashes);
            level.landmarks = std::move(logic.landmarks);
            level.strings = std::move(logic.strings);
            level.modelRefs = std::move(logic.modelRefs);
            for (std::size_t m = 0; m < options.models.size(); ++m)
            {
                if (!options.viewModel.empty() && options.models[m] == options.viewModel)
                    level.viewModel = static_cast<std::uint16_t>(m + 1);
            }
            level.actors = std::move(logic.actors);
            // A roach knows which light that changes lights its floor (it
            // runs when it brightens: roach::lightHere).
            for (ActorRecord &actor : level.actors)
            {
                if (actor.kind != static_cast<std::uint8_t>(ActorKind::Cockroach))
                    continue;
                const double feet[3] = {static_cast<double>(actor.origin[0]) / kFxOne,
                                        static_cast<double>(actor.origin[1]) / kFxOne,
                                        static_cast<double>(actor.origin[2]) / kFxOne};
                const int style = changingStyleUnder(bsp, light, feet);
                actor.item = (actor.item & 0xFFFFu) |
                             (static_cast<std::uint32_t>(style >= 0 ? style + 1 : 0) << kRoachLightShift);
            }
            // A monster_generic, who never walks, is tinted by a strongly
            // coloured light on his floor -- where a script seats him from
            // the start (its idle clip, "instant"), if one does: of0a0's
            // soldiers, red in the cabin's lamp.
            for (ActorRecord &actor : level.actors)
            {
                if (actor.kind != static_cast<std::uint8_t>(ActorKind::Generic))
                    continue;
                const fx *stands = actor.origin;
                for (const LogicRecord &script : level.logic)
                {
                    if (script.kind == static_cast<std::uint8_t>(LogicKind::Script) && actor.name != 0 &&
                        script.extra[0] == actor.name && script.extra[1] != 0 && script.extra[3] == 4)
                    {
                        stands = script.move;
                        break;
                    }
                }
                const double feet[3] = {static_cast<double>(stands[0]) / kFxOne,
                                        static_cast<double>(stands[1]) / kFxOne,
                                        static_cast<double>(stands[2]) / kFxOne};
                actor.light = static_cast<std::uint8_t>(
                    (actor.light & ~kActorLightLevel) |
                    tintUnder(bsp, light, feet, static_cast<std::uint8_t>(actor.light & kActorLightLevel)));
            }
            // A model only what a DS leaves out wears is a DSi's only.
            for (std::size_t m = 0; m < level.modelRefs.size(); ++m)
            {
                ModelRef &ref = level.modelRefs[m];
                if (modelRefLazy(ref))
                    continue;
                bool worn = false, dsiOnly = true;
                for (const ActorRecord &actor : level.actors)
                {
                    if (actor.model != m)
                        continue;
                    worn = true;
                    dsiOnly = dsiOnly && actorDsiOnly(actor.kind);
                }
                if (worn && dsiOnly)
                    ref.name[sizeof(ref.name) - 1] = kModelRefDsiOnly;
            }
            // ... and the pieces of what breaks (breakGibRef): a DS throws
            // patches of its texture instead -- unless something else has
            // that model too (an actor wears it, a shooter throws it, or a
            // person or an alien comes apart into it).
            for (const LogicRecord &record : level.logic)
            {
                const bool breaks = record.kind == static_cast<std::uint8_t>(LogicKind::Breakable) ||
                                    record.kind == static_cast<std::uint8_t>(LogicKind::Pushable);
                const int m = breaks ? breakGibRef(record) : -1;
                if (m < 0 || static_cast<std::size_t>(m) >= level.modelRefs.size())
                    continue;
                ModelRef &ref = level.modelRefs[static_cast<std::size_t>(m)];
                if (modelRefLazy(ref) || modelRefDsiOnly(ref) || std::strcmp(ref.name, "hgibs") == 0 ||
                    std::strcmp(ref.name, "agibs") == 0 || level.viewModel == m + 1)
                    continue;
                bool other = false;
                for (const ActorRecord &actor : level.actors)
                    other = other || actor.model == m;
                for (const LogicRecord &shooter : level.logic)
                    other = other || (shooter.kind == static_cast<std::uint8_t>(LogicKind::Shooter) &&
                                      shooter.damage == m + 1);
                if (!other)
                    ref.name[sizeof(ref.name) - 1] = kModelRefDsiOnly;
            }
            if (level.actors.size() > static_cast<std::size_t>(kMaxMapActors))
            {
                error = "the map has " + std::to_string(level.actors.size()) + " actors, more than the " +
                        std::to_string(kMaxMapActors) + " the runtime keeps track of";
                return false;
            }
            // What has a globalname is the same thing as its namesake in the
            // maps that share it (HlGlobalEnts.hpp): which record or actor
            // each is. (Not a train: it goes on with the player its own way,
            // Arrival::train.)
            for (std::size_t e = 0; e < entities.size(); ++e)
            {
                const std::string_view global = entities[e].value("globalname");
                if (global.empty())
                    continue;
                EntityRecord record{};
                record.classId = static_cast<std::uint16_t>(EntityClass::GlobalName);
                record.reserved[0] = nameHash(std::string(global).c_str());
                const int r = logic.recordOfEntity[e];
                if (r >= 0)
                {
                    const auto kind = static_cast<LogicKind>(level.logic[static_cast<std::size_t>(r)].kind);
                    if (kind == LogicKind::Train || kind == LogicKind::TrackTrain)
                        continue;
                    record.reserved[1] = static_cast<std::uint32_t>(r);
                }
                else if (logic.actorOfEntity[e] >= 0)
                {
                    record.flags = kGlobalOfActor;
                    record.reserved[1] = static_cast<std::uint32_t>(logic.actorOfEntity[e]);
                }
                else
                {
                    continue;
                }
                level.entities.push_back(record);
            }
            // Each sound under the name it has at the usual rate; whoever
            // cooks the files may change that (a map short of room has some
            // at half the rate, and the name says so).
            // The steps of what the map has no floor of are not carried:
            // a map of concrete and metal has no use for the sound of dirt
            // (nor of a computer's sparks).
            {
                std::uint32_t made = 0;
                for (const TextureRef &texture : level.textures)
                    made |= 1u << static_cast<int>(textureMaterial(texture.flags));
                // (... nor of what nothing that breaks is made of: wood and
                // glass struck are those sounds too.)
                std::vector<bool> broken(static_cast<std::size_t>(CommonSound::Count), false);
                for (const LogicRecord &record : level.logic)
                {
                    const bool breaks = record.kind == static_cast<std::uint8_t>(LogicKind::Breakable) ||
                                        (record.kind == static_cast<std::uint8_t>(LogicKind::Pushable) &&
                                         (record.flags & kLogicBreaks));
                    if (!breaks || breakMaterial(record) == 7)
                        continue;
                    // (Struck, and its pieces landing.)
                    const BreakSounds sounds = breakSounds(breakMaterial(record));
                    for (int k = 0; k < sounds.struckCount && !(record.flags & kLogicTriggerOnly); ++k)
                        broken[static_cast<std::size_t>(sounds.struck) + k] = true;
                    CommonSound landing = CommonSound::Count;
                    int landings = 0;
                    shardSounds(breakMaterial(record), landing, landings);
                    for (int k = 0; k < landings; ++k)
                        broken[static_cast<std::size_t>(landing) + k] = true;
                }
                // (... nor, but where a tentacle taps on dirt: its taps.)
                for (const ActorRecord &actor : level.actors)
                {
                    if (actor.kind == static_cast<std::uint8_t>(ActorKind::Tentacle) &&
                        ((actor.item >> kTentacleTapShift) & 3) == kTentacleTapDirt)
                        for (int k = 0; k < 4; ++k)
                            broken[static_cast<std::size_t>(CommonSound::Dirt1) + k] = true;
                }
                static constexpr struct
                {
                    Material material;
                    Material also; ///< (glass and computers sound alike)
                    CommonSound first;
                    int count;
                } kSteps[] = {{Material::Metal, Material::Metal, CommonSound::Metal1, 4},
                              {Material::Dirt, Material::Dirt, CommonSound::Dirt1, 4},
                              {Material::Vent, Material::Vent, CommonSound::Duct1, 4},
                              {Material::Grate, Material::Grate, CommonSound::Grate1, 4},
                              {Material::Tile, Material::Tile, CommonSound::Tile1, 4},
                              {Material::Wood, Material::Wood, CommonSound::WoodHit1, 3},
                              {Material::Glass, Material::Computer, CommonSound::GlassHit1, 3},
                              // (... and a computer's sparks when shot, and a
                              // round in a wall of flesh -- a mod's.)
                              {Material::Computer, Material::Computer, CommonSound::Spark5, 2},
                              {Material::Flesh, Material::Flesh, CommonSound::BulletFlesh2, 1}};
                for (const auto &step : kSteps)
                {
                    if (made & ((1u << static_cast<int>(step.material)) | (1u << static_cast<int>(step.also))))
                        continue;
                    for (int k = 0; k < step.count; ++k)
                    {
                        const std::size_t index = static_cast<std::size_t>(step.first) + k;
                        if (index < logic.sounds.size() && !broken[index])
                            logic.sounds[index].clear();
                    }
                }
            }
            // The sounds the map's models make as they move: each where it
            // already is in the list (a common one this map had no other
            // use for is given back its place), or added to it. (Then
            // those of the weapons it has not: where they are not already
            // the map's own, read only when first played.)
            logic.soundLazy.resize(logic.sounds.size(), false);
            const std::size_t lazyFrom = options.modelSounds.size();
            std::vector<std::string> allModelSounds = options.modelSounds;
            allModelSounds.insert(allModelSounds.end(), options.lazyModelSounds.begin(),
                                  options.lazyModelSounds.end());
            for (std::size_t s = 0; s < allModelSounds.size(); ++s)
            {
                const std::string &path = allModelSounds[s];
                const bool lazy = s >= lazyFrom;
                std::size_t index = logic.sounds.size();
                for (int c = 0; c < static_cast<int>(CommonSound::Count); ++c)
                {
                    if (path == commonSoundPath(static_cast<CommonSound>(c)) &&
                        static_cast<std::size_t>(c) < logic.sounds.size())
                    {
                        index = static_cast<std::size_t>(c);
                        if (logic.sounds[index].empty())
                            logic.soundLazy[index] = lazy;
                        else if (!lazy)
                            logic.soundLazy[index] = false;
                        logic.sounds[index] = path;
                        break;
                    }
                }
                for (std::size_t n = static_cast<std::size_t>(CommonSound::Count);
                     index == logic.sounds.size() && n < logic.sounds.size(); ++n)
                {
                    if (logic.sounds[n] == path && !logic.soundLoops[n])
                        index = n;
                }
                if (index == logic.sounds.size())
                {
                    if (index >= 1000)
                        continue; // (the console numbers its sounds below that)
                    logic.sounds.push_back(path);
                    logic.soundLoops.push_back(false);
                    logic.soundLazy.push_back(lazy);
                }
                else if (!lazy && index >= static_cast<std::size_t>(CommonSound::Count))
                {
                    logic.soundLazy[index] = false;
                }
                ModelSound record{};
                record.hash = nameHash(path.c_str());
                record.sound = static_cast<std::uint16_t>(index);
                level.modelSounds.push_back(record);
            }
            std::sort(level.modelSounds.begin(), level.modelSounds.end(),
                      [](const ModelSound &a, const ModelSound &b) { return a.hash < b.hash; });
            for (std::size_t n = 0; n < logic.sounds.size(); ++n)
            {
                SoundRef ref{};
                if (!logic.sounds[n].empty())
                {
                    const std::string name =
                        soundCardName(logic.sounds[n], kSoundRate, logic.soundLoops[n]);
                    std::strncpy(ref.name, name.c_str(), sizeof(ref.name) - 1);
                    ref.twin = n < logic.soundLazy.size() && logic.soundLazy[n] ? kSoundLazy : 0;
                }
                level.sounds.push_back(ref);
            }
            // The sprites: placeholders, until whoever cooks them (the
            // converter) says how each came out.
            level.sprites.assign(logic.sprites.size(), SpriteRef{});
            level.spritePaths = std::move(logic.sprites);
            level.spriteLights = std::move(logic.spriteLights);
            level.soundPaths = std::move(logic.sounds);
            level.soundLoops = std::move(logic.soundLoops);
            level.logicSounds = std::move(logic.logicSounds);
            level.sentences = std::move(logic.sentences);
            level.sentenceWords = std::move(logic.sentenceWords);
            level.rooms = std::move(logic.rooms);
            level.speech = std::move(logic.speech);
            level.messages = std::move(logic.messages);

            // --- Where each brush can be seen from: the world leaves its box
            // touches, found by pushing the box down the world's tree. For a
            // brush that moves, the box is everywhere it ever is -- a door at
            // both ends of its travel, a train at every corner of its route --
            // or a lift would vanish the moment it left the room it was built
            // in.
            for (std::size_t b = 0; b < level.brushes.size(); ++b)
            {
                Brush &record = level.brushes[b];
                double lo[3] = {restLo[b][0], restLo[b][1], restLo[b][2]};
                double hi[3] = {restHi[b][0], restHi[b][1], restHi[b][2]};
                auto include = [&](const double *shift)
                {
                    for (int a = 0; a < 3; ++a)
                    {
                        lo[a] = std::min(lo[a], restLo[b][a] + shift[a]);
                        hi[a] = std::max(hi[a], restHi[b][a] + shift[a]);
                    }
                };
                if (record.logic != kNoLogic)
                {
                    const LogicRecord &rec = level.logic[record.logic];
                    if (rec.kind == static_cast<std::uint8_t>(LogicKind::Train) ||
                        rec.kind == static_cast<std::uint8_t>(LogicKind::GunTarget))
                    {
                        // Follow the route, once round at most.
                        std::uint16_t corner = rec.firstAux;
                        for (std::size_t steps = 0;
                             corner != kNoCorner && steps <= level.corners.size(); ++steps)
                        {
                            double shift[3];
                            for (int a = 0; a < 3; ++a)
                                shift[a] = (level.corners[corner].pos[a] - rec.move[a]) / 4096.0;
                            include(shift);
                            corner = level.corners[corner].next;
                        }
                    }
                    else if (rec.kind == static_cast<std::uint8_t>(LogicKind::DoorRotating) ||
                             rec.kind == static_cast<std::uint8_t>(LogicKind::Rotating))
                    {
                        // It sweeps a circle round its hinge -- a ball, if the
                        // hinge is not vertical: the box of that.
                        const bool tumbles = (record.flags & kBrushTumbles) != 0;
                        double reach = 0;
                        for (int corner = 0; corner < 8; ++corner)
                        {
                            const double x = ((corner & 1) ? restHi[b][0] : restLo[b][0]) -
                                             record.origin[0] / 4096.0;
                            const double y = ((corner & 2) ? restHi[b][1] : restLo[b][1]) -
                                             record.origin[1] / 4096.0;
                            const double z = tumbles ? ((corner & 4) ? restHi[b][2] : restLo[b][2]) -
                                                           record.origin[2] / 4096.0
                                                     : 0;
                            reach = std::max(reach, std::sqrt(x * x + y * y + z * z));
                        }
                        for (int a = 0; a < (tumbles ? 3 : 2); ++a)
                        {
                            lo[a] = std::min(lo[a], record.origin[a] / 4096.0 - reach);
                            hi[a] = std::max(hi[a], record.origin[a] / 4096.0 + reach);
                        }
                    }
                    else
                    {
                        const double shift[3] = {rec.move[0] / 4096.0, rec.move[1] / 4096.0,
                                                 rec.move[2] / 4096.0};
                        include(shift);
                    }
                }

                // A unit of slack: a brush flush against a wall must still
                // count as being in the room in front of it.
                record.firstLeaf = static_cast<std::uint16_t>(level.brushLeaves.size());
                std::vector<int> pending = {world.headNode[0]};
                while (!pending.empty())
                {
                    const int index = pending.back();
                    pending.pop_back();
                    if (index < 0)
                    {
                        const int leaf = -1 - index;
                        if (leaf != 0 && leaf <= level.visLeafCount &&
                            bsp.leaves[leaf].contents != kContentsSolid)
                            level.brushLeaves.push_back(static_cast<std::uint16_t>(leaf));
                        continue;
                    }
                    const BspNode &node = bsp.nodes[index];
                    const BspPlane &plane = bsp.planes[node.plane];
                    // The box's nearest and farthest corners along the normal.
                    double nearest = -plane.dist, farthest = -plane.dist;
                    for (int a = 0; a < 3; ++a)
                    {
                        const double n = plane.normal[a];
                        nearest += n * (n >= 0 ? lo[a] - 1 : hi[a] + 1);
                        farthest += n * (n >= 0 ? hi[a] + 1 : lo[a] - 1);
                    }
                    if (farthest >= 0)
                        pending.push_back(node.children[0]);
                    if (nearest <= 0)
                        pending.push_back(node.children[1]);
                }
                if (level.brushLeaves.size() > 0xFFFF)
                {
                    error = "the map's brush entities touch more leaves than the format holds";
                    return false;
                }
                record.leafCount =
                    static_cast<std::uint16_t>(level.brushLeaves.size() - record.firstLeaf);
            }
            report.logicRecords = static_cast<int>(level.logic.size());
            report.unsupported = std::move(logic.unsupported);
        }

        level.planes = std::move(planes.planes);
        level.planeTypes = std::move(planes.types);
        // How far what stops the player reaches past each solid brush's box
        // (Brush::pad): from the clip hulls and planes as the game reads them.
        for (Brush &record : level.brushes)
        {
            if (!(record.flags & kBrushSolid))
                continue;
            const int reach = clipReach(level, record.model);
            record.pad = static_cast<std::uint16_t>(reach);
            report.brushesReachingFar += reach != 0 ? 1 : 0;
        }
        // (Now that the planes are the level's: the walk test reads them.)
        if (stopped())
            return false;
        report.paths = cookPathNodes(entities, level, options.nodGraph);
        report.droppedPlanes = static_cast<int>(bsp.planes.size() - level.planes.size());

        cookEntities(entities, level);
        level.entityText = bsp.entities;

        // --- The sky: six more textures, which no surface uses.
        if (!options.skyName.empty())
        {
            level.skyTexture = static_cast<std::uint16_t>(level.textures.size() + 1);
            for (int side = 0; side < 6; ++side)
            {
                TextureRef ref{};
                const std::string name = options.skyName + kSkySides[side];
                std::strncpy(ref.name, name.c_str(), sizeof(ref.name) - 1);
                const bool plain = ((options.skyPlain >> side) & 1) != 0;
                ref.width = ref.height = plain ? kSkyPlainSize : kSkySize;
                ref.sourceWidth = ref.sourceHeight = 256;
                ref.flags = kTextureSky;
                // (Round the horizon, twice as fine on a DSi: its file
                // beside this one.)
                if (options.skyFiner && !plain && side < hldata::kSkyFinerSides)
                    ref.flags |= kTextureDsiFiner;
                ref.frames = 1;
                ref.other = kNoTexture;
                ref.average = 0x7FFF;
                ref.share = 100; //always draw the sky
                level.textures.push_back(ref);
            }
        }

        // --- The worst a single leaf's PVS can ask for, in the cooked
        // surfaces' own costs. This is the number the runtime's choice between
        // varying levels of fog is chosen from.
        {
            std::vector<int> stamp(level.surfaces.size(), 0);
            // How many leaves see each for streaming
            std::vector<int> textureStamp(level.textures.size(), 0);
            std::vector<int> leavesSeeing(level.textures.size(), 0);
            std::uint32_t worstTexels = 0;
            int worstPolygons = 0;
            int worstVertices = 0;
            for (int leaf = 1; leaf <= level.visLeafCount; ++leaf)
            {
                const std::vector<std::uint8_t> row = bsp.decompressVis(leaf);
                int polygons = 0;
                int vertices = 0;
                std::uint32_t texels = 0;
                for (int other = 1; other <= level.visLeafCount; ++other)
                {
                    if (!(row[(other - 1) >> 3] & (1 << ((other - 1) & 7))))
                        continue;
                    const Leaf &seen = level.leaves[other];
                    for (int k = 0; k < seen.markCount; ++k)
                    {
                        const int s = level.marks[seen.firstMark + k];
                        if (stamp[s] == leaf)
                            continue;
                        stamp[s] = leaf;
                        polygons += level.surfaces[s].polygons;
                        vertices += level.surfaces[s].vertices;
                        const std::uint16_t texture = level.surfaces[s].texture;
                        if (texture != kNoTexture && texture < textureStamp.size() &&
                            textureStamp[texture] != leaf)
                        {
                            textureStamp[texture] = leaf;
                            ++leavesSeeing[texture];
                            for (unsigned f = 0; f < level.textures[texture].frames; ++f)
                                texels += static_cast<std::uint32_t>(level.textures[texture + f].width) *
                                          level.textures[texture + f].height;
                        }
                    }
                }
                // And whether any of what it sees is sky.
                bool sky = leafHasSky[leaf] != 0;
                for (int other = 1; other <= level.visLeafCount && !sky; ++other)
                    sky = (row[(other - 1) >> 3] & (1 << ((other - 1) & 7))) &&
                          leafHasSky[other] != 0;
                if (sky)
                    level.leaves[leaf].flags |= kLeafSeesSky;
                worstPolygons = std::max(worstPolygons, polygons);
                worstVertices = std::max(worstVertices, vertices);
                worstTexels = std::max(worstTexels, texels);
            }
            level.worstTexels = worstTexels;
            for (std::size_t t = 0; t < level.textures.size(); ++t)
            {
                const int leaves = std::max<int>(level.visLeafCount, 1);
                // Anything a leaf sees is at least 1
                level.textures[t].share = static_cast<std::uint8_t>(
                    std::min(100, (leavesSeeing[t] * 100 + leaves - 1) / leaves));
                if (level.textures[t].frames > 1)
                {
                    for (unsigned f = 1; f < level.textures[t].frames && t + f < level.textures.size(); ++f)
                        level.textures[t + f].share = level.textures[t].share;
                }
            }
            // (The PVS's worst, for the report: what the header had before
            // the worst was taken as it is seen.)
            report.pvsWorstPolygons = worstPolygons;
            report.pvsWorstVertices = worstVertices;
            const SeenWorst seen = seenWorst(bsp, level, portals);
            // (Given up part way if stopped: not to be used.)
            if (stopped())
                return false;
            level.worstPolygons = static_cast<std::uint16_t>(std::min(seen.polygons, 0xFFFF));
            level.worstVertices = static_cast<std::uint16_t>(std::min(seen.vertices, 0xFFFF));
            level.farUnits = static_cast<std::uint32_t>(seen.farUnits);
            report.seenGivenUp = seen.givenUp;
            report.hotspots = seen.hotspots;
            // (The level with each liquid drawn as its rippling run instead,
            // and the DSi's light laid over the rest too.)
            auto withWater = [&](CookedLevel &copy, bool fine)
            {
                copy.surfaces = level.surfaces;
                for (const CookedLevel::WaterRun &run : level.water)
                {
                    copy.surfaces[run.surface].polygons = static_cast<std::uint16_t>(run.polygons);
                    copy.surfaces[run.surface].vertices = static_cast<std::uint16_t>(run.vertices);
                }
                if (!fine)
                    return;
                for (const CookedLevel::FineSurface &entry : level.dsiFine)
                {
                    copy.surfaces[entry.surface].polygons =
                        static_cast<std::uint16_t>(copy.surfaces[entry.surface].polygons + entry.polygons);
                    copy.surfaces[entry.surface].vertices =
                        static_cast<std::uint16_t>(copy.surfaces[entry.surface].vertices + entry.vertices);
                }
            };
            // ... and a DSi's, with the light laid over its surfaces: as many
            // as keep its worst view within kDsiFineMore polygons of this one, those
            // that put most light right for each polygon kept first (a tenth
            // of what is left let go at a time).
            if (!level.dsiFine.empty())
            {
                constexpr int kDsiFineMore = 150;
                std::stable_sort(level.dsiFine.begin(), level.dsiFine.end(),
                                 [](const CookedLevel::FineSurface &a, const CookedLevel::FineSurface &b)
                                 { return a.worth > b.worth; });
                CookedLevel fine = level;
                for (;;)
                {
                    fine.surfaces = level.surfaces;
                    for (const CookedLevel::FineSurface &entry : level.dsiFine)
                    {
                        fine.surfaces[entry.surface].polygons =
                            static_cast<std::uint16_t>(level.surfaces[entry.surface].polygons + entry.polygons);
                        fine.surfaces[entry.surface].vertices =
                            static_cast<std::uint16_t>(level.surfaces[entry.surface].vertices + entry.vertices);
                    }
                    const SeenWorst seenFine = seenWorst(bsp, fine, portals);
                    if (stopped())
                        return false;
                    report.dsiWorstPolygons = seenFine.polygons;
                    report.dsiWorstVertices = seenFine.vertices;
                    if (seenFine.polygons <= seen.polygons + kDsiFineMore || level.dsiFine.empty())
                        break;
                    level.dsiFine.resize(level.dsiFine.size() - std::max<std::size_t>(1, level.dsiFine.size() / 10));
                }
                std::sort(level.dsiFine.begin(), level.dsiFine.end(),
                          [](const CookedLevel::FineSurface &a, const CookedLevel::FineSurface &b)
                          { return a.surface < b.surface; });
                double before = 0, after = 0, texels = 0;
                for (const CookedLevel::FineSurface &entry : level.dsiFine)
                {
                    report.dsiFinePolygons += entry.polygons;
                    ++report.dsiFineSurfaces;
                    before += entry.before;
                    after += entry.after;
                    texels += entry.texels;
                }
                report.dsiErrorBefore = texels > 0 ? before / texels : 0;
                report.dsiErrorAfter = texels > 0 ? after / texels : 0;
            }
            if (!level.water.empty())
            {
                CookedLevel rippling = level;
                withWater(rippling, false);
                const SeenWorst seenWater = seenWorst(bsp, rippling, portals);
                report.waterWorstPolygons = seenWater.polygons;
                report.waterWorstVertices = seenWater.vertices;
                withWater(rippling, true);
                const SeenWorst seenBoth = seenWorst(bsp, rippling, portals);
                if (stopped())
                    return false;
                report.dsiWaterWorstPolygons = seenBoth.polygons;
                report.dsiWaterWorstVertices = seenBoth.vertices;
            }
        }
        return true;
    }
} // namespace hlds
