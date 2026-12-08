#pragma once

// Opposing Force's live wire (env_electrified_wire, LogicKind::Wire): a rope
// hung from a point -- the game's CRope, of a body model's segments and an
// ending model's last one -- whose end sparks now and then and is jolted by
// it, and whose sparking segments shock the player who touches them, until
// it is used (the game's CElectrifiedWire). The opfor family's: included by
// HlOpfor.hpp.
//
// The game's rope is points joined by stiff springs, stepped 143 times a
// second; each step weighs its four slopes as 3.5 sixths of the whole, so
// that what it does in a second of play is what 2.08 seconds of its own
// time does. Here the points keep their segments' lengths outright
// (Verlet's way, passes from the top down each step, 50 steps a second),
// under what the game's step makes of its forces in a second of play: the
// fall (its 50, times 2.08 squared), the slowing (strong on the way up,
// faint on the way down; its end five times as heavy as a point), the
// jolts. A point that would go into a wall stays where it was. Only a wire
// near the player moves.
//
// The player who touches a rope (env_rope) or a wire takes hold of it,
// unless it is one nobody may: they hang where they hold it, climb it
// looking up or down, push it looking ahead, and jump off it (the game's
// CBasePlayer::PreThink and CRopeSegment::Touch). The rope keeps who holds
// it, and where, with its state, and a save keeps every point of it where it
// swings (arraysHook): a game saved on a rope is loaded on it, swinging.
//
// (Included where HlEffects.hpp, HlLogic.hpp and HlMovers.hpp already are.)

namespace hldata::opfor::wire
{
    /// Every wire's points, a map's wires one after another (the most a map
    /// of the game's has is 119), and where each was a step before.
    inline constexpr int kPointsMost = 256;
    inline fx points[kPointsMost][3];
    inline fx before[kPointsMost][3];

    // A wire's state: `hurt` non-zero once it is hung (2: no room, it hangs
    // still); `bits` its first point; `running` on; `phase` ms to its next
    // tenth of a second (when it may spark); `timer` ms before it shocks
    // again; `speed` ms of play it has not stepped yet. Held: `base[0]` the
    // segment the player holds + 1 (0: nobody), `base[1]` how far down it
    // (Q12); `base[2]` ms before it may be taken hold of again; `travel[0]`
    // ms before it may creak again.

    inline constexpr int kStepMs = 20;
    /// Passes a step that hold the segments to their lengths: three let a
    /// wire down as far as the game's springs stretch under it.
    inline constexpr int kPasses = 3;
    /// What a step's fall adds to a point's travel (Q12): the game's 50,
    /// times 2.08 squared, for a step.
    inline constexpr fx kFall = 356;
    /// What of its speed a point keeps a step (Q12): going up, the game's
    /// whole speed against it; down, a 25th of it; its end, a fifth of each.
    inline constexpr std::int32_t kKeepUp = 3925, kKeepUpEnd = 4062, kKeepDown = 4089, kKeepDownEnd = 4095;
    /// A jolt's travel in a step, of a hundred of the game's force (Q12).
    inline constexpr std::int32_t kJolt = 36;
    /// How near the player the wire's top has to be for it to move.
    inline constexpr fx kNear = fxFromInt(1536);
    /// The box about a segment that shocks (the game's segment is a
    /// trigger 60 units across), and what it does a half second.
    inline constexpr fx kShockReach = fxFromInt(30);
    inline constexpr int kShock = 15, kShockMs = 500;
    /// The first four segments are not held: whoever touches one takes the
    /// fifth (a wire of four or fewer, its last).
    inline constexpr int kHoldFirst = 4;
    /// Let go of, it may not be taken hold of again for two seconds.
    inline constexpr int kHoldAgainMs = 2000;
    /// How fast the keys climb or slide: 128 units a second (Q12 a ms).
    inline constexpr fx kClimbPerMs = 524;
    /// What a push forward or back gives the point held, as travel a step,
    /// each ms of it (Q12): the game's 20000 of force, a frame of 30 a
    /// second (its frames' rate then, as the Unified SDK has it). Less on a
    /// wire of fewer than 26 segments: so many 26ths.
    inline constexpr std::int32_t kSwingPerMs = 216;
    /// What taking hold of it at a speed does to the point taken, as travel
    /// a step (Q12), of each unit a second: the game's 750 times the speed.
    inline constexpr std::int32_t kHoldPush = 270;
    /// What it may creak at: the game's 20 units a second of its own time,
    /// as travel a step (Q12).
    inline constexpr fx kCreakTravel = 3408;
    /// Its creaks (CommonSound::RopeCreak1 on), how long each is (ms).
    inline constexpr std::int32_t kCreakMs[3] = {5486, 3297, 1245};
    /// Jumped off, the player goes the way the point went, up and forward
    /// (units a second).
    inline constexpr int kJumpAlong = 200, kJumpUp = 165, kJumpForward = 150;
    /// Farther than this from where it holds them, they are let go of.
    inline constexpr fx kHeldAway = fxFromInt(64);

