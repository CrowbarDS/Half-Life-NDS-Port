#include "render/ModelDraw.hpp"
#include "HlGameBuild.hpp"
#include "render/EffectDraw.hpp"

#include <cstring>

#include <nds.h>

#include <NEAMain.h>

#include "Global.hpp"
#include "HlDsp.hpp"
#include "HlFullGuest.hpp"
#include "HlSprite.hpp"
#include "HlUi.hpp"
#include "HlMarkPlan.hpp"
#include "HlPolygonIds.hpp"
#include "render/GlowLayer.hpp"
#include "render/AimMarks.hpp"
#include "data/TextureCache.hpp"
#include "data/TextureStream.hpp"
#include "render/HudDraw.hpp"
#include "data/SpriteCache.hpp"
#include "data/ModelCache.hpp"
#include "game/Game.hpp"
#include "game/Player.hpp"
#include "render/Camera.hpp"
#include "render/WorldDraw.hpp"
#include "HlNetGame.hpp"
#include "HlSettings.hpp"
#include "net/NetGame.hpp"
#include "render/BankD.hpp"

namespace hlrt
{
    EffectDraw effectDraw;

    namespace
    {
        using namespace hldata;

        /// A corner, in the world (Q12 units), as the level's vertices are
        /// sent: quarter units.
        void corner(const fx *p)
        {
            GFX_VERTEX16 = ((static_cast<std::uint32_t>(p[1] >> 10) & 0xFFFF) << 16) |
                           (static_cast<std::uint32_t>(p[0] >> 10) & 0xFFFF);
            GFX_VERTEX16 = static_cast<std::uint32_t>(p[2] >> 10) & 0xFFFF;
        }

        /// Beam pieces drawn with an end within 6 units of the eye (a
        /// profiling build's count).
        [[maybe_unused]] int nearBeamPieces = 0;

        /// A square of half-width `r` units at `c`, across the directions
        /// `u` and `v` (Q12, unit).
        void square(const fx *c, const std::int32_t *u, const std::int32_t *v, int r)
        {
            fx p[4][3];
            for (int i = 0; i < 3; ++i)
            {
                p[0][i] = c[i] - u[i] * r - v[i] * r;
                p[1][i] = c[i] + u[i] * r - v[i] * r;
                p[2][i] = c[i] + u[i] * r + v[i] * r;
                p[3][i] = c[i] - u[i] * r + v[i] * r;
            }
            GFX_BEGIN = GL_QUADS;
            for (const fx *point : p)
                corner(point);
        }

        /// A strip `w` units either side of the line from `a` to `b`, across
        /// the direction `u`.
        void strip(const fx *a, const fx *b, const std::int32_t *u, int w)
        {
            fx p[4][3];
            for (int i = 0; i < 3; ++i)
            {
                p[0][i] = a[i] - u[i] * w;
                p[1][i] = a[i] + u[i] * w;
                p[2][i] = b[i] + u[i] * w;
                p[3][i] = b[i] - u[i] * w;
            }
            GFX_BEGIN = GL_QUADS;
            for (const fx *point : p)
                corner(point);
        }

        /// A colour as far as a clipped polygon keeps it: on a DS (and a DSi
        /// without its mended geometry circuit) a vertex the hardware makes
        /// where it clips a polygon loses its green and blue if they are at
        /// 31 -- the polygon turns red at the screen's edge and near the eye.
        /// At 30 they are kept.
        constexpr std::uint16_t clipSafeAlways(std::uint16_t colour)
        {
            return static_cast<std::uint16_t>(colour - (((colour >> 5) & 31) == 31 ? 1 << 5 : 0) -
                                              (((colour >> 10) & 31) == 31 ? 1 << 10 : 0));
        }
        static_assert(clipSafeAlways(0x7FFF) == RGB15(31, 30, 30) &&
                      clipSafeAlways(RGB15(31, 31, 2)) == RGB15(31, 30, 2));
        std::uint16_t clipSafe(std::uint16_t colour)
        {
            return global.geometryMended ? colour : clipSafeAlways(colour);
        }

        void look(int alpha, int id, std::uint16_t colour)
        {
            NEA_PolyFormat(alpha, id, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE,
                           worldDraw.polygonMode());
            GFX_COLOR = clipSafe(colour);
        }

        /// The number the thing being drawn is drawn under: two see-through
        /// polygons of the same number do not blend over one another, and
        /// these are meant to. The caller hands them out, one to each thing
        /// in the frame's one list of what is see-through.
        int currentId = 1;
        int freshId()
        {
            return currentId;
        }
        /// How many numbers past its own the thing just drawn took (smoke
        /// blending one frame into the next takes the one after it).
        int extraIds = 0;
        /// The number after `id` in the round the caller hands them out in.
        int nextId(int id) { return id % kIdSeeThroughCount + kIdSeeThroughFirst; }

        /// Bind one of the map's sprites, to be drawn `alpha` solid (1..31)
        /// and tinted `colour`. Null if the map has not got it: then nothing
        /// is bound, and the caller draws a plain shape or nothing.
        const SpriteRef *sprite(unsigned index, int alpha, std::uint16_t colour)
        {
            const SpriteRef *ref = spriteCache.ref(index);
            if (ref == nullptr)
            {
                GFX_TEX_FORMAT = 0;
                return nullptr;
            }
            NEA_MaterialUse(spriteCache.material(index));
            look(alpha < 1 ? 1 : (alpha > 31 ? 31 : alpha), freshId(), colour);
            return ref;
        }
        const SpriteRef *sprite(CommonSprite which, int alpha, std::uint16_t colour = 0x7FFF)
        {
            return sprite(static_cast<unsigned>(which), alpha, colour);
        }

        /// The corners of frame `frame` in the sprite's atlas, in texels.
        void cell(const SpriteRef &ref, int frame, int &s0, int &t0, int &s1, int &t1)
        {
            frame = frame < 0 ? 0 : (frame >= ref.frames ? ref.frames - 1 : frame);
            s0 = (frame % ref.columns) * ref.cellWidth;
            t0 = (frame / ref.columns) * ref.cellHeight;
            s1 = s0 + ref.cellWidth;
            t1 = t0 + ref.cellHeight;
        }

