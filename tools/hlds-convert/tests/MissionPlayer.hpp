#pragma once
// Two players who play a Decay mission through by themselves: from where each
// stands, everywhere they can walk, climb, jump, crawl and swim is found, and
// whatever is there to be done is done -- triggers stood in, buttons and
// wheels used, monsters killed, what breaks broken -- until the mission ends.
// What they cannot come to, nobody can: a mission they do not finish has
// something in its way.
//
// (They are put where they go, and nothing hurts them enough: what is asked is
// whether the map can be done, not how well.)

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "TestGame.hpp"

namespace hldstest
{
    using namespace hldata;

    /// Everywhere one player can come to from a place, as the map now is.
    class Reach
    {
    public:
        struct Place
        {
            fx at[3];
            bool crouched;
            bool stride = false; ///< come to by a long stride (strides): one to each 48 units is enough
            bool tight = false;  ///< up against something, less than a step from anywhere else
        };
        /// Where each place leads, kept from one search to the next: only
        /// what is near something that has moved since is looked at again.
        struct Ways
        {
            struct Way
            {
                Place from;
                std::vector<Place> to;
            };
            struct Stood
            {
                fx mins[3], maxs[3];
                std::int32_t axes[9];
                int state;
            };
            std::unordered_map<std::uint64_t, Way> known;
            std::vector<Stood> stood;
        };
        explicit Reach(Ways &ways) : ways_(ways) {}

        std::vector<Place> places;
        bool found = false; ///< `until` was come to
        bool strides = false; ///< twice as far at a time on open, level ground (a map all outdoors)

        /// (Given `until`, no further than to a place near it.)
        void from(const MoveWorld &real, const fx *start, bool crouched, const fx *until = nullptr)
        {
            found = false;
            world_ = real;
            world_.boxCount = 0; // (who stands in the way goes away, or is killed)
            places.clear();
            seen_.clear();
            strode_.clear();
            forget();
            Place first{{start[0], start[1], start[2]}, crouched};
            if (!positionFree(world_, crouched, first.at) && !crouched && positionFree(world_, true, first.at))
                first.crouched = true;
            add(first);
            std::size_t n = 0;
            const auto all = [&]
            {
                for (; n < places.size() && places.size() < 60000 && !found; ++n)
                {
                    lead(places[n], kPlain);
                    const fx *at = places[n].at;
                    found = until != nullptr && std::abs(at[0] - until[0]) < fxFromInt(40) && std::abs(at[1] - until[1]) < fxFromInt(40) &&
                            std::abs(at[2] - until[2]) < fxFromInt(40);
                }
            };
            all();
            // Then the passages hardly wider than they are, which lie between
            // two steps. (Last: where a whole step stands is the better place,
            // not up against a wall, or on the sill of a lift.)
            for (std::size_t m = 0; m < places.size() && places.size() < 60000 && !found; ++m)
            {
                lead(places[m], kTight);
                all();
            }
        }
        /// ... and what they can come to besides with the other player's help:
        /// from on top of them, where both can be.
        void helped(const Reach &other)
        {
            const std::size_t alone = places.size();
            for (std::size_t n = 0; n < places.size() && places.size() < 60000; ++n)
                if (n >= alone)
                    lead(places[n], kPlain);
                else if (!places[n].crouched && other.seen_.count(key(places[n].at)) != 0)
                    lead(places[n], kHeld);
        }
        bool has(const Place &p) const { return seen_.count(key(p.at)) != 0; }
        /// The nearest place to a box, whose own box meets it grown by `more`.
        const Place *touching(const fx *mins, const fx *maxs, fx more = 0) const
        {
            const Place *best = nullptr;
            std::int64_t least = 0;
            for (const Place &p : places)
            {
                const fx tall = p.crouched ? fxFromInt(18) : fxFromInt(36), wide = fxFromInt(16);
                bool in = true;
                std::int64_t off = 0;
                for (int a = 0; a < 3 && in; ++a)
                {
                    const fx half = a == 2 ? tall : wide;
                    in = p.at[a] + half + more > mins[a] && p.at[a] - half - more < maxs[a];
                    const std::int64_t d = fxToInt(p.at[a] - (mins[a] + maxs[a]) / 2);
                    off += d * d;
                }
                if (in && (best == nullptr || off < least))
                    best = &p, least = off;
            }
            return best;
        }
        /// The nearest place on what moves, `mover`'s own floor under it; null if none.
        const Place *upon(int mover, const fx *mins, const fx *maxs) const
        {
            const Place *best = nullptr;
            std::int64_t least = 0;
            for (const Place &p : places)
            {
                if (p.at[0] < mins[0] || p.at[0] > maxs[0] || p.at[1] < mins[1] || p.at[1] > maxs[1] || p.at[2] < mins[2])
                    continue;
                const fx under[3] = {p.at[0], p.at[1], p.at[2] - fxFromInt(3)};
                const Trace tr = traceAll(world_, p.crouched, p.at, under);
                const std::int64_t dx = fxToInt(p.at[0] - (mins[0] + maxs[0]) / 2), dy = fxToInt(p.at[1] - (mins[1] + maxs[1]) / 2);
                if (tr.hit && tr.mover == mover && (best == nullptr || dx * dx + dy * dy < least))
                    best = &p, least = dx * dx + dy * dy;
            }
            return best;
        }
        bool wet(const fx *at) const { return isLiquid(pointContents(world_, at)); }

