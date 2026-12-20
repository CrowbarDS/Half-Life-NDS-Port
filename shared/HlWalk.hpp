#pragma once

// Walking: how anything with legs gets about.
//
// A step is the game's own: allowed if, lifted a stair's height, nothing is
// in the way, and there is floor under where it ends. A walk to somewhere is
// straight there when every step of that can be made, and otherwise from
// path node to path node, by a route found when it is needed over the
// map's links as they are then (pathStep).
//
// Monsters chase with this (HlMonsters.hpp), and people sent somewhere by a
// script walk there with it (HlLogic.hpp).
//
// The lines that seeing and shooting use are in HlMovers.hpp, where the
// player's own movement can reach them too.
//
// std-only and inline: the host tests run it.

#include "HlGameBuild.hpp"
#include "HlFullGuest.hpp"
#include "HlActors.hpp"
#include "HlPlayerMove.hpp"
#include "HlUi.hpp"

namespace hldata
{
    /// How long a step of a walk test is.
    inline constexpr fx kWalkStep = fxFromInt(16);

    // ------------------------------------------------------------ marks

    inline constexpr std::uint16_t kMarkShot = 3 | 3 << 5 | 3 << 10;    ///< a hole: nearly black
    inline constexpr std::uint16_t kMarkBlood = 10 | 1 << 5 | 1 << 10; ///< dried dark, as the game's is on a wall
    inline constexpr std::uint16_t kMarkAlien = 13 | 14 << 5 | 2 << 10; ///< a dull yellow, not a bright one
    inline constexpr std::uint16_t kMarkSoot = 2 | 2 << 5 | 2 << 10;
    /// A wall's own cracks and dents (the map's): thin and faint in the
    /// game, which a picture this small cannot be -- so not black either.
    inline constexpr std::uint16_t kMarkWall = 11 | 11 << 5 | 10 << 10;
    inline constexpr std::uint16_t kMarkCrack = 26 | 28 << 5 | 29 << 10; ///< glass, cracked: pale

    /// Specks off the wall at `at`, which faces `normal`: `count` of them,
    /// thrown off it and falling, in `colour`. Their chances from `seed`
    /// if given, else from where (lookRoll: never the monsters' own).
    inline void specksAdd(ActorWorld &a, const fx *at, const fx *normal, int count, std::uint16_t colour, int speed = 90,
                          std::uint32_t *seed = nullptr)
    {
        std::uint32_t own = lookRoll(a, at, colour);
        std::uint32_t &roll = seed != nullptr ? *seed : own;
        for (int n = 0; n < count; ++n)
        {
            fx from[3], velocity[3];
            for (int k = 0; k < 3; ++k)
            {
                roll = roll * 1664525u + 1013904223u;
                const int stray = static_cast<int>((roll >> 10) % static_cast<std::uint32_t>(speed + 1)) - speed / 2;
                from[k] = at[k] + normal[k]; // (a unit clear of the wall)
                velocity[k] = normal[k] * (speed / 2) + fxFromInt(stray);
            }
            velocity[2] += fxFromInt(speed / 3);
            Piece &speck = pieceAdd(a, kPieceSpeck, from, velocity, 180 + static_cast<int>((roll >> 9) % 120), roll);
            speck.half = 1;
            speck.colour = colour;
        }
    }

    /// Leave a mark (decalAdd) where a trace stopped, at `at` on the brush
    /// entity `mover` (-1: the world). On a brush that moves it is kept from
    /// where the brush is, and goes with it -- a door, a train, a lift; on
    /// one that turns (a door on hinges, a fan) it would be left in the
    /// air, so there is none.
    /// Where `at` is from brush entity `mover`, as a mark on it is kept
    /// (`local`). False for one that turns: a mark on it would be left in
    /// the air, so there is none.
    [[gnu::noinline]] inline bool markLocal(const MoveWorld &world, int mover, const fx *at, fx *local)
    {
        if (world.brushes == nullptr || world.movers == nullptr || mover < 0 || mover >= world.moverCount)
            return false;
        const Brush &brush = world.brushes[mover];
        if (brush.flags & kBrushHasPivot)
            return false;
        // (Where the brush is, as its BrushState has it: a box's own space
        // is centred on it -- logicPlaceBrushTurned.)
        const MoverHull &hull = world.movers[mover];
        const bool box = moverIsBox(hull);
        for (int k = 0; k < 3; ++k)
        {
            fx pos = hull.origin[k];
            if (box)
                pos -= (fxFromInt(brush.mins[k]) + fxFromInt(brush.maxs[k])) / 2 - brush.origin[k];
            local[k] = at[k] - pos;
        }
        return true;
    }

    /// How large a mark at `at`, facing `normal`, on `mover` (-1 the world),
    /// can be and still lie on what it is on: `half`, three quarters of it
    /// or half of it, the first whose four corners are all on that surface;
    /// 0 if none is. A mark is one square, never cut to the faces under it:
    /// one hanging past an edge would be seen in the air beside it, where a
    /// low look draws it without the depth test (drawDecals).
    inline int markFit(const MoveWorld &world, int mover, const fx *at, const fx *normal, int half)
    {
        fx u[3];
        if (!markAcross(normal, u))
            return 0;
        const fx v[3] = {(normal[1] * u[2] - normal[2] * u[1]) >> 12, (normal[2] * u[0] - normal[0] * u[2]) >> 12,
                         (normal[0] * u[1] - normal[1] * u[0]) >> 12};
        const int sizes[3] = {half, half * 3 >> 2, half >> 1};
        for (const int size : sizes)
        {
            if (size < 1)
                break;
            bool fits = true;
            for (int corner = 0; corner < 4 && fits; ++corner)
            {
                const int su = corner & 1 ? size : -size;
                const int sv = corner & 2 ? size : -size;
                fx c[3], from[3], to[3];
                for (int i = 0; i < 3; ++i)
                {
                    c[i] = at[i] + u[i] * su + v[i] * sv;
                    from[i] = c[i] + normal[i] * 2;
                    to[i] = c[i] - normal[i] * 2;
                }
                // On it: the same thing met, facing the same way (to within
                // 8 degrees), within a unit of its plane.
                fx hit[3], facing[3];
                int on = -1;
                if (!traceShotWall(world, from, to, hit, facing, &on, true, true) || on != mover)
                {
                    fits = false;
                    break;
                }
                const fx along = (facing[0] * normal[0] + facing[1] * normal[1] + facing[2] * normal[2]) >> 12;
                const fx off = ((hit[0] - at[0]) * (normal[0] >> 4) + (hit[1] - at[1]) * (normal[1] >> 4) +
                                (hit[2] - at[2]) * (normal[2] >> 4)) >> 8;
                fits = along >= 4056 && off <= kFxOne && off >= -kFxOne;
            }
            if (fits)
                return size;
        }
        return 0;
    }

    [[gnu::noinline]] inline void markOn(ActorWorld &a, const MoveWorld &world, int mover, std::uint8_t picture,
                                         const fx *at, const fx *normal, int half, std::uint16_t colour)
    {
        const bool onBrush = mover >= 0 && world.brushes != nullptr && world.movers != nullptr && mover < world.moverCount;
        fx local[3];
        if (onBrush && !markLocal(world, mover, at, local))
            return;
        // (As large as what it is on has room for; none, on what has room
        // for none of it.)
        const int fit = markFit(world, onBrush ? mover : -1, at, normal, half);
        if (fit == 0)
            return;
        decalAdd(a, picture, onBrush ? local : at, normal, fit, colour, onBrush ? mover : -1);
    }

    /// One of `count` pictures from `first`, for a mark at `at`: from where
    /// (lookRoll), the monsters' chances untouched.
    inline std::uint8_t markPick(const ActorWorld &a, const fx *at, std::uint8_t first, int count, std::uint32_t salt)
    {
        return static_cast<std::uint8_t>(first + (lookRoll(a, at, 0x3A7Cu + salt) >> 12) % static_cast<std::uint32_t>(count));
    }

    /// A shot (or, with `blow`, a swing) has landed on the world at the end
    /// of the line from `start` towards `end`: its hole and its dust (none
    /// on the sky, which it still lands on). False if the line lands on
    /// nothing. Where, if asked:
    /// `atOut`, `normalOut` and the brush entity it is on, `mover` (-1 the
    /// world). `hole` false: no hole (a tracer's), the dust and the rest yes.
    inline bool markShot(ActorWorld &a, const MoveWorld &world, const fx *start, const fx *end, bool blow,
                         fx *atOut = nullptr, fx *normalOut = nullptr, int *mover = nullptr, bool hole = true)
    {
        fx at[3], normal[3];
        int on = -1;
        if (!traceShotWall(world, start, end, at, normal, &on, true))
            return false;
        if (mover != nullptr)
            *mover = on;
        for (int k = 0; atOut != nullptr && k < 3; ++k)
        {
            atOut[k] = at[k];
            normalOut[k] = normal[k];
        }
        // (The sky: landed, and heard, but no hole and no dust on it.)
        if (on < 0 && onSky(world, at, normal))
            return true;
        // (The game's: one of its five holes, for a bullet and for a blow
        // alike -- DecalGunshot, the crowbar's too. Which, from where: the
        // monsters' chances are drawn as many times as they ever were.)
        if (blow)
        {
            markOn(a, world, on, markPick(a, at, kDecalShot, kDecalShots, 1), at, normal, decalHalf(kDecalShot),
                   kMarkShot);
            specksAdd(a, at, normal, 2, static_cast<std::uint16_t>(13 | 13 << 5 | 13 << 10), 60);
        }
        else
        {
            a.seed = a.seed * 1664525u + 1013904223u;
            if (hole)
                markOn(a, world, on, markPick(a, at, kDecalShot, kDecalShots, 2), at, normal, decalHalf(kDecalShot),
                       kMarkShot);
            specksAdd(a, at, normal, 3, static_cast<std::uint16_t>(15 | 15 << 5 | 14 << 10));
        }
        return true;
    }

    /// How many blood marks a wound of `damage` leaves, and how far off its
    /// shot's way each is thrown (Q12): the game's TraceBleed -- one under
    /// 10, two under 25, else four; a tenth, a fifth, three tenths.
    constexpr int bleedCount(int damage)
    {
        return damage < 10 ? 1 : (damage < 25 ? 2 : 4);
    }
    constexpr fx bleedNoise(int damage)
    {
        return damage < 10 ? kFxOne / 10 : (damage < 25 ? kFxOne / 5 : kFxOne * 3 / 10);
    }
    /// How far behind a wound its blood is looked for (units): TraceBleed's.
    inline constexpr int kBleedReach = 172;

