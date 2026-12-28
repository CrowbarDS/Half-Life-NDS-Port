#pragma once

// Wall units that are models, which the PlayStation 2 version brought: Decay's
// game has them, and Half-Life's when its maps are that version's (HlPs2.hpp).
// The arm of a charger, which wakes for whoever comes near, unfolds, turns to
// them, gives, and folds away; the health one's tank, which sinks as it empties;
// the suit one's rings, and the arc between its prongs; and the shutter and
// pictures of an eye scanner.
//
// Only what is seen of them. What USE does is chargerUse's (HlMonsters.hpp)
// and eyeUse's, and goes by none of this.
//
// Of two consoles the host picks the clips and the skins, which the partner's
// shows as it is told (HlCoopSync.hpp). Where an arm points, how full a tank
// is, the rings and the arc, each console works out for itself. The clip a
// unit is in is all it remembers, so that a save has nothing more to keep.
//
// Included by HlDecay.hpp and HlPs2.hpp.

#include "HlGame.hpp"

#if HLDS_WITH(UNITS)

namespace hldata::units
{
    inline constexpr int kWakeUnits = 64; ///< an arm wakes for a player this near
    inline constexpr int kArcUnits = 768; ///< an arc is there for a player this near: past it, a few dots
    inline constexpr int kArmTurn = 65;   ///< how fast an arm turns: turns / 65536 a ms (a circle a second)
    inline constexpr int kRingTurn = 13;  ///< ... and a ring, as it gives (70 degrees a second)
    inline constexpr int kTankSinks = 10; ///< units, from full to empty
    /// How long the partner is taken to be using a unit after they last said so.
    inline constexpr std::int32_t kPartnerUseMs = 1000;

    struct ArmClips
    {
        std::uint32_t rest, wake, ready, give, hold, done, fold;
    };
    inline constexpr ArmClips kHealthArm = {nameHash("inactive"), nameHash("deploy"), nameHash("prep_shot"), nameHash("give_shot"),
                                            nameHash("shot_idle"), nameHash("retract_shot"), nameHash("retract_arm")};
    inline constexpr ArmClips kSuitArm = {nameHash("rest"), nameHash("deploy"), nameHash("prep_charge"), nameHash("give_charge"),
                                          nameHash("charge_idle"), nameHash("retract_charge"), nameHash("retract_arm")};

    /// The clip it is in (a nameHash; 0: it has none).
    inline std::uint32_t clipOf(const ActorWorld &a, const ActorState &actor)
    {
        const ModelView *model = actorModel(a, actor);
        return model != nullptr && actor.clip >= 0 ? model->clips[actor.clip].name : 0;
    }

    /// The actor a record keeps as its number and one; nullptr: none.
    inline ActorState *part(const LogicWorld &w, std::uint32_t kept)
    {
        if (w.actors == nullptr || kept == 0 || kept > static_cast<std::uint32_t>(w.actors->count))
            return nullptr;
        ActorState &actor = w.actors->states[kept - 1];
        return actor.active ? &actor : nullptr;
    }

    /// Where the nearer living player is of those within `reach` units of
    /// `at`; nullptr: nobody is.
    inline const fx *nearest(const LogicWorld &w, const PlayerState &player, const fx *at, int reach)
    {
        const fx *best = nullptr;
        fx most = fxFromInt(reach);
        const auto look = [&](const fx *where)
        {
            const fx d[3] = {where[0] - at[0], where[1] - at[1], where[2] - at[2]};
            if (!fxLengthAtMost(d, most))
                return;
            best = where;
            most = fxLength(d);
        };
        if (player.health > 0)
            look(player.origin);
#if HLDS_WITH(DECAY)
        if (const PlayerState *partner = w.coop.value.partner; partner != nullptr && partner->health > 0)
            look(partner->origin);
        if (w.coop.value.guest)
        {
            // (The other one is an actor here.)
            for (int i = 0; i < w.actors->count; ++i)
            {
                const ActorState &other = w.actors->states[i];
                if (other.kind == static_cast<std::uint8_t>(ActorKind::Player) && other.active && other.ai != kAiDead)
                    look(other.pos);
            }
        }
#else
        (void)w;
#endif
        return best;
    }

