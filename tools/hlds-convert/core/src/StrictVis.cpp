#include "hlds/StrictVis.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

#include "HlLevel.hpp"
#include "hlds/Portals.hpp"
#include "hlds/Stop.hpp"

namespace hlds
{
    namespace
    {
        using Point = std::array<double, 3>;

        /// A hole of a leaf, as the lines are drawn from it.
        struct Hole
        {
            std::vector<Point> corners;
            double out[3]; ///< the way out of the leaf, unit length
            int beyond = 0; ///< the leaf there
        };

        /// The same numbers on every machine, and for every thread's share.
        struct Dice
        {
            std::uint64_t state;
            std::uint32_t next()
            {
                state += 0x9E3779B97F4A7C15ull;
                std::uint64_t z = state;
                z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
                z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
                return static_cast<std::uint32_t>((z ^ (z >> 31)) >> 32);
            }
            double unit() { return (next() >> 8) * (1.0 / 16777216.0); }
            int below(int n) { return static_cast<int>((static_cast<std::uint64_t>(next()) * n) >> 32); }
        };

        Point between(const Point &a, const Point &b, double t)
        {
            return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
        }

        /// Somewhere in a hole: in one of its triangles, a hair in from the
        /// edges (they lie on the walls).
        Point somewhereIn(const Hole &hole, Dice &dice)
        {
            const int n = static_cast<int>(hole.corners.size());
            const int k = 1 + dice.below(n - 2);
            double u = dice.unit(), v = dice.unit();
            if (u + v > 1.0)
                u = 1.0 - u, v = 1.0 - v;
            Point at, middle{0, 0, 0};
            for (const Point &c : hole.corners)
                for (int a = 0; a < 3; ++a)
                    middle[a] += c[a] / n;
            for (int a = 0; a < 3; ++a)
            {
                at[a] = hole.corners[0][a] + u * (hole.corners[k][a] - hole.corners[0][a]) +
                        v * (hole.corners[k + 1][a] - hole.corners[0][a]);
                at[a] += (middle[a] - at[a]) * 0.01;
            }
            return at;
        }

        /// The world's tree, as the lines go down it: what is asked of a
        /// node in one place, and of a leaf whether it stops a line.
        struct Tree
        {
            struct Node
            {
                double normal[3], dist;
                int axis; ///< 0..2: the plane is square to that axis; 3: to none
                int children[2];
            };
            enum class Leaf : std::uint8_t
            {
                Open,
                Solid,
                Sky
            };
            std::vector<Node> nodes;
            std::vector<Leaf> leaves;
            int root;

            explicit Tree(const BspFile &bsp) : root(bsp.models[0].headNode[0])
            {
                nodes.reserve(bsp.nodes.size());
                for (const BspNode &from : bsp.nodes)
                {
                    const BspPlane &plane = bsp.planes[from.plane];
                    Node node{{plane.normal[0], plane.normal[1], plane.normal[2]}, plane.dist, 3,
                              {from.children[0], from.children[1]}};
                    for (int a = 0; a < 3; ++a)
                        if (plane.normal[a] == 1.0f)
                            node.axis = a;
                    nodes.push_back(node);
                }
                for (std::size_t i = 0; i < bsp.leaves.size(); ++i)
                    leaves.push_back(i == 0 || bsp.leaves[i].contents == hldata::kContentsSolid ? Leaf::Solid
                                     : bsp.leaves[i].contents == hldata::kContentsSky          ? Leaf::Sky
                                                                                                : Leaf::Open);
            }
        };

        struct Tracer
        {
            const Tree &tree;
            struct Crossing
            {
                int leaf;
                double at; ///< along the line, 0 to 1
            };
            std::vector<Crossing> crossed;