    /// Blood, from a wound at `from` made by something travelling `along`
    /// (Q12, unit), of `damage` (after the hit's own multiplier, as the
    /// game's): as the game's TraceBleed, bleedCount lines on along the shot,
    /// each a little off it (bleedNoise, every way), as far as kBleedReach;
    /// where one meets a wall or a floor, one of the six stains there, as
    /// large as its picture. Returns how many were left. (The monsters'
    /// chances are drawn once, as they always were: the rest is lookRoll's.)
    inline int markBlood(ActorWorld &a, const MoveWorld &world, const fx *from, const fx *along, bool alien, int damage)
    {
        a.seed = a.seed * 1664525u + 1013904223u;
        if (damage <= 0)
            return 0;
        const int count = bleedCount(damage);
        const fx noise = bleedNoise(damage);
        HL_DIAG(bleed, diag::Bleed{from, along, damage, count});
        int left = 0;
        for (int n = 0; n < count; ++n)
        {
            std::uint32_t roll = lookRoll(a, from, 0xB1EEDu + static_cast<std::uint32_t>(n) * 0x9E3779B9u);
            fx to[3];
            for (int k = 0; k < 3; ++k)
            {
                roll = roll * 1664525u + 1013904223u;
                const fx off = static_cast<fx>((roll >> 8) % static_cast<std::uint32_t>(2 * noise + 1)) - noise;
                to[k] = from[k] + (along[k] + off) * kBleedReach;
            }
            fx at[3], normal[3];
            int on = -1;
            if (!traceShotWall(world, from, to, at, normal, &on, true, true))
                continue;
            roll = roll * 1664525u + 1013904223u;
            const std::uint8_t picture = static_cast<std::uint8_t>(
                (alien ? kDecalAlien : kDecalBlood) + (roll >> 12) % (alien ? kDecalAliens : kDecalBloods));
            markOn(a, world, on, picture, at, normal, decalHalf(picture), alien ? kMarkAlien : kMarkBlood);
            ++left;
        }
        return left;
    }

    /// One stain where the line from `from` to `to` meets a wall, if it
    /// does (the game's UTIL_BloodDecalTrace at the end of a line of its
    /// own): one of the six, as large as its picture.
    inline bool markBloodLine(ActorWorld &a, const MoveWorld &world, const fx *from, const fx *to, bool alien)
    {
        fx at[3], normal[3];
        int on = -1;
        if (!traceShotWall(world, from, to, at, normal, &on, true, true))
            return false;
        const std::uint8_t picture =
            markPick(a, at, alien ? kDecalAlien : kDecalBlood, alien ? kDecalAliens : kDecalBloods, 5);
        markOn(a, world, on, picture, at, normal, decalHalf(picture), alien ? kMarkAlien : kMarkBlood);
        return true;
    }

    /// ... and under something at `at` that has died, or come apart, or
    /// landed in pieces: a stain on the floor, if there is floor within
    /// `drop` units.
    inline bool markFloor(ActorWorld &a, const MoveWorld &world, const fx *at, int drop, std::uint8_t picture, int half,
                          std::uint16_t colour, int up = 4)
    {
        const fx from[3] = {at[0], at[1], at[2] + fxFromInt(up)};
        const fx to[3] = {at[0], at[1], at[2] - fxFromInt(drop)};
        fx on[3], normal[3];
        int mover = -1;
        if (!traceShotWall(world, from, to, on, normal, &mover, true, true))
            return false;
        markOn(a, world, mover, picture, on, normal, half, colour);
        return true;
    }

    /// A blast at `at`: its scorch on the floor under it (or the nearest
    /// wall straight down), and what it throws up. Or, with `line` (from,
    /// then to: six values), on what that line meets, and none if it meets
    /// nothing -- the line a grenade's blast was put off its face by
    /// (blastSpot), as the game marks it: under one that lay still, where
    /// one that flew hit, the wall behind a tripmine.
    inline void markBlast(ActorWorld &a, const MoveWorld &world, const fx *at, int size, const fx *line = nullptr)
    {
        // (The game's: from 8 over it to 40 under -- CGrenade::Detonate,
        // env_explosion; one of its two scorches, as large as its picture
        // whatever the blast. `size` is the blast's, for the dust.)
        (void)size;
        const fx under[3] = {at[0], at[1], at[2] + fxFromInt(8)};
        const fx down[3] = {at[0], at[1], at[2] - fxFromInt(40)};
        const fx *from = line != nullptr ? line : under;
        const fx *to = line != nullptr ? line + 3 : down;
        fx on[3], normal[3];
        int mover = -1;
        if (!traceShotWall(world, from, to, on, normal, &mover, true, true))
            return;
        const std::uint8_t picture = markPick(a, on, kDecalScorch, kDecalScorches, 3);
        markOn(a, world, mover, picture, on, normal, decalHalf(picture), kMarkSoot);
        specksAdd(a, on, normal, 5, static_cast<std::uint16_t>(6 | 5 << 5 | 4 << 10), 220);
    }

    /// The small things in flight, for `ms` more milliseconds: they fall,
    /// turn, land (bouncing once, then lying) and are gone when their time
    /// is up. Returns which casings rang on the floor this time: bit 0 a
    /// brass one (or a can), bit 1 a shotgun's. `shard`: one shard that
    /// landed this time and is heard landing -- the game's one landing in
    /// six (by how it is turned, not by a chance drawn) -- or -1; `shardSpeed`
    /// how fast it came down.
    inline int piecesTick(ActorWorld &a, const MoveWorld &world, int ms, int *shard = nullptr, fx *shardSpeed = nullptr)
    {
        int rang = 0;
        if (shard != nullptr)
            *shard = -1;
        for (Piece &piece : a.pieces)
        {
            if (piece.kind == 0)
                continue;
            piece.leftMs -= ms;
            if (piece.leftMs <= 0)
            {
                piece.kind = 0;
                continue;
            }
            if (pieceLanded(piece) >= 2)
                continue; // it lies where it fell
            piece.spin = static_cast<std::uint16_t>(piece.spin + piece.spinRate * ms);
            piece.velocity[2] -= static_cast<fx>((static_cast<std::int64_t>(fxFromInt(800)) * piece.weight * ms) / 256000);
            // (What drifts -- a ceiling tile's pieces -- does not fall
            // faster than a leaf.)
            if (piece.weight < 128 && piece.velocity[2] < -fxFromInt(120))
                piece.velocity[2] = -fxFromInt(120);
            fx to[3];
            for (int i = 0; i < 3; ++i)
                to[i] = piece.pos[i] + fxTimesMs(piece.velocity[i], ms);
            // (Specks are too many and too brief to be worth a line each.)
            if (piece.kind == kPieceSpeck)
            {
                for (int i = 0; i < 3; ++i)
                    piece.pos[i] = to[i];
                continue;
            }
            const Shot shot = traceShot(world, piece.pos, to);
            if (shot.fraction >= kFractionOne)
            {
                for (int i = 0; i < 3; ++i)
                    piece.pos[i] = to[i];
                continue;
            }
            // Landed on something: up off it again once, at a third of the
            // speed, then it lies. (Which way the thing faces is not asked:
            // what a shard lands on is nearly always a floor.)
            ++piece.bounces;
#if HLDS_WITH(OPFOR)
            // (The M249's case and link ring as brass.)
            if ((piece.kind == kPieceShell || piece.kind == kPieceCan || piece.kind == kPieceSawShell ||
                 piece.kind == kPieceSawLink) &&
                pieceLanded(piece) == 1)
#else
            if ((piece.kind == kPieceShell || piece.kind == kPieceCan) && pieceLanded(piece) == 1)
#endif
                rang |= 1;
            else if (piece.kind == kPieceShotShell && pieceLanded(piece) == 1)
                rang |= 2;
            const fx speed = piece.velocity[2] < 0 ? -piece.velocity[2] : piece.velocity[2];
            if (piece.kind == kPieceShard && shard != nullptr && *shard < 0 && pieceMaterial(piece) >= 0 &&
                ((piece.spin >> 8) * 6 >> 8) == 0)
            {
                *shard = static_cast<int>(&piece - a.pieces);
                if (shardSpeed != nullptr)
                    *shardSpeed = speed;
            }
            if (pieceLanded(piece) >= 2 || speed < fxFromInt(60))
            {
                // It lies: and what lies is gone in a third of the time it
                // had left (a floor of things lying is a floor of polygons).
                piece.bounces = static_cast<std::uint8_t>((piece.bounces & ~3) | 2);
                piece.velocity[0] = piece.velocity[1] = piece.velocity[2] = 0;
                piece.leftMs = piece.leftMs / 3 < 300 ? (piece.leftMs < 300 ? piece.leftMs : 300) : piece.leftMs / 3;
                continue;
            }
            piece.velocity[0] /= 3;
            piece.velocity[1] /= 3;
            piece.velocity[2] = speed / 3;
            piece.spinRate = static_cast<std::int16_t>(piece.spinRate / 2);
        }
        return rang;
    }

    inline bool pointToFloor(const MoveWorld &world, fx *pos, fx down)
    {
        const fx from[3] = {pos[0], pos[1], pos[2] + fxFromInt(1)};
        const fx to[3] = {pos[0], pos[1], pos[2] - down};
        const Shot shot = traceShot(world, from, to);
        if (shot.fraction <= 0 || shot.fraction >= kFractionOne)
            return false;
        fx z = from[2] - static_cast<fx>((static_cast<std::int64_t>(from[2] - to[2]) * shot.fraction) >>
                                         kFractionShift);
        // (A brush is met as the box a crouching person cannot enter, half
        // that person's height above where it is -- unless the shot knows
        // the brush's own box, and met that: then where it met is the top.
        // ba_canal2's sitting scientist sank 18 into his func_wall floor.)
        if (shot.mover >= 0 && (world.brushes == nullptr || world.models == nullptr))
            z -= kCrouchedFeet;
        if (z < pos[2])
            pos[2] = z;
        return true;
    }

    // ------------------------------------------------------------- walking

    /// How far off its middle the engine's hull is for a monster narrower
    /// than it, along x and along y: SV_HullForBsp sets the hull at the
    /// monster's least corner (offset = the hull's mins - its own), so a
    /// headcrab, 24 across in the crouching hull's 32, is traced as a box
    /// from 12 behind its origin to 20 ahead. (Its height starts at its
    /// feet already.)
    inline fx monsterHullShift(std::uint8_t kind)
    {
#ifdef HL_DSL
        // (No kind of a family's is narrower than its hull: none in a library.)
        (void)kind;
        return 0;
#else
        return kind == static_cast<std::uint8_t>(ActorKind::Headcrab) ||
                       kind == static_cast<std::uint8_t>(ActorKind::BabyCrab)
                   ? fxFromInt(4)
                   : 0;
#endif
    }

