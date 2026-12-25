#include "hlds/FarCells.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <map>
#include <set>

#include "hlds/GxStream.hpp"
#include "meshoptimizer/meshoptimizer.h"

namespace hlds
{
    using namespace hldata;

    namespace
    {
        /// A surface of no more than this radius is small: joined with its
        /// like, near, and thinned, far.
        constexpr int kSmallRadius = 40;
        /// Surfaces joined into one lie in one cube of this size.
        constexpr int kJoinSize = 128;

        /// The words of a run of the stream, with the light patches in it.
        struct Piece
        {
            std::vector<GxRun> runs;
            /// For each vertex, in order: its patches (LightPatch::word unused).
            std::vector<std::vector<LightPatch>> patches;
        };

        /// Each surface's patches, by where its words begin.
        class PatchFinder
        {
        public:
            explicit PatchFinder(const CookedLevel &level) : level_(level)
            {
                for (std::size_t i = 0; i < level.lightPatches.size(); ++i)
                    byWord_[level.lightPatches[i].word].push_back(i);
            }
            bool any(const Surface &s) const
            {
                const auto it = byWord_.lower_bound(s.gxOfs);
                return it != byWord_.end() && it->first < s.gxOfs + s.gxWords;
            }
            Piece read(const Surface &s) const
            {
                Piece piece;
                std::string why;
                if (!decodeGxStream(level_.gxStream.data() + s.gxOfs, s.gxWords, piece.runs, why))
                    return Piece{};
                std::size_t count = 0;
                for (const GxRun &run : piece.runs)
                    count += run.vertices.size();
                piece.patches.resize(count);
                if (!any(s))
                    return piece;
                // (Such a surface has a colour word for every vertex: packed
                // again the same way, the words tell which vertex is which.)
                GxPacker packer;
                packer.colourEvery(true);
                for (const GxRun &run : piece.runs)
                {
                    packer.begin(run.type);
                    for (const GxVertex &v : run.vertices)
                        packer.vertex(v);
                }
                packer.finish();
                const std::vector<std::uint32_t> &words = packer.colourWords();
                for (std::size_t v = 0; v < words.size() && v < count; ++v)
                {
                    const auto it = byWord_.find(s.gxOfs + words[v]);
                    if (it == byWord_.end())
                        continue;
                    for (const std::size_t p : it->second)
                        piece.patches[v].push_back(level_.lightPatches[p]);
                }
                return piece;
            }

        private:
            const CookedLevel &level_;
            std::map<std::uint32_t, std::vector<std::size_t>> byWord_;
        };

        /// What is sent, as polygons of vertices of `Piece`s.
        struct Packed
        {
            std::vector<std::uint32_t> words;
            std::vector<LightPatch> patches; ///< words from the run's start
        };
        Packed pack(const std::vector<GxRun> &runs, const std::vector<std::vector<LightPatch>> &patches)
        {
            Packed out;
            GxPacker packer;
            const bool every = std::any_of(patches.begin(), patches.end(), [](const auto &p) { return !p.empty(); });
            packer.colourEvery(every);
            for (const GxRun &run : runs)
            {
                if (run.vertices.empty())
                    continue;
                packer.begin(run.type);
                for (const GxVertex &v : run.vertices)
                    packer.vertex(v);
            }
            out.words = packer.finish();
            if (every)
            {
                for (std::size_t v = 0; v < patches.size(); ++v)
                {
                    for (LightPatch p : patches[v])
                    {
                        p.word = packer.colourWords()[v];
                        out.patches.push_back(p);
                    }
                }
            }
            return out;
        }

        using Triple = std::array<double, 3>;

        /// Each polygon of a run, as its corners' places in the run.
        template <class Each>
        void eachPolygon(const GxRun &run, Each each)
        {
            const std::size_t n = run.vertices.size();
            const auto at = [](std::size_t i) { return static_cast<int>(i); };
            switch (run.type)
            {
            case GxPrimitive::Triangles:
                for (std::size_t i = 0; i + 2 < n; i += 3)
                    each(std::vector<int>{at(i), at(i + 1), at(i + 2)});
                break;
            case GxPrimitive::Quads:
                for (std::size_t i = 0; i + 3 < n; i += 4)
                    each(std::vector<int>{at(i), at(i + 1), at(i + 2), at(i + 3)});
                break;
            case GxPrimitive::QuadStrip:
                for (std::size_t i = 0; i + 3 < n; i += 2)
                    each(std::vector<int>{at(i), at(i + 1), at(i + 3), at(i + 2)});
                break;
            case GxPrimitive::TriangleStrip:
                for (std::size_t i = 0; i + 2 < n; ++i)
                    each((i & 1) != 0 ? std::vector<int>{at(i + 1), at(i), at(i + 2)}
                                      : std::vector<int>{at(i), at(i + 1), at(i + 2)});
                break;
            }
        }

