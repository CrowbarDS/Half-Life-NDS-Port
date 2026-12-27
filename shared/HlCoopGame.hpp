#pragma once

// Decay's missions between two consoles: what a match's frames and events
// (HlNet.hpp, HlNetGame.hpp) carry of a map that is alive.
//
// The host's console runs the map: its logic, its monsters, everything in
// flight. It has the partner in it as a second player (HlCoop.hpp), made
// from where their console says they are. The partner's console runs only
// its own player -- how they move, what they shoot, the places that hurt
// or push them -- and shows the rest as the host says it is
// (HlCoopSync.hpp: a block at the end of each frame).
//
// What must not be lost goes as events, which come once each and in order:
// what the partner was hurt by (host to partner: their armour and their
// health are their own console's), what they struck and used (partner to
// host), and how the map's records stand, for those that show or matter
// there.
//
// Included by HlNetGame.hpp, at its end.

#include "HlGameBuild.hpp"
#if HLDS_WITH(DECAY)

#include <cstring>

#include "HlCoopSync.hpp"
#include "HlMission.hpp"
#include "HlNetGame.hpp"

namespace hldata
{
    /// Of a host's frame, for the block: what is left with every player's
    /// place in it and three events.
    inline constexpr int kCoopBlockBytes = 480;
    /// The partner's block: what it has had of the host's, how it is, and
    /// what its player has their hands on.
    inline constexpr int kCoopReplyBytes = 17;
    static_assert(kNetHostFixedBytes + 3 * kNetEventBytes + kCoopBlockBytes + 2 <= kNetCmdBytes, "a host's frame too long for the block");

    /// What CoopScreen says: a message of the map's (v[0]); a fade (v[0] ms
    /// into it, v[1] of how long, v[2] held for, v[3] how dark | 256 from
    /// it, v[4] its colour); a shake (v[0] how far, 16ths of a unit, v[1] ms); a
    /// camera (v[0] its record, -1 none); held where they stand (v[0]);
    /// the mission over (v[0] ms until what comes next, v[1] 1 won, 2 it
    /// stays here); all they carry taken; the mission won, and what one of
    /// the two did in it (v[0] which | the end's record + 1, twice; v[1] the
    /// damage they took, v[2] their kills, v[3] shots, v[4] hits); a track of
    /// the music (v[0]).
    inline constexpr std::uint8_t kCoopScreenSay = 0, kCoopScreenFade = 1, kCoopScreenShake = 2, kCoopScreenCamera = 3,
                                  kCoopScreenHeld = 4, kCoopScreenEnd = 5, kCoopScreenStrip = 6, kCoopScreenDid = 7,
                                  kCoopScreenMusic = 8;

    inline constexpr std::uint8_t kCoopRecordDead = 1, kCoopRecordRunning = 2, kCoopRecordBits = 4, kCoopRecordFull = 8;

    /// A mission stands still while its two do not hear each other: neither
    /// console runs a step of it, so that both are where they were when they
    /// do again. Each says in its frames when it has not heard the other for
    /// a while (`deaf`), as only one way of the link may be down.
    struct CoopHold
    {
        static constexpr int kQuietMs = 500;
        static constexpr int kPassMs = 100; ///< the most a pass counts for: one held up by the card heard nobody either
        std::int32_t quietMs = 0; ///< since the other was last heard, in this mission
        bool heard = false;       ///< ... since the last step
        bool deaf = false;        ///< this console does not hear the other
        bool theirs = false;      ///< the other said it does not hear this one
        bool waiting = false;     ///< (the host's) the partner's link is gone: until they are back in the map, as it stands
    };
    /// In a frame's last word, the block's length: its sender is deaf.
    inline constexpr std::uint16_t kCoopDeaf = 0x8000;

    /// When the host makes a checkpoint: at a quiet moment -- both well on
    /// their feet, nobody after either, nothing in the air, no script with a
    /// hold on them -- that has lasted; the first as the mission begins, then
    /// some minutes on, if they have got anywhere.
    struct CoopCalm
    {
        static constexpr int kCalmMs = 3000, kApartMs = 3 * 60 * 1000;
        static constexpr int kFar = 512;
        std::int32_t calmMs = 0;  ///< how long it has been quiet
        std::int32_t sinceMs = 0; ///< ... and since the last one
        bool any = false;         ///< there is one, of this mission
        std::int16_t health[2] = {0, 0};
        fx at[2][3] = {};         ///< where the two were then
    };

    /// The mission won, on both consoles: what each of the two did, and how
    /// good that was. It stands still while it is looked at.
    struct CoopResult
    {
        bool on = false;     ///< both players' are here
        bool graded = false; ///< the map has marks for them
        std::uint8_t had = 0; ///< (the partner's) a bit for each player's that has come
        std::uint16_t kills[2] = {0, 0};
        MissionTally did[2];
        MissionGrades grades[2];
    };

    /// A mission played by one (HlCoopSolo.hpp): what CoopGame has not of the
    /// woman the player is not, whose own console would keep it.
    struct CoopSolo
    {
        static constexpr int kRestMs = 60; ///< how often one who stands still is moved
        Arsenal arsenal;
        WeaponState weapon;
        MissionTally tally;              ///< what she has done
        bool lampOn = false;
        std::int32_t lampCharge = 100000;
        std::int32_t owedMs = 0;         ///< of the time gone by, what she has not been moved for
        std::int32_t hurtWaitMs = 0;     ///< until a place that hurts next hurts her
        std::int32_t painMs = 0;         ///< until she is next heard to be hurt
        std::int32_t deadMs = 0;
        // Defending herself (detail::soloFight).
        std::int16_t foe = -1;           ///< the actor she fires at, or -1
        std::int32_t lookMs = 0;         ///< until she next looks about
        std::int32_t reactMs = 0;        ///< until she fires at one she has just seen
        std::uint32_t shotSeed = 0;
        std::uint8_t spawns = 0;         ///< goes up when she is somewhere else at once
        bool resumes = false;            ///< she comes in as `head` has her
        MissionHead head;
    };

