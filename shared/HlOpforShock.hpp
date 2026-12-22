#pragma once

// A shock roach's bolt (kShotShockBeam: the game's CShockBeam) and Opposing
// Force's gun with no one at it that fires them, or the displacer's balls
// (env_blowercannon, LogicKind::BlowerCannon: CBlowerCannon). The opfor
// family's: included by HlOpfor.hpp.
//
// The bolt flies straight at 2000 units a second until it meets something:
// what can be hurt takes the shock roach's damage (a monster as a blast, the
// player as a shock), the wall sparks; under water it goes off, 100 to 150
// units round. It is heard landing either way. Whoever it strikes and
// leaves alive glows for a while (its glow shell: kShellPerHitMs).
//
// The cannon aims as the game's does: at its target's origin (a monster's
// feet), "zoffset" higher, with the height of the way turned over -- the
// game makes the angles of the way and then the bolt's way from them as an
// entity's angles are taken, which looks down by as much as it should look
// up. Its maps' offsets were set to that.

namespace hldata::opfor::shock
{
    inline constexpr fx kSpeed = fxFromInt(2000);
    /// The longest a bolt flies (the game's flies till it meets something).
    inline constexpr int kFlyMs = 5000;
    /// The bolt's box: 4 units each way.
    inline constexpr fx kHalf = fxFromInt(4);
    /// A bolt's `sprite` when the player fired it (their shock rifle): it
    /// does not strike them.
    inline constexpr std::uint16_t kThePlayers = 1;
    /// The glow shell a bolt leaves on whoever it strikes and leaves alive
    /// (ActorState::shellMs): half a second more for each, as the real game
    /// adds them up (a volley of six lasts three seconds from the first);
    /// at most a minute, which its field holds.
    inline constexpr int kShellPerHitMs = 500;
    inline constexpr int kShellMostMs = 60000;

    /// A bolt from `from`, along `way` (any length, not 0).
    inline Projectile *fire(ActorWorld &a, const fx *from, const fx *way)
    {
        const fx length = fxLength(way);
        if (length <= 0)
            return nullptr;
        fx velocity[3];
        for (int k = 0; k < 3; ++k)
            velocity[k] = static_cast<fx>((static_cast<std::int64_t>(way[k]) * kSpeed) / length);
        return projectileAdd(a, kShotShockBeam, from, velocity, kFlyMs);
    }

    /// Where it lands: heard, and sparks if it met no one.
    inline void land(LogicWorld &w, Projectile &shot, bool wall)
    {
        shot.active = false;
        if (w.heard != nullptr)
            w.heard->add(CommonSound::ShockImpact, shot.pos,
                         102 + static_cast<int>(hldata::detail::effectChance(w) % 13), kRadiusLarge);
        if (wall && w.actors != nullptr)
            sparksAdd(*w.actors, shot.pos);
    }

