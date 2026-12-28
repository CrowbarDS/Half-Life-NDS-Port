#include "hlds/ModelCook.hpp"

#include "HlRemap.hpp"
#include "hlds/ModelAtlas.hpp"
#include "hlds/ModelMesh.hpp"
#include "hlds/Ps2Disc.hpp"
#include "hlds/ViewModelTrim.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "HlLevelReader.hpp"

namespace hlds
{
    using namespace hldata;

    void mdlAngleQuaternion(const float *angles, double *quat)
    {
        const double sr = std::sin(angles[0] * 0.5), cr = std::cos(angles[0] * 0.5);
        const double sp = std::sin(angles[1] * 0.5), cp = std::cos(angles[1] * 0.5);
        const double sy = std::sin(angles[2] * 0.5), cy = std::cos(angles[2] * 0.5);
        quat[0] = sr * cp * cy - cr * sp * sy;
        quat[1] = cr * sp * cy + sr * cp * sy;
        quat[2] = cr * cp * sy - sr * sp * cy;
        quat[3] = cr * cp * cy + sr * sp * sy;
    }

    namespace
    {
        void quatMatrix(const double *q, double *m) // 3 x 3, row by row
        {
            m[0] = 1 - 2 * q[1] * q[1] - 2 * q[2] * q[2];
            m[1] = 2 * q[0] * q[1] - 2 * q[3] * q[2];
            m[2] = 2 * q[0] * q[2] + 2 * q[3] * q[1];
            m[3] = 2 * q[0] * q[1] + 2 * q[3] * q[2];
            m[4] = 1 - 2 * q[0] * q[0] - 2 * q[2] * q[2];
            m[5] = 2 * q[1] * q[2] - 2 * q[3] * q[0];
            m[6] = 2 * q[0] * q[2] - 2 * q[3] * q[1];
            m[7] = 2 * q[1] * q[2] + 2 * q[3] * q[0];
            m[8] = 1 - 2 * q[0] * q[0] - 2 * q[1] * q[1];
        }
    } // namespace