        /// Frame `frame` of the bound sprite on a rectangle at `c`, `halfU`
        /// units either way along `u` and `halfV` along `v` (Q12, unit; `v`
        /// is the picture's "up").
        void picture(const SpriteRef &ref, int frame, const fx *c, const std::int32_t *u,
                     const std::int32_t *v, int halfU, int halfV)
        {
            int s0, t0, s1, t1;
            cell(ref, frame, s0, t0, s1, t1);
            const int st[4][2] = {{s0, t1}, {s1, t1}, {s1, t0}, {s0, t0}};
            const int sign[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
            GFX_BEGIN = GL_QUADS;
            for (int k = 0; k < 4; ++k)
            {
                fx p[3];
                for (int i = 0; i < 3; ++i)
                    p[i] = c[i] + u[i] * halfU * sign[k][0] + v[i] * halfV * sign[k][1];
                GFX_TEX_COORD = TEXTURE_PACK(st[k][0] << 4, st[k][1] << 4);
                corner(p);
            }
        }

        /// The direction across a strip from `a` to `b` that turns it to
        /// the eye (Q12, unit).
        void across(const fx *a, const fx *b, std::int32_t *out)
        {
            const fx d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            const fx e[3] = {camera.pos[0] - a[0], camera.pos[1] - a[1], camera.pos[2] - a[2]};
            // (In whole units: the products of two Q12 lengths are too long.)
            const std::int32_t dx = d[0] >> 12, dy = d[1] >> 12, dz = d[2] >> 12;
            const std::int32_t ex = e[0] >> 12, ey = e[1] >> 12, ez = e[2] >> 12;
            fx n[3] = {(dy * ez - dz * ey) << 4, (dz * ex - dx * ez) << 4, (dx * ey - dy * ex) << 4};
            const fx length = fxLength(n);
            if (length < 16)
            {
                out[0] = camera.up[0];
                out[1] = camera.up[1];
                out[2] = camera.up[2];
                return;
            }
            for (int i = 0; i < 3; ++i)
                out[i] = static_cast<std::int32_t>((static_cast<std::int64_t>(n[i]) << 12) / length);
        }

        /// How far in front of the eye `p` is, along the view (Q12 units).
        fx depthOf(const fx *p)
        {
            return static_cast<fx>((static_cast<std::int64_t>(p[0] - camera.pos[0]) * camera.forward[0] +
                                    static_cast<std::int64_t>(p[1] - camera.pos[1]) * camera.forward[1] +
                                    static_cast<std::int64_t>(p[2] - camera.pos[2]) * camera.forward[2]) >>
                                   12);
        }

        /// How near the eye a beam is drawn: two units past the near plane
        /// (Camera::kNearClip, 4 units). What comes nearer is cut off here,
        /// not by the hardware: a polygon it clips takes a vertex and 4
        /// bytes of the polygon list more for each edge it cuts, and a beam
        /// out of the gun or into the eye is cut at every pass.
        constexpr fx kBeamNearest = fxFromInt(6);
        constexpr int kMostJoints = 10;

        /// A joint of a ribbon: its two corners, `w` sixteenths of a unit
        /// along `side` either way from `at`, at the picture's row `t16`
        /// (sixteenths of a texel).
        __attribute__((noinline)) void ribbonJoint(const fx *at, const std::int32_t *side, int w, int s0, int s1,
                                                   int t16)
        {
            fx q[3];
            for (int i = 0; i < 3; ++i)
                q[i] = at[i] - ((side[i] * w) >> 4);
            GFX_TEX_COORD = TEXTURE_PACK(s0 << 4, t16);
            corner(q);
            for (int i = 0; i < 3; ++i)
                q[i] = at[i] + ((side[i] * w) >> 4);
            GFX_TEX_COORD = TEXTURE_PACK(s1 << 4, t16);
            corner(q);
        }

        /// Where along the piece from `a` (depth da) to `b` (db) the depth is
        /// kBeamNearest. (A divide only for a piece that crosses it: a
        /// handful a pass.)
        __attribute__((noinline)) void nearCut(const fx *a, const fx *b, fx da, fx db, fx *out)
        {
            const std::int64_t t = (static_cast<std::int64_t>(kBeamNearest - da) << 12) / (db - da);
            for (int i = 0; i < 3; ++i)
                out[i] = a[i] + static_cast<fx>((static_cast<std::int64_t>(b[i] - a[i]) * t) >> 12);
        }

        /// The bound sprite's frame `frame` as one strip through the `n`
        /// points `p` (2..kMostJoints), `w` sixteenths of a unit either side,
        /// turned to the eye: its picture runs along each piece, mirrored
        /// from one piece to the next. A quad strip: the pieces share their
        /// joints, so there is neither a gap nor an overlap where they meet,
        /// and a joint is sent once. `straight`: the side direction is the
        /// whole strip's, the same at every joint (lightning, whose joints
        /// are only thrown a little off its line); otherwise each joint's is
        /// the mean of its two pieces' (the egon's bow).
        void ribbon(const SpriteRef &ref, int frame, const fx (*p)[3], int n, int w, bool straight)
        {
            int s0, t0, s1, t1;
            cell(ref, frame, s0, t0, s1, t1);
            std::int32_t u[kMostJoints][3];
            if (straight)
            {
                across(p[0], p[n - 1], u[0]);
                for (int j = 1; j < n; ++j)
                    for (int i = 0; i < 3; ++i)
                        u[j][i] = u[0][i];
            }
            else
            {
                std::int32_t piece[kMostJoints - 1][3];
                for (int k = 0; k + 1 < n; ++k)
                    across(p[k], p[k + 1], piece[k]);
                for (int i = 0; i < 3; ++i)
                {
                    u[0][i] = piece[0][i];
                    u[n - 1][i] = piece[n - 2][i];
                    // (Not made a unit again: a little narrower where it
                    // bends, by the cosine of half the bend.)
                    for (int j = 1; j + 1 < n; ++j)
                        u[j][i] = (piece[j - 1][i] + piece[j][i]) >> 1;
                }
            }
            fx depth[kMostJoints];
            for (int j = 0; j < n; ++j)
                depth[j] = depthOf(p[j]);
            int joint = 0;
            bool open = false;
            for (int k = 0; k + 1 < n; ++k)
            {
                const fx da = depth[k], db = depth[k + 1];
#ifdef HLDS_PROFILE
                nearBeamPieces += (da < fxFromInt(8) || db < fxFromInt(8)) ? 1 : 0;
#endif
                if (da < kBeamNearest && db < kBeamNearest)
                {
                    open = false; // (all of it nearer: not drawn)
                    continue;
                }
                fx from[3], to[3];
                if (da < kBeamNearest)
                    nearCut(p[k], p[k + 1], da, db, from);
                if (db < kBeamNearest)
                    nearCut(p[k], p[k + 1], da, db, to);
                if (!open || da < kBeamNearest)
                {
                    GFX_BEGIN = GL_QUAD_STRIP;
                    open = true;
                    joint = 0;
                    ribbonJoint(da < kBeamNearest ? from : p[k], u[k], w, s0, s1, ((joint++ & 1) != 0 ? t1 : t0) << 4);
                }
                ribbonJoint(db < kBeamNearest ? to : p[k + 1], u[k + 1], w, s0, s1, ((joint++ & 1) != 0 ? t1 : t0) << 4);
                open = db >= kBeamNearest;
            }
        }

        /// The bound sprite's frame `frame` as a strip from `a` to `b`, `w`
        /// sixteenths of a unit either side, turned to the eye: its picture
        /// runs along the strip.
        void beam(const SpriteRef &ref, int frame, const fx *a, const fx *b, int w)
        {
            const fx p[2][3] = {{a[0], a[1], a[2]}, {b[0], b[1], b[2]}};
            ribbon(ref, frame, p, 2, w, true);
        }

        /// The most times a map's beam has its picture along it: past that
        /// (800 units and more), the picture is drawn longer.
        constexpr int kMostRepeats = 8;
        /// ... and a twelfth-bit reciprocal of each count, 1 to kMostRepeats.
        constexpr std::int32_t kRepeatShare[kMostRepeats + 1] = {0, 4096, 2048, 1365, 1024, 819, 683, 585, 512};

        /// A map's beam as the game draws one: from `a` to `b`, `w`
        /// sixteenths of a unit either side, turned to the eye, its picture
        /// along it once every hundred units or so (`repeats` times in all,
        /// 1..kMostRepeats), moved on by `phase` (a twelfth-bit fraction of
        /// a picture: where the picture is at `a`). The picture is a cell of
        /// the sprites' sheet, which the hardware cannot repeat: the beam is
        /// cut where each picture ends, a quad from one cut to the next.
        void repeatedBeam(const SpriteRef &ref, int frame, const fx *a, const fx *b, int w, int repeats, int phase)
        {
            int s0, t0, s1, t1;
            cell(ref, frame, s0, t0, s1, t1);
            std::int32_t u[3];
            across(a, b, u);
            const int rows16 = (t1 - t0) << 4;
            const fx d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            // (Where along the beam, as a twelfth-bit fraction of it.)
            auto at = [&](std::int32_t f, fx *out)
            {
                for (int i = 0; i < 3; ++i)
                    out[i] = a[i] + static_cast<fx>((static_cast<std::int64_t>(d[i]) * f) >> 12);
            };
            fx from[3] = {a[0], a[1], a[2]};
            fx depthFrom = depthOf(from);
            // (The first piece starts part of the way into a picture.)
            int rowFrom = (t0 << 4) + ((rows16 * phase) >> 12);
            for (int m = 1; m <= repeats + 1; ++m)
            {
                // The next cut: where the m-th picture ends; past the last,
                // the far end, part of the way into one more.
                std::int32_t f = 4096;
                int rowTo = (t0 << 4) + ((rows16 * phase) >> 12);
                if (m <= repeats)
                {
                    f = (((m << 12) - phase) * kRepeatShare[repeats]) >> 12;
                    f = f > 4096 ? 4096 : f;
                    rowTo = t1 << 4;
                }
                fx to[3];
                at(f, to);
                const fx depthTo = depthOf(to);
                if (rowTo != rowFrom && (depthFrom >= kBeamNearest || depthTo >= kBeamNearest))
                {
                    fx p[3], q[3];
                    if (depthFrom < kBeamNearest)
                        nearCut(from, to, depthFrom, depthTo, p);
                    if (depthTo < kBeamNearest)
                        nearCut(from, to, depthFrom, depthTo, q);
                    GFX_BEGIN = GL_QUAD_STRIP;
                    ribbonJoint(depthFrom < kBeamNearest ? p : from, u, w, s0, s1, rowFrom);
                    ribbonJoint(depthTo < kBeamNearest ? q : to, u, w, s0, s1, rowTo);
                }
                if (f >= 4096)
                    break;
                for (int i = 0; i < 3; ++i)
                    from[i] = to[i];
                depthFrom = depthTo;
                rowFrom = t0 << 4;
            }
        }

        std::uint32_t jitterSeed = 1;
        /// -range..range, a different one each call. (Out of the seed's top
        /// sixteen bits by a multiply, not a remainder: no divide.)
        int jitter(int range)
        {
            jitterSeed = jitterSeed * 1664525u + 1013904223u;
            return static_cast<int>(((jitterSeed >> 16) * static_cast<std::uint32_t>(2 * range + 1)) >> 16) - range;
        }

        /// A strip that is not straight: lightning, in four pieces, each
        /// joint thrown `noise` units off the line, differently every frame.
        void lightning(const SpriteRef &ref, const fx *a, const fx *b, int w, int noise)
        {
            const int frame = ref.frames > 1 ? static_cast<int>(Global::drawClock() / 3 % ref.frames) : 0;
            fx p[5][3];
            for (int joint = 0; joint <= 4; ++joint)
            {
                for (int i = 0; i < 3; ++i)
                {
                    p[joint][i] = a[i] + ((b[i] - a[i]) >> 2) * joint;
                    if (joint != 0 && joint != 4)
                        p[joint][i] += fxFromInt(jitter(noise));
                }
            }
            // (Its end where it was asked for, not where four quarters come to.)
            for (int i = 0; i < 3; ++i)
                p[4][i] = b[i];
            ribbon(ref, frame, p, 5, w, true);
        }

        /// Whether a map's beam of `length` units is thrown about, not
        /// straight: the game throws one by its noise for each 5000 units of
        /// it, so of1a1's wide laser, at 3, by less than half a unit, which
        /// is a straight one here.
        bool beamThrown(const LogicRecord &record, int length)
        {
            return static_cast<int>(record.extra[1] >> 16) * length >= 2500;
        }

        /// Whether a beam `length` units long about `middle` may be in view
        /// with neither of its ends there: one the player looks across.
        HL_COLD_CODE bool middleVisible(const fx *middle, int length)
        {
            const std::int16_t at[3] = {static_cast<std::int16_t>(fxToInt(middle[0])),
                                        static_cast<std::int16_t>(fxToInt(middle[1])),
                                        static_cast<std::int16_t>(fxToInt(middle[2]))};
            return worldDraw.ballVisible(at, length / 2);
        }

        /// The egon's beam's pieces: its core in two, the beam about it in
        /// eight, and the flare.
        constexpr int kEgonPieces = 8;
        constexpr int kEgonQuads = 2 + kEgonPieces + 1;

        /// Whether the map has this common sprite (one cooked before it was
        /// one has not: commonSpritesOf).
        bool commonSpriteHere(CommonSprite which)
        {
            return spriteCache.ref(static_cast<unsigned>(which)) != nullptr;
        }

        /// An even mix of two colours (RGB555), `t` of the second in 4096ths.
        std::uint16_t mixColour(std::uint16_t from, std::uint16_t to, int t)
        {
            std::uint16_t out = 0;
            for (int shift = 0; shift < 15; shift += 5)
            {
                const int a = (from >> shift) & 31, b = (to >> shift) & 31;
                out = static_cast<std::uint16_t>(out | ((a + (((b - a) * t) >> 12)) << shift));
            }
            return out;
        }

        // Sparks (kEffectSparks), as the game's are drawn: each streak a
        // line from where it is along its way (sparkStreak), in the
        // yellow-orange of its sparks (255, 167, 17), fading over its last
        // half second. The DS draws a triangle with two corners the same as
        // a line a pixel wide. A DSi's only (sparksFly makes none on a DS,
        // nor a guest).
        constexpr std::uint16_t kSparkColour = 31 | 20 << 5 | 2 << 10;

        /// Sparks' way (kEffectSparks), worked out when they are first seen:
        /// thrown as the game throws them, falling at half the world's
        /// gravity (MOVETYPE_BOUNCE at a gravity of 0.5, FTENT_SLOWGRAVITY),
        /// to the first wall in their way -- which stops them, where the
        /// game's bounce off it. TE_SPARKS's at up to 300 units a second
        /// across and 200 up or down; a spark_shower's off the floor at 200
        /// to 300, 100 either way across and 200 more up.
        HL_TWL_CODE void sparksWay(Effect &effect)
        {
            std::uint32_t seed = sparkHash(effect.colour ^ 0x5A17u);
            int velocity[3];
            for (int k = 0; k < 3; ++k)
            {
                seed = sparkHash(seed + 0x9E3779B9u);
                if (effect.size == kSparksShower)
                    velocity[k] = k == 2 ? 400 + static_cast<int>(seed % 101u) : static_cast<int>(seed % 201u) - 100;
                else
                    velocity[k] = static_cast<int>(seed % (k == 2 ? 401u : 601u)) - (k == 2 ? 200 : 300);
            }
            const int life = effect.sprite * 100;
            fx end[3];
            for (int k = 0; k < 3; ++k)
                end[k] = effect.a[k] + fxFromInt(velocity[k]) / 1000 * life;
            // (400: half of half the gravity of 800.)
            end[2] -= fxFromInt(400) / 1000 * life / 1000 * life;
            const std::int32_t fraction = traceShot(game.world, effect.a, end).fraction;
            for (int k = 0; k < 3; ++k)
            {
                const fx along = static_cast<fx>((static_cast<std::int64_t>(end[k] - effect.a[k]) * fraction) >> kFractionShift);
                // (A unit short of the wall it meets.)
                effect.b[k] = effect.a[k] + (fraction < kFractionOne && along != 0 ? along - (along > 0 ? kFxOne : -kFxOne) : along);
            }
            effect.size = static_cast<std::int16_t>((static_cast<std::int64_t>(life) * fraction) >> kFractionShift);
        }

        /// Where sparks that left `effect.a` are after `ms`: along to `b`,
        /// where they stopped. (A DSi's only, as all of the sparks: in its
        /// memory, not a DS's.)
        HL_TWL_CODE void sparksAt(const Effect &effect, int ms, fx *at)
        {
            const int travel = effect.size;
            const int along = travel <= 0 || ms >= travel ? 4096 : ms * 4096 / travel;
            for (int k = 0; k < 3; ++k)
                at[k] = effect.a[k] + static_cast<fx>((static_cast<std::int64_t>(effect.b[k] - effect.a[k]) * along) >> 12);
        }

        /// What of each sparks effect (by its place) this pass draws, as
        /// gather() costed it: its bursts (a bit each), how many of each
        /// one's streaks, and the streaks in all -- no more are drawn.
        struct SparkPlan
        {
            std::uint16_t bursts;
            std::uint8_t streaks;
            std::uint8_t count;
        };
        TWL_BSS SparkPlan sparkPlan[kMaxEffects];
        /// About how big sparks are, as the effects' `size` (units): what
        /// they are thinned by under pressure.
        constexpr int kSparksSize = 64;

        /// Plans the sparks `effect` for this pass (sparkPlan): the bursts
        /// in the air, in view and over a pixel on the screen; of each, its
        /// first streaks -- fewer with Decals/debris reduced, as what gives
        /// way steps up (`yield`), and when far off under pressure
        /// (`detail`, WorldDraw::detailRatio). Returns the streaks it will
        /// draw, and `middle`, where its newest burst is, to be sorted by.
        HL_TWL_CODE int sparksPlan(Effect &effect, SparkPlan &plan, int detail, int yield, fx *middle)
        {
            plan = SparkPlan{0, 0, 0};
            if (effect.size < 0)
                sparksWay(effect);
            int streaks = debrisRoom(kSparkStreaks, settings.graphics.debris, true);
            streaks = yieldMarksRoom(streaks > kSparkStreaks ? kSparkStreaks : streaks, yield);
            const int t = effect.wholeMs - effect.leftMs;
            // Far, under pressure: half its streaks past the distance the
            // rest of what is small gives way at (as if kSparksSize across),
            // then a quarter, then one -- from where it is now, so that its
            // bursts keep the same streaks pass to pass.
            if (detail != 0)
            {
                fx now[3];
                sparksAt(effect, t, now);
                const std::int32_t d[3] = {fxToInt(now[0] - camera.pos[0]), fxToInt(now[1] - camera.pos[1]),
                                           fxToInt(now[2] - camera.pos[2])};
                const std::int32_t depth =
                    (d[0] * camera.forward[0] + d[1] * camera.forward[1] + d[2] * camera.forward[2]) >> 12;
                for (std::int32_t past = kSparksSize * detail; streaks > 1 && depth > past; past <<= 1)
                    streaks >>= 1;
            }
            if (streaks < 1)
                return 0;
            plan.streaks = static_cast<std::uint8_t>(streaks);
            int count = 0;
            for (int burst = 0; burst < effect.sprite; ++burst)
            {
                const int age = t - burst * kSparkBurstMs;
                if (age < 0)
                    break;
                if (age >= kSparkStreakMs)
                    continue;
                // Its streaks: within 0.2 of a unit a ms of where it was
                // thrown from, fallen 400 t^2 (t in s), and each up to
                // (10 + age / 25) units long (its fall's speed, and the
                // most across or up, at a twentieth of a second of it).
                fx from[3];
                sparksAt(effect, burst * kSparkBurstMs, from);
                const int longest = 10 + age / 25;
                const int reach = 12 + age / 4;
                fx centre[3] = {from[0], from[1], from[2] - fxFromInt(400) / 1000 * age / 1000 * age};
                const std::int16_t c16[3] = {static_cast<std::int16_t>(fxToInt(centre[0])),
                                             static_cast<std::int16_t>(fxToInt(centre[1])),
                                             static_cast<std::int16_t>(fxToInt(centre[2]))};
                if (!worldDraw.ballVisible(c16, reach))
                    continue;
                // (How far in front: its nearest streak, for the pixel.)
                const std::int32_t d[3] = {fxToInt(centre[0] - camera.pos[0]), fxToInt(centre[1] - camera.pos[1]),
                                           fxToInt(centre[2] - camera.pos[2])};
                const std::int32_t depth =
                    (d[0] * camera.forward[0] + d[1] * camera.forward[1] + d[2] * camera.forward[2]) >> 12;
                // Under a pixel: its longest streak at its nearest (a unit
                // is 127 pixels over its distance). Not while zoomed.
                if (!camera.zoomed && depth - reach > longest * 127)
                    continue;
                int alive = 0;
                for (int k = 0; k < streaks; ++k)
                {
                    std::uint32_t h;
                    alive += sparkStreakAlpha(effect.colour, burst, k, age, h) > 0 ? 1 : 0;
                }
                if (alive == 0)
                    continue;
                plan.bursts = static_cast<std::uint16_t>(plan.bursts | (1u << burst));
                count += alive;
                for (int i = 0; i < 3; ++i)
                    middle[i] = from[i];
            }
            plan.count = static_cast<std::uint8_t>(count);
            return count;
        }

        HL_TWL_CODE void sparks(const Effect &effect, const SparkPlan &plan)
        {
            const int t = effect.wholeMs - effect.leftMs;
            int left = plan.count;
            GFX_TEX_FORMAT = 0;
            for (int burst = 0; burst < effect.sprite && left > 0; ++burst)
            {
                if (!(plan.bursts & (1u << burst)))
                    continue;
                const int age = t - burst * kSparkBurstMs;
                fx from[3];
                sparksAt(effect, burst * kSparkBurstMs, from);
                for (int k = 0; k < plan.streaks && left > 0; ++k)
                {
                    fx at[3], end[3];
                    const int alpha = sparkStreak(effect.colour, burst, k, age, from, at, end);
                    if (alpha < 1)
                        continue;
                    --left;
                    look(alpha, freshId(), kSparkColour);
                    GFX_BEGIN = GL_TRIANGLES;
                    corner(at);
                    corner(end);
                    corner(end);
                }
            }
        }

        /// How many grains of the grit `effect` (kEffectGrit) this pass
        /// draws: the game's count for how far it is seen from, but no more
        /// than this console has room for (8 on a DS, 20 on a DSi) -- fewer
        /// with Decals/debris reduced, and as what gives way steps up
        /// (`yield`).
        HL_COLD_CODE int gritShown(const Effect &effect, int yield)
        {
            const bool dsi = isDSiMode();
            const int room = yieldMarksRoom(debrisRoom(dsi ? 20 : 8, settings.graphics.debris, dsi), yield);
            return gritCount(fxToInt(depthOf(effect.a)), room);
        }

        /// The grit (kEffectGrit): each grain a dark square turned to the
        /// eye, about a unit across and more far off (the game's particles
        /// are drawn bigger with distance: 1 + 0.004 of it), solid.
        /// (Seldom more than a few dozen squares a pass: in Thumb, small.)
        [[gnu::noinline]] HL_COLD_CODE void grit(const Effect &effect)
        {
            const int count = gritShown(effect, worldDraw.yieldLevel());
            if (count <= 0)
                return;
            const int ms = effect.wholeMs - effect.leftMs;
            const int depth = fxToInt(depthOf(effect.a));
            // (Half its width, Q12: 0.6 of a unit, and 0.0024 of its depth.)
            const std::int32_t half = 2458 + (depth > 20 ? depth * 10 : 200);
            std::int32_t u[3], v[3];
            for (int i = 0; i < 3; ++i)
            {
                u[i] = (camera.right[i] * half) >> 12;
                v[i] = (camera.up[i] * half) >> 12;
            }
            GFX_TEX_FORMAT = 0;
            look(31, 0, 0);
            for (int k = 0; k < count; ++k)
            {
                fx c[3];
                GFX_COLOR = clipSafe(gritGrain(effect.colour, k, ms, effect.a, c));
                GFX_BEGIN = GL_QUADS;
                const fx p[4][3] = {{c[0] - u[0] - v[0], c[1] - u[1] - v[1], c[2] - u[2] - v[2]},
                                    {c[0] + u[0] - v[0], c[1] + u[1] - v[1], c[2] + u[2] - v[2]},
                                    {c[0] + u[0] + v[0], c[1] + u[1] + v[1], c[2] + u[2] + v[2]},
                                    {c[0] - u[0] + v[0], c[1] - u[1] + v[1], c[2] - u[2] + v[2]}};
                for (const fx *point : p)
                    corner(point);
            }
        }

        /// An egon's beam (kEffectEgon), as the game's is drawn: a bright
        /// core out of the gun, strongest near it; a thinner beam about it
        /// that bows out to one side and the other as it turns about the
        /// line; a flare where it lands -- all of it pulsing, violet to
        /// blue. Whole while it fires; gone over kEgonLingerMs once not.
        void egon(const Effect &effect)
        {
            // (Its last 40 ms fading: about leftMs * 31 / 40.)
            const int fade = effect.leftMs >= 40 ? 31 : ((effect.leftMs > 0 ? effect.leftMs : 0) * 31 * 25) >> 10;
            fx a[3] = {effect.a[0], effect.a[1], effect.a[2]};
            // (This console's own: out of the end of the gun in hand.)
            if (effect.size == kEgonMine)
                modelDraw.heldMuzzle(0, a);
            const fx *b = effect.b;
            const fx d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            const std::uint32_t clock = Global::drawClock();
            // It comes up to its whole width over its first third of a second.
            const int fired = effect.sprite;
            const int ramp = fired >= 320 ? 4096 : 2048 + fired * 6;
            fx pulseSin, pulseCos;
            fxSinCos(static_cast<std::uint16_t>(clock * 2400), pulseSin, pulseCos);
            (void)pulseCos;
            const int pulse = (pulseSin + 4096) >> 1; // 0..4096
            const bool own = commonSpriteHere(CommonSprite::EgonBeam);
            const CommonSprite beamSprite = own ? CommonSprite::EgonBeam : CommonSprite::Beam;

            // The core: the nearer quarter bright, the rest fainter.
            const std::uint16_t core = mixColour(RGB15(27, 23, 31), RGB15(31, 30, 31), pulse);
            const fx quarter[3] = {a[0] + (d[0] >> 2), a[1] + (d[1] >> 2), a[2] + (d[2] >> 2)};
            const int coreWidth = (76 * ramp) >> 12;
            if (const SpriteRef *ref = sprite(beamSprite, (28 * fade) >> 5, core))
                beam(*ref, 0, a, quarter, coreWidth);
            if (const SpriteRef *ref = sprite(beamSprite, (13 * fade) >> 5, core))
                beam(*ref, 0, quarter, b, (coreWidth * 3) >> 2);

            // The beam about it: a bow across the line (sin of how far along
            // it is), as wide as a fifth of the beam's length up to 40 units,
            // swung one way and the other as it turns, with a smaller ripple
            // running along it.
            const fx length = fxLength(d);
            fx bow = (length * 13) >> 6;
            if (bow > fxFromInt(40))
                bow = fxFromInt(40);
            bow = static_cast<fx>((static_cast<std::int64_t>(bow) * ramp) >> 12);
            fx swingSin, swingCos;
            fxSinCos(static_cast<std::uint16_t>(clock * 1700), swingSin, swingCos);
            (void)swingSin;
            const fx sway = fxMul(bow, swingCos);
            const fx ripple = bow / 4;
            std::int32_t u[3];
            across(a, b, u);
            static constexpr std::int32_t kBow[kEgonPieces + 1] = {0, 1567, 2896, 3784, 4096, 3784, 2896, 1567, 0};
            const std::uint16_t outer = mixColour(RGB15(20, 8, 31), RGB15(10, 20, 31), pulse);
            const SpriteRef *ref = sprite(beamSprite, (24 * fade) >> 5, outer);
            if (ref != nullptr)
            {
                // (Under the next number: blended over the core, not cut by it.)
                look((24 * fade) >> 5, nextId(currentId), outer);
                extraIds = 1;
                fx joints[kEgonPieces + 1][3];
                for (int i = 0; i < 3; ++i)
                    joints[0][i] = a[i];
                for (int k = 1; k <= kEgonPieces; ++k)
                {
                    fx wave, unused;
                    fxSinCos(static_cast<std::uint16_t>(k * 8192 + clock * 2900), wave, unused);
                    (void)unused;
                    const fx off = fxMul(sway, kBow[k]) + fxMul(fxMul(ripple, wave), kBow[k]);
                    for (int i = 0; i < 3; ++i)
                        joints[k][i] = a[i] + static_cast<fx>((static_cast<std::int64_t>(d[i]) * k) >> 3) +
                                       static_cast<fx>((static_cast<std::int64_t>(u[i]) * off) >> 12);
                }
                ribbon(*ref, 0, joints, kEgonPieces + 1, 14, false);
            }

            // The flare where it lands.
            const bool flare = commonSpriteHere(CommonSprite::EgonFlare);
            if (const SpriteRef *spark = sprite(flare ? CommonSprite::EgonFlare : CommonSprite::Glow, (31 * fade) >> 5,
                                                flare ? 0x7FFF : RGB15(16, 24, 31)))
            {
                const int half = ((18 + ((pulse * 5) >> 12)) * ramp) >> 12;
                const int frame = spark->frames > 1 ? static_cast<int>(clock / 3 % spark->frames) : 0;
                picture(*spark, frame, b, camera.right, camera.up, half, half);
            }
        }

        // ------------------------------------------------------------ marks

        /// A mark's shape, made once and kept (EffectDraw::drawDecals): its
        /// corners in quarter units, as the level's vertices are sent (from
        /// its brush's place, for one on a brush), the leaf it is in, and
        /// what it was made from -- a mark moved (decalAdd moves one of its
        /// family to where the next lands) is made again. All zero is "not
        /// made": the DSi's half lies in memory a DS does not have, which
        /// nothing may write at start.
        struct MarkShape
        {
            std::int16_t at[3];      ///< quarter units: where it was made at
            std::int16_t brush;      ///< ... on which (its brush + 1; 0 the world)
            std::uint8_t half;       ///< 0: not made
            std::uint8_t picture, turn;
            std::uint8_t id;         ///< its polygon ID
            std::int16_t leaf;       ///< a world mark's leaf + 1 (0: look each pass)
            std::int16_t corner[4][3];
            bool flip;               ///< its picture's rows the other way (its wall's texture is)
        };
        /// The DS's 32 marks in main memory; the DSi's other 32 in its own.
        constexpr int kShapesMain = 32;
        MarkShape shapesMain[kShapesMain];
        TWL_BSS MarkShape shapesTwl[kMaxDecals - kShapesMain];

        MarkShape *shapeOf(int slot)
        {
            if (slot < kShapesMain)
                return &shapesMain[slot];
            return isDSiMode() ? &shapesTwl[slot - kShapesMain] : nullptr;
        }

        bool shapeIs(const MarkShape &shape, const Decal &decal)
        {
            return shape.half == decal.half && shape.picture == decal.picture && shape.turn == decal.turn &&
                   shape.brush == decal.brush + 1 && shape.at[0] == static_cast<std::int16_t>(decal.at[0] >> 10) &&
                   shape.at[1] == static_cast<std::int16_t>(decal.at[1] >> 10) &&
                   shape.at[2] == static_cast<std::int16_t>(decal.at[2] >> 10);
        }

        /// A polygon ID for the mark in `slot` that none of the marks it
        /// overlaps has (of those whose shapes are made): on the same thing,
        /// facing about the same way, their middles nearer than their sizes
        /// together. (Five to choose from: more than five one on another,
        /// and two of them share one.)
        std::uint8_t shapeId(const ActorWorld &a, int slot)
        {
            const Decal &decal = a.decals[slot];
            unsigned used = 0;
            for (int j = 0; j < kMaxDecals; ++j)
            {
                const Decal &other = a.decals[j];
                const MarkShape *its = j != slot && other.active ? shapeOf(j) : nullptr;
                if (its == nullptr || its->half == 0 || other.brush != decal.brush)
                    continue;
                const std::int64_t facing = static_cast<std::int64_t>(other.normal[0]) * decal.normal[0] +
                                            static_cast<std::int64_t>(other.normal[1]) * decal.normal[1] +
                                            static_cast<std::int64_t>(other.normal[2]) * decal.normal[2];
                if (facing < (static_cast<std::int64_t>(kFxOne) * kFxOne * 9) / 10)
                    continue;
                const std::int32_t reach = decal.half + other.half;
                bool apart = false;
                for (int k = 0; k < 3 && !apart; ++k)
                {
                    const std::int32_t gap = fxToInt(other.at[k] - decal.at[k]);
                    apart = gap > reach || gap < -reach;
                }
                if (!apart)
                    used |= 1u << (its->id - kIdMarksFirst);
            }
            for (int id = 0; id < kIdMarksCount; ++id)
            {
                if (!(used & (1u << id)))
                    return static_cast<std::uint8_t>(kIdMarksFirst + id);
            }
            return static_cast<std::uint8_t>(kIdMarksFirst + slot % kIdMarksCount);
        }

        /// Make `decal`'s shape (a sign: of `sign`, its sprite). False if it
        /// has none (a normal that is no direction).
        bool shapeMake(MarkShape &shape, const ActorWorld &a, int slot, const SpriteRef *sign)
        {
            const Decal &decal = a.decals[slot];
            shape.half = 0;
            shape.flip = false;
            const fx *n = decal.normal;
            std::int32_t u[3], v[3];
            int halfU = decal.half, halfV = decal.half;
            if (sign != nullptr)
            {
                // Upright on a wall, as the game puts one: its "up" the
                // world's, its "right" the viewer's right as they face it.
                // (On a floor or a ceiling, its top towards the world's X.)
                const bool wall = n[2] < kFxOne * 7 / 10 && n[2] > -kFxOne * 7 / 10;
                const fx up[3] = {0, 0, kFxOne};
                const fx along[3] = {kFxOne, 0, 0};
                const fx *ref = wall ? up : along;
                // right = ref x n (a wall), up = n x right.
                fx right[3] = {(ref[1] * n[2] - ref[2] * n[1]) >> 12, (ref[2] * n[0] - ref[0] * n[2]) >> 12,
                               (ref[0] * n[1] - ref[1] * n[0]) >> 12};
                const fx length = fxLength(right);
                if (length < 64)
                    return false;
                for (int i = 0; i < 3; ++i)
                    u[i] = static_cast<fx>((static_cast<std::int64_t>(right[i]) << 12) / length);
                // ... then turned on the wall, as the wall's texture lies
                // there in the game (kSignTurnMask: sixty-fourths of a turn,
                // from that right towards that up).
                if (const int steps = decal.turn & kSignTurnMask; steps != 0)
                {
                    fx sine, cosine;
                    fxSinCos(static_cast<std::uint16_t>(steps << 10), sine, cosine);
                    const std::int32_t up[3] = {(n[1] * u[2] - n[2] * u[1]) >> 12, (n[2] * u[0] - n[0] * u[2]) >> 12,
                                                (n[0] * u[1] - n[1] * u[0]) >> 12};
                    for (int i = 0; i < 3; ++i)
                        u[i] = (u[i] * cosine + up[i] * sine) >> 12;
                }
                halfU = (sign->worldWidth + 1) / 2;
                halfV = (sign->worldHeight + 1) / 2;
            }
            else
            {
                // Along its wall's texture, as the engine lays a decal (its
                // right the texture's s: MarkAxis.cpp); else two directions
                // across the wall (as markOn looks for its corners).
                const std::int16_t centre[3] = {static_cast<std::int16_t>(fxToInt(decal.at[0] + n[0] * 2)),
                                                static_cast<std::int16_t>(fxToInt(decal.at[1] + n[1] * 2)),
                                                static_cast<std::int16_t>(fxToInt(decal.at[2] + n[2] * 2))};
                bool mirror = false;
                fx across[3];
                if (markTextureAxis(decal, decal.brush < 0 ? worldDraw.leafAt(centre) : -1, across, mirror))
                    shape.flip = mirror;
                else if (!markAcross(n, across))
                    return false;
                for (int i = 0; i < 3; ++i)
                    u[i] = across[i];
            }
            v[0] = (n[1] * u[2] - n[2] * u[1]) >> 12;
            v[1] = (n[2] * u[0] - n[0] * u[2]) >> 12;
            v[2] = (n[0] * u[1] - n[1] * u[0]) >> 12;
            const int sides[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
            for (int k = 0; k < 4; ++k)
            {
                for (int i = 0; i < 3; ++i)
                    shape.corner[k][i] = static_cast<std::int16_t>(
                        (decal.at[i] + u[i] * halfU * sides[k][0] + v[i] * halfV * sides[k][1]) >> 10);
            }
            // (Where it is, a little off its wall: the leaf of a mark that
            // stays where it is never changes.)
            shape.leaf = 0;
            if (decal.brush < 0)
            {
                const std::int16_t centre[3] = {static_cast<std::int16_t>(fxToInt(decal.at[0] + n[0] * 2)),
                                                static_cast<std::int16_t>(fxToInt(decal.at[1] + n[1] * 2)),
                                                static_cast<std::int16_t>(fxToInt(decal.at[2] + n[2] * 2))};
                shape.leaf = static_cast<std::int16_t>(worldDraw.leafAt(centre) + 1);
            }
            for (int i = 0; i < 3; ++i)
                shape.at[i] = static_cast<std::int16_t>(decal.at[i] >> 10);
            shape.brush = static_cast<std::int16_t>(decal.brush + 1);
            shape.picture = decal.picture;
            shape.turn = decal.turn;
            shape.half = decal.half;
            shape.id = shapeId(a, slot);
            return true;
        }

        /// A map's mark's pieces (its record's list, as the converter cut
        /// it to the faces under it: HlLevel.hpp's MarkPiecesHead); null for
        /// one in one square.
        const std::uint8_t *markPiecesOf(const LogicWorld &logic, const ActorWorld &a, int slot)
        {
            if (!(a.decals[slot].turn & kDecalTheMaps) || logic.aux == nullptr)
                return nullptr;
            const int index = a.decalRecord[slot] - 1;
            if (index < 0 || index >= logic.recordCount)
                return nullptr;
            const LogicRecord &record = logic.records[index];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::Mark) || !(record.extra[3] & kMarkPieces) ||
                record.auxCount == 0)
                return nullptr;
            return reinterpret_cast<const std::uint8_t *>(logic.aux + record.firstAux);
        }