    /// A charger, a frame of it.
    inline void chargerShow(LogicWorld &w, const PlayerState &player, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        ActorState *const arm = part(w, record.extra[1]);
        if (state.travel[1] > 0) // (the partner's use: coopRecordTake)
            state.travel[1] -= ms;
        if (arm == nullptr)
            return;
        const ActorWorld &a = *w.actors;
        const bool suit = record.kind == static_cast<std::uint8_t>(LogicKind::SuitCharger);
        const ArmClips &clips = suit ? kSuitArm : kHealthArm;
        const std::uint32_t clip = clipOf(a, *arm);
        const int holds = chargerCapacity(w, record);
        const bool empty = static_cast<int>(state.bits) >= holds;

        // Turned to them while it is up and not at them.
        const fx *who = nearest(w, player, arm->pos, kWakeUnits);
        if (who != nullptr && (clip == clips.wake || clip == clips.ready || clip == clips.fold))
        {
            const std::uint16_t to = fxAtan2Turns(who[1] - arm->pos[1], who[0] - arm->pos[0]);
            const std::int32_t off = static_cast<std::int16_t>(to - arm->yaw - arm->aimYaw), most = ms * kArmTurn;
            arm->aimYaw = static_cast<std::int16_t>(arm->aimYaw + (off > most ? most : (off < -most ? -most : off)));
        }
        if (suit)
        {
            if (clip == clips.hold)
                arm->wantPitch = static_cast<std::uint16_t>(arm->wantPitch + ms * kRingTurn);
            if (record.extra[2] != 0 && record.extra[2] <= static_cast<std::uint32_t>(w.recordCount))
                w.states[record.extra[2] - 1].running = !empty && nearest(w, player, arm->pos, kArcUnits) != nullptr;
        }
        ActorState *const tank = suit ? nullptr : part(w, record.extra[2]);
        // (Its `thinkMs`: what it was last set by, that it is worked out
        // only as that changes.)
        if (tank != nullptr && tank->thinkMs != static_cast<std::int32_t>(state.bits) && holds > 0)
        {
            tank->thinkMs = static_cast<std::int32_t>(state.bits);
            tank->reach = -fxFromInt(kTankSinks) * (empty ? holds : tank->thinkMs) / holds;
        }
#if HLDS_WITH(DECAY)
        if (w.coop.value.guest)
            return;
#endif

        // (The partner takes out of it on their own console, and says so.)
        const bool used = state.running || state.travel[1] > 0;
        if (tank != nullptr)
        {
            constexpr std::uint32_t kSlosh = nameHash("slosh"), kToRest = nameHash("to_rest");
            const std::uint32_t is = clipOf(a, *tank);
            if (used && (is != kSlosh || tank->finished))
                actorPlay(a, *tank, kSlosh, true);
            else if (!used && is == kSlosh)
                actorPlay(a, *tank, kToRest, true);
            else if (is == kToRest && tank->finished)
                actorPlay(a, *tank, nameHash("still"), true);
        }
        arm->skin = empty ? 1 : 0;
        // (The suit's sleeps where the two are slaves: it has nothing for
        // them.)
#if HLDS_WITH(DECAY)
        const bool wanted = who != nullptr && !empty && !(suit && slavePlayers);
#else
        const bool wanted = who != nullptr && !empty;
#endif
        std::uint32_t next = 0;
        if (clip == clips.rest)
            next = wanted ? clips.wake : 0;
        else if (clip == clips.ready)
            next = used ? clips.give : (wanted ? 0 : clips.fold);
        else if (clip == clips.hold)
            next = used ? 0 : clips.done;
        else if (arm->finished)
            next = clip == clips.give ? clips.hold : (clip == clips.fold ? clips.rest : clips.ready);
        if (next != 0)
            actorPlay(a, *arm, next, true);
    }

