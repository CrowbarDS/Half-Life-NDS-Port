#pragma once

// Decay, played by two: how the partner's console is kept showing what the
// host's has.
//
// The host alone runs the map and the monsters. Of each thing that moves --
// a brush, an actor, something in flight -- it keeps what the partner's
// console is showing (CoopShown): where it was last said to be, and how it was
// said to be going, carried on from there. A thing is said again only once
// the truth has got away from that, so a lift costs two sayings, one as it
// sets out and one as it stops, and what stands still costs nothing.
//
// Nothing here is a stream: a frame that is lost is not sent again. The
// partner says which frames it has had, and what was in one that it has not
// is said anew, as it is by then.
//
// What does not fit in a frame waits for the next, the most pressing first.
//
// Std-only, no heap: the host tests play it through a link that loses frames
// (test_coop).

#include "HlGameBuild.hpp"
#if HLDS_WITH(DECAY)

#include "HlMonsters.hpp" // (and with it HlCoop.hpp)
#include "HlNet.hpp"

namespace hldata
{
    inline constexpr int kCoopBrushes = 512;
    inline constexpr int kCoopActors = 256;
    inline constexpr int kCoopThings = kCoopBrushes + kCoopActors + kMaxProjectiles;

    /// What the partner's console shows of one thing.
    struct CoopShown
    {
        fx pos[3] = {0, 0, 0};
        std::int16_t speed[3] = {0, 0, 0}; ///< an eighth of a unit a second
        std::uint16_t angles[3] = {0, 0, 0};
        std::int16_t turn[3] = {0, 0, 0};  ///< 65536ths of a circle in 256 ms
        std::uint32_t atMs = 0;            ///< (whoever's clock) when it was there
        std::uint16_t sent = 0;            ///< the frame it was last said in
        std::uint16_t clipFrame = 0;       ///< (the partner's) where a clip begins
        std::int16_t clip = -1;
        std::uint8_t look = 0;             ///< a brush's `look` and `frame`; an actor's skin and body
        std::uint8_t flags = 0;            ///< kCoop*
        std::uint8_t owed = 0;             ///< (the host's) kCoopHas*: what has been said of it that may not have come
    };
    inline constexpr std::uint8_t kCoopThere = 1;   ///< it is there at all
    inline constexpr std::uint8_t kCoopSolid = 2;   ///< (an actor) in the way
    inline constexpr std::uint8_t kCoopDead = 4;    ///< (an actor) dying or dead
    inline constexpr std::uint8_t kCoopKnown = 32;  ///< said at least once since it came
    inline constexpr std::uint8_t kCoopWaiting = 64; ///< said, and not known to have come
    inline constexpr std::uint8_t kCoopLost = 128;  ///< said in a frame that did not come: again

    /// What an entry of a frame has in it.
    inline constexpr std::uint8_t kCoopHasPos = 1;
    inline constexpr std::uint8_t kCoopHasSpeed = 2;
    inline constexpr std::uint8_t kCoopHasAngles = 4; ///< an actor: its yaw
    inline constexpr std::uint8_t kCoopHasTurn = 8;
    inline constexpr std::uint8_t kCoopHasLook = 16;
    inline constexpr std::uint8_t kCoopHasClip = 32;
    inline constexpr std::uint8_t kCoopHasKind = 64; ///< what it is: it has just come
    inline constexpr std::uint8_t kCoopIsThere = 128;

    /// A frame's worth for the gate's figures.
    struct CoopCount
    {
        std::uint32_t frames = 0, bytes = 0, brushes = 0, actors = 0, shots = 0, sounds = 0, sights = 0;
        std::uint32_t late = 0;     ///< things due that did not fit, frames added up
        std::uint32_t most = 0;     ///< the most bytes a frame would have taken
        std::uint32_t full = 0;     ///< frames that had no room for all
    };

    inline constexpr int kCoopSounds = 24;
    inline constexpr int kCoopSights = 24;
    inline constexpr int kCoopSoundBytes = 14, kCoopSightBytes = 23;

    /// The host's account of the partner's console.
    struct CoopSender
    {
        CoopShown shown[kCoopThings];
        fx was[kCoopThings][3];             ///< where each was a frame ago
        std::uint16_t wasAngles[kCoopBrushes][3];
        std::uint32_t wasClipFrame[kCoopActors];
        std::uint32_t now = 0; ///< ms
        std::uint16_t frame = 1;
        std::uint16_t heard = 0;    ///< the last of its frames the partner had
        std::uint32_t before = 0;   ///< ... and, a bit each, of the 32 before that
        int next = 0;               ///< where the next look over what is due begins
        SoundEvent sounds[kCoopSounds]; ///< still to be heard there
        std::uint8_t soundTimes[kCoopSounds] = {}; ///< how many frames each has been in
        std::uint8_t soundId = 0;
        std::uint8_t soundIds[kCoopSounds] = {};
        int soundCount = 0;
        Effect sights[kCoopSights]; ///< ... and to be seen there: flashes, beams, blood
        std::uint8_t sightTimes[kCoopSights] = {};
        std::uint8_t sightIds[kCoopSights] = {};
        std::uint8_t sightId = 0;
        int sightCount = 0;
        std::int16_t wasLeft[kMaxEffects] = {}; ///< each effect's time left a frame ago (0: none)
        CoopCount count;
    };

    /// The partner's account of what it was told.
    struct CoopReceiver
    {
        CoopShown shown[kCoopThings];
        /// What an actor is, or a shot, once it has been said.
        struct Kind
        {
            std::uint8_t kind = 0, model = 0, item = 0;
            bool fresh = false; ///< said since it was last shown
            std::uint16_t more = 0;
        } kinds[kCoopActors + kMaxProjectiles];
        std::int8_t slotOf[kMaxProjectiles] = {}; ///< each of the host's shots: its place here, plus one (0: none)
        std::uint32_t now = 0;
        std::uint16_t heard = 0;
        std::uint32_t before = 0;
        std::uint32_t soundsHad[8] = {}; ///< a bit for each sound's number, the last 128 of them
        SoundEvent sounds[kCoopSounds];
        int soundCount = 0;
        std::uint32_t sightsHad[8] = {};
        Effect sights[kCoopSights];
        int sightCount = 0;
        bool any = false;
    };