        Triple normalOf(const std::vector<GxVertex> &v)
        {
            Triple n{0, 0, 0};
            for (std::size_t i = 1; i + 1 < v.size(); ++i)
            {
                const double a[3] = {double(v[i].x - v[0].x), double(v[i].y - v[0].y), double(v[i].z - v[0].z)};
                const double b[3] = {double(v[i + 1].x - v[0].x), double(v[i + 1].y - v[0].y), double(v[i + 1].z - v[0].z)};
                n[0] += a[1] * b[2] - a[2] * b[1];
                n[1] += a[2] * b[0] - a[0] * b[2];
                n[2] += a[0] * b[1] - a[1] * b[0];
            }
            const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (double &x : n)
                x = length > 0 ? x / length : 0;
            return n;
        }

        /// The most of the runs' polygons that can face one eye, and those
        /// polygons' vertices: what the hardware keeps of them. From far off
        /// in any direction; and `amidst`, from anywhere in their own box
        /// too: of what runs round a room, all of it faces who stands there.
        void facingMost(const std::vector<GxRun> &runs, bool amidst, int &polygons, int &vertices)
        {
            struct Face
            {
                Triple normal;
                double dist;
                int corners;
            };
            std::vector<Face> faces;
            double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
            for (const GxRun &run : runs)
            {
                eachPolygon(run, [&](const std::vector<int> &ring)
                {
                    std::vector<GxVertex> v;
                    for (const int i : ring)
                        v.push_back(run.vertices[static_cast<std::size_t>(i)]);
                    const Triple n = normalOf(v);
                    faces.push_back({n, n[0] * v[0].x + n[1] * v[0].y + n[2] * v[0].z, static_cast<int>(ring.size())});
                });
                for (const GxVertex &v : run.vertices)
                {
                    const double p[3] = {double(v.x), double(v.y), double(v.z)};
                    for (int a = 0; a < 3; ++a)
                    {
                        lo[a] = std::min(lo[a], p[a]);
                        hi[a] = std::max(hi[a], p[a]);
                    }
                }
            }
            polygons = vertices = 0;
            const auto count = [&](const double *at, bool far)
            {
                int p = 0, v = 0;
                for (const Face &face : faces)
                {
                    const double along = face.normal[0] * at[0] + face.normal[1] * at[1] + face.normal[2] * at[2];
                    if (along > (far ? 0 : face.dist))
                    {
                        ++p;
                        v += face.corners;
                    }
                }
                polygons = std::max(polygons, p);
                vertices = std::max(vertices, v);
            };
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    for (int z = -1; z <= 1; ++z)
                    {
                        // (Off the axes a little: a box's three sides, not
                        // one.)
                        const double d[3] = {x + 0.11, y + 0.07, z + 0.05};
                        count(d, true);
                        const double in[3] = {(lo[0] + hi[0]) / 2 + d[0] * (hi[0] - lo[0]) * 0.4,
                                              (lo[1] + hi[1]) / 2 + d[1] * (hi[1] - lo[1]) * 0.4,
                                              (lo[2] + hi[2]) / 2 + d[2] * (hi[2] - lo[2]) * 0.4};
                        if (amidst)
                            count(in, false);
                    }
        }

