#include "hlds/HeavyMaps.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string>

#include "HlSprite.hpp"
#include "hlds/NumberText.hpp"

namespace hlds
{
    using hldata::RenderClass;

    namespace
    {
        using Point = std::array<double, 3>;

        double off(const BspPlane &plane, const Point &p)
        {
            return plane.normal[0] * p[0] + plane.normal[1] * p[1] + plane.normal[2] * p[2] - plane.dist;
        }

        std::vector<Point> outline(const BspFile &bsp, const BspFace &face)
        {
            std::vector<Point> points;
            for (int i = 0; i < face.edgeCount; ++i)
            {
                const float *p = bsp.faceVertex(face, i).point;
                points.push_back({p[0], p[1], p[2]});
            }
            return points;
        }

        /// The part of a polygon on one side of a plane, and `slack` past it.
        std::vector<Point> clipped(const std::vector<Point> &polygon, const BspPlane &plane, bool front, double slack)
        {
            std::vector<Point> kept;
            const double sign = front ? 1 : -1;
            for (std::size_t i = 0; i < polygon.size(); ++i)
            {
                const Point &a = polygon[i], &b = polygon[(i + 1) % polygon.size()];
                const double da = sign * off(plane, a) + slack, db = sign * off(plane, b) + slack;
                if (da >= 0)
                    kept.push_back(a);
                if ((da > 0 && db < 0) || (da < 0 && db > 0))
                {
                    const double t = da / (da - db);
                    kept.push_back({a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t});
                }
            }
            return kept;
        }

        void descend(const BspFile &bsp, int child, const std::vector<Point> &polygon, std::vector<int> &leaves)
        {
            // (On a leaf's own wall counts as in it: half a unit.)
            constexpr double kSlack = 0.5;
            while (child >= 0)
            {
                const BspNode &node = bsp.nodes[child];
                const BspPlane &plane = bsp.planes[node.plane];
                double lo = 1e30, hi = -1e30;
                for (const Point &p : polygon)
                {
                    lo = std::min(lo, off(plane, p));
                    hi = std::max(hi, off(plane, p));
                }
                if (lo > kSlack)
                    child = node.children[0];
                else if (hi < -kSlack)
                    child = node.children[1];
                else
                {
                    const std::vector<Point> front = clipped(polygon, plane, true, kSlack);
                    if (front.size() >= 3)
                        descend(bsp, node.children[0], front, leaves);
                    const std::vector<Point> back = clipped(polygon, plane, false, kSlack);
                    if (back.size() < 3)
                        return;
                    descend(bsp, node.children[1], back, leaves);
                    return;
                }
            }
            const int leaf = -(child + 1);
            if (leaf > 0 && bsp.leaves[leaf].contents != kContentsSolid)
                leaves.push_back(leaf);
        }
    } // namespace

    bool isHeavyMap(std::string_view name)
    {
        std::string lower(name);
        for (char &c : lower)
            c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        for (const char *map : {"pool_party", "contamination", "disposal", "rocket_frenzy",
                                // Decay's (the header has how they were chosen).
                                "dy_accident1", "dy_accident2", "dy_dampen", "dy_dorms",
                                "dy_focus", "dy_uplink"})
        {
            if (lower == map)
                return true;
        }
        return false;
    }

    std::vector<char> mergedModels(const BspFile &bsp, const std::vector<Entity> &entities,
                                   const std::vector<BrushInfo> &brushes)
    {
        std::vector<char> merged(bsp.models.size(), 0);
        std::vector<int> owners(bsp.models.size(), 0);
        for (const BrushInfo &brush : brushes)
            ++owners[brush.model];
        for (const BrushInfo &brush : brushes)
        {
            if (brush.className != "func_wall" && brush.className != "func_illusionary")
                continue;
            if (brush.renderClass != RenderClass::Opaque && brush.renderClass != RenderClass::Cutout)
                continue;
            const Entity &entity = entities[brush.entity];
            if (owners[brush.model] != 1 || brush.hasPivot || brush.startsOff || brush.startsUnseen ||
                brush.additive || !entity.value("targetname").empty())
                continue;
            if (std::atoi(std::string(entity.value("renderfx")).c_str()) != 0)
                continue;
            const int skin = std::atoi(std::string(entity.value("skin")).c_str());
            if (skin <= hldata::kContentsWater && skin >= hldata::kContentsLava)
                continue;
            const BspModel &model = bsp.models[brush.model];
            bool plain = model.faceCount > 0;
            for (int f = model.firstFace; plain && f < model.firstFace + model.faceCount; ++f)
                plain = !isWarpedTexture(bsp.textures[bsp.texInfos[bsp.faces[f].texInfo].miptex].name);
            merged[brush.model] = plain ? 1 : 0;
        }
        return merged;
    }