    /// Each frame: on its way; into what it meets.
    inline void tick(LogicWorld &w, PlayerState &player, Projectile &shot, int ms)
    {
        ActorWorld &a = *w.actors;
        if ((shot.leftMs -= ms) <= 0 || w.world == nullptr)
        {
            shot.active = false;
            return;
        }
        // (In a match, the game's multiplayer damage.)
        const SkillOpfor &skill = skillOpfor(skillLevelOf(w));
        const int damage = a.shared ? skill.plrShockroachm : skill.plrShockroachs;
        // Under water: off, all round (the game's WaterExplodeThink).
        if (pointContents(*w.world, shot.pos) == kContentsWater)
        {
            land(w, shot, false);
            radiusDamage(w, player, shot.pos, 100, 150, -1, kDmgBlast, kAiNone);
            return;
        }
        fx to[3];
        for (int k = 0; k < 3; ++k)
            to[k] = shot.pos[k] + fxTimesMs(shot.velocity[k], ms);
        const Shot line = traceShot(*w.world, shot.pos, to);
        std::int64_t reach = line.fraction;
        int struck = -1;
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || !canBeHurt(actor.kind) || actor.ai >= kAiDying)
                continue;
            fx mins[3], maxs[3];
            targetBox(actor, mins, maxs);
            for (int k = 0; k < 3; ++k)
            {
                mins[k] -= kHalf;
                maxs[k] += kHalf;
            }
            std::int64_t enter;
            if (lineEntersBox(shot.pos, to, mins, maxs, enter) && enter < reach)
            {
                reach = enter;
                struck = i;
            }
        }
        if (player.health > 0 && shot.sprite != kThePlayers)
        {
            const fx tall = (player.ducked ? kCrouchedFeet : kStandingFeet) + kHalf;
            const fx wide = fxFromInt(16) + kHalf;
            const fx lo[3] = {player.origin[0] - wide, player.origin[1] - wide, player.origin[2] - tall};
            const fx hi[3] = {player.origin[0] + wide, player.origin[1] + wide, player.origin[2] + tall};
            std::int64_t enter;
            if (lineEntersBox(shot.pos, to, lo, hi, enter) && enter < reach)
            {
                reach = enter;
                struck = a.count; // (the player)
            }
        }
        for (int k = 0; k < 3; ++k)
            shot.pos[k] += static_cast<fx>((static_cast<std::int64_t>(to[k] - shot.pos[k]) * reach) >> kFractionShift);
        if (struck == a.count)
        {
            playerHurt(player, damage, shot.pos, kDmgShock);
            a.got |= kGotHurt;
            land(w, shot, false);
        }
        else if (struck >= 0)
        {
            monsterHurt(w, struck, damage, false, kHitBody, kDmgBlast,
                        shot.sprite == kThePlayers ? kAiPlayer : kAiNone, shot.pos);
            ActorState &hit = a.states[struck];
            if (hit.ai < kAiDying)
            {
                const int left = hit.shellMs.value + kShellPerHitMs;
                hit.shellMs.value = static_cast<std::uint16_t>(left < kShellMostMs ? left : kShellMostMs);
            }
            land(w, shot, false);
        }
        else if (line.fraction < kFractionOne)
        {
            land(w, shot, true);
        }
    }

    // ------------------------------------------------------- the cannon

    // A cannon's state: `running` while it fires; `timer` ms to its next.

    /// What it aims at, if that is there: the place the converter found,
    /// or the actor its target names (where it stands), or the middle of a
    /// brush of that name.
    inline bool aimOf(const LogicWorld &w, const LogicRecord &record, fx *at)
    {
        if (record.extra[2] & 2)
        {
            for (int k = 0; k < 3; ++k)
                at[k] = fxFromInt(record.mins[k]);
            return true;
        }
        for (int i = 0; record.target != 0 && w.actors != nullptr && i < w.actors->count; ++i)
        {
            const ActorState &actor = w.actors->states[i];
            if (actor.name != record.target || (!actor.active && actor.ai < kAiDying))
                continue;
            for (int k = 0; k < 3; ++k)
                at[k] = actor.pos[k];
            return true;
        }
        return placeOfName(w, record.target, at);
    }

    /// Fire once: what it fires, at what it aims at, if that is there.
    inline void cannonFire(LogicWorld &w, int index)
    {
        const LogicRecord &record = w.records[index];
        fx at[3];
        if (w.actors == nullptr || !aimOf(w, record, at))
            return;
        // (The height of the way turned over: see above.)
        const auto rise = static_cast<fx>(static_cast<std::int32_t>(record.extra[1]) * kFxOne);
        const fx way[3] = {at[0] - record.move[0], at[1] - record.move[1], -(at[2] + rise - record.move[2])};
        // (Not yet its spores: they come with their weapon.)
        if ((record.extra[0] & 0xFF) == kCannonShockBeam)
            fire(*w.actors, record.move, way);
        else if ((record.extra[0] & 0xFF) == kCannonDisplacer)
            displacer::fire(*w.actors, record.move, way, false);
    }

    inline void cannonTick(LogicWorld &w, PlayerState &, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (!state.running || (state.timer -= ms) > 0)
            return;
        cannonFire(w, index);
        if (record.extra[0] & kCannonOnce)
            state.running = false;
        state.timer = static_cast<std::int32_t>(record.extra[3]);
    }

    /// Used: it starts, its first after its time; used again, it stops.
    inline void cannonUse(LogicWorld &w, PlayerState &, int index)
    {
        LogicState &state = w.states[index];
        state.running = !state.running;
        state.timer = static_cast<std::int32_t>(w.records[index].extra[3]);
    }
} // namespace hldata::opfor::shock