    void mdlBoneMatrices(const MdlFile &mdl, const MdlPose *poses,
                         std::vector<std::array<double, 12>> &out)
    {
        out.resize(mdl.bones.size());
        for (std::size_t b = 0; b < mdl.bones.size(); ++b)
        {
            double q[4], r[9];
            mdlAngleQuaternion(poses[b].rot, q);
            quatMatrix(q, r);
            std::array<double, 12> local = {r[0], r[1], r[2], poses[b].pos[0], r[3], r[4],
                                            r[5], poses[b].pos[1], r[6], r[7], r[8], poses[b].pos[2]};
            const int parent = mdl.bones[b].parent;
            if (parent < 0)
            {
                out[b] = local;
                continue;
            }
            const std::array<double, 12> &p = out[parent];
            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 3; ++column)
                    out[b][row * 4 + column] = p[row * 4] * local[column] +
                                               p[row * 4 + 1] * local[4 + column] +
                                               p[row * 4 + 2] * local[8 + column];
                out[b][row * 4 + 3] = p[row * 4] * local[3] + p[row * 4 + 1] * local[7] +
                                      p[row * 4 + 2] * local[11] + p[row * 4 + 3];
            }
        }
    }

    bool mdlMouthOpen(const MdlFile &mdl, std::vector<std::array<double, 12>> &out)
    {
        int mouth = -1;
        for (std::size_t c = 0; c < mdl.controllers.size(); ++c)
        {
            if (mdl.controllers[c].index == 4)
                mouth = static_cast<int>(c);
        }
        if (mouth < 0 || mdl.sequences.empty())
            return false;
        std::vector<MdlPose> poses;
        std::string ignored;
        if (!mdl.decode(0, poses, ignored))
            return false;
        // As the game does: the controller's value added to the bone's own,
        // a turn in degrees made radians. (Moved from where it starts, shut,
        // to where it ends, open.)
        const MdlController &control = mdl.controllers[static_cast<std::size_t>(mouth)];
        const bool turn = (control.type & (kMdlMotionXR | kMdlMotionYR | kMdlMotionZR)) != 0;
        const double by = (static_cast<double>(control.end) - control.start) * (turn ? 3.14159265358979323846 / 180.0 : 1.0);
        bool moved = false;
        for (std::size_t b = 0; b < mdl.bones.size() && b < poses.size(); ++b)
        {
            for (int k = 0; k < 6; ++k)
            {
                if (mdl.bones[b].controller[k] != mouth)
                    continue;
                float &value = k < 3 ? poses[b].pos[k] : poses[b].rot[k - 3];
                value = static_cast<float>(value + by);
                moved = true;
            }
        }
        if (!moved)
            return false;
        mdlBoneMatrices(mdl, poses.data(), out);
        return true;
    }

    namespace
    {
        std::string lower(std::string text)
        {
            for (char &c : text)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

        // ------------------------------------------------------------ the skin

        /// The skin again as 256 colours (CookedModel::indexed), in the same
        /// places, where the model has a texture a player's colours go over.
        /// Texels are taken as they are, never blended: an index is a colour
        /// only of its own palette.
        void buildIndexedAtlas(const MdlFile &mdl, const RgbaImage &atlas, const std::vector<AtlasRect> &rects,
                               CookedModel::IndexedSkin &out, bool player)
        {
            out = CookedModel::IndexedSkin();
            int base = -1;
            for (std::size_t t = 0; t < mdl.textures.size(); ++t)
            {
                if (hldata::remapRunsOf(mdl.textures[t].name.c_str()).any)
                    base = static_cast<int>(t);
            }
            // A player with none (Opposing Force's): the biggest texture's
            // colours, and none in the runs the console colours as a player's
            // (DM_Base's), every texture's taken to the nearest of the rest.
            const bool own = base >= 0;
            if (!own && player)
            {
                long most = 0;
                for (std::size_t t = 0; t < mdl.textures.size(); ++t)
                {
                    const long area = static_cast<long>(mdl.textures[t].width) * mdl.textures[t].height;
                    if (area > most)
                    {
                        most = area;
                        base = static_cast<int>(t);
                    }
                }
            }
            if (base < 0 || atlas.width == 0)
                return;
            const MdlTexture &remap = mdl.textures[static_cast<std::size_t>(base)];
            const hldata::RemapRuns runs = hldata::remapRunsOf(own ? remap.name.c_str() : "DM_Base");
            out.width = atlas.width;
            out.height = atlas.height;
            out.texels.assign(static_cast<std::size_t>(atlas.width) * atlas.height, 0);
            for (int i = 0; i < 768; ++i)
                out.palette[static_cast<std::size_t>(i)] = brightened(remap.palette[static_cast<std::size_t>(i)]);
            // (Another texture's colour: the nearest of the remap texture's that
            // no player's colours go over.)
            auto nearest = [&](const std::uint8_t *rgb)
            {
                int best = 0;
                long bestOff = -1;
                for (int i = 0; i < 256; ++i)
                {
                    if ((i >= runs.topFirst && i <= runs.topLast) || (i >= runs.bottomFirst && i <= runs.bottomLast))
                        continue;
                    long off = 0;
                    for (int c = 0; c < 3; ++c)
                    {
                        const long d = static_cast<long>(rgb[c]) - out.palette[static_cast<std::size_t>(i * 3 + c)];
                        off += d * d;
                    }
                    if (bestOff < 0 || off < bestOff)
                    {
                        bestOff = off;
                        best = i;
                    }
                }
                return static_cast<std::uint8_t>(best);
            };
            constexpr int kBorder = kAtlasBorder;
            for (std::size_t t = 0; t < mdl.textures.size(); ++t)
            {
                const MdlTexture &texture = mdl.textures[t];
                const AtlasRect &rect = rects[t];
                if (rect.w <= 0 || rect.h <= 0 || texture.width <= 0 || texture.height <= 0)
                    continue;
                // (Its colours in the remap texture's: worked out once each.)
                std::array<std::uint8_t, 256> mapped{};
                for (int i = 0; i < 256; ++i)
                {
                    std::uint8_t rgb[3];
                    for (int c = 0; c < 3; ++c)
                        rgb[c] = brightened(texture.palette[static_cast<std::size_t>(i * 3 + c)]);
                    mapped[static_cast<std::size_t>(i)] =
                        own && static_cast<int>(t) == base ? static_cast<std::uint8_t>(i) : nearest(rgb);
                }
                for (int y = -kBorder; y < rect.h + kBorder; ++y)
                {
                    for (int x = -kBorder; x < rect.w + kBorder; ++x)
                    {
                        const int ax = rect.x + x, ay = rect.y + y;
                        if (ax < 0 || ay < 0 || ax >= atlas.width || ay >= atlas.height)
                            continue;
                        // (One lying on its side: its x down the atlas.)
                        const int cx = std::clamp(x, 0, rect.w - 1), cy = std::clamp(y, 0, rect.h - 1);
                        const int sx = rect.rotated ? cy * texture.width / rect.h : cx * texture.width / rect.w;
                        const int sy = rect.rotated ? cx * texture.height / rect.w : cy * texture.height / rect.h;
                        const std::uint8_t index =
                            mapped[texture.pixels[static_cast<std::size_t>(sy) * texture.width + sx]];
                        out.texels[static_cast<std::size_t>(ay) * atlas.width + ax] = index;
                    }
                }
            }
        }

        // ------------------------------------------------------------ streams

        struct Command
        {
            std::uint8_t code;
            std::uint8_t count;
            std::uint32_t params[2];
        };

        void pack(const std::vector<Command> &commands, std::vector<std::uint32_t> &words)
        {
            for (std::size_t i = 0; i < commands.size(); i += 4)
            {
                std::uint32_t head = 0;
                for (std::size_t k = 0; k < 4 && i + k < commands.size(); ++k)
                    head |= static_cast<std::uint32_t>(commands[i + k].code) << (8 * k);
                words.push_back(head);
                for (std::size_t k = 0; k < 4 && i + k < commands.size(); ++k)
                {
                    for (int p = 0; p < commands[i + k].count; ++p)
                        words.push_back(commands[i + k].params[p]);
                }
            }
        }

        /// A sub-model's strips, mesh by mesh, in two: those drawn both ways,
        /// as models are on the DS, and those of triangles that have a twin
        /// on the same corners facing the other way, or one back to back over
        /// them a hair apart (kModelBatchFrontOnly).
        /// The game leaves out every back face; drawn both ways, such a pair
        /// is two pictures at one depth, and they show through each other in
        /// patches (Blue Shift's newspaper, both of its pages on the same
        /// four corners). A strip with no twin in it is kept as it is, one
        /// of twins alone too; one of both is cut into its triangles.
        struct SidedStrips
        {
            std::vector<MdlStrip> both, front;
        };
        std::vector<SidedStrips> splitTwins(const MdlSubModel &model)
        {
            using Corner = std::array<int, 4>; // bone, place in 16ths of a unit
            using Key = std::array<Corner, 3>;
            auto cornerOf = [&](const MdlCorner &c)
            {
                const auto &v = model.vertices[c.vertex];
                return Corner{model.vertexBone[c.vertex], static_cast<int>(std::lround(v[0] * 16)),
                              static_cast<int>(std::lround(v[1] * 16)), static_cast<int>(std::lround(v[2] * 16))};
            };
            // A triangle by its corners in order, and which way round it
            // goes from that order (0 or 1). False for one with two corners
            // on one place.
            auto keyOf = [&](const MdlCorner &a, const MdlCorner &b, const MdlCorner &c, Key &key, int &way)
            {
                key = {cornerOf(a), cornerOf(b), cornerOf(c)};
                way = 0;
                for (int i = 0; i < 2; ++i)
                {
                    for (int j = 0; j < 2 - i; ++j)
                    {
                        if (key[j + 1] < key[j])
                        {
                            std::swap(key[j], key[j + 1]);
                            way ^= 1;
                        }
                    }
                }
                return key[0] != key[1] && key[1] != key[2];
            };
            // Each triangle of a strip or fan as the hardware winds it.
            auto triangles = [](const MdlStrip &strip, auto &&take)
            {
                const auto &c = strip.corners;
                for (std::size_t i = 0; i + 2 < c.size(); ++i)
                {
                    if (strip.fan)
                        take(c[0], c[i + 1], c[i + 2]);
                    else if (i % 2 == 0)
                        take(c[i], c[i + 1], c[i + 2]);
                    else
                        take(c[i + 1], c[i], c[i + 2]);
                }
            };

            std::map<Key, std::array<int, 2>> seen;
            for (const MdlMesh &mesh : model.meshes)
            {
                for (const MdlStrip &strip : mesh.strips)
                {
                    triangles(strip, [&](const MdlCorner &a, const MdlCorner &b, const MdlCorner &c)
                              {
                                  Key key;
                                  int way;
                                  if (keyOf(a, b, c, key, way))
                                      ++seen[key][way];
                              });
                }
            }
            // And those back to back with another, not on the same corners
            // but over it, a hair apart: a hull and the lining of the cabin
            // it is the outside of (Opposing Force's crashed osprey, its
            // roof's lining a tenth of a unit under it). Drawn both ways, the
            // lining shows through the hull from outside in specks.
            std::set<std::pair<Key, int>> near;
            {
                struct Flat
                {
                    std::array<std::array<double, 3>, 3> p;
                    std::array<double, 3> n, lo, hi;
                    double d;
                    int bone;
                    Key key;
                    int way;
                };
                std::vector<Flat> flats;
                for (const MdlMesh &mesh : model.meshes)
                {
                    for (const MdlStrip &strip : mesh.strips)
                    {
                        triangles(strip, [&](const MdlCorner &a, const MdlCorner &b, const MdlCorner &c)
                                  {
                                      Flat f;
                                      if (!keyOf(a, b, c, f.key, f.way))
                                          return;
                                      f.bone = model.vertexBone[a.vertex];
                                      if (model.vertexBone[b.vertex] != f.bone || model.vertexBone[c.vertex] != f.bone)
                                          return; // (bent between bones: not flat in one place)
                                      const MdlCorner *corners[3] = {&a, &b, &c};
                                      for (int i = 0; i < 3; ++i)
                                      {
                                          const auto &v = model.vertices[corners[i]->vertex];
                                          f.p[i] = {v[0], v[1], v[2]};
                                      }
                                      const std::array<double, 3> e1 = {f.p[1][0] - f.p[0][0], f.p[1][1] - f.p[0][1],
                                                                        f.p[1][2] - f.p[0][2]};
                                      const std::array<double, 3> e2 = {f.p[2][0] - f.p[0][0], f.p[2][1] - f.p[0][1],
                                                                        f.p[2][2] - f.p[0][2]};
                                      f.n = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                                             e1[0] * e2[1] - e1[1] * e2[0]};
                                      const double length = std::sqrt(f.n[0] * f.n[0] + f.n[1] * f.n[1] + f.n[2] * f.n[2]);
                                      if (length < 1e-3)
                                          return;
                                      for (double &x : f.n)
                                          x /= length;
                                      f.d = f.n[0] * f.p[0][0] + f.n[1] * f.p[0][1] + f.n[2] * f.p[0][2];
                                      for (int k = 0; k < 3; ++k)
                                      {
                                          f.lo[k] = std::min({f.p[0][k], f.p[1][k], f.p[2][k]});
                                          f.hi[k] = std::max({f.p[0][k], f.p[1][k], f.p[2][k]});
                                      }
                                      flats.push_back(f);
                                  });
                    }
                }
                // (A unit apart at most; and over each other by more than a
                // sixteenth of a unit, not two meeting at an edge.)
                constexpr double kGap = 1.0, kOver = 1.0 / 16;
                auto overlap = [&](const Flat &f, const Flat &g)
                {
                    // On f's plane, along the two axes it is the flattest on.
                    const int drop = std::fabs(f.n[0]) > std::fabs(f.n[1])
                                         ? (std::fabs(f.n[0]) > std::fabs(f.n[2]) ? 0 : 2)
                                         : (std::fabs(f.n[1]) > std::fabs(f.n[2]) ? 1 : 2);
                    const int u = drop == 0 ? 1 : 0, v = drop == 2 ? 1 : 2;
                    const std::array<double, 2> a[3] = {{f.p[0][u], f.p[0][v]}, {f.p[1][u], f.p[1][v]},
                                                        {f.p[2][u], f.p[2][v]}};
                    const std::array<double, 2> b[3] = {{g.p[0][u], g.p[0][v]}, {g.p[1][u], g.p[1][v]},
                                                        {g.p[2][u], g.p[2][v]}};
                    for (const auto *t : {a, b})
                    {
                        for (int i = 0; i < 3; ++i)
                        {
                            const double ax = -(t[(i + 1) % 3][1] - t[i][1]), ay = t[(i + 1) % 3][0] - t[i][0];
                            const double length = std::sqrt(ax * ax + ay * ay);
                            if (length < 1e-6)
                                continue;
                            double loA = 1e30, hiA = -1e30, loB = 1e30, hiB = -1e30;
                            for (int k = 0; k < 3; ++k)
                            {
                                const double pa = (a[k][0] * ax + a[k][1] * ay) / length;
                                const double pb = (b[k][0] * ax + b[k][1] * ay) / length;
                                loA = std::min(loA, pa), hiA = std::max(hiA, pa);
                                loB = std::min(loB, pb), hiB = std::max(hiB, pb);
                            }
                            if (hiA <= loB + kOver || hiB <= loA + kOver)
                                return false;
                        }
                    }
                    return true;
                };
                for (std::size_t i = 0; i < flats.size(); ++i)
                {
                    const Flat &f = flats[i];
                    for (std::size_t j = i + 1; j < flats.size(); ++j)
                    {
                        const Flat &g = flats[j];
                        if (g.bone != f.bone || f.n[0] * g.n[0] + f.n[1] * g.n[1] + f.n[2] * g.n[2] > -0.98)
                            continue;
                        if (g.lo[0] > f.hi[0] + kGap || g.hi[0] < f.lo[0] - kGap || g.lo[1] > f.hi[1] + kGap ||
                            g.hi[1] < f.lo[1] - kGap || g.lo[2] > f.hi[2] + kGap || g.hi[2] < f.lo[2] - kGap)
                            continue;
                        bool close = true;
                        for (int k = 0; k < 3 && close; ++k)
                            close = std::fabs(f.n[0] * g.p[k][0] + f.n[1] * g.p[k][1] + f.n[2] * g.p[k][2] - f.d) <= kGap &&
                                    std::fabs(g.n[0] * f.p[k][0] + g.n[1] * f.p[k][1] + g.n[2] * f.p[k][2] - g.d) <= kGap;
                        if (!close || !overlap(f, g))
                            continue;
                        near.insert({f.key, f.way});
                        near.insert({g.key, g.way});
                    }
                }
            }
            auto twinned = [&](const MdlCorner &a, const MdlCorner &b, const MdlCorner &c)
            {
                Key key;
                int way;
                return keyOf(a, b, c, key, way) && (seen[key][way ^ 1] > 0 || near.count({key, way}) != 0);
            };

            std::vector<SidedStrips> out(model.meshes.size());
            for (std::size_t m = 0; m < model.meshes.size(); ++m)
            {
                for (const MdlStrip &strip : model.meshes[m].strips)
                {
                    int twins = 0, all = 0;
                    triangles(strip, [&](const MdlCorner &a, const MdlCorner &b, const MdlCorner &c)
                              {
                                  ++all;
                                  twins += twinned(a, b, c) ? 1 : 0;
                              });
                    if (twins == 0 || twins == all)
                    {
                        (twins == 0 ? out[m].both : out[m].front).push_back(strip);
                        continue;
                    }
                    triangles(strip, [&](const MdlCorner &a, const MdlCorner &b, const MdlCorner &c)
                              {
                                  MdlStrip one;
                                  one.fan = true;
                                  one.corners = {a, b, c};
                                  (twinned(a, b, c) ? out[m].front : out[m].both).push_back(std::move(one));
                              });
                }
            }
            return out;
        }

        /// The vertices a sub-model's batches send, its twins apart
        /// (splitTwins): sentVertices of the strips as they are drawn.
        int sentSided(const MdlSubModel &model)
        {
            MdlSubModel drawn = model;
            const std::vector<SidedStrips> sided = splitTwins(model);
            for (std::size_t m = 0; m < drawn.meshes.size(); ++m)
            {
                drawn.meshes[m].strips = sided[m].both;
                drawn.meshes[m].strips.insert(drawn.meshes[m].strips.end(), sided[m].front.begin(), sided[m].front.end());
            }
            return sentVertices(drawn);
        }

        /// One sub-model's meshes as batches of at most kModelBatchBones bones.
        /// `family` is the skin the batches are made in; `tag` what they are
        /// marked for (ModelBatch::skin).
        void buildBatches(const MdlFile &mdl, const MdlSubModel &model, int bodyPart, int subModel,
                          const std::vector<AtlasRect> &rects, int vertexShift, CookedModel &out,
                          int family = 0, int tag = 0, int level = 0)
        {
            struct Open
            {
                std::vector<int> bones;
                std::vector<Command> commands;
                int polygons = 0;
                int vertices = 0;
                /// Its triangles by the size of the game's skin they are on
                /// (kModelBatchSkinWidth's classes, width * 8 + height).
                std::array<int, 64> skinSizes{};
            };
            Open batch;
            // (Which bone's matrix and which normal the hardware has: they
            // last from one strip to the next, so a strip that begins as the
            // last ended says neither again.)
            int currentBone = -1;
            std::uint32_t currentNormal = 0xFFFFFFFFu;
            std::uint8_t batchFlags = 0;
            // (A chrome batch's picture, in the skin.)
            AtlasRect chromeRect;
            auto flush = [&]()
            {
                currentBone = -1;
                currentNormal = 0xFFFFFFFFu;
                if (batch.commands.empty())
                    return;
                ModelBatch record{};
                record.gxOfs = static_cast<std::uint32_t>(out.gx.size());
                if ((batchFlags & kModelBatchChrome) != 0)
                {
                    // The picture's middle first, alone; then a run from
                    // each bone's "use slot N" (the first with what comes
                    // before it), each packed apart so that it starts a
                    // command word (HlModel.hpp's ModelChrome).
                    ModelChrome chrome{};
                    chrome.middleS = static_cast<std::int16_t>(16 * chromeRect.x + 8 * chromeRect.w);
                    chrome.middleT = static_cast<std::int16_t>(16 * chromeRect.y + 8 * chromeRect.h);
                    chrome.halfS = static_cast<std::uint16_t>(8 * chromeRect.w);
                    chrome.halfT = static_cast<std::uint16_t>(8 * chromeRect.h);
                    chrome.flags = chromeRect.rotated ? kChromeOnItsSide : 0;
                    pack({Command{kGxTexCoord, 1,
                                  {static_cast<std::uint16_t>(chrome.middleS) |
                                       (static_cast<std::uint32_t>(static_cast<std::uint16_t>(chrome.middleT)) << 16),
                                   0}}},
                         out.gx);
                    std::vector<std::size_t> starts;
                    for (std::size_t c = 0; c < batch.commands.size(); ++c)
                    {
                        if (batch.commands[c].code == kGxMtxRestore)
                            starts.push_back(c);
                    }
                    std::vector<ModelChromeRun> runs;
                    for (std::size_t r = 0; r < starts.size(); ++r)
                    {
                        const std::size_t from = r == 0 ? 0 : starts[r], to = r + 1 < starts.size() ? starts[r + 1]
                                                                                                     : batch.commands.size();
                        ModelChromeRun run{};
                        run.word = static_cast<std::uint16_t>(out.gx.size() - record.gxOfs);
                        run.slot = static_cast<std::uint16_t>(batch.commands[starts[r]].params[0] - kModelFirstSlot);
                        runs.push_back(run);
                        pack(std::vector<Command>(batch.commands.begin() + static_cast<std::ptrdiff_t>(from),
                                                  batch.commands.begin() + static_cast<std::ptrdiff_t>(to)),
                             out.gx);
                    }
                    chrome.runCount = static_cast<std::uint16_t>(runs.size());
                    record.chrome = static_cast<std::uint16_t>(out.chrome.size());
                    std::uint32_t words[sizeof(ModelChrome) / 4];
                    std::memcpy(words, &chrome, sizeof(chrome));
                    out.chrome.insert(out.chrome.end(), words, words + sizeof(ModelChrome) / 4);
                    for (const ModelChromeRun &run : runs)
                        out.chrome.push_back(run.word | (static_cast<std::uint32_t>(run.slot) << 16));
                }
                else
                {
                    pack(batch.commands, out.gx);
                }
                record.gxWords = static_cast<std::uint16_t>(out.gx.size() - record.gxOfs);
                record.polygons = static_cast<std::uint16_t>(batch.polygons);
                record.vertices = static_cast<std::uint16_t>(batch.vertices);
                record.bodyPart = static_cast<std::uint8_t>(bodyPart);
                record.subModel = static_cast<std::uint8_t>(subModel);
                record.skin = static_cast<std::uint8_t>(tag);
                record.level = static_cast<std::uint8_t>(level);
                // (What most of it is on; none: as the game's usual skin.)
                const auto most = std::max_element(batch.skinSizes.begin(), batch.skinSizes.end());
                const int size = *most > 0 ? static_cast<int>(most - batch.skinSizes.begin())
                                           : modelSkinSizeClass(256) * 9;
                record.flags = static_cast<std::uint8_t>(batchFlags | (size / 8) << kModelBatchSkinWidth |
                                                         (size % 8) << kModelBatchSkinHeight);
                record.boneCount = static_cast<std::uint8_t>(batch.bones.size());
                for (std::size_t i = 0; i < batch.bones.size(); ++i)
                    record.bones[i] = static_cast<std::uint8_t>(batch.bones[i]);
                out.batches.push_back(record);
                batch = Open();
            };

            const std::vector<int> &skin =
                mdl.skins.empty() ? std::vector<int>()
                                  : mdl.skins[family < static_cast<int>(mdl.skins.size()) ? family : 0];
            // Those drawn both ways first, then the twins, in batches of
            // their own; and in each, the chrome apart, a batch for each
            // picture (kModelBatchChrome) -- in a model with a skin.
            const std::vector<SidedStrips> sided = splitTwins(model);
            auto textureOf = [&](const MdlMesh &mesh)
            {
                return mesh.skinRef >= 0 && mesh.skinRef < static_cast<int>(skin.size()) ? skin[mesh.skinRef] : -1;
            };
            auto chromeOf = [&](const MdlMesh &mesh)
            {
                const int t = textureOf(mesh);
                return out.atlas.width != 0 && t >= 0 && (mdl.textures[t].flags & kMdlTextureChrome) != 0 ? t : -1;
            };
            std::vector<int> groups = {-1};
            for (const MdlMesh &mesh : model.meshes)
            {
                if (chromeOf(mesh) >= 0 && std::find(groups.begin(), groups.end(), chromeOf(mesh)) == groups.end())
                    groups.push_back(chromeOf(mesh));
            }
            for (int pass = 0; pass < 2; ++pass)
            for (const int group : groups)
            {
                const std::uint8_t flags = static_cast<std::uint8_t>((pass == 1 ? kModelBatchFrontOnly : 0) |
                                                                     (group >= 0 ? kModelBatchChrome : 0));
                if (flags != batchFlags)
                {
                    flush();
                    batchFlags = flags;
                }
                else if (group >= 0)
                {
                    flush(); // (another picture)
                }
                if (group >= 0)
                    chromeRect = rects[static_cast<std::size_t>(group)];
                for (std::size_t m = 0; m < model.meshes.size(); ++m)
                {
                    const MdlMesh &mesh = model.meshes[m];
                    if (chromeOf(mesh) != group)
                        continue;
                    const int textureIndex = textureOf(mesh);
                    const AtlasRect rect = textureIndex >= 0 ? rects[textureIndex] : AtlasRect();
                    const MdlTexture *texture = textureIndex >= 0 && group < 0 ? &mdl.textures[textureIndex] : nullptr;

                    for (const MdlStrip &strip : pass == 0 ? sided[m].both : sided[m].front)
                    {
                        if (strip.corners.size() < 3)
                            continue;
                        // The bones this strip needs that the batch does not have.
                        std::vector<int> fresh;
                        for (const MdlCorner &corner : strip.corners)
                        {
                            const int bone = model.vertexBone[corner.vertex];
                            if (std::find(batch.bones.begin(), batch.bones.end(), bone) == batch.bones.end() &&
                                std::find(fresh.begin(), fresh.end(), bone) == fresh.end())
                                fresh.push_back(bone);
                        }
                        if (batch.bones.size() + fresh.size() > static_cast<std::size_t>(kModelBatchBones))
                        {
                            flush();
                            fresh.clear();
                            for (const MdlCorner &corner : strip.corners)
                            {
                                const int bone = model.vertexBone[corner.vertex];
                                if (std::find(fresh.begin(), fresh.end(), bone) == fresh.end())
                                    fresh.push_back(bone);
                            }
                            // A strip on more bones than a batch holds does not
                            // happen in the game's models; it would be left out.
                            if (fresh.size() > static_cast<std::size_t>(kModelBatchBones))
                                continue;
                        }
                        batch.bones.insert(batch.bones.end(), fresh.begin(), fresh.end());

                        auto emit = [&](const MdlCorner &corner)
                        {
                            const int bone = model.vertexBone[corner.vertex];
                            if (bone != currentBone)
                            {
                                currentBone = bone;
                                const auto slot = static_cast<std::uint32_t>(
                                    std::find(batch.bones.begin(), batch.bones.end(), bone) -
                                    batch.bones.begin() + kModelFirstSlot);
                                batch.commands.push_back(Command{kGxMtxRestore, 1, {slot, 0}});
                                // (Chrome's coordinates are made at each
                                // NORMAL by the bone's texture matrix: one
                                // under the new bone is said again.)
                                if (group >= 0)
                                    currentNormal = 0xFFFFFFFFu;
                            }
                            const auto &n = model.normals[corner.normal];
                            const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                            std::uint32_t normal = 0;
                            for (int a = 0; a < 3; ++a)
                            {
                                const int v = static_cast<int>(
                                    std::lround(std::clamp(length > 0 ? n[a] / length : 0.0, -1.0, 1.0) * 511));
                                normal |= static_cast<std::uint32_t>(v & 0x3FF) << (10 * a);
                            }
                            if (normal != currentNormal)
                            {
                                currentNormal = normal;
                                batch.commands.push_back(Command{kGxNormal, 1, {normal, 0}});
                            }
                            if (texture != nullptr)
                            {
                                std::int16_t s16 = 0, t16 = 0;
                                atlasTexCoord(rect, texture->width, texture->height, corner.s, corner.t, s16, t16);
                                batch.commands.push_back(
                                    Command{kGxTexCoord, 1,
                                            {static_cast<std::uint16_t>(s16) |
                                                 (static_cast<std::uint32_t>(static_cast<std::uint16_t>(t16)) << 16),
                                             0}});
                            }
                            const auto &v = model.vertices[corner.vertex];
                            std::uint16_t xyz[3];
                            for (int a = 0; a < 3; ++a)
                            {
                                const double raw = std::round(v[a] * (1 << kModelVertexShift) / (1 << vertexShift));
                                xyz[a] = static_cast<std::uint16_t>(
                                    static_cast<std::int16_t>(std::clamp(raw, -32768.0, 32767.0)));
                            }
                            batch.commands.push_back(
                                Command{kGxVtx16, 2, {xyz[0] | (static_cast<std::uint32_t>(xyz[1]) << 16), xyz[2]}});
                            ++batch.vertices;
                        };

                        const int n = static_cast<int>(strip.corners.size());
                        if (strip.fan)
                        {
                            // The hardware has no fans: each triangle on its own.
                            batch.commands.push_back(Command{kGxBegin, 1, {0, 0}});
                            for (int i = 1; i + 1 < n; ++i)
                            {
                                emit(strip.corners[0]);
                                emit(strip.corners[i]);
                                emit(strip.corners[i + 1]);
                            }
                        }
                        else
                        {
                            batch.commands.push_back(Command{kGxBegin, 1, {2, 0}});
                            for (const MdlCorner &corner : strip.corners)
                                emit(corner);
                        }
                        batch.polygons += n - 2;
                        if (textureIndex >= 0)
                            batch.skinSizes[static_cast<std::size_t>(
                                modelSkinSizeClass(mdl.textures[textureIndex].width) * 8 +
                                modelSkinSizeClass(mdl.textures[textureIndex].height))] += n - 2;
                    }
                }
            }
            flush();
        }

        // ------------------------------------------------------------ animation

        struct BoneFrame
        {
            double quat[4];
            double pos[3];
        };

        /// Reconstruct frame `f` from keys at every `step` frames (and the
        /// last), the way the DS will: a straight blend, made unit again.
        BoneFrame blendKeys(const std::vector<BoneFrame> &frames, int step, int f)
        {
            const int last = static_cast<int>(frames.size()) - 1;
            const int keyCount = (last + step - 1) / step + 1;
            int index = std::min(f / step, keyCount - 2);
            const int from = index * step;
            const int to = index + 2 == keyCount ? last : from + step;
            const double s = to > from ? double(f - from) / (to - from) : 0;
            const BoneFrame &a = frames[from];
            const BoneFrame &b = frames[to];
            BoneFrame out;
            double dot = 0;
            for (int i = 0; i < 4; ++i)
                dot += a.quat[i] * b.quat[i];
            const double sign = dot < 0 ? -1 : 1;
            double length = 0;
            for (int i = 0; i < 4; ++i)
            {
                out.quat[i] = a.quat[i] + (sign * b.quat[i] - a.quat[i]) * s;
                length += out.quat[i] * out.quat[i];
            }
            length = std::sqrt(length);
            for (int i = 0; i < 4; ++i)
                out.quat[i] /= length > 0 ? length : 1;
            for (int i = 0; i < 3; ++i)
                out.pos[i] = a.pos[i] + (b.pos[i] - a.pos[i]) * s;
            return out;
        }

        ModelKey rotKey(const BoneFrame &frame)
        {
            // q and -q are the same turn: stored as the one whose w is not
            // negative, so that w can be left out.
            const double sign = frame.quat[3] < 0 ? -1 : 1;
            ModelKey key{};
            for (int i = 0; i < 3; ++i)
                key.v[i] = static_cast<std::int16_t>(
                    std::clamp(std::lround(sign * frame.quat[i] * (1 << kModelQuatShift)), -16384L, 16384L));
            return key;
        }

        /// How many bits coarser than Q6 a bone's places must be to fit 16
        /// bits, all of the clip's: 0 within 512 units.
        int posCoarseness(const std::vector<BoneFrame> &frames)
        {
            double most = 0;
            for (const BoneFrame &frame : frames)
            {
                for (int i = 0; i < 3; ++i)
                    most = std::max(most, std::fabs(frame.pos[i]));
            }
            int coarse = 0;
            while (coarse < kModelPosCoarsest && most * (1 << (kModelPosShift - coarse)) > 32767)
                ++coarse;
            return coarse;
        }

        ModelKey posKey(const BoneFrame &frame, int coarse)
        {
            ModelKey key{};
            for (int i = 0; i < 3; ++i)
                key.v[i] = static_cast<std::int16_t>(
                    std::clamp(std::lround(frame.pos[i] * (1 << (kModelPosShift - coarse))), -32768L, 32767L));
            return key;
        }

        /// The textures a model's head is drawn with, in any of its skin
        /// families (buildModelAtlas's `onHead`): a mesh's with a triangle
        /// of two corners or more on the head -- a bone the mouth's
        /// controller moves, or named for the head, the jaw or the mouth,
        /// and what hangs from them.
        std::vector<bool> headTextures(const MdlFile &mdl)
        {
            std::vector<bool> head(mdl.bones.size(), false);
            for (const MdlController &controller : mdl.controllers)
            {
                if (controller.index == 4 && controller.bone >= 0 && controller.bone < static_cast<int>(head.size()))
                    head[static_cast<std::size_t>(controller.bone)] = true;
            }
            for (std::size_t b = 0; b < mdl.bones.size(); ++b)
            {
                std::string name = mdl.bones[b].name;
                for (char &c : name)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (name.find("head") != std::string::npos || name.find("jaw") != std::string::npos ||
                    name.find("mouth") != std::string::npos)
                    head[b] = true;
                const int parent = mdl.bones[b].parent;
                if (parent >= 0 && static_cast<std::size_t>(parent) < head.size() &&
                    head[static_cast<std::size_t>(parent)])
                    head[b] = true;
            }
            std::vector<bool> textures(mdl.textures.size(), false);
            for (const MdlBodyPart &part : mdl.bodyParts)
            {
                for (const MdlSubModel &sub : part.models)
                {
                    std::vector<bool> meshOnHead(sub.meshes.size(), false);
                    for (const MeshTriangle &tri : meshTriangles(sub))
                    {
                        if (tri.mesh < 0 || tri.mesh >= static_cast<int>(sub.meshes.size()))
                            continue;
                        int onHead = 0;
                        for (const MdlCorner &corner : tri.c)
                        {
                            if (corner.vertex >= 0 && corner.vertex < static_cast<int>(sub.vertexBone.size()))
                            {
                                const std::size_t bone = sub.vertexBone[static_cast<std::size_t>(corner.vertex)];
                                onHead += bone < head.size() && head[bone] ? 1 : 0;
                            }
                        }
                        if (onHead >= 2)
                            meshOnHead[static_cast<std::size_t>(tri.mesh)] = true;
                    }
                    for (std::size_t m = 0; m < sub.meshes.size(); ++m)
                    {
                        if (!meshOnHead[m])
                            continue;
                        const int ref = sub.meshes[m].skinRef;
                        if (mdl.skins.empty())
                        {
                            if (ref >= 0 && static_cast<std::size_t>(ref) < textures.size())
                                textures[static_cast<std::size_t>(ref)] = true;
                            continue;
                        }
                        for (const std::vector<int> &family : mdl.skins)
                        {
                            const int texture = ref >= 0 && static_cast<std::size_t>(ref) < family.size()
                                                    ? family[static_cast<std::size_t>(ref)]
                                                    : -1;
                            if (texture >= 0 && static_cast<std::size_t>(texture) < textures.size())
                                textures[static_cast<std::size_t>(texture)] = true;
                        }
                    }
                }
            }
            return textures;
        }
    } // namespace

    std::string eventSoundName(std::string path)
    {
        for (char &c : path)
            c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        while (!path.empty() && (path[0] == '*' || path[0] == '/' || path[0] == '#' || path[0] == '@'))
            path.erase(0, 1);
        return path.size() > 4 && path.substr(path.size() - 4) == ".wav" ? path : std::string();
    }

    bool bakeHeldModel(MdlFile &mdl, std::string &error)
    {
        int hand = -1, spine = -1;
        for (std::size_t b = 0; b < mdl.bones.size(); ++b)
        {
            if (lower(mdl.bones[b].name) == "bip01 r hand")
                hand = static_cast<int>(b);
            if (lower(mdl.bones[b].name) == "bip01 spine")
                spine = static_cast<int>(b);
        }
        const bool onSpine = hand < 0;
        if (onSpine)
            hand = spine;
        if (hand < 0 || mdl.sequences.empty())
        {
            error = mdl.name + " has no right hand to be held in";
            return false;
        }
        std::vector<MdlPose> poses;
        if (!mdl.decode(0, poses, error))
            return false;
        std::vector<std::array<double, 12>> matrices(mdl.bones.size());
        mdlBoneMatrices(mdl, poses.data(), matrices);
        const std::array<double, 12> &h = matrices[static_cast<std::size_t>(hand)];
        auto place = [&](const std::array<double, 12> &m, const std::array<float, 3> &v, bool moves)
        {
            double world[3];
            for (int a = 0; a < 3; ++a)
                world[a] = m[a * 4] * v[0] + m[a * 4 + 1] * v[1] + m[a * 4 + 2] * v[2] + (moves ? m[a * 4 + 3] - h[a * 4 + 3] : 0.0);
            std::array<float, 3> out;
            for (int a = 0; a < 3; ++a)
                out[a] = static_cast<float>(h[a] * world[0] + h[4 + a] * world[1] + h[8 + a] * world[2]);
            return out;
        };
        for (MdlBodyPart &part : mdl.bodyParts)
        {
            for (MdlSubModel &model : part.models)
            {
                for (std::size_t v = 0; v < model.vertices.size(); ++v)
                {
                    model.vertices[v] = place(matrices[model.vertexBone[v]], model.vertices[v], true);
                    model.vertexBone[v] = 0;
                }
                for (std::size_t n = 0; n < model.normals.size(); ++n)
                {
                    model.normals[n] = place(matrices[model.normalBone[n]], model.normals[n], false);
                    model.normalBone[n] = 0;
                }
            }
        }
        MdlBone one;
        one.name = onSpine ? "Bip01 Spine" : "Bip01 R Hand";
        mdl.bones.assign(1, one);
        mdl.sequences.clear();
        mdl.controllers.clear();
        mdl.hitboxes.clear();
        mdl.attachments.clear();
        return true;
    }

    std::vector<bool> modelHeadTextures(const MdlFile &mdl) { return headTextures(mdl); }

    namespace
    {
        /// A mesh's texture in skin family `family` (the mesh's own, in a
        /// model of none), or -1.
        int textureOf(const MdlFile &mdl, std::size_t family, int skinRef)
        {
            if (mdl.skins.empty())
                return skinRef >= 0 && static_cast<std::size_t>(skinRef) < mdl.textures.size() ? skinRef : -1;
            const std::vector<int> &skin = mdl.skins[std::min(family, mdl.skins.size() - 1)];
            const int t = skinRef >= 0 && static_cast<std::size_t>(skinRef) < skin.size()
                              ? skin[static_cast<std::size_t>(skinRef)]
                              : -1;
            return t >= 0 && static_cast<std::size_t>(t) < mdl.textures.size() ? t : -1;
        }

        /// `n / d` rounded down (d > 0), for a texel of a coordinate in
        /// sixths that may be under 0.
        std::int64_t floorDiv(std::int64_t n, std::int64_t d) { return n >= 0 ? n / d : -((-n + d - 1) / d); }
    } // namespace

    std::vector<bool> modelHeadParts(const MdlFile &mdl)
    {
        const std::vector<bool> head = headTextures(mdl);
        std::vector<bool> parts(mdl.bodyParts.size(), false);
        const std::size_t families = std::max<std::size_t>(1, mdl.skins.size());
        for (std::size_t p = 0; p < mdl.bodyParts.size(); ++p)
        {
            const MdlBodyPart &part = mdl.bodyParts[p];
            if (part.models.size() < 2)
                continue;
            for (const MdlSubModel &sub : part.models)
            {
                for (const MdlMesh &mesh : sub.meshes)
                {
                    for (std::size_t f = 0; f < families; ++f)
                    {
                        const int t = textureOf(mdl, f, mesh.skinRef);
                        if (t >= 0 && static_cast<std::size_t>(t) < head.size() && head[static_cast<std::size_t>(t)])
                            parts[p] = true;
                    }
                }
            }
        }
        return parts;
    }

    namespace
    {
        /// Which of its textures are the chair's; empty: no such model.
        std::vector<bool> chairTextures(const MdlFile &mdl)
        {
            std::vector<bool> out;
            if (hldata::activeGame != hldata::kGameDecay)
                return out;
            bool any = false;
            for (const MdlTexture &texture : mdl.textures)
            {
                std::string name = texture.name;
                for (char &c : name)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                out.push_back(name.starts_with("wheelchair") || name.starts_with("fred_"));
                any = any || out.back();
            }
            if (!any)
                out.clear();
            return out;
        }
        /// A chair's texels to a unit of it: a third as many as its person's.
        constexpr std::uint64_t kChairSeen = 3 * 3;
    } // namespace

    std::vector<AtlasDensity> modelTextureDensities(const MdlFile &mdl)
    {
        std::vector<AtlasDensity> out(mdl.textures.size());
        std::vector<std::vector<std::uint8_t>> seen(mdl.textures.size());
        for (std::size_t t = 0; t < mdl.textures.size(); ++t)
            seen[t].assign(static_cast<std::size_t>(std::max(0, mdl.textures[t].width)) *
                               static_cast<std::size_t>(std::max(0, mdl.textures[t].height)),
                           0);
        const std::size_t families = std::max<std::size_t>(1, mdl.skins.size());
        // As it stands in its first sequence (or as its bones rest): a
        // triangle across a joint has an area only once its bones are in
        // place. (Left out, a shirt, most of whose triangles run from one
        // bone of the spine to the next, counted as a twentieth of what it
        // covers.)
        std::vector<MdlPose> poses;
        std::string unread;
        if (mdl.sequences.empty() || !mdl.decode(0, poses, unread) || poses.size() < mdl.bones.size())
        {
            poses.assign(mdl.bones.size(), MdlPose{});
            for (std::size_t b = 0; b < mdl.bones.size(); ++b)
            {
                std::copy_n(mdl.bones[b].value, 3, poses[b].pos);
                std::copy_n(mdl.bones[b].value + 3, 3, poses[b].rot);
            }
        }
        std::vector<std::array<double, 12>> standing;
        mdlBoneMatrices(mdl, poses.data(), standing);
        for (const MdlBodyPart &part : mdl.bodyParts)
        {
            for (const MdlSubModel &sub : part.models)
            {
                for (const MeshTriangle &tri : meshTriangles(sub))
                {
                    if (tri.mesh < 0 || tri.mesh >= static_cast<int>(sub.meshes.size()))
                        continue;
                    // Its area: its corners in 16ths of a unit each way,
                    // its cross product's length -- twice the area, in 256ths.
                    std::uint64_t area2 = 0;
                    bool placed = true;
                    std::int64_t at[3][3] = {};
                    for (int k = 0; k < 3 && placed; ++k)
                    {
                        const int v = tri.c[k].vertex;
                        if (v < 0 || v >= static_cast<int>(sub.vertices.size()) ||
                            v >= static_cast<int>(sub.vertexBone.size()) ||
                            sub.vertexBone[static_cast<std::size_t>(v)] >= standing.size())
                        {
                            placed = false;
                            break;
                        }
                        const std::array<float, 3> &p = sub.vertices[static_cast<std::size_t>(v)];
                        const std::array<double, 12> &bone = standing[sub.vertexBone[static_cast<std::size_t>(v)]];
                        for (int a = 0; a < 3; ++a)
                        {
                            // (A hair past the half: one that is on it goes
                            // the same way whatever the last bit of the
                            // machine's sines is.)
                            const double *row = &bone[static_cast<std::size_t>(a) * 4];
                            at[k][a] = static_cast<std::int64_t>(std::floor(
                                (row[0] * p[0] + row[1] * p[1] + row[2] * p[2] + row[3]) * 16.0 + 0.5 + 1.0 / 65536));
                        }
                    }
                    if (placed)
                    {
                        const std::int64_t e1[3] = {at[1][0] - at[0][0], at[1][1] - at[0][1], at[1][2] - at[0][2]};
                        const std::int64_t e2[3] = {at[2][0] - at[0][0], at[2][1] - at[0][1], at[2][2] - at[0][2]};
                        std::int64_t n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                                             e1[0] * e2[1] - e1[1] * e2[0]};
                        int shift = 0;
                        while (std::max({std::llabs(n[0]), std::llabs(n[1]), std::llabs(n[2])}) >= (std::int64_t{1} << 31))
                        {
                            for (std::int64_t &c : n)
                                c /= 2;
                            ++shift;
                        }
                        const auto sq = [](std::int64_t c) { return static_cast<std::uint64_t>(c * c); };
                        area2 = atlasRoot(sq(n[0]) + sq(n[1]) + sq(n[2])) << shift;
                    }
                    // The texels it reaches: in sixths of a texel, its corners
                    // half a texel in (as the cook places them), a texel
                    // reached where one of nine points in it is inside --
                    // and along its edges, for a sliver between them.
                    std::int64_t c[3][2];
                    for (int k = 0; k < 3; ++k)
                    {
                        c[k][0] = 6 * static_cast<std::int64_t>(tri.c[k].s) + 3;
                        c[k][1] = 6 * static_cast<std::int64_t>(tri.c[k].t) + 3;
                    }
                    const auto edge = [&](int a, int b, std::int64_t px, std::int64_t py)
                    { return (c[b][0] - c[a][0]) * (py - c[a][1]) - (c[b][1] - c[a][1]) * (px - c[a][0]); };
                    const std::int64_t twice = edge(0, 1, c[2][0], c[2][1]);
                    std::vector<int> done;
                    for (std::size_t family = 0; family < families; ++family)
                    {
                        const int t = textureOf(mdl, family, sub.meshes[static_cast<std::size_t>(tri.mesh)].skinRef);
                        if (t < 0 || std::find(done.begin(), done.end(), t) != done.end())
                            continue;
                        done.push_back(t);
                        const MdlTexture &texture = mdl.textures[static_cast<std::size_t>(t)];
                        if (texture.width <= 0 || texture.height <= 0)
                            continue;
                        out[static_cast<std::size_t>(t)].area2 += area2;
                        std::vector<std::uint8_t> &mark = seen[static_cast<std::size_t>(t)];
                        const auto put = [&](std::int64_t x, std::int64_t y)
                        {
                            x = std::clamp<std::int64_t>(x, 0, texture.width - 1);
                            y = std::clamp<std::int64_t>(y, 0, texture.height - 1);
                            mark[static_cast<std::size_t>(y * texture.width + x)] = 1;
                        };
                        if (twice != 0)
                        {
                            const std::int64_t x0 = std::max<std::int64_t>(0, floorDiv(std::min({c[0][0], c[1][0], c[2][0]}), 6));
                            const std::int64_t x1 = std::min<std::int64_t>(texture.width - 1, floorDiv(std::max({c[0][0], c[1][0], c[2][0]}), 6));
                            const std::int64_t y0 = std::max<std::int64_t>(0, floorDiv(std::min({c[0][1], c[1][1], c[2][1]}), 6));
                            const std::int64_t y1 = std::min<std::int64_t>(texture.height - 1, floorDiv(std::max({c[0][1], c[1][1], c[2][1]}), 6));
                            for (std::int64_t y = y0; y <= y1; ++y)
                            {
                                for (std::int64_t x = x0; x <= x1; ++x)
                                {
                                    bool hit = false;
                                    for (int sy = 0; sy < 3 && !hit; ++sy)
                                    {
                                        for (int sx = 0; sx < 3 && !hit; ++sx)
                                        {
                                            const std::int64_t px = 6 * x + 1 + 2 * sx, py = 6 * y + 1 + 2 * sy;
                                            const std::int64_t a = edge(0, 1, px, py), b = edge(1, 2, px, py),
                                                               d = edge(2, 0, px, py);
                                            hit = twice > 0 ? (a >= 0 && b >= 0 && d >= 0) : (a <= 0 && b <= 0 && d <= 0);
                                        }
                                    }
                                    if (hit)
                                        put(x, y);
                                }
                            }
                        }
                        for (int k = 0; k < 3; ++k)
                        {
                            const std::int64_t *from = c[k], *to = c[(k + 1) % 3];
                            const std::int64_t dx = to[0] - from[0], dy = to[1] - from[1];
                            const std::int64_t run = std::max(std::llabs(dx), std::llabs(dy));
                            const std::int64_t steps = std::max<std::int64_t>(1, (2 * run + 5) / 6);
                            for (std::int64_t step = 0; step <= steps; ++step)
                                put(floorDiv(from[0] + floorDiv(dx * step, steps), 6), floorDiv(from[1] + floorDiv(dy * step, steps), 6));
                        }
                    }
                }
            }
        }
        for (std::size_t t = 0; t < out.size(); ++t)
            out[t].seen = static_cast<std::uint64_t>(std::count(seen[t].begin(), seen[t].end(), std::uint8_t{1}));
        // (Of what has as many texels to a unit, the chair is made to count as
        // having more: it is drawn from fewer, and the person's face from what
        // that frees.)
        const std::vector<bool> chair = chairTextures(mdl);
        for (std::size_t t = 0; t < chair.size(); ++t)
            out[t].seen *= chair[t] ? kChairSeen : 1;
        return out;
    }

    namespace
    {
        /// Someone in a wheelchair (Decay's Dr. Keller, the mod's model or the
        /// classic pack's): the chair is as many triangles as the person, of
        /// loose tubes and wheels. Thinned as one mesh the chair stopped at
        /// 500, and the person was left with 200, or 75. So each has its own,
        /// level by level; and so has his head, who is there to be listened
        /// to: with the body's it lost its eyes before the hands a finger.
        /// `error`: what the pieces left out of the chair are taken for, in
        /// units -- a level is wanted from some 85 times that away.
        struct ChairLevel
        {
            int head, body;
            PieceLevel chair;
            double error;
            constexpr int person() const { return head + body; }
        };
        constexpr ChairLevel kChairLevels[] = {
            {180, 260, {220, 1.0}, 1.2}, {150, 180, {150, 1.5}, 3.0}, {100, 130, {130, 1.5}, 6.0}};
        /// The chair of the mod's model at his nearest level, where he is his
        /// own coarser version, whole. (The mod's finest is 3092 triangles,
        /// more than a frame ever has for people: it was never drawn, and he
        /// fell to the level under it wherever he was.)
        constexpr PieceLevel kChairNearest = {300, 1.0};

        /// `person`'s meshes and `seat`'s, in one.
        MdlSubModel joined(const MdlSubModel &person, const MdlSubModel &seat)
        {
            MdlSubModel out = person;
            std::erase_if(out.meshes, [](const MdlMesh &mesh) { return mesh.strips.empty(); });
            const std::size_t vertices = out.vertices.size(), normals = out.normals.size();
            out.vertices.insert(out.vertices.end(), seat.vertices.begin(), seat.vertices.end());
            out.vertexBone.insert(out.vertexBone.end(), seat.vertexBone.begin(), seat.vertexBone.end());
            out.normals.insert(out.normals.end(), seat.normals.begin(), seat.normals.end());
            out.normalBone.insert(out.normalBone.end(), seat.normalBone.begin(), seat.normalBone.end());
            for (MdlMesh mesh : seat.meshes)
            {
                if (mesh.strips.empty())
                    continue;
                for (MdlStrip &strip : mesh.strips)
                {
                    for (MdlCorner &corner : strip.corners)
                    {
                        corner.vertex = static_cast<decltype(corner.vertex)>(corner.vertex + vertices);
                        corner.normal = static_cast<decltype(corner.normal)>(corner.normal + normals);
                    }
                }
                out.meshes.push_back(std::move(mesh));
            }
            return out;
        }

        /// The first `count` of kChairLevels of a sub-model -- the person, the
        /// chair, or both in one -- and in `nearest` the one above them.
        /// `own`: it and its coarser versions. The person is made from the
        /// coarsest with triangles enough for the first level, as anyone is;
        /// the chair from the one before that: the mod's coarsest chair has
        /// its right side open, a wheel without its hub.
        std::vector<MeshLevel> chairLevels(const MdlFile &mdl, const std::vector<MeshInput> &own, const std::vector<bool> &chair,
                                           std::size_t count, MdlSubModel &nearest)
        {
            const std::vector<bool> onHead = headTextures(mdl);
            enum Part
            {
                Chair,
                Head,
                Body
            };
            auto partOf = [&](const MdlMesh &mesh)
            {
                const int t = textureOf(mdl, 0, mesh.skinRef);
                if (t < 0)
                    return Body;
                const std::size_t at = static_cast<std::size_t>(t);
                return chair[at] ? Chair : at < onHead.size() && onHead[at] ? Head : Body;
            };
            auto only = [&](const MdlSubModel &model, std::initializer_list<Part> wanted)
            {
                MdlSubModel out = model;
                out.coarser.clear();
                for (MdlMesh &mesh : out.meshes)
                {
                    if (std::find(wanted.begin(), wanted.end(), partOf(mesh)) != wanted.end())
                        continue;
                    mesh.strips.clear();
                    mesh.triangles = 0;
                }
                return out;
            };
            std::size_t version = 0;
            while (version + 1 < own.size() &&
                   only(*own[version + 1].model, {Head, Body}).triangleCount() >= kChairLevels[0].person())
                ++version;
            const std::size_t seatVersion = version > 0 ? version - 1 : 0;
            const MdlSubModel head = only(*own[version].model, {Head}), body = only(*own[version].model, {Body}),
                              seat = only(*own[seatVersion].model, {Chair});
            std::vector<int> heads, bodies;
            std::vector<PieceLevel> pieces;
            for (std::size_t l = 0; l < count; ++l)
            {
                heads.push_back(kChairLevels[l].head);
                bodies.push_back(kChairLevels[l].body);
                pieces.push_back(kChairLevels[l].chair);
            }
            pieces.push_back(kChairNearest);
            MeshInput of = own[version];
            of.model = &body;
            std::vector<MeshLevel> out = meshLevels(of, bodies);
            of.model = &head;
            const std::vector<MeshLevel> faces = meshLevels(of, heads);
            for (std::size_t l = 0; l < count; ++l)
            {
                // (Of the same vertices.)
                for (std::size_t m = 0; m < out[l].model.meshes.size(); ++m)
                {
                    if (!head.meshes[m].strips.empty())
                        out[l].model.meshes[m] = faces[l].model.meshes[m];
                }
                out[l].triangles += faces[l].triangles;
                out[l].error = std::max(out[l].error, faces[l].error);
                out[l].mouthError = std::max(out[l].mouthError, faces[l].mouthError);
            }
            nearest = restripped(own.size() > 1 ? only(*own[version].model, {Head, Body}) : *own[0].model);
            if (seat.triangleCount() == 0)
                return out;
            of = own[seatVersion];
            of.model = &seat;
            const std::vector<MeshLevel> seats = meshPieceLevels(of, pieces);
            for (std::size_t l = 0; l < count; ++l)
            {
                out[l].model = joined(out[l].model, seats[l].model);
                out[l].triangles += seats[l].triangles;
                out[l].error = std::max({out[l].error, seats[l].error, kChairLevels[l].error});
            }
            if (own.size() > 1)
                nearest = joined(nearest, seats.back().model);
            return out;
        }
    } // namespace

    bool cookModel(const MdlFile &source, const std::vector<std::string> &clipNames, CookedModel &out,
                   ModelCookReport &report, std::string &error, int skinTexels, bool full,
                   const ModelLean &lean)
    {
        out = CookedModel();
        report = ModelCookReport();
        // A first-person model without what the screen never shows of it
        // (ViewModelTrim.hpp); every other as it is.
        bool viewModel = isViewModel(source.name);
        MdlFile trimmed;
        std::vector<std::vector<std::array<double, 12>>> viewPosesOf;
        const ViewCone view = widestView();
        int untrimmedTriangles = 0;
        if (viewModel)
        {
            trimmed = source;
            if (!viewPoses(trimmed, viewPosesOf, error))
                return false;
            int kept = 0;
            untrimmedTriangles = trimViewModel(trimmed, viewPosesOf, view, kept);
            // (One never on the screen at all is not held as the game's
            // weapons are: kept whole.)
            viewModel = kept > 0;
        }
        // (One with more bones than the console holds -- a flag's cloth --
        // with the ends of its chains joined to their parents.)
        MdlFile folded;
        const MdlFile *use = viewModel ? &trimmed : &source;
        if (use->bones.size() > static_cast<std::size_t>(kModelMaxBones))
        {
            folded = *use;
            if (folded.foldBones(kModelMaxBones))
                use = &folded;
        }
        const MdlFile &mdl = *use;
        if (mdl.bones.empty() || mdl.bones.size() > static_cast<std::size_t>(kModelMaxBones))
        {
            error = mdl.name + " has more bones than a cooked model holds";
            return false;
        }
        for (const MdlBone &bone : mdl.bones)
            out.parents.push_back(static_cast<std::int16_t>(bone.parent));

        // ---- how coarse the vertices must be to fit sixteen bits
        double furthest = 0;
        for (const MdlBodyPart &part : mdl.bodyParts)
        {
            for (const MdlSubModel &model : part.models)
            {
                for (const auto &v : model.vertices)
                    furthest = std::max({furthest, std::fabs(double(v[0])), std::fabs(double(v[1])),
                                         std::fabs(double(v[2]))});
            }
        }
        int vertexShift = 0;
        while (furthest * (1 << kModelVertexShift) / (1 << vertexShift) > 32000 && vertexShift < 6)
            ++vertexShift;

        // ---- the skin
        std::vector<AtlasRect> rects;
        // (A first-person model's hands have no face to favour.)
        const std::vector<bool> onHead = viewModel ? std::vector<bool>() : headTextures(mdl);
        // Laid out for the map (lean.share): only what its own wear -- the
        // sub-models of its heads it keeps, in the skins it is cooked in --
        // each texture by what it covers.
        const std::vector<bool> headParts = modelHeadParts(mdl);
        auto keeps = [&](std::size_t p, std::size_t m)
        {
            return !lean.share || viewModel || p >= lean.drop.size() || p >= headParts.size() || !headParts[p] ||
                   m >= 32 || ((lean.drop[p] >> m) & 1u) == 0;
        };
        const std::size_t cookedFamilies =
            std::max<std::size_t>(1, std::min<std::size_t>(static_cast<std::size_t>(std::max(1, lean.skins)),
                                                           std::max<std::size_t>(1, mdl.skins.size())));
        std::vector<bool> used(mdl.textures.size(), false), spareUsed(mdl.textures.size(), false);
        bool lacking = false;
        for (std::size_t p = 0; p < mdl.bodyParts.size(); ++p)
        {
            for (std::size_t m = 0; m < mdl.bodyParts[p].models.size(); ++m)
            {
                const bool kept = keeps(p, m);
                lacking = lacking || !kept;
                for (const MdlMesh &mesh : mdl.bodyParts[p].models[m].meshes)
                {
                    for (std::size_t f = 0; f < cookedFamilies; ++f)
                    {
                        const int t = textureOf(mdl, f, mesh.skinRef);
                        if (t < 0)
                            continue;
                        if (kept && (f == 0 || ((lean.skinMask >> f) & 1u) != 0))
                            used[static_cast<std::size_t>(t)] = true;
                        // (The spare heads: every head, every skin -- the
                        // same file for every map.)
                        if (p < headParts.size() && headParts[p])
                            spareUsed[static_cast<std::size_t>(t)] = true;
                    }
                }
            }
        }
        const bool share = lean.share && !viewModel;
        std::vector<AtlasDensity> densities;
        if (share)
            densities = modelTextureDensities(mdl);
        AtlasChoice choice;
        if (share)
        {
            choice.used = &used;
            choice.density = &densities;
            choice.between = true;
            choice.width = lean.skinWidth;
            choice.height = lean.skinHeight;
        }
        buildModelAtlas(mdl.textures, out.atlas, rects, skinTexels, nullptr, &onHead, choice);
        if (share && out.atlas.width != 0)
        {
            // The tag its file is named by: what it holds, so that two maps
            // with the same skin share the file.
            std::uint32_t tag = 2166136261u;
            auto mix = [&](std::uint32_t v)
            {
                for (int b = 0; b < 4; ++b)
                    tag = (tag ^ ((v >> (8 * b)) & 0xFFu)) * 16777619u;
            };
            mix(static_cast<std::uint32_t>(out.atlas.width));
            mix(static_cast<std::uint32_t>(out.atlas.height));
            for (std::uint8_t byte : out.atlas.rgba)
                tag = (tag ^ byte) * 16777619u;
            out.skinSet.tag = tag != 0 ? tag : 1u;
        }
        // The spare heads' skin, for one who comes with a head the map's
        // skin has not.
        std::vector<AtlasRect> spareRects;
        if (share && lean.spare && lacking)
        {
            AtlasChoice spareChoice;
            spareChoice.used = &spareUsed;
            buildModelAtlas(mdl.textures, out.spare, spareRects, kSpareSkinTexels, nullptr, &onHead, spareChoice);
            out.skinSet.spareWidth = static_cast<std::uint16_t>(out.spare.width);
            out.skinSet.spareHeight = static_cast<std::uint16_t>(out.spare.height);
        }
        const bool spareSkin = out.spare.width != 0;
        buildIndexedAtlas(mdl, out.atlas, rects, out.indexed, lean.playerSkin);
        const bool textured = out.atlas.width != 0;
        if (!textured)
            rects.assign(mdl.textures.size(), AtlasRect());

        // ---- how it stands: every bone's matrix in its first sequence
        std::vector<std::array<double, 12>> standing(mdl.bones.size(),
                                                     {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
        if (!mdl.sequences.empty())
        {
            std::vector<MdlPose> poses;
            if (!mdl.decode(0, poses, error))
                return false;
            mdlBoneMatrices(mdl, poses.data(), standing);
        }
        // ... and with its mouth open, if it has one: the thinning keeps
        // what moves with it apart from what does not.
        std::vector<std::array<double, 12>> mouthOpen;
        const bool talks = mdlMouthOpen(mdl, mouthOpen);

        // ---- how many triangles it may keep, at each level of detail
        //
        // The first level is what a model has always been thinned to; the
        // next two are a half and a quarter of that (a model already small
        // has the one). With `full`, the model as the game has it is a
        // level above them all -- for a machine with the memory for it.
        int sourceTriangles = 0;
        for (const MdlSubModel *model : mdl.selectBody(0))
            sourceTriangles += model->triangleCount();
        report.sourceTriangles = sourceTriangles;
        // (A trimmed first-person model is thinned as it was before: what is
        // left of it looks as it did -- the same share of it kept.)
        const int thinnedFrom = viewModel ? untrimmedTriangles : sourceTriangles;
        const int allowedOf = lean.hd ? std::min(thinnedFrom, lean.small ? kHdSmall : kModelTriangleTarget)
                              : thinnedFrom > kModelTriangleTarget ? std::max(kModelTriangleTarget, thinnedFrom / 4)
                                                                   : thinnedFrom;
        const int allowed = viewModel && thinnedFrom > 0
                                ? static_cast<int>((static_cast<long>(allowedOf) * sourceTriangles + thinnedFrom - 1) /
                                                   thinnedFrom)
                                : allowedOf;
        report.untrimmedTriangles = viewModel ? untrimmedTriangles : sourceTriangles;
        std::vector<int> levelTargets = {allowed};
        if (sourceTriangles > kModelLevelLeast * 2 && !lean.oneLevel)
        {
            levelTargets.push_back(std::max(kModelLevelLeast, allowed / 2));
            levelTargets.push_back(std::max(kModelLevelLeast, allowed * 35 / 100));
        }
        // (A model always drawn: one level coarser still, below the rest.)
        if (lean.coarse && !lean.oneLevel)
        {
            const int share = std::max(kCoarseLeast, sourceTriangles * kCoarseShare / 100);
            const int coarse = lean.hd ? std::min(share, kHdSmallCoarse) : share;
            if (coarse < levelTargets.back())
                levelTargets.push_back(coarse);
        }
        const std::vector<bool> chair = chairTextures(mdl);
        const bool chaired = !chair.empty();
        if (chaired)
        {
            levelTargets.clear();
            for (const ChairLevel &level : kChairLevels)
                levelTargets.push_back(level.person() + level.chair.triangles);
            if (lean.oneLevel)
                levelTargets.resize(1);
        }
        // (Decay's own models and that version's, made for a PlayStation 2: what a frame can
        // hold is what counts, not a share of what they had -- kHeavyLevels.
        // Not the original above them but a level it has room for.)
        // (A high definition pack's too, where the level is there to be had.)
        const int nearest = !lean.hd ? (viewModel ? kHeavyHeld : kHeavyNearest)
                                     : std::clamp(lean.hdFor * 5 / 4, viewModel ? kHdHeldLeast : kHdLeast,
                                                  viewModel ? kHdHeld : kHdNearest);
        const bool heavy = !chaired && !lean.oneLevel &&
                           (lean.hd ? full && !lean.small && sourceTriangles > nearest
                                    : madeForPs2() && sourceTriangles > kHeavyNearest);
        if (heavy)
        {
            const auto &most = talks ? kHeavyTalking : kHeavyLevels;
            const int first = lean.hd && !viewModel ? most[0] : std::min(allowed, most[0]);
            for (std::size_t l = 0; l < std::size(most); ++l)
            {
                if (l < levelTargets.size())
                    levelTargets[l] = first * most[l] / most[0];
            }
            if (full)
                levelTargets.insert(levelTargets.begin(), nearest);
        }
        const bool withFull = full && !heavy && levelTargets.front() < sourceTriangles;

        // Every sub-model at every level, each in the same proportion: the
        // model's, or that of its own coarser versions where those have
        // enough triangles (a hand gives a head more of the fewer).
        constexpr int kSmallPart = 20; // (one in so many of its triangles)
        auto weightOf = [&](std::size_t p)
        {
            const bool head = (heavy || lean.hd) && p < headParts.size() && headParts[p];
            return !head ? 1 : (talks ? kHeavyFace : kHeavyMask);
        };
        auto versionTriangles = [](const MdlSubModel &model, std::size_t version)
        {
            return version == 0 || model.coarser.empty()
                       ? model.triangleCount()
                       : model.coarser[std::min(version, model.coarser.size()) - 1].triangleCount();
        };
        auto trianglesLike = [&](std::size_t version)
        {
            int all = 0;
            for (const MdlSubModel *model : mdl.selectBody(0))
                all += versionTriangles(*model, version);
            return all;
        };
        auto weighedLike = [&](std::size_t version)
        {
            int all = 0;
            for (std::size_t p = 0; p < mdl.bodyParts.size(); ++p)
            {
                if (!mdl.bodyParts[p].models.empty())
                    all += versionTriangles(mdl.bodyParts[p].models.front(), version) * weightOf(p);
            }
            return all;
        };
        auto versionLike = [&](int target)
        {
            // (As far as every part of any size has them: a head with
            // some on a body with none would be left next to nothing.)
            std::size_t version = 0, most = 0;
            bool first = true;
            for (const MdlSubModel *model : mdl.selectBody(0))
            {
                if (model->triangleCount() * kSmallPart < sourceTriangles)
                    continue;
                most = first ? model->coarser.size() : std::min(most, model->coarser.size());
                first = false;
            }
            while (version < most && trianglesLike(version + 1) >= target)
                ++version;
            return version;
        };
        struct Made
        {
            std::vector<MeshLevel> levels;
            MdlSubModel whole; ///< as the game has it, in the best strips
        };
        std::vector<std::vector<Made>> made(mdl.bodyParts.size());
        std::vector<int> total(levelTargets.size(), 0), sent(levelTargets.size(), 0);
        std::vector<double> off(levelTargets.size(), 0), mouthOff(levelTargets.size(), 0);
        int wholeSent = 0, wholeTriangles = 0;
        for (std::size_t p = 0; p < mdl.bodyParts.size(); ++p)
        {
            const MdlBodyPart &part = mdl.bodyParts[p];
            made[p].resize(part.models.size());
            for (std::size_t m = 0; m < part.models.size(); ++m)
            {
                const MdlSubModel &source = part.models[m];
                // (It, and its coarser versions.)
                std::vector<const MdlSubModel *> versions = {&source};
                for (const MdlSubModel &version : source.coarser)
                    versions.push_back(&version);
                std::vector<std::vector<std::array<double, 3>>> rest(versions.size()), opened(versions.size());
                std::vector<MeshInput> inputs;
                for (std::size_t v = 0; v < versions.size(); ++v)
                    inputs.push_back(talks ? meshInput(mdl, *versions[v], standing, rest[v], mouthOpen, opened[v])
                                           : meshInput(mdl, *versions[v], standing, rest[v]));
                const int had = source.triangleCount();
                std::vector<int> targets;
                for (int level : levelTargets)
                {
                    const std::size_t like = versionLike(level);
                    const int of = weighedLike(like);
                    targets.push_back(of > 0 ? static_cast<int>(static_cast<long>(versionTriangles(source, like)) *
                                                                weightOf(p) * level / of)
                                             : had);
                }
                MdlSubModel nearest;
                made[p][m].levels = chaired ? chairLevels(mdl, inputs, chair, levelTargets.size(), nearest)
                                             : meshLevels(inputs, targets);
                if (withFull)
                    made[p][m].whole = chaired ? std::move(nearest) : restripped(source);
                const bool ofBodyZero = m == static_cast<std::size_t>((0 / part.base) % part.models.size());
                for (std::size_t l = 0; l < levelTargets.size(); ++l)
                {
                    off[l] = std::max(off[l], made[p][m].levels[l].error);
                    mouthOff[l] = std::max(mouthOff[l], made[p][m].levels[l].mouthError);
                    if (ofBodyZero)
                    {
                        total[l] += made[p][m].levels[l].triangles;
                        sent[l] += sentSided(made[p][m].levels[l].model);
                    }
                }
                if (ofBodyZero && withFull)
                {
                    wholeTriangles += made[p][m].whole.triangleCount();
                    wholeSent += sentSided(made[p][m].whole);
                }
            }
        }
        // A level that would save less than a seventh over the one before
        // it is not worth its memory.
        std::vector<int> kept = {0};
        for (std::size_t l = 1; l < levelTargets.size(); ++l)
        {
            if (total[l] * 20 <= total[kept.back()] * 17)
                kept.push_back(static_cast<int>(l));
        }
        std::vector<double> levelError;
        if (withFull)
        {
            levelError.push_back(0);
            report.levels.push_back({wholeTriangles, wholeSent, 0.0, 0.0});
        }
        for (int l : kept)
        {
            levelError.push_back(off[l]);
            report.levels.push_back({total[l], sent[l], off[l], mouthOff[l]});
        }
        report.triangles = report.levels.front().triangles;

        // ---- the meshes
        int worstPolygons = 0;
        // (Each level's meshes, by part, for a first-person model's counts
        // of what is on the screen: below, with the clips.)
        std::vector<std::vector<std::vector<const MdlSubModel *>>> meshesAt(
            levelError.size(), std::vector<std::vector<const MdlSubModel *>>(mdl.bodyParts.size()));
        for (std::size_t p = 0; p < mdl.bodyParts.size(); ++p)
        {
            const MdlBodyPart &part = mdl.bodyParts[p];
            if (part.models.empty())
                continue;
            ModelBodyPart record{};
            record.base = static_cast<std::uint16_t>(std::clamp(part.base, 1, 65535));
            record.count = static_cast<std::uint16_t>(part.models.size());
            const int index = static_cast<int>(out.bodyParts.size());
            out.bodyParts.push_back(record);
            int most = 0;
            if (out.skinSet.tag != 0)
                out.skinLacks.push_back(0);
            for (std::size_t m = 0; m < part.models.size(); ++m)
            {
                // (A head the map's skin has not: from the spare heads', or
                // not made at all.)
                const bool inSkin = keeps(p, m);
                if (!inSkin && out.skinSet.tag != 0)
                    out.skinLacks.back() |= 1u << m;
                if (!inSkin && !spareSkin)
                    continue;
                const std::vector<AtlasRect> &from = inSkin ? rects : spareRects;
                for (std::size_t level = 0; level < levelError.size(); ++level)
                {
                    const std::size_t before = out.batches.size();
                    const MdlSubModel &cut = withFull && level == 0
                                                 ? made[p][m].whole
                                                 : made[p][m].levels[kept[level - (withFull ? 1 : 0)]].model;
                    // A part that some other skin of the model puts a
                    // different picture on is made once for each skin (up
                    // to what a map can ask for); the rest once, for all of
                    // them.
                    const int families = std::min<int>(lean.skins, static_cast<int>(mdl.skins.size()));
                    bool differs = false;
                    for (int f = 1; f < families; ++f)
                    {
                        if (!((lean.skinMask >> f) & 1u))
                            continue;
                        for (const MdlMesh &mesh : cut.meshes)
                        {
                            const std::size_t ref = static_cast<std::size_t>(mesh.skinRef);
                            differs = differs || (mesh.skinRef >= 0 && ref < mdl.skins[0].size() &&
                                                  ref < mdl.skins[f].size() && mdl.skins[f][ref] != mdl.skins[0][ref]);
                        }
                    }
                    const int tag = static_cast<int>(level);
                    buildBatches(mdl, cut, index, static_cast<int>(m), from, vertexShift, out, 0, differs ? 1 : 0, tag);
                    const std::size_t usual = out.batches.size();
                    for (int f = 1; differs && f < families; ++f)
                    {
                        if ((lean.skinMask >> f) & 1u)
                            buildBatches(mdl, cut, index, static_cast<int>(m), from, vertexShift, out, f, f + 1, tag);
                    }
                    int polygons = 0;
                    for (std::size_t b = before; b < usual; ++b)
                        polygons += out.batches[b].polygons;
                    if (level == 0)
                        most = std::max(most, polygons);
                    meshesAt[level][p].push_back(&cut);
                }
            }
            worstPolygons += most;
        }
        for (int l = 0; l < kModelLevels; ++l)
        {
            out.levelError[l] = static_cast<std::size_t>(l) < levelError.size()
                                    ? static_cast<std::uint8_t>(std::clamp(std::lround(levelError[l] * 16), 0L, 254L))
                                    : kModelNoLevel;
        }
        report.batches = static_cast<int>(out.batches.size());
        for (const ModelBatch &batch : out.batches)
            report.chromeBatches += (batch.flags & kModelBatchChrome) != 0 ? 1 : 0;
        if (textured)
        {
            for (std::size_t t = 0; t < mdl.textures.size(); ++t)
            {
                if ((mdl.textures[t].flags & kMdlTextureChrome) != 0)
                    report.chromeTexels += rects[t].w * rects[t].h;
            }
        }

        // ---- its size, from how it stands in its first sequence
        double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9}, radius = 1;
        {
            const std::vector<std::array<double, 12>> &matrices = standing;
            for (const MdlBodyPart &part : mdl.bodyParts)
            {
                for (const MdlSubModel &model : part.models)
                {
                    for (std::size_t v = 0; v < model.vertices.size(); ++v)
                    {
                        const auto &m = matrices[model.vertexBone[v]];
                        const auto &p = model.vertices[v];
                        double w[3];
                        for (int a = 0; a < 3; ++a)
                        {
                            w[a] = m[a * 4] * p[0] + m[a * 4 + 1] * p[1] + m[a * 4 + 2] * p[2] + m[a * 4 + 3];
                            lo[a] = std::min(lo[a], w[a]);
                            hi[a] = std::max(hi[a], w[a]);
                        }
                        radius = std::max(radius, std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]));
                    }
                }
            }
        }
        if (lo[0] > hi[0])
            lo[0] = lo[1] = lo[2] = hi[0] = hi[1] = hi[2] = 0;

        // ---- the clips
        // (By its label; or "@n", the model's n-th sequence, for one whose
        // label another has too -- both of a roach's are "run". And
        // "label>base": the sequence `label` as the game's code sees it --
        // its name, what it is for, how often it is chosen -- played with
        // the frames of the clip `base`, which is cooked too: a DS without
        // room for a turn's own frames still turns as the game does,
        // looking as it stands meanwhile. And "@n:name": the n-th sequence,
        // cooked as the clip `name` -- a gun's three "shoot" each its own.)
        auto sequenceOf = [&](const std::string &label) {
            if (label.size() > 1 && label[0] == '@')
            {
                const int at = std::atoi(label.c_str() + 1);
                return at >= 0 && at < static_cast<int>(mdl.sequences.size()) ? at : -1;
            }
            return label.empty() ? -1 : mdl.sequenceByName(label);
        };
        std::vector<std::pair<std::string, std::string>> aliases;
        std::vector<int> wanted;
        std::vector<std::string> wantedAs; ///< each wanted clip's own name, or "" for its label
        for (const std::string &name : clipNames)
        {
            const std::string::size_type to = name.find('>');
            if (to != std::string::npos)
            {
                aliases.emplace_back(lower(name.substr(0, to)), lower(name.substr(to + 1)));
                continue;
            }
            std::string label = lower(name), as;
            int index = -1;
            if (label.size() > 1 && label[0] == '@')
            {
                const std::string::size_type colon = label.find(':');
                if (colon != std::string::npos)
                {
                    as = label.substr(colon + 1);
                    label.resize(colon);
                }
                index = std::atoi(label.c_str() + 1);
                if (index < 0 || index >= static_cast<int>(mdl.sequences.size()))
                    index = -1;
            }
            else if (!label.empty())
            {
                index = mdl.sequenceByName(label);
            }
            if (index < 0)
            {
                if (!label.empty())
                    report.missingClips.push_back(label);
                continue;
            }
            if (std::find(wanted.begin(), wanted.end(), index) == wanted.end())
            {
                wanted.push_back(index);
                wantedAs.push_back(as);
            }
        }
        std::vector<std::vector<double>> clipFirstZ;
        std::vector<int> clipSequence; ///< each clip's sequence, whose frames it plays
        int spine = -1; ///< what the upper body starts at (a player's)
        for (std::size_t b = 0; b < mdl.bones.size() && spine < 0; ++b)
            spine = lower(mdl.bones[b].name) == "bip01 spine" ? static_cast<int>(b) : -1;
        for (std::size_t w = 0; w < wanted.size(); ++w)
        {
            const int index = wanted[w];
            const MdlSequence &seq = mdl.sequences[index];
            const std::string label = lower(seq.label);
            std::vector<MdlPose> poses;
            if (!mdl.decode(index, poses, error))
                return false;
            const int boneCount = static_cast<int>(mdl.bones.size());
            // (How the clip holds each bone about z to begin with: for the
            // bone controllers, below.)
            clipFirstZ.emplace_back();
            for (int b = 0; b < boneCount; ++b)
                clipFirstZ.back().push_back(poses[b].rot[2]);
            // (A pose to hold a gun in: its one frame is enough, and what it
            // saves of its thirty-odd is what makes it affordable. Of it, and
            // of a shot fired from it, only what is above the hips is ever
            // seen -- overlayAimPose -- so the rest is kept unturned, and
            // what is the same for two of its bones is there once.)
            const bool aims = label.rfind("ref_aim_", 0) == 0 || label.rfind("crouch_aim_", 0) == 0;
            const bool upperOnly = aims || label.rfind("ref_shoot_", 0) == 0 || label.rfind("crouch_shoot_", 0) == 0;
            const int frameCount = aims ? 1 : seq.frameCount;
            std::vector<bool> moves(static_cast<std::size_t>(boneCount), !upperOnly || spine < 0);
            for (int b = 0; b < boneCount && upperOnly; ++b)
                moves[b] = moves[b] || b == spine || (mdl.bones[b].parent >= 0 && moves[mdl.bones[b].parent]);

            ModelClip clip{};
            clip.name = nameHash(wantedAs[w].empty() ? label.c_str() : wantedAs[w].c_str());
            clip.frameCount = static_cast<std::uint16_t>(frameCount);
            clip.fps = static_cast<std::uint16_t>(
                std::clamp(std::lround(std::max(0.01f, seq.fps) * 256), 1L, 65535L));
            clip.flags = (seq.flags & kMdlSequenceLooping) ? kClipLoops : 0;
            // What it is for, and how often it is the one chosen for that
            // (HlAi.hpp, LookupActivity): bits 8.. and 2..7 of its flags.
            clip.flags = static_cast<std::uint16_t>(clip.flags | (std::clamp(seq.activity, 0, 255) << 8) |
                                                    (std::clamp(seq.actWeight, 0, 63) << 2));
            clip.firstTrack = static_cast<std::uint32_t>(out.tracks.size());
            for (int a = 0; a < 3; ++a)
                clip.travel[a] = fxFromDouble(seq.linearMovement[a]);
            clip.firstEvent = static_cast<std::uint16_t>(out.events.size());
            for (const MdlEvent &event : seq.events)
            {
                // 1000: the one playing it is dead from here on (a script's
                // fall, a dying guard): said of the clip. 1003: fire the
                // target named in the options. 1004 and 5004: a sound, 1008:
                // a sound from the mouth -- all three name a file, as do
                // Opposing Force's 1011 to 1013, heard further. The rest are
                // for the monster's own code.
                if (event.event == 1000)
                {
                    clip.flags |= kClipDies;
                    continue;
                }
                ModelEvent record{};
                record.frame = static_cast<std::uint16_t>(std::clamp(event.frame, 0, frameCount - 1));
                // Below 1000: the monster's own (a claw, a zap), by number.
                if (event.event > 0 && event.event < 1000)
                {
                    record.kind = kEventMonster;
                    record.target = static_cast<std::uint32_t>(event.event);
                    out.events.push_back(record);
                    continue;
                }
                // 1001, 1002: the scene may not, or may again, be broken
                // off.
                if (event.event == 1001 || event.event == 1002)
                {
                    record.kind = kEventInterrupt;
                    record.target = event.event == 1002 ? 1 : 0;
                    out.events.push_back(record);
                    continue;
                }
                // 2001, 2002: the body hits the floor, light or heavy.
                if (event.event == 2001 || event.event == 2002)
                {
                    record.kind = kEventBodyDrop;
                    record.target = event.event == 2002 ? 1 : 0;
                    out.events.push_back(record);
                    continue;
                }
                if (event.options.empty())
                    continue;
                if (event.event == 1003)
                {
                    record.kind = kEventFire;
                    record.target = nameHash(lower(event.options).c_str());
                }
                else if (event.event == 1004 || event.event == 5004 || event.event == 1008 ||
                         (event.event >= 1011 && event.event <= 1013))
                {
                    const std::string sound = eventSoundName(event.options);
                    if (sound.empty())
                        continue;
                    record.kind = event.event == 1008   ? kEventVoice
                                  : event.event == 1012 ? kEventVoiceFar
                                  : event.event >= 1011 ? kEventSoundFar
                                                        : kEventSound;
                    record.target = nameHash(sound.c_str());
                    if (std::find(out.eventSounds.begin(), out.eventSounds.end(), sound) == out.eventSounds.end())
                        out.eventSounds.push_back(sound);
                }
                else
                {
                    continue;
                }
                out.events.push_back(record);
            }
            clip.eventCount = static_cast<std::uint16_t>(out.events.size() - clip.firstEvent);

            const std::size_t clipKeys = out.keys.size();
            // The one key just added, or the same one the clip has already.
            auto sharedKey = [&](std::uint32_t &first)
            {
                const ModelKey key = out.keys.back();
                const auto from = out.keys.begin() + static_cast<std::ptrdiff_t>(clipKeys);
                const auto same = std::find_if(from, out.keys.end() - 1, [&](const ModelKey &k)
                                               { return std::memcmp(&k, &key, sizeof(key)) == 0; });
                if (!upperOnly || same == out.keys.end() - 1)
                    return;
                first = static_cast<std::uint32_t>(same - out.keys.begin());
                out.keys.pop_back();
            };
            // Each bone's track of the clip: of its pose, or (an aim that
            // blends by its pitch) of the pose at each end of the aim, the
            // second's tracks after the first's.
            auto cookTracks = [&](const std::vector<MdlPose> &blendPoses, bool first)
            {
                for (int b = 0; b < boneCount; ++b)
                {
                    std::vector<BoneFrame> frames(frameCount);
                    for (int f = 0; f < frameCount; ++f)
                    {
                        const MdlPose &pose = blendPoses[static_cast<std::size_t>(f) * boneCount + b];
                        static constexpr float kUnturned[3] = {0, 0, 0};
                        mdlAngleQuaternion(moves[b] ? pose.rot : kUnturned, frames[f].quat);
                        for (int a = 0; a < 3; ++a)
                            frames[f].pos[a] = moves[b] ? pose.pos[a] : 0;
                        // The sequence's own travel is the entity's to make: the
                        // bone that carries it stays put on those axes.
                        if (b == seq.motionBone)
                        {
                            for (int a = 0; a < 3; ++a)
                            {
                                if (seq.motionType & (1 << a))
                                    frames[f].pos[a] = 0;
                            }
                        }
                        // One turn, two quaternions: keep to the one nearer the
                        // frame before, so that blends go the short way.
                        if (f > 0)
                        {
                            double dot = 0;
                            for (int i = 0; i < 4; ++i)
                                dot += frames[f].quat[i] * frames[f - 1].quat[i];
                            if (dot < 0)
                            {
                                for (int i = 0; i < 4; ++i)
                                    frames[f].quat[i] = -frames[f].quat[i];
                            }
                        }
                    }
                    if (first && b == 0 && frameCount > 0)
                    {
                        // (Where the root is at the end, as the game finds it:
                        // the bone's own place, not how far it went.)
                        for (int a = 0; a < 2; ++a)
                            clip.endOffset[a] = fxFromDouble(frames[frameCount - 1].pos[a]);
                        clip.endUp = static_cast<std::int16_t>(
                            std::clamp(std::lround(frames[frameCount - 1].pos[2]), -32768L, 32767L));
                    }

                    // Turning and place are keyed apart, each at the largest
                    // step that gives every frame back -- to within three quarters
                    // of a degree, and
                    // a quarter of a unit -- or as one key if it never changes.
                    auto turnOff = [&](const BoneFrame &got, int f)
                    {
                        double dot = 0;
                        for (int i = 0; i < 4; ++i)
                            dot += got.quat[i] * frames[f].quat[i];
                        return 2 * std::acos(std::min(1.0, std::fabs(dot))) * 180 / M_PI;
                    };
                    auto placeOff = [&](const BoneFrame &got, int f)
                    {
                        double apart = 0;
                        for (int i = 0; i < 3; ++i)
                            apart = std::max(apart, std::fabs(got.pos[i] - frames[f].pos[i]));
                        return apart;
                    };
                    auto chooseStep = [&](bool rotation)
                    {
                        bool still = true;
                        for (int f = 1; f < frameCount && still; ++f)
                            still = rotation ? turnOff(frames[0], f) <= 0.5 : placeOff(frames[0], f) <= 0.1;
                        if (still || frameCount == 1)
                            return 0; // one key
                        static const int kSteps[] = {16, 8, 6, 4, 3, 2};
                        for (int candidate : kSteps)
                        {
                            if (candidate >= frameCount)
                                continue;
                            bool good = true;
                            for (int f = 0; f < frameCount && good; ++f)
                            {
                                const BoneFrame got = blendKeys(frames, candidate, f);
                                good = rotation ? turnOff(got, f) <= lean.turnOff : placeOff(got, f) <= lean.placeOff;
                            }
                            if (good)
                                return candidate;
                        }
                        return 1;
                    };
                    ModelTrack track{};
                    const int last = frameCount - 1;
                    const int rotStep = chooseStep(true);
                    track.firstRot = static_cast<std::uint32_t>(out.keys.size());
                    track.rotStep = static_cast<std::uint16_t>(std::max(1, rotStep));
                    if (rotStep == 0)
                    {
                        out.keys.push_back(rotKey(frames[0]));
                    }
                    else
                    {
                        for (int f = 0; f < last; f += rotStep)
                            out.keys.push_back(rotKey(frames[f]));
                        out.keys.push_back(rotKey(frames[last]));
                    }
                    track.rotCount = static_cast<std::uint16_t>(out.keys.size() - track.firstRot);
                    if (rotStep == 0)
                        sharedKey(track.firstRot);
                    const int posStep = chooseStep(false);
                    track.firstPos = static_cast<std::uint32_t>(out.keys.size());
                    track.posStep = static_cast<std::uint8_t>(std::max(1, posStep));
                    const int coarse = posCoarseness(frames);
                    track.posCoarse = static_cast<std::uint8_t>(coarse);
                    if (posStep == 0)
                    {
                        out.keys.push_back(posKey(frames[0], coarse));
                    }
                    else
                    {
                        for (int f = 0; f < last; f += posStep)
                            out.keys.push_back(posKey(frames[f], coarse));
                        out.keys.push_back(posKey(frames[last], coarse));
                    }
                    track.posCount = static_cast<std::uint16_t>(out.keys.size() - track.firstPos);
                    if (posStep == 0)
                        sharedKey(track.firstPos);
                    out.tracks.push_back(track);
                }
            };
            cookTracks(poses, true);
            clip.blends = 1;
            if (seq.blendCount >= 2 && seq.blendType == kMdlMotionXR)
            {
                std::vector<MdlPose> other;
                if (!mdl.decode(index, other, error, 1))
                    return false;
                cookTracks(other, false);
                clip.blends = 2;
                clip.blendLow = static_cast<std::int8_t>(std::clamp(std::lround(seq.blendStart), -128L, 127L));
                clip.blendHigh = static_cast<std::int8_t>(std::clamp(std::lround(seq.blendEnd), -128L, 127L));
            }
            report.sourceFrames += frameCount * boneCount;
            out.clips.push_back(clip);
            clipSequence.push_back(index);
        }
        for (const auto &[label, base] : aliases)
        {
            const int index = sequenceOf(label), from = sequenceOf(base);
            int baseClip = -1;
            for (std::size_t c = 0; from >= 0 && c < out.clips.size(); ++c)
            {
                if (out.clips[c].name == nameHash(lower(mdl.sequences[from].label).c_str()))
                    baseClip = static_cast<int>(c);
            }
            if (index < 0 || baseClip < 0)
            {
                report.missingClips.push_back(label + ">" + base);
                continue;
            }
            const MdlSequence &seq = mdl.sequences[index];
            ModelClip clip = out.clips[baseClip];
            clip.name = nameHash(lower(seq.label).c_str());
            clip.flags = static_cast<std::uint16_t>((clip.flags & kClipLoops) | (std::clamp(seq.activity, 0, 255) << 8) |
                                                    (std::clamp(seq.actWeight, 0, 63) << 2));
            // (None of the base's events: they are what the base does.)
            clip.firstEvent = static_cast<std::uint16_t>(out.events.size());
            clip.eventCount = 0;
            clipFirstZ.push_back(clipFirstZ[baseClip]);
            out.clips.push_back(clip);
            clipSequence.push_back(from); // (its frames are the base's)
        }
        report.clips = static_cast<int>(out.clips.size());

        // ---- a first-person model's clips: the most of it each can show at
        // once, at any level (each part's worst choice, added up), at the
        // usual view and the widest (kModelScreenCounts)
        if (viewModel)
        {
            const ViewCone views[2] = {narrowView(), widestView()};
            auto countOf = [&](const std::vector<std::vector<std::array<double, 12>>> &poses)
            {
                std::uint32_t counts = 0;
                for (int w = 0; w < 2; ++w)
                {
                    int most = 0;
                    for (const auto &parts : meshesAt)
                    {
                        int sum = 0;
                        for (const auto &models : parts)
                        {
                            int partMost = 0;
                            for (const MdlSubModel *model : models)
                                partMost = std::max(partMost, screenMost(*model, poses, views[w]));
                            sum += partMost;
                        }
                        most = std::max(most, sum);
                    }
                    // (Never nothing: 0 says "not said".)
                    counts |= static_cast<std::uint32_t>(std::clamp(most, 1, 65535)) << (16 * w);
                }
                return counts;
            };
            std::vector<std::vector<std::array<double, 12>>> clipPoses, lastPoses;
            for (std::size_t c = 0; c < clipSequence.size(); ++c)
            {
                if (!sequencePoses(mdl, clipSequence[c], clipPoses, error))
                    return false;
                // (Its last frame, of each blend: as many frames each as the
                // clip has, or as the sequence has -- the poses are the
                // sequence's.)
                const std::size_t frames = static_cast<std::size_t>(
                    mdl.sequences[static_cast<std::size_t>(clipSequence[c])].frameCount);
                const std::size_t shown = std::max<std::size_t>(1, out.clips[c].frameCount);
                lastPoses.clear();
                for (std::size_t at = 0; frames != 0 && at + frames <= clipPoses.size(); at += frames)
                    lastPoses.push_back(clipPoses[at + std::min(shown, frames) - 1]);
                out.screenCounts.push_back(countOf(clipPoses));
                out.screenCounts.push_back(lastPoses.empty() ? out.screenCounts.back() : countOf(lastPoses));
            }
        }
        report.keys = static_cast<int>(out.keys.size());

        // ---- what the game sets by hand, and what a shot is tried against
        std::vector<int> controlTypes;
        for (const MdlController &c : mdl.controllers)
        {
            // (The game's five: four set by number, and the mouth, set by
            // how loud what the model says is: kControlMouth.)
            if (c.index < 0 || c.index >= kModelControls)
                continue;
            ModelController control{};
            control.bone = static_cast<std::uint8_t>(c.bone);
            control.index = static_cast<std::uint8_t>(c.index);
            const int type = c.type & 0x7FFF;
            if (type == kMdlMotionX || type == kMdlMotionY || type == kMdlMotionZ)
                control.kind = kControlSlide;
            else if (type == kMdlMotionYR || type == kMdlMotionZR)
                control.kind = kControlTurn;
            else if (type == kMdlMotionXR)
                control.kind = kControlTwist;
            else
                continue;
            if (control.kind != kControlSlide)
            {
                control.flags = (c.type & kMdlMotionLoops) ? kControlLoops : 0;
                control.start = static_cast<std::int32_t>(std::lround(c.start * 65536.0 / 360.0));
                control.end = static_cast<std::int32_t>(std::lround(c.end * 65536.0 / 360.0));
            }
            else
            {
                control.start = fxFromDouble(c.start);
                control.end = fxFromDouble(c.end);
            }
            out.controllers.push_back(control);
            controlTypes.push_back(type);
        }
        // The axis of each, for each clip. A bone is turned about its x,
        // then y, then z. More about z is a turn about the parent's z, made
        // last; more about x is a turn about the bone's own x, made first;
        // more about y, the one in the middle, is a turn about y as the
        // bone's turn about z leaves it -- and that depends on how the clip
        // holds the bone (a sentry's gun is held by one set of angles
        // folded away and by another when it is up). It is taken from the
        // clip's first frame: the clips the game aims in hold it still.
        for (std::size_t clip = 0; clip < out.clips.size(); ++clip)
        {
            for (std::size_t n = 0; n < out.controllers.size(); ++n)
            {
                const int type = controlTypes[n];
                double axis[3] = {0, 0, 0};
                if (type == kMdlMotionYR)
                {
                    const double z = clipFirstZ[clip][out.controllers[n].bone];
                    axis[0] = -std::sin(z);
                    axis[1] = std::cos(z);
                }
                else if (type == kMdlMotionX || type == kMdlMotionXR)
                    axis[0] = 1;
                else if (type == kMdlMotionY)
                    axis[1] = 1;
                else
                    axis[2] = 1;
                ModelControlAxis a{};
                for (int k = 0; k < 3; ++k)
                    a.v[k] = static_cast<std::int16_t>(std::lround(axis[k] * 16384.0));
                out.controlAxes.push_back(a);
            }
        }
        for (const MdlHitbox &box : mdl.hitboxes)
        {
            if (out.hitboxes.size() >= 255)
                break;
            ModelHitbox hit{};
            hit.bone = static_cast<std::uint8_t>(box.bone);
            hit.group = static_cast<std::uint8_t>(std::clamp(box.group, 0, 255));
            for (int a = 0; a < 3; ++a)
            {
                hit.mins[a] = static_cast<std::int16_t>(
                    std::clamp(std::floor(double(box.mins[a]) * (1 << kHitboxShift)), -32768.0, 32767.0));
                hit.maxs[a] = static_cast<std::int16_t>(
                    std::clamp(std::ceil(double(box.maxs[a]) * (1 << kHitboxShift)), -32768.0, 32767.0));
            }
            out.hitboxes.push_back(hit);
        }

        for (const MdlFile::Attachment &a : mdl.attachments)
        {
            ModelAttachment attachment{};
            attachment.bone = static_cast<std::uint8_t>(a.bone);
            for (int k = 0; k < 3; ++k)
                attachment.at[k] = static_cast<std::int16_t>(
                    std::clamp(std::lround(double(a.at[k]) * (1 << kHitboxShift)), -32768L, 32767L));
            out.attachments.push_back(attachment);
        }

        ModelHeader &h = out.header;
        h.attachmentCount = static_cast<std::uint8_t>(out.attachments.size());
        h.controllerCount = static_cast<std::uint8_t>(out.controllers.size());
        h.hitboxCount = static_cast<std::uint8_t>(out.hitboxes.size());
        std::memcpy(h.magic, kModelMagic, 4);
        h.version = kModelVersion;
        h.boneCount = static_cast<std::uint16_t>(mdl.bones.size());
        h.handBone = h.spineBone = -1;
        for (std::size_t b = 0; b < mdl.bones.size() && b < 127; ++b)
        {
            if (lower(mdl.bones[b].name) == "bip01 r hand")
                h.handBone = static_cast<std::int8_t>(b);
            if (lower(mdl.bones[b].name) == "bip01 spine")
                h.spineBone = static_cast<std::int8_t>(b);
        }
        h.batchCount = static_cast<std::uint16_t>(out.batches.size());
        h.clipCount = static_cast<std::uint16_t>(out.clips.size());
        h.eventCount = static_cast<std::uint16_t>(out.events.size());
        h.bodyPartCount = static_cast<std::uint16_t>(out.bodyParts.size());
        h.gxWordCount = static_cast<std::uint32_t>(out.gx.size());
        h.trackCount = static_cast<std::uint32_t>(out.tracks.size());
        h.keyCount = static_cast<std::uint32_t>(out.keys.size());
        h.atlasWidth = static_cast<std::uint16_t>(out.atlas.width);
        h.atlasHeight = static_cast<std::uint16_t>(out.atlas.height);
        h.vertexShift = static_cast<std::uint8_t>(vertexShift);
        for (int a = 0; a < 3; ++a)
        {
            h.mins[a] = static_cast<std::int16_t>(std::clamp(std::floor(lo[a]), -32768.0, 32767.0));
            h.maxs[a] = static_cast<std::int16_t>(std::clamp(std::ceil(hi[a]), -32768.0, 32767.0));
        }
        // Half as much again: an animation reaches further than the rest pose.
        h.radius = static_cast<std::uint16_t>(std::min(65535.0, std::ceil(radius * 1.5)));
        h.polygons = static_cast<std::uint16_t>(std::min(worstPolygons, 65535));
        for (int l = 0; l < kModelLevels; ++l)
            h.levelError[l] = out.levelError[l];
        return true;
    }

    bool writeModel(const CookedModel &model, std::vector<std::uint8_t> &out, std::string &error)
    {
        out.assign(sizeof(ModelHeader), 0);
        auto append = [&](const void *data, std::size_t bytes)
        {
            const auto *p = static_cast<const std::uint8_t *>(data);
            out.insert(out.end(), p, p + bytes);
            while (out.size() & 3)
                out.push_back(0);
        };
        append(model.parents.data(), model.parents.size() * 2);
        append(model.bodyParts.data(), model.bodyParts.size() * sizeof(ModelBodyPart));
        append(model.batches.data(), model.batches.size() * sizeof(ModelBatch));
        append(model.gx.data(), model.gx.size() * 4);
        append(model.clips.data(), model.clips.size() * sizeof(ModelClip));
        append(model.tracks.data(), model.tracks.size() * sizeof(ModelTrack));
        append(model.keys.data(), model.keys.size() * sizeof(ModelKey));
        append(model.events.data(), model.events.size() * sizeof(ModelEvent));
        append(model.controllers.data(), model.controllers.size() * sizeof(ModelController));
        append(model.controlAxes.data(), model.controlAxes.size() * sizeof(ModelControlAxis));
        append(model.hitboxes.data(), model.hitboxes.size() * sizeof(ModelHitbox));
        append(model.attachments.data(), model.attachments.size() * sizeof(ModelAttachment));
        ModelHeader header = model.header;
        if (!model.screenCounts.empty())
        {
            append(model.screenCounts.data(), model.screenCounts.size() * 4);
            header.flags = static_cast<std::uint16_t>(header.flags | kModelScreenCounts);
        }
        if (!model.chrome.empty())
        {
            const auto words = static_cast<std::uint32_t>(model.chrome.size());
            append(&words, 4);
            append(model.chrome.data(), model.chrome.size() * 4);
            header.flags = static_cast<std::uint16_t>(header.flags | kModelChrome);
        }
        if (model.skinSet.tag != 0)
        {
            if (model.skinLacks.size() != model.bodyParts.size())
            {
                error = "the skin's set does not say of every body part";
                out.clear();
                return false;
            }
            append(&model.skinSet, sizeof(ModelSkinSet));
            append(model.skinLacks.data(), model.skinLacks.size() * 4);
            header.flags = static_cast<std::uint16_t>(header.flags | kModelSkinSet);
        }

        header.fileSize = static_cast<std::uint32_t>(out.size());
        header.crc32 = crc32(out.data() + sizeof(ModelHeader),
                             static_cast<std::uint32_t>(out.size() - sizeof(ModelHeader)));
        std::memcpy(out.data(), &header, sizeof(header));

        ModelView view;
        if (!view.open(out.data(), static_cast<std::uint32_t>(out.size())))
        {
            error = "the cooked model does not pass the DS reader";
            out.clear();
            return false;
        }
        return true;
    }

    bool halveModelSkin(std::vector<std::uint8_t> &file)
    {
        ModelView view;
        if (!view.open(file.data(), static_cast<std::uint32_t>(file.size())) ||
            (view.header->flags & kModelSkinHalved) != 0 ||
            view.header->atlasWidth * view.header->atlasHeight <= kHalvedSkinLeast)
            return false;
        ModelHeader header;
        std::memcpy(&header, file.data(), sizeof(header));
        header.atlasWidth = static_cast<std::uint16_t>(header.atlasWidth / 2);
        header.atlasHeight = static_cast<std::uint16_t>(header.atlasHeight / 2);
        header.flags = static_cast<std::uint16_t>(header.flags | kModelSkinHalved);
        // (The checksum is of what follows the header: as it was.)
        std::memcpy(file.data(), &header, sizeof(header));
        return true;
    }

    RgbaImage halfSkin(const RgbaImage &atlas)
    {
        return resampleExact(atlas, atlas.width / 2, atlas.height / 2);
    }

    bool splitModelKeys(const std::vector<std::uint8_t> &file, std::vector<std::uint8_t> &model,
                        std::vector<std::uint8_t> &keys)
    {
        ModelView view;
        if (!view.open(file.data(), static_cast<std::uint32_t>(file.size())) ||
            (view.header->flags & kModelKeysApart) != 0)
            return false;
        // The keys' section, padded as the file has it, comes out whole.
        const std::size_t at = static_cast<std::size_t>(reinterpret_cast<const std::uint8_t *>(view.keys) - file.data());
        const std::size_t bytes = std::size_t{view.header->keyCount} * sizeof(ModelKey);
        const std::size_t padded = (bytes + 3) & ~std::size_t(3);
        keys.assign(file.begin() + static_cast<std::ptrdiff_t>(at),
                    file.begin() + static_cast<std::ptrdiff_t>(at + bytes));
        model.assign(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(at));
        model.insert(model.end(), file.begin() + static_cast<std::ptrdiff_t>(at + padded), file.end());
        ModelHeader header;
        std::memcpy(&header, model.data(), sizeof(header));
        header.flags = static_cast<std::uint16_t>(header.flags | kModelKeysApart);
        header.fileSize = static_cast<std::uint32_t>(model.size());
        header.crc32 = crc32(model.data() + sizeof(ModelHeader), static_cast<std::uint32_t>(model.size() - sizeof(ModelHeader)));
        std::memcpy(model.data(), &header, sizeof(header));
        ModelView apart;
        if (!apart.open(model.data(), static_cast<std::uint32_t>(model.size())))
        {
            model.clear();
            keys.clear();
            return false;
        }
        return true;
    }

    bool modelKeyBytes(const std::vector<std::uint8_t> &file, std::size_t &all, std::size_t &largestClip,
                       std::size_t &clips)
    {
        all = largestClip = clips = 0;
        ModelView view;
        if (!view.open(file.data(), static_cast<std::uint32_t>(file.size())))
            return false;
        all = std::size_t{view.header->keyCount} * sizeof(ModelKey);
        clips = view.header->clipCount;
        for (int c = 0; c < view.header->clipCount; ++c)
        {
            std::uint32_t first = 0, count = 0;
            view.clipKeys(c, first, count);
            largestClip = std::max(largestClip, std::size_t{count} * sizeof(ModelKey));
        }
        return true;
    }
    double mdlAttachmentReach(const MdlFile &mdl)
    {
        if (mdl.attachments.empty() || mdl.sequences.empty())
            return 0;
        std::vector<MdlPose> poses;
        std::vector<std::array<double, 12>> bones;
        std::string ignored;
        const MdlFile::Attachment &at = mdl.attachments[0];
        if (!mdl.decode(0, poses, ignored) || poses.size() < mdl.bones.size() || at.bone < 0 ||
            static_cast<std::size_t>(at.bone) >= mdl.bones.size())
            return 0;
        mdlBoneMatrices(mdl, poses.data(), bones);
        const std::array<double, 12> &m = bones[static_cast<std::size_t>(at.bone)];
        double square = 0;
        for (int r = 0; r < 3; ++r)
        {
            const double c = m[r * 4] * at.at[0] + m[r * 4 + 1] * at.at[1] + m[r * 4 + 2] * at.at[2] + m[r * 4 + 3];
            square += c * c;
        }
        return std::sqrt(square);
    }
} // namespace hlds