    /// One console's account of a mission.
    struct CoopGame
    {
        CoopSolo *solo = nullptr; ///< (its owner's to keep) played by one; null: by two
        CoopCalm calm;
        CoopHold hold;
        CoopMinds minds;
        CoopSender sender;
        CoopReceiver receiver;
        CoopGuest guest;
        CoopHurts hurts;
        PlayerState partner; ///< (the host's) the other player
        MissionTally own;    ///< what this console's player has done
        CoopResult result;
        std::uint16_t yaw = 0;  ///< ... where they look
        std::int16_t pitch = 0;
        /// What they carry: as their console told it; there, as it was last
        /// told. A bit for each group of it that is.
        CoopCarry carry;
        std::uint8_t carryHas = 0;
        std::uint8_t carryNext = 0, carryWait = 0; ///< (the partner's) the next group looked at, and in how many frames
        bool lampOn = false;                       ///< (the partner's own lamp, as whoever runs it says)
        std::int32_t lampCharge = 0;
        bool here = false;   ///< ... is in the map
        fx given[3] = {0, 0, 0}; ///< ... the speed they were given to begin the frame with
        /// What the partner has been told of, and may not have taken yet.
        struct Told
        {
            std::uint8_t number = 0;
            std::int16_t health = 0, armor = 0;
        };
        static constexpr int kMostTold = 32;
        Told told[kMostTold];
        int toldCount = 0;
        std::uint8_t number = 0; ///< of the last blow told; (the partner's) taken
        /// As the partner last said.
        std::int16_t health = 0;
        std::uint8_t armor = 0, taken = 0;
        bool said = false;
        /// What the partner walks into (a brush; what is pushed so is the
        /// host's to move), or holds USE on (`held`: a record, a box they
        /// pull or a wheel they turn), -1 nothing; and how fast they go, in
        /// quarter units a second. Good for as long as it is fresh.
        struct Hands
        {
            std::int16_t on = -1;
            bool held = false;
            std::int16_t speed[2] = {0, 0};
            std::int32_t freshMs = 0;
        };
        static constexpr int kHandsMs = 150;
        static constexpr std::uint16_t kHeld = 0x4000, kNoHands = 0xFFFF;
        Hands hands;
        /// The host's screen as the partner's was last told of it.
        struct Screen
        {
            bool fading = false, held = false, ending = false;
            std::int32_t fadeMs = 0, fade[4] = {};
            std::int16_t camera = -1;
        };
        Screen screen;
        std::uint8_t block[kCoopBlockBytes];
        int blockSize = 0;
        /// How each record was last said to be; and where the next look
        /// over them begins.
        static constexpr int kMostRecords = 2048;
        std::uint8_t recordSaid[kMostRecords];
        std::uint16_t bitsSaid[kMostRecords];
        int recordNext = 0;
        std::uint32_t blocks = 0, tooLate = 0; ///< (for a test, and the profiler)
    };

    namespace detail
    {
        /// Whether what a record says in its `bits` matters on the partner's
        /// console.
        inline bool coopBitsTold(std::uint8_t kind)
        {
            switch (static_cast<LogicKind>(kind))
            {
            case LogicKind::Light:
            case LogicKind::MultiSource:
            case LogicKind::LaserMirror:
            case LogicKind::HealthCharger:
            case LogicKind::SuitCharger: return true;
            default: return false;
            }
        }
        /// Whether a record is looked at there at all: what shows, hurts or
        /// pushes, breaks, gives. (Not what only fires: a map's managers
        /// start and stop all the time.)
        inline bool coopRecordTold(std::uint8_t kind)
        {
            switch (static_cast<LogicKind>(kind))
            {
            case LogicKind::Sprite:
            case LogicKind::Beam:
            case LogicKind::MirroredLaser:
            case LogicKind::SpriteTrain:
            case LogicKind::LaserColour:
            case LogicKind::SlaveCollar:
            case LogicKind::EmitterTarget:
            case LogicKind::Breakable:
            case LogicKind::Pushable:
            case LogicKind::Conveyor:
            case LogicKind::TriggerHurt:
            case LogicKind::TriggerPush:
            case LogicKind::TriggerTeleport:
            case LogicKind::TriggerGravity:
            case LogicKind::Friction: return true;
            default: return coopBitsTold(kind);
            }
        }
        inline std::uint8_t coopRecordOf(const LogicState &state)
        {
            return static_cast<std::uint8_t>((state.dead ? kCoopRecordDead : 0) | (state.running ? kCoopRecordRunning : 0) |
                                             (state.bits & 1 ? kCoopRecordBits : 0));
        }
        inline bool coopCharger(std::uint8_t kind)
        {
            return kind == static_cast<std::uint8_t>(LogicKind::HealthCharger) || kind == static_cast<std::uint8_t>(LogicKind::SuitCharger);
        }

        /// How the records stand, those that have changed since they were
        /// last said: a quarter of them a frame, four at most.
        /// (`own`: the partner's, which has only what its player took out of
        /// a charger to say.)
        inline void coopRecordsSay(NetMatch &match, CoopGame &coop, const LogicWorld &w, bool own)
        {
            const int records = w.recordCount < CoopGame::kMostRecords ? w.recordCount : CoopGame::kMostRecords;
            NetEvent event = netEvent(NetEventType::CoopRecord);
            int put = 0;
            for (int n = (records + 3) / 4; n > 0 && put < 4; --n)
            {
                if (coop.recordNext >= records)
                    coop.recordNext = 0;
                const int i = coop.recordNext++;
                const std::uint8_t kind = w.records[i].kind;
                if (own ? !coopCharger(kind) : !coopRecordTold(kind))
                    continue;
                const LogicState &state = w.states[i];
                const std::uint8_t is = coopRecordOf(state);
                const auto bits = static_cast<std::uint16_t>(coopBitsTold(kind) ? state.bits : 0);
                if (is == coop.recordSaid[i] && bits == coop.bitsSaid[i])
                    continue;
                coop.recordSaid[i] = is;
                coop.bitsSaid[i] = bits;
                const int at = (put & 1) * 3;
                event.v[at] = static_cast<std::int16_t>(i);
                event.v[at + 1] = is;
                event.v[at + 2] = static_cast<std::int16_t>(bits);
                if ((++put & 1) == 0)
                    netSay(match, event);
            }
            if (put & 1)
            {
                event.v[3] = -1;
                netSay(match, event);
            }
        }

        inline void coopRecordTake(CoopGame &coop, LogicWorld &w, int i, int is, std::uint16_t bits, bool host)
        {
            if (i < 0 || i >= w.recordCount || i >= CoopGame::kMostRecords)
                return;
            const std::uint8_t kind = w.records[i].kind;
            LogicState &state = w.states[i];
            if (coopCharger(kind))
            {
                // (Both take out of it: the emptier it is, the later.)
                if (bits > static_cast<std::uint16_t>(state.bits))
                    state.bits = bits;
                if (!host)
                    coop.bitsSaid[i] = static_cast<std::uint16_t>(state.bits);
                else // (seen here too: HlDecayUnits.hpp)
                    state.travel[1] = (is & kCoopRecordRunning) ? decay::units::kPartnerUseMs : 0;
                return;
            }
            if (host || !coopRecordTold(kind))
                return;
            const bool dead = (is & kCoopRecordDead) != 0;
            // (Broken there: its pieces, here.)
            if (dead && !state.dead && isBreakable(w.records[i]) && w.brokeCount < 4)
                w.broke[w.brokeCount++] = static_cast<std::uint16_t>(i);
            state.dead = dead;
            state.running = (is & kCoopRecordRunning) != 0;
            if (coopBitsTold(kind))
                state.bits = bits;
        }