        /// Draw a mark's pieces: from `base` (its place, quarter units), its
        /// picture from texel (s0, t0) to (s1, t1). Each piece facing the
        /// eye, pulled towards it as its own wall is met (`cosine`, the
        /// mark's, for those on its wall) under `steep`, with the depth test
        /// the same as the mark's otherwise (drawDecals). The polygon format is set
        /// here, as each piece's pull asks.
        [[gnu::noinline]] void drawPieces(const std::uint8_t *bytes, const std::int32_t *base, const std::int32_t *eye,
                                          const std::int32_t *toEye, std::int32_t distance, int cosine,
                                          const fx *normal, int steep, int alpha, int id, int polyMode,
                                          int s0, int t0, int s1, int t1)
        {
            const auto &head = *reinterpret_cast<const MarkPiecesHead *>(bytes);
            const int shift = (head.flags & kMarkCoarse) ? 2 : 1;
            // (Texel sixteenths per 255th of the picture, times 2^16.)
            const std::int32_t across = (s1 - s0) * 16 * 257, down = (t1 - t0) * 16 * 257;
            int lastPull = -1;
            const std::uint8_t *at = bytes + sizeof(MarkPiecesHead);
            for (int piece = 0; piece < head.pieces; ++piece)
            {
                const auto &one = *reinterpret_cast<const MarkPieceHead *>(at);
                const auto *corners = reinterpret_cast<const MarkCorner *>(at + sizeof(MarkPieceHead));
                const int count = one.corners;
                at += sizeof(MarkPieceHead) + count * sizeof(MarkCorner);
                const std::int32_t facing =
                    toEye[0] * one.normal[0] + toEye[1] * one.normal[1] + toEye[2] * one.normal[2];
                if (facing <= 0)
                    continue;
                // (On the mark's own wall: its look; round a corner, this
                // wall's -- Q7 to 4096ths.)
                const std::int32_t along = (one.normal[0] * normal[0] + one.normal[1] * normal[1] +
                                            one.normal[2] * normal[2]) >> 7;
                int look = cosine;
                if (along < 4000)
                {
                    look = distance > 0 ? static_cast<int>(facing * 32 / distance) : 4096;
                    look = look > 4096 ? 4096 : look;
                }
                const int pull = look < steep ? markPull(look) : 0;
                if (pull != lastPull)
                {
                    NEA_PolyFormat(alpha, id, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE,
                                   static_cast<NEA_OtherFormatEnum>(polyMode | (pull == 0 ? NEA_DEPTH_TEST_EQUAL : 0)));
                    lastPull = pull;
                }
                // Quads about its first corner, and a triangle if one is
                // left over: corners 0, k, k + 1 (and k + 2).
                for (int k = 1; k + 1 < count; k += 2)
                {
                    const int sides = k + 2 < count ? 4 : 3;
                    GFX_BEGIN = sides == 4 ? GL_QUADS : GL_TRIANGLES;
                    for (int j = 0; j < sides; ++j)
                    {
                        const MarkCorner &c = corners[j == 0 ? 0 : k + j - 1];
                        std::int32_t q[3];
                        for (int i = 0; i < 3; ++i)
                        {
                            q[i] = base[i] + (static_cast<std::int32_t>(c.at[i]) << shift);
                            if (pull != 0)
                                q[i] = eye[i] + (((q[i] - eye[i]) * (4096 - pull)) >> 12);
                        }
                        GFX_TEX_COORD =
                            TEXTURE_PACK((s0 << 4) + ((c.u * across) >> 16), (t0 << 4) + ((c.v * down) >> 16));
                        GFX_VERTEX16 = ((static_cast<std::uint32_t>(q[1]) & 0xFFFF) << 16) |
                                       (static_cast<std::uint32_t>(q[0]) & 0xFFFF);
                        GFX_VERTEX16 = static_cast<std::uint32_t>(q[2]) & 0xFFFF;
                    }
                }
            }
        }
    } // namespace