        void measure(const std::vector<GxRun> &runs, Surface &surface)
        {
            double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
            for (const GxRun &run : runs)
                for (const GxVertex &v : run.vertices)
                {
                    const double p[3] = {v.x / 4.0, v.y / 4.0, v.z / 4.0};
                    for (int a = 0; a < 3; ++a)
                    {
                        lo[a] = std::min(lo[a], p[a]);
                        hi[a] = std::max(hi[a], p[a]);
                    }
                }
            double radius = 0;
            for (int a = 0; a < 3; ++a)
                surface.center[a] = static_cast<std::int16_t>(std::lround((lo[a] + hi[a]) / 2));
            for (const GxRun &run : runs)
                for (const GxVertex &v : run.vertices)
                {
                    const double d[3] = {v.x / 4.0 - surface.center[0], v.y / 4.0 - surface.center[1], v.z / 4.0 - surface.center[2]};
                    radius = std::max(radius, std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
                }
            surface.radius = static_cast<std::uint16_t>(std::ceil(radius));
        }

        bool liquidLeaf(const Leaf &leaf) { return leaf.contents <= kContentsWater && leaf.contents >= kContentsLava; }

        /// Each leaf's part of the map: the parts' roots (a child of the
        /// tree: a node, or -1 - a leaf), and for each leaf which.
        struct Parts
        {
            struct Root
            {
                std::uint16_t parent;
                int side;
                int child;
                std::vector<int> leaves;
            };
            std::vector<Root> roots;
            std::vector<int> ofLeaf;
        };
        Parts partsOf(const CookedLevel &level, int size)
        {
            Parts parts;
            parts.ofLeaf.assign(level.leaves.size(), -1);
            struct Step
            {
                int child;
                std::uint16_t parent;
                int side;
                int part;
            };
            std::vector<Step> stack{{level.models[0].headNode, kNoParent, 0, -1}};
            while (!stack.empty())
            {
                Step step = stack.back();
                stack.pop_back();
                const std::int16_t *lo, *hi;
                if (step.child >= 0)
                    lo = level.nodes[step.child].mins, hi = level.nodes[step.child].maxs;
                else
                    lo = level.leaves[-1 - step.child].mins, hi = level.leaves[-1 - step.child].maxs;
                if (step.child == -1)
                    continue; // (solid)
                const int wide = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
                if (step.part < 0 && step.parent != kNoParent && (step.child < 0 || wide <= size))
                {
                    step.part = static_cast<int>(parts.roots.size());
                    parts.roots.push_back({step.parent, step.side, step.child, {}});
                }
                if (step.child < 0)
                {
                    const int leaf = -1 - step.child;
                    parts.ofLeaf[leaf] = step.part;
                    if (step.part >= 0)
                        parts.roots[step.part].leaves.push_back(leaf);
                    continue;
                }
                for (int side = 0; side < 2; ++side)
                    stack.push_back({level.nodes[step.child].children[side], static_cast<std::uint16_t>(step.child), side, step.part});
            }
            return parts;
        }

        std::vector<std::vector<int>> leavesOfSurface(const CookedLevel &level)
        {
            std::vector<std::vector<int>> of(level.surfaces.size());
            for (std::size_t l = 0; l < level.leaves.size(); ++l)
            {
                const Leaf &leaf = level.leaves[l];
                for (int k = 0; k < leaf.markCount; ++k)
                    of[level.marks[leaf.firstMark + k]].push_back(static_cast<int>(l));
            }
            return of;
        }
    } // namespace

    bool packMarks(const MarkLists &lists, CookedLevel &level, std::string &error)
    {
        const auto packAll = [](const std::vector<std::vector<int>> &from, std::vector<std::uint16_t> &marks, auto each)
        {
            marks.clear();
            for (std::size_t i = 0; i < from.size(); ++i)
            {
                each(i, marks.size(), from[i].size());
                for (const int s : from[i])
                    marks.push_back(static_cast<std::uint16_t>(s));
            }
            return marks.size() <= 0xFFFF;
        };
        if (!packAll(lists.leaves, level.marks, [&](std::size_t i, std::size_t first, std::size_t count)
                     {
                         level.leaves[i].firstMark = static_cast<std::uint16_t>(first);
                         level.leaves[i].markCount = static_cast<std::uint16_t>(count);
                     }))
        {
            error = "the map has more leaf-to-surface marks than the cooked format holds (" +
                    std::to_string(level.marks.size()) + ")";
            return false;
        }
        if (!packAll(lists.nodes, level.nodeMarks, [&](std::size_t i, std::size_t first, std::size_t count)
                     {
                         level.nodeSpans[i].first = static_cast<std::uint16_t>(first);
                         level.nodeSpans[i].count = static_cast<std::uint16_t>(count);
                     }))
        {
            error = "the map has more node-to-surface marks than the cooked format holds";
            return false;
        }
        return true;
    }

