#pragma once

// What a map shows and shakes: its sprites and glows, beams and lasers,
// explosions, sparks, things thrown out, fades -- the env_ entities the
// converter cooks to logic records of the kinds Sprite to Fade (HlLevel.hpp).
//
// Like the rest of the game's rules this is the same code on the host and on
// the console: what is on, what frame it is at, whom a laser burns. Drawing
// is the console's (source/render/EffectDraw.arm.cpp), which reads the same
// records and states.
//
// Included at the end of HlMonsters.hpp: an explosion hurts.

namespace hldata
{
    /// The view shakes, `amplitude` units (Q12) at its worst, for `ms`.
    /// (A harder shake under way is left to finish.)
    inline void shakeStart(LogicWorld &w, fx amplitude, int ms)
    {
        if (w.shakeMs > 0 && w.shakeAmplitude > amplitude)
            return;
        w.shakeAmplitude = amplitude;
        w.shakeMs = w.shakeWholeMs = ms;
    }

    /// How many frames the game's smoke sprite has: its frames are played
    /// through once at the rate it is given, whatever the DS keeps of them.
    inline constexpr int kSmokeFrames = 16;

    /// The game's TE_SMOKE at `at`, `scale` tenths of the sprite's size,
    /// played at `fps`, after `waitMs`: from 20 units above `at`, rising 30
    /// units a second, in a dark grey of its own. Under water there is
    /// none (the game makes bubbles there). A sixth of the effects at most
    /// are smoke: past that the one nearest its end gives way.
    inline void smokeAt(LogicWorld &w, const fx *at, int scale, int fps, int waitMs)
    {
        if (w.actors == nullptr || scale <= 0 || fps <= 0)
            return;
        if (w.world != nullptr && pointContents(*w.world, at) == kContentsWater)
            return;
        ActorWorld &a = *w.actors;
        const int life = kSmokeFrames * 1000 / fps;
        const fx from[3] = {at[0], at[1], at[2] + fxFromInt(20)};
        const fx to[3] = {at[0], at[1], from[2] + fxFromInt(30 * life / 1000)};
        const int limit = a.effectLimit < 1 ? 1 : (a.effectLimit > kMaxEffects ? kMaxEffects : a.effectLimit);
        const int most = limit / 6 > 2 ? limit / 6 : 2;
        int count = 0;
        Effect *oldest = nullptr;
        for (int i = 0; i < limit; ++i)
        {
            Effect &effect = a.effects[i];
            if (effect.kind != kEffectSmoke)
                continue;
            ++count;
            if (oldest == nullptr || effect.leftMs < oldest->leftMs)
                oldest = &effect;
        }
        Effect &smoke = count >= most ? *oldest : effectAdd(a, kEffectSmoke, from, to, 0, 0);
        smoke.kind = kEffectSmoke;
        for (int i = 0; i < 3; ++i)
        {
            smoke.a[i] = from[i];
            smoke.b[i] = to[i];
        }
        smoke.size = static_cast<std::int16_t>(scale);
        smoke.leftMs = smoke.wholeMs = static_cast<std::int16_t>(waitMs + life);
        smoke.sprite = static_cast<std::uint16_t>(waitMs);
        // (A grey of 20 to 35 of 255, the game's at random: here by where it
        // is, so that it takes nothing from the effects' chances.)
        const int pick = static_cast<int>((static_cast<std::uint32_t>(at[0] ^ at[1] ^ at[2]) >> 12) & 15);
        const int grey = ((20 + pick) * 31 + 127) / 255;
        smoke.colour = static_cast<std::uint16_t>(grey | grey << 5 | grey << 10);
    }

    /// The game's spark_shower, none to three of them (CGrenade::Explode,
    /// CEnvExplosion::Use): each thrown off the floor, showering sparks
    /// every tenth of a second for 0.5 to 1.5 s (kSparksShower).
    inline void sparkShowers(ActorWorld &a, const fx *at)
    {
        std::uint32_t seed = sparkHash(static_cast<std::uint32_t>(at[0] ^ (at[1] << 7) ^ (at[2] << 13)) ^ a.seed);
        for (int n = static_cast<int>(seed & 3); n > 0; --n)
        {
            seed = sparkHash(seed + 0x9E3779B9u);
            sparksAdd(a, at, kSparksShower, seed);
        }
    }

    /// An explosion of `size` (the game's magnitude) at `at`: seen, heard,
    /// felt, and -- with `hurts` -- hurting whatever is near. With `smoke`
    /// (tenths of the sprite's size: grenadeSmoke, explosionSmoke) it
    /// leaves smoke, a third of a second later; with `showers`, none to
    /// three showers of sparks (a grenade's and an env_explosion's).
    /// `scorch`: the line its scorch is looked for along (markBlast), or
    /// null for under it.
    inline void explodeAt(LogicWorld &w, PlayerState &player, const fx *at, int size, bool fireball, bool sound,
                          bool hurts, int smoke, bool showers, const fx *pushFrom, const fx *scorch)
    {
        if (smoke > 0)
            smokeAt(w, at, smoke, 12, 300);
        if (showers && w.actors != nullptr && (w.world == nullptr || pointContents(*w.world, at) != kContentsWater))
            sparkShowers(*w.actors, at);
        if (w.actors != nullptr && fireball)
            effectAdd(*w.actors, kEffectBurst, at, nullptr, size < 48 ? 48 : (size > 160 ? 160 : size), 450);
        if (w.actors != nullptr && w.world != nullptr && fireball)
            markBlast(*w.actors, *w.world, at, size / 2, scorch);
        if (sound && w.heard != nullptr)
            w.heard->add(CommonSound::Explode, at, 127, 2000);
        if (w.actors != nullptr && (sound || hurts))
        {
            for (int i = 0; i < 3; ++i)
                w.actors->noise[i] = at[i];
            w.actors->noiseMs = 400;
            // (Heard by the monsters for three seconds: CGrenade::Explode.)
            aiSound(*w.actors, kSoundCombat, at, kNormalExplosionVolume, 3000);
        }
        if (hurts && w.actors != nullptr)
            radiusDamage(w, player, at, size, size * 5 / 2, -1, kDmgBlast, kAiPlayer, pushFrom);
        const fx d[3] = {player.origin[0] - at[0], player.origin[1] - at[1], player.origin[2] - at[2]};
        const int far = fxToInt(fxLength(d));
        if (far < 600)
            shakeStart(w, fxFromInt(size > 200 ? 8 : size / 25 + 1) * (600 - far) / 600, 500);
    }