    /// Looked into: from the start again, if it was looking already --
    /// but not by a stranger while it looks at the one it knows. (In the
    /// mod it is: a player's USE just after the guard's, and dy_accident1's
    /// door stays shut for good.)
    ///
    /// The PlayStation 2 version's own (`waitMs`: how many of its pictures it
    /// shows) fires as it is looked into, and its map does the blinking and the
    /// waiting; one that is locked (extra[2]) knows whoever the map sends.
    inline void eyeUse(LogicWorld &w, PlayerState &player, int index, int caller, int depth)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (record.waitMs > 0)
        {
            const bool passes = record.extra[2] == 0 || caller >= 0;
            if (state.running && (state.bits != 0 || !passes))
                return;
            state.running = true;
            state.timer = kEyeScanBlinkMs;
            state.phase = 1;
            state.bits = passes;
            logicFire(w, player, static_cast<std::uint16_t>(record.extra[passes ? 0 : 1]), index, kUseToggle, depth);
            return;
        }
        const bool known = record.extra[2] == 0 || (caller >= 0 && w.records[caller].name == record.extra[2]);
        if (state.running && state.bits != 0 && !known)
            return;
        state.running = true;
        state.timer = kEyeScanWaitMs;
        state.phase = 0;
        state.bits = known;
    }

    inline void eyeTick(LogicWorld &w, PlayerState &player, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (!state.running || (state.timer -= ms) > 0)
            return;
        state.timer += kEyeScanBlinkMs;
        if (record.waitMs > 0)
        {
            state.running = ++state.phase <= record.waitMs;
            return;
        }
        const fx at[3] = {fxFromInt((record.mins[0] + record.maxs[0]) / 2), fxFromInt((record.mins[1] + record.maxs[1]) / 2),
                          fxFromInt((record.mins[2] + record.maxs[2]) / 2)};
        auto heard = [&](std::uint16_t sound)
        {
            if (w.heard != nullptr && sound != kNoSound)
                w.heard->add(sound, at, 108, kRadiusMedium);
        };
        const LogicSound none = {kNoSound, kNoSound, kNoSound, kNoSound, kNoSound, kNoSound};
        const LogicSound &sounds = w.sounds != nullptr ? w.sounds[index] : none;
        heard(sounds.move);
        if (++state.phase <= kEyeScanBlinks)
            return;
        // (Done before it fires: what it sets off may use it again.)
        state.running = false;
        const bool passes = state.bits != 0;
        heard(passes ? sounds.unlocked : sounds.locked);
        logicFire(w, player, static_cast<std::uint16_t>(record.extra[passes ? 0 : 1]), index, kUseToggle, 0);
    }

    /// The ends of a beam that an actor carries (kBeamCarried), as that is
    /// posed now; without its model, at where it is.
    inline void beamCarried(const LogicWorld &w, const LogicRecord &record, fx *from, fx *to)
    {
        for (int k = 0; k < 3; ++k)
            from[k] = to[k] = record.move[k];
        for (int i = 0; w.actors != nullptr && i < w.actors->count; ++i)
        {
            const ActorState &actor = w.actors->states[i];
            if (!actor.active || actor.name != record.target)
                continue;
            for (int end = 0; end < 2; ++end)
            {
                const int which = (static_cast<std::uint16_t>(record.maxs[2]) >> (end * 8)) & 0xFF;
                fx *at = end == 0 ? from : to;
                for (int k = 0; which != 0 && k < 3; ++k)
                    at[k] = actor.pos[k];
                if (which != 0)
                    actorAttachment(*w.actors, actor, which - 1, at);
            }
            return;
        }
    }

    /// An eye scanner: open while it looks, and the picture it has got to.
    inline void eyeShow(LogicWorld &w, int index)
    {
        const LogicState &state = w.states[index];
        ActorState *const eye = part(w, w.records[index].extra[3]);
        if (eye == nullptr)
            return;
        eye->skin = static_cast<std::uint8_t>(state.running && state.phase > 0 ? (state.phase - 1) % kEyeScanPictures + 1 : 0);
        const std::uint32_t clip = clipOf(*w.actors, *eye);
        constexpr std::uint32_t kShut = nameHash("idle_closed"), kOpen = nameHash("idle_open"), kOpens = nameHash("activate"),
                                kShuts = nameHash("deactivate");
        if (clip == kShut && state.running)
            actorPlay(*w.actors, *eye, kOpens, true);
        else if (clip == kOpen && !state.running)
            actorPlay(*w.actors, *eye, kShuts, true);
        else if ((clip == kOpens || clip == kShuts) && eye->finished)
            actorPlay(*w.actors, *eye, clip == kOpens ? kOpen : kShut, false);
    }

#if HLDS_WITH(HALFLIFE)
    /// A LogicKind::HitCounter used: its lesson starts over.
    inline void hitsForgotten(LogicWorld &w, int index)
    {
        w.states[index].bits = 0;
    }
    /// ... and each frame: its figure hurt since the last is a shot at it,
    /// which costs it nothing. (It is given more health than any shot takes,
    /// once it has been given its own.)
    inline void hitsTick(LogicWorld &w, PlayerState &player, int index)
    {
        constexpr std::int16_t kWhole = 20000, kLeast = 10000;
        const LogicRecord &record = w.records[index];
        ActorState *const who = part(w, record.extra[2]);
        if (who == nullptr || who->health == kWhole)
            return;
        const bool shot = who->health > kLeast;
        who->health = kWhole;
        if (!shot)
            return;
        // (A lesson in Lock-On: a shot counts only with it held on the
        // figure -- unless the player does without it, its setting off.)
        if (w.lockedOn.value != kLockOff && w.lockedOn.value != static_cast<int>(record.extra[2]) - 1 + kLockFirst)
            logicFire(w, player, static_cast<std::uint16_t>(record.extra[1]), index, kUseToggle, 1);
        else if (++w.states[index].bits == record.extra[0])
            logicUseTargets(w, player, index, kUseToggle, 0);
    }
#endif
} // namespace hldata::units

#endif
