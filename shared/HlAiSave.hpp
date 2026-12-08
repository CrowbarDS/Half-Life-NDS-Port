#pragma once

// What the monsters think (HlAi.hpp's side table), in a save: written after
// everything else a save holds, in its own block that says what it is,
// whose layout it is of, and how long it is -- so that a save made before
// it was (or by a build whose monsters think differently) is still read,
// and its monsters simply think afresh.
//
// Each monster's schedule is kept by its place in the list of every
// schedule there is (aiSchedules), the rest field by field, as the map's
// own state is (HlSaveState.hpp).
//
// Included at the end of HlSaveState.hpp. std-only and inline: the host
// tests run it.

#include <cstring>

namespace hldata
{
    HL_FIELDS(AiSound, 5);
    HL_FIELDS(SoundEnt, 8);
    HL_FIELDS(AiTalk, 10);
    HL_FIELDS(AiMoveRound, 6);
    HL_FIELDS(AiMonster, 75);
    HL_FIELDS(ThinkSlot, 15);

    namespace detail
    {
        /// A place in the save's list that is a family's: the family, and the
        /// `index`-th of its own (as it registers them: HlAi.hpp).
        constexpr std::uint8_t familyCode(GameFamily f, int index)
        {
            return static_cast<std::uint8_t>((f << 6) | index);
        }