    /// The first of record `index`'s pictures and how solid and what colour
    /// it is drawn (its extra[2]).
    inline std::uint16_t effectColour(const LogicRecord &record)
    {
        return static_cast<std::uint16_t>(record.extra[2] & 0x7FFF);
    }
    /// ... now: Decay's laser and its mirrors' glows are of the colour it
    /// was last given (LogicKind::LaserColour).
    inline std::uint16_t effectColour([[maybe_unused]] const LogicWorld &w, const LogicRecord &record)
    {
#if HLDS_WITH(DECAY)
        const bool marked = record.kind == static_cast<std::uint8_t>(LogicKind::Beam)
                                ? (record.maxs[1] & kBeamMarked) != 0
                                : (record.extra[3] & kSpriteMarked) != 0;
        if (marked && w.coop.value.laserColour >= 0)
            return static_cast<std::uint16_t>(w.coop.value.laserColour);
#endif
        return effectColour(record);
    }
    inline int effectAlpha(const LogicRecord &record)
    {
        return static_cast<int>((record.extra[2] >> 16) & 31);
    }

    /// The render fx of a Beam: how its light comes and goes.
    inline int beamFx(const LogicRecord &record)
    {
        return (static_cast<std::uint16_t>(record.maxs[1]) & kBeamFxMask) >> kBeamFxShift;
    }
    /// How solid Beam `index` is at `clock` (sixtieths of a second), 0..31,
    /// by its render fx `how`, as the game's: 16 of its 255 more and less, or
    /// 64 of them ("wide"), once in 3.1 seconds ("slow") or in 0.8; or there
    /// and gone. 0: not to be drawn.
    /// Each is at a moment of its own, so that they do not go together.
    inline int beamAlpha(const LogicRecord &record, int how, int index, std::uint32_t clock)
    {
        const int alpha = effectAlpha(record);
        // (Radians: 363 from one to the next, and so many a second. Here in
        // 65536ths of a turn, Q8 a sixtieth of a second.)
        constexpr std::uint32_t kOneRadianASecond = 44503;
        const std::uint32_t apart = static_cast<std::uint32_t>(index) * 50675u;
        const auto wave = [clock](std::uint32_t radians, std::uint32_t from)
        {
            fx sine, cosine;
            fxSinCos(static_cast<std::uint16_t>(((clock * (radians * kOneRadianASecond)) >> 8) + from), sine, cosine);
            return static_cast<std::int32_t>(sine);
        };
        switch (how)
        {
        case 1: // slow
        case 2: // fast
        case 3: // slow, wide
        case 4: // fast, wide
        {
            // (16 and 64 of 255, in 31sts, Q8.)
            const std::int32_t much = how > 2 ? 1992 : 498;
            const std::int32_t now = (alpha << 20) + wave((how & 1) ? 2 : 8, apart) * much + (1 << 19);
            return now < (1 << 20) ? 0 : (now >= (31 << 20) ? 31 : static_cast<int>(now >> 20));
        }
        case 9: // strobe: slow, fast, faster
            return wave(4, apart) < 0 ? 0 : alpha;
        case 10:
            return wave(16, apart) < 0 ? 0 : alpha;
        case 11:
            return wave(36, apart) < 0 ? 0 : alpha;
        case 12: // flicker: slow, fast
            return wave(2, 0) + wave(17, apart) < 0 ? 0 : alpha;
        case 13:
            return wave(16, 0) + wave(23, apart) < 0 ? 0 : alpha;
        default:
            return alpha;
        }
    }

    /// Whether a Sprite is too far off to be drawn, `d` (whole units) from
    /// the eye: the converter says from where, on the maps with too many.
    inline bool spriteTooFar(const LogicRecord &record, const std::int32_t *d)
    {
        const std::uint32_t far = record.extra[3] >> 16;
        return far != 0 && static_cast<std::uint32_t>(d[0] * d[0]) + static_cast<std::uint32_t>(d[1] * d[1]) +
                                   static_cast<std::uint32_t>(d[2] * d[2]) >
                               far * far;
    }

    /// Where an Opposing Force sprite train is (HlOpfor.hpp keeps it): its
    /// way from `base`, `phase` of `travel` along it.
    inline void spriteTrainAt(const LogicState &state, fx *out)
    {
        for (int a = 0; a < 3; ++a)
            out[a] = state.base[a] +
                     static_cast<fx>((static_cast<std::int64_t>(state.travel[a]) * state.phase) >> kFractionShift);
    }