    /// Whether the engine moves a monster as a point (hull 0, for what is 8
    /// units across or less), of those that walk as the game's monsters do:
    /// the rat, which has no size at all. (A roach, a leech and a snark
    /// move as points their own ways: HlAliens.hpp.)
    inline bool monsterIsPoint(std::uint8_t kind)
    {
#ifdef HL_DSL
        (void)kind; // (none in a library)
        return false;
#else
        return kind == static_cast<std::uint8_t>(ActorKind::Rat);
#endif
    }

    /// monsterHullShift for one actor: its kind's -- or, for They Hunger's
    /// megasquid, whose box (kMegaSquidHalf) is wider than any hull, the
    /// large hull's at that box's least corner: 128 back along x and y.
    template <class Actor>
    inline fx actorHullShift(const Actor &actor)
    {
#if HLDS_WITH(HUNGER) && !defined(HL_DSL)
        if (megaSquid(actor))
            return -fxFromInt(kMegaSquidHalf - 32);
#endif
        return monsterHullShift(actor.kind);
    }

    namespace detail
    {
        /// walkerTrace for a point (monsterIsPoint): at its feet, through the
        /// world and the brushes (tracePoint), and against the others' boxes
        /// at no size of its own (the engine's SV_HullForBox).
        HL_WARM __attribute__((noinline)) Trace pointTrace(const MoveWorld &world, bool small, const fx *start,
                                                            const fx *end)
        {
            const fx lift = small ? kCrouchedFeet : kStandingFeet;
            const fx from[3] = {start[0], start[1], start[2] - lift};
            const fx to[3] = {end[0], end[1], end[2] - lift};
            Trace t = tracePoint(world, from, to);
            traceBoxes(world, from, to, 0, 0, t);
            t.endPos[2] += lift;
            return t;
        }

        /// traceAll for one whose hull is `shift` off its middle along x and y
        /// (monsterHullShift): the world and the brushes with the hull there
        /// (the engine's SV_HullForBsp); the actors' boxes as its own box
        /// meets them, about its middle and of its own width (SV_HullForBox:
        /// no hull there). (Called, not inlined: the walkers are in ITCM, and
        /// few are shifted.)
        HL_WARM __attribute__((noinline)) Trace shiftedTrace(const MoveWorld &world, bool small, const fx *start,
                                                              const fx *end, fx shift)
        {
            const fx from[3] = {start[0] + shift, start[1] + shift, start[2]};
            const fx to[3] = {end[0] + shift, end[1] + shift, end[2]};
            MoveWorld bare = world;
            bare.boxCount = 0;
            bare.boxesOnly = nullptr;
            Trace t = traceAll(bare, small, from, to);
            t.endPos[0] -= shift;
            t.endPos[1] -= shift;
            traceBoxes(world, start, end, kPlayerHalfWidth - shift, kPlayerHalfHeight[small ? 1 : 0], t);
            return t;
        }

        /// Whether the engine's hull is not the walk's own for `kind`: off its
        /// middle (monsterHullShift), or a point (monsterIsPoint).
        inline bool monsterTracedApart(std::uint8_t kind)
        {
            return kind != 0 && (monsterIsPoint(kind) || monsterHullShift(kind) != 0);
        }
        /// ... and its trace, as the engine's: called, not inlined, from the
        /// walkers in ITCM.
        HL_WARM __attribute__((noinline)) Trace apartTrace(const MoveWorld &world, bool small, const fx *start,
                                                            const fx *end, std::uint8_t kind)
        {
            return monsterIsPoint(kind) ? pointTrace(world, small, start, end)
                                        : shiftedTrace(world, small, start, end, monsterHullShift(kind));
        }

#if HLDS_WITH(HUNGER) && !defined(HL_DSL)
        /// walkerTrace for They Hunger's megasquid: the world and the
        /// brushes with the hull at its box's least corner (actorHullShift),
        /// as the engine's; the actors' boxes as its own box meets them, 160
        /// each way about it and 256 high from its feet (SV_HullForBox).
        HL_WARM __attribute__((noinline)) Trace megaSquidTrace(const MoveWorld &world, bool small, const fx *start,
                                                                const fx *end)
        {
            const fx shift = -fxFromInt(kMegaSquidHalf - 32);
            const fx from[3] = {start[0] + shift, start[1] + shift, start[2]};
            const fx to[3] = {end[0] + shift, end[1] + shift, end[2]};
            MoveWorld bare = world;
            bare.boxCount = 0;
            bare.boxesOnly = nullptr;
            Trace t = traceAll(bare, small, from, to);
            t.endPos[0] -= shift;
            t.endPos[1] -= shift;
            // (Its box's middle is half its height over its feet; `start`
            // is the hull's, `lift` over them.)
            const fx up = fxFromInt(kMegaSquidHeight / 2) - (small ? kCrouchedFeet : kStandingFeet);
            const fx boxFrom[3] = {start[0], start[1], start[2] + up};
            const fx boxTo[3] = {end[0], end[1], end[2] + up};
            t.endPos[2] += up;
            traceBoxes(world, boxFrom, boxTo, fxFromInt(kMegaSquidHalf), fxFromInt(kMegaSquidHeight / 2), t);
            t.endPos[2] -= up;
            return t;
        }

        /// walkerTrace for a bullsquid in They Hunger, which is apart
        /// (monsterTracedApart) only when it is a megasquid: called, not
        /// inlined, so the walkers in ITCM keep theirs.
        HL_WARM __attribute__((noinline)) Trace squidTrace(const MoveWorld &world, const ActorWorld *a, int index,
                                                            bool small, const fx *start, const fx *end)
        {
            const std::uint8_t kind = a->states[index].kind;
            return megaSquid(a->states[index]) ? megaSquidTrace(world, small, start, end)
                   : monsterTracedApart(kind)  ? apartTrace(world, small, start, end, kind)
                                               : traceAll(world, small, start, end);
        }
#endif

        /// ... the map's monster clips, if the thing at `index` is one the
        /// map keeps out of them (kActorLightMonsterClip): `t` cut short.
        [[gnu::noinline]] inline void walkerClip(const MoveWorld &world, const ActorWorld *a, int index, bool small,
                                                 const fx *start, const fx *end, Trace &t)
        {
            if (a != nullptr && index >= 0 && (a->states[index].light & kActorLightMonsterClip))
                monsterClipTrace(world, small, start, end, t);
        }

        /// A trace as the thing at `index` (or as nobody, -1): its own box
        /// is not in its way, and the hull is where the engine's is for it
        /// (monsterHullShift).
        inline Trace walkerTrace(const MoveWorld &world, const ActorWorld *a, int index, bool small,
                                 const fx *start, const fx *end)
        {
            SolidBox *own = (a != nullptr && a->boxes != nullptr && index >= 0) ? &a->boxes[index] : nullptr;
            const bool was = own != nullptr && own->active;
            if (own != nullptr)
                own->active = false;
            const std::uint8_t kind = a != nullptr && index >= 0 ? a->states[index].kind : 0;
#if HLDS_WITH(HUNGER) && !defined(HL_DSL)
            // (They Hunger's megasquid: squidTrace, for any bullsquid.)
            Trace t = kind == static_cast<std::uint8_t>(ActorKind::Bullsquid)
                          ? squidTrace(world, a, index, small, start, end)
                      : monsterTracedApart(kind) ? apartTrace(world, small, start, end, kind)
                                                 : traceAll(world, small, start, end);
#else
            Trace t = monsterTracedApart(kind) ? apartTrace(world, small, start, end, kind)
                                               : traceAll(world, small, start, end);
#endif
            if (own != nullptr)
                own->active = was;
            // (A monster the map keeps out of its monster clips: them too.)
            if (world.monsterClips != 0)
                walkerClip(world, a, index, small, start, end, t);
            return t;
        }

        /// Where a point falling through brush `m`'s box from `top` to
        /// `bottom` meets the brush itself, as the game's point trace does
        /// (its own tree, its point hull): into `at`; false if it falls
        /// past it -- a box across a walkway that is two railings either
        /// side of it, one entity's (ba_canal3's, where the plate ends) is
        /// no floor between them. Begun in it: where it began. (A turned
        /// brush, a box, or one with no tree: the box's top, as it was.
        /// Thumb, out of the walk's way: few points fall through a box.)
        [[gnu::noinline]] HL_COLD bool moverFloorUnder(const MoveWorld &world, int m, fx x, fx y, fx top, fx bottom,
                                                       fx &at)
        {
            const MoverHull &mover = world.movers[m];
            if (mover.turned || moverIsBox(mover) || world.brushes == nullptr || world.models == nullptr ||
                world.nodes == nullptr)
                return true;
            const std::int32_t head = world.models[world.brushes[m].model].headNode;
            if (head < 0)
                return true;
            const fx from[3] = {x, y, top}, to[3] = {x, y, bottom};
            fx a[3], b[3];
            toMoverSpace(mover, from, a);
            toMoverSpace(mover, to, b);
            std::int32_t hit = kFractionOne;
            if (lineThrough(world, head, 0, kFractionOne, a, b, hit, 0))
                return false;
            at = top - static_cast<fx>((static_cast<std::int64_t>(top - bottom) * hit) >> kFractionShift);
            return true;
        }

        /// The floor under (x, y) between `top` and `bottom`, as a point
        /// falls (the engine's MOVE_NOMONSTERS: the world and the brushes,
        /// no actors): into `z`; false if there is none that near. A brush
        /// is its own shape where its box is met (moverFloorUnder).
        inline bool floorUnder(const MoveWorld &world, fx x, fx y, fx top, fx bottom, fx &z)
        {
            const fx from[3] = {x, y, top}, to[3] = {x, y, bottom};
            std::int32_t hit = kFractionOne;
            bool found = !lineThrough(world, world.headNode, 0, kFractionOne, from, to, hit, 0);
            z = found ? top - static_cast<fx>((static_cast<std::int64_t>(top - bottom) * hit) >> kFractionShift)
                      : bottom;
            const int ux = x >> kFxShift, uy = y >> kFxShift;
            const int count = world.moversOnly != nullptr ? world.moversOnlyCount : world.moverCount;
            for (int k = 0; k < count; ++k)
            {
                const int m = world.moversOnly != nullptr ? world.moversOnly[k] : k;
                if (world.reach != nullptr)
                {
                    // (Whole units, rounded outwards: never "no" for a yes.)
                    const MoverReach &r = world.reach[m];
                    if (ux < r.lo[0] || ux > r.hi[0] || uy < r.lo[1] || uy > r.hi[1] || r.hi[2] < (z >> kFxShift) ||
                        r.lo[2] > (top >> kFxShift) + 1)
                        continue;
                }
                const MoverHull &mover = world.movers[m];
                if (!mover.solid || x < mover.mins[0] || x > mover.maxs[0] || y < mover.mins[1] ||
                    y > mover.maxs[1] || mover.mins[2] > top)
                    continue;
                // (Begun inside it: stopped where it began.)
                fx at = mover.maxs[2] < top ? mover.maxs[2] : top;
                if (at >= z && at >= bottom && moverFloorUnder(world, m, x, y, top, bottom, at) && at >= z)
                {
                    z = at;
                    found = true;
                }
            }
            return found;
        }