        /// The partner's console: a blow the host says they took.
        inline void coopHurtTake(CoopGame &coop, PlayerState &player, const NetEvent &event)
        {
            ++coop.number;
            const fx from[3] = {event.v[1] * 1024, event.v[2] * 1024, event.v[3] * 1024};
            playerTakeDamage(player, event.v[0],
                             static_cast<std::uint16_t>(event.v[4]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[5])) << 16,
                             event.a != 0 ? from : nullptr);
        }
    } // namespace detail

    namespace detail
    {
        inline void coopScreenTake(LogicWorld &w, PlayerState &player, const NetEvent &event);

        /// Both players' counts are here: their grades, by the marks of the
        /// end `end` (a record; -1: it has none).
        inline void coopResultMade(CoopResult &result, const LogicWorld &w, int end)
        {
            MissionMarks marks;
            result.graded = decay::missionMarks(w, end, marks);
            for (int p = 0; result.graded && p < 2; ++p)
                result.grades[p] = missionGrade(marks, result.did[p], result.kills[p]);
            result.on = true;
        }
        inline void coopResultTake(CoopResult &result, const LogicWorld &w, const NetEvent &event)
        {
            const int p = event.v[0] & 1;
            const auto word = [](std::int16_t v) { return static_cast<std::uint16_t>(v < 0 ? 0 : v); };
            result.did[p] = MissionTally{word(event.v[1]), word(event.v[3]), word(event.v[4])};
            result.kills[p] = word(event.v[2]);
            result.had = static_cast<std::uint8_t>(result.had | 1u << p);
            if (result.had == 3 && !result.on)
                coopResultMade(result, w, (event.v[0] >> 1) - 1);
        }
    }

    /// The host: the mission is won. What the two did is told the partner,
    /// and both stand still from here.
    inline void coopWon(NetMatch &match, const LogicWorld &w)
    {
        CoopGame &coop = *match.coop;
        CoopResult &result = coop.result;
        const int end = w.missionEndMs >= 0 && w.missionWon ? w.coop.value.endBy : -1;
        result = CoopResult();
        result.did[0] = coop.own;
        result.did[1] = coop.solo != nullptr ? coop.solo->tally : coopCarryTally(coop.carry);
        for (int p = 0; p < 2; ++p)
        {
            result.kills[p] = w.coop.value.kills[p] > 0x7FFF ? std::uint16_t(0x7FFF) : w.coop.value.kills[p];
            netSay(match, netEvent(NetEventType::CoopScreen, kCoopScreenDid, static_cast<std::int16_t>(p | (end + 1) << 1),
                                   static_cast<std::int16_t>(result.did[p].damage), static_cast<std::int16_t>(result.kills[p]),
                                   static_cast<std::int16_t>(result.did[p].shots), static_cast<std::int16_t>(result.did[p].hits)));
        }
        detail::coopResultMade(result, w, end);
    }

    /// The events that are Decay's alone. True: it was one.
    inline bool coopApply(NetMatch &match, LogicWorld &w, PlayerState &player, const NetEvent &event)
    {
        CoopGame *coop = match.coop;
        const bool host = match.role == NetMatch::Role::Host;
        if (event.type == NetEventType::CoopKey || event.type == NetEventType::CoopKept || event.type == NetEventType::CoopOffer ||
            event.type == NetEventType::CoopSeat)
            return false; // (whoever runs the game's: who may come in)
        if (coop == nullptr || !match.playing)
            return event.type >= NetEventType::CoopHurt;
        switch (event.type)
        {
        case NetEventType::CoopHurt:
            if (!host)
                detail::coopHurtTake(*coop, player, event);
            return true;
        case NetEventType::CoopKick:
            if (!host)
            {
                for (int k = 0; k < 3; ++k)
                {
                    player.velocity[k] += fxFromInt(event.v[k]);
                    if (w.actors->ai != nullptr)
                        w.actors->ai->punch[k] += event.v[3 + k] * (kFxOne / 8);
                }
                if (player.velocity[2] > 0 && event.v[2] > 0)
                {
                    player.onGround = false;
                    player.groundMover = -1;
                }
            }
            return true;
        case NetEventType::CoopStruck:
            if (host && coop->here && event.v[0] >= 0 && event.v[0] < w.actors->count && event.v[1] > 0)
            {
                coopTurn(w, 1);
                monsterHurt(w, event.v[0], event.v[1], (event.a & 0x80) != 0, event.a & 0x7F,
                            static_cast<std::uint16_t>(event.v[2]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[3])) << 16);
                coopTurn(w, 0);
            }
            return true;
        case NetEventType::CoopPerson:
            if (host && coop->here && event.v[0] >= 0 && event.v[0] < w.actors->count && w.actors->states[event.v[0]].active)
            {
                coopMind(*w.actors, event.v[0], 1);
                coopTurn(w, 1);
                personUsed(w, coop->partner, event.v[0]);
                coopTurn(w, 0);
            }
            return true;
        case NetEventType::CoopScreen:
            if (!host && event.a == kCoopScreenDid)
                detail::coopResultTake(coop->result, w, event);
            else if (!host)
                detail::coopScreenTake(w, player, event);
            return true;
        case NetEventType::CoopCarry:
            if (host && event.a < CoopCarry::kGroups)
            {
                std::memcpy(coop->carry.words + event.a * CoopCarry::kGroup, event.v, sizeof(std::int16_t) * CoopCarry::kGroup);
                coop->carryHas = static_cast<std::uint8_t>(coop->carryHas | 1u << event.a);
            }
            return true;
        case NetEventType::CoopRecord:
            for (int n = 0; n < 6; n += 3)
                detail::coopRecordTake(*coop, w, event.v[n], event.v[n + 1], static_cast<std::uint16_t>(event.v[n + 2]), host);
            return true;
        default:
            return false;
        }
    }

    /// The end the map has for the death of player `who` (0, 1): its record,
    /// or -1 -- there they come back, as in a match.
    inline int coopLostBy(const LogicWorld &w, int who)
    {
        const bool first = (who == 0) != w.coop.value.swapped;
        for (int i = 0; i < w.recordCount; ++i)
        {
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::MissionEnd) &&
                (w.records[i].extra[2] & (first ? kMissionFirstDead : kMissionSecondDead)) != 0)
                return i;
        }
        return -1;
    }

    /// The host: one of the two has died, and the mission with them.
    inline void coopDied(NetMatch &match, LogicWorld &w, PlayerState &player, int who)
    {
        const int end = match.role == NetMatch::Role::Host ? coopLostBy(w, who) : -1;
        if (end >= 0)
            logicUse(w, player, end, -1, kUseOn, 0);
    }

    /// The map is loaded, and nothing in it has moved yet.
    inline void coopStart(NetMatch &match, LogicWorld &w)
    {
        CoopGame &coop = *match.coop;
        const bool host = match.role == NetMatch::Role::Host;
        coop.guest = CoopGuest();
        coop.hurts = CoopHurts();
        coop.partner = PlayerState();
        coop.own = MissionTally();
        coop.result = CoopResult();
        w.coop.value.kills[0] = w.coop.value.kills[1] = 0;
        coop.carry = CoopCarry();
        coop.carryHas = coop.carryNext = coop.carryWait = 0;
        coop.hands = CoopGame::Hands();
        coop.screen = CoopGame::Screen();
        w.coop.value.shownCount = 0;
        w.coop.value.stripped = w.coop.value.shaken = false;
        w.coop.value.music = -1;
        w.coop.value.camera = -1;
        w.coop.value.partner = nullptr;
        w.coop.value.two = true;
        w.coop.value.solo = coop.solo != nullptr;
        w.coop.value.swapped = match.rules.has(kRuleSwapped);
        slavePlayers = false;
        for (int i = 0; i < w.recordCount; ++i)
            slavePlayers = slavePlayers || (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::PlayerEquip) && w.records[i].extra[2] != 0);
        logicSetFrozen(w, false); // (the last mission's end held them)
        coop.hold = CoopHold();
        coop.calm = CoopCalm();
        coop.here = coop.said = false;
        coop.toldCount = coop.blockSize = coop.recordNext = 0;
        coop.number = coop.taken = 0;
        coop.blocks = coop.tooLate = 0;
        for (int i = 0; i < w.recordCount && i < CoopGame::kMostRecords; ++i)
        {
            coop.recordSaid[i] = detail::coopRecordOf(w.states[i]);
            coop.bitsSaid[i] = static_cast<std::uint16_t>(detail::coopBitsTold(w.records[i].kind) ? w.states[i].bits : 0);
        }
        coop.receiver.now = 0;
        coop.receiver.heard = 0;
        coop.receiver.before = 0;
        coop.receiver.soundCount = coop.receiver.sightCount = 0;
        coop.receiver.any = false;
        for (CoopReceiver::Kind &kind : coop.receiver.kinds)
            kind = CoopReceiver::Kind();
        for (std::int8_t &slot : coop.receiver.slotOf)
            slot = 0;
        for (int n = 0; n < 8; ++n)
            coop.receiver.soundsHad[n] = coop.receiver.sightsHad[n] = 0;
        coopShownBegin(coop.receiver, w);
        w.coop.value.guest = !host;
        w.sharing = !host; // (what is struck is told the host; and the host tells nobody)
        w.actors->shared = !host;
        if (w.actors->ai != nullptr)
        {
            w.actors->ai->coop = nullptr;
            w.actors->ai->guest = host ? nullptr : &coop.guest;
        }
    }

    /// The partner, their link lost, has the mission back as it stands (its
    /// map laid by the host's own state: HlMission.hpp) and is where they
    /// were: nobody comes in anew, and it stands still until the host is heard
    /// to go on.
    inline void coopTakeUp(NetMatch &match, LogicWorld &w, PlayerState &player)
    {
        // (The host's map has a body for this player: here they have none.)
        if (match.firstActor >= 0)
        {
            w.actors->states[match.firstActor + match.me].active = false;
            actorPlaceBox(*w.actors, match.firstActor + match.me);
        }
        ++match.spawns;
        match.wasAlive = player.health > 0;
        match.deadMs = 0;
        match.blamed = kNetPlayers;
        match.blameMs = 0;
        match.respawned = false;
        match.coop->hold.theirs = match.coop->solo == nullptr;
    }

    /// Whether it is quiet around the two just now (CoopCalm).
    inline bool coopQuiet(const NetMatch &match, const LogicWorld &w, const PlayerState &player)
    {
        const CoopGame &coop = *match.coop;
        if (!coop.here || coop.toldCount != 0 || coop.carryHas != (1u << CoopCarry::kGroups) - 1u || w.missionEndMs >= 0 ||
            w.camera >= 0 || coop.screen.camera >= 0 || w.fading || w.shakeMs > 0 ||
            (w.globals != nullptr && w.globals->get(kGlobalPlayerFrozen) == kGlobalOn))
            return false;
        for (const PlayerState *one : {&player, &coop.partner})
        {
            if (one->health <= 0 || !one->onGround || one->onLadder || one->waterLevel > 1)
                return false;
        }
        const ActorWorld &a = *w.actors;
        for (const Projectile &shot : a.shots)
        {
            if (shot.active && shot.kind != kShotGib && shot.kind != kShotBolt && shot.kind != kShotSatchel && shot.kind != kShotMine)
                return false;
        }
        for (int i = 0; i < a.count; ++i)
        {
            const ActorState &actor = a.states[i];
            if (!actor.active || actor.ai >= kAiDying)
                continue;
            if (isTurret(actor.kind) && actor.ai != kAiIdle)
                return false;
            const int slot = a.ai != nullptr && i < a.ai->actorCount ? a.ai->slotOf[i] : -1;
            if (slot < 0)
                continue;
            const int enemy = a.ai->monsters[slot].enemy;
            if (enemy == kAiPlayer || (enemy >= 0 && enemy >= match.firstActor && enemy < match.firstActor + 2))
                return false;
        }
        return true;
    }

    /// The host, each step of the mission: whether a checkpoint is to be made
    /// now (coopKept, once it is).
    inline bool coopKeepDue(NetMatch &match, const LogicWorld &w, const PlayerState &player, int ms)
    {
        CoopGame &coop = *match.coop;
        CoopCalm &calm = coop.calm;
        const std::int16_t health[2] = {static_cast<std::int16_t>(player.health), static_cast<std::int16_t>(coop.partner.health)};
        const bool hurt = health[0] < calm.health[0] || health[1] < calm.health[1];
        calm.health[0] = health[0], calm.health[1] = health[1];
        calm.sinceMs += ms;
        // (Not yet, whatever it is like: the monsters are not looked over.)
        if (calm.any && calm.sinceMs < CoopCalm::kApartMs - CoopCalm::kCalmMs)
            return false;
        if (hurt || !coopQuiet(match, w, player))
        {
            calm.calmMs = 0;
            return false;
        }
        calm.calmMs += ms;
        if (calm.calmMs < CoopCalm::kCalmMs)
            return false;
        if (!calm.any)
            return true;
        for (int p = 0; p < 2 && calm.sinceMs >= CoopCalm::kApartMs; ++p)
        {
            const fx *at = p == 0 ? player.origin : coop.partner.origin;
            for (int k = 0; k < 3; ++k)
            {
                const fx off = at[k] - calm.at[p][k];
                if (off > fxFromInt(CoopCalm::kFar) || off < -fxFromInt(CoopCalm::kFar))
                    return true;
            }
        }
        return false;
    }
    /// There is one, of the two as they are: it was made now, or gone back to.
    inline void coopKept(CoopGame &coop, const PlayerState &player)
    {
        coop.calm.any = true;
        coop.calm.calmMs = coop.calm.sinceMs = 0;
        for (int k = 0; k < 3; ++k)
        {
            coop.calm.at[0][k] = player.origin[k];
            coop.calm.at[1][k] = coop.partner.origin[k];
        }
    }

    /// The host: the partner is back in the map, which stands there as it
    /// does here: it goes on. (The monsters go on after whom they were: they
    /// did not see anyone leave.)
    inline void coopResume(NetMatch &match, LogicWorld &w)
    {
        CoopGame &coop = *match.coop;
        match.pose[1] = 0;
        const std::uint16_t frame = coop.sender.frame;
        coopSenderBegin(coop.sender, w);
        coop.sender.frame = frame;
        for (CoopShown &shown : coop.sender.shown)
            shown.flags = kCoopThere;
        for (int i = 0; i < w.recordCount && i < CoopGame::kMostRecords; ++i)
        {
            coop.recordSaid[i] = detail::coopRecordOf(w.states[i]);
            coop.bitsSaid[i] = static_cast<std::uint16_t>(detail::coopBitsTold(w.records[i].kind) ? w.states[i].bits : 0);
        }
        coop.screen = CoopGame::Screen();
        coop.hands = CoopGame::Hands();
        coop.hurts = CoopHurts();
        coop.toldCount = coop.blockSize = 0;
        coop.number = coop.taken = 0;
        coop.said = false;
        coop.carryHas = 0;
        coop.hold.waiting = false;
    }

    /// ... and what is kept of them for it, but the map's own state.
    inline MissionHead coopPartnerKept(const CoopGame &coop, const LogicWorld &w)
    {
        MissionHead head;
        head.host = coop.own;
        head.kills[0] = w.coop.value.kills[0], head.kills[1] = w.coop.value.kills[1];
        for (int k = 0; k < 3; ++k)
        {
            head.origin[k] = coop.partner.origin[k];
            head.velocity[k] = coop.partner.velocity[k];
        }
        head.ducked = coop.partner.ducked ? 1 : 0;
        head.health = static_cast<std::int16_t>(coop.partner.health);
        head.armor = coop.partner.inv.armor;
        head.yaw = coop.yaw;
        head.pitch = coop.pitch;
        head.carry = coop.solo != nullptr ? coopCarryOf(coop.partner, coop.solo->lampOn, coop.solo->lampCharge, coop.solo->tally) : coop.carry;
        head.carried = static_cast<std::uint8_t>((coop.carryHas == (1u << CoopCarry::kGroups) - 1u ? kMissionCarried : 0) |
                                                 (w.coop.value.swapped ? kMissionSwapped : 0));
        return head;
    }

    /// ... and what the two had done by then, in a mission gone on with
    /// from it (coopStart has been).
    inline void coopDoneBefore(NetMatch &match, LogicWorld &w, const MissionHead &head)
    {
        match.coop->own = match.role == NetMatch::Role::Host ? head.host : coopCarryTally(head.carry);
        if (match.role != NetMatch::Role::Host)
            return;
        match.coop->carry = head.carry;
        for (int p = 0; p < 2; ++p)
            w.coop.value.kills[p] = head.kills[p];
    }

    namespace detail
    {
        /// The host: the partner has come into the map: a second player from
        /// here on, whose console knows nothing of how things stand.
        inline void coopCome(NetMatch &match, CoopGame &coop, LogicWorld &w, PlayerState &player)
        {
            coopBegin(w, coop.minds, player, coop.partner, match.firstActor, match.model);
            match.pose[1] = 0; // (their body is a new one: how it stands is begun again)
            const std::uint16_t frame = coop.sender.frame;
            coopSenderBegin(coop.sender, w);
            coop.sender.frame = frame;
            for (CoopShown &shown : coop.sender.shown)
                shown.flags = kCoopThere;
            coop.toldCount = 0;
            coop.here = true;
        }
        inline void coopGo(CoopGame &coop, LogicWorld &w)
        {
            for (int i = 0; i < w.actors->count; ++i)
                coopMind(*w.actors, i, 0);
            w.actors->ai->coop = nullptr;
            w.coop.value.partner = nullptr;
            coop.here = coop.said = false;
            coop.blockSize = 0;
        }

        /// What the monsters did to the partner this frame, told them.
        inline void coopTellHurts(NetMatch &match, CoopGame &coop)
        {
            for (int n = 0; n < coop.hurts.count; ++n)
            {
                const CoopHurts::Hurt &hurt = coop.hurts.hurts[n];
                NetEvent event = netEvent(NetEventType::CoopHurt, hurt.placed ? 1 : 0, hurt.amount > 30000 ? 30000 : hurt.amount);
                for (int k = 0; k < 3; ++k)
                    event.v[1 + k] = static_cast<std::int16_t>(hurt.from[k] >> 10);
                event.v[4] = static_cast<std::int16_t>(hurt.type & 0xFFFF);
                event.v[5] = static_cast<std::int16_t>(hurt.type >> 16);
                netSay(match, event);
                ++coop.number;
                if (coop.toldCount < CoopGame::kMostTold)
                    coop.told[coop.toldCount++] = CoopGame::Told{coop.number, hurt.health, hurt.armor};
            }
            int kick[3], view[3];
            bool any = false;
            for (int k = 0; k < 3; ++k)
            {
                kick[k] = fxToInt(coop.partner.velocity[k] - coop.given[k] - coop.hurts.pushed[k]);
                view[k] = coop.minds.punch[1][k] / (kFxOne / 8);
                coop.minds.punch[1][k] = 0;
                any = any || kick[k] > 1 || kick[k] < -1 || view[k] != 0;
            }
            if (any)
            {
                NetEvent event = netEvent(NetEventType::CoopKick);
                for (int k = 0; k < 3; ++k)
                {
                    event.v[k] = static_cast<std::int16_t>(kick[k]);
                    event.v[3 + k] = static_cast<std::int16_t>(view[k]);
                }
                netSay(match, event);
            }
            coop.hurts.count = 0;
            for (fx &pushed : coop.hurts.pushed)
                pushed = 0;
        }

        /// What the map does to everyone's screen and hands, and to the
        /// partner's own, told them as it begins.
        inline void coopTellScreen(NetMatch &match, CoopGame &coop, LogicWorld &w)
        {
            CoopGame::Screen &was = coop.screen;
            LogicWorld::Coop &own = w.coop.value;
            const auto say = [&](std::uint8_t what, std::int32_t v0 = 0, std::int32_t v1 = 0, std::int32_t v2 = 0, std::int32_t v3 = 0,
                                 std::int32_t v4 = 0)
            {
                const auto fits = [](std::int32_t v) { return static_cast<int>(v > 32767 ? 32767 : v < -32768 ? -32768 : v); };
                netSay(match, netEvent(NetEventType::CoopScreen, what, fits(v0), fits(v1), fits(v2), fits(v3), static_cast<std::int16_t>(v4)));
            };
            for (int n = 0; n < own.shownCount; ++n)
                say(kCoopScreenSay, own.shown[n]);
            own.shownCount = 0;
            // (A fade goes on by itself there: a new one, or this one begun
            // again. By what it is, and not its clock alone: one that holds
            // the dark first counts up to 0, where the next one begins.)
            const std::int32_t fade[4] = {w.fadeWholeMs, w.fadeHoldMs, w.fadeDark | (w.fadeFrom ? 256 : 0), w.fadeColour};
            // (One the host's player has from their displacer is theirs alone.)
            const bool theirs = w.fadeFrom && w.fadeWholeMs == decay::kOwnFadeMs;
            if (w.fading && !theirs && (!was.fading || w.fadeMs < was.fadeMs || std::memcmp(fade, was.fade, sizeof(fade)) != 0))
                say(kCoopScreenFade, w.fadeMs, w.fadeWholeMs, w.fadeHoldMs, w.fadeDark | (w.fadeFrom ? 256 : 0), w.fadeColour);
            was.fading = w.fading;
            was.fadeMs = w.fadeMs;
            std::memcpy(was.fade, fade, sizeof(fade));
            if (own.shaken)
                say(kCoopScreenShake, w.shakeAmplitude / (kFxOne / 16), w.shakeMs);
            own.shaken = false;
            if (own.camera != was.camera)
                say(kCoopScreenCamera, own.camera >= 0 ? own.camera : was.camera, own.camera >= 0);
            was.camera = own.camera;
            const bool held = logicFrozen(w);
            if (held != was.held)
                say(kCoopScreenHeld, held);
            was.held = held;
            const bool ending = w.missionEndMs >= 0;
            if (ending && !was.ending)
                say(kCoopScreenEnd, w.missionEndMs, (w.missionWon ? 1 : 0) | (w.missionStays ? 2 : 0));
            was.ending = ending;
            if (own.stripped)
                say(kCoopScreenStrip);
            own.stripped = false;
            if (own.music >= 0)
                say(kCoopScreenMusic, own.music);
            own.music = -1;
        }

        /// ... and there.
        inline void coopScreenTake(LogicWorld &w, PlayerState &player, const NetEvent &event)
        {
            switch (event.a)
            {
            case kCoopScreenSay:
                if (w.shownCount == 4)
                    --w.shownCount;
                w.shown[w.shownCount++] = static_cast<std::uint16_t>(event.v[0]);
                break;
            case kCoopScreenFade:
                w.fadeFrom = (event.v[3] & 256) != 0;
                w.fadeMs = event.v[0];
                w.fadeWholeMs = event.v[1];
                w.fadeHoldMs = event.v[2];
                w.fadeDark = static_cast<std::uint8_t>(event.v[3] & 255);
                w.fadeColour = static_cast<std::uint16_t>(event.v[4]);
                w.fadeLevel = w.fadeFrom ? w.fadeDark : 0;
                w.fading = true;
                break;
            case kCoopScreenShake:
                shakeStart(w, event.v[0] * (kFxOne / 16), event.v[1]);
                break;
            case kCoopScreenCamera:
                if (event.v[0] >= 0 && event.v[0] < w.recordCount && w.records[event.v[0]].kind == static_cast<std::uint8_t>(LogicKind::Camera))
                    cameraUse(w, player, event.v[0], event.v[1] != 0 ? kUseOn : kUseOff);
                break;
            case kCoopScreenHeld:
                logicSetFrozen(w, event.v[0] != 0);
                break;
            case kCoopScreenEnd:
                w.missionEndMs = event.v[0];
                w.missionWon = (event.v[1] & 1) != 0;
                w.missionStays = (event.v[1] & 2) != 0;
                break;
            case kCoopScreenMusic:
                w.musicRequest = event.v[0];
                break;
            case kCoopScreenStrip:
                player.inv = Inventory{.have = static_cast<std::uint8_t>(player.inv.have & 1u), .armor = player.inv.armor};
                if (player.arsenal != nullptr)
                    *player.arsenal = Arsenal();
                break;
            default:
                break;
            }
        }

        /// The partner as their console last said, less what they have been
        /// hurt by since and it did not know of yet.
        inline void coopPartnerMake(NetMatch &match, CoopGame &coop, const LogicWorld &w)
        {
            const NetPlayer &heard = netPlayer(match, 1);
            PlayerState made = netGhost(match, w, 1);
            // (Those it had when it said so: done with.)
            int kept = 0;
            for (int n = 0; n < coop.toldCount; ++n)
                if (static_cast<std::int8_t>(coop.told[n].number - coop.taken) > 0)
                    coop.told[kept++] = coop.told[n];
            coop.toldCount = kept;
            int health = coop.said ? coop.health : heard.health, armor = coop.armor;
            for (int n = 0; n < kept; ++n)
            {
                health -= coop.told[n].health;
                armor -= coop.told[n].armor;
            }
            if (!(heard.flags & kNetAlive))
                health = 0;
            made.health = static_cast<std::int16_t>(health < 0 ? 0 : health);
            made.inv.armor = static_cast<std::int16_t>(armor < 0 ? 0 : armor);
            made.inv.current = heard.weapon;
            made.viewHeight = made.ducked ? kDuckViewHeight : kViewHeight;
            made.suit.silent = true;
            made.coop.value.hurts = &coop.hurts;
            // (Walking into it, by their own console's word: where they are
            // is a little old here, and what they push goes on ahead.)
            if (coop.hands.freshMs > 0 && coop.hands.on >= 0 && !coop.hands.held && made.health > 0)
            {
                made.touchedMover = coop.hands.on;
                for (int k = 0; k < 2; ++k)
                    made.touchVelocity[k] = coop.hands.speed[k] * (kFxOne / 4);
            }
            coop.partner = made;
            for (int k = 0; k < 3; ++k)
                coop.given[k] = made.velocity[k];
        }
    } // namespace detail

    /// Each frame, before what the other says is taken: what happened here
    /// that is theirs to know.
    inline void coopTell(NetMatch &match, LogicWorld &w, const PlayerState &player)
    {
        CoopGame &coop = *match.coop;
        if (coop.solo != nullptr)
            return;
        if (match.role == NetMatch::Role::Host)
        {
            if (coop.here)
            {
                detail::coopTellHurts(match, coop);
                detail::coopTellScreen(match, coop, w);
                detail::coopRecordsSay(match, coop, w, false);
            }
            return;
        }
        for (int n = 0; n < coop.guest.count; ++n)
        {
            const CoopGuest::Claim &c = coop.guest.claims[n];
            netSay(match, netEvent(NetEventType::CoopStruck, c.group | (c.bullet ? 0x80 : 0), c.actor, c.damage,
                                   static_cast<int>(c.type & 0xFFFF), static_cast<int>(c.type >> 16)));
        }
        coop.guest.count = 0;
        if (coop.guest.person >= 0)
            netSay(match, netEvent(NetEventType::CoopPerson, 0, coop.guest.person));
        coop.guest.person = -1;
        detail::coopRecordsSay(match, coop, w, true);
        // What they carry: a group of it at most every few frames, one that
        // is not as the host was last told.
        if (coop.carryWait > 0)
        {
            --coop.carryWait;
            return;
        }
        const CoopCarry now = coopCarryOf(player, coop.lampOn, coop.lampCharge, coop.own);
        for (int n = 0; n < CoopCarry::kGroups; ++n)
        {
            const int group = coop.carryNext;
            coop.carryNext = static_cast<std::uint8_t>((group + 1) % CoopCarry::kGroups);
            const std::int16_t *is = now.words + group * CoopCarry::kGroup;
            std::int16_t *said = coop.carry.words + group * CoopCarry::kGroup;
            if ((coop.carryHas & 1u << group) && std::memcmp(is, said, sizeof(std::int16_t) * CoopCarry::kGroup) == 0)
                continue;
            std::memcpy(said, is, sizeof(std::int16_t) * CoopCarry::kGroup);
            coop.carryHas = static_cast<std::uint8_t>(coop.carryHas | 1u << group);
            netSay(match, netEvent(NetEventType::CoopCarry, group, is[0], is[1], is[2], is[3], is[4], is[5]));
            coop.carryWait = 6;
            break;
        }
    }

    namespace detail
    {
        /// The host: what the partner holds USE on, a frame of it: a box
        /// comes the way they go, a wheel turns.
        inline void coopHeld(CoopGame &coop, LogicWorld &w, int ms)
        {
            const int i = coop.hands.on;
            if (coop.hands.freshMs <= 0 || !coop.hands.held || i < 0 || i >= w.recordCount || w.states[i].dead)
                return;
            const auto kind = static_cast<LogicKind>(w.records[i].kind);
            if (kind == LogicKind::Pushable)
            {
                fx was[2];
                for (int k = 0; k < 2; ++k)
                {
                    was[k] = coop.partner.velocity[k];
                    coop.partner.velocity[k] = coop.hands.speed[k] * (kFxOne / 4);
                }
                logicPull(w, coop.partner, i, ms);
                for (int k = 0; k < 2; ++k)
                    coop.partner.velocity[k] = was[k];
            }
            else if (kind == LogicKind::MomentaryButton)
            {
                const bool mine = w.useHeld.value;
                w.useHeld.value = true;
                logicUse(w, coop.partner, i, -1, kUseSet);
                w.useHeld.value = mine;
            }
        }
    } // namespace detail