    /// Whether a Sprite or Beam record is to be seen now.
    inline bool effectSeen(const LogicRecord &record, const LogicState &state)
    {
        if (state.dead)
            return false;
        // (A sprite train: once its family has put it on its route.)
        if (record.kind == static_cast<std::uint8_t>(LogicKind::SpriteTrain))
            return state.hurt != 0;
        if (record.kind == static_cast<std::uint8_t>(LogicKind::Sprite))
            return state.running;
        // (A beam that strikes: while a strike shows. One that does not:
        // while it is on.)
        if (record.kind == static_cast<std::uint8_t>(LogicKind::Beam))
            return beamLifeMs(record) != 0 ? state.bits != 0 : state.running;
        return false;
    }

    /// Where the thing called `name` is now: the middle of an actor of that
    /// name, or of a brush that a record of that name moves. False if
    /// nothing of that name is about.
    inline bool placeOfName(const LogicWorld &w, std::uint16_t name, fx *at)
    {
        if (name == 0)
            return false;
        for (int i = 0; w.actors != nullptr && i < w.actors->count; ++i)
        {
            const ActorState &actor = w.actors->states[i];
            if (!actor.active || actor.name != name)
                continue;
            fx mins[3], maxs[3];
            if (fights(actor.kind))
                targetBox(actor, mins, maxs);
            else
                mins[2] = actor.pos[2], maxs[2] = actor.pos[2] + fxFromInt(48);
            at[0] = actor.pos[0];
            at[1] = actor.pos[1];
            at[2] = (mins[2] + maxs[2]) / 2;
            return true;
        }
        for (int i = 0; i < w.recordCount; ++i)
        {
            if (w.records[i].name != name || w.records[i].brush == kNoBrush || w.movers == nullptr)
                continue;
            const MoverHull &hull = w.movers[w.records[i].brush];
            for (int k = 0; k < 3; ++k)
                at[k] = (hull.mins[k] + hull.maxs[k]) / 2;
            return true;
        }
        return false;
    }

    /// Where a Camera record looks: the player's eye (its flag 2), the
    /// place the converter found (an info_target), or what it names,
    /// wherever that has got to. A monster is looked at where the game has
    /// its origin -- its feet (c5a1's ending looks down on the G-Man); a
    /// brush at its middle. False if there is nothing to look at.
    inline bool cameraLookAt(const LogicWorld &w, const LogicRecord &record, const PlayerState &player, fx *at)
    {
        if (record.extra[0] & 2)
        {
            for (int a = 0; a < 3; ++a)
                at[a] = player.origin[a];
            at[2] += player.viewHeight;
            return true;
        }
        if (record.extra[2] & 2)
        {
            for (int a = 0; a < 3; ++a)
                at[a] = fxFromInt(record.mins[a]);
            return true;
        }
        for (int i = 0; record.target != 0 && w.actors != nullptr && i < w.actors->count; ++i)
        {
            const ActorState &actor = w.actors->states[i];
            if (!actor.active || actor.name != record.target)
                continue;
            for (int a = 0; a < 3; ++a)
                at[a] = actor.pos[a];
            return true;
        }
        return placeOfName(w, record.target, at);
    }

    inline void cameraTurn(LogicWorld &w, const PlayerState &player, int ms)
    {
        const int index = w.camera;
        if (index < 0 || index >= w.recordCount)
            return;
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        // (A map cooked before: Game::cameraView looks straight at it.)
        if (!(record.extra[2] & 1))
            return;
        fx at[3];
        if (!cameraLookAt(w, record, player, at))
            return;
        // The game's CTriggerCamera::FollowTarget: each way turned at 0.4
        // of what is left of it a second, so it closes on what it looks at
        // and never quite gets there. (Turns << 16: a 32-bit circle.)
        const fx d[3] = {at[0] - state.base[0], at[1] - state.base[1], 0};
        const std::uint32_t goalYaw = static_cast<std::uint32_t>(fxAtan2Turns(d[1], d[0])) << 16;
        const std::int32_t goalPitch =
            static_cast<std::int32_t>(static_cast<std::int16_t>(fxAtan2Turns(at[2] - state.base[2], fxLength(d)))) * 65536;
        const auto yawLeft = static_cast<std::int32_t>(goalYaw - static_cast<std::uint32_t>(state.travel[0]));
        const auto pitchLeft = static_cast<std::int32_t>(static_cast<std::uint32_t>(goalPitch) -
                                                         static_cast<std::uint32_t>(state.travel[1]));
        state.travel[0] = static_cast<fx>(static_cast<std::uint32_t>(state.travel[0]) +
                                          static_cast<std::uint32_t>(static_cast<std::int64_t>(yawLeft) * 4 * ms / 10000));
        state.travel[1] = static_cast<fx>(state.travel[1] + static_cast<std::int64_t>(pitchLeft) * 4 * ms / 10000);
    }

    namespace detail
    {
        inline std::uint32_t effectChance(LogicWorld &w)
        {
            w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
            return w.effectSeed >> 8;
        }

        // A hurting beam's state.hurt (beamBurn).
        inline constexpr std::int32_t kBeamOnSomething = 1;
        inline constexpr std::int32_t kBeamStruck = 2;
        inline constexpr int kBeamGoneShift = 8;
        inline constexpr std::int32_t kBeamStrikeMs = 100;

        /// The ms from one of a beam's strikes to its next, as the game's
        /// (CLightning::StrikeThink): its life, and its time to strike again
        /// added -- or taken off, below 0 -- all of it or, with the game's
        /// flag 4, a share drawn each time. The game strikes again each frame
        /// when that comes to nothing: here, each tenth of a second at the
        /// most, as each strike may look for its end.
        inline std::int32_t beamNextMs(LogicWorld &w, const LogicRecord &record)
        {
            std::uint32_t again = record.extra[3] >> 16;
            if (record.maxs[1] & kBeamStrikeRandom)
                again = (again * (effectChance(w) & 0xFFFFu)) >> 16;
            const std::int32_t next = beamLifeMs(record) + ((record.maxs[1] & kBeamStrikeBack)
                                                                ? -static_cast<std::int32_t>(again)
                                                                : static_cast<std::int32_t>(again));
            return next > kBeamStrikeMs ? next : kBeamStrikeMs;
        }