    namespace detail
    {
        inline fx coopCarried(fx from, std::int16_t speed, std::uint32_t ms)
        {
            // (An eighth of a unit a second for so many thousandths: times
            // 512 / 1000, as a multiply.)
            const std::int32_t gone = speed * static_cast<std::int32_t>(ms);
            return from + static_cast<fx>((static_cast<std::int64_t>(gone) * 1099511628) >> 31);
        }
        inline std::uint16_t coopTurned(std::uint16_t from, std::int16_t turn, std::uint32_t ms)
        {
            return static_cast<std::uint16_t>(from + ((static_cast<std::int64_t>(turn) * static_cast<std::int32_t>(ms)) >> 8));
        }
        /// How long a thing is carried on as it was going: a thing whose
        /// next saying is late is not sent through the wall.
        inline std::uint32_t coopSince(std::uint32_t now, std::uint32_t at, bool brush)
        {
            const std::uint32_t ms = now - at;
            return !brush && ms > 400 ? 400 : ms;
        }
        inline std::int16_t coopSpeed(fx moved, int perSecond)
        {
            const std::int64_t speed = static_cast<std::int64_t>(moved) * perSecond / (kFxOne / 8);
            return static_cast<std::int16_t>(speed > 32767 ? 32767 : speed < -32767 ? -32767 : speed);
        }
        inline fx coopAbs(fx v) { return v < 0 ? -v : v; }

        /// Three bytes: a sixteenth-of-a-Q12 place, to 32768 units either way.
        inline void coopPut24(NetOut &out, fx v)
        {
            const std::uint32_t u = static_cast<std::uint32_t>(v >> 4);
            out.u8(static_cast<std::uint8_t>(u));
            out.u16(static_cast<std::uint16_t>(u >> 8));
        }
        inline fx coopGet24(NetIn &in)
        {
            const std::uint32_t low = in.u8();
            return static_cast<fx>((low | (in.u16() << 8)) << 8) >> 4;
        }

        inline int coopEntryBytes(std::uint8_t has, bool brush)
        {
            return 3 + ((has & kCoopHasPos) ? (brush ? 9 : 6) : 0) + ((has & kCoopHasSpeed) ? (brush ? 6 : 3) : 0) +
                   ((has & kCoopHasAngles) ? (brush ? 6 : 1) : 0) + ((has & kCoopHasTurn) ? (brush ? 6 : 2) : 0) +
                   ((has & kCoopHasLook) ? 1 : 0) + ((has & kCoopHasClip) ? 3 : 0) + ((has & kCoopHasKind) ? 5 : 0);
        }
    } // namespace detail

    /// The host has heard what the partner has had.
    inline void coopHeard(CoopSender &s, std::uint16_t heard, std::uint32_t before)
    {
        if (static_cast<std::int16_t>(heard - s.heard) < 0)
            return;
        s.heard = heard;
        s.before = before;
        for (CoopShown &shown : s.shown)
        {
            if (!(shown.flags & kCoopWaiting))
                continue;
            const int ago = static_cast<std::int16_t>(heard - shown.sent);
            if (ago < 0)
                continue;
            shown.flags &= static_cast<std::uint8_t>(~kCoopWaiting);
            if (ago != 0 && (ago > 32 || !((before >> (ago - 1)) & 1)))
                shown.flags |= kCoopLost;
            else
                shown.owed = 0;
        }
    }

    /// Both ends, as a map begins: everything as the map has it.
    template <class Account>
    inline void coopShownBegin(Account &s, const LogicWorld &w)
    {
        for (CoopShown &shown : s.shown)
            shown = CoopShown();
        for (int b = 0; b < w.brushCount && b < kCoopBrushes; ++b)
        {
            const BrushState &brush = w.brushStates[b];
            CoopShown &shown = s.shown[b];
            for (int k = 0; k < 3; ++k)
            {
                shown.pos[k] = brush.pos[k];
                shown.angles[k] = brush.angles[k];
            }
            shown.look = static_cast<std::uint8_t>(brush.look | (brush.frame << 7));
            shown.flags = static_cast<std::uint8_t>(kCoopKnown | (brush.active ? kCoopThere : 0));
        }
    }
    inline void coopSenderBegin(CoopSender &s, const LogicWorld &w)
    {
        s.now = 0;
        s.frame = 1;
        s.heard = 0;
        s.before = 0;
        s.next = s.soundCount = s.sightCount = 0;
        for (std::int16_t &left : s.wasLeft)
            left = 0;
        s.count = CoopCount();
        coopShownBegin(s, w);
        for (int t = 0; t < kCoopThings; ++t)
            for (int k = 0; k < 3; ++k)
                s.was[t][k] = s.shown[t].pos[k];
        for (int b = 0; b < kCoopBrushes; ++b)
            for (int k = 0; k < 3; ++k)
                s.wasAngles[b][k] = s.shown[b].angles[k];
        for (std::uint32_t &frame : s.wasClipFrame)
            frame = 0;
        for (int i = 0; w.actors != nullptr && i < w.actors->count && i < kCoopActors; ++i)
            for (int k = 0; k < 3; ++k)
                s.was[kCoopBrushes + i][k] = w.actors->states[i].pos[k];
    }

    namespace detail
    {
        /// What the host has of one thing, now.
        struct CoopTruth
        {
            fx pos[3];
            std::int16_t speed[3] = {0, 0, 0};
            std::uint16_t angles[3] = {0, 0, 0};
            std::int16_t turn[3] = {0, 0, 0};
            std::int16_t clip = -1;
            std::uint16_t clipFrame = 0; ///< whole frames; the top bit: played once
            std::uint8_t look = 0, flags = 0;
            std::uint8_t kind = 0, model = 0, item = 0, more = 0;
            bool again = false; ///< its clip has begun again
        };