#ifndef HLDS_CHILD
    inline void coopSoloStep(NetMatch &match, LogicWorld &w, PlayerState &player, int ms); // (HlCoopSolo.hpp)
#endif

    /// ... and after it: the host's other player as they now are, and the
    /// block for them; the partner's console, everything where it is said to be.
    inline void coopShow(NetMatch &match, LogicWorld &w, PlayerState &player, int ms)
    {
        CoopGame &coop = *match.coop;
        // (Nothing counts any more once it is over.)
        player.coop.value.tally = w.missionEndMs < 0 ? &coop.own : nullptr;
#ifndef HLDS_CHILD
        if (coop.solo != nullptr)
            return coopSoloStep(match, w, player, ms);
#endif
        if (match.role != NetMatch::Role::Host)
        {
            coopPartnerShow(coop.receiver, w, player, ms, &coop.guest);
            coop.health = player.health < 0 ? std::int16_t(0) : static_cast<std::int16_t>(player.health);
            coop.armor = static_cast<std::uint8_t>(player.inv.armor < 0 ? 0 : player.inv.armor > 255 ? 255 : player.inv.armor);
            coop.hands.held = w.coop.value.heldOn >= 0;
            coop.hands.on = coop.hands.held ? w.coop.value.heldOn : player.health > 0 ? player.touchedMover : std::int16_t(-1);
            for (int k = 0; k < 2; ++k)
                coop.hands.speed[k] = static_cast<std::int16_t>((coop.hands.held ? player.velocity[k] : player.touchVelocity[k]) / (kFxOne / 4));
            return;
        }
        const NetPlayer &heard = netPlayer(match, 1);
        const bool here = (heard.flags & kNetHere) && (heard.flags & kNetInGame) && match.firstActor >= 0;
        if (here != coop.here)
        {
            if (here)
            {
                detail::coopPartnerMake(match, coop, w);
                detail::coopCome(match, coop, w, player);
            }
            else
            {
                detail::coopGo(coop, w);
            }
        }
        if (!here)
            return;
        coop.hands.freshMs -= ms;
        detail::coopPartnerMake(match, coop, w);
        coop.yaw = heard.yaw;
        coop.pitch = static_cast<std::int16_t>(heard.pitch * 256);
        if (coop.partner.health > 0)
        {
            logicGhostTouch(w, coop.partner);
            detail::coopHeld(coop, w, ms);
        }
        if (w.heard != nullptr)
            coopHearHost(coop.sender, *w.heard, coop.partner);
        coopSeeHost(coop.sender, *w.actors, coop.partner);
        coop.blockSize = coopHostWrite(coop.sender, w, ms, coop.block, kCoopBlockBytes);
        ++coop.blocks;
    }

    /// (The partner's console.) Whether a shot in flight is the host's.
    inline bool coopTheirs(const NetMatch &match, int shot) { return ((match.coop->guest.theirs >> shot) & 1) != 0; }

    /// The host: the partner fired, and whoever listens hears it, as they
    /// hear the host's player (the crowbar's blows are not told so).
    inline void coopShotHeard(NetMatch &match, LogicWorld &w, int weapon, bool second)
    {
        const CoopGame &coop = *match.coop;
        if (!coop.here || w.actors->ai == nullptr || weapon <= kWeaponCrowbar || weapon >= kWeaponCount)
            return;
        const int volume = weaponVolume(static_cast<std::uint8_t>(weapon), second);
        if (volume > 0)
            soundInsert(w.actors->ai->sounds, w.actors->ai->now, kSoundCombat, coop.partner.origin, volume, 300);
    }

    /// The other player fired one of Decay's own (`event`, a Shot): heard, and
    /// a slave's beam seen, from where they are seen.
    inline void coopShotShow(NetMatch &match, LogicWorld &w, int from, const NetEvent &event)
    {
        const fx *at = match.glide[from].pos;
        const bool second = event.v[2] != 0;
        if (event.a == kWeaponDisplacer)
        {
            w.heard->add(second ? CommonSound::BeamStart : CommonSound::DisplacerFire, at, 127, kRadiusLarge);
            return;
        }
        if (!second)
        {
            w.heard->add(CommonSound::ClawMiss, at, 110, kRadiusMedium);
            return;
        }
        w.heard->add(CommonSound::Electro4, at, 110, kRadiusLarge);
        if (w.world == nullptr || w.actors == nullptr)
            return;
        const std::uint16_t angle[2] = {static_cast<std::uint16_t>(event.v[0]), static_cast<std::uint16_t>(event.v[1])};
        fx sine[2], cosine[2];
        for (int k = 0; k < 2; ++k)
            fxSinCos(angle[k], sine[k], cosine[k]);
        const fx forward[3] = {fxMul(cosine[1], cosine[0]), fxMul(cosine[1], sine[0]), sine[1]};
        const fx right[3] = {sine[0], -cosine[0], 0}, up[3] = {0, 0, kFxOne};
        const fx eye[3] = {at[0], at[1], at[2] + fxFromInt(28)};
        fx reached[3];
        beamReach(w, eye, forward, 8192, match.firstActor + from, reached);
        decay::vorti::beams(*w.actors, eye, right, up, reached);
        // (Not told them back.)
        for (int n = 0; match.role == NetMatch::Role::Host && n < kMaxEffects; ++n)
            if (w.actors->effects[n].kind == kEffectBolt && w.actors->effects[n].colour == decay::vorti::kColour)
                match.coop->sender.wasLeft[n] = w.actors->effects[n].leftMs;
    }

    /// Whether the mission stands still.
    inline bool coopHeld(const NetMatch &match)
    {
        return match.isCoop() && match.playing && !match.over && (match.coop->hold.deaf || match.coop->hold.theirs || match.coop->hold.waiting || match.coop->result.on);
    }
    /// Once a frame, standing still or not.
    inline void coopHoldStep(NetMatch &match, int ms)
    {
        CoopHold &hold = match.coop->hold;
        if (match.coop->solo != nullptr)
            return;
        if (hold.heard)
        {
            hold.quietMs = 0;
            hold.deaf = hold.heard = false;
        }
        else if ((hold.quietMs += ms < CoopHold::kPassMs ? ms : CoopHold::kPassMs) >= CoopHold::kQuietMs)
        {
            hold.quietMs = CoopHold::kQuietMs;
            hold.deaf = true;
        }
    }

    /// What a frame has for all but the block.
    inline int coopFrameRoom(const NetMatch &match, int room)
    {
        if (!match.playing)
            return room;
        return room - 2 - (match.role == NetMatch::Role::Host ? match.coop->blockSize : kCoopReplyBytes);
    }

    /// The block, put at the end of a frame of `size` bytes for the air, its
    /// length last. The whole's length.
    inline int coopFrameWrite(NetMatch &match, std::uint8_t *bytes, int size, int room)
    {
        CoopGame &coop = *match.coop;
        if (size <= 0 || !match.playing)
            return size;
        detail::NetOut out{bytes + size, bytes + room};
        // (Standing still: nothing new to say of the map.)
        const bool held = coopHeld(match);
        if (match.role == NetMatch::Role::Host)
        {
            out.bytes(coop.block, held ? 0 : coop.blockSize);
        }
        else
        {
            out.u16(coop.receiver.heard);
            out.u32(coop.receiver.before);
            out.u8(coop.receiver.any ? 1 : 0);
            out.u8(coop.number);
            out.u16(static_cast<std::uint16_t>(coop.health));
            out.u8(coop.armor);
            const CoopGame::Hands &hands = coop.hands;
            out.u16(hands.on < 0 ? CoopGame::kNoHands : static_cast<std::uint16_t>(hands.on | (hands.held ? CoopGame::kHeld : 0)));
            for (int k = 0; k < 2; ++k)
                out.u16(static_cast<std::uint16_t>(hands.speed[k]));
        }
        out.u16(static_cast<std::uint32_t>(out.at - bytes - size) | (coop.hold.deaf || coop.hold.waiting ? kCoopDeaf : 0u));
        return out.ok ? static_cast<int>(out.at - bytes) : size;
    }

    /// ... and taken off one that has come.
    inline void coopFrameRead(NetMatch &match, const std::uint8_t *bytes, int size, int who)
    {
        CoopGame &coop = *match.coop;
        if (!match.playing || size < 2 || bytes[3] != kNetFrameGame)
            return;
        // (Only of a console that is in the mission: one that loads its map
        // says nothing of it, and its frames have no block.)
        if (who < 0 || who > 1 || (netPlayer(match, match.role == NetMatch::Role::Host ? who : 0).flags & kNetInGame) == 0)
            return;
        const int last = bytes[size - 2] | bytes[size - 1] << 8;
        const int block = last & ~kCoopDeaf;
        if (block > size - 2)
            return;
        coop.hold.heard = true;
        coop.hold.theirs = (last & kCoopDeaf) != 0;
        if (block == 0)
            return;
        const std::uint8_t *at = bytes + size - 2 - block;
        if (match.role != NetMatch::Role::Host)
        {
            coopPartnerRead(coop.receiver, at, block);
            return;
        }
        if (who != 1 || block != kCoopReplyBytes)
            return;
        detail::NetIn in{at, at + block};
        const auto heard = static_cast<std::uint16_t>(in.u16());
        const std::uint32_t before = in.u32();
        const bool any = in.u8() != 0;
        if (any && coop.here)
            coopHeard(coop.sender, heard, before);
        coop.taken = static_cast<std::uint8_t>(in.u8());
        coop.health = static_cast<std::int16_t>(in.u16());
        coop.armor = static_cast<std::uint8_t>(in.u8());
        const auto on = static_cast<std::uint16_t>(in.u16());
        coop.hands.held = on != CoopGame::kNoHands && (on & CoopGame::kHeld) != 0;
        coop.hands.on = on == CoopGame::kNoHands ? std::int16_t(-1) : static_cast<std::int16_t>(on & (CoopGame::kHeld - 1));
        for (int k = 0; k < 2; ++k)
            coop.hands.speed[k] = static_cast<std::int16_t>(in.u16());
        coop.hands.freshMs = CoopGame::kHandsMs;
        coop.said = true;
    }
} // namespace hldata

#include "HlCoopSolo.hpp"

#endif
