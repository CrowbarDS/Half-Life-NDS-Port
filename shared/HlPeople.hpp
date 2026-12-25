#pragma once
#include "HlGameBuild.hpp"

// The people of the place: who the player USEs. What they do then -- and the
// rest of what they do -- is the game's own talkmonster (HlAiTalk.hpp,
// HlAiPeople.hpp): he follows, or says why not, or stays.
//
// Included at the end of HlMonsters.hpp. std-only and inline: the host
// tests run it.

namespace hldata
{
    // ActorState::ai, for a person (5 and up is dying and dead, as for
    // everything else): whether he follows the player, as saves have kept it.
    inline constexpr std::uint8_t kPersonIdle = 0;
    inline constexpr std::uint8_t kPersonFollow = 1;
    inline constexpr std::uint8_t kPersonFlee = 2; ///< (saves from before: taken as idle)

    /// USE, from `eye` along `forward` (Q12, unit): the scientist or guard
    /// the player would USE is USEd (FollowerUse). True if there was one.
    /// As PlayerUse picks it: one whose box comes within 64 of the player
    /// (PLAYER_SEARCH_RADIUS), the line from the eye to its middle -- less
    /// its own half size, each way (UTIL_ClampVectorToBox) -- within the
    /// narrow view (0.7), and of those the most nearly ahead.
    /// ... the one of them in view (personUse), or -1.
    inline int personInView(LogicWorld &w, const PlayerState &player, const fx *eye, const fx *forward)
    {
        if (w.actors == nullptr)
            return -1;
        ActorWorld &a = *w.actors;
        int best = -1;
        fx bestDot = fxFromDouble(0.7);
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
            // (And what else is used so: Opposing Force's nuclear bomb.)
            const bool bomb = actor.kind == static_cast<std::uint8_t>(ActorKind::NuclearBomb);
#else
            constexpr bool bomb = false;
#endif
            if (!actor.active || actor.ai >= kAiDying ||
                (actor.kind != static_cast<std::uint8_t>(ActorKind::Scientist) &&
                 actor.kind != static_cast<std::uint8_t>(ActorKind::Guard) &&
                 !isOpForIn(actor.kind, kOpForTalkers) && !bomb))
                continue;
            fx lo[3], hi[3];
            targetBox(actor, lo, hi);
            // (In the sphere: its box's nearest point to the player.)
            fx nearest[3];
            for (int k = 0; k < 3; ++k)
            {
                const fx p = player.origin[k];
                nearest[k] = (p < lo[k] ? lo[k] - p : (p > hi[k] ? p - hi[k] : 0));
            }
            if (!fxLengthAtMost(nearest, fxFromInt(64)))
                continue;
            fx los[3];
            for (int k = 0; k < 3; ++k)
            {
                const fx half = (hi[k] - lo[k]) / 2;
                const fx v = (lo[k] + hi[k]) / 2 - eye[k];
                los[k] = v > half ? v - half : (v < -half ? v + half : 0);
            }
            const fx length = fxLength(los);
            if (length <= 0)
                continue; // (the eye within its box: nothing to say which way)
            const fx dot = static_cast<fx>((static_cast<std::int64_t>(los[0]) * forward[0] +
                                            static_cast<std::int64_t>(los[1]) * forward[1] +
                                            static_cast<std::int64_t>(los[2]) * forward[2]) /
                                           length);
            if (dot > bestDot)
            {
                best = i;
                bestDot = dot;
            }
        }
        return best;
    }

    /// One of them, used by `player`.
    inline bool personUsed(LogicWorld &w, PlayerState &player, int best)
    {
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
        // (A nuclear bomb is switched, as its name fired would: it finds out
        // as it next ticks, HlMonsters.hpp.)
        if (w.actors->states[best].kind == static_cast<std::uint8_t>(ActorKind::NuclearBomb))
        {
            w.actors->states[best].switched = static_cast<std::uint8_t>(1 + kUseSet);
            return true;
        }
#endif
#if HLDS_WITH(OPFOR)
        if (familyHooks.personUse != nullptr && familyHooks.personUse(w, player, best, false))
            return true;
#endif
        ActorWorld &a = *w.actors;
        // (A zombie cop takes the USE and does nothing with it: his Use is
        // none.)
        if (zombieCop(a.states[best]))
            return true;
        AiMonster *m = aiOf(a, best);
        const AiKind *kind = aiKindOf(a.states[best].kind);
        if (m == nullptr || kind == nullptr || a.ai == nullptr)
            return true;
        AiCtx c = aiCtx(w, player, best, *m, *kind);
        if (m->maxHealth == 0)
            aiInit(c);
        talk::followerUse(c);
        return true;
    }

    /// Whoever is in view, used. False: nobody is.
    inline bool personUse(LogicWorld &w, PlayerState &player, const fx *eye, const fx *forward)
    {
        const int best = personInView(w, player, eye, forward);
        if (best < 0)
            return false;
#if HLDS_WITH(DECAY)
        // (The partner's console: the host's to do.)
        if (w.coop.value.guest && w.actors->ai != nullptr && w.actors->ai->guest != nullptr)
        {
            w.actors->ai->guest->person = static_cast<std::int16_t>(best);
            return true;
        }
#endif
        return personUsed(w, player, best);
    }

    /// USE held, a frame of it: to one of the people in view whose family
    /// has it go on (familyHooks.personUse). None in the Download Play
    /// child.
    inline void personHeld(LogicWorld &w, PlayerState &player, const fx *eye, const fx *forward)
    {
#if HLDS_WITH(OPFOR)
        if (familyHooks.personUse == nullptr)
            return;
        const int best = personInView(w, player, eye, forward);
        if (best >= 0)
            familyHooks.personUse(w, player, best, true);
#else
        (void)w;
        (void)player;
        (void)eye;
        (void)forward;
#endif
    }
} // namespace hldata