    void EffectDraw::glow(const fx *at, int alpha, std::uint16_t colour, int half)
    {
        if (glowCount_ >= kMaxGlows || alpha < 1)
            return;
        Glow &g = glows_[glowCount_++];
        for (int k = 0; k < 3; ++k)
            g.at[k] = at[k];
        g.colour = colour;
        g.alpha = static_cast<std::uint8_t>(alpha > 31 ? 31 : alpha);
        g.half = static_cast<std::uint8_t>(half);
    }

    // Everything here is see-through, and what is see-through has to be
    // drawn far to near to look right -- with the glass, which is the
    // brushes' (WorldDraw). So it is done in two steps. gather(), once the
    // parts of the map in view are known and before the world is chosen,
    // lists what there is to draw, farthest first, and says what it will
    // cost: the world gives up that room. Then WorldDraw draws its glass and
    // these in one order, asking for each of these by its place in the list.

    void EffectDraw::gather(int &polygons, int &vertices)
    {
        count_ = 0;
        refused_ = 0;
        if (player.noclip)
            return;
        // The glows the models will ask for once this is costed (a turret's
        // eye; begin()): as many as the pass before had.
        polygons += lateGlows_;
        vertices += lateGlows_ * 4;
        // The glows the 2D engine shows (or knows are hidden) first: those
        // are not the 3D picture's.
        glowLayer.choose();
        aimMarks.choose();
        const ActorWorld &a = game.actors;
        const LogicWorld &logic = game.logic;
        const int detail = worldDraw.detailRatio();
        // `size` is about how big it is (units): under pressure what is
        // small and far is left out, as with everything else.
        // `quads`: its polygons, of `corners` corners each.
        auto add = [&](std::uint8_t type, int index, const fx *at, int size, int quads, int corners = 4)
        {
            const std::int32_t d[3] = {fxToInt(at[0] - camera.pos[0]), fxToInt(at[1] - camera.pos[1]),
                                       fxToInt(at[2] - camera.pos[2])};
            if (detail != 0)
            {
                const std::int32_t depth =
                    (d[0] * camera.forward[0] + d[1] * camera.forward[1] + d[2] * camera.forward[2]) >> 12;
                if (depth > size * detail)
                    return;
            }
            if (count_ == kMaxItems)
            {
                ++refused_;
                return;
            }
            // (The same measure the glass is sorted by.)
            const std::int32_t distance = (d[0] >> 1) * (d[0] >> 1) + (d[1] >> 1) * (d[1] >> 1) + (d[2] >> 1) * (d[2] >> 1);
            int slot = count_++;
            while (slot > 0 && items_[slot - 1].distance < distance)
            {
                items_[slot] = items_[slot - 1];
                --slot;
            }
            items_[slot] = Item{distance, static_cast<std::uint16_t>(index), type};
            polygons += quads;
            vertices += quads * corners;
        };
        // Blood, a gun's flash, a burst: what tells the player what is
        // happening to whom comes first (the list has a limit, and what
        // misses it is the map's decoration, not these), and is not left out
        // for being small and far. Only what is in view, though.
        for (int n = 0; n < kMaxEffects; ++n)
        {
            const Effect &effect = a.effects[n];
            if (effect.kind == 0 || effect.wholeMs <= 0 || (effect.kind == kEffectGlow && glowLayer.takenEffect(n)))
                continue;
#if HLDS_WITH(OPFOR)
            const bool line = effect.kind == kEffectBolt || effect.kind == kEffectTracer || effect.kind == kEffectEgon ||
                              effect.kind == kEffectTongue;
#else
            const bool line = effect.kind == kEffectBolt || effect.kind == kEffectTracer || effect.kind == kEffectEgon;
#endif
            const bool smoke = effect.kind == kEffectSmoke;
            // (Smoke is not seen while it waits; then it is about the middle
            // of its rise, its tenths a little under half its height.)
            if (smoke && effect.wholeMs - effect.leftMs < effect.sprite)
                continue;
            const bool span = line || smoke;
            fx middle[3] = {span ? (effect.a[0] + effect.b[0]) / 2 : effect.a[0],
                            span ? (effect.a[1] + effect.b[1]) / 2 : effect.a[1],
                            span ? (effect.a[2] + effect.b[2]) / 2 : effect.a[2]};
            // (Sparks: only the streaks of their bursts in view and over a
            // pixel, as many as there is room for -- sparksPlan -- and
            // nothing when there are none. Each costs a triangle. One add for
            // them and the rest: it is long, and each call a copy of it.)
            int quads = 0, corners = 4;
            if (effect.kind == kEffectGrit)
            {
                // (Grit: a square a grain, as many as gritShown says, when
                // where it flies is in view.)
                const std::int16_t a16[3] = {static_cast<std::int16_t>(fxToInt(effect.a[0])),
                                             static_cast<std::int16_t>(fxToInt(effect.a[1])),
                                             static_cast<std::int16_t>(fxToInt(effect.a[2]))};
                if (!worldDraw.ballVisible(a16, 48))
                    continue;
                quads = gritShown(effect, worldDraw.yieldLevel());
                if (quads <= 0)
                    continue;
            }
            else if (effect.kind == kEffectSparks)
            {
                quads = isDSiMode() ? sparksPlan(game.actors.effects[n], sparkPlan[n], detail, worldDraw.yieldLevel(),
                                                 middle)
                                    : 0;
                if (quads <= 0)
                    continue;
                corners = 3;
            }
            else
            {
                const fx *const ball = line ? effect.a : middle;
                const std::int16_t a16[3] = {static_cast<std::int16_t>(fxToInt(ball[0])),
                                             static_cast<std::int16_t>(fxToInt(ball[1])),
                                             static_cast<std::int16_t>(fxToInt(ball[2]))};
                const int reach = smoke ? effect.size * 3 + fxToInt(effect.b[2] - effect.a[2]) / 2
                                        : (effect.size > 16 ? effect.size : 16);
                if (line)
                {
                    const std::int16_t b16[3] = {static_cast<std::int16_t>(fxToInt(effect.b[0])),
                                                 static_cast<std::int16_t>(fxToInt(effect.b[1])),
                                                 static_cast<std::int16_t>(fxToInt(effect.b[2]))};
                    if (!worldDraw.ballVisible(a16, 32) && !worldDraw.ballVisible(b16, 32))
                        continue;
                }
                else if (!worldDraw.ballVisible(a16, reach))
                {
                    continue;
                }
                quads = effect.kind == kEffectBolt   ? 4
                        : effect.kind == kEffectEgon ? kEgonQuads
                        : smoke                      ? 2
                                                     : 1;
            }
            add(kEffect, n, middle, 1 << 14, quads, corners);
        }
        const RecordList drawn = recordsOf(logic, kWalkDrawn);
        for (int k = 0; k < drawn.count; ++k)
        {
            const int i = drawn[k];
            const LogicRecord &record = logic.records[i];
            const bool train = record.kind == static_cast<std::uint8_t>(LogicKind::SpriteTrain);
            if ((record.kind != static_cast<std::uint8_t>(LogicKind::Sprite) &&
                 record.kind != static_cast<std::uint8_t>(LogicKind::Beam) && !train) ||
                !effectSeen(record, logic.states[i]))
                continue;
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Sprite) || train)
            {
#ifndef HLDS_CHILD
                // (Before all else: a map that says so has hundreds.)
                if (record.extra[3] >> 16 != 0)
                {
                    const std::int32_t d[3] = {fxToInt(record.move[0] - camera.pos[0]),
                                               fxToInt(record.move[1] - camera.pos[1]),
                                               fxToInt(record.move[2] - camera.pos[2])};
                    if (spriteTooFar(record, d))
                        continue;
                }
#endif
                const SpriteRef *known = spriteCache.ref(record.extra[0]);
                if (known == nullptr || glowLayer.taken(i))
                    continue;
                // (A sprite train's where its state says: HlOpfor.hpp.)
                fx where[3] = {record.move[0], record.move[1], record.move[2]};
                if (train)
                    spriteTrainAt(logic.states[i], where);
                const std::int16_t at[3] = {static_cast<std::int16_t>(fxToInt(where[0])),
                                            static_cast<std::int16_t>(fxToInt(where[1])),
                                            static_cast<std::int16_t>(fxToInt(where[2]))};
                const int scale = static_cast<int>(record.extra[2] >> 24); // Q4
                const int half = (known->worldWidth > known->worldHeight ? known->worldWidth : known->worldHeight) *
                                 scale / 32;
                if (worldDraw.ballVisible(at, half))
                    add(kRecord, i, where, half, 1);
            }
            else
            {
                fx from[3], to[3];
                beamEnds(logic, i, from, to);
                const std::int16_t a16[3] = {static_cast<std::int16_t>(fxToInt(from[0])),
                                             static_cast<std::int16_t>(fxToInt(from[1])),
                                             static_cast<std::int16_t>(fxToInt(from[2]))};
                const std::int16_t b16[3] = {static_cast<std::int16_t>(fxToInt(to[0])),
                                             static_cast<std::int16_t>(fxToInt(to[1])),
                                             static_cast<std::int16_t>(fxToInt(to[2]))};
                const fx middle[3] = {(from[0] + to[0]) / 2, (from[1] + to[1]) / 2, (from[2] + to[2]) / 2};
                const fx span[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
                const int length = fxToInt(fxLength(span));
                if (!worldDraw.ballVisible(a16, 32) && !worldDraw.ballVisible(b16, 32) && !middleVisible(middle, length))
                    continue;
                // (A straight one: a quad for each picture along it, and
                // one more where they are cut part of the way: drawRecord.)
                int pieces = (length + 50) / 100;
                pieces = (pieces < 1 ? 1 : (pieces > kMostRepeats ? kMostRepeats : pieces)) + 1;
                add(kRecord, i, middle, length / 2 + 8,
                    (record.maxs[1] & kBeamRing) ? 12 : (beamThrown(record, length) ? 4 : pieces));
            }
        }
        for (int n = 0; n < kMaxProjectiles; ++n)
        {
            if (!a.shots[n].active)
                continue;
            const std::int16_t at[3] = {static_cast<std::int16_t>(fxToInt(a.shots[n].pos[0])),
                                        static_cast<std::int16_t>(fxToInt(a.shots[n].pos[1])),
                                        static_cast<std::int16_t>(fxToInt(a.shots[n].pos[2]))};
#if HLDS_WITH(OPFOR)
            // (A shock roach's bolt: its glow and two beams. A spore, a pit
            // drone's spike in flight, a voltigore's bolt: two.)
            // (A cloud of the gene worm's spit: one, and big.)
            if (worldDraw.ballVisible(at, 16))
                add(kShot, n, a.shots[n].pos,
                    a.shots[n].kind == kShotGeneWormSpit ? 48 : (a.shots[n].kind == kShotGeneWormPortal ? 120 : 8),
                    a.shots[n].kind == kShotShockBeam
                        ? 6
                        : (a.shots[n].kind == kShotSpore || a.shots[n].kind == kShotSporeRocket ||
                                   a.shots[n].kind == kShotSporeThrown || a.shots[n].kind == kShotSporePlant ||
                                   a.shots[n].kind == kShotVoltigoreBolt ||
                                   (a.shots[n].kind == kShotPitSpike && !(a.shots[n].sprite & kSpikeStuck))
                               ? 2
                               : 1));
#elif HLDS_WITH(HUNGER)
            // (They Hunger's flame: its sprite, 48 by 80.)
            if (worldDraw.ballVisible(at, a.shots[n].kind == kShotFlame ? 40 : 16))
                add(kShot, n, a.shots[n].pos, a.shots[n].kind == kShotFlame ? 40 : 8, 1);
#else
            if (worldDraw.ballVisible(at, 16))
                add(kShot, n, a.shots[n].pos, 8, 1);
#endif
        }
        // The beams of the tripmines that are armed.
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &mine = a.states[i];
            if (!mine.active || !isMine(mine.kind) || mine.ai != kMineArmed)
                continue;
            const std::int16_t a16[3] = {static_cast<std::int16_t>(fxToInt(mine.pos[0])),
                                         static_cast<std::int16_t>(fxToInt(mine.pos[1])),
                                         static_cast<std::int16_t>(fxToInt(mine.pos[2]))};
            const std::int16_t b16[3] = {static_cast<std::int16_t>(fxToInt(mine.goal[0])),
                                         static_cast<std::int16_t>(fxToInt(mine.goal[1])),
                                         static_cast<std::int16_t>(fxToInt(mine.goal[2]))};
            if (!worldDraw.ballVisible(a16, 32) && !worldDraw.ballVisible(b16, 32))
                continue;
            const fx middle[3] = {(mine.pos[0] + mine.goal[0]) / 2, (mine.pos[1] + mine.goal[1]) / 2,
                                  (mine.pos[2] + mine.goal[2]) / 2};
            const fx span[3] = {mine.goal[0] - mine.pos[0], mine.goal[1] - mine.pos[1], mine.goal[2] - mine.pos[2]};
            add(kMine, i, middle, fxToInt(fxLength(span)) / 2 + 8, 1);
        }
    }

    HL_ITCM int EffectDraw::nearPieces() const
    {
        return nearBeamPieces;
    }

    int EffectDraw::begin()
    {
        if (player.noclip)
        {
            glowCount_ = 0;
            count_ = 0;
            return 0;
        }
        lateGlows_ = glowCount_;
        nearBeamPieces = 0;
        // What the models drawn since gather() said glows (a turret's eye)
        // joins the list, each in its place.
        for (int n = 0; n < glowCount_ && count_ < kMaxItems; ++n)
        {
            const Glow &g = glows_[n];
            const std::int32_t d[3] = {fxToInt(g.at[0] - camera.pos[0]), fxToInt(g.at[1] - camera.pos[1]),
                                       fxToInt(g.at[2] - camera.pos[2])};
            const std::int32_t distance = (d[0] >> 1) * (d[0] >> 1) + (d[1] >> 1) * (d[1] >> 1) + (d[2] >> 1) * (d[2] >> 1);
            int slot = count_++;
            while (slot > 0 && items_[slot - 1].distance < distance)
            {
                items_[slot] = items_[slot - 1];
                --slot;
            }
            items_[slot] = Item{distance, static_cast<std::uint16_t>(n), kGlow};
        }
        jitterSeed = Global::drawClock() * 2654435761u + 1;
        return count_;
    }

    int EffectDraw::drawItem(int n, int id)
    {
        // (Whatever was drawn before -- a pane of glass, as like as not --
        // may have left the hardware set for itself.)
        camera.apply();
        currentId = id;
        extraIds = 0;
        const Item &item = items_[n];
        switch (item.type)
        {
        case kRecord: drawRecord(item.index); break;
        case kShot:   drawShot(item.index); break;
        case kEffect: drawEffect(item.index); break;
        case kMine:   drawMine(item.index); break;
        default:      drawGlow(item.index); break;
        }
        return extraIds;
    }

    /// Whether a small thing is near enough to be worth a polygon: the
    /// nearer, the heavier the frame is.
    bool EffectDraw::pieceSeen(const Piece &piece) const
    {
        // (An enemy that had to be made room for counts as a step more; and
        // the far pieces give way before the world does: HlYield.hpp.)
        // (Decals/debris full: only the world's own pressure takes them,
        // never an enemy's need nor the ladder.)
        const int debris = settings.graphics.debris;
        int pressure = worldDraw.pressure() + (modelDraw.strained() && debris != kDebrisFull ? 1 : 0);
        const int yield = worldDraw.yieldLevel();
        pressure = yield >= kYieldMarksHalf && pressure < 2 ? 2 : pressure;
        const std::int32_t d[3] = {fxToInt(piece.pos[0] - camera.pos[0]), fxToInt(piece.pos[1] - camera.pos[1]),
                                   fxToInt(piece.pos[2] - camera.pos[2])};
        const std::int32_t depth = (d[0] * camera.forward[0] + d[1] * camera.forward[1] + d[2] * camera.forward[2]) >> 12;
        const int reach = yield >= kYieldMarksLeast ? 75 : (pressure >= 2 ? 150 : 300);
        return depth >= 4 && depth <= reach;
    }

    /// A small thing's three corners. It is one triangle (a can is too
    /// small to tell): turned to the eye, spun about the view
    /// and tipped edge-on and back as it tumbles.
    void EffectDraw::pieceCorners(const Piece &piece)
    {
        fx sine, cosine, tip, unused;
        fxSinCos(piece.spin, sine, cosine);
        // (Lying, it is flat to the eye; flying, it shows its edge and its
        // face by turns.)
        fxSinCos(static_cast<std::uint16_t>(piece.spin * 3), unused, tip);
        // (Sixteenths of a unit. A casing is smaller than a unit.)
#if HLDS_WITH(OPFOR)
        const bool casing = piece.kind == kPieceShell || piece.kind == kPieceShotShell || piece.kind == kPieceCan ||
                            piece.kind == kPieceSawShell || piece.kind == kPieceSawLink;
#else
        const bool casing = piece.kind == kPieceShell || piece.kind == kPieceShotShell || piece.kind == kPieceCan;
#endif
        const int wide = casing ? 6 : piece.half * 16;
        int high = pieceLanded(piece) >= 2 ? wide : fxMulShort(wide, tip < 0 ? -tip : tip); // (both 16-bit)
        if (casing)
            high = wide * 3;
        high = high < 4 ? 4 : high;
        const int across[3] = {-1, 1, 0}, up[3] = {-1, -1, 1};
        for (int k = 0; k < 3; ++k)
        {
            fx p[3];
            for (int i = 0; i < 3; ++i)
            {
                const std::int32_t u = (camera.right[i] * cosine + camera.up[i] * sine) >> 12;
                const std::int32_t v = (camera.up[i] * cosine - camera.right[i] * sine) >> 12;
                p[i] = piece.pos[i] + ((u * wide * across[k] + v * high * up[k]) >> 4);
            }
            corner(p);
        }
    }

    /// The small things -- a soda can -- each a plain
    /// triangle in its colour. They need no turn in the far-to-near list
    /// and no polygon number, so they are sent in one run that shares
    /// everything. Returns how many triangles that was. (A casing is its
    /// model or nothing, and what has broken its pieces' model or nothing:
    /// ModelDraw. Never a triangle in their place.)
    int EffectDraw::drawSolid()
    {
        const ActorWorld &a = game.actors;
        if (player.noclip)
            return 0;
        int drawn = 0;
        bool begun = false;
        auto start = [&]()
        {
            if (!begun)
            {
                begun = true;
                camera.apply();
                NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, worldDraw.polygonMode());
            }
        };
        bool plain = false;
        for (int n = 0; n < kMaxPieces; ++n)
        {
            const Piece &piece = a.pieces[n];
            if (piece.kind == 0 || piece.kind == kPieceShell || piece.kind == kPieceShotShell ||
                piece.kind == kPieceShard || !pieceSeen(piece))
                continue;
#if HLDS_WITH(OPFOR)
            if (piece.kind == kPieceSawShell || piece.kind == kPieceSawLink)
                continue;
#endif
            if (!plain)
            {
                plain = true;
                start();
                GFX_TEX_FORMAT = 0;
                GFX_BEGIN = GL_TRIANGLES;
            }
            GFX_COLOR = clipSafe(piece.colour);
            pieceCorners(piece);
            ++drawn;
        }
        if (begun)
        {
            GFX_TEX_FORMAT = 0;
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), WorldDraw::kCull, worldDraw.polygonMode());
            GFX_COLOR = global.clipWhite;
        }