        /// Where a Beam record's two ends are aimed: fixed, following
        /// something, or (its end) wherever its present strike was sent.
        inline void beamAimedEnds(const LogicWorld &w, int index, fx *from, fx *to)
        {
            const LogicRecord &record = w.records[index];
            const LogicState &state = w.states[index];
#if HLDS_WITH(UNITS) && !HLDS_WITH(DECAY)
            if ((record.maxs[1] & kBeamCarried) && expansionHooks.beamCarried != nullptr)
            {
                expansionHooks.beamCarried(w, record, from, to);
                return;
            }
#endif
#if HLDS_WITH(DECAY)
            if (record.maxs[1] & kBeamCarried)
            {
                units::beamCarried(w, record, from, to);
                return;
            }
            if (record.maxs[1] & kBeamPlaced)
            {
                for (int k = 0; k < 3; ++k)
                    from[k] = state.base[k], to[k] = state.travel[k];
                return;
            }
#endif
            if (!placeOfName(w, record.target, from))
            {
                for (int k = 0; k < 3; ++k)
                    from[k] = record.move[k];
            }
            if (placeOfName(w, record.netName, to))
                return;
            const bool picked = (record.maxs[1] & kBeamRandom) || record.auxCount > 1;
            for (int k = 0; k < 3; ++k)
                to[k] = picked ? state.travel[k] : fxFromInt(record.mins[k]);
        }
    } // namespace detail

    /// The two ends of a Beam record as they are now: as aimed, or -- one
    /// that hurts -- its end on the first thing in its way (the state's
    /// `base`, while `hurt` is not 0).
    inline void beamEnds(const LogicWorld &w, int index, fx *from, fx *to)
    {
        detail::beamAimedEnds(w, index, from, to);
        const LogicState &state = w.states[index];
        if (state.hurt & detail::kBeamOnSomething)
        {
            for (int k = 0; k < 3; ++k)
                to[k] = state.base[k];
        }
    }

    namespace detail
    {
        /// The sparks a beam was made to throw, where it starts and where it
        /// ends (CBeam::DoSparks).
        [[gnu::noinline]] inline void beamSparks(LogicWorld &w, int index)
        {
            const std::uint16_t how = static_cast<std::uint16_t>(w.records[index].maxs[1]);
            if (w.actors == nullptr || !(how & (kBeamSparkStart | kBeamSparkEnd)))
                return;
            fx ends[2][3];
            beamEnds(w, index, ends[0], ends[1]);
            for (int end = 0; end < 2; ++end)
            {
                if (!(how & (end == 0 ? kBeamSparkStart : kBeamSparkEnd)))
                    continue;
                Effect &spark = effectAdd(*w.actors, kEffectSprite, ends[end], nullptr, 14, 150);
                spark.sprite = static_cast<std::uint16_t>(CommonSprite::Glow);
                spark.colour = 0x3BFF; // (as an env_spark's)
                sparksAdd(*w.actors, ends[end]);
            }
        }
    } // namespace detail