        /// SV_CheckBottom: whether a walker `half` wide with its feet at
        /// `feet` stands on something -- its middle on a floor within a
        /// stair of its feet, and no corner more than a stair below that.
        /// Corners all over solid world are let through at once, which is
        /// most of the time. (A world with no tree has nothing to ask: yes.)
        inline bool walkBottom(const MoveWorld &world, const fx *feet, fx half)
        {
            if (world.nodes == nullptr)
                return true;
            bool solid = true;
            for (int k = 0; k < 4 && solid; ++k)
            {
                const fx p[3] = {feet[0] + (k & 1 ? half : -half), feet[1] + (k & 2 ? half : -half),
                                 feet[2] - fxFromInt(1)};
                solid = world.leaves[worldLeaf(world, p)].contents == kContentsSolid;
            }
            if (solid)
                return true;
            const fx top = feet[2] + kStepSize, bottom = feet[2] - kStepSize;
            fx mid;
            if (!floorUnder(world, feet[0], feet[1], top, bottom, mid))
                return false;
            for (int k = 0; k < 4; ++k)
            {
                fx z;
                if (!floorUnder(world, feet[0] + (k & 1 ? half : -half), feet[1] + (k & 2 ? half : -half), top,
                                bottom, z) ||
                    mid - z > kStepSize)
                    return false;
            }
            return true;
        }

        /// Whether a large walker's own box (the world's large hull) has
        /// room at feet `at`: let down from a stair over them onto what is
        /// under, it starts in the open.
        inline bool largeLetDown(const MoveWorld &world, const fx *at)
        {
            const fx top[3] = {at[0], at[1], at[2] + kStepSize + fxFromInt(32)};
            const fx bottom[3] = {at[0], at[1], at[2] - kStepSize + fxFromInt(32)};
            return !traceHull(world.large, top, bottom).startSolid;
        }
        /// walkStep's large walker, a point just over its feet at `landed`
        /// in something (a slope, mostly): no room for its box there, where
        /// it has room at `feet` (by that point, or its box let down). If it
        /// has none where it is, it may move: out of it. (Thumb, out of the
        /// ITCM: seldom asked.)
        [[gnu::noinline]] HL_COLD bool largeNoRoom(const MoveWorld &world, const fx *landed, const fx *feet)
        {
            if (largeLetDown(world, landed))
                return false;
            const fx here[3] = {feet[0], feet[1], feet[2] + fxFromInt(33)};
            return hullPointContents(world.large, world.large.root, here) != kContentsSolid ||
                   largeLetDown(world, feet);
        }
#if HLDS_WITH(HUNGER) && !defined(HL_DSL)
        /// largeNoRoom's test for They Hunger's megasquid, whose large hull
        /// is at its box's least corner (actorHullShift): true if none.
        /// (Thumb, out of the ITCM: one in all the game.)
        [[gnu::noinline]] HL_COLD bool megaSquidNoRoom(const MoveWorld &world, const fx *landed, const fx *feet)
        {
            const fx shift = -fxFromInt(kMegaSquidHalf - 32);
            const fx at[3] = {landed[0] + shift, landed[1] + shift, landed[2]};
            const fx was[3] = {feet[0] + shift, feet[1] + shift, feet[2]};
            const fx there[3] = {at[0], at[1], at[2] + fxFromInt(33)};
            return hullPointContents(world.large, world.large.root, there) == kContentsSolid &&
                   largeNoRoom(world, at, was);
        }
#endif
    } // namespace detail

    /// ActorState::goalNode while the goal is a corner round what was in the
    /// way of a straight walk (walkPlanInto), not a node: kept until it is
    /// reached.
    inline constexpr int kWalkDetour = -2;
    inline constexpr int kWalkStanding = 0;
    inline constexpr int kWalkCrouched = 1;
    inline constexpr int kWalkLarge = 2;


    namespace detail
    {
        /// Whose box (if any) a step of (dx, dy) from `start` (a body's
        /// middle, `lift` over its feet) goes deeper into, by more than a
        /// hand's breadth: -1 for none. (All of them, not a walk's own few
        /// (MoveWorld::boxesOnly): a dozen instructions each, against
        /// ITCM's room for both ways.)
        HL_FULL_PART int walkDeeperInto(const MoveWorld &world, int index, const fx *start, fx lift, fx dx, fx dy)
#if HL_FULL_HAS_BODY
        {
            for (int n = 0; n < world.boxCount; ++n)
            {
                const SolidBox &box = world.boxes[n];
                if (n == index || !box.active || start[2] - lift > box.maxs[2] || start[2] - lift + fxFromInt(64) < box.mins[2])
                    continue;
                const fx cx = (box.mins[0] + box.maxs[0]) / 2, cy = (box.mins[1] + box.maxs[1]) / 2;
                // (Its body in theirs by more than a hand's breadth: a
                // touch is the look ahead's to see to -- it waits, or goes
                // round.)
                const fx rx = (box.maxs[0] - box.mins[0]) / 2 + fxFromInt(8), ry = (box.maxs[1] - box.mins[1]) / 2 + fxFromInt(8);
                const fx ox = start[0] - cx, oy = start[1] - cy;
                if (ox <= -rx || ox >= rx || oy <= -ry || oy >= ry)
                    continue;
                // (Inside it: towards its middle is deeper.)
                if (static_cast<std::int64_t>(ox) * dx + static_cast<std::int64_t>(oy) * dy < 0)
                    return n;
            }
            return -1;
        }
#else
        ;
#endif
    } // namespace detail

    /// One step of a walk: `feet` moved by (dx, dy) if something that size
    /// can make it -- lifted a stair's height, nothing in the way; then let
    /// down, floor within two stairs' height. `feet` is changed only if so.
    ///
    /// `hull` is the size: kWalkStanding, kWalkCrouched, or kWalkLarge --
    /// which goes as a standing person does, but only to where something 64
    /// units across has room in the world (the game's large hull). `half`
    /// is half its width for what it stands on (0: the hull's own).
    /// `blockedBy`, if given: which actor's box stopped the step (-1 if
    /// none did).
    HL_HOT HL_TRACE_NOINLINE bool walkStep(const MoveWorld &world, const ActorWorld *a, int index, int hull,
                         fx *feet, fx dx, fx dy, fx half = 0, int *blockedBy = nullptr)
    {
        HL_TRACE_SPENT(kTraceWalkStep);
        if (blockedBy != nullptr)
            *blockedBy = -1;
        const bool small = hull == kWalkCrouched;
        const fx lift = small ? kCrouchedFeet : kStandingFeet;
        fx start[3] = {feet[0], feet[1], feet[2] + lift};
        fx up[3] = {start[0], start[1], start[2] + kStepSize};
        Trace raised = detail::walkerTrace(world, a, index, small, start, up);
        if (raised.startSolid)
        {
            // Stood exactly on a wall's face counts as in it (the trace's
            // rule, and the game's): someone put there -- a script's mark
            // against the soda machine or along a table's edge, c1a0d's --
            // would never take a step again. The game's step is tried where
            // it goes, not where it stands; here, from a unit along the way,
            // or a unit to either side of it: one of them is off the face
            // unless the step is into the wall.
            if (dx == 0 && dy == 0)
                return false;
            const fx sx = dx > 0 ? fxFromInt(1) : (dx < 0 ? -fxFromInt(1) : 0);
            const fx sy = dy > 0 ? fxFromInt(1) : (dy < 0 ? -fxFromInt(1) : 0);
            const fx tries[3][2] = {{sx, sy}, {-sy, sx}, {sy, -sx}};
            const fx feetAt[2] = {start[0], start[1]};
            bool free = false;
            for (int t = 0; t < 3 && !free; ++t)
            {
                start[0] = feetAt[0] + tries[t][0];
                start[1] = feetAt[1] + tries[t][1];
                up[0] = start[0];
                up[1] = start[1];
                raised = detail::walkerTrace(world, a, index, small, start, up);
                free = !raised.startSolid;
            }
            if (!free)
                return false;
        }
        // A stair up, and if that is in something there, as the game's step
        // (which then tries from where its feet are): along at its own
        // height -- under a door raised just a head's height (ofboot2's
        // gunner). (One trace in the loop: it is inlined, and ITCM is
        // short.)
        fx from[3] = {raised.endPos[0], raised.endPos[1], raised.endPos[2]};
        fx along[3];
        Trace across;
        for (int low = 0;; ++low)
        {
            along[0] = from[0] + dx;
            along[1] = from[1] + dy;
            along[2] = from[2];
            across = detail::walkerTrace(world, a, index, small, from, along);
            if (low != 0 || across.box >= 0 || (!across.startSolid && across.fraction >= kFractionOne))
                break;
            from[0] = start[0];
            from[1] = start[1];
            from[2] = start[2];
        }
        if (across.startSolid || across.fraction < kFractionOne)
        {
            if (blockedBy != nullptr)
                *blockedBy = across.box;
            return false;
        }
        // Not deeper into someone it is already inside of (a move out of
        // them is let through, as the trace lets it: nobody is held fast
        // in another) -- two that go for one spot do not merge into one.
        // (Not on a DS sent the game: a match has no monsters.)
        if (fullGuest() && index >= 0)
        {
            const int deeper = detail::walkDeeperInto(world, index, start, lift, dx, dy);
            if (deeper >= 0)
            {
                if (blockedBy != nullptr)
                    *blockedBy = deeper;
                return false;
            }
        }
        const fx down[3] = {along[0], along[1], start[2] - kStepSize};
        const Trace drop = detail::walkerTrace(world, a, index, small, along, down);
        if (drop.startSolid || drop.fraction >= kFractionOne)
            return false; // nothing to stand on: it does not walk off edges
        // Nor onto someone: no one stands on another's head (the game's
        // SV_CheckBottom asks the world alone).
        if (fullGuest() && drop.box >= 0)
        {
            if (blockedBy != nullptr)
                *blockedBy = drop.box;
            return false;
        }
        // Nor over them (SV_CheckBottom) -- unless it is over one already:
        // then, as the engine's FL_PARTIALGROUND lets it, it may move, and
        // so get off it.
        if (half == 0)
            half = hull == kWalkLarge ? fxFromInt(32) : fxFromInt(16);
        const fx landed[3] = {drop.endPos[0], drop.endPos[1], drop.endPos[2] - lift};
        if (!detail::walkBottom(world, landed, half) && detail::walkBottom(world, feet, half))
            return false;
        if (hull == kWalkLarge && world.large.nodes != nullptr)
        {
            // Room for its width there? (If it has none where it is, it is
            // let move all the same: out of it.) Its own box, 64 across,
            // rests higher on a slope than the person's box it walked with:
            // its edge is further up the slope. A point just over the
            // person's feet is in the slope then, and the walk up or down
            // any ramp was refused (issue #21: c2a1's gargantua). So, as
            // the game moves its box, room is also its box let down onto
            // the place (largeNoRoom).
#if HLDS_WITH(HUNGER) && !defined(HL_DSL)
            // (They Hunger's megasquid: the hull at its box's corner.)
            if (a != nullptr && index >= 0 && megaSquid(a->states[index]))
            {
                if (detail::megaSquidNoRoom(world, landed, feet))
                    return false;
            }
            else
            {
                const fx there[3] = {landed[0], landed[1], landed[2] + fxFromInt(33)};
                if (hullPointContents(world.large, world.large.root, there) == kContentsSolid &&
                    detail::largeNoRoom(world, landed, feet))
                    return false;
            }
#else
            const fx there[3] = {landed[0], landed[1], landed[2] + fxFromInt(33)};
            if (hullPointContents(world.large, world.large.root, there) == kContentsSolid &&
                detail::largeNoRoom(world, landed, feet))
                return false;
#endif
        }
        feet[0] = landed[0];
        feet[1] = landed[1];
        feet[2] = landed[2];
        return true;
    }

