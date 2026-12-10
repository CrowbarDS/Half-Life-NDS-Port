#pragma once

// Opposing Force's own (the family kFamilyOpfor: dll/family/, loaded with
// each Opposing Force map and with nothing else; a DSi's only). What of it
// the core reaches is what it sets as it comes -- its kinds' tables
// (aiFamilyKind), its schedules (aiFamilySchedules, in the save's block of
// its own: HlAiSave.hpp) and the hooks (expansionHooks, HlLogic.hpp) -- and
// clears as it goes; the core names none of its code, and none of it is in
// the program.
//
// Its people (the grunts on the player's side, their medic and engineer,
// Otis, the drill sergeant), Race X, its weapons and its map rules come in
// one at a time (the Opposing Force plan's map blocks).
//
// Included at the end of HlMonsters.hpp.

#include "HlGame.hpp"
#include "HlMapRules.hpp"
#include "HlSkillOpfor.hpp"
#include "HlOpforWire.hpp"
#include "HlOpforDisplacer.hpp"
#include "HlOpforShock.hpp"
#include "HlOpforMortar.hpp"

namespace hldata::opfor::spore
{
    // (A shock trooper's spore, and the launcher's: HlOpforTrooper.hpp,
    // after the soldiers.)
    inline void tick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms);
    inline void rocketTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms);
}
namespace hldata::opfor::pitdrone
{
    // (A pit drone's spike: HlOpforDrone.hpp.)
    inline void spikeTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms);
}
namespace hldata::opfor::gonome
{
    // (A gonome's guts: HlOpforGonome.hpp.)
    inline void gutsTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms);
}
namespace hldata::opfor::voltigore
{
    // (A voltigore's bolt: HlOpforVoltigore.hpp.)
    inline void boltTick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms);
}

namespace hldata::opfor
{
    namespace detail
    {
        // ------------------------------------------------- the sprite trains

        // env_spritetrain (LogicKind::SpriteTrain): a sprite taken from path
        // corner to corner as a func_train is (the game's CSpriteTrain), but
        // with no brush to move -- where it is, its state: `base`, and
        // `phase` of `travel` from it (spriteTrainAt). `bits`: the corner it
        // is at, or (kTrainHeadingTo) on its way to; `hurt`: put on its
        // route; `timer`: its wait at a corner, its own to count.
        inline constexpr std::uint32_t kTrainHeadingTo = 0x10000;

        inline void spriteTrainArrive(LogicWorld &w, PlayerState &player, int index, std::uint16_t corner);

        /// Off to the corner after the one it is at: from where it is, at the
        /// speed the corner it leaves gives (if any) -- or put on it at once
        /// if that one says so (SF_CORNER_TELEPORT).
        inline void spriteTrainNext(LogicWorld &w, PlayerState &player, int index)
        {
            LogicState &state = w.states[index];
            const auto at = static_cast<std::uint16_t>(state.bits);
            if (at == kNoCorner || at >= w.cornerCount || w.corners[at].next == kNoCorner)
            {
                state.running = false; // the end of the line
                return;
            }
            const PathCorner &here = w.corners[at];
            if (here.speed != 0)
                state.speed = here.speed;
            fx now[3];
            spriteTrainAt(state, now);
            const PathCorner &to = w.corners[here.next];
            for (int a = 0; a < 3; ++a)
            {
                state.base[a] = (to.flags & kCornerTeleport) ? to.pos[a] : now[a];
                state.travel[a] = (to.flags & kCornerTeleport) ? 0 : to.pos[a] - now[a];
            }
            state.phase = 0;
            state.timer = -1;
            if (to.flags & kCornerTeleport)
            {
                spriteTrainArrive(w, player, index, here.next);
                return;
            }
            state.bits = here.next | kTrainHeadingTo;
            state.move = MoveState::GoingUp;
        }