            /// The line from `from` to `to`, leaf by leaf (into `crossed`);
            /// false if solid or sky is in its way. (A quarter of a unit of
            /// solid is a corner touched, not a wall.)
            bool open(const Point &from, const Point &to)
            {
                crossed.clear();
                const double way[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
                const double length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
                const double hair = length > 0 ? 0.25 / length : 1.0;
                struct Part
                {
                    int child;
                    double from, to;
                };
                Part waiting[256];
                int count = 0;
                waiting[count++] = {tree.root, 0.0, 1.0};
                while (count > 0)
                {
                    const Part part = waiting[--count];
                    if (part.child < 0)
                    {
                        const int leaf = -(part.child + 1);
                        const Tree::Leaf kind = tree.leaves[leaf];
                        if (kind == Tree::Leaf::Solid)
                        {
                            if (part.to - part.from > hair)
                                return false;
                            continue;
                        }
                        crossed.push_back({leaf, part.from});
                        if (kind == Tree::Leaf::Sky && part.to - part.from > hair)
                            return part.to >= 1.0 - hair;
                        continue;
                    }
                    const Tree::Node &node = tree.nodes[part.child];
                    double start, along;
                    if (node.axis < 3)
                    {
                        start = from[node.axis] - node.dist;
                        along = way[node.axis];
                    }
                    else
                    {
                        const double *n = node.normal;
                        start = n[0] * from[0] + n[1] * from[1] + n[2] * from[2] - node.dist;
                        along = n[0] * way[0] + n[1] * way[1] + n[2] * way[2];
                    }
                    const double a = start + along * part.from, b = start + along * part.to;
                    if (count + 2 > 256)
                        return true; // (deeper than any map: called open)
                    if (a >= 0 && b >= 0)
                        waiting[count++] = {node.children[0], part.from, part.to};
                    else if (a <= 0 && b <= 0)
                        waiting[count++] = {node.children[1], part.from, part.to};
                    else
                    {
                        const double t = std::clamp(-start / along, part.from, part.to);
                        const int first = a > 0 ? 0 : 1;
                        waiting[count++] = {node.children[first ^ 1], t, part.to};
                        waiting[count++] = {node.children[first], part.from, t};
                    }
                }
                return true;
            }
        };
    } // namespace