    /// A beam that strikes at random, or picks its end from several, does
    /// so now: where this strike goes is kept in its state. False if it
    /// found nowhere to strike (the game's rule: the world within its
    /// reach, and not nearer than a tenth of it).
    inline bool beamAim(LogicWorld &w, int index)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (record.auxCount > 1 && w.aux != nullptr)
        {
            const LogicAux &place =
                w.aux[record.firstAux + w.effectSeed / 7 % record.auxCount];
            w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
            state.travel[0] = fxFromInt(static_cast<std::int16_t>(place.target));
            state.travel[1] = fxFromInt(static_cast<std::int16_t>(place.pad));
            state.travel[2] = fxFromInt(static_cast<std::int32_t>(place.delayMs));
            return true;
        }
        if (!(record.maxs[1] & kBeamRandom))
            return true;
        fx from[3];
        if (!placeOfName(w, record.target, from))
        {
            for (int k = 0; k < 3; ++k)
                from[k] = record.move[k];
        }
        const int reach = record.maxs[0];
        for (int attempt = 0; attempt < 10; ++attempt)
        {
            // A direction: any way round, and up or down by as much as not.
            w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
            fx sine, cosine, rise, flat;
            fxSinCos(static_cast<std::uint16_t>(w.effectSeed >> 8), sine, cosine);
            w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
            fxSinCos(static_cast<std::uint16_t>((w.effectSeed >> 8) % 32768 - 16384), rise, flat);
            const fx to[3] = {from[0] + fxMulShort(cosine, flat) * reach, from[1] + fxMulShort(sine, flat) * reach,
                              from[2] + rise * reach};
            const Shot shot = traceShot(*w.world, from, to);
            if (shot.fraction >= kFractionOne || shot.fraction < kFractionOne / 10)
                continue;
            for (int k = 0; k < 3; ++k)
                state.travel[k] = from[k] + static_cast<fx>((static_cast<std::int64_t>(to[k] - from[k]) *
                                                             shot.fraction) >> kFractionShift);
            return true;
        }
        return false;
    }

    /// One of the effect entities is used (logicUse sends them here).
    inline void effectUse(LogicWorld &w, PlayerState &player, int index, int useType)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        const bool on = useType == kUseToggle ? !state.running : useType != kUseOff;
        switch (static_cast<LogicKind>(record.kind))
        {
        case LogicKind::Sprite:
            // (A cycler_sprite is always there: using it stops its frames,
            // or starts them again.)
            if (record.extra[3] & 4)
            {
                state.bits = useType == kUseToggle ? state.bits ^ 1u : (useType == kUseOff ? 1u : 0u);
                break;
            }
            state.running = on;
            state.phase = 0;
            break;
        case LogicKind::Beam:
            if (beamLifeMs(record) == 0)
            {
                // (One with no end of its own finds one as it comes on.)
                const bool was = state.running;
                state.running = on && beamAim(w, index);
                if (state.running && !was && (record.maxs[1] & kBeamWhole))
                    detail::beamSparks(w, index);
                state.move = MoveState::AtTop;
            }
            else if (on != state.running && ((record.flags & kLogicToggle) || state.move != MoveState::AtTop))
            {
                // One that strikes starts a tenth of a second on, or stops
                // (a strike that shows runs out by itself), as the game's
                // (CLightning::StrikeUse). Without its flag 2, only the first
                // use that does that counts: `move` at the top, once it has.
                state.running = on;
                state.phase = detail::kBeamStrikeMs;
                state.move = MoveState::AtTop;
            }
            break;
        case LogicKind::Explosion:
            explodeAt(w, player, record.move, static_cast<int>(record.extra[0]), !(record.extra[1] & 4),
                      !(record.extra[1] & 64), !(record.extra[1] & 1),
                      (record.extra[1] & 8) ? 0 : explosionSmoke(static_cast<int>(record.extra[0])),
                      !(record.extra[1] & 32));
            if (!(record.extra[1] & 2))
                state.dead = true;
            break;
        case LogicKind::Shake:
        {
            const fx d[3] = {player.origin[0] - record.move[0], player.origin[1] - record.move[1],
                             player.origin[2] - record.move[2]};
#if HLDS_WITH(DECAY)
            // (Everywhere, or where the partner is.)
            if (const PlayerState *partner = w.coop.value.partner)
            {
                const fx far[3] = {partner->origin[0] - record.move[0], partner->origin[1] - record.move[1],
                                   partner->origin[2] - record.move[2]};
                if (record.extra[2] == 0 || fxLengthBelow(far, fxFromInt(static_cast<int>(record.extra[2]))))
                    w.coop.value.shaken = true;
            }
#endif
            if (record.extra[2] == 0 || fxLengthBelow(d, fxFromInt(static_cast<int>(record.extra[2]))))
                shakeStart(w, static_cast<fx>(record.extra[0]) << 4, static_cast<int>(record.extra[1]));
            break;
        }
        case LogicKind::Spark:
            // Only one that is switched (kLogicToggle) heeds being used, and
            // every use turns it the other way, whatever it is told. The
            // first spark comes a moment later, as the next would.
            if (!(record.flags & kLogicToggle))
                break;
            state.running = !state.running;
            state.phase = 100 + static_cast<std::int32_t>(detail::effectChance(w) %
                                                         static_cast<std::uint32_t>(record.waitMs > 100 ? record.waitMs : 100));
            break;
        case LogicKind::Shooter:
            state.running = true;
            state.bits = record.extra[0];
            state.phase = 0;
            break;
#if HLDS_WITH(OPFOR)
        case LogicKind::PitWormLock:
            if (familyHooks.lockUse != nullptr)
                familyHooks.lockUse(w, player, index);
            break;
#endif
        case LogicKind::Render:
        {
            // How solid what it names is drawn from now on: not at all, a
            // part, or as it was made. The game sets its render mode and
            // amount on each (CRenderFxManager::Use): in the normal mode an
            // amount means nothing, what it names is simply there; in any
            // other, an amount of 0 is nothing. (extra[2], format 82: its
            // flags -- 2 the amount left as it is, 4 the mode -- with 0x100;
            // a map cooked before goes by the amount alone.)
            if (record.target == 0)
                break;
            const bool known = (record.extra[2] & 0x100u) != 0;
            const bool keepAmount = (record.extra[2] & 2u) != 0, keepMode = (record.extra[2] & 4u) != 0;
            const std::uint32_t amount = record.extra[0];
            const bool normal = known && !keepMode && record.extra[1] == 0;
            // 1 shown, 0 unseen, -1 as it is.
            const int shown = normal ? 1 : (keepAmount ? -1 : (amount == 0 ? 0 : 1));
            for (int i = 0; i < w.recordCount && w.brushStates != nullptr; ++i)
            {
                if (w.records[i].name != record.target || w.records[i].brush == kNoBrush || shown < 0)
                    continue;
                w.brushStates[w.records[i].brush].look =
                    shown == 0 ? kBrushUnseen
                               : (normal || amount >= 250 ? 0 : static_cast<std::uint8_t>(1 + amount * 30 / 255));
            }
            // ... and the models by that name (Blue Shift's soldiers behind
            // their door, the gun on the floor; the G-Man who is there and
            // then is not).
            if (known && shown >= 0 && w.actors != nullptr)
            {
                ActorWorld &a = *w.actors;
                for (int i = 0; i < a.count; ++i)
                {
                    ActorState &actor = a.states[i];
                    if (actor.name != record.target)
                        continue;
                    actor.light = static_cast<std::uint8_t>(shown ? actor.light & ~kActorLightUnseen
                                                                  : actor.light | kActorLightUnseen);
                }
            }
            break;
        }
        case LogicKind::Fade:
            // extra[3]: bit 0 Fade From; with bit 31, the colour (RGB15) in
            // bits 8-23 (a map cooked before that is black).
            w.fadeFrom = (record.extra[3] & 1) != 0;
            // (Bit 1: held black first -- a map that begins in the dark.)
            w.fadeMs = w.fadeFrom && (record.extra[3] & 2) ? -static_cast<std::int32_t>(record.extra[1]) : 0;
            w.fadeWholeMs = static_cast<std::int32_t>(record.extra[0]);
            w.fadeHoldMs = static_cast<std::int32_t>(record.extra[1]);
            w.fadeDark = static_cast<std::uint8_t>(record.extra[2] > 255 ? 255 : record.extra[2]);
            w.fadeColour =
                (record.extra[3] & 0x80000000u) ? static_cast<std::uint16_t>((record.extra[3] >> 8) & 0x7FFF) : 0;
            w.fadeLevel = w.fadeFrom ? w.fadeDark : 0;
            w.fading = true;
            break;
        default:
            break;
        }
    }

    namespace detail
    {
        /// A beam that hurts, for `ms` more: it stops on the first thing in
        /// its way (an env_beam goes on past it: kBeamWhole) -- the player,
        /// someone, a brush, the world -- and burns that, so much a second
        /// (CLaser::StrikeThink, CBeam::BeamDamage): what breaks breaks, and
        /// what it fires goes off. Sparks where it
        /// starts and where it ends, if it was made to throw them. A
        /// `strike` hurts what is in its way once, by its damage, and throws
        /// its sparks at once (CLightning::StrikeThink).
        inline void beamBurn(LogicWorld &w, PlayerState &player, int index, int ms, bool strike)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (!effectSeen(record, state) || w.world == nullptr)
            {
                state.hurt = 0;
                return;
            }
            // Ten times a second, as the game's (CLaser::StrikeThink) --
            // at once as it comes on, then each tenth -- with the time since,
            // so that it burns as much a second. (`hurt`: bit 0, its end is
            // on something, as beamEnds reads it; bit 1, it has struck since
            // it came on; above them, the ms since it last did.)
            if ((state.hurt & kBeamStruck) && !strike)
            {
                const std::int32_t gone = (state.hurt >> kBeamGoneShift) + ms;
                if (gone < kBeamStrikeMs)
                {
                    state.hurt = (gone << kBeamGoneShift) | (state.hurt & (kBeamOnSomething | kBeamStruck));
                    return;
                }
                ms = gone;
            }
            state.hurt = kBeamStruck;
            fx from[3], to[3];
            beamAimedEnds(w, index, from, to);
            const Shot shot = traceShot(*w.world, from, to);
            // (One that starts inside a wall -- set into it -- is not stopped
            // by that wall.)
            std::int64_t nearest = shot.fraction > 0 ? shot.fraction : kFractionOne;
            // (What it follows is where it ends, not in its way.)
            int mover = shot.fraction > 0 ? shot.mover : -1;
            for (int r = 0; mover >= 0 && record.netName != 0 && r < w.recordCount; ++r)
            {
                if (w.records[r].name == record.netName && w.records[r].brush == static_cast<std::uint16_t>(mover))
                {
                    nearest = kFractionOne;
                    mover = -1;
                }
            }
            int struck = -1;
            const ActorWorld *a = w.actors;
            for (int n = 0; a != nullptr && n < a->count; ++n)
            {
                const ActorState &actor = a->states[n];
                if (!actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying ||
                    (actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) && !(actor.flags & kActorSolid)))
                    continue;
                fx mins[3], maxs[3];
                targetBox(actor, mins, maxs);
                std::int64_t enter = 0;
                if (lineEntersBox(from, to, mins, maxs, enter) && enter < nearest)
                {
                    nearest = enter;
                    struck = n;
                }
            }
            bool atPlayer = false;
            if (player.health > 0)
            {
                const fx tall = player.ducked ? kCrouchedFeet : kStandingFeet;
                const fx mins[3] = {player.origin[0] - fxFromInt(16), player.origin[1] - fxFromInt(16),
                                    player.origin[2] - tall};
                const fx maxs[3] = {player.origin[0] + fxFromInt(16), player.origin[1] + fxFromInt(16),
                                    player.origin[2] + tall};
                std::int64_t enter = 0;
                if (lineEntersBox(from, to, mins, maxs, enter) && enter < nearest)
                {
                    nearest = enter;
                    atPlayer = true;
                    struck = -1;
                }
            }
            const bool onBrush = !atPlayer && struck < 0 && mover >= 0 && nearest == shot.fraction;
            if (nearest < kFractionOne && !(record.maxs[1] & kBeamWhole))
            {
                // Where it stops. (A brush is met as its clip hull, a hand's
                // breadth out: brought back onto its face where that can be.
                // One it only passes beside is not met, as for a shot: of1a1's
                // green one ended in the air beside its generator.)
                fx normal[3];
                if (!((onBrush || (struck < 0 && !atPlayer)) &&
                      traceShotWall(*w.world, from, to, state.base, normal, nullptr, true)))
                {
                    for (int k = 0; k < 3; ++k)
                        state.base[k] = from[k] + static_cast<fx>((static_cast<std::int64_t>(to[k] - from[k]) * nearest) >>
                                                                  kFractionShift);
                }
                state.hurt |= kBeamOnSomething;
            }
            // (So much a second: the parts of a point are kept.)
            int dealt = record.damage;
            if (!strike)
            {
                state.speed += static_cast<fx>(record.damage) * ms;
                dealt = state.speed / 1000;
                state.speed %= 1000;
            }
            if (dealt > 0 && atPlayer)
            {
                playerHurt(player, dealt, from, kDmgEnergyBeam);
                if (w.actors != nullptr)
                    w.actors->got |= kGotHurt;
            }
            else if (dealt > 0 && struck >= 0)
            {
                monsterHurt(w, struck, dealt, false, kHitBody, kDmgEnergyBeam, kAiNone, from);
            }
            else if (dealt > 0 && onBrush)
            {
                const int taker = blowTaker(w, mover);
                if (taker >= 0)
                {
                    const fx d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
                    const fx length = fxLength(d);
                    for (int k = 0; length > 0 && k < 3; ++k)
                        w.struckFrom[k] = static_cast<fx>((static_cast<std::int64_t>(d[k]) << 12) / length);
                    logicStrike(w, player, taker, dealt, kDmgEnergyBeam);
                }
            }
            // Its sparks: now and then, at either end. (One that is drawn
            // whole and stays on threw them as it came on: effectUse.)
            if (!(record.maxs[1] & (kBeamSparkStart | kBeamSparkEnd)) ||
                (!strike && ((record.maxs[1] & kBeamWhole) || (state.timer -= ms) > 0)))
                return;
            state.timer = 150 + static_cast<std::int32_t>(effectChance(w) % 250);
            beamSparks(w, index);
        }
    } // namespace detail

    /// What the effect entities do by themselves, and the shake and the
    /// fade, for `ms` more milliseconds. (Called by monstersTick.)
    inline void effectsTick(LogicWorld &w, PlayerState &player, int ms)
    {
        if (w.shakeMs > 0)
            w.shakeMs -= ms;
        // The fade: how far it is over the picture now, of 255, as the
        // game's screen fade works it out (alpha = speed * (end - now)).
        // Into the colour over `whole`, held, then let go at once; or from
        // it, lifting from the first moment -- a fade from is not held (the
        // game's hold only keeps it in its list).
        if (w.fading)
        {
            w.fadeMs += ms;
            const std::int32_t whole = w.fadeWholeMs > 0 ? w.fadeWholeMs : 1;
            const std::int32_t along = w.fadeMs >= whole ? whole : (w.fadeMs < 0 ? 0 : w.fadeMs);
            if (w.fadeFrom)
            {
                w.fadeLevel = static_cast<std::uint8_t>(w.fadeDark * (whole - along) / whole);
                if (w.fadeMs >= whole)
                    w.fading = false;
            }
            else
            {
                w.fadeLevel = static_cast<std::uint8_t>(w.fadeDark * along / whole);
                if (w.fadeMs >= whole + w.fadeHoldMs)
                {
                    w.fading = false;
                    w.fadeLevel = 0;
                }
            }
        }
        ActorWorld *a = w.actors;
        const RecordList effects = recordsOf(w, kWalkEffects);
        for (int n = 0; n < effects.count; ++n)
        {
            const int i = effects[n];
            const LogicRecord &record = w.records[i];
            LogicState &state = w.states[i];
            if (state.dead)
                continue;
#if HLDS_WITH(DECAY)
            // (The partner's console: what only shows. The rest is the host's.)
            if (w.coop.value.guest && record.kind != static_cast<std::uint8_t>(LogicKind::Sprite) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::SpriteTrain) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::Beam) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::MirroredLaser) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::SlaveCollar) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::EmitterTarget))
                continue;