    void joinSmall(CookedLevel &level, MarkLists &lists, const FarCellOptions &options, std::uint16_t front, FarCellReport &report)
    {
        const std::size_t worldCount = level.models[0].surfaceCount;
        const Parts parts = partsOf(level, options.cellSize);
        std::vector<std::vector<int>> leavesOf(level.surfaces.size());
        for (std::size_t l = 0; l < lists.leaves.size(); ++l)
        {
            for (const int s : lists.leaves[l])
                leavesOf[static_cast<std::size_t>(s)].push_back(static_cast<int>(l));
        }
        const PatchFinder patches(level);
        std::set<int> fine, water;
        for (const CookedLevel::WaterRun &run : level.water)
            water.insert(run.surface);

        // What may be joined: small, of one texture, in one cube, of the
        // same parts, and all of them under a liquid's top or none.
        std::map<std::vector<int>, std::vector<int>> groups;
        for (std::size_t s = 0; s < worldCount; ++s)
        {
            const Surface &surface = level.surfaces[s];
            if (surface.radius > kSmallRadius || surface.texture == kNoTexture || water.count(static_cast<int>(s)) != 0 ||
                (level.textures[surface.texture].flags & kTextureLiquid) != 0 || leavesOf[s].empty())
                continue;
            std::set<int> in;
            bool under = true;
            for (const int leaf : leavesOf[s])
            {
                in.insert(parts.ofLeaf[leaf]);
                under = under && liquidLeaf(level.leaves[leaf]);
            }
            std::vector<int> key{surface.texture, under ? 1 : 0, patches.any(surface) ? 1 : 0};
            for (int a = 0; a < 3; ++a)
                key.push_back(static_cast<int>(std::floor(surface.center[a] / double(kJoinSize))));
            key.insert(key.end(), in.begin(), in.end());
            groups[key].push_back(static_cast<int>(s));
        }
        std::vector<int> leader(level.surfaces.size(), -1); // whose group it goes in
        std::map<int, std::vector<int>> joined;
        for (auto &group : groups)
        {
            // (Not more than a run's words can count.)
            constexpr std::size_t kMost = 48;
            for (std::size_t from = 0; from < group.second.size(); from += kMost)
            {
                const std::vector<int> some(group.second.begin() + static_cast<std::ptrdiff_t>(from),
                                            group.second.begin() + static_cast<std::ptrdiff_t>(std::min(from + kMost, group.second.size())));
                if (some.size() < 2)
                    continue;
                for (const int s : some)
                    leader[s] = some[0];
                joined[some[0]] = some;
            }
        }
        if (joined.empty())
            return;

        // The surfaces again, in the order they were (by texture), the stream
        // and the patches with them.
        std::vector<int> now(level.surfaces.size(), -1);
        std::vector<Surface> surfaces;
        std::vector<std::uint32_t> stream;
        std::vector<LightPatch> newPatches;
        std::map<std::uint32_t, std::vector<LightPatch>> patchAt;
        for (const LightPatch &p : level.lightPatches)
            patchAt[p.word].push_back(p);
        std::size_t worldNow = 0;
        for (std::size_t s = 0; s < level.surfaces.size(); ++s)
        {
            if (s == worldCount)
                worldNow = surfaces.size();
            if (leader[s] >= 0 && leader[s] != static_cast<int>(s))
                continue;
            Surface surface = level.surfaces[s];
            const std::uint32_t from = surface.gxOfs;
            surface.gxOfs = static_cast<std::uint32_t>(stream.size());
            now[s] = static_cast<int>(surfaces.size());
            if (leader[s] < 0)
            {
                stream.insert(stream.end(), level.gxStream.begin() + from, level.gxStream.begin() + from + surface.gxWords);
                for (auto it = patchAt.lower_bound(from); it != patchAt.end() && it->first < from + surface.gxWords; ++it)
                    for (LightPatch p : it->second)
                    {
                        p.word = p.word - from + surface.gxOfs;
                        newPatches.push_back(p);
                    }
                surfaces.push_back(surface);
                continue;
            }
            // Strips first as they are, then every loose quad under one
            // begin, then every loose triangle.
            std::vector<GxRun> runs;
            std::vector<std::vector<LightPatch>> ofVertex;
            GxRun loose[2];
            loose[0].type = GxPrimitive::Quads;
            loose[1].type = GxPrimitive::Triangles;
            std::vector<std::vector<LightPatch>> ofLoose[2];
            for (const int member : joined[static_cast<int>(s)])
            {
                const Piece piece = patches.read(level.surfaces[member]);
                std::size_t v = 0;
                for (const GxRun &run : piece.runs)
                {
                    const bool strip = run.type == GxPrimitive::QuadStrip || run.type == GxPrimitive::TriangleStrip;
                    const int which = run.type == GxPrimitive::Quads ? 0 : 1;
                    if (strip)
                        runs.push_back(run);
                    for (const GxVertex &vertex : run.vertices)
                    {
                        if (strip)
                            ofVertex.push_back(piece.patches[v]);
                        else
                        {
                            loose[which].vertices.push_back(vertex);
                            ofLoose[which].push_back(piece.patches[v]);
                        }
                        ++v;
                    }
                }
                now[member] = now[s];
            }
            for (int which = 0; which < 2; ++which)
            {
                if (loose[which].vertices.empty())
                    continue;
                runs.push_back(loose[which]);
                ofVertex.insert(ofVertex.end(), ofLoose[which].begin(), ofLoose[which].end());
            }
            const Packed packed = pack(runs, ofVertex);
            int polygons = 0, vertices = 0;
            facingMost(runs, true, polygons, vertices);
            measure(runs, surface);
            surface.gxWords = static_cast<std::uint16_t>(packed.words.size());
            surface.planeRef = front;
            surface.polygons = static_cast<std::uint16_t>(polygons);
            surface.vertices = static_cast<std::uint16_t>(vertices);
            for (LightPatch p : packed.patches)
            {
                p.word += surface.gxOfs;
                newPatches.push_back(p);
            }
            stream.insert(stream.end(), packed.words.begin(), packed.words.end());
            surfaces.push_back(surface);
        }
        report.joinedFrom = static_cast<int>(worldCount);
        report.joinedInto = static_cast<int>(worldNow);
        for (std::size_t m = 0; m < level.models.size(); ++m)
        {
            Model &model = level.models[m];
            if (m == 0)
                model.surfaceCount = static_cast<std::uint16_t>(worldNow);
            else if (model.surfaceCount != 0)
                model.firstSurface = static_cast<std::uint16_t>(now[model.firstSurface]);
            else
                model.firstSurface = 0;
        }

        // Whoever names a surface: each once, still.
        for (std::vector<std::vector<int>> *all : {&lists.leaves, &lists.nodes})
        {
            for (std::vector<int> &list : *all)
            {
                std::vector<int> kept;
                for (const int s : list)
                {
                    if (std::find(kept.begin(), kept.end(), now[static_cast<std::size_t>(s)]) == kept.end())
                        kept.push_back(now[static_cast<std::size_t>(s)]);
                }
                list.swap(kept);
            }
        }
        std::erase_if(level.dsiFine, [&](const CookedLevel::FineSurface &f) { return leader[f.surface] >= 0; });
        for (CookedLevel::FineSurface &f : level.dsiFine)
            f.surface = static_cast<std::uint16_t>(now[f.surface]);
        for (CookedLevel::WaterRun &run : level.water)
            run.surface = static_cast<std::uint16_t>(now[run.surface]);
        level.surfaces.swap(surfaces);
        level.gxStream.swap(stream);
        level.lightPatches.swap(newPatches);
    }