    inline int segmentsOf(const LogicRecord &record)
    {
        const int n = static_cast<int>(record.extra[1] & kWireSegments);
        return n < 2 ? 2 : (n > kWireSegmentsMost ? kWireSegmentsMost : n);
    }

    /// How long segment `n` is (Q12): the body's, the last the ending's.
    inline fx lengthOf(const LogicRecord &record, int n)
    {
        const auto sixteenths =
            static_cast<fx>(n + 1 < segmentsOf(record) ? record.extra[2] & 0xFFFF : record.extra[2] >> 16);
        return sixteenths > 0 ? sixteenths << 8 : fxFromInt(8);
    }

    /// Its points, if it is hung and they are still its own (another map's,
    /// or none, after a load: its top is not where it hangs from).
    inline fx (*hungPoints(const LogicWorld &w, int index))[3]
    {
        const LogicState &state = w.states[index];
        if (state.hurt != 1)
            return nullptr;
        fx(*p)[3] = points + state.bits;
        const fx *top = w.records[index].move;
        return p[0][0] == top[0] && p[0][1] == top[1] && p[0][2] == top[2] ? p : nullptr;
    }

    inline const fx *pointsHook(const LogicWorld &w, int index)
    {
        fx(*p)[3] = hungPoints(w, index);
        return p != nullptr ? p[0] : nullptr;
    }