#endif
            switch (static_cast<LogicKind>(record.kind))
            {
            case LogicKind::Sprite:
            {
                if (!state.running || ((record.extra[3] & 4) && state.bits != 0))
                    break;
                // Its frame, Q8, of the frames the game's sprite has (what
                // is drawn is the nearest the atlas kept). One that plays
                // once goes out at its last.
                state.phase += static_cast<std::int32_t>((record.extra[1] * static_cast<std::uint32_t>(ms)) / 1000);
                int frames = w.sprites != nullptr && record.extra[0] < static_cast<std::uint32_t>(w.spriteCount)
                                 ? w.sprites[record.extra[0]].sourceFrames
                                 : 1;
                frames = frames < 1 ? 1 : frames;
                if ((state.phase >> 8) >= frames)
                {
                    if (record.extra[3] & 1)
                        state.running = false;
                    state.phase %= frames << 8;
                }
                break;
            }
            case LogicKind::Beam:
            {
                if (beamLifeMs(record) == 0)
                {
                    // One that was on from the start has still to find where
                    // it goes, if that is not given. It burns so much a
                    // second while it is on.
                    if (state.running && state.move == MoveState::AtBottom)
                    {
                        state.move = MoveState::AtTop;
                        state.running = beamAim(w, i);
                    }
                    if (record.damage != 0)
                        detail::beamBurn(w, player, i, ms, false);
                    break;
                }
                // A strike's time runs out; and, while it is on, the time to
                // the next runs down. Each strike hurts once, as it comes.
                if (state.bits != 0)
                    state.bits = state.bits > static_cast<std::uint32_t>(ms) ? state.bits - ms : 0;
                if (state.running && (state.phase -= ms) <= 0)
                {
                    state.bits = beamAim(w, i) ? static_cast<std::uint32_t>(beamLifeMs(record)) : 0;
                    state.phase += detail::beamNextMs(w, record);
                    if (state.phase <= 0)
                        state.phase = detail::kBeamStrikeMs;
                    if (state.bits != 0 &&
                        (record.damage != 0 || (record.maxs[1] & (kBeamSparkStart | kBeamSparkEnd))))
                        detail::beamBurn(w, player, i, 0, true);
                }
                break;
            }
            case LogicKind::WarpBall:
            case LogicKind::SpriteTrain:
            case LogicKind::Wire:
            case LogicKind::BlowerCannon:
            case LogicKind::XenReturn:
#if HLDS_WITH(OPFOR)
            case LogicKind::Mortar:
            case LogicKind::MortarWheel:
#endif
                // (Blue Shift's, Opposing Force's: their families',
                // HlShift.hpp, HlOpfor.hpp, in their own programs only.
                // Decay's: HlDecay.hpp.)
#if HLDS_WITH(DECAY)
                if (activeGame == kGameDecay || activeEdition == kEditionPs2)
                {
                    decay::logicTick(w, player, i, ms);
                    break;
                }
#endif
#if HLDS_WITH(SHIFT) || HLDS_WITH(OPFOR)
                if (expansionHooks.logicTick != nullptr)
                    expansionHooks.logicTick(w, player, i, ms);
#elif HLDS_WITH(HALFLIFE) && HLDS_WITH(UNITS)
                if (expansionHooks.ps2Tick != nullptr)
                    expansionHooks.ps2Tick(w, player, i, ms);
#endif
                break;
#if HLDS_WITH(UNITS) && !HLDS_WITH(DECAY)
            case LogicKind::EyeScanner:
            case LogicKind::HitCounter:
                if (expansionHooks.ps2Tick != nullptr)
                    expansionHooks.ps2Tick(w, player, i, ms);
                break;
#endif
#if HLDS_WITH(DECAY)
            case LogicKind::EyeScanner:
            case LogicKind::MissionEnd:
            case LogicKind::ModelTrain:
            case LogicKind::MirroredLaser:
            case LogicKind::SlaveCollar:
            case LogicKind::EmitterTarget:
                decay::logicTick(w, player, i, ms);
                break;
#endif
#if HLDS_WITH(DECAY) && HLDS_WITH(HALFLIFE)
            case LogicKind::HitCounter: units::hitsTick(w, player, i); break;
#endif
            case LogicKind::Spark:
                if (!state.running || (state.phase -= ms) > 0)
                    break;
                state.phase = 100 + static_cast<std::int32_t>(detail::effectChance(w) %
                                                              static_cast<std::uint32_t>(record.waitMs > 100 ? record.waitMs : 100));
                if (a != nullptr)
                {
                    Effect &spark = effectAdd(*a, kEffectSprite, record.move, nullptr, 14, 150);
                    spark.sprite = static_cast<std::uint16_t>(CommonSprite::Glow);
                    spark.colour = 0x3BFF; // a yellow white
                    // ... and its streaks (UTIL_Sparks).
                    sparksAdd(*a, record.move);
                }
                // One of its six sounds, at 0.10..0.30 of full, carrying as
                // the game's normal attenuation does (DoSpark). A map cooked
                // before has only the one, in `move`.
                if (w.heard != nullptr && record.extra[3] != 0)
                {
                    // (Always six of them: a constant, not a divide.)
                    const std::uint32_t one = detail::effectChance(w) % 6u;
                    w.heard->add(static_cast<std::uint16_t>(record.extra[one / 2] >> (one % 2 * 16)), record.move,
                                 13 + static_cast<int>(detail::effectChance(w) % 26), kRadiusLarge);
                }
                else if (w.heard != nullptr && w.sounds != nullptr && w.sounds[i].move != kNoSound)
                    w.heard->add(w.sounds[i].move, record.move, 90, kRadiusMedium);
                break;
            case LogicKind::Shooter:
                if (!state.running || (state.phase -= ms) > 0)
                    break;
                state.phase = static_cast<std::int32_t>(record.extra[1]);
                if (a != nullptr)
                {
                    // Along its way, a little to every side.
                    const int speed = static_cast<int>(record.extra[2]);
                    fx velocity[3];
                    for (int k = 0; k < 3; ++k)
                        velocity[k] = fxFromInt(speed) / 1000 * record.mins[k] +
                                      fxFromInt(static_cast<int>(detail::effectChance(w) % 61) - 30) *
                                          (speed / 100 + 1) / 3;
                    const int pieces = gibPieces(*a, static_cast<int>(record.damage) - 1);
                    if (pieces != 0)
                    {
                        // A piece of its model, tumbling.
                        Gib &gib = gibAdd(*a, record.damage - 1,
                                          static_cast<int>(detail::effectChance(w) % static_cast<std::uint32_t>(pieces)),
                                          record.move, velocity, static_cast<int>(record.extra[3]));
                        gib.yaw = static_cast<std::uint16_t>(detail::effectChance(w));
                        gib.spin = static_cast<std::int16_t>(30 + detail::effectChance(w) % 60);
                    }
                    else if (projectileAdd(*a, kShotGib, record.move, velocity, static_cast<int>(record.extra[3])) &&
                             record.maxs[0] > 0)
                    {
                        // Its sprite (the newest shot is the one just made).
                        for (Projectile &shot : a->shots)
                        {
                            if (shot.active && shot.kind == kShotGib && shot.sprite == 0xFFFF &&
                                shot.leftMs == static_cast<std::int32_t>(record.extra[3]))
                                shot.sprite = static_cast<std::uint16_t>(record.maxs[0] - 1);
                        }
                    }
                }
                if (state.bits > 0)
                    --state.bits;
                if (state.bits == 0)
                {
                    state.running = false;
                    if (!(record.flags & kLogicToggle))
                        state.dead = true;
                }
                // (With no time between them, all at once.)
                if (record.extra[1] == 0 && state.running)
                    --n;
                break;
            default:
                break;
            }
        }
    }
} // namespace hldata