        /// Every schedule there is, in a fixed order: a schedule in a save is
        /// its place here. (A family's are none while it is not there; a save
        /// with one of them is read with its family loaded first.)
        inline constexpr const AiSchedule *kAiScheduleCore[] = {
            // CBaseMonster's (defaultai.cpp)
            &slFail, &slIdleStand, &slIdleTrigger, &slIdleWalk, &slAmbush, &slActiveIdle, &slWakeAngry,
            &slAlertFace, &slAlertSmallFlinch, &slAlertStand, &slInvestigateSound, &slCombatStand,
            &slCombatFace,
            &slStandoff, &slArmWeapon, &slReload, &slRangeAttack1, &slRangeAttack2, &slPrimaryMeleeAttack,
            &slSecondaryMeleeAttack, &slSpecialAttack1, &slSpecialAttack2, &slChaseEnemy,
            &slChaseEnemyFailed,
            &slSmallFlinch, &slDie, &slVictoryDance, &slBarnacleVictimGrab, &slBarnacleVictimChomp,
            &slError,
            &slCower, &slTakeCoverFromOrigin, &slTakeCoverFromBestSound, &slTakeCoverFromEnemy,
            // the kinds' own
            &headcrab::slRangeAttack1, &slave::slSlaveAttack1, &bullsquid::slRangeAttack1,
            &bullsquid::slChaseEnemy, &bullsquid::slHurtHop, &bullsquid::slSeeCrab, &bullsquid::slEat,
            &bullsquid::slSniffAndEat, &bullsquid::slWallow, &houndeye::slGuardPack, &houndeye::slRangeAttack,
            &houndeye::slSleep, &houndeye::slWakeLazy, &houndeye::slWakeUrgent, &houndeye::slSpecialAttack1,
            &houndeye::slAgitated, &houndeye::slHopRetreat, &houndeye::slCombatFailPvs,
            &houndeye::slCombatFailNoPvs,
            // the soldiers' (military: hgrunt.cpp)
            nullptr, nullptr, nullptr,
            nullptr,
            nullptr, nullptr, nullptr,
            nullptr,
            nullptr, nullptr, nullptr,
            nullptr,
            nullptr, nullptr, nullptr,
            nullptr,
            nullptr, nullptr,
            // the people's (talkmonster.cpp, scientist.cpp, barney.cpp)
            &slIdleResponse, &slIdleSpeak, &slIdleSpeakWait, &slIdleHello, &slIdleStopShooting,
            &slMoveAway,
            &slMoveAwayFail, &slMoveAwayFollow, &slTlkIdleWatchClient, &slTlkIdleWatchClientStare,
            &slTlkIdleEyecontact, &scientist::slFollow, &scientist::slFollowScared,
            &scientist::slFaceTargetScared,
            &scientist::slStopFollowing, &scientist::slHeal, &scientist::slFaceTarget, &scientist::slSciPanic,
            &scientist::slIdleSciStand, &scientist::slScientistCover, &scientist::slScientistHide,
            &scientist::slScientistStartle, &scientist::slFear, &barney::slBaFollow,
            &barney::slBarneyEnemyDraw,
            &barney::slBaFaceTarget, &barney::slIdleBaStand,
            // round 3's (HlAliens.hpp: agrunt.cpp)
            &agrunt::slAGruntFail, &agrunt::slAGruntCombatFail, &agrunt::slAGruntStandoff,
            &agrunt::slAGruntRangeAttack1, &agrunt::slAGruntTakeCoverFromEnemy, &agrunt::slAGruntVictoryDance,
            &agrunt::slAGruntThreatDisplay,
            // round 4's (gargantua.cpp, headcrab.cpp's CBabyCrab: boss;
            // hassassin.cpp: military)
            nullptr, nullptr, nullptr,
            nullptr, nullptr, nullptr,
            nullptr,
            nullptr, nullptr, nullptr,
            nullptr,
            nullptr, nullptr,
            // round 5's (bigmomma.cpp: boss)
            nullptr, nullptr,
            // the controller's (controller.cpp), left out until now: added
            // last, so that what is in a save already keeps its place
            &controller::slControllerChaseEnemy, &controller::slControllerStrafe,
            &controller::slControllerTakeCover, &controller::slControllerFail,
            // a soldier's on a rope (hgrunt.cpp: military), likewise
            nullptr, nullptr, nullptr,
        };
        /// ... and where it is a family's: which (the top two bits) and the
        /// how-manyth of its own (the rest); 0 for the core's.
        inline constexpr std::uint8_t kAiScheduleFamily[] = {
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, familyCode(kFamilyMilitary, 0),
            familyCode(kFamilyMilitary, 1), familyCode(kFamilyMilitary, 2), familyCode(kFamilyMilitary, 3),
            familyCode(kFamilyMilitary, 4), familyCode(kFamilyMilitary, 5), familyCode(kFamilyMilitary, 6),
            familyCode(kFamilyMilitary, 7), familyCode(kFamilyMilitary, 8), familyCode(kFamilyMilitary, 9),
            familyCode(kFamilyMilitary, 10), familyCode(kFamilyMilitary, 11), familyCode(kFamilyMilitary, 12),
            familyCode(kFamilyMilitary, 13), familyCode(kFamilyMilitary, 14), familyCode(kFamilyMilitary, 15),
            familyCode(kFamilyMilitary, 16), familyCode(kFamilyMilitary, 17), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, familyCode(kFamilyBoss, 0),
            familyCode(kFamilyBoss, 1), familyCode(kFamilyBoss, 2), familyCode(kFamilyMilitary, 18),
            familyCode(kFamilyMilitary, 19), familyCode(kFamilyMilitary, 20), familyCode(kFamilyMilitary, 21),
            familyCode(kFamilyMilitary, 22), familyCode(kFamilyMilitary, 23), familyCode(kFamilyMilitary, 24),
            familyCode(kFamilyMilitary, 25), familyCode(kFamilyMilitary, 26), familyCode(kFamilyMilitary, 27),
            familyCode(kFamilyBoss, 3), familyCode(kFamilyBoss, 4), 0, 0, 0, 0, familyCode(kFamilyMilitary, 28),
            familyCode(kFamilyMilitary, 29), familyCode(kFamilyMilitary, 30),
        };
        static_assert(sizeof(kAiScheduleFamily) == sizeof(kAiScheduleCore) / sizeof(kAiScheduleCore[0]));
        inline constexpr int kAiScheduleCount = static_cast<int>(sizeof(kAiScheduleFamily));

        /// The families made after the list (Blue Shift's, Opposing Force's)
        /// are not in it: each has a block of places of its own past it, at
        /// a fixed place however the list grows (a save has them), its
        /// schedules in the order it registers them. The list's codes keep
        /// the family in two bits, which these would not fit.
        inline constexpr int kAiScheduleBlocksFirst = 1024;
        inline constexpr int kAiScheduleBlockShift = 7; ///< 128 places each
        static_assert(kAiScheduleCount <= kAiScheduleBlocksFirst);
        static_assert(kAiScheduleBlocksFirst + ((kFamilyCount - kFamilyShift) << kAiScheduleBlockShift) <= 32767);
    } // namespace detail