    namespace
    {
        /// The small surfaces of a part, thinned into one.
        class Thinner
        {
        public:
            void add(const Piece &piece, std::uint16_t average)
            {
                std::size_t v = 0;
                for (const GxRun &run : piece.runs)
                {
                    std::vector<unsigned> index;
                    for (GxVertex vertex : run.vertices)
                    {
                        std::vector<LightPatch> patches = piece.patches[v++];
                        for (LightPatch &p : patches)
                            p.colour = times(p.colour, average);
                        vertex.colour = times(vertex.colour, average);
                        vertex.s = vertex.t = 0;
                        index.push_back(static_cast<unsigned>(vertices_.size()));
                        vertices_.push_back(vertex);
                        patches_.push_back(std::move(patches));
                    }
                    eachPolygon(run, [&](const std::vector<int> &ring)
                    {
                        ++before;
                        for (std::size_t i = 1; i + 1 < ring.size(); ++i)
                        {
                            indices_.push_back(index[static_cast<std::size_t>(ring[0])]);
                            indices_.push_back(index[static_cast<std::size_t>(ring[i])]);
                            indices_.push_back(index[static_cast<std::size_t>(ring[i + 1])]);
                        }
                    });
                }
            }

            /// Within `error` units. False: nothing is left of it.
            bool thin(double error, double colour, std::vector<GxRun> &runs, std::vector<std::vector<LightPatch>> &patches)
            {
                if (indices_.empty())
                    return false;
                // One vertex for each place and colour.
                std::map<std::array<int, 4>, unsigned> known;
                std::vector<unsigned> same(vertices_.size());
                for (std::size_t v = 0; v < vertices_.size(); ++v)
                {
                    const GxVertex &p = vertices_[v];
                    same[v] = known.insert({{p.x, p.y, p.z, p.colour}, static_cast<unsigned>(v)}).first->second;
                }
                for (unsigned &i : indices_)
                    i = same[i];
                std::vector<float> positions, colours;
                for (const GxVertex &p : vertices_)
                {
                    positions.insert(positions.end(), {p.x / 4.0f, p.y / 4.0f, p.z / 4.0f});
                    for (int c = 0; c < 3; ++c)
                        colours.push_back(static_cast<float>((p.colour >> (5 * c)) & 31) / 31.0f);
                }
                const float weight = static_cast<float>(colour), weights[3] = {weight, weight, weight};
                std::vector<unsigned> made(indices_.size());
                float moved = 0;
                made.resize(meshopt_simplifyWithAttributes(
                    made.data(), indices_.data(), indices_.size(), positions.data(), vertices_.size(), sizeof(float) * 3,
                    colours.data(), sizeof(float) * 3, weights, 3, nullptr, 0, static_cast<float>(error),
                    meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune | meshopt_SimplifyPermissive, &moved));
                // ... or, if that comes to less, by laying the corners on a
                // grid: what is loose from the rest of the mesh, as most
                // furniture is, gives way that way alone.
                const float scale = meshopt_simplifyScale(positions.data(), vertices_.size(), sizeof(float) * 3);
                std::vector<unsigned> rough(indices_.size());
                rough.resize(scale <= 0 ? 0
                                        : meshopt_simplifySloppy(rough.data(), indices_.data(), indices_.size(), positions.data(),
                                                                 vertices_.size(), sizeof(float) * 3, nullptr, 0,
                                                                 static_cast<float>(error) / scale, &moved));
                emit(made, runs, patches);
                if (scale > 0 && rough.size() < made.size())
                    emit(rough, runs, patches);
                return !runs.empty();
            }
            bool empty() const { return indices_.empty(); }
            int before = 0;