    namespace detail
    {
        /// What a walk from `from` to `to` in at most `steps` steps can come
        /// near: the movers and the actors' boxes there, into `look` -- a copy
        /// of `world` that asks only those (MoveWorld::moversOnly). Its steps
        /// keep to the line between (each goes 16 units towards `to` from
        /// where the last ended), and up or down a stair at most each; what
        /// they ask reaches out from there by a hull, a stair and a walker's
        /// footing at most -- 64 units across, more than any. Too many of
        /// either near: those are all asked, as without.
        struct WalkLook
        {
            MoveWorld world;
            std::uint16_t movers[kMoversNearMax];
            std::uint16_t boxes[kMoversNearMax];
        };
        [[gnu::noinline]] HL_WARM void walkLookAt(const MoveWorld &world, const fx *from, const fx *to, int steps,
                                                   WalkLook &look)
        {
            look.world = world;
            const fx rise = static_cast<fx>((steps + 2) * kStepSize) + fxFromInt(128);
            SegmentReach reach;
            for (int i = 0; i < 3; ++i)
            {
                const fx lo = (from[i] < to[i] ? from[i] : to[i]) - (i == 2 ? rise : fxFromInt(64));
                const fx hi = (from[i] < to[i] ? to[i] : from[i]) + (i == 2 ? rise : fxFromInt(64));
                reach.lo[i] = lo >> kFxShift;
                reach.hi[i] = (hi + kFxOne - 1) >> kFxShift;
            }
            MoversNear near;
            moversNear(world, reach, near);
            if (near.count >= 0)
            {
                for (int k = 0; k < near.count; ++k)
                    look.movers[k] = near.ids[k];
                look.world.moversOnly = look.movers;
                look.world.moversOnlyCount = near.count;
            }
            int count = 0;
            for (int n = 0; n < world.boxCount && count >= 0; ++n)
            {
                // (Its bounds as they are, active or not: whether it is, is
                // asked as ever.)
                const SolidBox &box = world.boxes[n];
                bool apart = false;
                for (int i = 0; i < 3 && !apart; ++i)
                    apart = (box.maxs[i] >> kFxShift) + 1 < reach.lo[i] || (box.mins[i] >> kFxShift) - 1 > reach.hi[i];
                if (apart)
                    continue;
                if (count == kMoversNearMax)
                    count = -1;
                else
                    look.boxes[count++] = static_cast<std::uint16_t>(n);
            }
            if (count >= 0)
            {
                look.world.boxesOnly = look.boxes;
                look.world.boxesOnlyCount = count;
            }
        }
    } // namespace detail

    namespace detail
    {
        /// walkClear's steps, on `whole` -- or, `look` given, on what is near
        /// the way (walkLookAt), looked at again after each stop for the
        /// frame, which moves the movers and the actors: as a walk on all of
        /// it would find them then.
        inline bool walkClearSteps(const MoveWorld &whole, WalkLook *look, const ActorWorld *a, int index, int small,
                                   const fx *from, const fx *to, int steps, bool mark)
        {
            if (look != nullptr)
                walkLookAt(whole, from, to, steps, *look);
            const MoveWorld &world = look != nullptr ? look->world : whole;
            fx at[3] = {from[0], from[1], from[2]};
            int pause = 0;
            for (int n = 0; n <= steps; ++n)
            {
                // (Three hull traces a step, and its footing: a stop every
                // two, half a millisecond each on a DS. Over a stop the
                // frame moves the movers and the actors: what is near the
                // way is looked at again after it. The walk's own place,
                // `at`, and its ends are its own.)
                thinkPoint(pause, 2);
                if (look != nullptr && pause == 0 && n > 0 && thinkYield != nullptr)
                    walkLookAt(whole, at, to, steps - n, *look);
                const fx d[3] = {to[0] - at[0], to[1] - at[1], 0};
                const fx distance = fxLength(d);
                if (distance <= kWalkStep)
                {
                    const fx dz = to[2] - at[2];
                    return mark || (dz < fxFromInt(40) && dz > -fxFromInt(40));
                }
                const fx dx = static_cast<fx>((static_cast<std::int64_t>(d[0]) * kWalkStep) / distance);
                const fx dy = static_cast<fx>((static_cast<std::int64_t>(d[1]) * kWalkStep) / distance);
                int by = -1;
                if (!walkStep(world, a, index, small, at, dx, dy, 0, &by))
                {
                    // Stopped by whoever stands where it is going -- the place
                    // it walks to is in their very body: they are what it goes
                    // for -- as good as there (CheckLocalMove: a step into the
                    // target is legal).
                    if (fullGuest() && by >= 0 && by < world.boxCount)
                    {
                        const SolidBox &box = world.boxes[by];
                        return to[0] >= box.mins[0] && to[0] <= box.maxs[0] && to[1] >= box.mins[1] &&
                               to[1] <= box.maxs[1] && to[2] >= box.mins[2] - fxFromInt(40) &&
                               to[2] <= box.maxs[2] + fxFromInt(40);
                    }
                    return false;
                }
            }
            return false;
        }
    } // namespace detail

    /// Whether something that size can walk from `from` to `to` (feet, both)
    /// in a straight line, in at most `steps` steps of 16 units. (Asking
    /// only what is near the way: walkLookAt.) It must end level with `to`,
    /// unless `to` is a `mark`: a script's, which stands on nothing -- the
    /// game's walk goes to under or over it, and puts it on (c2a5f's Barney,
    /// to a mark 240 below the walkway he goes along).
    inline HL_TRACE_NOINLINE bool walkClear(const MoveWorld &world, const ActorWorld *a, int index, int small,
                          const fx *from, const fx *to, int steps, bool mark = false)
    {
        HL_TRACE_SPENT(kTraceWalkClear);
        detail::WalkLook look;
        const bool clear = detail::walkClearSteps(world, &look, a, index, small, from, to, steps, mark);
#ifndef __arm__
        // (Off the console: what it finds is what a walk asking everything
        // finds.)
        if (clear != detail::walkClearSteps(world, nullptr, a, index, small, from, to, steps, mark))
        {
            std::fprintf(stderr, "walkClear: asking what is near the way found %d, asking all %d\n", clear, !clear);
            std::abort();
        }
#endif
        return clear;
    }

    /// FTriangulate: a place beside what is in the way of a walker going
    /// from `from` to `far` (feet, both) that it can walk to, and from there
    /// on to `far`. Tried to the right of the way and then to the left,
    /// past the obstacle by the walker's size and out by three times it,
    /// then twice its size further out each time, eight times. `size` is
    /// its width (held to 24..48, as the game holds it); `checked` how far
    /// ahead the way was clear. Into `apex`; false if there is none.
    /// `keepOut`, if given, is a box (low corner, then high) that neither
    /// leg may cross, the walker's own size already added: the player's,
    /// for a walk they stand in the way of, which the game's local move
    /// sees as it sees a wall.
    inline bool walkTriangulate(const MoveWorld &world, const ActorWorld *a, int index, int small, const fx *from,
                                const fx *far, fx size, fx checked, fx *apex, const fx (*keepOut)[3] = nullptr)
    {
        if (size < fxFromInt(24))
            size = fxFromInt(24);
        else if (size > fxFromInt(48))
            size = fxFromInt(48);
        const fx d[3] = {far[0] - from[0], far[1] - from[1], 0};
        const fx length = fxLength(d);
        if (length <= 0)
            return false;
        const fx forward[2] = {static_cast<fx>((static_cast<std::int64_t>(d[0]) << kFxShift) / length),
                               static_cast<fx>((static_cast<std::int64_t>(d[1]) << kFxShift) / length)};
        // (The way, crossed with up: to its right.)
        const fx right[2] = {forward[1], -forward[0]};
        const fx ahead = checked + size;
        fx out = size * 3;
        auto legs = [&](const fx *p)
        {
            const fx e[3] = {p[0] - from[0], p[1] - from[1], 0};
            const fx g[3] = {far[0] - p[0], far[1] - p[1], 0};
#ifndef HLDS_CHILD
            // (The child's walks go round nobody: scriptTick.)
            if (keepOut != nullptr && (detail::lineMeetsBox(from, p, keepOut[0], keepOut[1]) ||
                                       detail::lineMeetsBox(p, far, keepOut[0], keepOut[1])))
                return false;
#else
            (void)keepOut;
#endif
            return walkClear(world, a, index, small, from, p, (fxLength(e) >> (kFxShift + 4)) + 2) &&
                   walkClear(world, a, index, small, p, far, (fxLength(g) >> (kFxShift + 4)) + 2);
        };
        // (Eight times, as the game's: a DSi too. A stop for the frame at each
        // place tried: a walk to one that fails in its first steps never
        // stops of itself, and sixteen of them held a DS's frame 11 ms.)
        int pause = 0;
        for (int round = 0; round < 8; ++round, out += size * 2)
        {
            for (int side = 0; side < 2; ++side)
            {
                thinkPoint(pause, 1);
                const fx across = side == 0 ? out : -out;
                const fx p[3] = {from[0] + fxMul(forward[0], ahead) + fxMul(right[0], across),
                                 from[1] + fxMul(forward[1], ahead) + fxMul(right[1], across), from[2]};
                if (legs(p))
                {
                    for (int k = 0; k < 3; ++k)
                        apex[k] = p[k];
                    return true;
                }
            }
        }
        return false;
    }

#ifndef HLDS_CHILD
    /// CheckLocalMove's look along the way, for the world: how far
    /// something that size can walk from `from` towards `to`, `look` units
    /// at most, in whole steps of 16 -- `look` if all of it (or as far as
    /// `to`). The world and its brushes only, for a monster's look ahead
    /// (whoever stands in the way is aiLookAhead's to see to); with `a`,
    /// the actors in the way too but the walker `index` itself, as the
    /// game's CheckLocalMove has them for a route (BuildRoute) -- c1a0's
    /// office scientist goes round the one standing between his desk and
    /// the light switch, where there is no node to go by.
    inline fx walkClearAhead(const MoveWorld &world, const fx *from, int small, const fx *to, fx look,
                             const ActorWorld *a = nullptr, int index = -1)
    {
        MoveWorld bare = world;
        if (a == nullptr)
        {
            bare.boxes = nullptr;
            bare.boxCount = 0;
            bare.boxesOnly = nullptr;
        }
        const fx whole[3] = {to[0] - from[0], to[1] - from[1], 0};
        const fx length = fxLength(whole);
        if (length <= kWalkStep)
            return look;
        if (look > length)
            look = length;
        fx at[3] = {from[0], from[1], from[2]};
        fx gone = 0;
        int pause = 0;
        while (gone + kWalkStep <= look)
        {
            // (A stop every two steps: these ask every mover, not only those
            // near. Nothing of the world is kept over it -- `bare` asks the
            // movers as they are -- only how far it has got.)
            thinkPoint(pause, 2);
            // (Each step towards `to` from where the last left it, as
            // walkClear goes: what that finds clear, this does.)
            const fx d[3] = {to[0] - at[0], to[1] - at[1], 0};
            const fx left = fxLength(d);
            if (left <= kWalkStep)
                return look;
            const fx dx = static_cast<fx>((static_cast<std::int64_t>(d[0]) * kWalkStep) / left);
            const fx dy = static_cast<fx>((static_cast<std::int64_t>(d[1]) * kWalkStep) / left);
            if (!walkStep(bare, a, a != nullptr ? index : -1, small, at, dx, dy))
                return gone;
            gone += kWalkStep;
        }
        return look;
    }