#if HLDS_WITH(OPFOR)
        // (Opposing Force's wires: a DSi's.)
        if (isDSiMode())
            drawn += wires(true);
#endif
        return drawn;
    }

#if HLDS_WITH(OPFOR)
    namespace
    {
        /// Where a wire's points are: the opfor family's, or (before it has
        /// hung it) straight down from its top, the segments' lengths apart.
        /// `out` has room for kWireSegmentsMost + 1.
        HL_TWL_CODE const fx *wirePoints(const LogicWorld &logic, int index, fx (*out)[3])
        {
            if (expansionHooks.wirePoints != nullptr)
            {
                if (const fx *p = expansionHooks.wirePoints(logic, index))
                    return p;
            }
            const LogicRecord &record = logic.records[index];
            int segments = static_cast<int>(record.extra[1] & kWireSegments);
            segments = segments < 2 ? 2 : (segments > kWireSegmentsMost ? kWireSegmentsMost : segments);
            fx z = record.move[2];
            for (int n = 0; n <= segments; ++n)
            {
                out[n][0] = record.move[0];
                out[n][1] = record.move[1];
                out[n][2] = z;
                const auto sixteenths =
                    static_cast<fx>(n + 1 < segments ? record.extra[2] & 0xFFFF : record.extra[2] >> 16);
                z -= sixteenths > 0 ? sixteenths << 8 : fxFromInt(8);
            }
            return out[0];
        }
    } // namespace

    /// Opposing Force's in flight. A shock roach's bolt (kShotShockBeam), as
    /// the game's: a small glow,
    /// and the shock_effect model's two beams, 80 units along its way about
    /// it -- a bright cyan one, and a thin pale one that shakes about it.
    HL_TWL_CODE void EffectDraw::opforShot(const Projectile &shot)
    {
#ifndef HLDS_CHILD // (the campaign's end only)
        if (shot.kind == kShotGeneWormSpit)
        {
            // A cloud of the gene worm's spit (ballsmoke, green): half its
            // sprite's 64 when it is let go, a fourteenth of that bigger
            // and 7 of 255 fainter every tenth of a second -- to the eye,
            // gone in three and a half.
            const int age = opforboss::geneworm::kCloudMs - shot.leftMs;
            // (age / 116 and age * 8 / 350, as multiplies.)
            const int alpha = 31 - ((age * 565) >> 16);
            const int half = 16 + ((age * 1498) >> 16);
            if (alpha <= 0)
                return;
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, alpha, RGB15(4, 31, 4)))
                picture(*ref, 0, shot.pos, camera.right, camera.up, half > 96 ? 96 : half, half > 96 ? 96 : half);
            return;
        }
        if (shot.kind == kShotGeneWormPortal)
        {
            // Its portal (tele1, 80 across, in the yellow of its light):
            // from a little under its scale of 1 growing a tenth a tenth of
            // a second as it flies, held while it is open, then closing by
            // three quarters of that.
            using namespace opforboss::geneworm;
            const int age = kPortalMs - shot.leftMs;
            const int open = kPortalFlyMs + kPortalOpenMs;
            // (38 + age / 25 and 118 - (age - open) * 3 / 100, as multiplies.)
            const int half = age < kPortalFlyMs ? 38 + ((age * 2621) >> 16)
                             : age < open       ? 118
                                                : 118 - (((age - open) * 1966) >> 16);
            if (half <= 0)
                return;
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, 31, RGB15(26, 27, 6)))
                picture(*ref, 0, shot.pos, camera.right, camera.up, half, half);
            return;
        }
#endif
        if (shot.kind == kShotDisplacer)
        {
            // The displacer's ball: a green portal (exit1, at three
            // quarters of its size), turning, its middle bright; met, it
            // swells as it waits to go off.
            const int half = (shot.sprite & kDisplacerLanded) ? 30 - ((shot.leftMs * 15) >> 10) : 20;
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, 24, RGB15(10, 31, 8)))
                picture(*ref, static_cast<int>(Global::drawClock() / 3 % (ref->frames > 0 ? ref->frames : 1)), shot.pos,
                        camera.right, camera.up, half, half);
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, 31, RGB15(24, 31, 20)))
                picture(*ref, 0, shot.pos, camera.right, camera.up, 7, 7);
            return;
        }
        if (shot.kind == kShotSpore || shot.kind == kShotSporeRocket || shot.kind == kShotSporeThrown ||
            shot.kind == kShotSporePlant)
        {
            // A spore: its glow (glow01, yellow-green, about half as bright
            // as it is big), a smaller one at its middle.
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, 12, RGB15(22, 22, 5)))
                picture(*ref, 0, shot.pos, camera.right, camera.up, 12, 12);
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, 28, RGB15(12, 31, 6)))
                picture(*ref, 0, shot.pos, camera.right, camera.up, 4, 4);
            return;
        }
        if (shot.kind == kShotVoltigoreBolt)
        {
            // A voltigore's bolt: its flare (blueflare2, at three quarters
            // of its size, violet), a smaller white one at its middle.
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, 26, RGB15(20, 10, 31)))
                picture(*ref, 0, shot.pos, camera.right, camera.up, 16, 16);
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, 31, RGB15(28, 24, 31)))
                picture(*ref, 0, shot.pos, camera.right, camera.up, 6, 6);
            return;
        }
        if (shot.kind == kShotPitSpike)
        {
            // A pit drone's spike: a short dark line along its way (its
            // model, at the game's half size, is about that); in flight its
            // trail behind it, yellow (spike_trail, 197 194 11).
            const fx speed = fxLength(shot.velocity);
            if (speed <= 0)
                return;
            fx tail[3], trail[3];
            for (int k = 0; k < 3; ++k)
            {
                const auto unit = static_cast<fx>((static_cast<std::int64_t>(shot.velocity[k]) << kFxShift) / speed);
                tail[k] = shot.pos[k] - unit * 10;
                trail[k] = shot.pos[k] - unit * 48;
            }
            if (!(shot.sprite & kSpikeStuck))
            {
                if (const SpriteRef *ref = sprite(CommonSprite::Beam, 16, RGB15(24, 24, 1)))
                    beam(*ref, 0, trail, tail, 2);
            }
            if (const SpriteRef *ref = sprite(CommonSprite::Beam, 31, RGB15(10, 8, 6)))
                beam(*ref, 0, tail, shot.pos, 2);
            return;
        }
        const fx speed = fxLength(shot.velocity);
        if (speed <= 0)
            return;
        fx ahead[3], behind[3];
        for (int k = 0; k < 3; ++k)
        {
            const auto along = static_cast<fx>((static_cast<std::int64_t>(shot.velocity[k]) * fxFromInt(40)) / speed);
            ahead[k] = shot.pos[k] + along;
            behind[k] = shot.pos[k] - along;
        }
        if (const SpriteRef *ref = sprite(CommonSprite::Lightning, 22, RGB15(0, 31, 31)))
            beam(*ref, static_cast<int>(Global::drawClock() / 3 % (ref->frames > 0 ? ref->frames : 1)), behind, ahead,
                 3 * 16);
        if (const SpriteRef *ref = sprite(CommonSprite::Lightning, 22, RGB15(31, 31, 19)))
            lightning(*ref, behind, ahead, 16, 3);
        if (const SpriteRef *ref = sprite(CommonSprite::Glow, 31, RGB15(16, 31, 31)))
            picture(*ref, 0, shot.pos, camera.right, camera.up, 8, 8);
    }

    HL_TWL_CODE int EffectDraw::wires(bool draw) const
    {
        const LogicWorld &logic = game.logic;
        if (player.noclip || logic.records == nullptr)
            return 0;
        // A segment's three sides (Q12 offsets of its corners across it,
        // a little over a unit from its middle, as the game's models are),
        // their shades, and where each corner is across its skin (of 16:
        // the models' 0, 13 and 7).
        static constexpr fx kAcross[3][2] = {{0, 4710}, {-4079, -2355}, {4079, -2355}};
        static constexpr std::uint8_t kShade[3] = {22, 17, 13};
        static constexpr int kSkinAcross[3] = {0, 13, 7};
        fx straight[kWireSegmentsMost + 1][3];
        int quads = 0;
        bool begun = false;
        for (int i = 0; i < logic.recordCount; ++i)
        {
            const LogicRecord &record = logic.records[i];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::Wire) || logic.states[i].dead)
                continue;
            int segments = static_cast<int>(record.extra[1] & kWireSegments);
            segments = segments < 2 ? 2 : (segments > kWireSegmentsMost ? kWireSegmentsMost : segments);
            const fx(*p)[3] = reinterpret_cast<const fx(*)[3]>(wirePoints(logic, i, straight));
            // Seen: the box round its points.
            fx low[3] = {p[0][0], p[0][1], p[0][2]}, high[3] = {p[0][0], p[0][1], p[0][2]};
            for (int n = 1; n <= segments; ++n)
            {
                for (int k = 0; k < 3; ++k)
                {
                    low[k] = p[n][k] < low[k] ? p[n][k] : low[k];
                    high[k] = p[n][k] > high[k] ? p[n][k] : high[k];
                }
            }
            std::int16_t middle[3];
            int radius = 2;
            for (int k = 0; k < 3; ++k)
            {
                middle[k] = static_cast<std::int16_t>(fxToInt((low[k] >> 1) + (high[k] >> 1)));
                radius += fxToInt(high[k] - low[k]) >> 1;
            }
            if (!worldDraw.ballVisible(middle, radius))
                continue;
            quads += segments * 3;
            if (!draw)
                continue;
            if (!begun)
            {
                begun = true;
                camera.apply();
                NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, worldDraw.polygonMode());
            }
            int bound = -1;
            int across = 16, along = 32;
            for (int n = 0; n < segments; ++n)
            {
                // Its model's skin: the body's, the last the ending's.
                const int ref = static_cast<int>((record.extra[0] >> (n + 1 < segments ? 0 : 16)) & 0xFFFF) - 1;
                if (ref != bound)
                {
                    bound = ref;
                    const NEA_Material *skin =
                        ref >= 0 && ref < modelCache.count() ? modelCache.skin(static_cast<unsigned>(ref)) : nullptr;
                    if (skin != nullptr)
                    {
                        NEA_MaterialUse(skin);
                        across = NEA_TextureGetSizeX(skin);
                        along = NEA_TextureGetSizeY(skin);
                    }
                    else
                    {
                        GFX_TEX_FORMAT = 0;
                    }
                }
                // Its sides about the way it runs most: a horizontal
                // triangle for one that hangs, upright for one swung out.
                const fx *a = p[n], *b = p[n + 1];
                const fx d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
                const fx ax = d[0] < 0 ? -d[0] : d[0], ay = d[1] < 0 ? -d[1] : d[1], az = d[2] < 0 ? -d[2] : d[2];
                const int u = az >= ax && az >= ay ? 0 : (ax >= ay ? 1 : 2);
                const int v = u == 2 ? 0 : (u == 0 ? 1 : 2);
                fx top[3][3], bottom[3][3];
                for (int c = 0; c < 3; ++c)
                {
                    for (int k = 0; k < 3; ++k)
                    {
                        const fx off = (k == u ? kAcross[c][0] : 0) + (k == v ? kAcross[c][1] : 0);
                        top[c][k] = a[k] + off;
                        bottom[c][k] = b[k] + off;
                    }
                }
                GFX_BEGIN = GL_QUADS;
                for (int c = 0; c < 3; ++c)
                {
                    const int next = c == 2 ? 0 : c + 1;
                    const int s0 = kSkinAcross[c] * across, s1 = kSkinAcross[next] * across; // (sixteenths)
                    GFX_COLOR = clipSafe(RGB15(kShade[c], kShade[c], kShade[c]));
                    GFX_TEX_COORD = TEXTURE_PACK(s0, 0);
                    corner(top[c]);
                    GFX_TEX_COORD = TEXTURE_PACK(s1, 0);
                    corner(top[next]);
                    GFX_TEX_COORD = TEXTURE_PACK(s1, along << 4);
                    corner(bottom[next]);
                    GFX_TEX_COORD = TEXTURE_PACK(s0, along << 4);
                    corner(bottom[c]);
                }
            }
        }
        if (begun)
        {
            GFX_TEX_FORMAT = 0;
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), WorldDraw::kCull, worldDraw.polygonMode());
            GFX_COLOR = global.clipWhite;
        }
        return quads * 2;
    }