        private:
            static std::uint16_t times(std::uint16_t a, std::uint16_t b)
            {
                std::uint16_t out = 0;
                for (int c = 0; c < 3; ++c)
                    out = static_cast<std::uint16_t>(out | (((a >> (5 * c)) & 31) * ((b >> (5 * c)) & 31) + 15) / 31 << (5 * c));
                return out;
            }

            /// Triangles, those of a pair in one plane as a quad.
            void emit(const std::vector<unsigned> &triangles, std::vector<GxRun> &runs,
                      std::vector<std::vector<LightPatch>> &patches) const
            {
                const std::size_t count = triangles.size() / 3;
                const auto cornersOf = [&](std::initializer_list<unsigned> ring)
                {
                    std::vector<GxVertex> v;
                    for (const unsigned i : ring)
                        v.push_back(vertices_[i]);
                    return v;
                };
                std::map<std::pair<unsigned, unsigned>, std::pair<std::size_t, int>> edges;
                std::vector<Triple> normals(count);
                std::vector<char> flat(count, 0), used(count, 0);
                for (std::size_t t = 0; t < count; ++t)
                {
                    normals[t] = normalOf(cornersOf({triangles[t * 3], triangles[t * 3 + 1], triangles[t * 3 + 2]}));
                    flat[t] = normals[t] == Triple{0, 0, 0} ? 1 : 0;
                    for (int e = 0; e < 3; ++e)
                        edges[{triangles[t * 3 + e], triangles[t * 3 + (e + 1) % 3]}] = {t, e};
                }
                GxRun quads, threes;
                quads.type = GxPrimitive::Quads;
                threes.type = GxPrimitive::Triangles;
                std::vector<std::vector<LightPatch>> quadPatches, threePatches;
                for (std::size_t t = 0; t < count; ++t)
                {
                    if (used[t] || flat[t])
                        continue;
                    used[t] = 1;
                    std::array<unsigned, 4> best{};
                    double bestTurn = 0;
                    std::size_t partner = count;
                    for (int e = 0; e < 3; ++e)
                    {
                        const unsigned a = triangles[t * 3 + e], b = triangles[t * 3 + (e + 1) % 3], c = triangles[t * 3 + (e + 2) % 3];
                        const auto other = edges.find({b, a});
                        if (other == edges.end() || used[other->second.first] || flat[other->second.first])
                            continue;
                        const Triple &n = normals[t], &m = normals[other->second.first];
                        if (n[0] * m[0] + n[1] * m[1] + n[2] * m[2] < 0.99)
                            continue;
                        const unsigned d = triangles[other->second.first * 3 + static_cast<std::size_t>((other->second.second + 2) % 3)];
                        // (b, c, a, d) round: every corner has to turn.
                        const std::array<unsigned, 4> ring{b, c, a, d};
                        double least = 1e30;
                        for (int k = 0; k < 4; ++k)
                        {
                            const std::vector<GxVertex> corner = cornersOf({ring[static_cast<std::size_t>((k + 3) % 4)], ring[static_cast<std::size_t>(k)], ring[static_cast<std::size_t>((k + 1) % 4)]});
                            const double u[3] = {double(corner[1].x - corner[0].x), double(corner[1].y - corner[0].y), double(corner[1].z - corner[0].z)};
                            const double w[3] = {double(corner[2].x - corner[1].x), double(corner[2].y - corner[1].y), double(corner[2].z - corner[1].z)};
                            const double turn = (u[1] * w[2] - u[2] * w[1]) * n[0] + (u[2] * w[0] - u[0] * w[2]) * n[1] +
                                                (u[0] * w[1] - u[1] * w[0]) * n[2];
                            const double lengths = std::sqrt((u[0] * u[0] + u[1] * u[1] + u[2] * u[2]) * (w[0] * w[0] + w[1] * w[1] + w[2] * w[2]));
                            least = std::min(least, lengths > 0 ? turn / lengths : 0);
                        }
                        if (least > 0.05 && least > bestTurn)
                        {
                            bestTurn = least;
                            best = ring;
                            partner = other->second.first;
                        }
                    }
                    if (partner < count)
                    {
                        used[partner] = 1;
                        for (const unsigned i : best)
                        {
                            quads.vertices.push_back(vertices_[i]);
                            quadPatches.push_back(patches_[i]);
                        }
                        continue;
                    }
                    for (int k = 0; k < 3; ++k)
                    {
                        threes.vertices.push_back(vertices_[triangles[t * 3 + static_cast<std::size_t>(k)]]);
                        threePatches.push_back(patches_[triangles[t * 3 + static_cast<std::size_t>(k)]]);
                    }
                }
                runs.clear();
                patches.clear();
                if (!quads.vertices.empty())
                {
                    runs.push_back(quads);
                    patches = quadPatches;
                }
                if (!threes.vertices.empty())
                {
                    runs.push_back(threes);
                    patches.insert(patches.end(), threePatches.begin(), threePatches.end());
                }
            }