        /// How pressing it is that thing `t` be said again: 0 not at all, 3
        /// the most; and what of it.
        inline int coopDue(const CoopShown &shown, const CoopTruth &truth, std::uint32_t now, bool brush, int near,
                           std::uint8_t &has)
        {
            has = 0;
            const bool there = (truth.flags & kCoopThere) != 0;
            if (!there)
                return (shown.flags & kCoopThere) || (shown.flags & kCoopLost) ? 3 : 0;
            const bool came = !(shown.flags & kCoopThere) || !(shown.flags & kCoopKnown);
            const bool lost = (shown.flags & kCoopLost) != 0;
            const std::uint32_t ms = coopSince(now, shown.atMs, brush);
            fx off = 0;
            bool speedOff = false, turnOff = false;
            int angleOff = 0;
            for (int k = 0; k < 3; ++k)
            {
                const fx d = coopAbs(truth.pos[k] - coopCarried(shown.pos[k], shown.speed[k], ms));
                off = d > off ? d : off;
                speedOff = speedOff || (truth.speed[k] == 0) != (shown.speed[k] == 0);
                const int a = static_cast<std::int16_t>(truth.angles[k] - coopTurned(shown.angles[k], shown.turn[k], ms));
                angleOff = (a < 0 ? -a : a) > angleOff ? (a < 0 ? -a : a) : angleOff;
                turnOff = turnOff || (truth.turn[k] == 0) != (shown.turn[k] == 0);
            }
            int press = came || lost ? 3 : 0;
            // (A brush is stood on: to a quarter of a unit, and to the hair
            // once it has stopped. What walks: nearer, closer.)
            const bool still = truth.speed[0] == 0 && truth.speed[1] == 0 && truth.speed[2] == 0;
            const fx most = brush ? (still ? 16 : kFxOne / 4) : fxFromInt(near == 0 ? 3 : near == 1 ? 10 : 48);
            // (... and what flies, by its beams.)
            const bool tipped = (truth.angles[0] | truth.angles[2]) != 0;
            const int mostAngle = brush       ? (truth.turn[0] | truth.turn[1] | truth.turn[2] ? 128 : 0)
                                  : tipped    ? 700
                                  : near == 2 ? 16384
                                              : 2200;
            const bool stopped = still && speedOff;
            if (off > most || (brush && speedOff) || (!brush && near < 2 && stopped))
            {
                has |= kCoopHasPos | (still ? 0 : kCoopHasSpeed);
                press = press > 0 ? press : brush ? 3 : off > most * 4 ? 3 : 2;
            }
            if (angleOff > mostAngle || (brush && turnOff))
            {
                has |= kCoopHasAngles | (truth.turn[0] | truth.turn[1] | truth.turn[2] ? kCoopHasTurn : 0);
                press = press > 0 ? press : brush ? 3 : 1;
            }
            if (truth.look != shown.look || ((truth.flags ^ shown.flags) & (kCoopSolid | kCoopDead)))
            {
                has |= kCoopHasLook;
                press = press > 1 ? press : 2;
            }
            if (truth.clip != shown.clip || truth.again)
            {
                has |= kCoopHasClip;
                press = press > 1 ? press : near == 2 ? 1 : 2;
            }
            if (came || lost)
            {
                has |= kCoopHasPos | kCoopHasLook | (still ? 0 : kCoopHasSpeed);
                if (brush && (truth.angles[0] | truth.angles[1] | truth.angles[2] | angleOff))
                    has |= kCoopHasAngles;
                if (brush && (truth.turn[0] | truth.turn[1] | truth.turn[2]))
                    has |= kCoopHasAngles | kCoopHasTurn;
                if (!brush)
                    has |= kCoopHasAngles | kCoopHasClip | (came ? kCoopHasKind : 0);
            }
            // (Said again before the last of it is known to have come: that
            // too, or, lost, it would be taken for known once this has come.)
            if (press > 0 && (shown.flags & (kCoopWaiting | kCoopLost)))
            {
                has |= shown.owed & (kCoopHasPos | kCoopHasAngles | kCoopHasLook | kCoopHasClip | kCoopHasKind);
                if ((has & kCoopHasPos) && !still)
                    has |= kCoopHasSpeed;
                if ((has & kCoopHasAngles) && (truth.turn[0] | truth.turn[1] | truth.turn[2]))
                    has |= kCoopHasTurn;
            }
            // (What walks has no turn to tell; what flies, how it is tipped
            // goes there, with the way it faces.)
            if (!brush)
            {
                has &= static_cast<std::uint8_t>(~kCoopHasTurn);
                if ((has & kCoopHasAngles) && (truth.angles[0] | truth.angles[2] | shown.angles[0] | shown.angles[2]))
                    has |= kCoopHasTurn;
            }
            return press;
        }

        inline void coopWrite(NetOut &out, int t, const CoopTruth &truth, std::uint8_t has, bool brush)
        {
            out.u16(static_cast<std::uint16_t>(t));
            out.u8(has);
            for (int k = 0; (has & kCoopHasPos) && k < 3; ++k)
            {
                if (brush)
                    coopPut24(out, truth.pos[k]);
                else
                    out.u16(static_cast<std::uint16_t>(truth.pos[k] >> 9)); // an eighth of a unit
            }
            for (int k = 0; (has & kCoopHasSpeed) && k < 3; ++k)
            {
                if (brush)
                    out.u16(static_cast<std::uint16_t>(truth.speed[k]));
                else
                {
                    const int coarse = truth.speed[k] / 64; // eight units a second
                    out.u8(static_cast<std::uint8_t>(coarse > 127 ? 127 : coarse < -127 ? -127 : coarse));
                }
            }
            if ((has & kCoopHasAngles) && !brush)
                out.u8(static_cast<std::uint8_t>(truth.angles[1] >> 8));
            for (int k = 0; (has & kCoopHasAngles) && brush && k < 3; ++k)
                out.u16(truth.angles[k]);
            for (int k = 0; (has & kCoopHasTurn) && brush && k < 3; ++k)
                out.u16(static_cast<std::uint16_t>(truth.turn[k]));
            for (int k = 0; (has & kCoopHasTurn) && !brush && k < 3; k += 2)
                out.u8(static_cast<std::uint8_t>(truth.angles[k] >> 8));
            if (has & kCoopHasLook)
                out.u8(brush ? truth.look : static_cast<std::uint8_t>(truth.look | ((truth.flags & (kCoopSolid | kCoopDead)) << 5)));
            if (has & kCoopHasClip)
            {
                out.u8(static_cast<std::uint8_t>(truth.clip));
                out.u16(truth.clipFrame);
            }
            if (has & kCoopHasKind)
            {
                out.u8(truth.kind);
                out.u8(truth.model);
                out.u8(truth.item);
                out.u16(truth.more);
            }
        }