    /// The schedule at a place of the save's list; null if there is none, or
    /// its family is not there. (Out of line: asked from each of the save's
    /// readings and writings.)
    [[gnu::noinline]] inline const AiSchedule *aiScheduleAt(int id)
    {
        int family, index;
        if (id >= detail::kAiScheduleBlocksFirst)
        {
            // (A later family's block.)
            const int block = id - detail::kAiScheduleBlocksFirst;
            family = kFamilyShift + (block >> detail::kAiScheduleBlockShift);
            index = block & ((1 << detail::kAiScheduleBlockShift) - 1);
            if (family >= kFamilyCount)
                return nullptr;
        }
        else
        {
            if (id < 0 || id >= detail::kAiScheduleCount)
                return nullptr;
            if (const AiSchedule *core = detail::kAiScheduleCore[id])
                return core;
            family = detail::kAiScheduleFamily[id] >> 6;
            index = detail::kAiScheduleFamily[id] & 63;
        }
        aiFamiliesReady();
        const AiSchedule *const *theirs = aiFamilySchedules[family];
        return theirs != nullptr && index < aiFamilyScheduleCount[family] ? theirs[index] : nullptr;
    }

    /// The whole list, as it is now (the tests').
    inline const AiSchedule *const *aiSchedules(int &count)
    {
        static const AiSchedule *resolved[detail::kAiScheduleCount];
        for (int i = 0; i < detail::kAiScheduleCount; ++i)
            resolved[i] = aiScheduleAt(i);
        count = detail::kAiScheduleCount;
        return resolved;
    }

    /// A schedule's place in the save's list, or in a later family's block;
    /// -1 for none. (Only a save asks: the blocks are looked through whole.)
    [[gnu::noinline]] inline std::int16_t aiScheduleId(const AiSchedule *schedule)
    {
        constexpr int kEnd = detail::kAiScheduleBlocksFirst + ((kFamilyCount - kFamilyShift) << detail::kAiScheduleBlockShift);
        for (int i = 0; i < kEnd && schedule != nullptr; i = i + 1 == detail::kAiScheduleCount ? detail::kAiScheduleBlocksFirst : i + 1)
        {
            if (aiScheduleAt(i) == schedule)
                return static_cast<std::int16_t>(i);
        }
        return -1;
    }
    inline const AiSchedule *aiScheduleById(int id) { return aiScheduleAt(id); }

    namespace detail
    {
        /// AIS2 has what is held (AiWorld::held: a barnacle's catch, a soldier
        /// on his rope) after the sounds; AIS1, before it was kept, has not
        /// (and is still read: what it held is let go).
        inline constexpr char kAiStateMagic[4] = {'A', 'I', 'S', '2'};
        inline constexpr char kAiStateMagicOld[4] = {'A', 'I', 'S', '1'};

        struct AiStateHeading
        {
            char magic[4];
            std::uint32_t print;    ///< of the layout of what follows
            std::uint32_t bytes;    ///< after this heading
            std::int32_t monsters;  ///< how many monsters' worth
        };
        static_assert(sizeof(AiStateHeading) == 16);