            std::vector<GxVertex> vertices_;
            std::vector<std::vector<LightPatch>> patches_;
            std::vector<unsigned> indices_;
        };
    } // namespace

    bool addFarCells(CookedLevel &level, const FarCellOptions &options, std::uint16_t front, FarCellReport &report, std::string &error)
    {
        const Parts parts = partsOf(level, options.cellSize);
        const std::vector<std::vector<int>> leavesOf = leavesOfSurface(level);
        const PatchFinder patches(level);
        for (const Surface &surface : level.surfaces)
            report.size += double(surface.radius) * surface.radius;
        std::set<int> water;
        for (const CookedLevel::WaterRun &run : level.water)
            water.insert(run.surface);
        // A node over the parts has no surfaces of its own: they would be
        // drawn as they are over a part's copy.
        std::vector<char> inside(level.nodes.size(), 0);
        for (const Parts::Root &root : parts.roots)
        {
            std::vector<int> stack{root.child};
            while (!stack.empty())
            {
                const int child = stack.back();
                stack.pop_back();
                if (child < 0)
                    continue;
                inside[static_cast<std::size_t>(child)] = 1;
                stack.push_back(level.nodes[static_cast<std::size_t>(child)].children[0]);
                stack.push_back(level.nodes[static_cast<std::size_t>(child)].children[1]);
            }
        }
        for (std::size_t n = 0; n < level.nodeSpans.size(); ++n)
        {
            if (!inside[n])
                level.nodeSpans[n].count = 0;
        }
        // The copies' own surfaces go after every other: kNoTexture, and so
        // last by texture too.
        // Whose each surface is, of those that list it: the part most of its
        // leaves are of. Only that part's copy has a small one: the others
        // are next to it, and it is seen where they are.
        std::vector<int> home(level.surfaces.size(), -1);
        for (std::size_t s = 0; s < home.size(); ++s)
        {
            std::map<int, int> count;
            for (const int leaf : leavesOf[s])
                ++count[parts.ofLeaf[static_cast<std::size_t>(leaf)]];
            int most = 0;
            for (const auto &one : count)
            {
                if (one.second > most)
                {
                    most = one.second;
                    home[s] = one.first;
                }
            }
        }
        for (const Parts::Root &root : parts.roots)
        {
            const int part = static_cast<int>(&root - parts.roots.data());
            std::vector<int> all;
            for (const int leaf : root.leaves)
            {
                const Leaf &l = level.leaves[leaf];
                all.insert(all.end(), level.marks.begin() + l.firstMark, level.marks.begin() + l.firstMark + l.markCount);
            }
            std::sort(all.begin(), all.end());
            all.erase(std::unique(all.begin(), all.end()), all.end());
            if (all.size() < 4)
                continue;
            int before = 0;
            double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
            for (const int s : all)
            {
                const Surface &surface = level.surfaces[s];
                before += surface.polygons;
                for (int a = 0; a < 3; ++a)
                {
                    lo[a] = std::min(lo[a], double(surface.center[a]) - surface.radius);
                    hi[a] = std::max(hi[a], double(surface.center[a]) + surface.radius);
                }
            }
            std::size_t marksBefore = all.size();
            for (std::size_t step = 0; step < options.steps.size(); ++step)
            {
                const FarCellOptions::Step &how = options.steps[step];
                Thinner thinner;
                std::vector<std::uint16_t> list;
                int after = 0, thinFrom = 0;
                double flat = 0;
                for (const int s : all)
                {
                    const Surface &surface = level.surfaces[s];
                    const std::uint32_t flags = surface.texture == kNoTexture ? 0 : level.textures[surface.texture].flags;
                    const bool plain = surface.texture != kNoTexture && water.count(s) == 0 &&
                                       (flags & (kTextureLiquid | kTextureA3I5 | kTextureColourKey)) == 0;
                    // (Joined ones have many small faces in a wider ball.)
                    const bool small = surface.radius < how.textured || surface.planeRef == front;
                    if (plain && small && home[s] == part)
                        flat += double(surface.radius) * surface.radius;
                    if (surface.radius < how.error * 0.75 || (plain && small && home[s] != part))
                        continue;
                    if (!plain || !small)
                    {
                        list.push_back(static_cast<std::uint16_t>(s));
                        after += surface.polygons;
                        continue;
                    }
                    thinFrom += surface.polygons;
                    thinner.add(patches.read(surface), options.average ? options.average(level.textures[surface.texture].name)
                                                                      : std::uint16_t(0x7FFF));
                }
                std::vector<GxRun> runs;
                std::vector<std::vector<LightPatch>> ofVertex;
                Surface surface{};
                Packed packed;
                if (!thinner.empty() && thinner.thin(how.error, how.colour, runs, ofVertex))
                {
                    int polygons = 0, vertices = 0;
                    facingMost(runs, false, polygons, vertices);
                    measure(runs, surface);
                    packed = pack(runs, ofVertex);
                    if (packed.words.size() > 0xFFFF || polygons > 0xFFFF || vertices > 0xFFFF)
                    {
                        error = "a part of the map is too large for one far copy";
                        return false;
                    }
                    surface.gxWords = static_cast<std::uint16_t>(packed.words.size());
                    surface.planeRef = front;
                    surface.texture = kNoTexture;
                    surface.polygons = static_cast<std::uint16_t>(polygons);
                    surface.vertices = static_cast<std::uint16_t>(vertices);
                }
                after += surface.polygons;
                // (No copy where it would spare nothing worth a switch: from
                // the map as it is, or from the copy before.)
                if (before - after < 4 + before / 16 && list.size() + 4 > marksBefore)
                    continue;
                if (!packed.words.empty())
                {
                    surface.gxOfs = static_cast<std::uint32_t>(level.gxStream.size());
                    level.gxStream.insert(level.gxStream.end(), packed.words.begin(), packed.words.end());
                    for (LightPatch p : packed.patches)
                    {
                        p.word += surface.gxOfs;
                        level.lightPatches.push_back(p);
                    }
                    if (level.surfaces.size() >= 0xFFFF)
                    {
                        error = "the map has more surfaces than the cooked format holds";
                        return false;
                    }
                    list.push_back(static_cast<std::uint16_t>(level.surfaces.size()));
                    level.surfaces.push_back(surface);
                }
                if (level.marks.size() + list.size() > 0xFFFF || level.leaves.size() >= 0x7FFF)
                {
                    error = "the map has more leaf-to-surface marks than the cooked format holds";
                    return false;
                }
                Leaf leaf{};
                leaf.visOfs = how.distance;
                for (int a = 0; a < 3; ++a)
                {
                    leaf.mins[a] = static_cast<std::int16_t>(std::floor(lo[a]));
                    leaf.maxs[a] = static_cast<std::int16_t>(std::ceil(hi[a]));
                }
                leaf.firstMark = static_cast<std::uint16_t>(level.marks.size());
                leaf.markCount = static_cast<std::uint16_t>(list.size());
                leaf.parent = root.parent;
                leaf.contents = kContentsEmpty;
                leaf.flags = static_cast<std::uint8_t>(kLeafFar | (root.side != 0 ? kLeafFarBack : 0));
                level.marks.insert(level.marks.end(), list.begin(), list.end());
                level.leaves.push_back(leaf);
                ++report.cells;
                report.nearPolygons += before;
                report.farPolygons += after;
                report.smallPolygons += thinFrom;
                report.flatSize[std::min<std::size_t>(step, 1)] += flat;
                report.thinPolygons += surface.polygons;
                before = after;
                marksBefore = list.size();
            }
        }
        return true;
    }