        /// ... and what the partner will be showing once it has it.
        inline void coopSay(CoopShown &shown, const CoopTruth &truth, std::uint8_t has, bool brush, std::uint32_t now,
                            std::uint16_t frame)
        {
            const std::uint32_t ms = coopSince(now, shown.atMs, brush);
            for (int k = 0; k < 3; ++k)
            {
                shown.pos[k] = (has & kCoopHasPos) ? (brush ? (truth.pos[k] >> 4) * 16 : (truth.pos[k] >> 9) * 512)
                                                   : coopCarried(shown.pos[k], shown.speed[k], ms);
                shown.angles[k] = (has & kCoopHasAngles) ? (brush ? truth.angles[k] : static_cast<std::uint16_t>(truth.angles[k] & 0xFF00))
                                                         : coopTurned(shown.angles[k], shown.turn[k], ms);
                if (has & kCoopHasPos)
                {
                    const int coarse = truth.speed[k] / 64;
                    shown.speed[k] = !(has & kCoopHasSpeed) ? 0
                                     : brush                ? truth.speed[k]
                                                            : static_cast<std::int16_t>((coarse > 127 ? 127 : coarse < -127 ? -127 : coarse) * 64);
                }
                if (has & kCoopHasAngles)
                    shown.turn[k] = (has & kCoopHasTurn) ? truth.turn[k] : 0;
            }
            if (has & kCoopHasLook)
                shown.look = truth.look;
            if (has & kCoopHasClip)
                shown.clip = truth.clip;
            shown.flags = static_cast<std::uint8_t>((truth.flags & (kCoopThere | kCoopSolid | kCoopDead)) | kCoopKnown | kCoopWaiting);
            shown.atMs = now;
            shown.sent = frame;
            shown.owed = has;
        }

        /// Whether brush `b` stands as it did last frame and as the partner
        /// has it: nothing to say of it, as of nearly all of them.
        inline bool coopAtRest(const CoopSender &s, int b, const BrushState &brush)
        {
            const CoopShown &shown = s.shown[b];
            const std::uint8_t there = brush.active ? kCoopThere | kCoopKnown : 0;
            if ((shown.flags & kCoopLost) || (shown.flags & (kCoopThere | (there ? kCoopKnown : 0))) != there)
                return false;
            if (!there)
                return true;
            if (shown.look != static_cast<std::uint8_t>(brush.look | (brush.frame << 7)))
                return false;
            int off = 0;
            for (int k = 0; k < 3; ++k)
                off |= (brush.pos[k] ^ s.was[b][k]) | (brush.angles[k] ^ s.wasAngles[b][k]) | (brush.angles[k] ^ shown.angles[k]) |
                       shown.speed[k] | shown.turn[k];
            if (off != 0)
                return false;
            for (int k = 0; k < 3; ++k)
                if (coopAbs(brush.pos[k] - shown.pos[k]) > 16)
                    return false;
            return true;
        }