    /// A wall `look` units or less ahead on the way from `from` to `aim`,
    /// seen coming (CheckLocalMove), and a way round it from where the way
    /// is clear to (FTriangulate, past what is in the way): into `apex`.
    /// False if nothing is in the way, or there is no way round. `route`:
    /// for a way to a place (BuildRoute's), whoever stands in it is in the
    /// way too; not for a monster's look ahead (walkClearAhead).
    inline bool walkLookRound(const MoveWorld &world, const ActorWorld *a, int index, int small, const fx *from,
                              const fx *aim, fx size, fx look, fx *apex, bool route = false)
    {
        const fx clear = route ? walkClearAhead(world, from, small, aim, look, a, index)
                               : walkClearAhead(world, from, small, aim, look);
        if (clear >= look)
            return false;
        // (Stopped by the last of the way, by where it is going -- the room
        // about someone it goes for, a corner by its waypoint: nothing to go
        // round; it stops short there, or goes on from it.)
        const fx d[3] = {aim[0] - from[0], aim[1] - from[1], 0};
        if (fxLengthAtMost(d, clear + fxFromInt(48)))
            return false;
        return walkTriangulate(world, a, index, small, from, aim, size, clear, apex);
    }
#endif

    /// The path node to make for from `feet`: the nearest that can be seen
    /// from there, of the three nearest; -1 if there is none.
    inline int pathNearest(const ActorWorld &a, const MoveWorld &world, const fx *feet, int hull = -1,
                           int index = -1, bool air = false)
    {
        // (Of the three nearest within 768, as the game's -- a DSi too.)
        constexpr int tries = 3;
        const fx within = fxFromInt(768);
        int best[tries] = {-1, -1, -1};
        fx bestD[tries] = {0, 0, 0};
        for (int n = 0; n < a.nodeCount; ++n)
        {
            // (The nodes in the air are for what flies: `air`.)
            if ((a.nodes[n].flags & kPathNodeAir) && !air)
                continue;
            const fx d[3] = {a.nodes[n].pos[0] - feet[0], a.nodes[n].pos[1] - feet[1],
                             a.nodes[n].pos[2] - feet[2]};
            // (Height counts double: the node on the floor above is not near.)
            const fx distance = (d[0] < 0 ? -d[0] : d[0]) + (d[1] < 0 ? -d[1] : d[1]) +
                                2 * (d[2] < 0 ? -d[2] : d[2]);
            if (distance > within)
                continue;
            for (int k = 0; k < tries; ++k)
            {
                if (best[k] >= 0 && bestD[k] <= distance)
                    continue;
                for (int j = tries - 1; j > k; --j)
                {
                    best[j] = best[j - 1];
                    bestD[j] = bestD[j - 1];
                }
                best[k] = n;
                bestD[k] = distance;
                break;
            }
        }
        // One that can be WALKED to from there, for whoever is asking as
        // something that walks (a node across a rail can be seen and not
        // reached); failing that, one that can be seen.
        const fx eye[3] = {feet[0], feet[1], feet[2] + fxFromInt(20)};
        int seen = -1;
        int pause = 0;
        for (int k = 0; k < tries; ++k)
        {
            if (best[k] < 0)
                break;
            // (A stop for the frame before each: a walk there that fails in
            // its first steps never stops of itself. What is held over it --
            // the nodes, which do not move, and `feet`, the asker's place as
            // it asked -- cannot go stale; the walk asks the world afresh.)
            thinkPoint(pause, 1);
            const fx *p = a.nodes[best[k]].pos;
            const fx to[3] = {p[0], p[1], p[2] + fxFromInt(20)};
            if (!lineClear(world, eye, to))
                continue;
            if (hull < 0)
                return best[k];
            const fx d[3] = {p[0] - feet[0], p[1] - feet[1], 0};
            if (walkClear(world, &a, index, hull, feet, p, fxToInt(fxLength(d)) / 16 + 4))
                return best[k];
            seen = seen < 0 ? best[k] : seen;
        }
        return seen;
    }

