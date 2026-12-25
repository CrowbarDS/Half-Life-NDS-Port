#pragma once

// Decay, played by two: the host's side of what the monsters see.
//
// The game's thinking knows one player, kAiPlayer, whose PlayerState it is
// handed. Here there are two on the host: its own, and one kept for the
// partner from what their console says. Each monster MINDS one of them at a
// time (CoopMinds, HlAi.hpp): that one is "the player" to it, in all of its
// kind's own rules. The other stands in its world as an actor
// (ActorKind::Player), which it sees, hates and shoots at as it does a guard.
// Once that actor is what it is after, it minds that player instead
// (coopLook), and nothing of a kind's rules has to know that there are two.
//
// While a player is "the player", their actor is not there: nobody walks into
// themselves. Between the monsters' turns it is the host's own player's turn,
// so what they shoot at meets the partner's actor and never their own.
//
// Std-only, no heap: the host tests play it (test_coop).

#include "HlGameBuild.hpp"
#if HLDS_WITH(DECAY)

#include "HlAi.hpp"

namespace hldata
{
    /// What the partner took this frame, for their own console to take: the
    /// host's word on it, theirs to feel (their armour, their suit's voice).
    struct CoopHurts
    {
        struct Hurt
        {
            std::int32_t amount = 0;
            std::uint32_t type = 0;
            bool placed = false; ///< it came from somewhere: `from`
            fx from[3] = {0, 0, 0};
            std::int16_t health = 0, armor = 0; ///< what it cost them, as the host has it
        };
        static constexpr int kMost = 8;
        Hurt hurts[kMost];
        int count = 0;
        fx pushed[3] = {0, 0, 0}; ///< of their speed, what those blows gave: not to be told twice
    };

    /// `player` hurt, if it is the partner: noted. (More than there is room
    /// for in a frame: the last ones together.)
    inline bool coopHurtNoted(PlayerState &player, int damage, const fx *from, std::uint32_t type)
    {
        CoopHurts *list = player.coop.value.hurts;
        if (list == nullptr)
            return false;
        if (damage <= 0 || player.health <= 0)
            return true;
        const fx was[3] = {player.velocity[0], player.velocity[1], player.velocity[2]};
        const int health = player.health, armor = player.inv.armor;
        playerTakeDamage(player, damage, type, from);
        for (int k = 0; k < 3; ++k)
            list->pushed[k] += player.velocity[k] - was[k];
        const bool room = list->count < CoopHurts::kMost;
        CoopHurts::Hurt &hurt = list->hurts[room ? list->count++ : CoopHurts::kMost - 1];
        if (room)
            hurt = CoopHurts::Hurt();
        hurt.amount += damage;
        hurt.type |= type;
        hurt.placed = from != nullptr;
        for (int k = 0; from != nullptr && k < 3; ++k)
            hurt.from[k] = from[k];
        hurt.health = static_cast<std::int16_t>(hurt.health + health - player.health);
        hurt.armor = static_cast<std::int16_t>(hurt.armor + armor - player.inv.armor);
        return true;
    }

    /// Player `p`'s actor.
    inline std::int16_t coopActor(const CoopMinds &coop, int p) { return static_cast<std::int16_t>(coop.first + p); }

    /// Which player actor `id` is, or -1.
    inline int coopPlayerOf(const ActorWorld &a, int id)
    {
        if (a.ai == nullptr || a.ai->coop == nullptr)
            return -1;
        const int p = id - a.ai->coop->first;
        return p >= 0 && p < kCoopPlayers ? p : -1;
    }

    /// "The player" has killed something: whichever of the two that is now.
    inline void coopKilled(LogicWorld &w)
    {
        const CoopMinds *coop = w.actors->ai != nullptr ? w.actors->ai->coop : nullptr;
        ++w.coop.value.kills[coop != nullptr ? coop->now : 0];
    }

