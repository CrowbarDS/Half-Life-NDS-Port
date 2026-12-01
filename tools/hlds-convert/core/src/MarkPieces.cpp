#include "hlds/MarkPieces.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "hlds/EntityCook.hpp"
#include "hlds/MapStats.hpp"

namespace hlds
{
    namespace
    {
        constexpr double kNever = std::numeric_limits<double>::infinity();

        double dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double dotF(const double *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

        /// A line through a model's drawing tree, near end first: where it
        /// first goes from open space into something solid (as the engine's
        /// trace finds an impact: a stretch it begins in solid is passed
        /// over), whether it begins in solid, and whether it is ever open.
        struct LineWalk
        {
            bool started = false, startSolid = false, open = false, found = false;
            double at = 1;
            /// The last plane crossed, a 32nd of a unit back towards the
            /// start, as the engine leaves an impact (so that a line that
            /// only reaches a face at its end has met it).
            double crossed = 0;
        };

        void walkLine(const BspFile &bsp, int node, double t0, double t1, const double *p0, const double *p1,
                      LineWalk &walk)
        {
            if (walk.found)
                return;
            if (node < 0)
            {
                const int leaf = -(node + 1);
                const bool solid = leaf >= 0 && static_cast<std::size_t>(leaf) < bsp.leaves.size() &&
                                   bsp.leaves[static_cast<std::size_t>(leaf)].contents == kContentsSolid;
                if (!walk.started)
                {
                    walk.started = true;
                    walk.startSolid = solid;
                }
                if (!solid)
                    walk.open = true;
                else if (walk.open)
                {
                    walk.found = true;
                    walk.at = walk.crossed;
                }
                return;
            }
            if (static_cast<std::size_t>(node) >= bsp.nodes.size())
                return;
            const BspNode &n = bsp.nodes[static_cast<std::size_t>(node)];
            const BspPlane &plane = bsp.planes[static_cast<std::size_t>(n.plane)];
            const double d0 = dotF(p0, plane.normal) - plane.dist;
            const double d1 = dotF(p1, plane.normal) - plane.dist;
            if (d0 >= 0 && d1 >= 0)
                return walkLine(bsp, n.children[0], t0, t1, p0, p1, walk);
            if (d0 < 0 && d1 < 0)
                return walkLine(bsp, n.children[1], t0, t1, p0, p1, walk);
            const double f = d0 / (d0 - d1);
            const double tm = t0 + (t1 - t0) * f;
            double pm[3];
            for (int i = 0; i < 3; ++i)
                pm[i] = p0[i] + (p1[i] - p0[i]) * f;
            const int near = d0 < 0 ? 1 : 0;
            walkLine(bsp, n.children[near], t0, tm, p0, pm, walk);
            constexpr double kEpsilon = 0.03125;
            const double back = (d0 + (near ? kEpsilon : -kEpsilon)) / (d0 - d1);
            walk.crossed = t0 + (t1 - t0) * std::clamp(back, 0.0, 1.0);
            walkLine(bsp, n.children[1 - near], tm, t1, pm, p1, walk);
        }

        struct LineHit
        {
            bool all = false;   ///< the whole line is in it
            bool start = false; ///< it begins in it
            double fraction = 1;
        };

        /// The engine's way into a turned brush's own space: its forward,
        /// right and up (pitch, yaw, roll in degrees), y the right's opposite.
        void axesOf(const double *angles, double axes[3][3])
        {
            const double k = M_PI / 180.0;
            const double sp = std::sin(angles[0] * k), cp = std::cos(angles[0] * k);
            const double sy = std::sin(angles[1] * k), cy = std::cos(angles[1] * k);
            const double sr = std::sin(angles[2] * k), cr = std::cos(angles[2] * k);
            const double forward[3] = {cp * cy, cp * sy, -sp};
            const double right[3] = {-sr * sp * cy + cr * sy, -sr * sp * sy - cr * cy, -sr * cp};
            const double up[3] = {cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp};
            for (int i = 0; i < 3; ++i)
            {
                axes[0][i] = forward[i];
                axes[1][i] = -right[i];
                axes[2][i] = up[i];
            }
        }

        void toLocal(const MarkOwner *owner, const double *world, double *local)
        {
            if (owner == nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    local[i] = world[i];
                return;
            }
            const double d[3] = {world[0] - owner->origin[0], world[1] - owner->origin[1],
                                 world[2] - owner->origin[2]};
            if (!owner->turned)
            {
                for (int i = 0; i < 3; ++i)
                    local[i] = d[i];
                return;
            }
            double axes[3][3];
            axesOf(owner->angles, axes);
            for (int i = 0; i < 3; ++i)
                local[i] = dot(d, axes[i]);
        }

        void toWorld(const MarkOwner *owner, const double *local, double *world)
        {
            if (owner == nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    world[i] = local[i];
                return;
            }
            double axes[3][3];
            axesOf(owner->angles, axes);
            for (int i = 0; i < 3; ++i)
            {
                world[i] = owner->origin[i] +
                           (owner->turned ? axes[0][i] * local[0] + axes[1][i] * local[1] + axes[2][i] * local[2]
                                          : local[i]);
            }
        }

        LineHit lineThrough(const BspFile &bsp, int model, const MarkOwner *owner, const double *a, const double *b)
        {
            LineHit hit;
            if (model < 0 || static_cast<std::size_t>(model) >= bsp.models.size())
                return hit;
            const int head = bsp.models[static_cast<std::size_t>(model)].headNode[0];
            double p0[3], p1[3];
            toLocal(owner, a, p0);
            toLocal(owner, b, p1);
            LineWalk walk;
            walkLine(bsp, head, 0, 1, p0, p1, walk);
            hit.start = walk.startSolid;
            hit.all = walk.startSolid && !walk.open;
            hit.fraction = walk.found ? walk.at : 1;
            return hit;
        }

        /// The faces the decal is not put on: sky, water, the scrolling and
        /// the ones nobody sees.
        bool takesMarks(const BspFile &bsp, const BspFace &face)
        {
            if (face.texInfo < 0 || static_cast<std::size_t>(face.texInfo) >= bsp.texInfos.size())
                return false;
            const BspTexInfo &info = bsp.texInfos[static_cast<std::size_t>(face.texInfo)];
            if (info.miptex < 0 || static_cast<std::size_t>(info.miptex) >= bsp.textures.size())
                return false;
            const BspTexture &texture = bsp.textures[static_cast<std::size_t>(info.miptex)];
            const std::string &name = texture.name;
            if (texture.missing || isUndrawnTexture(name))
                return false;
            if (!name.empty() && (name[0] == '!' || name[0] == '*'))
                return false;
            if (name.rfind("sky", 0) == 0 || name.rfind("scroll", 0) == 0)
                return false;
            return true;
        }

        /// One face's piece of the decal, if any of it is on the face.
        bool pieceOn(const BspFile &bsp, int faceIndex, const double *at, double width, double height,
                     MarkPiece &piece)
        {
            const BspFace &face = bsp.faces[static_cast<std::size_t>(faceIndex)];
            const BspTexInfo &info = bsp.texInfos[static_cast<std::size_t>(face.texInfo)];
            const BspPlane &plane = bsp.planes[face.plane];
            const double sign = face.side != 0 ? -1.0 : 1.0;
            for (int i = 0; i < 3; ++i)
                piece.normal[i] = plane.normal[i] * sign;

            // The face's texture axes, as they are (in texels a unit), and
            // the decal's own: the same, a unit long.
            double vec[2][3], axis[2][3];
            for (int k = 0; k < 2; ++k)
            {
                double length = 0;
                for (int i = 0; i < 3; ++i)
                {
                    vec[k][i] = info.vecs[k][i];
                    length += vec[k][i] * vec[k][i];
                }
                length = std::sqrt(length);
                if (length < 1e-9)
                    return false;
                for (int i = 0; i < 3; ++i)
                    axis[k][i] = vec[k][i] / length;
            }

            // Is the decal's box, in the face's texture space, anywhere near
            // the face's own (its lightmap's span, on 16-texel steps)?
            double lo[2] = {kNever, kNever}, hi[2] = {-kNever, -kNever};
            std::vector<MarkPoint> outline(static_cast<std::size_t>(face.edgeCount));
            for (int e = 0; e < face.edgeCount; ++e)
            {
                const float *p = bsp.faceVertex(face, e).point;
                MarkPoint &point = outline[static_cast<std::size_t>(e)];
                for (int i = 0; i < 3; ++i)
                    point.at[i] = p[i];
                for (int k = 0; k < 2; ++k)
                {
                    const double s = dotF(vec[k], p) + info.vecs[k][3];
                    lo[k] = std::min(lo[k], s);
                    hi[k] = std::max(hi[k], s);
                }
            }
            double mins[2], extents[2];
            for (int k = 0; k < 2; ++k)
            {
                mins[k] = std::floor(lo[k] / 16) * 16;
                extents[k] = std::ceil(hi[k] / 16) * 16 - mins[k];
            }
            const double size[2] = {width, height};
            double box[2];
            for (int k = 0; k < 2; ++k)
            {
                box[k] = std::fabs(size[0] * dot(vec[k], axis[0])) + std::fabs(size[1] * dot(vec[k], axis[1]));
                const double corner = dot(at, vec[k]) + info.vecs[k][3] - mins[k] - box[k] * 0.5;
                if (corner <= -box[k] || corner > extents[k] + box[k])
                    return false;
            }

            // The face's outline in the picture's terms, cut to the picture.
            for (MarkPoint &point : outline)
            {
                const double off[3] = {point.at[0] - at[0], point.at[1] - at[1], point.at[2] - at[2]};
                point.u = dot(off, axis[0]) / width + 0.5;
                point.v = dot(off, axis[1]) / height + 0.5;
            }
            for (int edge = 0; edge < 4 && !outline.empty(); ++edge)
            {
                auto inside = [edge](const MarkPoint &p) {
                    switch (edge)
                    {
                    case 0: return p.u > 0.0;
                    case 1: return p.u < 1.0;
                    case 2: return p.v > 0.0;
                    default: return p.v < 1.0;
                    }
                };
                auto cross = [edge](const MarkPoint &a, const MarkPoint &b) {
                    const double av = edge < 2 ? a.u : a.v, bv = edge < 2 ? b.u : b.v;
                    const double bound = (edge & 1) ? 1.0 : 0.0;
                    const double t = (av - bound) / (av - bv);
                    MarkPoint out;
                    for (int i = 0; i < 3; ++i)
                        out.at[i] = a.at[i] + (b.at[i] - a.at[i]) * t;
                    out.u = a.u + (b.u - a.u) * t;
                    out.v = a.v + (b.v - a.v) * t;
                    if (edge < 2)
                        out.u = bound;
                    else
                        out.v = bound;
                    return out;
                };
                std::vector<MarkPoint> kept;
                const MarkPoint *prev = &outline.back();
                for (const MarkPoint &point : outline)
                {
                    if (inside(point))
                    {
                        if (!inside(*prev))
                            kept.push_back(cross(*prev, point));
                        kept.push_back(point);
                    }
                    else if (inside(*prev))
                    {
                        kept.push_back(cross(point, *prev));
                    }
                    prev = &point;
                }
                outline.swap(kept);
            }
            if (outline.size() < 3)
                return false;
            // (Corners the cut left on top of one another, or in a line with
            // their neighbours, are dropped: they would only cost vertices.)
            std::vector<MarkPoint> clean;
            for (std::size_t i = 0; i < outline.size(); ++i)
            {
                const MarkPoint &p = outline[i];
                const MarkPoint &a = clean.empty() ? outline.back() : clean.back();
                const MarkPoint &b = outline[(i + 1) % outline.size()];
                const double ab[3] = {p.at[0] - a.at[0], p.at[1] - a.at[1], p.at[2] - a.at[2]};
                const double bc[3] = {b.at[0] - p.at[0], b.at[1] - p.at[1], b.at[2] - p.at[2]};
                const double c[3] = {ab[1] * bc[2] - ab[2] * bc[1], ab[2] * bc[0] - ab[0] * bc[2],
                                     ab[0] * bc[1] - ab[1] * bc[0]};
                if (std::sqrt(dot(c, c)) < 1e-3)
                    continue;
                clean.push_back(p);
            }
            if (clean.size() < 3)
                return false;
            // (An area under a hundredth of a square unit is nothing.)
            double area = 0;
            for (std::size_t i = 1; i + 1 < clean.size(); ++i)
            {
                const double a[3] = {clean[i].at[0] - clean[0].at[0], clean[i].at[1] - clean[0].at[1],
                                     clean[i].at[2] - clean[0].at[2]};
                const double b[3] = {clean[i + 1].at[0] - clean[0].at[0], clean[i + 1].at[1] - clean[0].at[1],
                                     clean[i + 1].at[2] - clean[0].at[2]};
                const double c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                area += 0.5 * std::sqrt(dot(c, c));
            }
            if (area < 0.01)
                return false;
            piece.face = faceIndex;
            piece.points.swap(clean);
            return true;
        }

        void walk(const BspFile &bsp, int node, const double *at, double reach, double width, double height,
                  MarkFit &fit)
        {
            if (node < 0 || static_cast<std::size_t>(node) >= bsp.nodes.size())
                return;
            const BspNode &n = bsp.nodes[static_cast<std::size_t>(node)];
            const BspPlane &plane = bsp.planes[static_cast<std::size_t>(n.plane)];
            const double d = dotF(at, plane.normal) - plane.dist;
            if (d > reach)
            {
                walk(bsp, n.children[0], at, reach, width, height, fit);
                return;
            }
            if (d < -reach)
            {
                walk(bsp, n.children[1], at, reach, width, height, fit);
                return;
            }
            if (d < kMarkFaceReach && d > -kMarkFaceReach)
            {
                for (int f = n.firstFace; f < n.firstFace + n.faceCount; ++f)
                {
                    if (static_cast<std::size_t>(f) >= bsp.faces.size())
                        break;
                    const BspFace &face = bsp.faces[static_cast<std::size_t>(f)];
                    if (!takesMarks(bsp, face))
                        continue;
                    ++fit.nearFaces;
                    MarkPiece piece;
                    if (pieceOn(bsp, f, at, width, height, piece))
                        fit.pieces.push_back(std::move(piece));
                }
            }
            walk(bsp, n.children[0], at, reach, width, height, fit);
            walk(bsp, n.children[1], at, reach, width, height, fit);
        }
    } // namespace