    /// Who opens a door that is in their way: people, soldiers, and the
    /// monsters that have hands for it (the game's own list).
    inline bool opensDoors(std::uint8_t kind)
    {
        // (The game's monsters with bits_CAP_OPEN_DOORS: barney, the
        // scientist, the zombie, the vortigaunt, the soldier and the
        // assassin. Not the one who sits.)
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Scientist:
        case ActorKind::Guard:
#if HLDS_WITH(OPFOR)
        case ActorKind::Otis:
        case ActorKind::DrillSergeant:
        case ActorKind::Recruit:
        case ActorKind::GruntAlly:
        case ActorKind::MedicAlly:
        case ActorKind::TorchAlly:
        case ActorKind::MaleAssassin:
        case ActorKind::ShockTrooper:
        case ActorKind::Gonome:
#endif
        case ActorKind::Grunt:
        case ActorKind::Zombie:
        case ActorKind::Slave:
        case ActorKind::Assassin:
            return true;
        default:
            return false;
        }
    }

    /// The link from node `from` to node `to`, or -1.
    inline int pathLinkBetween(const ActorWorld &a, int from, int to)
    {
        const PathNode &node = a.nodes[from];
        for (int l = node.firstLink; l < node.firstLink + node.linkCount && l < a.linkCount; ++l)
        {
            if (a.links[l].to == to)
                return l;
        }
        return -1;
    }

    /// The node to go to next on the shortest way from node `from` to node
    /// `to`, for something that takes links marked `size` (a kPathLink*) and
    /// does or does not open doors: found now, over the links as they are
    /// now. kNoPathNode if there is no way; `to` itself if they are joined.
    ///
    /// (Every node's distance from `from`, nearest first, until `to` is
    /// reached: at most 254 nodes, a kilobyte and a half on the stack. The
    /// links' lengths as they are, in sixteenths, as the game's
    /// FindShortestPath adds its float lengths -- no more for a node passed;
    /// a shut door counts as 128 further than it is.)
    inline std::uint8_t pathStep(const ActorWorld &a, int from, int to, std::uint8_t size, bool opens)
    {
        if (from < 0 || to < 0 || from >= a.nodeCount || to >= a.nodeCount || a.links == nullptr)
            return kNoPathNode;
        if (from == to)
            return static_cast<std::uint8_t>(to);
        std::uint32_t far[kMaxPathNodes];
        std::uint8_t before[kMaxPathNodes];
        std::uint8_t done[kMaxPathNodes];
        for (int n = 0; n < a.nodeCount; ++n)
        {
            far[n] = 0xFFFFFFFFu;
            before[n] = kNoPathNode;
            done[n] = 0;
        }
        far[from] = 0;
        int pause = 0;
        for (;;)
        {
            thinkPoint(pause, 24); // (a scan of every node a time)
            int at = -1;
            for (int n = 0; n < a.nodeCount; ++n)
            {
                if (!done[n] && far[n] != 0xFFFFFFFFu && (at < 0 || far[n] < far[at]))
                    at = n;
            }
            if (at < 0)
                return kNoPathNode;
            if (at == to)
                break;
            done[at] = 1;
            const PathNode &node = a.nodes[at];
            for (int l = node.firstLink; l < node.firstLink + node.linkCount && l < a.linkCount; ++l)
            {
                const PathLink &link = a.links[l];
                if (!(link.flags & size) || done[link.to])
                    continue;
                const std::uint8_t shut = a.linkShut != nullptr ? a.linkShut[l] : kLinkOpen;
                if (shut == kLinkNoWay || (shut == kLinkDoor && !opens))
                    continue;
                const std::uint32_t through = far[at] + link.length + (shut == kLinkDoor ? 128u << kPathLinkShift : 0u);
                if (through < far[link.to])
                {
                    far[link.to] = through;
                    before[link.to] = static_cast<std::uint8_t>(at);
                }
            }
        }
        // Back along the way found, to its first step.
        int step = to;
        for (int guard = 0; guard < kMaxPathNodes && before[step] != from; ++guard)
        {
            if (before[step] == kNoPathNode)
                return kNoPathNode;
            step = before[step];
        }
        return static_cast<std::uint8_t>(step);
    }

    /// Which nodes can be got to from node `from` at all, over the links as
    /// they are now (for something of `size` that does or does not open
    /// doors): `reached[n]` is 1 for each. The same search as pathStep's, made
    /// once for every node -- what asking pathStep of each in turn would
    /// tell, for a node's worth of the cost.
    inline void pathReach(const ActorWorld &a, int from, std::uint8_t size, bool opens, std::uint8_t *reached)
    {
        for (int n = 0; n < a.nodeCount; ++n)
            reached[n] = 0;
        if (from < 0 || from >= a.nodeCount || a.links == nullptr)
            return;
        // (Only whether, not how far: a flood over the links will do.)
        std::uint8_t queue[kMaxPathNodes];
        int head = 0, tail = 0;
        reached[from] = 1;
        queue[tail++] = static_cast<std::uint8_t>(from);
        while (head < tail)
        {
            const PathNode &node = a.nodes[queue[head++]];
            for (int l = node.firstLink; l < node.firstLink + node.linkCount && l < a.linkCount; ++l)
            {
                const PathLink &link = a.links[l];
                if (!(link.flags & size) || reached[link.to])
                    continue;
                const std::uint8_t shut = a.linkShut != nullptr ? a.linkShut[l] : kLinkOpen;
                if (shut == kLinkNoWay || (shut == kLinkDoor && !opens))
                    continue;
                reached[link.to] = 1;
                if (tail < kMaxPathNodes)
                    queue[tail++] = link.to;
            }
        }
    }

    /// Which links something of that size takes.
    inline std::uint8_t pathSizeOf(int hull)
    {
        return hull == kWalkCrouched ? kPathLinkSmall : (hull == kWalkLarge ? kPathLinkLarge : kPathLinkHuman);
    }

    // ------------------------------------------------------------- going somewhere

    // What a tick of walking came to.
    inline constexpr int kWalkMoved = 0;   ///< nearer, or turning a corner
    inline constexpr int kWalkBlocked = 1; ///< something is in the way, for now
    inline constexpr int kWalkNoWay = 2;   ///< no way there is known

    namespace detail
    {
        inline void faceTo(ActorState &actor, fx dx, fx dy, int ms, int turnsPerSecond)
        {
            if (dx == 0 && dy == 0)
                return;
            const std::uint16_t want = fxAtan2Turns(dy, dx);
            const auto diff = static_cast<std::int16_t>(want - actor.yaw);
            const int most = (turnsPerSecond * ms) / 1000;
            const int turn = diff > most ? most : (diff < -most ? -most : diff);
            actor.yaw = static_cast<std::uint16_t>(actor.yaw + turn);
        }

        /// Whether a box with its feet at `feet` is in the player.
        inline bool boxInPlayer(const PlayerState &player, const fx *feet, fx half, fx height)
        {
            const fx tall = kPlayerHalfHeight[player.ducked ? 1 : 0];
            return feet[0] - half <= player.origin[0] + kPlayerHalfWidth &&
                   feet[0] + half >= player.origin[0] - kPlayerHalfWidth &&
                   feet[1] - half <= player.origin[1] + kPlayerHalfWidth &&
                   feet[1] + half >= player.origin[1] - kPlayerHalfWidth &&
                   feet[2] <= player.origin[2] + tall && feet[2] + height >= player.origin[2] - tall;
        }

        /// A first plan's nearest node that the walker stands on already
        /// (within 8): on to the next, if that is a walk from here -- as the
        /// game's RouteSimplify leaves out a first waypoint whose next can be
        /// walked to, so that no think is lost on the node it is on. (Thumb,
        /// in main memory: once a route.)
        HL_COLD __attribute__((noinline)) void walkPastStoodNode(const ActorWorld &a, const MoveWorld &world, int index,
                                                                 ActorState &actor, int small, int theirs, int reach)
        {
            const fx *node = a.nodes[actor.goalNode].pos;
            const fx off[3] = {node[0] - actor.pos[0], node[1] - actor.pos[1], 0};
            if (!fxLengthAtMost(off, fxFromInt(8)))
                return;
            const std::uint8_t next = pathStep(a, actor.goalNode, theirs, pathSizeOf(small), opensDoors(actor.kind));
            if (next == kNoPathNode || next == actor.goalNode)
                return;
            // (Not through a shut door: that is asked for from the node, the
            // way it always is.)
            const int link = pathLinkBetween(a, actor.goalNode, next);
            if (link >= 0 && a.linkShut != nullptr && a.linkShut[link] == kLinkDoor)
                return;
            if (!walkClear(world, &a, index, small, actor.pos, a.nodes[next].pos, reach / 16))
                return;
            actor.fromNode = actor.goalNode;
            actor.goalNode = next;
        }

        /// Work out where the walker at `index` should be making for on its
        /// way to `dest` (feet): `dest` itself, or a path node -- into
        /// `actor` (the walker, or a copy of it), with a shut door on the way
        /// to be asked to open left in `door` (a brush, or -1). `mark`: `dest`
        /// is a script's (walkClear).
        inline void walkPlanInto(const ActorWorld &a, const MoveWorld &world, int index, ActorState &actor,
                                 int small, const fx *dest, int reach, int &door, bool mark = false)
        {
            door = -1;
            const fx d[3] = {dest[0] - actor.pos[0], dest[1] - actor.pos[1], 0};
#ifndef HLDS_CHILD
            // On the way round what was in the way (below): to that corner
            // first, as the game's two-step route goes, and from it on.
            if (actor.hasGoal && actor.goalNode == kWalkDetour)
            {
                const fx left[3] = {actor.goal[0] - actor.pos[0], actor.goal[1] - actor.pos[1], 0};
                if (!fxLengthBelow(left, fxFromInt(9)))
                    return;
            }
#endif
            const bool near = fxLengthBelow(d, fxFromInt(reach));
            // Straight there, if that is a walk that can be made.
            if (near && walkClear(world, &a, index, small, actor.pos, dest, reach / 16, mark))
            {
                for (int i = 0; i < 3; ++i)
                    actor.goal[i] = dest[i];
                actor.hasGoal = true;
                actor.goalNode = actor.fromNode = -1;
                return;
            }
#ifndef HLDS_CHILD
            // Else round what is in the way, if a corner past it can be
            // walked to and from (the game's BuildRoute: CheckLocalMove,
            // then FTriangulate, and only then the nodes) -- hldemo1's
            // scientist, sent running to the computers, goes round what
            // stands between, not to the node behind him.
            if (near)
            {
                const fx size = small == kWalkLarge ? fxFromInt(48) : small == kWalkCrouched ? fxFromInt(24) : fxFromInt(32);
                fx apex[3];
                // (The world in the way only: whoever stands in it is the
                // walker's look ahead's to wait for or go round, as the game's
                // Move has it -- aiHeldUp. A scripted walk with no way at all
                // goes round them: scriptTick.)
                if (walkLookRound(world, &a, index, small, actor.pos, dest, size, fxFromInt(reach), apex))
                {
                    for (int i = 0; i < 3; ++i)
                        actor.goal[i] = apex[i];
                    actor.hasGoal = true;
                    actor.goalNode = kWalkDetour;
                    actor.fromNode = -1;
                    return;
                }
            }
#endif
            // Otherwise by the nodes: to the nearest, and from each to the
            // next on the way to the one nearest where it is going.
            actor.hasGoal = false;
            if (a.nodeCount == 0)
                return;
            const int theirs = pathNearest(a, world, dest);
            if (theirs < 0)
                return;
            if (actor.goalNode < 0)
            {
                if (actor.fromNode >= 0)
                {
                    const bool opens = opensDoors(actor.kind);
                    const std::uint8_t next = pathStep(a, actor.fromNode, theirs, pathSizeOf(small), opens);
                    // (At the last node and still not there: no nearer by
                    // nodes.)
                    actor.goalNode = (next == kNoPathNode || next == actor.fromNode) ? -1 : next;
                    // A shut door on the way: it is asked for, and walked
                    // up to while it opens.
                    if (actor.goalNode >= 0 && a.linkShut != nullptr)
                    {
                        const int link = pathLinkBetween(a, actor.fromNode, actor.goalNode);
                        if (link >= 0 && a.linkShut[link] == kLinkDoor && a.links[link].brush != kNoBrush)
                            door = a.links[link].brush;
                    }
                }
                else
                {
                    actor.goalNode = static_cast<std::int16_t>(pathNearest(a, world, actor.pos, small, index));
                    if (actor.goalNode >= 0)
                        walkPastStoodNode(a, world, index, actor, small, theirs, reach);
                }
            }
            if (actor.goalNode < 0)
                return;
            for (int i = 0; i < 3; ++i)
                actor.goal[i] = a.nodes[actor.goalNode].pos[i];
            actor.hasGoal = true;
        }

        /// A door a walker wants opened (the logic opens it: a few a tick).
        inline void walkWantDoor(ActorWorld &a, int door)
        {
            if (door >= 0 && a.doorsWanted < 4)
                a.doorWanted[a.doorsWanted++] = static_cast<std::uint16_t>(door);
        }

        /// The same, for the walker itself, at once.
        inline void walkPlan(ActorWorld &a, const MoveWorld &world, int index, int small, const fx *dest, int reach)
        {
            int door = -1;
            walkPlanInto(a, world, index, a.states[index], small, dest, reach, door);
            walkWantDoor(a, door);
        }
        /// Its plan, twice a second (walkTick): made now, or asked of the
        /// worker and taken up once it is worked out. (Thumb, in main
        /// memory: twice a second, not every frame.)
        HL_COLD __attribute__((noinline)) void walkThink(ActorWorld &a, const MoveWorld &world, int index, int small,
                                                         const fx *dest, bool still, int reach)
        {
            ActorState &actor = a.states[index];
            ThinkSlot *slot = a.think != nullptr && a.think->deferred && index < a.think->count
                                  ? &a.think->slots[index]
                                  : nullptr;
            bool planned = slot == nullptr;
            if (slot == nullptr)
            {
                detail::walkPlan(a, world, index, small, dest, reach);
            }
            else if (slot->kind == kThinkPlan && slot->state == kThinkDone)
            {
                // Worked out outside the frame: taken up, if it was worked
                // out from where the walker still is on its way.
                slot->state = kThinkFree;
                // (Not one worked out before it got where it is now: one
                // whose way is to where it already stands -- the corner it
                // went round by, asked about on the way there -- while it is
                // going on from there. Taken, it would walk on the spot until
                // it next plans; asked again instead.)
#ifndef HLDS_CHILD
                const fx there[3] = {slot->out[0] - actor.pos[0], slot->out[1] - actor.pos[1], 0};
                const fx left[3] = {dest[0] - actor.pos[0], dest[1] - actor.pos[1], 0};
                const bool underfoot = slot->found && slot->goalNode < 0 && fxLengthBelow(there, fxFromInt(9)) &&
                                       !fxLengthBelow(left, fxFromInt(16));
#else
                constexpr bool underfoot = false; // (no worker, no corners)
#endif
                if (slot->basis != actor.fromNode || underfoot)
                    ++a.think->dropped;
                else
                {
                    thinkTaken(*a.think, *slot);
                    actor.hasGoal = slot->found;
                    actor.goalNode = slot->goalNode;
                    actor.fromNode = slot->fromNode;
                    for (int i = 0; i < 3; ++i)
                        actor.goal[i] = slot->out[i];
                    detail::walkWantDoor(a, slot->door);
                    planned = true;
                }
            }
            else if (slot->state == kThinkFree || (slot->kind != kThinkPlan && slot->state == kThinkDone) ||
                     (slot->kind == kThinkLook && !actor.hasGoal))
            {
                // Asked; meanwhile on as it was going. (A look along its
                // way, still waiting or being worked out, gives way to the
                // plan of a walker that has none: without one it goes
                // nowhere, and its task fails while the look waits for a
                // slow worker. The worker gives no answer to a question
                // taken over: thinkRunOne.)
                slot->kind = kThinkPlan;
                slot->state = kThinkAsked;
                thinkAsked(*a.think, *slot);
                for (int i = 0; i < 3; ++i)
                    slot->at[i] = dest[i];
                slot->small = static_cast<std::int16_t>(small);
                slot->reach = static_cast<std::int16_t>(reach);
                // (A mark does not move: its walker can wait the longest.
                // The AI says when it is a fight's: aiMoveTick.)
                slot->band = still ? kThinkBandIdle : kThinkBandWalk;
                slot->basis = actor.fromNode;
            }
            if (planned)
            {
                actor.thinkMs = still ? 60000 : 500;
                // (Nothing found: asked again -- soon by something chasing,
                // whose quarry moves; not so soon by something going to a
                // mark, for which looking is dear and little will have
                // changed.)
                if (!actor.hasGoal)
                    actor.thinkMs = still ? 1400 : 500;
            }
        }

    } // namespace detail