    /// Player `p`'s actor put where they are; `there`: in the world, or away
    /// while they are "the player".
    inline void coopStand(ActorWorld &a, int p, bool there)
    {
        CoopMinds &coop = *a.ai->coop;
        const PlayerState &player = *coop.players[p];
        ActorState &actor = a.states[coopActor(coop, p)];
        for (int k = 0; k < 3; ++k)
        {
            actor.pos[k] = player.origin[k];
            actor.velocity[k] = player.velocity[k];
        }
        actor.mood = player.ducked ? 1 : 0;
        actor.airborne = !player.onGround;
        actor.active = there;
        actor.flags = player.health > 0 ? kActorSolid : 0;
        actor.ai = player.health > 0 ? 0 : kAiDead;
        actorPlaceBox(a, coopActor(coop, p));
    }

    /// From here on `p` is "the player": the one kAiPlayer is.
    inline void coopTurn(LogicWorld &w, int p)
    {
        ActorWorld &a = *w.actors;
        AiWorld &ai = *a.ai;
        CoopMinds &coop = *ai.coop;
        if (coop.now == p)
            return;
        for (int k = 0; k < 3; ++k)
        {
            coop.punch[coop.now][k] = ai.punch[k];
            ai.punch[k] = coop.punch[p][k];
        }
        coop.got[coop.now] = a.got;
        a.got = coop.got[p];
        coop.now = static_cast<std::uint8_t>(p);
        ai.player = coop.players[p];
        ai.playerLeaf = coop.leaf[p];
        ai.playerEyeLeaf = coop.eyeLeaf[p];
        coopStand(a, p, false);
        coopStand(a, 1 - p, true);
    }

    /// Whoever actor `index` minds is "the player" for its turn.
    inline PlayerState &coopTurnOf(LogicWorld &w, int index)
    {
        CoopMinds &coop = *w.actors->ai->coop;
        coopTurn(w, coop.minds(index) ? 1 : 0);
        return *coop.players[coop.now];
    }

    /// Actor `index` minds player `p` from now on: what it knew as "the
    /// player" is the other's actor to it, and the other way about.
    inline void coopMind(ActorWorld &a, int index, int p)
    {
        CoopMinds &coop = *a.ai->coop;
        const int was = coop.minds(index) ? 1 : 0;
        if (was == p || index >= 256)
            return;
        coop.second[index >> 5] ^= 1u << (index & 31);
        AiMonster *m = aiFind(a, index);
        if (m == nullptr)
            return;
        const std::int16_t before = coopActor(coop, p), after = coopActor(coop, was);
        const auto turn = [&](std::int16_t &id) { id = id == kAiPlayer ? after : id == before ? kAiPlayer : id; };
        turn(m->enemy);
        turn(m->targetEnt);
        turn(m->other);
        turn(m->talk.target);
        for (std::int16_t &id : m->oldEnemy)
            turn(id);
        for (int n = 0; n < m->seenCount; ++n)
            turn(m->seen[n]);
    }