    /// Every point of the map's wires, as hang lays them out, and where each
    /// was a step before: for a save.
    inline void arraysHook(const LogicWorld &w, fx (*&p)[3], fx (*&b)[3], int &count)
    {
        count = 0;
        for (int i = 0; i < w.recordCount; ++i)
        {
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::Wire))
                count += segmentsOf(w.records[i]) + 1;
        }
        count = count < kPointsMost ? count : kPointsMost;
        p = points;
        b = before;
    }

    /// Hang it straight down, as the game does: its points after those of
    /// the wires before it.
    inline void hang(LogicWorld &w, int index)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (state.hurt == 0)
        {
            state.running = true;
            state.timer = 0;
            state.phase = 100;
        }
        int first = 0;
        for (int i = 0; i < index; ++i)
        {
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::Wire))
                first += segmentsOf(w.records[i]) + 1;
        }
        const int count = segmentsOf(record) + 1;
        if (first + count > kPointsMost)
        {
            state.hurt = 2;
            return;
        }
        state.hurt = 1;
        state.bits = static_cast<std::uint32_t>(first);
        fx z = record.move[2];
        for (int n = 0; n < count; ++n)
        {
            points[first + n][0] = before[first + n][0] = record.move[0];
            points[first + n][1] = before[first + n][1] = record.move[1];
            points[first + n][2] = before[first + n][2] = z;
            if (n + 1 < count)
                z -= lengthOf(record, n);
        }
    }

    /// A segment's length (Q12), its square (Q24), and one over twice that
    /// square (Q48): what holdLength needs of it.
    struct Length
    {
        std::int64_t square = 0;
        std::int64_t inverse = 0;
        explicit Length(fx length)
            : square(static_cast<std::int64_t>(length) * length),
              inverse(square > 0 ? (std::int64_t(1) << 48) / (square * 2) : 0)
        {
        }
    };

    /// Hold point b to its length from point a: each moved by its share
    /// (`share`, Q12: what of the correction is b's; a has the rest). As a
    /// spring that is near its length: the error in its square, over twice
    /// the square of the length, of the way between them -- no more than
    /// half of it a pass.
    inline void holdLength(fx *a, fx *b, const Length &length, std::int32_t share)
    {
        const fx d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const std::int64_t now = static_cast<std::int64_t>(d[0]) * d[0] + static_cast<std::int64_t>(d[1]) * d[1] +
                                 static_cast<std::int64_t>(d[2]) * d[2];
        // (The fraction of the way between them to take off, Q16.)
        std::int64_t error = now - length.square;
        const std::int64_t bound = length.square; // (off at most a half)
        error = error > bound ? bound : (error < -bound ? -bound : error);
        const auto off = static_cast<std::int32_t>((error * length.inverse) >> 32);
        for (int k = 0; k < 3; ++k)
        {
            const auto move = static_cast<fx>((static_cast<std::int64_t>(d[k]) * off) >> 16);
            const auto mine = static_cast<fx>((static_cast<std::int64_t>(move) * share) >> 12);
            b[k] -= mine;
            a[k] += move - mine;
        }
    }

    /// A step: each point on as it was going, slowed, and falling; then each
    /// segment held to its length, from the top down; a point in a wall
    /// back where it was.
    inline void step(LogicWorld &w, const LogicRecord &record, fx (*p)[3], fx (*was)[3])
    {
        const int segments = segmentsOf(record);
        for (int n = 1; n <= segments; ++n)
        {
            const bool end = n == segments;
            const fx going[3] = {p[n][0] - was[n][0], p[n][1] - was[n][1], p[n][2] - was[n][2]};
            const std::int32_t keep = going[2] > 0 ? (end ? kKeepUpEnd : kKeepUp) : (end ? kKeepDownEnd : kKeepDown);
            for (int k = 0; k < 3; ++k)
            {
                was[n][k] = p[n][k];
                p[n][k] += static_cast<fx>((static_cast<std::int64_t>(going[k]) * keep) >> 12);
            }
            p[n][2] -= kFall;
        }
        // (The top holds; the end weighs five times a point.)
        const Length body(lengthOf(record, 0)), ending(lengthOf(record, segments - 1));
        for (int pass = 0; pass < kPasses; ++pass)
        {
            for (int n = 0; n < segments; ++n)
            {
                const std::int32_t share = n == 0 ? 4096 : (n + 1 == segments ? 683 : 2048);
                holdLength(p[n], p[n + 1], n + 1 == segments ? ending : body, share);
            }
        }
        p[0][0] = record.move[0];
        p[0][1] = record.move[1];
        p[0][2] = record.move[2];
        if (w.world == nullptr || w.world->nodes == nullptr)
            return;
        for (int n = 1; n <= segments; ++n)
        {
            if (pointContents(*w.world, p[n]) != kContentsSolid)
                continue;
            for (int k = 0; k < 3; ++k)
                p[n][k] = was[n][k];
        }
    }

    /// Sparks where segment `n` ends (its end: the wire's), and the push
    /// they give it, the game's force on each axis, any way.
    inline void spark(LogicWorld &w, const LogicRecord &record, fx (*p)[3], fx (*was)[3], int n, bool jolt)
    {
        if (w.actors != nullptr)
        {
            Effect &glow = effectAdd(*w.actors, kEffectSprite, p[n + 1], nullptr, 14, 150);
            glow.sprite = static_cast<std::uint16_t>(CommonSprite::Glow);
            glow.colour = 0x3BFF; // (as an env_spark's)
            sparksAdd(*w.actors, p[n + 1]);
        }
        if (!jolt)
            return;
        // (On the point the segment hangs from, as the game's.)
        for (int k = 0; k < 3; ++k)
        {
            const auto most = static_cast<std::int32_t>((record.extra[3] >> (10 * k)) & 0x3FF);
            if (most == 0)
                continue;
            const auto pick = static_cast<std::int32_t>(hldata::detail::effectChance(w) % (2 * most + 1)) - most;
            was[n][k] -= pick * kJolt;
        }
    }

    inline bool chance(LogicWorld &w, int often)
    {
        return often > 0 && hldata::detail::effectChance(w) % static_cast<std::uint32_t>(often) == 0;
    }

    /// Whether the player's box is within the shocking box of the segment
    /// that hangs from point `n`.
    inline bool touches(const PlayerState &player, const fx *at)
    {
        for (int k = 0; k < 3; ++k)
        {
            const fx half =
                (k == 2 ? hldata::detail::kPlayerHalfHeight[player.ducked ? 1 : 0] : hldata::detail::kPlayerHalfWidth) +
                kShockReach;
            const fx d = player.origin[k] - at[k];
            if (d > half || d < -half)
                return false;
        }
        return true;
    }

    // ------------------------------------------------- the player holding it

    inline int heldSegment(const LogicState &state) { return static_cast<int>(state.base[0]) - 1; }

    /// Where on it the player hangs: down segment `n`, `offset` (Q12) along it.
    inline void heldAt(const LogicRecord &record, fx (*p)[3], int n, fx offset, fx *at)
    {
        // (The part of the segment's length, Q12: once a frame, one wire.)
        const fx length = lengthOf(record, n);
        const auto part = static_cast<std::int32_t>((static_cast<std::int64_t>(offset) << 12) / length);
        for (int k = 0; k < 3; ++k)
            at[k] = p[n][k] + static_cast<fx>((static_cast<std::int64_t>(p[n + 1][k] - p[n][k]) * part) >> 12);
    }

    /// Whether the player holds a wire other than `index`.
    inline bool holdsOther(const LogicWorld &w, const PlayerState &player, int index)
    {
        const int other = player.rope.value.rope - 1;
        return other >= 0 && other != index && other < w.recordCount &&
               w.records[other].kind == static_cast<std::uint8_t>(LogicKind::Wire) && w.states[other].base[0] != 0;
    }

    inline void letGo(LogicState &state, PlayerState &player)
    {
        state.base[0] = 0;
        state.base[2] = kHoldAgainMs;
        player.rope.value.rope = 0;
        player.rope.value.climbing = false;
    }

    /// The game's CRope::MoveUp: up its segments, `ms` of climbing -- not
    /// from the fifth (its first that is held) nor past the fourth.
    inline void climbUp(const LogicRecord &record, int &n, fx &offset, int ms)
    {
        if (n <= kHoldFirst)
            return;
        fx way = kClimbPerMs * ms;
        while (way > 0 && n >= kHoldFirst)
        {
            if (way <= offset)
            {
                offset -= way;
                return;
            }
            way -= offset;
            --n;
            offset = lengthOf(record, n);
        }
    }

    /// ... and MoveDown: down them; false if that takes them off its end.
    inline bool climbDown(const LogicRecord &record, int &n, fx &offset, int ms)
    {
        const int segments = segmentsOf(record);
        fx way = kClimbPerMs * ms;
        for (;;)
        {
            const fx room = lengthOf(record, n) - offset;
            if (way <= room)
            {
                offset += way;
                return true;
            }
            if (n + 1 == segments)
                return false;
            ++n;
            way -= room;
            offset = 0;
        }
    }

    /// The player who touches it takes hold of it: of the highest segment
    /// they touch, its fifth at the least. Their speed pushes it.
    inline bool takeHold(LogicWorld &w, PlayerState &player, int index, fx (*p)[3], fx (*was)[3])
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        const int segments = segmentsOf(record);
        int n = 0;
        while (n < segments && !touches(player, p[n]))
            ++n;
        if (n == segments)
            return false;
        if (n < kHoldFirst)
            n = segments <= kHoldFirst ? segments - 1 : kHoldFirst;
        state.base[0] = n + 1;
        state.base[1] = 0;
        RopeKeys &keys = player.rope.value;
        keys = RopeKeys{};
        keys.rope = static_cast<std::int16_t>(index + 1);
        // (Any speed at all: the game's half a unit a second.)
        const bool moving = !fxLengthAtMost(player.velocity, kFxOne / 2);
        for (int k = 0; k < 3; ++k)
        {
            if (moving)
                was[n][k] -= static_cast<fx>((static_cast<std::int64_t>(player.velocity[k]) * kHoldPush) >> 12);
            player.velocity[k] = 0;
        }
        if ((record.extra[3] & kWireCreaks) && w.heard != nullptr)
            w.heard->add(CommonSound::RopeGrab, p[n]);
        return true;
    }

    /// The player on it, by the keys their move kept: looking up or down,
    /// climbing (the first frame of it only readies them); looking ahead,
    /// pushing the point they hold; jumping off.
    inline void holdKeys(LogicWorld &w, PlayerState &player, int index, fx (*p)[3], fx (*was)[3], int ms)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        RopeKeys &keys = player.rope.value;
        const fx *f = keys.viewForward;
        int n = heldSegment(state);
        fx offset = state.base[1];
        // (How the point held was going, before any push.)
        const fx going[3] = {p[n][0] - was[n][0], p[n][1] - was[n][1], p[n][2] - was[n][2]};
        const bool jump = keys.jump;
        keys.jump = false;
        if (keys.forward == 0)
        {
            keys.climbing = false;
        }
        else if (static_cast<std::int64_t>(f[0]) * f[0] + static_cast<std::int64_t>(f[1]) * f[1] <=
                 static_cast<std::int64_t>(f[2]) * f[2])
        {
            if (!keys.climbing)
            {
                keys.climbing = true;
            }
            else if ((keys.forward > 0) != (f[2] < 0))
            {
                climbUp(record, n, offset, ms);
            }
            else if (!climbDown(record, n, offset, ms))
            {
                letGo(state, player);
                return;
            }
        }
        else
        {
            const int segments = segmentsOf(record);
            const std::int32_t scale = segments < 26 ? (segments * 315) >> 1 : 4096;
            const std::int32_t push = ((kSwingPerMs * ms * scale) >> 12) * keys.forward;
            for (int k = 0; k < 2; ++k)
                was[n][k] -= static_cast<fx>((static_cast<std::int64_t>(f[k]) * push) >> 12);
            keys.climbing = false;
        }
        state.base[0] = n + 1;
        state.base[1] = offset;
        if (!jump)
            return;
        // Off: the way the point went (none if it was still), up and
        // forward as they look. Where they hang, they are.
        const fx *r = keys.viewRight;
        const fx up[3] = {fxMul(r[1], f[2]) - fxMul(r[2], f[1]), fxMul(r[2], f[0]) - fxMul(r[0], f[2]),
                          fxMul(r[0], f[1]) - fxMul(r[1], f[0])};
        const fx length = fxLength(going);
        for (int k = 0; k < 3; ++k)
        {
            const fx along =
                length > 0 ? static_cast<fx>(static_cast<std::int64_t>(going[k]) * fxFromInt(kJumpAlong) / length) : 0;
            player.velocity[k] = along + up[k] * kJumpUp + f[k] * kJumpForward;
        }
        letGo(state, player);
    }

    /// Before it is stepped: let go of if the player is dead or it is gone,
    /// or they are not where it holds them (something else took them; they
    /// came from another map; a game loaded as it swung); moved by the keys
    /// of the player on it; or taken hold of. True if the player is on it.
    inline bool holdTick(LogicWorld &w, PlayerState &player, int index, fx (*p)[3], fx (*was)[3], int ms)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (state.base[2] > 0)
            state.base[2] -= ms;
        if (state.travel[0] > 0)
            state.travel[0] -= ms;
        const int n = heldSegment(state);
        bool away = n >= segmentsOf(record);
        if (n >= 0 && !away)
        {
            fx at[3];
            heldAt(record, p, n, state.base[1], at);
            const fx off[3] = {player.origin[0] - at[0], player.origin[1] - at[1], player.origin[2] - at[2]};
            away = !fxLengthAtMost(off, kHeldAway);
        }
        if (n >= 0 && (player.health <= 0 || state.dead || away))
        {
            letGo(state, player);
            return false;
        }
        if (n >= 0)
        {
            player.rope.value.rope = static_cast<std::int16_t>(index + 1);
            holdKeys(w, player, index, p, was, ms);
            return state.base[0] != 0;
        }
        if (state.dead || state.base[2] > 0 || (record.extra[3] & kWireNoHold) || player.health <= 0 ||
            holdsOther(w, player, index))
            return false;
        return takeHold(w, player, index, p, was);
    }

    /// After it is stepped, the player on it where they hold it; and it
    /// creaks, if it is a rope, as it swings.
    inline void carry(LogicWorld &w, PlayerState &player, int index, fx (*p)[3], fx (*was)[3])
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        const int n = heldSegment(state);
        heldAt(record, p, n, state.base[1], player.origin);
        player.rope.value.hanging = true;
        if (!(record.extra[3] & kWireCreaks) || state.travel[0] > 0 || w.heard == nullptr)
            return;
        const fx going[3] = {p[n][0] - was[n][0], p[n][1] - was[n][1], p[n][2] - was[n][2]};
        if (fxLengthAtMost(going, kCreakTravel) || !chance(w, 5))
            return;
        const auto which = static_cast<int>(hldata::detail::effectChance(w) % 3);
        w.heard->add(static_cast<CommonSound>(static_cast<int>(CommonSound::RopeCreak1) + which), p[n]);
        state.travel[0] = kCreakMs[which];
    }

    /// Each frame: hung the first time; held, taken hold of or let go of;
    /// near the player, moved on; on, its sparks every tenth of a second, by
    /// chance, and its shock.
    inline void tick(LogicWorld &w, PlayerState &player, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        fx(*p)[3] = hungPoints(w, index);
        if (p == nullptr && state.hurt != 2)
        {
            hang(w, index);
            p = hungPoints(w, index);
        }
        if (p == nullptr)
            return;
        fx(*was)[3] = before + state.bits;
        const bool held = holdTick(w, player, index, p, was, ms);
        if (state.dead)
            return;
        const int segments = segmentsOf(record);
        bool near = true;
        for (int k = 0; k < 3; ++k)
            near = near && player.origin[k] - record.move[k] < kNear && record.move[k] - player.origin[k] < kNear;
        if (near)
        {
            state.speed += ms;
            for (int steps = 0; state.speed >= kStepMs; ++steps)
            {
                state.speed -= kStepMs;
                if (steps < 3)
                    step(w, record, p, was);
            }
        }
        else
        {
            state.speed = 0;
        }
        if (held)
            carry(w, player, index, p, was);
        if (!state.running)
            return;
        const int tipOften = static_cast<int>((record.extra[1] >> kWireTipShift) & 0xFF);
        const int bodyOften = static_cast<int>((record.extra[1] >> kWireBodyShift) & 0xFF);
        const int lightningOften = static_cast<int>(record.extra[1] >> kWireLightningShift);
        if ((state.phase -= ms) <= 0)
        {
            state.phase += 100;
            if (state.phase <= 0)
                state.phase = 100;
            for (int n = 0; bodyOften > 0 && n < segments; ++n)
            {
                if (chance(w, bodyOften))
                    spark(w, record, p, was, n, false);
            }
            if (chance(w, tipOften))
                spark(w, record, p, was, segments - 1, true);
            if (chance(w, lightningOften) && w.actors != nullptr)
            {
                // Between two of its segments, any two.
                const int a = static_cast<int>(hldata::detail::effectChance(w) % static_cast<std::uint32_t>(segments));
                int b = static_cast<int>(hldata::detail::effectChance(w) % static_cast<std::uint32_t>(segments - 1));
                b += b >= a ? 1 : 0;
                effectAdd(*w.actors, kEffectBolt, p[a], p[b], 1, 100);
            }
        }
        // Its shock: the segments that spark (its last, if its end does;
        // all, if they do).
        if (state.timer > 0)
            state.timer -= ms;
        if (state.timer > 0 || player.health <= 0 || (tipOften == 0 && bodyOften == 0))
            return;
        for (int n = bodyOften > 0 ? 0 : segments - 1; n < segments; ++n)
        {
            if (!touches(player, p[n]))
                continue;
            logicHurt(player, kShock, kHurtShock, kDmgShock);
            state.timer = kShockMs;
            return;
        }
    }

    /// Used: off, or on again (whatever the use: the game's).
    inline void use(LogicWorld &w, PlayerState &player, int index)
    {
        LogicState &state = w.states[index];
        if (state.hurt == 0)
            tick(w, player, index, 0);
        state.running = !state.running;
    }
} // namespace hldata::opfor::wire