#endif

    /// What the marks and the solid small things may cost this pass: what
    /// there is of them, no more (and no more than the most ever drawn).
    void EffectDraw::reserve(int &polygons, int &vertices) const
    {
        const ActorWorld &a = game.actors;
        int marks = 0, pieces = 0;
        for (const Decal &decal : a.decals)
            marks += decal.active;
        // (Pieces: those that will be drawn -- seen, and in view.)
        for (const Piece &piece : a.pieces)
        {
            if (piece.kind == 0 || !pieceSeen(piece))
                continue;
            const std::int16_t at[3] = {static_cast<std::int16_t>(fxToInt(piece.pos[0])),
                                        static_cast<std::int16_t>(fxToInt(piece.pos[1])),
                                        static_cast<std::int16_t>(fxToInt(piece.pos[2]))};
            pieces += worldDraw.ballVisible(at, 16) ? 1 : 0;
        }
        // (No more than the step of what gives way leaves them: the far
        // marks go before the world's far end does -- HlYield.hpp.)
        const int most =
            yieldMarksRoom(debrisRoom(isDSiMode() ? kDecalPolygons : kDecalPolygons / 2, settings.graphics.debris,
                                      isDSiMode()),
                           worldDraw.yieldLevel());
        marks = marks > most ? most : marks;
        reservedMarks_ = marks;
        // (And the sprays of a match: one each, at most.)
        if (netGame.playing())
        {
            for (const NetSprayMark &mark : netGame.match().sprays)
                marks += mark.active ? 1 : 0;
        }
        polygons += marks + pieces;
        vertices += marks * 4 + pieces * 3;
#if HLDS_WITH(OPFOR)
        // (And Opposing Force's wires in view: a DSi's.)
        if (isDSiMode())
        {
            const int quads = wires(false) / 2;
            polygons += quads;
            vertices += quads * 4;
        }
#endif
    }

    void EffectDraw::forgetMarks()
    {
        std::memset(shapesMain, 0, sizeof(shapesMain));
        if (isDSiMode())
            std::memset(shapesTwl, 0, sizeof(shapesTwl));
    }

    int EffectDraw::drawDecals()
    {
        NEA_Material *atlas = static_cast<NEA_Material *>(hudDraw.decalMaterial());
        ActorWorld &a = game.actors;
        marksCut_ = 0;
        if (atlas == nullptr || player.noclip)
            return 0;
        // The hardware's "draw where the depth is the same": a mark lies in
        // its wall's plane, and is drawn where the wall is and nowhere else.
        constexpr int kDepthEqual = NEA_DEPTH_TEST_EQUAL;
        /// Under this cosine (45 degrees) a mark is pulled toward the eye.
        constexpr int kMarkSteep = 2896;
        // Which are drawn: HlMarkPlan.hpp. (A quarter less of the share and
        // the count when an enemy has had to be made room for this frame:
        // the stains give way before it does -- eased into and out of, an
        // eighth of it a pass.)
        // (Decals/debris full: they never give way so -- HlYield.hpp.)
        const int debris = settings.graphics.debris;
        decalYield_ += modelDraw.strained() && debris != kDebrisFull ? (decalYield_ < 8 ? 1 : 0)
                                                                     : (decalYield_ > 0 ? -1 : 0);
        int share = debrisRoom(isDSiMode() ? kMarkAreaDsi : kMarkAreaDs, debris, isDSiMode());
        int most = debrisRoom(isDSiMode() ? kDecalPolygons : kDecalPolygons / 2, debris, isDSiMode());
        share -= share * decalYield_ / 32;
        most -= most * decalYield_ / 32;
        // (The far ones give way before the world's far end does: a half,
        // then a quarter of their share -- the nearest kept. HlYield.hpp.)
        const int yield = worldDraw.yieldLevel();
        const int fullMost = most;
        share = yieldMarksRoom(share, yield);
        most = yieldMarksRoom(most, yield);
        // (... and no more than their room set aside: reserve.)
        most = most > reservedMarks_ ? reservedMarks_ : most;
        const BrushState *brushes = game.brushStates();
        // Those facing the eye, in range and in the view.
        MarkCandidate list[kMaxDecals];
        std::int16_t cosineOf[kMaxDecals];
        int listed = 0;
        for (int i = 0; i < kMaxDecals; ++i)
        {
            Decal &decal = a.decals[i];
            MarkShape *shape = decal.active ? shapeOf(i) : nullptr;
            if (shape == nullptr)
                continue;
            const bool shown = (decalShown_ >> i) & 1;
            fx at[3] = {decal.at[0], decal.at[1], decal.at[2]};
            if (decal.brush >= 0)
            {
                // On something that moves: where that is now. (Gone, if it
                // is.)
                // (Not there: switched off, it is unseen, and comes back
                // with it -- broken or taken away, its marks went with it:
                // decalsOffBrush.)
                if (brushes == nullptr || !brushes[decal.brush].active)
                    continue;
                for (int k = 0; k < 3; ++k)
                    at[k] += brushes[decal.brush].pos[k];
            }
            const std::int32_t d[3] = {fxToInt(camera.pos[0] - at[0]), fxToInt(camera.pos[1] - at[1]),
                                       fxToInt(camera.pos[2] - at[2])};
            const std::int32_t facing = d[0] * decal.normal[0] + d[1] * decal.normal[1] + d[2] * decal.normal[2];
            if (facing <= 0)
                continue;
            std::int32_t away = d[0] < 0 ? -d[0] : d[0];
            away = (d[1] < 0 ? -d[1] : d[1]) > away ? (d[1] < 0 ? -d[1] : d[1]) : away;
            away = (d[2] < 0 ? -d[2] : d[2]) > away ? (d[2] < 0 ? -d[2] : d[2]) : away;
            if (!markInRange(away, decal.half, shown))
                continue;
            // (Its shape, made the first time it is near enough to be seen.
            // A sign is a sprite of the map's: none until that is loaded.)
            if (!shapeIs(*shape, decal))
            {
                const SpriteRef *sign = decal.picture == kDecalSign ? spriteCache.ref(decal.colour) : nullptr;
                if ((decal.picture == kDecalSign && sign == nullptr) || !shapeMake(*shape, a, i, sign))
                    continue;
            }
            const std::int16_t centre[3] = {static_cast<std::int16_t>(fxToInt(at[0] + decal.normal[0] * 2)),
                                            static_cast<std::int16_t>(fxToInt(at[1] + decal.normal[1] * 2)),
                                            static_cast<std::int16_t>(fxToInt(at[2] + decal.normal[2] * 2))};
            if (shape->leaf != 0 ? !worldDraw.ballVisibleIn(shape->leaf - 1, centre, decal.half + 2)
                                 : !worldDraw.ballVisible(centre, decal.half + 2))
                continue;
            // How square the eye meets its wall: `facing` is Q12 units, over
            // the distance the cosine in 4096ths.
            const fx toEye[3] = {fxFromInt(d[0]), fxFromInt(d[1]), fxFromInt(d[2])};
            const std::int32_t distance = fxToInt(fxLength(toEye));
            const int cosine = distance > 0 ? static_cast<int>(facing / distance) : 4096;
            MarkCandidate &one = list[listed++];
            one.slot = static_cast<std::uint8_t>(i);
            one.shown = shown;
            one.near = distance;
            one.area = markArea(decal.half, distance, cosine, share);
            // (A mark cut to the faces under it costs its pieces' polygons.)
            one.polygons = 1;
            if (const std::uint8_t *pieces = markPiecesOf(game.logic, a, i))
                one.polygons = reinterpret_cast<const MarkPiecesHead *>(pieces)->polygons;
            cosineOf[i] = static_cast<std::int16_t>(cosine > 4096 ? 4096 : cosine);
        }
        std::uint64_t chosen = 0;
        const int taken = markChoose(list, listed, most, share, chosen);
        // (What a step down would draw more, about: those in view it left,
        // up to the full count -- a polygon a mark.)
        if (yield >= kYieldMarksHalf)
            worldDraw.yieldGave((listed < fullMost ? listed : fullMost) - taken);
        std::uint64_t shown = 0;
        int drawn = 0;
        bool bound = false;
        NEA_Material *boundMaterial = nullptr;
        // (The eye in quarter units, as the corners are.)
        const std::int32_t eye[3] = {camera.pos[0] >> 10, camera.pos[1] >> 10, camera.pos[2] >> 10};
        for (int next = 0; next < listed; ++next)
        {
            const int slot = list[next].slot;
            if (!((chosen >> next) & 1))
            {
                ++marksCut_;
                continue;
            }
            const Decal &decal = a.decals[slot];
            const MarkShape &shape = *shapeOf(slot);
            const bool isSign = decal.picture == kDecalSign;
            const SpriteRef *signRef = isSign ? spriteCache.ref(decal.colour) : nullptr;
            if (isSign && signRef == nullptr)
                continue;
            if (!bound)
            {
                bound = true;
                camera.apply();
            }
            NEA_Material *const wanted = isSign ? spriteCache.material(decal.colour) : atlas;
            if (wanted != boundMaterial)
            {
                NEA_MaterialUse(wanted);
                boundMaterial = wanted;
            }
            const int cosine = cosineOf[slot];
            // Under this it is pulled toward the eye: always, on a pane or a
            // grate -- that is drawn after the marks, and a pane leaves no
            // depth at all, so nothing there is at the mark's. (It leaves its
            // own depth then: the pane goes behind it, as in the game.)
            // Never, for a sign on a wall (seldom seen edge-on).
            const bool through = decal.brush >= 0 && worldDraw.brushSeeThrough(decal.brush);
            const int steep = through ? 4097 : (isSign ? 0 : kMarkSteep);
            const int mode = static_cast<int>(worldDraw.polygonMode()) | (through ? NEA_TRANS_DEPTH_UPDATE : 0);
            // Its last three seconds it fades: nothing else thins it out.
            const int alpha = markAlpha(decal.leftMs);
            // Cut to the faces under it (the converter's, as the game lays
            // it): its pieces, each on its own face.
            if (const std::uint8_t *pieces = markPiecesOf(game.logic, a, slot))
            {
                int s0, t0, s1, t1;
                if (isSign)
                {
                    cell(*signRef, 0, s0, t0, s1, t1);
                }
                else
                {
                    const DecalCell *picture = hudDraw.decalCell(decal.picture);
                    if (picture == nullptr)
                        continue;
                    s0 = picture->x, t0 = picture->y, s1 = picture->x + picture->size, t1 = picture->y + picture->size;
                }
                GFX_COLOR = global.clipWhite;
                std::int32_t base[3] = {decal.at[0] >> 10, decal.at[1] >> 10, decal.at[2] >> 10};
                fx place[3] = {decal.at[0], decal.at[1], decal.at[2]};
                if (decal.brush >= 0)
                {
                    for (int i = 0; i < 3; ++i)
                    {
                        base[i] += brushes[decal.brush].pos[i] >> 10;
                        place[i] += brushes[decal.brush].pos[i];
                    }
                }
                const std::int32_t toEye[3] = {fxToInt(camera.pos[0] - place[0]), fxToInt(camera.pos[1] - place[1]),
                                               fxToInt(camera.pos[2] - place[2])};
                drawPieces(pieces, base, eye, toEye, list[next].near, cosine, decal.normal, steep, alpha,
                           shape.id, mode, s0, t0, s1, t1);
                shown |= std::uint64_t(1) << slot;
                ++drawn;
                continue;
            }
            // Seen at a low angle (under 45 degrees to its wall), the "same
            // depth" test eats a mark in patches -- a pixel there spans more
            // depth than the test allows, and the wall's depth across a big
            // polygon is not the mark's -- so it is drawn nearer the eye
            // instead, each corner along its own line of sight (the same
            // pixels), by as much as the depth changes across two pixels
            // there and 1/128 of the distance more, with the ordinary test.
            // What it costs: a mark shows over what stands that close in
            // front of its wall (tools/hwtest/markpull, measured on a DSi:
            // whole marks at 20 degrees where the test kept none of the far
            // ones; 4 units at 20 degrees, as the test's own at 45).
            // (Of 4096: how much nearer the eye. HlMarkPlan.hpp.)
            const int pull = cosine < steep ? markPull(cosine) : 0;
            NEA_PolyFormat(alpha, shape.id, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE,
                           static_cast<NEA_OtherFormatEnum>(mode | (pull == 0 ? kDepthEqual : 0)));
            // The picture's corners in its texture: a sign's its sprite's
            // first frame; a mark's its place in the map's sheet, lying as
            // its wall's texture does (shapeMake).
            int st[4][2];
            int turn = 0;
            if (isSign)
            {
                int s0, t0, s1, t1;
                cell(*signRef, 0, s0, t0, s1, t1);
                // (A sign whose wall's texture is flipped: its rows the
                // other way, its top at the bottom. Its corners stay in
                // their order, facing the way they face.)
                if (decal.turn & kSignMirror)
                {
                    const int top = t0;
                    t0 = t1;
                    t1 = top;
                }
                const int corners[4][2] = {{s0, t1}, {s1, t1}, {s1, t0}, {s0, t0}};
                std::memcpy(st, corners, sizeof(st));
                GFX_COLOR = global.clipWhite;
            }
            else
            {
                // (Its picture in the map's sheet, in the game's colour --
                // the sheet has it; none, if the sheet has not this one.)
                const DecalCell *cell = hudDraw.decalCell(decal.picture);
                if (cell == nullptr)
                    continue;
                const int x0 = cell->x, x1 = cell->x + cell->size;
                const int top = shape.flip ? cell->y + cell->size : cell->y;
                const int bottom = shape.flip ? cell->y : cell->y + cell->size;
                const int corners[4][2] = {{x0, bottom}, {x1, bottom}, {x1, top}, {x0, top}};
                std::memcpy(st, corners, sizeof(st));
                GFX_COLOR = global.clipWhite;
            }
            // (On a brush: from where that is now.)
            std::int32_t base[3] = {0, 0, 0};
            if (decal.brush >= 0)
            {
                for (int i = 0; i < 3; ++i)
                    base[i] = brushes[decal.brush].pos[i] >> 10;
            }
            GFX_BEGIN = GL_QUADS;
            for (int k = 0; k < 4; ++k)
            {
                std::int32_t q[3];
                for (int i = 0; i < 3; ++i)
                {
                    q[i] = shape.corner[k][i] + base[i];
                    // (Quarter units from the eye: a world's width times
                    // 4096 still fits 32 bits.)
                    if (pull != 0)
                        q[i] = eye[i] + (((q[i] - eye[i]) * (4096 - pull)) >> 12);
                }
                const int *coordinate = st[(k + turn) & 3];
                GFX_TEX_COORD = TEXTURE_PACK(coordinate[0] << 4, coordinate[1] << 4);
                GFX_VERTEX16 = ((static_cast<std::uint32_t>(q[1]) & 0xFFFF) << 16) | (static_cast<std::uint32_t>(q[0]) & 0xFFFF);
                GFX_VERTEX16 = static_cast<std::uint32_t>(q[2]) & 0xFFFF;
            }
            shown |= std::uint64_t(1) << slot;
            ++drawn;
        }
        decalShown_ = shown;
        if (bound)
        {
            GFX_TEX_FORMAT = 0;
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), WorldDraw::kCull, worldDraw.polygonMode());
            GFX_COLOR = global.clipWhite;
        }
        return drawn;
    }

    namespace
    {
        /// A player's spray as texels: how solid the paint is (the logo's
        /// four levels: nothing, a third, two thirds, all of it), in one
        /// colour -- A3I5, all of them the palette's first.
        void sprayTexels(const NetProfile &profile, std::uint8_t *texels)
        {
            static constexpr std::uint8_t kAlpha[4] = {0, 3 << 5, 5 << 5, 7 << 5};
            for (int y = 0; y < 32; ++y)
            {
                for (int x = 0; x < 32; ++x)
                {
                    // (Its rows as the logos' are: HlUi.hpp's IconsView.)
                    const std::uint8_t byte = profile.spray[y * 8 + (x >> 2)];
                    texels[y * 32 + x] = kAlpha[(byte >> ((x & 3) * 2)) & 3];
                }
            }
        }
    } // namespace

    void EffectDraw::loadSprays(const NetMatch &match)
    {
        static_assert(kMaxSprays >= kNetPlayers);
        dropSprays();
        for (int p = 0; p < kNetPlayers; ++p)
        {
            const NetProfile &profile = match.profiles[p];
            if (!profile.sprayWhole())
                continue;
            static std::uint8_t texels[32 * 32];
            sprayTexels(profile, texels);
            const std::uint8_t *rgb = kSprayColour[profile.sprayColour % kSprayColours];
            std::uint16_t colours[32];
            for (std::uint16_t &c : colours)
                c = static_cast<std::uint16_t>((rgb[0] >> 3) | (rgb[1] >> 3) << 5 | (rgb[2] >> 3) << 10);
            NEA_Material *material = NEA_MaterialCreate();
            NEA_Palette *palette = NEA_PaletteCreate();
            if (material != nullptr && palette != nullptr &&
                NEA_MaterialTexLoad(material, NEA_A3PAL32, 32, 32, NEA_TEXGEN_TEXCOORD, texels) == 1 &&
                NEA_PaletteLoad(palette, colours, 32, NEA_A3PAL32) == 1)
            {
                NEA_MaterialSetPalette(material, palette);
                sprayMaterials_[p] = material;
                sprayPalettes_[p] = palette;
                sprayMade_[p] = profile.sprayHash;
#ifndef HLDS_CHILD
                // (In Bank D: made again from the match's profile, after
                // the bank has held a picture -- BankD.)
                bankD.noteMade(
                    material,
                    [](std::uint32_t player, std::uint8_t *to, std::uint32_t bytes)
                    {
                        const NetProfile &again = netGame.match().profiles[player];
                        if (bytes != 32 * 32 || !again.sprayWhole())
                            return false;
                        sprayTexels(again, to);
                        return true;
                    },
                    static_cast<std::uint32_t>(p), 32 * 32);
#endif
                continue;
            }
            // (No room: that one is not seen.)
            if (material != nullptr)
                NEA_MaterialDelete(material);
            if (palette != nullptr)
                NEA_PaletteDelete(palette);
        }
    }

    void EffectDraw::dropSprays()
    {
        for (int p = 0; p < kMaxSprays; ++p)
        {
            if (sprayMaterials_[p] != nullptr)
                NEA_MaterialDelete(static_cast<NEA_Material *>(sprayMaterials_[p]));
            if (sprayPalettes_[p] != nullptr)
                NEA_PaletteDelete(static_cast<NEA_Palette *>(sprayPalettes_[p]));
            sprayMaterials_[p] = sprayPalettes_[p] = nullptr;
        }
    }

    int EffectDraw::drawSprays()
    {
        if (!netGame.playing() || player.noclip)
            return 0;
        const NetMatch &match = netGame.match();
        constexpr int kDepthEqual = 1 << 14; // (as the marks: only where the wall is)
        int drawn = 0;
        for (int p = 0; p < kNetPlayers; ++p)
        {
            const NetSprayMark &mark = match.sprays[p];
            // (Another player come to that place during the match: their own
            // is made with the next map, and the last one's is not theirs.)
            if (!mark.active || sprayMaterials_[p] == nullptr || sprayMade_[p] != match.profiles[p].sprayHash)
                continue;
            const fx *n = mark.normal;
            const std::int32_t d[3] = {fxToInt(camera.pos[0] - mark.at[0]), fxToInt(camera.pos[1] - mark.at[1]),
                                       fxToInt(camera.pos[2] - mark.at[2])};
            const std::int32_t facing = d[0] * n[0] + d[1] * n[1] + d[2] * n[2];
            const std::int16_t centre[3] = {static_cast<std::int16_t>(fxToInt(mark.at[0])),
                                            static_cast<std::int16_t>(fxToInt(mark.at[1])),
                                            static_cast<std::int16_t>(fxToInt(mark.at[2]))};
            if (facing <= 0 || !worldDraw.ballVisible(centre, kNetSprayHalf + 2))
                continue;
            // Upright on a wall, as the game sprays it: across, its right
            // as one looks at it; up, the world's up in its plane. (On a
            // floor or a ceiling, across as the view looks.)
            fx u[3] = {-n[1], n[0], 0};
            fx length = fxLength(u);
            if (length < 1024)
            {
                u[0] = camera.forward[1];
                u[1] = -camera.forward[0];
                u[2] = 0;
                length = fxLength(u);
                if (length < 64)
                    continue;
            }
            for (fx &c : u)
                c = static_cast<fx>((static_cast<std::int64_t>(c) << 12) / length);
            const fx v[3] = {(n[1] * u[2] - n[2] * u[1]) >> 12, (n[2] * u[0] - n[0] * u[2]) >> 12,
                             (n[0] * u[1] - n[1] * u[0]) >> 12};
            if (drawn == 0)
                camera.apply();
            NEA_MaterialUse(static_cast<NEA_Material *>(sprayMaterials_[p]));
            NEA_PolyFormat(31, kIdMarks, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE,
                           static_cast<NEA_OtherFormatEnum>(static_cast<int>(worldDraw.polygonMode()) | kDepthEqual));
            GFX_COLOR = global.clipWhite;
            static constexpr int kSign[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
            static constexpr int kTexel[4][2] = {{0, 0}, {32, 0}, {32, 32}, {0, 32}};
            GFX_BEGIN = GL_QUADS;
            for (int k = 0; k < 4; ++k)
            {
                fx corner3[3];
                for (int i = 0; i < 3; ++i)
                    corner3[i] = mark.at[i] + u[i] * kNetSprayHalf * kSign[k][0] + v[i] * kNetSprayHalf * kSign[k][1];
                GFX_TEX_COORD = TEXTURE_PACK(kTexel[k][0] << 4, kTexel[k][1] << 4);
                corner(corner3);
            }
            ++drawn;
        }
        if (drawn > 0)
        {
            GFX_TEX_FORMAT = 0;
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), WorldDraw::kCull, worldDraw.polygonMode());
        }
        return drawn;
    }

    void EffectDraw::end()
    {
        glowCount_ = 0;
        count_ = 0;
        GFX_TEX_FORMAT = 0;
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), WorldDraw::kCull, worldDraw.polygonMode());
        GFX_COLOR = global.clipWhite;
    }

    /// One of the map's own: a sprite or a glow, a beam or a laser
    /// (HlEffects.hpp says which are on).
    void EffectDraw::drawRecord(int i)
    {
        const LogicWorld &logic = game.logic;
        const LogicRecord &record = logic.records[i];
        const bool train = record.kind == static_cast<std::uint8_t>(LogicKind::SpriteTrain);
        if ((record.kind != static_cast<std::uint8_t>(LogicKind::Sprite) &&
             record.kind != static_cast<std::uint8_t>(LogicKind::Beam) && !train) ||
            !effectSeen(record, logic.states[i]))
            return;
        // (A sprite train's where its state says: HlOpfor.hpp.)
        fx where[3] = {record.move[0], record.move[1], record.move[2]};
        if (train)
            spriteTrainAt(logic.states[i], where);
        const std::int16_t at[3] = {static_cast<std::int16_t>(fxToInt(where[0])),
                                    static_cast<std::int16_t>(fxToInt(where[1])),
                                    static_cast<std::int16_t>(fxToInt(where[2]))};
        if (record.kind == static_cast<std::uint8_t>(LogicKind::Sprite) || train)
        {
            const SpriteRef *known = spriteCache.ref(record.extra[0]);
            if (known == nullptr)
                return;
            const int scale = static_cast<int>(record.extra[2] >> 24); // Q4
            int halfWide = known->worldWidth * scale / 32;
            int halfHigh = known->worldHeight * scale / 32;
            int alpha = effectAlpha(record);
            std::uint16_t colour = effectColour(logic, record);
            // A security monitor's scan lines, before the camera looked
            // through (its mark: HlEffects, Game's noise): the game adds a
            // tenth of their green, which leaves the picture's own colours;
            // blended, even the faintest pulls a dark one towards green --
            // so the faintest there is, in grey (the sprite's own picture
            // gives the lines), and the lines' noise does the rest.
            if (logic.camera >= 0 && (logic.records[logic.camera].extra[2] & 4u) != 0)
            {
                const fx *eye = logic.states[logic.camera].base;
                const std::int32_t d[3] = {fxToInt(where[0] - eye[0]), fxToInt(where[1] - eye[1]),
                                           fxToInt(where[2] - eye[2])};
                if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 96 * 96)
                {
                    alpha = 1;
                    colour = 0x7FFF;
                }
            }
            // A glow that dissipates (HlSprite.hpp): its size kept on the
            // screen, fainter with distance.
            if ((record.extra[3] & 2) && !(record.extra[3] & 8))
            {
                const std::int32_t d[3] = {fxToInt(where[0] - camera.pos[0]), fxToInt(where[1] - camera.pos[1]),
                                           fxToInt(where[2] - camera.pos[2])};
                const int dist = static_cast<int>(isqrt64(static_cast<std::uint64_t>(
                    static_cast<std::int64_t>(d[0]) * d[0] + static_cast<std::int64_t>(d[1]) * d[1] +
                    static_cast<std::int64_t>(d[2]) * d[2])));
                int grow, bright;
                glowFalloff(dist, grow, bright);
                halfWide = (halfWide * grow) >> 8;
                halfHigh = (halfHigh * grow) >> 8;
                halfWide = halfWide < 1 ? 1 : halfWide;
                halfHigh = halfHigh < 1 ? 1 : halfHigh;
                alpha = (alpha * bright + 128) >> 8;
                if (alpha < 1)
                    return;
            }
            if (!worldDraw.ballVisible(at, halfWide > halfHigh ? halfWide : halfHigh))
                return;
            const SpriteRef *ref = sprite(record.extra[0], alpha, colour);
            // (Its frame of the game's own count, as the atlas has it.)
            const int source = ref->sourceFrames ? ref->sourceFrames : 1;
            const int frame = ((logic.states[i].phase >> 8) % source) * ref->frames / source;
            // A glow sits in its lamp, and the game draws it over the
            // lamp: here it is brought a little towards the eye, clear
            // of the glass.
            fx at3[3] = {where[0], where[1], where[2]};
            if (record.extra[3] & 2)
            {
                for (int k = 0; k < 3; ++k)
                    at3[k] -= camera.forward[k] * 14;
            }
            if (ref->kind == kSpriteUpright)
            {
                static const std::int32_t kUp[3] = {0, 0, kFxOne};
                picture(*ref, frame, at3, camera.right, kUp, halfWide, halfHigh);
            }
            else
            {
                picture(*ref, frame, at3, camera.right, camera.up, halfWide, halfHigh);
            }
        }
        else
        {
            // Where its ends are now (they may follow something, or be
            // where this strike was sent).
            fx from[3], to[3];
            beamEnds(logic, i, from, to);
            const std::int16_t a16[3] = {static_cast<std::int16_t>(fxToInt(from[0])),
                                         static_cast<std::int16_t>(fxToInt(from[1])),
                                         static_cast<std::int16_t>(fxToInt(from[2]))};
            const std::int16_t b16[3] = {static_cast<std::int16_t>(fxToInt(to[0])),
                                         static_cast<std::int16_t>(fxToInt(to[1])),
                                         static_cast<std::int16_t>(fxToInt(to[2]))};
            const fx middle[3] = {(from[0] + to[0]) / 2, (from[1] + to[1]) / 2, (from[2] + to[2]) / 2};
            const fx span[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
            const int length = fxToInt(fxLength(span));
            if (!worldDraw.ballVisible(a16, 32) && !worldDraw.ballVisible(b16, 32) && !middleVisible(middle, length))
                return;
            int glow = beamFx(record);
#if HLDS_WITH(OPFOR)
            // (Opposing Force's lasers of of1a1 all swell and fade: a card
            // made by v0.8.1 or before does not say so.)
            static constexpr std::uint32_t kLaserMap = nameHash("of1a1");
            if (glow == 0 && game.mapHash == kLaserMap)
                glow = 3;
#endif
            const int alpha = beamAlpha(record, glow, i, Global::drawClock());
            if (alpha == 0)
                return;
            const SpriteRef *ref = sprite(record.extra[0], alpha, effectColour(logic, record));
            if (ref == nullptr)
                return;
            // (Its width is in tenths of a unit, across; a strip takes
            // sixteenths, either side.)
            int width = static_cast<int>(record.extra[1] & 0xFFFF) * 16 / 20;
            width = width < 8 ? 8 : width;
            const int noise = static_cast<int>(record.extra[1] >> 16);
            if (record.maxs[1] & kBeamRing)
            {
                // A ring: a circle that has its two ends across it,
                // lying flat, in twelve strips.
                const fx radius = fxLength(span) / 2;
                fx last[3] = {middle[0] + radius, middle[1], middle[2]};
                for (int piece = 1; piece <= 12; ++piece)
                {
                    fx sine, cosine;
                    fxSinCos(static_cast<std::uint16_t>(piece * 65536 / 12), sine, cosine);
                    const fx next[3] = {middle[0] + fxMul(radius, cosine), middle[1] + fxMul(radius, sine),
                                        middle[2]};
                    beam(*ref, 0, last, next, width);
                    for (int k = 0; k < 3; ++k)
                        last[k] = next[k];
                }
            }
            else if (beamThrown(record, length))
                lightning(*ref, from, to, width, noise / 12 + 1);
            else
            {
                // Its picture once every hundred units, as the game has it,
                // moving along at its scroll (record.speed: pictures a
                // second; the time, the frame's).
                int repeats = (length + 50) / 100;
                repeats = repeats < 1 ? 1 : (repeats > kMostRepeats ? kMostRepeats : repeats);
                // (Sixty blanks a second: a sixtieth is 69905 / 2^22.)
                const std::int64_t moved = static_cast<std::int64_t>(Global::drawClock()) * record.speed;
                const int phase = static_cast<int>(((moved * 69905) >> 22) & 0xFFF);
                repeatedBeam(*ref, 0, from, to, width, repeats, phase);
            }
        }
    
    }

    /// A tripmine's beam: the game's blue-green, thin and faint.
    void EffectDraw::drawMine(int i)
    {
        const ActorState &mine = game.actors.states[i];
        if (const SpriteRef *ref = sprite(CommonSprite::Beam, 14, RGB15(0, 26, 24)))
            beam(*ref, 0, mine.pos, mine.goal, 12);
    }

    void EffectDraw::drawGlow(int n)
    {
        // Brought a little towards the eye, clear of the model.
        const Glow &g = glows_[n];
        if (const SpriteRef *ref = sprite(CommonSprite::Glow, g.alpha, g.colour))
        {
            const fx at[3] = {g.at[0] - camera.forward[0] * 4, g.at[1] - camera.forward[1] * 4,
                              g.at[2] - camera.forward[2] * 4};
            picture(*ref, 0, at, camera.right, camera.up, g.half, g.half);
        }
    
    }

    void EffectDraw::drawShot(int n)
    {
        const Projectile &shot = game.actors.shots[n];
        static const std::int32_t kEast[3] = {kFxOne, 0, 0}, kNorth[3] = {0, kFxOne, 0};
        (void)kEast;
        (void)kNorth;
        if (!shot.active)
            return;
        // (Drawn as its model, where the map has one and it is in memory:
        // ModelDraw. A tripmine's beam is drawn here all the same.)
        const int model = game.thrownModel(shot);
        const bool modelled = model >= 0 && model < game.actors.modelCount && game.actors.models[model].header != nullptr;
#if HLDS_WITH(OPFOR)
        // (A gonome's guts: a bullsquid's spit to look at.)
        if (shot.kind == kShotSpit || shot.kind == kShotMommaSpit || shot.kind == kShotGuts)
#else
        if (shot.kind == kShotSpit || shot.kind == kShotMommaSpit)
#endif
        {
            // (Big momma's is a glob of it, five times the size.)
#if HLDS_WITH(HUNGER)
            // (They Hunger's megasquid's, twice: `sprite` is who spat it.)
            const int size = shot.kind == kShotMommaSpit ? 24
                             : shot.kind == kShotSpit && shot.sprite < game.actors.count &&
                                       megaSquid(game.actors.states[shot.sprite])
                                 ? 14
                                 : 7;
#else
            const int size = shot.kind == kShotMommaSpit ? 24 : 7;
#endif
            if (const SpriteRef *ref = sprite(CommonSprite::Spit, 31))
                picture(*ref, static_cast<int>(Global::drawClock() / 4 % ref->frames), shot.pos, camera.right,
                        camera.up, size, size);
            else
            {
                look(31, 0, RGB15(12, 28, 6));
                square(shot.pos, camera.right, camera.up, 4);
            }
        }
        else if (shot.kind == kShotGib && shot.sprite != 0xFFFF)
        {
            // Something thrown out that is a sprite (sparks, embers): about
            // where it lies, not 18 units over it in the middle of the box
            // it moves as.
            const fx at[3] = {shot.pos[0], shot.pos[1], shot.pos[2] - kCrouchedFeet};
            if (const SpriteRef *ref = sprite(shot.sprite, 31, 0x7FFF))
                picture(*ref, static_cast<int>(Global::drawClock() / 4 % ref->frames), at, camera.right,
                        camera.up, ref->worldWidth / 4 + 1, ref->worldHeight / 4 + 1);
        }
        else if (shot.kind == kShotBolt)
        {
            if (modelled)
                return;
            // A crossbow's bolt: a short dark line along the way it goes.
            const fx speed = fxLength(shot.velocity);
            if (speed > 0)
            {
                fx tail[3];
                for (int i = 0; i < 3; ++i)
                    tail[i] = shot.pos[i] - static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) * 16) / (speed >> kFxShift > 0 ? speed >> kFxShift : 1));
                if (const SpriteRef *ref = sprite(CommonSprite::Beam, 31, RGB15(12, 8, 4)))
                    beam(*ref, 0, tail, shot.pos, 2);
            }
        }