        /// At a corner: what it fires, then its wait (or, one that says so,
        /// to be used again) before the next.
        inline void spriteTrainArrive(LogicWorld &w, PlayerState &player, int index, std::uint16_t corner)
        {
            LogicState &state = w.states[index];
            const PathCorner &here = w.corners[corner];
            state.bits = corner;
            for (int a = 0; a < 3; ++a)
            {
                state.base[a] = here.pos[a];
                state.travel[a] = 0;
            }
            state.phase = 0;
            state.move = MoveState::AtBottom;
            logicFire(w, player, here.fireTarget, index, kUseToggle, 0);
            if (here.flags & kCornerWaitForUse)
            {
                state.running = false;
                state.timer = -1;
                return;
            }
            state.timer = here.waitMs > 0 ? here.waitMs : 0;
        }

        /// Each frame: put on its first corner the first time (and, with no
        /// name to be used by, set off); on its way, along it at its speed;
        /// at a corner, its wait.
        inline void spriteTrainTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (state.hurt == 0)
            {
                state.hurt = 1;
                state.speed = record.speed;
                state.bits = kNoCorner;
                if (record.firstAux < w.cornerCount)
                    spriteTrainArrive(w, player, index, record.firstAux);
                state.timer = -1;
                state.running = (record.flags & kLogicStartOpen) != 0;
                if (state.running)
                    spriteTrainNext(w, player, index);
                return;
            }
            if (!state.running)
                return;
            if (state.move == MoveState::GoingUp)
            {
                const fx distance = fxLength(state.travel);
                std::int32_t step = kFractionOne;
                if (distance > 0 && state.speed > 0)
                {
                    const std::int64_t travelMs = (static_cast<std::int64_t>(distance) * 1000) / state.speed;
                    if (travelMs > ms)
                        step = static_cast<std::int32_t>((static_cast<std::int64_t>(ms) << kFractionShift) / travelMs);
                }
                std::int32_t phase = state.phase + step;
                if (phase > kFractionOne || phase < state.phase)
                    phase = kFractionOne;
                state.phase = phase;
                if (phase == kFractionOne)
                    spriteTrainArrive(w, player, index, static_cast<std::uint16_t>(state.bits));
                return;
            }
            if (state.timer >= 0 && (state.timer -= ms) <= 0)
            {
                state.timer = -1;
                spriteTrainNext(w, player, index);
            }
        }