        /// The side table's whole state, through `a`: the time, the sounds,
        /// and each monster that has a mind (by its actor), `count` of them.
        template <class A>
        void aiState(A &a, AiWorld &ai, ActorWorld &actors, int count, bool held = true)
        {
            stateField(a, ai.now);
            stateField(a, ai.lastCoverSearch);
            stateField(a, ai.talkWait);
            stateField(a, ai.sounds);
            for (int i = 0; held && ai.held != nullptr && i < ai.actorCount; ++i)
                stateField(a, ai.held[i]);
            // (Where the worker looks for its next question, and how many it
            // has taken up towards its turn about: kept with the questions.)
            {
                ThinkQueue *const q = actors.think;
                const bool queued = q != nullptr && q->deferred && q->slots != nullptr;
                std::int32_t next = queued ? q->next : 0, picks = queued ? q->picks : 0;
                stateField(a, next);
                stateField(a, picks);
                if constexpr (A::kReads)
                {
                    if (queued)
                    {
                        q->next = next >= 0 && next <= q->count ? next : 0;
                        q->picks = picks;
                    }
                }
            }
            for (int n = 0; n < count; ++n)
            {
                // (Written: each in use, by its actor, in order. Read: into
                // the place its actor takes.)
                std::int16_t actor = -1;
                AiMonster scratch;
                AiMonster *m = &scratch;
                if constexpr (A::kGathers)
                {
                    int seen = 0;
                    for (int s = 0; s < ai.capacity; ++s)
                    {
                        if (ai.monsters[s].actor < 0)
                            continue;
                        if (seen++ == n)
                        {
                            m = &ai.monsters[s];
                            break;
                        }
                    }
                    actor = m->actor;
                    m->scheduleId = aiScheduleId(m->schedule);
                }
                // (And what it has asked of the worker and not yet taken up,
                // if the worker is there: a load goes on as the game would
                // have. One being worked out is asked again.)
                ThinkSlot slot;
                ThinkQueue *const q = actors.think;
                const bool queued = q != nullptr && q->deferred && q->slots != nullptr;
                if constexpr (A::kGathers)
                {
                    if (queued && actor >= 0 && actor < q->count)
                        slot = q->slots[actor];
                    if (slot.state == kThinkWorking)
                        slot.state = kThinkAsked;
                }
                stateField(a, actor);
                stateField(a, *m);
                stateField(a, slot);
                if constexpr (A::kReads)
                {
                    if (actor >= 0)
                    {
                        if (AiMonster *place = aiOf(actors, actor))
                        {
                            *place = scratch;
                            place->schedule = aiScheduleById(scratch.scheduleId);
                            place->actor = actor;
                        }
                        if (queued && actor < q->count)
                        {
                            slot.askedFrame = q->frame;
                            q->slots[actor] = slot;
                        }
                    }
                }
            }
        }

        inline AiStateHeading aiStateHeading(AiWorld &ai, ActorWorld &actors, int count, bool held = true)
        {
            StateMeasure measure;
            aiState(measure, ai, actors, count, held);
            AiStateHeading h{};
            std::memcpy(h.magic, held ? kAiStateMagic : kAiStateMagicOld, sizeof(h.magic));
            h.print = measure.print;
            h.bytes = measure.bytes;
            h.monsters = count;
            return h;
        }
    } // namespace detail

    /// The monsters' minds, at the end of `bytes` (nothing, if they have no
    /// side table).
    namespace detail
    {
        /// How a block with heading `have` is to be read: 0 as this build
        /// writes it; a count of places, as one written when the map had
        /// that many fewer (kOldVisitors spare, before save version 12: what
        /// each place holds is a byte of it); -1 not at all.
        inline int aiFewerOf(const AiStateHeading &have, ActorWorld &actors, bool held)
        {
            AiWorld &ai = *actors.ai;
            const AiStateHeading want = aiStateHeading(ai, actors, have.monsters, held);
            if (have.print == want.print && have.bytes == want.bytes)
                return 0;
            const int fewer = kReadsFourVisitors && actors.count - actors.recordCount == kMaxVisitors
                                  ? kMaxVisitors - kOldVisitors
                                  : 0;
            if (fewer == 0 || !held || ai.held == nullptr)
                return -1;
            ai.actorCount -= fewer;
            const AiStateHeading less = aiStateHeading(ai, actors, have.monsters, held);
            ai.actorCount += fewer;
            return have.print == less.print && have.bytes == less.bytes ? fewer : -1;
        }

        /// The worker woken if a question laid back waits for it (it sleeps
        /// until one is asked).
        inline void aiWakeWorker(const ActorWorld &actors)
        {
            const ThinkQueue *q = actors.think;
            if (q == nullptr || !q->deferred || q->slots == nullptr || q->posted == nullptr)
                return;
            for (int i = 0; i < q->count; ++i)
            {
                if (q->slots[i].state == kThinkAsked)
                {
                    q->posted();
                    return;
                }
            }
        }

        /// The block read through `in`, `fewer` as aiFewerOf says.
        inline void aiLayAs(StreamIn &in, ActorWorld &actors, const AiStateHeading &have, bool held, int fewer)
        {
            AiWorld &ai = *actors.ai;
            ai.actorCount -= fewer;
            aiState(in, ai, actors, have.monsters, held);
            ai.actorCount += fewer;
        }
    } // namespace detail