    private:
        static constexpr int kGrid = 24, kStride = 2;
        static constexpr int kWay[8][2] = {{24, 0}, {-24, 0}, {0, 24}, {0, -24}, {17, 17}, {17, -17}, {-17, 17}, {-17, -17}};
        Ways &ways_;
        std::vector<Place> *to_ = nullptr;
        MoveWorld world_;
        std::unordered_map<std::uint64_t, char> seen_, strode_;

        static std::uint64_t key(const fx *at)
        {
            std::uint64_t k = 0;
            for (int a = 0; a < 3; ++a)
                k = k << 20 | static_cast<std::uint64_t>((fxToInt(at[a]) + 40000) / (a == 2 ? 32 : kGrid));
            return k;
        }
        /// What has moved since the last search, and the ways near it.
        void forget()
        {
            std::vector<typename Ways::Stood> now;
            const auto stands = [&](const fx *mins, const fx *maxs, const std::int32_t *axes, int state)
            {
                typename Ways::Stood s{};
                std::copy(mins, mins + 3, s.mins), std::copy(maxs, maxs + 3, s.maxs);
                if (axes != nullptr)
                    std::copy(axes, axes + 9, s.axes);
                s.state = state;
                now.push_back(s);
            };
            for (int i = 0; i < world_.moverCount; ++i)
            {
                const MoverHull &m = world_.movers[i];
                stands(m.mins, m.maxs, m.axes, m.solid | m.present << 1 | m.contents << 8);
            }
            for (int i = 0; i < world_.ladderCount; ++i)
                stands(world_.ladders[i].mins, world_.ladders[i].maxs, nullptr, world_.ladders[i].active);
            if (now.size() != ways_.stood.size())
                ways_.known.clear();
            std::vector<std::array<int, 5>> moved; // (x, y from and to; z from: a drop is any height)
            for (std::size_t i = 0; i < now.size() && now.size() == ways_.stood.size(); ++i)
            {
                const auto &a = now[i], &b = ways_.stood[i];
                if (std::memcmp(&a, &b, sizeof(a)) == 0)
                    continue;
                for (const auto *s : {&a, &b})
                    moved.push_back({fxToInt(s->mins[0]) - 230, fxToInt(s->maxs[0]) + 230, fxToInt(s->mins[1]) - 230, fxToInt(s->maxs[1]) + 230,
                                     fxToInt(s->mins[2]) - 200});
            }
            if (!moved.empty())
                std::erase_if(ways_.known, [&](const auto &known)
                              {
                                  const int at[3] = {fxToInt(known.second.from.at[0]), fxToInt(known.second.from.at[1]), fxToInt(known.second.from.at[2])};
                                  for (const auto &m : moved)
                                      if (at[0] >= m[0] && at[0] <= m[1] && at[1] >= m[2] && at[1] <= m[3] && at[2] >= m[4])
                                          return true;
                                  return false;
                              });
            ways_.stood = std::move(now);
        }
        /// Everywhere a place leads: as it was found before, or looked for.
        enum How
        {
            kPlain,
            kHeld, ///< from on top of the other player
            kTight ///< as far as there is room, where there is none for a step
        };
        void lead(Place p, How how) // (a copy: the list grows)
        {
            std::uint64_t k = p.crouched ? 14695981039346656037ull : 1099511628211ull;
            for (int a = 0; a < 3; ++a)
                k = (k ^ static_cast<std::uint32_t>(p.at[a])) * 1099511628211ull, k ^= k >> 29;
            k = (k & ~std::uint64_t(3)) | static_cast<unsigned>(how);
            auto [it, fresh] = ways_.known.try_emplace(k);
            typename Ways::Way &way = it->second;
            if (fresh || !std::equal(p.at, p.at + 3, way.from.at) || p.crouched != way.from.crouched)
            {
                way.from = p;
                way.to.clear();
                to_ = &way.to;
                if (how == kHeld)
                    above(p);
                else if (how == kTight)
                    tight(p);
                else
                    around(p);
                to_ = nullptr;
            }
            for (const Place &q : way.to)
                add(q);
        }
        void add(const Place &p)
        {
            if (to_ != nullptr)
            {
                to_->push_back(p);
                return;
            }
            if (p.stride)
            {
                std::uint64_t k = 1;
                for (int a = 0; a < 3; ++a)
                    k = k << 20 | static_cast<std::uint64_t>((fxToInt(p.at[a]) + 40000) / (a == 2 ? 64 : kGrid * kStride));
                if (!strode_.emplace(k, 1).second)
                    return;
            }
            if (seen_.emplace(key(p.at), 1).second)
                places.push_back(p);
        }
        bool clear(bool crouched, const fx *from, const fx *to, fx *end = nullptr) const
        {
            const Trace tr = traceAll(world_, crouched, from, to);
            if (end != nullptr)
                for (int a = 0; a < 3; ++a)
                    end[a] = tr.endPos[a];
            return !tr.startSolid && !tr.allSolid && tr.fraction >= kFractionOne;
        }
        bool onLadder(const Place &p) const
        {
            const fx tall = p.crouched ? fxFromInt(18) : fxFromInt(36), wide = fxFromInt(18);
            for (int i = 0; i < world_.ladderCount; ++i)
            {
                const LadderVolume &l = world_.ladders[i];
                if (l.active && p.at[0] + wide >= l.mins[0] && p.at[0] - wide <= l.maxs[0] && p.at[1] + wide >= l.mins[1] &&
                    p.at[1] - wide <= l.maxs[1] && p.at[2] + tall >= l.mins[2] && p.at[2] - tall <= l.maxs[2])
                    return true;
            }
            return false;
        }
        /// Let go in the air at `at`: where they come down, unless they float.
        void drop(const fx *at, bool crouched)
        {
            Place p{{at[0], at[1], at[2]}, crouched};
            if (!wet(at) && !onLadder(p))
            {
                const fx down[3] = {at[0], at[1], at[2] - fxFromInt(4000)};
                fx end[3];
                if (clear(crouched, at, down, end))
                    return; // (nothing under it)
                p.at[2] = end[2];
                // (Falling past water or a ladder stops there.)
                for (fx z = at[2]; z > end[2]; z -= fxFromInt(48))
                {
                    const fx mid[3] = {at[0], at[1], z};
                    Place on{{mid[0], mid[1], mid[2]}, crouched};
                    if (wet(mid) || onLadder(on))
                    {
                        add(on);
                        break;
                    }
                }
            }
            if (p.crouched && positionFree(world_, false, p.at))
                p.crouched = false;
            else if (p.crouched)
            {
                const fx up[3] = {p.at[0], p.at[1], p.at[2] + fxFromInt(18)};
                if (positionFree(world_, false, up))
                    p.crouched = false, p.at[2] = up[2];
            }
            add(p);
        }
        /// From on top of the other player, who stands there: off, and up in a
        /// jump, crouched.
        void above(const Place &p)
        {
            for (int up = 72; up <= 134; up += 8)
            {
                const fx to[3] = {p.at[0], p.at[1], p.at[2] + fxFromInt(up - 18)};
                if (!clear(true, p.at, to))
                    break;
                for (int w = 0; w < 8; ++w)
                {
                    const fx off[3] = {to[0] + fxFromInt(kWay[w][0] * 2), to[1] + fxFromInt(kWay[w][1] * 2), to[2]};
                    if (clear(true, to, off))
                        drop(off, true);
                }
            }
        }
        void tight(const Place &p)
        {
            for (const auto &way : kWay)
            {
                const fx to[3] = {p.at[0] + fxFromInt(way[0]), p.at[1] + fxFromInt(way[1]), p.at[2]};
                fx end[3];
                if (!clear(p.crouched, p.at, to, end) && std::max(std::abs(end[0] - p.at[0]), std::abs(end[1] - p.at[1])) >= fxFromInt(6))
                    drop(end, p.crouched);
            }
            for (Place &q : *to_)
                q.tight = true;
        }
        void around(const Place &p)
        {
            const bool floats = wet(p.at) || onLadder(p);
            if (strides && !p.crouched && !floats)
            {
                fx down[8][3];
                bool level = true;
                for (int w = 0; w < 8 && level; ++w)
                {
                    const fx to[3] = {p.at[0] + fxFromInt(kWay[w][0] * kStride), p.at[1] + fxFromInt(kWay[w][1] * kStride), p.at[2] + fxFromInt(1)};
                    const fx from[3] = {p.at[0], p.at[1], to[2]}, under[3] = {to[0], to[1], to[2] - fxFromInt(24)};
                    level = clear(false, from, to) && !clear(false, to, under, down[w]) && std::abs(down[w][2] - p.at[2]) < fxFromInt(18);
                }
                if (level)
                {
                    for (const auto &to : down)
                        add(Place{{to[0], to[1], to[2]}, false, true});
                    return;
                }
            }
            if (!p.crouched && !floats)
            {
                // (Over a hatch only someone crouched fits through.)
                const fx feet[3] = {p.at[0], p.at[1], p.at[2] - fxFromInt(18)}, under[3] = {p.at[0], p.at[1], p.at[2] - fxFromInt(58)};
                if (clear(true, feet, under))
                    drop(under, true);
            }
            for (const bool low : {false, true})
            {
                if (!low && p.crouched)
                    continue;
                fx base[3] = {p.at[0], p.at[1], p.at[2]};
                if (low && !p.crouched)
                {
                    base[2] -= fxFromInt(18); // (the feet stay)
                    if (!positionFree(world_, true, base))
                        base[2] += fxFromInt(18);
                }
                bool open = true;
                for (const auto &way : kWay)
                {
                    const fx d[2] = {fxFromInt(way[0]), fxFromInt(way[1])};
                    // On the level, up a step, or in a jump.
                    bool went = false;
                    for (const int up : {0, 18, 31, 44, low ? 62 : 44})
                    {
                        const fx above[3] = {base[0], base[1], base[2] + fxFromInt(up)};
                        if (up != 0 && !clear(low, base, above))
                            break;
                        const fx to[3] = {above[0] + d[0], above[1] + d[1], above[2]};
                        if (clear(low, above, to))
                        {
                            drop(to, low);
                            went = true;
                            break;
                        }
                    }
                    open = open && went;
                    // Over a gap: a running jump, and what a way past the
                    // edge of something is.
                    if (went && !floats)
                    {
                        const fx beyond[3] = {base[0] + d[0], base[1] + d[1], base[2]};
                        const fx under[3] = {beyond[0], beyond[1], beyond[2] - fxFromInt(40)};
                        if (clear(low, beyond, under))
                        {
                            const fx above[3] = {base[0], base[1], base[2] + fxFromInt(low ? 60 : 40)};
                            if (clear(low, base, above))
                                for (const int far : {3, 5, 7})
                                {
                                    const fx to[3] = {above[0] + d[0] * far, above[1] + d[1] * far, above[2]};
                                    if (!clear(low, above, to))
                                        break;
                                    drop(to, low);
                                }
                        }
                    }
                }
                if (open)
                    break; // (nothing in the way standing: no need to crawl)
            }
            if (floats)
            {
                for (const int way : {32, -32}) // (key's own step: every one is a place of its own)
                {
                    const fx to[3] = {p.at[0], p.at[1], p.at[2] + fxFromInt(way)};
                    fx end[3];
                    clear(p.crouched, p.at, to, end);
                    drop(end, p.crouched);
                }
            }
        }
    };
} // namespace hldstest