        /// Used: stopped, it sets off (on to where it was going); going, it
        /// stops where it is -- the game's SF_TRAIN_WAIT_RETRIGGER.
        inline void spriteTrainUse(LogicWorld &w, PlayerState &player, int index)
        {
            LogicState &state = w.states[index];
            if (state.hurt == 0)
                spriteTrainTick(w, player, index, 0);
            if (state.running)
            {
                state.running = false;
                return;
            }
            state.running = true;
            if (state.bits & kTrainHeadingTo)
            {
                // (Stopped on its way: on to the same corner, from here.)
                fx now[3];
                spriteTrainAt(state, now);
                const PathCorner &to = w.corners[static_cast<std::uint16_t>(state.bits)];
                for (int a = 0; a < 3; ++a)
                {
                    state.base[a] = now[a];
                    state.travel[a] = to.pos[a] - now[a];
                }
                state.phase = 0;
                state.move = MoveState::GoingUp;
                return;
            }
            spriteTrainNext(w, player, index);
        }

    } // namespace detail

    // ================================================================ Otis

    /// What one of the people of the family drops as he dies (DropItem):
    /// the converter's dormant record of `kind` at his place in the map,
    /// woken a little ahead of him and let fall.
    inline void wakeDrop(AiCtx &c, ItemKind kind)
    {
        if (c.index >= c.a.recordCount || c.a.records == nullptr || c.w.world == nullptr)
            return;
        const ActorRecord &mine = c.a.records[c.index];
        fx forward[3];
        aiForward(c.me.yaw, forward);
        for (int slot = 0; slot < c.a.recordCount && slot < c.a.count; ++slot)
        {
            const ActorRecord &record = c.a.records[slot];
            if (record.kind != static_cast<std::uint8_t>(ActorKind::Item) || !(record.flags & kActorDormant) ||
                (record.item & 0xFF) != static_cast<std::uint32_t>(kind) || c.a.states[slot].active ||
                record.origin[0] != mine.origin[0] || record.origin[1] != mine.origin[1] ||
                record.origin[2] != mine.origin[2])
                continue;
            actorSetup(c.a, slot, record, *c.w.world);
            ActorState &item = c.a.states[slot];
            item.flags &= static_cast<std::uint8_t>(~kActorDormant);
            item.pos[0] = c.me.pos[0] + forward[0] * 24;
            item.pos[1] = c.me.pos[1] + forward[1] * 24;
            item.pos[2] = c.me.pos[2] + fxFromInt(36);
            pointToFloor(*c.w.world, item.pos, fxFromInt(128));
            actorPlaceBox(c.a, slot);
            return;
        }
    }

    /// Otis (monster_otis): a guard of Black Mesa's -- Barney's ways (his
    /// schedules, his following, his talk: barney:: and talk::, core) in
    /// otis.mdl, with a Desert Eagle (the game's BULLET_MONSTER_357: the
    /// player's eagle's damage, sk_plr_eagle) and no helmet, in his own
    /// voice (kVoiceOtis). His body: the gun group 1 a step (0 holstered, 1
    /// drawn, 2 a donut), his head 3 (two heads).
    namespace otis
    {
        inline void gunTo(AiCtx &c, int gun)
        {
            c.me.body = static_cast<std::uint8_t>((c.me.body >= 3 ? 3 : 0) + gun);
        }
        inline int gunOf(const AiCtx &c) { return c.me.body - (c.me.body >= 3 ? 3 : 0); }

        inline void animEvent(AiCtx &c, int event)
        {
            switch (event)
            {
            case barney::kAeShoot:
                barney::firePistol(c, skillOpfor(skillLevelOf(c.w)).plrEagle, CommonSound::EagleShot);
                break;
            case barney::kAeDraw:
                gunTo(c, 1);
                c.me.gun = 2;
                break;
            case barney::kAeHolster:
                gunTo(c, 0);
                c.me.gun = 0;
                break;
            default: break;
            }
        }

        /// TraceAttack: a vest takes half of a bullet, a cut or a blast --
        /// and there is no helmet: the head takes all.
        inline void hit(AiDamage &d)
        {
            if ((d.group == 2 || d.group == kHitStomach) && (d.type & (kDmgBullet | kDmgSlash | kDmgBlast)))
                d.amount /= 2;
            else if (d.group == 10)
                d.group = kHitHead;
        }
        inline bool traceAttack(AiCtx &, AiDamage &d)
        {
            hit(d);
            return true;
        }

        /// Killed: his gun back in its holster (the game drops a
        /// weapon_eagle, which is still to come).
        /// Killed: his Desert Eagle dropped (not with his donut in hand:
        /// the game's gun group has no other), his holster seen empty-handed.
        inline bool killed(AiCtx &c)
        {
            if (gunOf(c) != 2)
            {
                wakeDrop(c, ItemKind::Eagle);
                gunTo(c, 0);
            }
            talk::killed(c);
            return false;
        }

        inline void started(AiCtx &c)
        {
            c.m.talk.voicePitch = 100;
            // (His gun as a save left it.)
            if (gunOf(c) == 1)
                c.me.gun = 2;
            talk::started(c);
        }

        inline const AiKind &kind()
        {
            static const AiKind k = []
            {
                AiKind k = barney::kind();
                k.kind = static_cast<std::uint8_t>(ActorKind::Otis);
                k.animEvent = animEvent;
                k.traceAttack = traceAttack;
                k.killed = killed;
                k.started = started;
                return k;
            }();
            return k;
        }
    } // namespace otis

    /// The boot camp's drill sergeant (monster_drillsergeant): Barney's ways
    /// as Otis has them, in drill.mdl, with no gun -- nothing to draw (in a
    /// fight he is taken to have it out, so he never waits to draw it),
    /// nothing to shoot, nothing dropped -- on the soldiers' side
    /// (kindClass), in his own voice (kVoiceDrill). His body: the map's.
    namespace drill
    {
        inline void animEvent(AiCtx &, int) {}
        inline bool checkRange1(AiCtx &, fx, fx) { return false; }
        inline bool killed(AiCtx &c)
        {
            talk::killed(c);
            return false;
        }
        inline void started(AiCtx &c)
        {
            c.m.talk.voicePitch = 100;
            c.me.gun = 2;
            talk::started(c);
        }

        inline const AiKind &kind()
        {
            static const AiKind k = []
            {
                AiKind k = barney::kind();
                k.kind = static_cast<std::uint8_t>(ActorKind::DrillSergeant);
                k.animEvent = animEvent;
                k.checkRange1 = checkRange1;
                k.killed = killed;
                k.started = started;
                return k;
            }();
            return k;
        }
    } // namespace drill

    /// The boot camp's recruits (monster_recruit): the drill sergeant's
    /// ways, in recruit.mdl, in their own voice (kVoiceRecruit).
    namespace recruit
    {
        inline const AiKind &kind()
        {
            static const AiKind k = []
            {
                AiKind k = drill::kind();
                k.kind = static_cast<std::uint8_t>(ActorKind::Recruit);
                return k;
            }();
            return k;
        }
    } // namespace recruit

    namespace detail
    {
        // ------------------------------------------------------- the hooks

        // (What was set before: a build with every family linked in -- the
        // host's -- has Blue Shift's too, whose kinds go on to it.)
        inline ExpansionHooks before;

        inline void logicUseHook(LogicWorld &w, PlayerState &player, int index, int useType, int depth)
        {
            if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::SpriteTrain))
                spriteTrainUse(w, player, index);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::Wire))
                wire::use(w, player, index);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::BlowerCannon))
                shock::cannonUse(w, player, index);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::Mortar))
                mortar::use(w, player, index, useType);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::MortarWheel))
                mortar::wheelUse(w, index);
            else if (maprules::use(w, player, index, useType, depth))
                return;
            else if (before.logicUse != nullptr)
                before.logicUse(w, player, index, useType, depth);
        }
        /// Its projectiles (kShotFirstOpFor on).
        inline void shotTickHook(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
        {
            if (shot.kind == kShotShockBeam)
                shock::tick(w, player, shot, ms);
            else if (shot.kind == kShotSpore || shot.kind == kShotSporeThrown || shot.kind == kShotSporePlant)
                spore::tick(w, player, shot, ms);
            else if (shot.kind == kShotSporeRocket)
                spore::rocketTick(w, player, shot, ms);
            else if (shot.kind == kShotPitSpike)
                pitdrone::spikeTick(w, player, shot, ms);
            else if (shot.kind == kShotGuts)
                gonome::gutsTick(w, player, shot, ms);
            else if (shot.kind == kShotDisplacer)
                displacer::tick(w, player, shot, ms);
            else if (shot.kind == kShotVoltigoreBolt)
                voltigore::boltTick(w, player, shot, ms);
            else if (shot.kind == kShotMortar)
                mortar::shellTick(w, player, shot, ms);
            else
                shot.active = false;
        }
        inline void logicTickHook(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::SpriteTrain))
                spriteTrainTick(w, player, index, ms);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::Wire))
                wire::tick(w, player, index, ms);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::BlowerCannon))
                shock::cannonTick(w, player, index, ms);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::XenReturn))
                displacer::xenReturnTick(w, player, index);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::Mortar))
                mortar::tick(w, player, index, ms);
            else if (w.records[index].kind == static_cast<std::uint8_t>(LogicKind::MortarWheel))
                mortar::wheelTick(w, index, ms);
            else if (before.logicTick != nullptr)
                before.logicTick(w, player, index, ms);
        }
    } // namespace detail
} // namespace hldata::opfor