        /// Actor `i` as it stands. (The two players go another way: a match's.)
        inline bool coopActorTruth(CoopSender &s, const LogicWorld &w, int i, int perSecond, CoopTruth &truth)
        {
            const ActorWorld &a = *w.actors;
            const ActorState &actor = a.states[i];
            if (coopPlayerOf(a, i) >= 0)
                return false;
            const int t = kCoopBrushes + i;
            for (int k = 0; k < 3; ++k)
            {
                truth.pos[k] = actor.pos[k];
                // (Come just now, or put elsewhere: that is no speed.)
                const fx moved = actor.pos[k] - s.was[t][k];
                truth.speed[k] = !(s.shown[t].flags & kCoopThere) || coopAbs(moved) > fxFromInt(64) ? std::int16_t(0) : coopSpeed(moved, perSecond);
                // (Less than eight units a second is not said: it stands.)
                if (truth.speed[k] < 64 && truth.speed[k] > -64)
                    truth.speed[k] = 0;
                s.was[t][k] = actor.pos[k];
            }
            truth.angles[1] = actor.yaw;
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Apache))
            {
                truth.angles[0] = static_cast<std::uint16_t>(actor.wantPitch);
                truth.angles[2] = static_cast<std::uint16_t>(actor.wantYaw);
            }
            truth.clip = actor.clip;
            truth.clipFrame = static_cast<std::uint16_t>(((actor.frame >> 8) & 0x7FFF) | (actor.once ? 0x8000 : 0));
            truth.again = actor.once && actor.frame < s.wasClipFrame[i];
            s.wasClipFrame[i] = actor.frame;
            truth.look = static_cast<std::uint8_t>((actor.skin & 7) | ((actor.body & 7) << 3));
            truth.flags = static_cast<std::uint8_t>((actor.active ? kCoopThere : 0) | ((actor.flags & kActorSolid) ? kCoopSolid : 0) |
                                                    (actor.ai >= kAiDying ? kCoopDead : 0));
            truth.kind = actor.kind;
            truth.model = static_cast<std::uint8_t>(actor.model);
            truth.item = actor.item;
            truth.more = actor.light;
            return true;
        }
    } // namespace detail

    /// The host's frame for the partner: as much of what is due as goes into
    /// `size` bytes. Called once a frame, `ms` after the last.
    inline int coopHostWrite(CoopSender &s, const LogicWorld &w, int ms, std::uint8_t *bytes, int size)
    {
        const ActorWorld &a = *w.actors;
        const int perSecond = ms > 0 ? 1000 / ms : 0;
        s.now += static_cast<std::uint32_t>(ms);
        detail::NetOut out{bytes, bytes + size};
        out.u16(s.frame);
        out.u8(static_cast<std::uint8_t>(ms));
        std::uint8_t *countAt = out.at;
        out.u8(0);
        const int brushes = w.brushCount < kCoopBrushes ? w.brushCount : kCoopBrushes;
        const int actors = a.count < kCoopActors ? a.count : kCoopActors;
        // What is due, by how pressing it is, from where the last look left
        // off: so that among equals each has its turn.
        struct Due
        {
            std::int16_t thing;
            std::uint8_t has;
        };
        static Due due[4][64];
        int dues[4] = {};
        int wanted = 0, late = 0;
        static detail::CoopTruth truths[4][64];
        const PlayerState *partner = a.ai != nullptr && a.ai->coop != nullptr ? a.ai->coop->players[1] : nullptr;
        const auto look = [&](int t, const detail::CoopTruth &truth, bool brush, int near)
        {
            std::uint8_t has = 0;
            const int press = detail::coopDue(s.shown[t], truth, s.now, brush, near, has);
            if (press == 0)
                return;
            wanted += detail::coopEntryBytes(has, brush);
            if (dues[press] >= 64)
            {
                ++late;
                return;
            }
            due[press][dues[press]] = Due{static_cast<std::int16_t>(t), has};
            truths[press][dues[press]++] = truth;
        };
        for (int b = 0; b < brushes; ++b)
        {
            const BrushState &brush = w.brushStates[b];
            if (detail::coopAtRest(s, b, brush))
                continue;
            detail::CoopTruth truth;
            for (int k = 0; k < 3; ++k)
            {
                truth.pos[k] = brush.pos[k];
                truth.angles[k] = brush.angles[k];
                truth.speed[k] = detail::coopSpeed(brush.pos[k] - s.was[b][k], perSecond);
                truth.turn[k] = static_cast<std::int16_t>(
                    (static_cast<std::int16_t>(brush.angles[k] - s.wasAngles[b][k]) * 256 * perSecond) / 1000);
                s.was[b][k] = brush.pos[k];
                s.wasAngles[b][k] = brush.angles[k];
            }
            truth.look = static_cast<std::uint8_t>(brush.look | (brush.frame << 7));
            truth.flags = brush.active ? kCoopThere : 0;
            look(b, truth, true, 0);
        }
        for (int n = 0; n < actors; ++n)
        {
            const int i = n + s.next < actors ? n + s.next : n + s.next - actors;
            if (!a.states[i].active && !(s.shown[kCoopBrushes + i].flags & (kCoopThere | kCoopLost)))
                continue;
            detail::CoopTruth truth;
            if (!detail::coopActorTruth(s, w, i, perSecond, truth))
                continue;
            int near = 0;
            if (partner != nullptr)
            {
                // (By the map's own sight, then by how far: whole units.)
                const AiMonster *m = aiFind(a, i);
                const bool seen = w.world == nullptr || w.world->vis == nullptr || m == nullptr || !m->started ||
                                  leafSees(*w.world, a.ai->coop->eyeLeaf[1], m->leaf);
                const int dx = fxToInt(partner->origin[0] - truth.pos[0]), dy = fxToInt(partner->origin[1] - truth.pos[1]);
                const int far = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
                near = alienFlyer(a.states[i]) ? 0 : !seen ? 2 : far > 1200 ? 1 : 0;
            }
            look(kCoopBrushes + i, truth, false, near);
        }
        s.next = actors > 0 ? (s.next + 7) % actors : 0;
        for (int i = 0; i < kMaxProjectiles; ++i)
        {
            const Projectile &shot = a.shots[i];
            const int t = kCoopBrushes + kCoopActors + i;
            if (!shot.active && !(s.shown[t].flags & (kCoopThere | kCoopLost)))
                continue;
            detail::CoopTruth truth;
            for (int k = 0; k < 3; ++k)
            {
                truth.pos[k] = shot.pos[k];
                truth.speed[k] = shot.active ? detail::coopSpeed(shot.velocity[k], 1) : 0;
            }
            truth.flags = shot.active ? kCoopThere : 0;
            truth.kind = shot.kind;
            truth.model = static_cast<std::uint8_t>(shot.sprite);
            truth.item = static_cast<std::uint8_t>(shot.sprite >> 8);
            truth.angles[1] = s.shown[t].angles[1];
            look(t, truth, false, 0);
        }
        int entries = 0;
        for (int press = 3; press > 0; --press)
        {
            for (int n = 0; n < dues[press]; ++n)
            {
                const int t = due[press][n].thing;
                const bool brush = t < kCoopBrushes;
                const detail::CoopTruth &truth = truths[press][n];
                const std::uint8_t has = due[press][n].has;
                const bool there = (truth.flags & kCoopThere) != 0;
                if (entries >= 255 || out.at + detail::coopEntryBytes(has, brush) > out.end)
                {
                    ++late;
                    continue;
                }
                detail::coopWrite(out, t, truth, static_cast<std::uint8_t>(has | (there ? kCoopIsThere : 0)), brush);
                detail::coopSay(s.shown[t], truth, has, brush, s.now, s.frame);
                ++entries;
                ++(brush ? s.count.brushes : t < kCoopBrushes + kCoopActors ? s.count.actors : s.count.shots);
            }
        }
        *countAt = static_cast<std::uint8_t>(entries);
        // What is heard: each in three frames, by its number, so that it is
        // heard once and one lost does not matter.
        std::uint8_t *soundsAt = out.at;
        int said = 0;
        if (out.at < out.end)
        {
            out.u8(0);
            for (int n = 0; n < s.soundCount && out.at + kCoopSoundBytes <= out.end; ++n)
            {
                const SoundEvent &sound = s.sounds[n];
                out.u8(s.soundIds[n]);
                out.u16(static_cast<std::uint16_t>(sound.sound | (sound.radius == kRadiusLarge ? 0x8000 : 0)));
                out.u8(sound.flags);
                out.u8(static_cast<std::uint8_t>(sound.volume));
                out.u8(sound.pitch);
                for (int k = 0; k < 3; ++k)
                    out.u16(static_cast<std::uint16_t>(sound.pos[k] >> 10));
                out.u16(sound.tag);
                ++s.soundTimes[n];
                ++said;
            }
            *soundsAt = static_cast<std::uint8_t>(said);
            int kept = 0;
            for (int n = 0; n < s.soundCount; ++n)
            {
                if (s.soundTimes[n] >= 3)
                    continue;
                s.sounds[kept] = s.sounds[n];
                s.soundIds[kept] = s.soundIds[n];
                s.soundTimes[kept++] = s.soundTimes[n];
            }
            s.soundCount = kept;
        }
        // What is seen for a moment: each in two frames.
        int seen = 0;
        std::uint8_t *sightsAt = out.at;
        if (out.at < out.end)
        {
            out.u8(0);
            int kept = 0;
            for (int n = 0; n < s.sightCount; ++n)
            {
                const Effect &effect = s.sights[n];
                const bool room = out.at + kCoopSightBytes <= out.end;
                if (room)
                {
                    out.u8(s.sightIds[n]);
                    out.u8(effect.kind);
                    for (int k = 0; k < 3; ++k)
                        out.u16(static_cast<std::uint16_t>(effect.a[k] >> 9));
                    for (int k = 0; k < 3; ++k)
                        out.u16(static_cast<std::uint16_t>(effect.b[k] >> 9));
                    out.u16(static_cast<std::uint16_t>(effect.size));
                    out.u16(static_cast<std::uint16_t>(effect.wholeMs));
                    out.u16(effect.sprite);
                    out.u16(effect.colour);
                    ++seen;
                }
                // (One there was no room for is over before it could be seen.)
                if (++s.sightTimes[n] >= 2)
                    continue;
                s.sights[kept] = effect;
                s.sightIds[kept] = s.sightIds[n];
                s.sightTimes[kept++] = s.sightTimes[n];
            }
            s.sightCount = kept;
            *sightsAt = static_cast<std::uint8_t>(seen);
        }
        ++s.frame;
        const int used = static_cast<int>(out.at - bytes);
        ++s.count.frames;
        s.count.bytes += static_cast<std::uint32_t>(used);
        s.count.sounds += static_cast<std::uint32_t>(said);
        s.count.sights += static_cast<std::uint32_t>(seen);
        s.count.late += static_cast<std::uint32_t>(late);
        s.count.full += late > 0;
        if (static_cast<std::uint32_t>(wanted + 5) > s.count.most)
            s.count.most = static_cast<std::uint32_t>(wanted + 5);
        return out.ok ? used : 0;
    }

    /// What was heard on the host this frame, for the partner (before the
    /// host's own mixer empties the queue): what they are near enough to hear.
    inline void coopHearHost(CoopSender &s, const SoundQueue &heard, const PlayerState &partner)
    {
        for (int n = 0; n < heard.count; ++n)
        {
            const SoundEvent &sound = heard.events[n];
            if ((sound.flags & kSoundHere) && !(sound.flags & kSoundSentence))
                continue; // (the host's player's own: his steps, his guns' clicks)
            if (!(sound.flags & (kSoundHere | kSoundLoopOff)))
            {
                std::int64_t far = 0;
                for (int k = 0; k < 3; ++k)
                {
                    const std::int32_t d = fxToInt(partner.origin[k] - sound.pos[k]);
                    far += static_cast<std::int64_t>(d) * d;
                }
                if (far > static_cast<std::int64_t>(sound.radius) * sound.radius)
                    continue;
            }
            if (s.soundCount >= kCoopSounds)
                return;
            s.sounds[s.soundCount] = sound;
            s.soundTimes[s.soundCount] = 0;
            s.soundIds[s.soundCount++] = ++s.soundId;
        }
    }

    /// What came to be seen on the host this frame: what the partner is near
    /// enough to see, or, a beam, near either end of.
    inline void coopSeeHost(CoopSender &s, const ActorWorld &a, const PlayerState &partner)
    {
        for (int n = 0; n < kMaxEffects; ++n)
        {
            const Effect &effect = a.effects[n];
            const std::int16_t left = effect.kind == 0 ? std::int16_t(0) : effect.leftMs;
            const bool fresh = left > s.wasLeft[n];
            s.wasLeft[n] = left;
            if (!fresh || s.sightCount >= kCoopSights || effect.kind == kEffectEgon)
                continue;
            const auto near = [&](const fx *at)
            {
                for (int k = 0; k < 3; ++k)
                    if (detail::coopAbs(at[k] - partner.origin[k]) > fxFromInt(1500))
                        return false;
                return true;
            };
            if (!near(effect.a) && !near(effect.b))
                continue;
            s.sights[s.sightCount] = effect;
            s.sightTimes[s.sightCount] = 0;
            s.sightIds[s.sightCount++] = ++s.sightId;
        }
    }

    /// The partner takes the host's frame. One that others have overtaken is
    /// taken for what nothing since has said anew. False: nothing in it.
    inline bool coopPartnerRead(CoopReceiver &r, const std::uint8_t *bytes, int size)
    {
        detail::NetIn in{bytes, bytes + size};
        const auto frame = static_cast<std::uint16_t>(in.u16());
        in.u8();
        const int entries = static_cast<int>(in.u8());
        if (!in.ok)
            return false;
        const int ahead = static_cast<std::int16_t>(frame - r.heard);
        if (r.any && ahead <= 0)
        {
            const std::uint32_t bit = ahead == 0 || ahead < -32 ? 0 : 1u << (-ahead - 1);
            if (bit == 0 || (r.before & bit))
                return false; // (had already, or too old to say so)
            r.before |= bit;
        }
        else
        {
            r.before = !r.any || ahead > 32 ? 0 : static_cast<std::uint32_t>(((static_cast<std::uint64_t>(r.before) << 1) | 1) << (ahead - 1));
            r.heard = frame;
            r.any = true;
        }
        for (int n = 0; n < entries && in.ok; ++n)
        {
            const int t = static_cast<int>(in.u16());
            const auto has = static_cast<std::uint8_t>(in.u8());
            if (t >= kCoopThings)
                return false;
            const bool brush = t < kCoopBrushes;
            CoopShown passed; // (said anew since: read past)
            CoopShown &shown = ahead < 0 && static_cast<std::int16_t>(r.shown[t].sent - frame) > 0 ? passed : r.shown[t];
            shown.sent = frame;
            const std::uint32_t ms = detail::coopSince(r.now, shown.atMs, brush);
            for (int k = 0; k < 3; ++k)
            {
                shown.pos[k] = detail::coopCarried(shown.pos[k], shown.speed[k], ms);
                shown.angles[k] = detail::coopTurned(shown.angles[k], shown.turn[k], ms);
            }
            shown.atMs = r.now;
            for (int k = 0; (has & kCoopHasPos) && k < 3; ++k)
            {
                shown.pos[k] = brush ? detail::coopGet24(in) : static_cast<std::int16_t>(in.u16()) * 512;
                shown.speed[k] = 0;
            }
            for (int k = 0; (has & kCoopHasSpeed) && k < 3; ++k)
                shown.speed[k] = brush ? static_cast<std::int16_t>(in.u16()) : static_cast<std::int16_t>(static_cast<std::int8_t>(in.u8()) * 64);
            if ((has & kCoopHasAngles) && !brush)
                shown.angles[1] = static_cast<std::uint16_t>(in.u8() << 8);
            for (int k = 0; (has & kCoopHasAngles) && brush && k < 3; ++k)
            {
                shown.angles[k] = static_cast<std::uint16_t>(in.u16());
                shown.turn[k] = 0;
            }
            for (int k = 0; (has & kCoopHasTurn) && brush && k < 3; ++k)
                shown.turn[k] = static_cast<std::int16_t>(in.u16());
            for (int k = 0; (has & kCoopHasTurn) && !brush && k < 3; k += 2)
                shown.angles[k] = static_cast<std::uint16_t>(in.u8() << 8);
            shown.flags = static_cast<std::uint8_t>((shown.flags & (kCoopSolid | kCoopDead)) | kCoopKnown | kCoopWaiting |
                                                    ((has & kCoopIsThere) ? kCoopThere : 0));
            if (has & kCoopHasLook)
            {
                const auto look = static_cast<std::uint8_t>(in.u8());
                shown.look = brush ? look : static_cast<std::uint8_t>(look & 63);
                if (!brush)
                    shown.flags = static_cast<std::uint8_t>((shown.flags & ~(kCoopSolid | kCoopDead)) | ((look >> 5) & (kCoopSolid | kCoopDead)));
            }
            if (has & kCoopHasClip)
            {
                shown.clip = static_cast<std::uint8_t>(in.u8());
                shown.clipFrame = static_cast<std::uint16_t>(in.u16());
                shown.flags |= kCoopLost; // (here: a clip to begin)
            }
            if (has & kCoopHasKind)
            {
                CoopReceiver::Kind kind;
                kind.kind = static_cast<std::uint8_t>(in.u8());
                kind.model = static_cast<std::uint8_t>(in.u8());
                kind.item = static_cast<std::uint8_t>(in.u8());
                kind.more = static_cast<std::uint16_t>(in.u16());
                kind.fresh = true;
                if (!brush && &shown != &passed)
                    r.kinds[t - kCoopBrushes] = kind;
            }
        }
        const int sounds = in.at < in.end ? static_cast<int>(in.u8()) : 0;
        for (int n = 0; n < sounds && in.ok; ++n)
        {
            const auto id = static_cast<std::uint8_t>(in.u8());
            SoundEvent sound;
            const auto which = static_cast<std::uint16_t>(in.u16());
            sound.sound = static_cast<std::uint16_t>(which & 0x7FFF);
            sound.radius = static_cast<std::int16_t>((which & 0x8000) ? kRadiusLarge : kRadiusSmall);
            sound.flags = static_cast<std::uint8_t>(in.u8());
            sound.volume = static_cast<std::uint8_t>(in.u8());
            sound.pitch = static_cast<std::uint8_t>(in.u8());
            for (int k = 0; k < 3; ++k)
                sound.pos[k] = static_cast<std::int16_t>(in.u16()) * 1024;
            sound.tag = static_cast<std::uint16_t>(in.u16());
            const auto far = static_cast<std::uint8_t>(id + 128);
            r.soundsHad[far >> 5] &= ~(1u << (far & 31)); // (long gone: its number's next)
            if ((r.soundsHad[id >> 5] >> (id & 31)) & 1)
                continue;
            r.soundsHad[id >> 5] |= 1u << (id & 31);
            if (in.ok && r.soundCount < kCoopSounds)
                r.sounds[r.soundCount++] = sound;
        }
        const int sights = in.at < in.end ? static_cast<int>(in.u8()) : 0;
        for (int n = 0; n < sights && in.ok; ++n)
        {
            const auto id = static_cast<std::uint8_t>(in.u8());
            Effect effect;
            effect.kind = static_cast<std::uint8_t>(in.u8());
            for (int k = 0; k < 3; ++k)
                effect.a[k] = static_cast<std::int16_t>(in.u16()) * 512;
            for (int k = 0; k < 3; ++k)
                effect.b[k] = static_cast<std::int16_t>(in.u16()) * 512;
            effect.size = static_cast<std::int16_t>(in.u16());
            effect.wholeMs = effect.leftMs = static_cast<std::int16_t>(in.u16());
            effect.sprite = static_cast<std::uint16_t>(in.u16());
            effect.colour = static_cast<std::uint16_t>(in.u16());
            const auto far = static_cast<std::uint8_t>(id + 128);
            r.sightsHad[far >> 5] &= ~(1u << (far & 31));
            if ((r.sightsHad[id >> 5] >> (id & 31)) & 1)
                continue;
            r.sightsHad[id >> 5] |= 1u << (id & 31);
            if (in.ok && r.sightCount < kCoopSights)
                r.sights[r.sightCount++] = effect;
        }
        return in.ok;
    }

    /// The partner's console, a frame on: everything where the host has said,
    /// carried on as it was going; this console's player carried by what they
    /// stand on, and out of the way of what comes at them.
    /// (`guest`: whose shots are whose is noted there; null in a test that
    /// has no shots of its own.)
    inline void coopPartnerShow(CoopReceiver &r, LogicWorld &w, PlayerState &player, int ms, CoopGuest *guest = nullptr)
    {
        r.now += static_cast<std::uint32_t>(ms);
        for (int n = 0; w.heard != nullptr && n < r.soundCount; ++n)
        {
            const SoundEvent &sound = r.sounds[n];
            w.heard->add(sound.sound, (sound.flags & kSoundHere) ? nullptr : sound.pos, sound.volume, sound.radius, sound.flags,
                         sound.pitch, sound.tag);
        }
        r.soundCount = 0;
        for (int n = 0; n < r.sightCount; ++n)
        {
            Effect &effect = effectAdd(*w.actors, r.sights[n].kind, r.sights[n].a, r.sights[n].b, r.sights[n].size, r.sights[n].leftMs);
            effect.sprite = r.sights[n].sprite;
            effect.colour = r.sights[n].colour;
        }
        r.sightCount = 0;
        for (int b = 0; b < w.brushCount && b < kCoopBrushes; ++b)
        {
            CoopShown &shown = r.shown[b];
            const bool going = shown.speed[0] | shown.speed[1] | shown.speed[2] | shown.turn[0] | shown.turn[1] | shown.turn[2];
            if (!going && !(shown.flags & kCoopWaiting))
                continue;
            shown.flags &= static_cast<std::uint8_t>(~kCoopWaiting);
            BrushState &brush = w.brushStates[b];
            brush.look = shown.look & 0x7F;
            brush.frame = shown.look >> 7;
            const bool active = (shown.flags & kCoopThere) != 0;
            const std::uint32_t since = detail::coopSince(r.now, shown.atMs, true);
            fx pos[3];
            std::uint16_t angles[3];
            bool same = brush.active == active;
            for (int k = 0; k < 3; ++k)
            {
                pos[k] = detail::coopCarried(shown.pos[k], shown.speed[k], since);
                angles[k] = detail::coopTurned(shown.angles[k], shown.turn[k], since);
                same = same && pos[k] == brush.pos[k] && angles[k] == brush.angles[k];
            }
            if (same)
                continue;
            brush.active = active;
            if (active && angles[0] == brush.angles[0] && angles[2] == brush.angles[2] && angles[0] == 0 && angles[2] == 0)
            {
                detail::carryBrush(w, player, b, pos, angles[1]);
                continue;
            }
            // (Tipped: whoever is on it or in its way goes round with it.)
            const bool rider = player.onGround && player.groundMover == static_cast<std::int16_t>(b);
            const std::uint16_t was[3] = {brush.angles[0], brush.angles[1], brush.angles[2]};
            const fx from[3] = {brush.pos[0], brush.pos[1], brush.pos[2]};
            logicPlaceBrushTurned(w, b, pos, angles);
            if (active && (rider || detail::playerInsideBrush(w, player, b)))
            {
                fx delta[3];
                detail::arcDelta(was, angles, from, player.origin, delta);
                for (int k = 0; k < 3; ++k)
                    delta[k] += pos[k] - from[k];
                detail::pushPlayer(w, player, b, delta);
            }
        }
        ActorWorld &a = *w.actors;
        for (int i = 0; i < a.count && i < kCoopActors; ++i)
        {
            CoopShown &shown = r.shown[kCoopBrushes + i];
            if (!(shown.flags & kCoopKnown))
                continue;
            ActorState &actor = a.states[i];
            const bool there = (shown.flags & kCoopThere) != 0;
            if (!there)
            {
                if (actor.active)
                {
                    actor.active = false;
                    actorPlaceBox(a, i);
                }
                continue;
            }
            const std::uint32_t since = detail::coopSince(r.now, shown.atMs, false);
            const bool came = !actor.active;
            if (CoopReceiver::Kind &kind = r.kinds[i]; kind.fresh)
            {
                // (Not what the map had there: a monster a maker has made,
                // what a dead one let fall.)
                kind.fresh = false;
                if (actor.kind != kind.kind || actor.model != kind.model || actor.item != kind.item)
                {
                    actor = ActorState();
                    actor.kind = kind.kind;
                    actor.model = kind.model;
                    actor.item = kind.item;
                }
                actor.light = static_cast<decltype(actor.light)>(kind.more);
            }
            actor.active = true;
            for (int k = 0; k < 3; ++k)
            {
                // (What it is put right by is spread over a few frames.)
                const fx to = detail::coopCarried(shown.pos[k], shown.speed[k], since);
                const fx off = to - actor.pos[k];
                actor.pos[k] = came || off > fxFromInt(64) || off < -fxFromInt(64) ? to : actor.pos[k] + (off * 3 + (off > 0 ? 3 : -3)) / 4;
                actor.velocity[k] = shown.speed[k] * (kFxOne / 8);
            }
            const auto turn = static_cast<std::int16_t>(shown.angles[1] - actor.yaw);
            actor.yaw = came ? shown.angles[1] : static_cast<std::uint16_t>(actor.yaw + turn / 2);
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Apache))
            {
                const auto pitch = static_cast<std::int16_t>(shown.angles[0] - actor.wantPitch);
                const auto roll = static_cast<std::int16_t>(shown.angles[2] - actor.wantYaw);
                actor.wantPitch = static_cast<std::uint16_t>(actor.wantPitch + (came ? pitch : pitch / 2));
                actor.wantYaw = static_cast<std::uint16_t>(actor.wantYaw + (came ? roll : roll / 2));
            }
            actor.skin = shown.look & 7;
            actor.body = (shown.look >> 3) & 7;
            actor.flags = static_cast<std::uint8_t>((actor.flags & ~kActorSolid) | ((shown.flags & kCoopSolid) ? kActorSolid : 0));
            actor.ai = (shown.flags & kCoopDead) ? kAiDead : 0;
            if (shown.flags & kCoopLost)
            {
                shown.flags &= static_cast<std::uint8_t>(~kCoopLost);
                actor.clip = shown.clip == 255 ? -1 : shown.clip;
                actor.frame = static_cast<std::uint32_t>(shown.clipFrame & 0x7FFF) << 8;
                actor.once = (shown.clipFrame & 0x8000) != 0;
                actor.finished = false;
            }
            actorAdvance(a, actor, ms);
            actorPlaceBox(a, i);
        }
        for (int i = 0; i < kMaxProjectiles; ++i)
        {
            const CoopShown &shown = r.shown[kCoopBrushes + kCoopActors + i];
            if (!(shown.flags & kCoopKnown))
                continue;
            // (In a place of its own: this player's are in others.)
            const bool there = (shown.flags & kCoopThere) != 0;
            for (int s = 0; there && r.slotOf[i] == 0 && s < kMaxProjectiles; ++s)
                if (!a.shots[s].active)
                    r.slotOf[i] = static_cast<std::int8_t>(s + 1);
            if (r.slotOf[i] == 0)
                continue;
            const int place = r.slotOf[i] - 1;
            Projectile &shot = a.shots[place];
            shot.active = there;
            if (guest != nullptr)
                guest->theirs = there ? guest->theirs | (1u << place) : guest->theirs & ~(1u << place);
            if (!there)
            {
                r.slotOf[i] = 0;
                continue;
            }
            shot.kind = r.kinds[kCoopActors + i].kind;
            shot.sprite = static_cast<std::uint16_t>(r.kinds[kCoopActors + i].model | r.kinds[kCoopActors + i].item << 8);
            const std::uint32_t since = detail::coopSince(r.now, shown.atMs, false);
            for (int k = 0; k < 3; ++k)
            {
                shot.pos[k] = detail::coopCarried(shown.pos[k], shown.speed[k], since);
                shot.velocity[k] = shown.speed[k] * (kFxOne / 8);
            }
        }
    }
} // namespace hldata

#endif