    const Leaf *drawnFor(const CookedLevel &level, int leaf, int copy, const double *eye)
    {
        const Leaf *drawn = &level.leaves[static_cast<std::size_t>(leaf)];
        if (copy < 0)
            return drawn;
        const Leaf &first = level.leaves[static_cast<std::size_t>(copy)];
        double off = 0;
        for (int a = 0; a < 3; ++a)
        {
            const double d = std::max({first.mins[a] - eye[a], eye[a] - first.maxs[a], 0.0});
            off += d * d;
        }
        for (std::size_t l = static_cast<std::size_t>(copy); l < level.leaves.size(); ++l)
        {
            const Leaf &one = level.leaves[l];
            if (one.parent != first.parent || one.flags != first.flags || off <= double(one.visOfs) * one.visOfs)
                break;
            drawn = &one;
        }
        return drawn;
    }

    std::vector<int> farLeafOf(const CookedLevel &level)
    {
        std::vector<int> far(level.leaves.size(), -1);
        for (std::size_t l = 0; l < level.leaves.size(); ++l)
        {
            const Leaf &copy = level.leaves[l];
            if ((copy.flags & kLeafFar) == 0)
                continue;
            std::vector<int> stack{level.nodes[copy.parent].children[(copy.flags & kLeafFarBack) != 0 ? 1 : 0]};
            while (!stack.empty())
            {
                const int child = stack.back();
                stack.pop_back();
                if (child < 0)
                {
                    int &of = far[static_cast<std::size_t>(-1 - child)];
                    of = of < 0 ? static_cast<int>(l) : of;
                    continue;
                }
                stack.push_back(level.nodes[child].children[0]);
                stack.push_back(level.nodes[child].children[1]);
            }
        }
        return far;
    }
} // namespace hlds