#ifndef HLDS_CHILD
    /// A scripted walk's way, found as the game's BuildRoute finds one for a
    /// scripted_sequence's walk: its plan -- straight there, round what is
    /// in the way, by the path nodes (walkPlanInto) -- and, with none and
    /// `asked.least` set, a way round what stands in it, people too; or,
    /// held up only in the last of the way (someone lying by the mark, what
    /// it stands against), a walk to where that begins, the last steps then
    /// taken straight (scriptTick). From where the walker was and the node
    /// it was on when it asked (`asked.out`, `asked.basis`) to `asked.at`.
    /// The answer in a copy of `asked`: found, out, goalNode, fromNode,
    /// door; `least` 1 if the way is a corner to make for first. Worked out
    /// by the worker (thinkRunOne), or by the frame if the worker has not by
    /// the time it is taken up: the same question, the same answer.
    inline ThinkSlot walkScriptWay(const ActorWorld &a, const MoveWorld &world, int index, const ThinkSlot &asked)
    {
        ThinkSlot answer = asked;
        ActorState walker = a.states[index];
        for (int i = 0; i < 3; ++i)
            walker.pos[i] = asked.out[i];
        walker.hasGoal = false;
        walker.goalNode = -1;
        walker.fromNode = asked.basis;
        int door = -1;
        detail::walkPlanInto(a, world, index, walker, asked.small, asked.at, asked.reach, door, true);
        answer.found = walker.hasGoal;
        answer.goalNode = walker.goalNode;
        answer.fromNode = walker.fromNode;
        answer.door = static_cast<std::int16_t>(door);
        answer.least = 0;
        for (int i = 0; i < 3; ++i)
            answer.out[i] = walker.goal[i];
        if (walker.hasGoal || asked.least == 0)
            return answer;
        const fx d[3] = {asked.at[0] - walker.pos[0], asked.at[1] - walker.pos[1], 0};
        const fx distance = fxLength(d);
        fx corner[3];
        bool found = walkLookRound(world, &a, index, kWalkStanding, walker.pos, asked.at, fxFromInt(32), distance,
                                   corner, true);
        if (!found)
        {
            const fx clear = walkClearAhead(world, walker.pos, kWalkStanding, asked.at, distance, &a, index);
            found = clear > kWalkStep && clear < distance && clear + fxFromInt(48) >= distance;
            for (int i = 0; found && i < 2; ++i)
                corner[i] = walker.pos[i] + static_cast<fx>((static_cast<std::int64_t>(d[i]) * clear) / distance);
            corner[2] = walker.pos[2];
        }
        if (found)
        {
            answer.found = true;
            answer.least = 1;
            answer.goalNode = answer.fromNode = -1;
            answer.door = -1;
            for (int i = 0; i < 3; ++i)
                answer.out[i] = corner[i];
        }
        return answer;
    }
#endif

    /// One tick of the walker at `index` going to `dest` (feet) at `speed`
    /// units a second: it plans twice a second, turns to face its way, and
    /// takes the step if it can. It does not walk into `player` (if given),
    /// being `half` wide and `height` tall. Uses the actor's thinkMs,
    /// stuckMs, goal and node fields.
    ///
    /// `idealYaw`, if given, is where the way it is going is put, for the
    /// caller to turn it at its own pace (a monster: aiTurnTick, at its
    /// yaw speed); with none it turns itself, a turn a second.
    ///
    /// `still` says `dest` does not move (a mark, not a player): then a
    /// straight walk is looked for from further off, since it need be found
    /// only once -- the plan is made again only on reaching a node or on
    /// being held up.
    ///
    /// `reach`, if given, is how far a straight walk is looked for in a plan
    /// made now, in place of walkReach's (a monster's first plan of a route,
    /// which looks along the whole way as the game's BuildRoute does).
    ///
    /// `budget`, if given, is what is left of a monster's move this think
    /// (AiMonster::moveBudget, Move's flCheckDist): it goes no further, and
    /// what it walks is taken off it; a negative one is the distance to its
    /// way, taken when that is first known. Its think, not the walk, then
    /// moves it on from a node (aiMoveThink). Without one, it goes on from a
    /// node the moment it is there.
#ifdef HL_DSL
    // (In the game library, the engine's own, in ITCM: game/GameApi.hpp.)
    int walkTick(ActorWorld &a, const MoveWorld &world, int index, int small, const fx *dest,
                        fx speed, int ms, const PlayerState *player, fx half, fx height,
                        bool still = false, std::uint16_t *idealYaw = nullptr, int reach = 0,
                        fx *budget = nullptr);
#else
    /// How far walkTick looks for a straight walk before it goes by the
    /// nodes: 480 (1024 for something going to its mark, which asks less
    /// often) -- a DSi too.
    inline int walkReach(bool still) { return still ? 1024 : 480; }

    /// How far a route's first plan looks for a straight walk: as far as a
    /// monster looks (m_flDistLook), where the game's BuildRoute has no end.
    inline constexpr int kWalkRouteReach = 2048;

    // (Out of ITCM since round three, 2026-11-26: little missed for its size,
    // and the owner's DS and DSi frame times were better with it out.)
    HL_WARM int walkTick(ActorWorld &a, const MoveWorld &world, int index, int small, const fx *dest,
                        fx speed, int ms, const PlayerState *player, fx half, fx height,
                        bool still = false, std::uint16_t *idealYaw = nullptr, int reach = 0,
                        fx *budget = nullptr)
    {
        if (reach <= 0)
            reach = walkReach(still);
        ActorState &actor = a.states[index];
        actor.thinkMs -= ms;
        if (actor.thinkMs <= 0)
            detail::walkThink(a, world, index, small, dest, still, reach);
        if (!actor.hasGoal)
            return kWalkNoWay;
        const fx d[3] = {actor.goal[0] - actor.pos[0], actor.goal[1] - actor.pos[1], 0};
        const fx distance = fxLength(d);
        // Arrived at a node: on to the next when it next plans, which is now.
        // (Within MONSTER_CUT_CORNER_DIST, as the game's ShouldAdvanceRoute:
        // a corner cut any wider can take it into the wall the way turns by.)
        // A monster's think does it, with what is left of its move.
        if (budget == nullptr && actor.goalNode >= 0 && distance <= fxFromInt(8))
        {
            actor.fromNode = actor.goalNode;
            actor.goalNode = -1;
            actor.thinkMs = 0;
            return kWalkMoved;
        }
#ifndef HLDS_CHILD
        // (The child goes round nothing: walkPlanInto.)
        // At the corner round what was in the way: on from it, now -- straight
        // for where it is going, as the game's route has it next, while its
        // plan is made again (by the worker, it may take a while: it must
        // not stand on the corner meanwhile, its walk going on the spot).
        if (actor.goalNode == kWalkDetour && distance <= fxFromInt(8))
        {
            for (int i = 0; i < 3; ++i)
                actor.goal[i] = dest[i];
            actor.goalNode = -1;
            actor.thinkMs = 0;
            return kWalkMoved;
        }
#endif
        // (Right onto it, as the game's UTIL_MoveToOrigin goes: whoever
        // walks it says when it is near enough.)
        if (distance <= 0)
            return kWalkMoved;
        if (idealYaw != nullptr)
            *idealYaw = fxVecToYawTurns(d[1], d[0]); // (MakeIdealYaw's whole degrees)
        else
            detail::faceTo(actor, d[0], d[1], ms, 65536); // a turn a second
        fx step = fxTimesMs(speed, ms);
        if (step > distance)
            step = distance;
        if (budget != nullptr)
        {
            // (Its way only now known: how far it was when it was.)
            if (*budget < 0)
                *budget = distance < fxFromInt(200) ? distance : fxFromInt(200);
            if (step > *budget)
                step = *budget;
            if (step <= 0)
                return kWalkMoved; // (on its waypoint until its next think)
        }
        const fx dx = static_cast<fx>((static_cast<std::int64_t>(d[0]) * step) / distance);
        const fx dy = static_cast<fx>((static_cast<std::int64_t>(d[1]) * step) / distance);
        fx feet[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
        // The whole step, or none: a walker does not slide along what is in
        // its way (the game's monsters look ahead, stop, and go round it).
        bool moved = walkStep(world, &a, index, small, feet, dx, dy, half);
        // Not into the player: it stops in front of them.
        if (moved && player != nullptr && detail::boxInPlayer(*player, feet, half, height))
            moved = false;
        if (moved)
        {
            // (Hardly getting on -- a step that mostly climbs: held up all the
            // same, and after a second it plans again from where it has got to.)
            const fx went[3] = {feet[0] - actor.pos[0], feet[1] - actor.pos[1], 0};
            for (int i = 0; i < 3; ++i)
                actor.pos[i] = feet[i];
            if (budget != nullptr)
                *budget -= step;
            if (!fxLengthBelow(went, (step + 3) >> 2))
            {
                actor.stuckMs = 0;
            }
            else if ((actor.stuckMs += ms) > 1000)
            {
                actor.stuckMs = 0;
                actor.goalNode = actor.fromNode = -1;
                actor.thinkMs = 0;
            }
            return kWalkMoved;
        }
        // Getting nowhere: after a second it starts again from where it is.
        actor.stuckMs += ms;
        if (actor.stuckMs > 1000)
        {
            actor.stuckMs = 0;
            actor.goalNode = actor.fromNode = -1;
            actor.thinkMs = 0;
        }
        return kWalkBlocked;
    }
#endif
} // namespace hldata