    /// Before the monsters' turns: where the two are, and whom each monster
    /// minds. One that is after a player, or follows them, goes on minding
    /// that one; any other, whoever living is nearer -- by a quarter, so
    /// that one between the two does not turn about, and looked at one frame
    /// in eight.
    inline void coopLook(LogicWorld &w)
    {
        ActorWorld &a = *w.actors;
        CoopMinds &coop = *a.ai->coop;
        for (int p = 0; p < kCoopPlayers; ++p)
        {
            const PlayerState &player = *coop.players[p];
            const fx eye[3] = {player.origin[0], player.origin[1], player.origin[2] + player.viewHeight};
            const bool tree = w.world != nullptr && w.world->nodes != nullptr;
            coop.eyeLeaf[p] = static_cast<std::int16_t>(tree ? worldLeaf(*w.world, eye) : 0);
            coop.leaf[p] = static_cast<std::int16_t>(tree ? worldLeaf(*w.world, player.origin) : 0);
        }
        // (Where they are now: they have moved since the last frame's.)
        a.ai->playerLeaf = coop.leaf[coop.now];
        a.ai->playerEyeLeaf = coop.eyeLeaf[coop.now];
        coopStand(a, coop.now, false);
        coopStand(a, 1 - coop.now, true);
        ++coop.turn;
        // (The partner's steps, for whoever listens: the host's own have a
        // place of their own among the sounds, playerSoundTick's.)
        const PlayerState &partner = *coop.players[1];
        if ((coop.turn & 3) == 0 && partner.health > 0 && partner.onGround)
        {
            const fx flat[3] = {partner.velocity[0], partner.velocity[1], 0};
            const int loud = fxToInt(fxLength(flat));
            if (loud > 0)
                soundInsert(a.ai->sounds, a.ai->now, kSoundPlayer, partner.origin, loud > 512 ? 512 : loud, 200);
        }
        const bool alive[kCoopPlayers] = {coop.players[0]->health > 0, coop.players[1]->health > 0};
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || actor.ai >= kAiDying || coopPlayerOf(a, i) >= 0)
                continue;
            const AiMonster *m = aiFind(a, i);
            if (m == nullptr && !isTurret(actor.kind))
                continue;
            const int mine = coop.minds(i) ? 1 : 0, other = 1 - mine;
            if (m != nullptr && m->enemy == coopActor(coop, other))
            {
                coopMind(a, i, other);
                continue;
            }
            if (((i + coop.turn) & 7) != 0 || !alive[other])
                continue;
            if (alive[mine])
            {
                if (m != nullptr && (m->enemy == kAiPlayer || m->targetEnt == kAiPlayer))
                    continue;
                // (In whole units, squared: no root.)
                std::int64_t far[kCoopPlayers];
                for (int p = 0; p < kCoopPlayers; ++p)
                {
                    far[p] = 0;
                    for (int k = 0; k < 3; ++k)
                    {
                        const std::int32_t d = fxToInt(coop.players[p]->origin[k] - actor.pos[k]);
                        far[p] += static_cast<std::int64_t>(d) * d;
                    }
                }
                if (far[other] * 16 >= far[mine] * 9)
                    continue;
            }
            coopMind(a, i, other);
        }
    }

    /// Of two, whoever living is nearer to `at`, for a gun of the map's
    /// (`player` when there is one): their turn, until the monsters'.
    inline PlayerState &coopNearest(LogicWorld &w, PlayerState &player, const fx *at)
    {
        if (w.actors->ai == nullptr || w.actors->ai->coop == nullptr)
            return player;
        const CoopMinds &coop = *w.actors->ai->coop;
        std::int64_t far[kCoopPlayers] = {};
        for (int p = 0; p < kCoopPlayers; ++p)
        {
            for (int k = 0; k < 3; ++k)
            {
                const std::int32_t d = fxToInt(coop.players[p]->origin[k] - at[k]);
                far[p] += static_cast<std::int64_t>(d) * d;
            }
        }
        const bool second = coop.players[1]->health > 0 && (coop.players[0]->health <= 0 || far[1] < far[0]);
        coopTurn(w, second ? 1 : 0);
        return *coop.players[coop.now];
    }

    /// Two players from here on: `partner`'s state is the caller's to keep,
    /// and the two actors from `first` on are theirs.
    inline void coopBegin(LogicWorld &w, CoopMinds &coop, PlayerState &host, PlayerState &partner, int first, int model)
    {
        ActorWorld &a = *w.actors;
        coop = CoopMinds();
        coop.players[0] = &host;
        coop.players[1] = &partner;
        coop.first = static_cast<std::int16_t>(first);
        a.ai->coop = &coop;
        a.ai->player = &host;
        w.coop.value.partner = &partner;
        for (int p = 0; p < kCoopPlayers; ++p)
        {
            ActorState &actor = a.states[first + p];
            actor = ActorState();
            actor.kind = static_cast<std::uint8_t>(ActorKind::Player);
            actor.model = static_cast<std::uint16_t>(model < 0 ? 0 : model);
            actor.health = 100;
            coopStand(a, p, p != 0);
        }
    }
} // namespace hldata

#endif