#include "HlOpforAlly.hpp"
#include "HlOpforMedic.hpp"
#include "HlOpforTorch.hpp"
#include "HlOpforAssassin.hpp"
#include "HlOpforTrooper.hpp"
#include "HlOpforDrone.hpp"
#include "HlOpforGonome.hpp"
#include "HlOpforVoltigore.hpp"
#include "HlOpforWeapons.hpp"

namespace hldata::opfor
{
    /// The family's schedules, in the order the save's block has them:
    /// append only.
    inline const AiSchedule *const kSchedules[] = {
        &grunt::slFail,          &grunt::slCombatFail,     &grunt::slVictoryDance,      &grunt::slEstablishLineOfFire,
        &grunt::slFoundEnemy,    &grunt::slCombatFace,     &grunt::slSignalSuppress,    &grunt::slSuppress,
        &grunt::slWaitInCover,   &grunt::slTakeCover,      &grunt::slGrenadeCover,      &grunt::slTossGrenadeCover,
        &grunt::slTakeCoverFromBestSound, &grunt::slHideReload, &grunt::slSweep,        &grunt::slRangeAttack1A,
        &grunt::slRangeAttack1B, &grunt::slRangeAttack2,   &grunt::slRepel,             &grunt::slRepelAttack,
        &grunt::slRepelLand,
        &medic::slDrawNeedle,    &medic::slNewHealTarget,  &medic::slDrawGun,           &medic::slHealTarget,
        &pitdrone::slHideReload,
        &gonome::slVictoryDance,
        &voltigore::slFail,      &voltigore::slCombatFail, &voltigore::slStandoff,      &voltigore::slRangeAttack1,
        &voltigore::slTakeCoverFromEnemy, &voltigore::slVictoryDance, &voltigore::slThreatDisplay,
    };