    inline void aiAppendState(std::vector<std::uint8_t> &bytes, ActorWorld &actors)
    {
        if (actors.ai == nullptr)
            return;
        AiWorld &ai = *actors.ai;
        int count = 0;
        for (int s = 0; s < ai.capacity; ++s)
            count += ai.monsters[s].actor >= 0 ? 1 : 0;
        const detail::AiStateHeading heading = detail::aiStateHeading(ai, actors, count);
        const std::size_t at = bytes.size();
        bytes.resize(at + sizeof(heading) + heading.bytes);
        std::memcpy(bytes.data() + at, &heading, sizeof(heading));
        detail::StreamOut out = detail::memoryOut(bytes.data() + at + sizeof(heading), heading.bytes);
        detail::aiState(out, ai, actors, count);
    }

    /// How long the block of minds at `bytes` is, heading and all; 0 if it
    /// is not one, or not this build's.
    inline std::size_t aiStateLength(const std::uint8_t *bytes, std::size_t size, ActorWorld &actors)
    {
        detail::AiStateHeading have;
        if (size < sizeof(have) || actors.ai == nullptr)
            return 0;
        std::memcpy(&have, bytes, sizeof(have));
        const bool held = std::memcmp(have.magic, detail::kAiStateMagic, sizeof(have.magic)) == 0;
        if ((!held && std::memcmp(have.magic, detail::kAiStateMagicOld, sizeof(have.magic)) != 0) ||
            have.monsters < 0 || have.monsters > actors.ai->capacity || have.bytes > size - sizeof(have))
            return 0;
        if (detail::aiFewerOf(have, actors, held) < 0)
            return 0;
        return sizeof(have) + have.bytes;
    }

    /// The minds laid back over the map's monsters (which have just been
    /// laid back themselves). False, and they think afresh, if the block is
    /// not one this build can read.
    inline bool aiLayState(const std::uint8_t *bytes, std::size_t size, ActorWorld &actors)
    {
        const std::size_t length = aiStateLength(bytes, size, actors);
        if (length == 0)
            return false;
        detail::AiStateHeading have;
        std::memcpy(&have, bytes, sizeof(have));
        const bool held = std::memcmp(have.magic, detail::kAiStateMagic, sizeof(have.magic)) == 0;
        const int fewer = detail::aiFewerOf(have, actors, held);
        aiRestart(actors);
        detail::StreamIn in = detail::memoryIn(bytes + sizeof(have), length - sizeof(have));
        detail::aiLayAs(in, actors, have, held, fewer);
        detail::aiWakeWorker(actors);
        return true;
    }

    /// How many monsters have minds to be kept.
    inline int aiStateCount(const ActorWorld &actors)
    {
        int count = 0;
        for (int s = 0; actors.ai != nullptr && s < actors.ai->capacity; ++s)
            count += actors.ai->monsters[s].actor >= 0 ? 1 : 0;
        return count;
    }

    /// The minds, heading first, through `out` (aiAppendState's bytes).
    inline bool aiStreamState(detail::StreamOut &out, ActorWorld &actors)
    {
        if (actors.ai == nullptr)
            return out.ok;
        const int count = aiStateCount(actors);
        detail::AiStateHeading heading = detail::aiStateHeading(*actors.ai, actors, count);
        out.put(&heading, sizeof(heading));
        detail::aiState(out, *actors.ai, actors, count);
        return out.ok;
    }

    /// ... laid back from `in`, if they are this build's (AIS1 too). False,
    /// and they think afresh, if not -- or if `in` ran out.
    inline bool aiLayStream(detail::StreamIn &in, ActorWorld &actors)
    {
        if (actors.ai == nullptr)
            return false;
        detail::AiStateHeading have;
        in.get(&have, sizeof(have));
        const bool held = std::memcmp(have.magic, detail::kAiStateMagic, sizeof(have.magic)) == 0;
        if (!in.ok || (!held && std::memcmp(have.magic, detail::kAiStateMagicOld, sizeof(have.magic)) != 0) ||
            have.monsters < 0 || have.monsters > actors.ai->capacity)
            return false;
        const int fewer = detail::aiFewerOf(have, actors, held);
        if (fewer < 0)
            return false;
        aiRestart(actors);
        detail::aiLayAs(in, actors, have, held, fewer);
        if (!in.ok)
        {
            // (Thinking afresh: nothing asked of the worker either.)
            aiRestart(actors);
            for (int i = 0; actors.think != nullptr && actors.think->slots != nullptr && i < actors.think->count; ++i)
                actors.think->slots[i] = ThinkSlot();
            return false;
        }
        detail::aiWakeWorker(actors);
        return true;
    }
} // namespace hldata