    int thinGlows(const BspFile &bsp, std::vector<Entity> &entities)
    {
        struct Glow
        {
            Entity *entity;
            Point at;       ///< the middle of those that are in it
            double seen;    ///< how much of what is behind it is left (0..1)
            int count;
            std::string look; ///< all else about it
        };
        std::vector<Glow> glows;
        const auto number = [](const Entity &entity, std::string_view key, double otherwise)
        {
            const std::string_view text = entity.value(key);
            return text.empty() ? otherwise : readNumber(text);
        };
        const auto open = [&](const Point &a, const Point &b)
        {
            const double length = std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
            const int steps = static_cast<int>(length / 2) + 1;
            for (int i = 0; i <= steps; ++i)
            {
                const double t = static_cast<double>(i) / steps;
                const double p[3] = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
                if (bsp.leaves[bsp.leafAt(p)].contents == hldata::kContentsSolid)
                    return false;
            }
            return true;
        };
        const auto set = [](Entity &entity, std::string_view key, const std::string &value)
        {
            for (auto &pair : entity.pairs)
            {
                if (pair.first == key)
                {
                    pair.second = value;
                    return;
                }
            }
            entity.pairs.emplace_back(std::string(key), value);
        };

        int joined = 0;
        for (Entity &entity : entities)
        {
            const std::string_view cls = entity.className();
            double at[3];
            if ((cls != "env_glow" && cls != "env_sprite") || !entity.value("targetname").empty() ||
                !entity.vec3("origin", at))
                continue;
            Glow glow{&entity, {at[0], at[1], at[2]}, 0, 1, std::string(cls)};
            for (const std::string_view key : {"model", "rendermode", "renderfx", "rendercolor", "scale", "framerate",
                                               "spawnflags"})
                glow.look += "|" + std::string(entity.value(key));
            glow.seen = 1 - std::clamp(number(entity, "renderamt", 255) / 255, 0.0, 1.0);
            const int mode = static_cast<int>(number(entity, "rendermode", 0));
            Glow *with = nullptr;
            for (Glow &other : glows)
            {
                if (mode != 3 && mode != 5) // (only light adds up)
                    break;
                const double apart = std::hypot(at[0] - other.at[0], at[1] - other.at[1], at[2] - other.at[2]);
                if (other.count == 1 && other.look == glow.look && apart <= kGlowsApart && open(glow.at, other.at))
                {
                    with = &other;
                    break;
                }
            }
            if (with == nullptr)
            {
                glows.push_back(glow);
                continue;
            }
            for (int a = 0; a < 3; ++a)
                with->at[a] = (with->at[a] + at[a]) / 2;
            with->seen *= glow.seen;
            ++with->count;
            ++joined;
            set(entity, "classname", "info_null"); // (the game takes one away as the map starts)
        }
        for (const Glow &glow : glows)
        {
            Entity &entity = *glow.entity;
            const int mode = static_cast<int>(number(entity, "rendermode", 0));
            if (glow.count > 1)
            {
                set(entity, "origin", fixedText(glow.at[0], 2) + " " + fixedText(glow.at[1], 2) + " " + fixedText(glow.at[2], 2));
                set(entity, "renderamt", fixedText(255 * (1 - glow.seen), 1));
            }
            // (Its strength as the console has it, of 31.)
            const double strength =
                std::max(1.0, std::round((mode == 0 ? 255 : number(entity, "renderamt", 255)) * 31 / 255));
            const bool fades = (entity.className() == "env_glow" || mode == 3) && number(entity, "renderfx", 0) != 14;
            double far;
            if (fades) // (glowFalloff: under one and a half of 31)
                far = std::max(256.0, std::sqrt(hldata::kGlowFalloff * strength / 1.5));
            else // (four pixels, of a picture 64 across; a unit is 127 over its distance)
                far = std::max(512.0, 32 * std::max(number(entity, "scale", 1), 1.0 / 16) * 127 / 2);
            set(entity, kSpriteFarKey, std::to_string(static_cast<int>(std::min(far, 65535.0))));
        }
        return joined;
    }

    std::vector<int> leavesOfFace(const BspFile &bsp, const BspFace &face)
    {
        std::vector<int> leaves;
        const std::vector<Point> polygon = outline(bsp, face);
        if (polygon.size() >= 3)
            descend(bsp, bsp.models[0].headNode[0], polygon, leaves);
        std::sort(leaves.begin(), leaves.end());
        leaves.erase(std::unique(leaves.begin(), leaves.end()), leaves.end());
        return leaves;
    }

    bool facesSolid(const BspFile &bsp, const BspFace &face)
    {
        // The outline moved a little out, and asked of the tree itself: a
        // spot test would miss a corner that shows.
        const BspPlane &plane = bsp.planes[face.plane];
        const double out = face.side != 0 ? -1.0 : 1.0;
        std::vector<Point> polygon = outline(bsp, face);
        if (polygon.size() < 3)
            return false;
        // (... and drawn in from its own sides, or the leaf beside it, which
        // it only touches, would count.)
        Point middle{0, 0, 0};
        for (const Point &p : polygon)
        {
            for (int a = 0; a < 3; ++a)
                middle[a] += p[a] / static_cast<double>(polygon.size());
        }
        for (Point &p : polygon)
        {
            double length = 0;
            for (int a = 0; a < 3; ++a)
                length += (middle[a] - p[a]) * (middle[a] - p[a]);
            length = std::sqrt(length);
            const double in = length > 0 ? std::min(0.5, 1.0 / length) : 0;
            for (int a = 0; a < 3; ++a)
                p[a] += (middle[a] - p[a]) * in + plane.normal[a] * out;
        }
        std::vector<int> leaves;
        descend(bsp, bsp.models[0].headNode[0], polygon, leaves);
        return leaves.empty();
    }
} // namespace hlds