    std::vector<MarkOwner> markOwners(const std::vector<BrushInfo> &brushes, const std::vector<Entity> &entities)
    {
        std::vector<MarkOwner> out;
        for (const BrushInfo &info : brushes)
        {
            if (!info.solid || info.startsOff || info.monsterClip || info.model <= 0)
                continue;
            MarkOwner owner;
            owner.entity = info.entity;
            owner.model = info.model;
            owner.className = info.className;
            owner.pivot = info.hasPivot;
            owner.drawn = info.drawn();
            for (int i = 0; i < 3; ++i)
                owner.origin[i] = info.origin[i];
            // (The classes that keep the angles the map gives them: they
            // begin turned so -- a door on hinges, a wheel, a pendulum. The
            // rest are set straight as they spawn.)
            const std::string &cls = info.className;
            if (info.hasPivot && (cls == "func_door_rotating" || cls == "func_rot_button" ||
                                  cls == "momentary_rot_button" || cls == "func_pendulum"))
            {
                entityAngles(entities[static_cast<std::size_t>(info.entity)], owner.angles);
                owner.turned = owner.angles[0] != 0 || owner.angles[1] != 0 || owner.angles[2] != 0;
            }
            out.push_back(owner);
        }
        return out;
    }

    MarkFit fitMark(const BspFile &bsp, const std::vector<MarkOwner> &owners, const double *origin, double width,
                    double height)
    {
        MarkFit fit;
        if (bsp.models.empty() || width <= 0 || height <= 0)
            return fit;
        // What its line meets first: the world, unless the whole line is in
        // the world; else a brush entity the line begins in or meets sooner.
        const double a[3] = {origin[0] - kMarkOwnerReach, origin[1] - kMarkOwnerReach, origin[2] - kMarkOwnerReach};
        const double b[3] = {origin[0] + kMarkOwnerReach, origin[1] + kMarkOwnerReach, origin[2] + kMarkOwnerReach};
        const LineHit world = lineThrough(bsp, 0, nullptr, a, b);
        double best = world.fraction;

        if (!world.all)
        {
            for (std::size_t o = 0; o < owners.size(); ++o)
            {
                const LineHit hit = lineThrough(bsp, owners[o].model, &owners[o], a, b);
                if (hit.start || hit.fraction < best)
                {
                    fit.owner = static_cast<int>(o);
                    best = hit.fraction;
                    if (hit.all)
                        break;
                }
            }
        }
        // Its faces: that model's, near its place in the model's own space.
        const MarkOwner *owner = fit.owner >= 0 ? &owners[static_cast<std::size_t>(fit.owner)] : nullptr;
        const int model = owner != nullptr ? owner->model : 0;
        double at[3];
        toLocal(owner, origin, at);
        const double reach = std::max(std::floor(width / 2), std::floor(height / 2));
        walk(bsp, bsp.models[static_cast<std::size_t>(model)].headNode[0], at, reach, width, height, fit);
        // (Back into the world, the brush where it begins.)
        for (MarkPiece &piece : fit.pieces)
        {
            for (MarkPoint &point : piece.points)
            {
                const double local[3] = {point.at[0], point.at[1], point.at[2]};
                toWorld(owner, local, point.at);
            }
            if (owner != nullptr && owner->turned)
            {
                double axes[3][3];
                axesOf(owner->angles, axes);
                const double n[3] = {piece.normal[0], piece.normal[1], piece.normal[2]};
                for (int i = 0; i < 3; ++i)
                    piece.normal[i] = axes[0][i] * n[0] + axes[1][i] * n[1] + axes[2][i] * n[2];
            }
        }
        return fit;
    }
} // namespace hlds