    StrictVisReport tightenVisibility(BspFile &bsp, const StrictVisOptions &options)
    {
        StrictVisReport report;
        const int leaves = bsp.visLeafCount();
        const std::size_t rowBytes = static_cast<std::size_t>((leaves + 7) / 8);
        if (bsp.visibility.empty() || leaves <= 0 || leaves >= static_cast<int>(bsp.leaves.size()))
            return report;
        const Tree tree(bsp);
        const std::vector<LeafPortal> portals = buildPortals(bsp);
        std::vector<std::vector<Hole>> holes(static_cast<std::size_t>(leaves) + 1);
        for (const LeafPortal &portal : portals)
        {
            if (portal.winding.size() < 3)
                continue;
            // The way across, from its corners; and which side leaves[0] is
            // on: the front of the plane it was cut from.
            double n[3] = {0, 0, 0};
            const Point &o = portal.winding[0];
            for (std::size_t k = 1; k + 1 < portal.winding.size(); ++k)
            {
                const Point &p = portal.winding[k], &q = portal.winding[k + 1];
                const double a[3] = {p[0] - o[0], p[1] - o[1], p[2] - o[2]};
                const double b[3] = {q[0] - o[0], q[1] - o[1], q[2] - o[2]};
                n[0] += a[1] * b[2] - a[2] * b[1];
                n[1] += a[2] * b[0] - a[0] * b[2];
                n[2] += a[0] * b[1] - a[1] * b[0];
            }
            const double size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (size <= 0)
                continue;
            Point middle{0, 0, 0};
            for (const Point &p : portal.winding)
                for (int a = 0; a < 3; ++a)
                    middle[a] += p[a] / static_cast<double>(portal.winding.size());
            // Which side is leaves[0]'s: where its box is, by its middle and
            // the other's.
            double side = 0;
            const BspLeaf &one = bsp.leaves[portal.leaves[0]], &two = bsp.leaves[portal.leaves[1]];
            for (const double off : {0.5, 0.1, 2.0})
            {
                const double up[3] = {middle[0] + n[0] / size * off, middle[1] + n[1] / size * off,
                                      middle[2] + n[2] / size * off};
                const double down[3] = {middle[0] - n[0] / size * off, middle[1] - n[1] / size * off,
                                        middle[2] - n[2] / size * off};
                const int above = bsp.leafAt(up), below = bsp.leafAt(down);
                if (above == portal.leaves[0] || below == portal.leaves[1])
                    side = -1;
                else if (above == portal.leaves[1] || below == portal.leaves[0])
                    side = 1;
                if (side != 0)
                    break;
            }
            if (side == 0)
            {
                for (int a = 0; a < 3; ++a)
                    side += n[a] * ((two.mins[a] + two.maxs[a]) - (one.mins[a] + one.maxs[a]));
                side = side >= 0 ? 1 : -1;
            }
            for (int k = 0; k < 2; ++k)
            {
                const int leaf = portal.leaves[k];
                if (leaf < 1 || leaf > leaves)
                    continue;
                Hole hole;
                hole.corners.assign(portal.winding.begin(), portal.winding.end());
                hole.beyond = portal.leaves[k ^ 1];
                for (int a = 0; a < 3; ++a)
                    hole.out[a] = n[a] / size * (k == 0 ? side : -side);
                holes[leaf].push_back(std::move(hole));
            }
        }

        std::vector<std::vector<std::uint8_t>> listed(static_cast<std::size_t>(leaves) + 1), seen = listed;
        const auto has = [](const std::vector<std::uint8_t> &row, int leaf)
        { return (row[static_cast<std::size_t>(leaf - 1) >> 3] >> ((leaf - 1) & 7) & 1) != 0; };
        const auto mark = [](std::vector<std::uint8_t> &row, int leaf)
        { row[static_cast<std::size_t>(leaf - 1) >> 3] |= static_cast<std::uint8_t>(1 << ((leaf - 1) & 7)); };
        for (int leaf = 1; leaf <= leaves; ++leaf)
            listed[leaf] = bsp.decompressVis(leaf);
        const auto wanted = [&](int one, int two) { return has(listed[one], two) || has(listed[two], one); };

        // The lines that got through: of each leaf, one for each other it is
        // known to see, by where it meets the other (sorted by the other).
        struct Seen
        {
            int leaf;
            std::array<float, 3> here, there;
        };
        std::vector<std::vector<Seen>> known(static_cast<std::size_t>(leaves) + 1), found = known;
        const auto lineTo = [&](int from, int to) -> const Seen *
        {
            const std::vector<Seen> &list = known[from];
            const auto at = std::lower_bound(list.begin(), list.end(), to,
                                             [](const Seen &one, int leaf) { return one.leaf < leaf; });
            return at != list.end() && at->leaf == to ? &*at : nullptr;
        };
        const auto single = [](const Point &p)
        { return std::array<float, 3>{float(p[0]), float(p[1]), float(p[2])}; };
        const auto inParallel = [&](const auto &job)
        {
            std::atomic<int> next{1};
            const auto work = [&]()
            {
                Tracer tracer{tree, {}};
                for (int leaf = next.fetch_add(1); leaf <= leaves && !stopAsked(); leaf = next.fetch_add(1))
                    job(leaf, tracer);
            };
            std::vector<std::thread> pool;
            for (unsigned i = 1; i < std::max(1u, std::thread::hardware_concurrency()); ++i)
                pool.emplace_back(work);
            work();
            for (std::thread &thread : pool)
                thread.join();
        };
        // A line that got through, for `from` and each leaf it crosses.
        const auto keep = [&](int from, int to, const Point &a, const Point &b, const Tracer &tracer)
        {
            for (const Tracer::Crossing &one : tracer.crossed)
            {
                if (one.leaf > leaves || one.leaf == to || has(seen[from], one.leaf))
                    continue;
                mark(seen[from], one.leaf);
                found[from].push_back({one.leaf, single(a), single(between(a, b, one.at))});
            }
            if (!has(seen[from], to))
            {
                mark(seen[from], to);
                found[from].push_back({to, single(a), single(b)});
            }
        };
        // What each round found, both ways round: what one sees sees it.
        const auto gather = [&]()
        {
            std::size_t more = 0;
            for (int from = 1; from <= leaves; ++from)
            {
                for (const Seen &one : found[from])
                {
                    known[from].push_back(one);
                    if (!has(seen[one.leaf], from) || one.leaf > from)
                    {
                        mark(seen[one.leaf], from);
                        known[one.leaf].push_back({from, one.there, one.here});
                    }
                }
                more += found[from].size();
                found[from].clear();
            }
            for (std::vector<Seen> &list : known)
            {
                std::stable_sort(list.begin(), list.end(),
                                 [](const Seen &one, const Seen &two) { return one.leaf < two.leaf; });
                list.erase(std::unique(list.begin(), list.end(),
                                       [](const Seen &one, const Seen &two) { return one.leaf == two.leaf; }),
                           list.end());
            }
            return more;
        };

        inParallel(
            [&](int from, Tracer &tracer)
            {
                std::vector<std::uint8_t> &row = seen[from];
                row.assign(rowBytes, 0);
                mark(row, from);
                const std::vector<Hole> &ours = holes[from];
                Dice first{static_cast<std::uint64_t>(from) << 32};
                for (const Hole &hole : ours)
                {
                    if (hole.beyond < 1 || hole.beyond > leaves || has(row, hole.beyond))
                        continue;
                    const Point at = somewhereIn(hole, first);
                    mark(row, hole.beyond);
                    found[from].push_back({hole.beyond, single(at), single(at)});
                }
                for (int to = from + 1; to <= leaves; ++to)
                {
                    if (has(row, to) || !wanted(from, to))
                        continue;
                    const std::vector<Hole> &theirs = holes[to];
                    if (ours.empty() || theirs.empty())
                    {
                        // (Nothing known of it, a sliver: each stays on the
                        // other's list. No line is ever asked of it.)
                        mark(row, to);
                        found[from].push_back({to, {}, {}});
                        continue;
                    }
                    Dice dice{(static_cast<std::uint64_t>(from) << 32) | static_cast<std::uint32_t>(to)};
                    // (A line has to go out by the one and in by the other:
                    // those that do not are not worth following.)
                    for (int line = 0, tried = 0; line < options.lines && tried < options.lines * 4; ++tried)
                    {
                        const Hole &p = ours[dice.below(static_cast<int>(ours.size()))];
                        const Hole &q = theirs[dice.below(static_cast<int>(theirs.size()))];
                        const Point a = somewhereIn(p, dice), b = somewhereIn(q, dice);
                        const double way[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
                        if (way[0] * p.out[0] + way[1] * p.out[1] + way[2] * p.out[2] < -0.01 ||
                            way[0] * q.out[0] + way[1] * q.out[1] + way[2] * q.out[2] > 0.01)
                            continue;
                        ++line;
                        if (tracer.open(a, b))
                        {
                            keep(from, to, a, b, tracer);
                            break;
                        }
                    }
                }
            });
        gather();

        // Then the pairs at the edge of what is seen: a leaf next to the one
        // sees the other. A line that got through there says where the gap
        // is: more are tried round it.
        for (int round = 0; round < options.rounds && !stopAsked(); ++round)
        {
            inParallel(
                [&](int from, Tracer &tracer)
                {
                    const std::vector<Hole> &ours = holes[from];
                    if (ours.empty())
                        return;
                    std::vector<const Seen *> ends;
                    for (int to = from + 1; to <= leaves; ++to)
                    {
                        if (has(seen[from], to) || !wanted(from, to) || holes[to].empty())
                            continue;
                        const std::vector<Hole> &theirs = holes[to];
                        Dice dice{(static_cast<std::uint64_t>(from) << 32 | static_cast<std::uint32_t>(to)) ^
                                  (static_cast<std::uint64_t>(round + 1) << 56)};
                        const auto near = [&](const std::array<float, 3> &good, const std::vector<Hole> &own)
                        {
                            // (Both in the leaf, which has no hollows: so is
                            // all that is between them.)
                            const Point any = somewhereIn(own[dice.below(static_cast<int>(own.size()))], dice);
                            const double u = dice.unit();
                            return between(Point{good[0], good[1], good[2]}, any, u * u * u);
                        };
                        const auto attempt = [&](const Point &a, const Point &b)
                        {
                            if (!tracer.open(a, b))
                                return false;
                            keep(from, to, a, b, tracer);
                            return true;
                        };
                        bool through = false;
                        for (std::size_t k = 0; k < ours.size() && !through; ++k)
                        {
                            const int beside = ours[k].beyond;
                            const Seen *line = beside >= 1 && beside <= leaves ? lineTo(beside, to) : nullptr;
                            for (int n = 0; line != nullptr && n < options.linesNear && !through; ++n)
                                through = attempt(somewhereIn(ours[k], dice), near(line->there, theirs));
                        }
                        for (std::size_t k = 0; k < theirs.size() && !through; ++k)
                        {
                            const int beside = theirs[k].beyond;
                            const Seen *line = beside >= 1 && beside <= leaves ? lineTo(from, beside) : nullptr;
                            for (int n = 0; line != nullptr && n < options.linesNear && !through; ++n)
                                through = attempt(near(line->here, ours), somewhereIn(theirs[k], dice));
                        }
                    }
                });
            const std::size_t more = gather();
            report.rounds.push_back(more);
            if (more == 0)
                break;
        }
        if (stopAsked())
            return report;
        std::vector<std::vector<std::uint8_t>> &kept = seen;

        // Leaves that see all but the same share a list, of what any of them
        // does: thousands of small leaves have as many long lists, and those
        // are megabytes. (Leaves are numbered as the tree has them: the ones
        // like a leaf are among those just before it.)
        struct Shared
        {
            std::vector<std::uint8_t> row;
            int least; ///< the fewest any of its leaves sees
            std::vector<int> leaves;
        };
        std::vector<Shared> shared;
        const auto bits = [](const std::vector<std::uint8_t> &row)
        {
            int n = 0;
            for (const std::uint8_t b : row)
                n += __builtin_popcount(b);
            return n;
        };
        for (int leaf = 1; leaf <= leaves; ++leaf)
        {
            if (bsp.leaves[leaf].contents == hldata::kContentsSolid)
                continue;
            std::vector<std::uint8_t> &row = kept[leaf];
            for (std::size_t k = 0; k < rowBytes; ++k)
                row[k] &= listed[leaf][k];
            const int own = bits(row);
            Shared *best = nullptr;
            int bestBits = 0;
            for (std::size_t n = shared.size(); n > 0 && n + 64 > shared.size(); --n)
            {
                Shared &one = shared[n - 1];
                int both = 0;
                for (std::size_t k = 0; k < rowBytes; ++k)
                    both += __builtin_popcount(one.row[k] | row[k]);
                if (both * 100 <= std::min(own, one.least) * (100 + options.shareWithin) &&
                    (best == nullptr || both < bestBits))
                {
                    best = &one;
                    bestBits = both;
                }
            }
            if (best == nullptr)
            {
                shared.push_back(Shared{row, own, {leaf}});
                continue;
            }
            for (std::size_t k = 0; k < rowBytes; ++k)
                best->row[k] |= row[k];
            best->least = std::min(best->least, own);
            best->leaves.push_back(leaf);
        }
        std::vector<std::uint8_t> packed;
        const auto pack = [&](const std::vector<std::uint8_t> &row)
        {
            const auto at = static_cast<std::int32_t>(packed.size());
            for (std::size_t k = 0; k < rowBytes;)
            {
                packed.push_back(row[k]);
                if (row[k++] != 0)
                    continue;
                std::uint8_t run = 1;
                for (; k < rowBytes && row[k] == 0 && run < 255; ++k)
                    ++run;
                packed.push_back(run);
            }
            return at;
        };
        for (const Shared &one : shared)
        {
            const std::int32_t at = pack(one.row);
            for (const int leaf : one.leaves)
            {
                bsp.leaves[leaf].visOfs = at;
                report.before += bits(listed[leaf]);
                report.after += bits(one.row);
            }
        }
        bsp.visibility = std::move(packed);
        return report;
    }
} // namespace hlds