#if HLDS_WITH(OPFOR)
        else if (shot.kind >= kShotFirstOpFor && shot.kind != kShotPenguin) // (a penguin: a snark's, below)
        {
            if (isDSiMode())
                opforShot(shot);
        }
#endif
#if HLDS_WITH(HUNGER)
        else if (shot.kind == kShotFlame)
        {
            // They Hunger's flame: its sprite (the game's TE_PROJECTILE of
            // sprites/fthrow.spr), as big as it is, turned to the eye, through
            // its frames as it flies.
            if (const SpriteRef *ref = sprite(CommonSprite::Flame, 31))
            {
                const int age = hunger::flame::kFlyMs - shot.leftMs;
                // (age * frames / 1100, as a multiply.)
                const int frame = (age * ref->frames * 59) >> 16;
                picture(*ref, frame, shot.pos, camera.right, camera.up, ref->worldWidth / 2, ref->worldHeight / 2);
            }
        }
#endif
        else if (shot.kind == kShotHeadBall || shot.kind == kShotZapBall)
        {
            // A controller's ball of energy: a glow, the head ball the
            // larger (HlAliens.hpp).
            const int size = shot.kind == kShotHeadBall ? 12 : 8;
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, 31, RGB15(31, 24, 12)))
                picture(*ref, static_cast<int>(Global::drawClock() / 4 % ref->frames), shot.pos, camera.right,
                        camera.up, size, size);
            else
            {
                GFX_TEX_FORMAT = 0;
                look(31, 0, RGB15(31, 24, 12));
                square(shot.pos, camera.right, camera.up, size / 2);
            }
        }
        else if (shot.kind == kShotMine)
        {
            // A tripmine the player put on a wall, and its beam once it is on.
            if (!modelled)
            {
                GFX_TEX_FORMAT = 0;
                look(31, 0, RGB15(8, 10, 9));
                square(shot.pos, camera.right, camera.up, 3);
            }
            if (shot.sprite == 1)
            {
                fx end[3];
                for (int i = 0; i < 3; ++i)
                    end[i] = shot.pos[i] + static_cast<fx>((static_cast<std::int64_t>(shot.velocity[i]) * kMineRange *
                                                            shot.leftMs) >> kFractionShift);
                if (const SpriteRef *ref = sprite(CommonSprite::Beam, 14, RGB15(0, 26, 24)))
                    beam(*ref, 0, shot.pos, end, 12);
            }
        }
        else
        {
            // A grenade, a satchel charge, a snark; or something thrown out,
            // a dark scrap of it.
            if (modelled)
                return;
            GFX_TEX_FORMAT = 0;
            const std::uint16_t colour = shot.kind == kShotGib       ? RGB15(7, 6, 5)
                                         : shot.kind == kShotSatchel ? RGB15(9, 7, 4)
                                         : shot.kind == kShotSnark || shot.kind == kShotSnarkFoe ? RGB15(16, 6, 4)
                                                                     : RGB15(6, 9, 5);
            look(31, 0, colour);
            const int r = shot.kind == kShotSatchel || shot.kind == kShotSnark || shot.kind == kShotSnarkFoe ? 4 : 3;
            // (On the floor, for what moves as a crouched box's middle.)
            const fx at[3] = {shot.pos[0], shot.pos[1],
                              shotMovesAsBox(shot.kind) ? shot.pos[2] - kCrouchedFeet + fxFromInt(r) : shot.pos[2]};
            square(at, camera.right, camera.up, r);
        }
    
    }

    void EffectDraw::drawEffect(int n)
    {
        const Effect &effect = game.actors.effects[n];
        static const std::int32_t kEast[3] = {kFxOne, 0, 0}, kNorth[3] = {0, kFxOne, 0};
        if (effect.kind == 0 || effect.wholeMs <= 0)
            return;
        // How far through its moment it is, in 32nds, and how much of it
        // is left to see (the hardware's alpha: 1 to 31).
        const int gone = ((effect.wholeMs - effect.leftMs) * 32) / effect.wholeMs;
        const int left = 31 - gone > 1 ? 31 - gone : 1;
        switch (effect.kind)
        {
        case kEffectBolt:
            // (A slave's is green; a live wire's, size 1, white; the
            // displacer's ball's, its own.)
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
            if (const SpriteRef *ref =
                    sprite(CommonSprite::Lightning, 31,
                           effect.colour != 0x7FFF ? effect.colour
                           : effect.size == 1      ? RGB15(31, 31, 31)
                                                   : RGB15(14, 31, 14)))
#else
            if (const SpriteRef *ref = sprite(CommonSprite::Lightning, 31,
                                              effect.size == 1 && fullGuest() ? RGB15(31, 31, 31) : RGB15(14, 31, 14)))
#endif
            {
                lightning(*ref, effect.a, effect.b, 5 * 16, 6);
            }
            else
            {
                // Two strips crossed, so that it has width from anywhere.
                look(31, 0, RGB15(14, 31, 14));
                strip(effect.a, effect.b, camera.up, 2);
                strip(effect.a, effect.b, camera.right, 2);
            }
            break;
        case kEffectTracer:
        {
            // A line a pixel wide (a triangle with two corners the same).
            const fx d[3] = {effect.b[0] - effect.a[0], effect.b[1] - effect.a[1], effect.b[2] - effect.a[2]};
            const int length = fxToInt(fxLength(d));
            GFX_TEX_FORMAT = 0;
            if (length < 64)
            {
                // Short: a spark thrown off where a round struck, in the
                // sparks' colour, fading.
                look(left, freshId(), kSparkColour);
                GFX_BEGIN = GL_TRIANGLES;
                corner(effect.a);
                corner(effect.b);
                corner(effect.b);
                break;
            }
            // The game's tracer (R_TracerEffect): from 20 to 39 units out,
            // flying at 6000 units a second, a streak ahead of it of 0.8 of a
            // tenth of a second of its speed (480 units; less at its end),
            // in (102, 102, 51) added -- here its hue, at 0.4 of solid.
            // (Its flight's time: the game's, or -- one seen longer than it
            // takes to fly, tracerAdd -- that, spread over its moment.)
            const int life = length / 6;
            const int gone = life >= effect.wholeMs ? effect.wholeMs - effect.leftMs
                                                    : (effect.wholeMs - effect.leftMs) * life / effect.wholeMs;
            const int out = 20 + (n * 7) % 20 + gone * 6;
            const int flying = life - gone; // ms left
            if (out >= length || flying <= 0)
                break;
            int ahead = out + (flying < 100 ? flying : 100) * 24 / 5;
            ahead = ahead > length ? length : ahead;
            // (How far along, of 4096: one divide each, in 32 bits.)
            const int along0 = out * 4096 / length, along1 = ahead * 4096 / length;
            fx from[3], to[3];
            for (int k = 0; k < 3; ++k)
            {
                from[k] = effect.a[k] + static_cast<fx>((static_cast<std::int64_t>(d[k]) * along0) >> 12);
                to[k] = effect.a[k] + static_cast<fx>((static_cast<std::int64_t>(d[k]) * along1) >> 12);
            }
            look(12, freshId(), RGB15(31, 31, 16));
            GFX_BEGIN = GL_TRIANGLES;
            corner(from);
            corner(to);
            corner(to);
            break;
        }
        case kEffectBeam:
            // The gauss's and the egon's: in their colours, fading out.
            if (const SpriteRef *ref = sprite(CommonSprite::Beam, left, effect.colour))
                beam(*ref, static_cast<int>(Global::drawClock() / 2 % (ref->frames > 0 ? ref->frames : 1)), effect.a,
                     effect.b, effect.size * 16);
            break;
        case kEffectEgon:
            egon(effect);
            break;
#if HLDS_WITH(OPFOR)
        case kEffectTongue:
        {
            // The barnacle grapple's tongue: out of the hand that holds it
            // (its first attachment) to its tip, drawn as it is (the game's
            // beam of tongue.spr, 16 tenths wide, solid). A map cooked
            // before it had the picture: the beam's, in its pink.
            fx from[3] = {effect.b[0], effect.b[1], effect.b[2]};
            modelDraw.heldMuzzle(0, from);
            const bool own = commonSpriteHere(CommonSprite::Tongue);
            if (const SpriteRef *ref = sprite(own ? CommonSprite::Tongue : CommonSprite::Beam, own ? 31 : 20,
                                              own ? 0x7FFF : RGB15(25, 12, 14)))
                beam(*ref, 0, from, effect.a, 16 * 16 / 20);
            break;
        }
#endif
        case kEffectMuzzle:
            if (const SpriteRef *ref = sprite(CommonSprite::Muzzle, 31))
                picture(*ref, jitter(8) & 1, effect.a, camera.right, camera.up, 9, 9);
            break;
        case kEffectBurst:
            if (const SpriteRef *ref = sprite(CommonSprite::Explosion, 31))
            {
                // (The fireball rises a little as it burns out.)
                const fx at[3] = {effect.a[0], effect.a[1], effect.a[2] + fxFromInt(8 + gone / 2)};
                const int half = effect.size / 2 + (effect.size * gone) / 128;
                picture(*ref, (ref->frames * gone) / 32, at, camera.right, camera.up, half, half);
            }
            else
            {
                look(left > 24 ? 24 : left, 40, RGB15(31, 24, 8));
                square(effect.a, camera.right, camera.up, 16 + (effect.size * gone) / 32);
            }
            break;
        case kEffectRing:
            // Flat on the ground, spreading. (The displacer's ball's in
            // its own colour.)
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
            if (const SpriteRef *ref =
                    sprite(CommonSprite::Shock, left, effect.colour != 0x7FFF ? effect.colour : RGB15(18, 24, 31)))
#else
            if (const SpriteRef *ref = sprite(CommonSprite::Shock, left, RGB15(18, 24, 31)))
#endif
            {
                const int half = 16 + (effect.size * gone) / 32;
                picture(*ref, 0, effect.a, kEast, kNorth, half, half);
            }
            else
            {
                look(left > 16 ? 16 : left, 41, RGB15(16, 22, 31));
                square(effect.a, kEast, kNorth, 16 + (effect.size * gone) / 32);
            }
            break;
        case kEffectSplat:
            if (const SpriteRef *ref = sprite(CommonSprite::Spit, left))
                picture(*ref, ref->frames - 1, effect.a, camera.right, camera.up, effect.size / 2 + 4,
                        effect.size / 2 + 4);
            break;
        case kEffectBlood:
            if (const SpriteRef *ref =
                    sprite(CommonSprite::Blood, 31, effect.size ? RGB15(24, 26, 4) : RGB15(31, 3, 3)))
            {
                // (The red a little larger: the sprite is grey, and red
                // through grey is a third as bright as yellow through it.)
                const int half = effect.size ? 10 : 13;
                picture(*ref, (ref->frames * gone) / 32, effect.a, camera.right, camera.up, half, half);
            }
            break;
        case kEffectSmoke:
        {
            // The game's smoke: nothing while it waits, then the sprite's
            // frames once through as it rises, in its grey. The DS keeps
            // few of its frames, so each is blended into the next by the
            // polygons' alpha: the next comes up over it to the halfway
            // point, then it goes from under the next -- never thinner
            // than either. (The next is under the number after this one.)
            const int into = effect.wholeMs - effect.leftMs - effect.sprite;
            const int shown = effect.wholeMs - effect.sprite;
            if (into < 0 || shown <= 0)
                break;
            if (const SpriteRef *ref = sprite(CommonSprite::Smoke, 31, effect.colour))
            {
                const int t = (into * 32) / shown;
                const fx at[3] = {effect.a[0] + (effect.b[0] - effect.a[0]) / 32 * t,
                                  effect.a[1] + (effect.b[1] - effect.a[1]) / 32 * t,
                                  effect.a[2] + (effect.b[2] - effect.a[2]) / 32 * t};
                const int half = (ref->worldWidth * effect.size) / 20;
                const int tall = half * ref->worldHeight / (ref->worldWidth ? ref->worldWidth : 1);
                // Where it is among the frames, in 256ths: the first at the
                // start, the last at the end.
                const int place = ref->frames > 1 ? (into * (ref->frames - 1) * 256) / shown : 0;
                const int frame = place >> 8, step = place & 255;
                const int stays = (256 - step) * 62 >> 8, comes = step * 62 >> 8;
                if (frame + 1 >= ref->frames || comes < 1)
                {
                    picture(*ref, frame, at, camera.right, camera.up, half, tall);
                    break;
                }
                if (stays >= 1)
                {
                    look(stays > 31 ? 31 : stays, freshId(), effect.colour);
                    picture(*ref, frame, at, camera.right, camera.up, half, tall);
                }
                look(comes > 31 ? 31 : comes, nextId(freshId()), effect.colour);
                picture(*ref, frame + 1, at, camera.right, camera.up, half, tall);
                extraIds = 1;
            }
            break;
        }
        case kEffectSparks:
            if (isDSiMode())
                sparks(effect, sparkPlan[n]);
            break;
        case kEffectGrit:
            grit(effect);
            break;
        case kEffectGlow:
        {
            // A glow left where something struck, when the 2D engine has
            // not got it (GlowLayer): the common glow, whole, then fading;
            // brought a little towards the eye, off its wall.
            const int fading = effect.leftMs < kGlowFadeMs ? (effect.leftMs > 0 ? effect.leftMs : 0) : kGlowFadeMs;
            const int alpha = static_cast<int>(effect.sprite) * fading / kGlowFadeMs;
            if (alpha < 1)
                break;
            if (const SpriteRef *ref = sprite(CommonSprite::Glow, alpha, effect.colour))
            {
                fx at[3];
                for (int k = 0; k < 3; ++k)
                    at[k] = effect.a[k] - camera.forward[k] * 2;
                picture(*ref, 0, at, camera.right, camera.up, effect.size, effect.size);
            }
            break;
        }
        case kEffectSprite:
            if (const SpriteRef *ref = sprite(effect.sprite, 31, effect.colour))
            {
                const int half = effect.size >= 0 ? effect.size / 2 : (ref->worldWidth * -effect.size) / 32;
                const fx at[3] = {effect.a[0] + (effect.b[0] - effect.a[0]) / 32 * gone,
                                  effect.a[1] + (effect.b[1] - effect.a[1]) / 32 * gone,
                                  effect.a[2] + (effect.b[2] - effect.a[2]) / 32 * gone};
                picture(*ref, (ref->frames * gone) / 32, at, camera.right, camera.up, half,
                        half * ref->worldHeight / (ref->worldWidth ? ref->worldWidth : 1));
            }
            break;
        default:
            break;
        }
    
    }
} // namespace hlrt
