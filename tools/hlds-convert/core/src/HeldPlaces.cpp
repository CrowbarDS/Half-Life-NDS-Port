#include "hlds/HeldPlaces.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>

namespace hlds
{
    namespace
    {
        /// The player's eye, above the middle of their box.
        constexpr double kEyeAbove = 28.0;
        /// The flood's step. A wall in the standing hull is at least 32 units
        /// thick across and 72 up (the box's own size, even for a wall of no
        /// thickness), so two points a step apart never lie either side of one.
        constexpr int kStep = 8;
        constexpr int kHalfCells = static_cast<int>(kHeldReach) / kStep;
        constexpr int kCells = kHalfCells * 2 + 1;

        bool solidAt(const BspFile &bsp, std::int32_t root, const double *p)
        {
            std::int32_t at = root;
            while (at >= 0)
            {
                const BspClipNode &node = bsp.clipNodes[static_cast<std::size_t>(at)];
                const BspPlane &plane = bsp.planes[static_cast<std::size_t>(node.plane)];
                const double d = plane.type < 3 ? p[plane.type] - plane.dist
                                                : plane.normal[0] * p[0] + plane.normal[1] * p[1] +
                                                      plane.normal[2] * p[2] - plane.dist;
                at = node.children[d >= 0 ? 0 : 1];
            }
            return at == kContentsSolid;
        }

        /// A name a multi_manager key stands for: without its "#2" copy mark.
        std::string_view targetOfKey(std::string_view key)
        {
            const std::size_t hash = key.find('#');
            return hash == std::string_view::npos ? key : key.substr(0, hash);
        }

        /// Whether the map freezes the player as it begins.
        bool frozenAtStart(const std::vector<Entity> &entities)
        {
            std::set<std::string, std::less<>> freezes;
            for (const Entity &e : entities)
                if (e.className() == "trigger_playerfreeze" && !e.value("targetname").empty())
                    freezes.emplace(e.value("targetname"));
            if (freezes.empty())
                return false;
            auto firesFreeze = [&](std::string_view target)
            {
                if (freezes.count(target) != 0)
                    return true;
                // ... or through a multi_manager of that name.
                for (const Entity &e : entities)
                {
                    if (e.className() != "multi_manager" || e.value("targetname") != target)
                        continue;
                    for (const auto &[key, value] : e.pairs)
                        if (freezes.count(targetOfKey(key)) != 0)
                            return true;
                }
                return false;
            };
            for (const Entity &e : entities)
                if (e.className() == "trigger_auto" && firesFreeze(e.value("target")))
                    return true;
            return false;
        }
    } // namespace

    bool shutIn(const BspFile &bsp, const double *origin)
    {
        if (bsp.models.empty())
            return false;
        const std::int32_t root = bsp.clipHullRoot(0, 1);
        // (A start a little in the floor or the ceiling, as maps put them:
        // the nearest place up or down the player fits.)
        double start[3] = {origin[0], origin[1], origin[2]};
        bool found = false;
        for (int step = 0; step <= 9 && !found; ++step)
        {
            for (int sign : {1, -1})
            {
                start[2] = origin[2] + sign * step * 4.0;
                if (!solidAt(bsp, root, start))
                {
                    found = true;
                    break;
                }
            }
        }
        if (!found)
            return false;

        std::vector<std::uint8_t> seen(static_cast<std::size_t>(kCells) * kCells * kCells, 0);
        auto index = [](int x, int y, int z)
        { return (static_cast<std::size_t>(x) * kCells + static_cast<std::size_t>(y)) * kCells + static_cast<std::size_t>(z); };
        std::vector<std::uint32_t> open;
        open.push_back(static_cast<std::uint32_t>(index(kHalfCells, kHalfCells, kHalfCells)));
        seen[open.back()] = 1;
        static constexpr int kNext[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        while (!open.empty())
        {
            const std::uint32_t cell = open.back();
            open.pop_back();
            const int x = static_cast<int>(cell / (kCells * kCells));
            const int y = static_cast<int>(cell / kCells % kCells);
            const int z = static_cast<int>(cell % kCells);
            if (x == 0 || y == 0 || z == 0 || x == kCells - 1 || y == kCells - 1 || z == kCells - 1)
                return false; // got as far as the reach: a way out
            for (const auto &n : kNext)
            {
                const int nx = x + n[0], ny = y + n[1], nz = z + n[2];
                const std::size_t at = index(nx, ny, nz);
                if (seen[at] != 0)
                    continue;
                seen[at] = 1;
                const double p[3] = {start[0] + (nx - kHalfCells) * kStep, start[1] + (ny - kHalfCells) * kStep,
                                     start[2] + (nz - kHalfCells) * kStep};
                if (!solidAt(bsp, root, p))
                    open.push_back(static_cast<std::uint32_t>(at));
            }
        }
        return true;
    }

    std::vector<HeldPlace> heldPlaces(const BspFile &bsp, const std::vector<Entity> &entities)
    {
        std::vector<HeldPlace> held;
        const bool frozen = frozenAtStart(entities);
        for (std::size_t i = 0; i < entities.size(); ++i)
        {
            const Entity &e = entities[i];
            const std::string_view kind = e.className();
            double at[3];
            if (!e.vec3("origin", at))
                continue;
            HeldPlace place;
            place.entity = static_cast<int>(i);
            if (kind == "trigger_camera")
            {
                place.why = HeldWhy::Camera;
                for (int a = 0; a < 3; ++a)
                    place.eye[a] = at[a];
                held.push_back(place);
                continue;
            }
            // Where the middle of the player's box is put: a start's own
            // place, a unit up; a destination's place is the feet.
            double origin[3] = {at[0], at[1], at[2] + 1};
            if (kind == "info_teleport_destination")
                origin[2] += 36;
            else if (kind != "info_player_start")
                continue;
            if (kind == "info_player_start" && frozen)
                place.why = HeldWhy::FrozenStart;
            else if (shutIn(bsp, origin))
                place.why = kind == "info_player_start" ? HeldWhy::Start : HeldWhy::Destination;
            else
                continue;
            place.eye[0] = origin[0];
            place.eye[1] = origin[1];
            place.eye[2] = origin[2] + kEyeAbove;
            held.push_back(place);
        }
        return held;
    }
} // namespace hlds