    /// The family's tables and hooks set (or, gone, cleared: what was there
    /// before back).
    inline void familyRegister(bool on)
    {
        aiFamilyKind[static_cast<int>(ActorKind::Otis)] = on ? &otis::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::GruntAlly)] = on ? &ally::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::MedicAlly)] = on ? &medic::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::ShockTrooper)] = on ? &trooper::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::ShockRoach)] = on ? &roach::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::TorchAlly)] = on ? &torch::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::MaleAssassin)] = on ? &massn::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::PitDrone)] = on ? &pitdrone::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::Gonome)] = on ? &gonome::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::Voltigore)] = on ? &voltigore::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::BabyVoltigore)] = on ? &babyvoltigore::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::DrillSergeant)] = on ? &drill::kind : nullptr;
        aiFamilyKind[static_cast<int>(ActorKind::Recruit)] = on ? &recruit::kind : nullptr;
        aiFamilySchedules[kFamilyOpfor] = on ? kSchedules : nullptr;
        aiFamilyScheduleCount[kFamilyOpfor] = on ? static_cast<int>(sizeof(kSchedules) / sizeof(kSchedules[0])) : 0;
        familyHooks.personUse = on ? &medic::personUse : nullptr;
        familyHooks.weaponTick = on ? &weapons::tick : nullptr;
        familyHooks.shotTick = on ? &detail::shotTickHook : nullptr;
        // (Its soldiers come down ropes too: the soldiers' family's rope, if
        // that is not here to give it. Let go of only if it is still ours.)
        if (on && familyHooks.repelTick == nullptr)
            familyHooks.repelTick = &hldata::detail::repelTick;
        else if (!on && familyHooks.repelTick == &hldata::detail::repelTick)
            familyHooks.repelTick = nullptr;
        if (on && expansionHooks.logicUse != &detail::logicUseHook)
        {
            detail::before = expansionHooks;
            expansionHooks.logicUse = &detail::logicUseHook;
            expansionHooks.logicTick = &detail::logicTickHook;
            expansionHooks.wirePoints = &wire::pointsHook;
            expansionHooks.wireArrays = &wire::arraysHook;
        }
        else if (!on && expansionHooks.logicUse == &detail::logicUseHook)
        {
            expansionHooks.logicUse = detail::before.logicUse;
            expansionHooks.logicTick = detail::before.logicTick;
            expansionHooks.wirePoints = detail::before.wirePoints;
            expansionHooks.wireArrays = detail::before.wireArrays;
        }
    }
} // namespace hldata::opfor
