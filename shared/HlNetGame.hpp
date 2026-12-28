#pragma once

// A match between consoles: HlNet.hpp's frames and events, joined to the
// game.
//
// Each console runs the whole game for its own player, as it does alone, and
// this is what it adds each frame (netTick, after the game's own tick):
//
//   - says where its player is (the state in the next frame);
//   - turns what its player did to the others into events: a shot fired, a
//     hit on another player (a CLAIM: the shooter's console found it, with
//     the other's own hit boxes, and the victim's console takes it), a
//     grenade gone off, something of the map used or struck, a pickup
//     wanted, its own death;
//   - takes the others' events: is hurt by their claims, hears their shots,
//     sees their grenades burst, uses and strikes the map as they did;
//   - puts the others where they say they are: each an actor of the kind
//     Player, with the players' model, gliding between what is heard;
//   - has each of them walk into the map's triggers, doors and lifts here
//     too (logicGhostTouch), so that the same things move on every console.
//
// The host, besides, says who has a pickup when it is wanted, brings it
// back after its time, keeps the scores, and ends the match.
//
// std-only: the host tests play matches with it (test_net).

#include "HlGameBuild.hpp"
#include <cstring>
#include <cstdio>

#include "HlCharacters.hpp"
#include "HlMonsters.hpp"
#include "HlNet.hpp"
#include "HlNetVote.hpp"
#include "HlRenew.hpp"

namespace hldata
{
    static_assert(kNetPlayers <= kMaxMatchPlayers, "a match's players are actors the map has room for");

    inline constexpr int kNetRespawnMs = 3000;   ///< dead this long, then back
    inline constexpr int kNetWeaponBackMs = 20000; ///< a weapon or ammunition taken is back after this
    inline constexpr int kNetItemBackMs = 30000;   ///< ... a medkit, a battery or a long jump after this
    inline constexpr int kNetBoxMs = 120000; ///< a box a player left is gone after this (the game's Kill think)
    inline constexpr int kNetBlameMs = 5000;     ///< a death this soon after a hit is the hitter's
    /// A host's Bye, its first value: nothing, it has left; to one console,
    /// it will not have it (the game is full, or it has let it go); to all,
    /// it is off to send the game, and will be back.
    inline constexpr int kNetRefuseFull = 1, kNetRefuseKicked = 2, kNetByeBackSoon = 3, kNetRefuseLate = 4, kNetRefuseNoRoom = 5,
                         kNetRefuseIdle = 6, ///< (sent away for doing nothing: the host's setting)
                         kNetRefuseMatchOn = 7, ///< (a match is on: only a player back to their own place comes in)
                         kNetRefuseNo = 8,      ///< (a match is on, and the host said no, or nothing)
                         kNetRefuseMission = 9, ///< (a mission is on, and this is not the console that was in it)
                         kNetRefuseUnlike = 10; ///< (... and it is, but its map would not come out as the host's)

    inline constexpr int kNetSprayWaitMs = 30000; ///< a spray, then none until this long after (decalfrequency)
    inline constexpr int kNetSprayReach = 128;    ///< how far off a wall may be sprayed
    inline constexpr int kNetSprayHalf = 32;      ///< units from a spray's middle to its edge (64 across, as the game's)
    /// The health another player's actor is kept at: nobody dies of it, and
    /// what is missing from it is what this console's player did to them.
    inline constexpr std::int16_t kNetActorHealth = 20000;

    /// Where a player may come into the map (its info_player_deathmatch).
    struct NetSpawn
    {
        fx pos[3];
        std::uint16_t yaw;
        /// (Capture the Flag) whose place it is: 1, 2 a team's, 0 either's
        /// (info_ctfspawn); kNetSpawnAny any other. Only read where set: in
        /// a program with Opposing Force.
        std::uint8_t team;
    };
    inline constexpr std::uint8_t kNetSpawnAny = 0xFF;

    /// How someone who only watches a match sees it (HlNetWatch.hpp).
    enum class NetWatchMode : std::uint8_t
    {
        Behind, ///< a player, from behind: turned about them by whoever watches
        Eyes,   ///< ... through their eyes: their body is not drawn
        Free,   ///< flying, stopped by what a crouched player is
        Count,
    };

    /// Something for whoever draws the screen to say: who killed whom, who
    /// came, who went, the match over.
    struct NetNotice
    {
        NetEventType type = NetEventType::None;
        std::uint8_t who = 0;   ///< the player it is about
        std::uint8_t other = 0; ///< (a death: who did it; kNetPlayers: nobody else)
        std::uint8_t weapon = 0; ///< (a death by another: what they had in hand when it was heard)
    };

    /// What a player typed (Chat): up to kNetChatBytes - 1 letters, sent in
    /// pieces of twelve; and as it is kept, with whose it is.
    inline constexpr int kNetChatBytes = 60;
    inline constexpr int kNetChatPieces = kNetChatBytes / 12;
    inline constexpr std::uint8_t kNetChatLast = 0x80;
    struct NetChatLine
    {
        std::uint8_t who;
        char text[kNetChatBytes];
    };
    /// What was said: each player's as its pieces come, and the last few
    /// whole, newest at next - 1; `stamp` counts them. Held apart from the
    /// match (NetMatch::chatLog), in the DSi's memory on a console -- nothing
    /// in it needs building, so a DS, which has none of it, never touches it.
    struct NetChatLog
    {
        char in[kNetPlayers][kNetChatBytes];
        static constexpr int kLines = 4;
        NetChatLine lines[kLines];
        int next;
        std::uint32_t stamp;
    };

    /// The rules of a match, as its host set them (Rules).
    struct NetRules
    {
        std::uint8_t mode = kNetModeDeathmatch;
        std::uint16_t flags = kRuleAutoaim; ///< kRule*
        std::uint8_t most = 4;              ///< how many may play
        std::uint32_t mapHash = 0;          ///< nameHash of the map it is to be on (0: not said)
        std::uint8_t frags = 0, minutes = 0; ///< the limits, for the lobby to show (0: none)
        std::uint8_t chatSeconds = 10;       ///< how long the scores are shown (RulesMore)
        std::uint8_t nextMode = 0;           ///< how the next map is chosen (HlSettings.hpp's kNext*)
        bool totals = false;                 ///< a lobby's matches added up
        std::uint8_t voteSeconds = 10;       ///< how long a vote stays open
        std::uint8_t demo = 0;               ///< the demo being served (HlDemo.hpp); 0: a game
        std::uint16_t demoLongest = 0;       ///< ... its longest stream, in 16 KB
        std::uint8_t demoMusic = 0;          ///< ... once the room its tracks needed: 0 (they come as they are played)
        bool teams() const { return mode == kNetModeTeamplay || ctf(); }
#if HLDS_WITH(OPFOR)
        bool ctf() const { return mode == kNetModeCtf; }
#else
        static constexpr bool ctf() { return false; }
#endif
        bool has(std::uint16_t flag) const { return (flags & flag) != 0; }
    };

    /// A player as the others see them (Profile, SprayPiece), and their team
    /// (Team: the host's to say).
    struct NetProfile
    {
        bool known = false; ///< their Profile has come
        std::uint8_t model = 0;
        std::uint8_t top = 30, bottom = 6; ///< the game's topcolor and bottomcolor
        std::uint8_t asked = 0;            ///< the team they would be on (0: either)
        std::uint8_t team = 0;             ///< the team they are on (0: none)
        std::uint8_t sprayColour = 0;      ///< HlSettings.hpp's kSprayColour
        std::uint32_t sprayHash = 0;       ///< netSprayHash of their spray (0: none)
        std::uint32_t pieces = 0;          ///< a bit for each piece of it that has come
        std::uint8_t spray[kNetSprayBytes] = {};
        bool sprayWhole() const
        {
            return sprayHash != 0 && pieces == kNetSprayAll && netSprayHash(spray) == sprayHash;
        }
    };

    /// A player's spray on a wall: their last.
    struct NetSprayMark
    {
        bool active = false;
        fx at[3] = {0, 0, 0};
        fx normal[3] = {0, 0, kFxOne}; ///< Q12: the way the wall faces
    };

    /// The scores as a match ended, kept as they were: who leaves stays on
    /// them, greyed, and who comes later is not on them.
    struct NetFinal
    {
        struct Row
        {
            char name[kNetTextBytes] = {};
            std::int16_t frags = 0, deaths = 0;
            std::uint8_t top = 30, bottom = 6, team = 0;
            bool gone = false;
        };
        Row rows[kNetPlayers];
        std::uint8_t order[kNetPlayers] = {}; ///< the players, the most frags first, then the fewest deaths
        std::uint8_t count = 0;
        std::uint8_t winnerTeam = 0;          ///< (teamplay) 0: level
        std::int16_t teamFrags[3] = {};
        /// Whom the match's facts are of (kNetPlayers: nobody), and how many.
        std::uint8_t mostKills = kNetPlayers, longestStreak = kNetPlayers, mostSuicides = kNetPlayers;
        std::uint8_t kills = 0, streak = 0, suicides = 0;
        /// Changes with whatever is shown of it.
        std::uint16_t stamp = 0;
    };

    /// The radio's exchanges while a match is on: the host's account, or a
    /// client's (only one is used). Kept apart from the match, in what its
    /// owner gives netBegin -- on a console, memory taken only while there is
    /// a match: 8.8 KB a DS would otherwise keep through single play.
#if HLDS_WITH(DECAY)
    struct CoopGame; // (HlCoopGame.hpp)
#endif

    struct NetLinks
    {
        NetHost host;
        NetClient client;
    };

    struct NetMatch
    {
        enum class Role : std::uint8_t
        {
            Off,
            Host,
            Client,
        };
        Role role = Role::Off;
        int me = 0; ///< which player this console is
        /// netBegin's: nothing until a match begins (no host or client to
        /// speak of; asked for one then, the console stops, as at a bad
        /// pointer -- but at once, and where).
        NetLinks *links = nullptr;
        NetHost &host() { return linked().host; }
        const NetHost &host() const { return linked().host; }
        NetClient &client() { return linked().client; }
        const NetClient &client() const { return linked().client; }
        NetLinks &linked() const
        {
            if (links == nullptr) [[unlikely]]
                __builtin_trap();
            return *links;
        }

#if HLDS_WITH(DECAY)
        /// A mission of Decay's: its account, its owner's to keep. Null: a match.
        CoopGame *coop = nullptr;
        bool resumes = false; ///< (a mission's partner) the match begun next is one come back to: nothing in it starts afresh
#endif
        /// Whether what goes on is a mission, not a match.
        bool isCoop() const
        {
#if HLDS_WITH(DECAY)
            return coop != nullptr;
#else
            return false;
#endif
        }
#if HLDS_WITH(DECAY)
        /// Whom player `p` (0: the host) plays: 0 Gina, 1 Colette. And who
        /// plays her: the same.
        int seat(int p) const { return (p & 1) ^ (rules.has(kRuleSwapped) ? 1 : 0); }
#endif

        char names[kNetPlayers][kNetTextBytes] = {};
        char myName[kNetTextBytes] = {};
        std::int16_t frags[kNetPlayers] = {};
        std::int16_t deaths[kNetPlayers] = {};

        bool playing = false; ///< a map is loaded and the match is on
        bool over = false;
        bool warned = false;  ///< the last minute has been reached
        bool warnDue = false; ///< ... and not yet said (whoever runs the screens clears it)
        NetFinal final;
        NetVote vote;
        char nextName[NetVote::kNameBytes] = {}; ///< the map that comes next, if it is known
        std::uint16_t endDraw = 0; ///< (the host's, said by End) which of a map's places to show it from
        // Counted from the deaths every console hears, for the match's facts.
        std::uint8_t kills[kNetPlayers] = {}, streaks[kNetPlayers] = {}, bestStreaks[kNetPlayers] = {},
                     suicides[kNetPlayers] = {};
        // A lobby's matches added up, seat by seat, as they end.
        std::int16_t sessionFrags[kNetPlayers] = {}, sessionDeaths[kNetPlayers] = {};
        int fragLimit = 0;    ///< 0: none
        int minuteLimit = 0;  ///< 0: none
        NetRules rules;
        /// Everyone as they look, and their team.
        NetProfile profiles[kNetPlayers];
        /// Each team's frags (teamplay): [1] and [2].
        std::int16_t teamFrags[3] = {};
        /// Counts the profiles and teams that have come: whoever shows them
        /// (the players' colours) looks again when it changes.
        std::uint32_t profileStamp = 0;
        /// This console's own (netSetProfile), until it has its place; then
        /// profiles[me] too.
        NetProfile myProfile;
        int sprayNext = kNetSprayPieces; ///< the next piece of this console's spray to send
        /// The host: of each player's spray, the pieces it has passed on.
        std::uint32_t relayed[kNetPlayers] = {};
        /// The host would not let this console in (too many).
        /// The host would not have this console: why (kNetRefuse*; 0: it would).
        /// Each player's model, if not `model` (0: is `model`): who they chose
        /// to be, where this console has that one.
        std::uint16_t characterModel[kNetPlayers] = {};
#if HLDS_WITH(OPFOR)
        /// Capture the Flag (rules.ctf()): each team's flag, [1] and [2] --
        /// the host's to say, every console's to show.
        struct NetFlag
        {
            std::uint8_t state = 0;            ///< kNetFlag*
            std::uint8_t carrier = kNetPlayers; ///< (carried) who has it
            std::uint8_t shown = 0xFF;          ///< the state its actor was last put in
            int actor = -1;                     ///< its actor in the map (-1: the map has none)
            fx home[3] = {0, 0, 0};             ///< where it stands at home: its feet
            fx pos[3] = {0, 0, 0};              ///< (dropped) where it lies
            std::int32_t lyingMs = 0;           ///< (dropped; the host) how long it has
        };
        NetFlag flags[3];
        std::int16_t captures[3] = {};
        /// Each player's points in it, as the game's scores add them to
        /// their frags (netCtfAward); and, the host's, what they come of --
        /// who last hurt each player and when (playedMs), when each one's
        /// flag fell as they died, and who last sent each team's flag home
        /// and when.
        std::int16_t ctfPoints[kNetPlayers] = {};
        std::uint8_t shotBy[kNetPlayers] = {};
        std::int32_t shotAtMs[kNetPlayers] = {};
        std::int32_t flagFellMs[kNetPlayers] = {};
        std::uint8_t returnedBy[3] = {};
        std::int32_t returnedAtMs[3] = {};
        fx ctfBaseAt[3][3] = {}; ///< each team's stand, where it is (netCtfStart)
        /// The map's (info_ctfdetect): how long a flag lies before it goes
        /// home, and the most captures a match goes to (0: no most of its own).
        std::int32_t flagReturnMs = 30000;
        int captureMost = 0;
        /// ... and what counts for points: a flag defended within this many
        /// units of its stand; its carrier, within this long of being shot;
        /// a capture helped, within this long of its flag sent home.
        int baseDefendDist = 192;
        std::int32_t defendCarrierMs = 10000, captureAssistMs = 10000;
        std::int32_t flagRepeatMs = 0; ///< (the host) until both flags are said again
        /// ... its power-ups (the map's item_ctf* actors): who has each, the
        /// host's to keep.
        struct NetPowerup
        {
            std::int16_t actor = -1;            ///< its actor (-1: none)
            std::uint8_t carrier = kNetPlayers; ///< who has it (kNetPlayers: nobody, if it is away)
            bool away = false;                  ///< taken: not lying where it was
            std::int32_t awayMs = 0;            ///< (nobody has it) how long it has been away
        };
        static constexpr int kMostPowerups = 8, kMostPowerupSpots = 24;
        NetPowerup powerups[kMostPowerups];
        /// Where one comes back (info_ctfspawn_powerup), in quarter units,
        /// and whose each is (0 either team's); none: where the map put it.
        /// The last one taken (-1 none): the next is looked for after it.
        std::int16_t powerupSpots[kMostPowerupSpots][3] = {};
        std::uint8_t powerupSpotTeam[kMostPowerupSpots] = {};
        int powerupSpotCount = 0;
        int powerupLastSpot = -1;
        std::int32_t powerupBackMs = 30000; ///< the map's: away this long once nobody has it
        std::uint32_t powerupDraw = 1;      ///< (the host) which place one comes back at
        /// Whether its power-ups of flag 4 are still to be put at their
        /// places to start (every console, alike: netCtfPlace).
        bool powerupsToPlace = false;
        /// This console's player's: until their next point of health and
        /// of armour, given or lost (kNetPowerupPointMs); their backpack's
        /// next round, and its next grenade for the MP5.
        std::int32_t healthPointMs = 0, armorPointMs = 0, backpackMs = 0, backpackGrenadeMs = 0;
        /// A mortar whose gun this console's player turned (-1: none), told
        /// the others no more than every kNetMortarAimMs.
        std::int16_t mortarAim = -1;
        std::int32_t mortarAimMs = 0;
        /// Capture the Flag's line for this console's player to see next
        /// (kCtfLine*; -1 none), and, while they carry a flag, until it is
        /// said to them again.
        std::int8_t ctfLine = -1;
        std::int32_t ctfRemindMs = 0;
        /// Capture the Flag's sounds for this console to hear next, a bit
        /// each (kCtfHeard*); and whether its player's power-up is charging,
        /// health and armour, and whether that is heard going round.
        std::uint8_t ctfHeard = 0;
        bool charging[2] = {}, chargeHeard[2] = {};
        /// Each team's stand (item_ctfbase: its actor, -1 none); and, each
        /// frame, the lights of Capture the Flag -- a team's colour about
        /// its stand, and about whoever carries its flag -- where, and
        /// whose (netCtfShow; what they light: the renderer).
        std::int16_t ctfBase[3] = {-1, -1, -1};
        fx ctfLightAt[4][3] = {};
        std::uint8_t ctfLightTeam[4] = {};
        std::uint8_t ctfLightCount = 0;
#endif
        std::uint8_t refused = 0;
        /// The host's: those it has let go, who are not let back in while its
        /// game lasts -- by the radio's address where there is one (a token
        /// is new each time a console joins), else by their token.
        struct NetBan
        {
            std::uint32_t console = 0;
            std::uint16_t token = 0;
        } banned[8];
        /// The host's, in a match: the places of consoles come while it is on
        /// with no place held for them (bit p: place p), told so (their Hello).
        std::uint32_t strangers = 0;
        /// Who only watches, a bit each (the host's say, to everyone): among
        /// the consoles, not among the players.
        std::uint8_t watching = 0;
        /// The player here is out of the world, watching (netStepOut).
        bool steppedOut = false;
#ifndef HLDS_CHILD
        /// The host's: consoles come while a match is on may ask to be let
        /// in (its setting); those that have (a bit each), and their names.
        bool doorOpen = false;
        std::uint8_t knocking = 0;
        char knockNames[kNetPlayers][kNetTextBytes] = {};
        /// A client's: the host is being asked whether to let it in, and
        /// the map it would need.
        bool atDoor = false;
        std::uint32_t doorMap = 0;
        /// Watching: the player looked at (-1: nobody), and how
        /// (HlNetWatch.hpp).
        std::int8_t watched = -1;
        NetWatchMode watchMode = NetWatchMode::Behind;
#endif
        NetSprayMark sprays[kNetPlayers];
        std::int32_t sprayWaitMs = 0; ///< until this console's player may spray again
        std::int32_t playedMs = 0;

        // The others, here.
        int firstActor = -1; ///< player p is actor firstActor + p
        int model = -1;      ///< the players' model, in the map's ModelRefs
        NetGlide glide[kNetPlayers];
        std::uint8_t pose[kNetPlayers] = {}; ///< which clip each is in (kPose*)
        /// How long each has fired their egon, as seen here (-1: not).
        std::int32_t egonMs[kNetPlayers] = {-1, -1, -1, -1, -1, -1, -1, -1};

        // This console's own player.
        NetPlayer mine;
        std::uint8_t spawns = 0;
        bool wasAlive = false;
        std::int32_t deadMs = 0;
        int blamed = kNetPlayers;  ///< who last hit them
        std::int32_t blameMs = 0;  ///< ... and for how much longer that counts
#if HLDS_WITH(OPFOR)
        /// How long this console's player's glow shell shows yet, ms (a
        /// shock bolt's: the Hits say so), told the others by kNetShocked.
        std::int32_t shellMs = 0;
#endif
        /// Set when the player has just been put back into the map: the
        /// console puts the view and the weapon in hand to rights, and
        /// clears it.
        bool respawned = false;

        const NetSpawn *spawnPoints = nullptr;
        int spawnCount = 0;
        std::uint32_t seed = 1;

        // Grenades in flight a tick ago: one that is gone has gone off.
        // (What it was: its kNetBurst* + 1; 0, none.)
        std::uint8_t shotWas[kMaxProjectiles] = {};
        fx shotAt[kMaxProjectiles][3] = {};

        // The host: what has been taken, and when it is back.
        struct Taken
        {
            std::int16_t actor = -1;
            std::int32_t ms = 0;
        };
        static constexpr int kMostTaken = 96;
        Taken taken[kMostTaken];
        /// The boxes the dead leave what they held in: the map's dormant
        /// weaponboxes, boxCount of them from actor boxFirst on (-1: it has
        /// none); and, the host's, how long each lies yet, ms (0: it is not
        /// there).
        std::int16_t boxFirst = -1;
        std::uint8_t boxCount = 0;
        std::int32_t boxMs[kNetBoxes] = {};
        /// ... and what the host said of each, for one who comes back.
        NetEvent boxSaid[kNetBoxes];
        /// The mounted gun this console's player has (its record; -1: none),
        /// and where they were last said to turn it, and when it may be said
        /// again; and the one each player has, plus one (0: none).
        std::int16_t tankHeld = -1;
        std::int32_t tankAimSaid = -1;
        std::int32_t tankAimMs = 0;
        std::int16_t tankOf[kNetPlayers] = {};
#if HLDS_WITH(OPFOR)
        /// The map's pictures on the screen (ctf_hudicon: op4cp_park's
        /// points), as the host has them -- whose points count: the record
        /// shown in each slot, plus one (0: none); and whether the map has
        /// any (netStart).
        std::int16_t iconShown[kHudIconSlots] = {};
        bool icons = false;
#endif

#ifndef HLDS_CHILD
        /// What was said (Chat), if this console keeps it (a DSi: NetGame
        /// gives it one); null, it is not kept, and nothing is said. (Not
        /// on a console sent the game: it has no room to spare.)
        NetChatLog *chatLog = nullptr;
#endif

        static constexpr int kMostNotices = 8;
        NetNotice notices[kMostNotices];
        int noticeCount = 0;
        /// Events the match itself does nothing with (the lobby's: a start,
        /// an end, a goodbye), for whoever runs the screens.
        NetEvent passed[kMostNotices];
        int passedCount = 0;
    };

#if HLDS_WITH(DECAY)
    // (A mission's part of what follows: HlCoopGame.hpp.)
    inline bool coopApply(NetMatch &match, LogicWorld &w, PlayerState &player, const NetEvent &event);
    inline void coopStart(NetMatch &match, LogicWorld &w);
    inline void coopTakeUp(NetMatch &match, LogicWorld &w, PlayerState &player);
    inline void coopTell(NetMatch &match, LogicWorld &w, const PlayerState &player);
    inline void coopShow(NetMatch &match, LogicWorld &w, PlayerState &player, int ms);
    inline int coopLostBy(const LogicWorld &w, int who);
    inline void coopDied(NetMatch &match, LogicWorld &w, PlayerState &player, int who);
    inline bool coopTheirs(const NetMatch &match, int shot);
    inline void coopShotHeard(NetMatch &match, LogicWorld &w, int weapon, bool second);
    inline void coopShotShow(NetMatch &match, LogicWorld &w, int from, const NetEvent &event);
    inline bool coopHeld(const NetMatch &match);
    inline void coopHoldStep(NetMatch &match, int ms);
    inline int coopFrameRoom(const NetMatch &match, int room);
    inline int coopFrameWrite(NetMatch &match, std::uint8_t *bytes, int size, int room);
    inline void coopFrameRead(NetMatch &match, const std::uint8_t *bytes, int size, int who);
#endif

    inline constexpr std::uint8_t kPoseIdle = 1;
    inline constexpr std::uint8_t kPoseWalk = 2;
    inline constexpr std::uint8_t kPoseRun = 3;
    inline constexpr std::uint8_t kPoseCrouch = 4;
    inline constexpr std::uint8_t kPoseCrawl = 5;
    inline constexpr std::uint8_t kPoseJump = 6;
    inline constexpr std::uint8_t kPoseDead = 7;

#if HLDS_WITH(OPFOR)
    /// Where a Capture the Flag flag is (NetMatch::NetFlag::state) ...
    inline constexpr std::uint8_t kNetFlagHome = 0, kNetFlagCarried = 1, kNetFlagDropped = 2;
    /// ... and what has happened to it (the Flag event's).
    inline constexpr std::uint8_t kNetFlagTaken = 0, kNetFlagLost = 1, kNetFlagReturned = 2, kNetFlagCaptured = 3;
    /// Within this of a flag, a player touches it: sideways, and up from
    /// where it stands to their middle, standing and crouched (units) --
    /// the game's: the flag's box 16 each way and 72 high, a player's
    /// their hull and a unit more all round.
    inline constexpr int kNetFlagReach = 33, kNetFlagLow = -37, kNetFlagHigh = 109, kNetFlagLowCrouched = -19,
                         kNetFlagHighCrouched = 91;
    /// The host says where both flags are this often, for whoever came late.
    inline constexpr int kNetFlagRepeatMs = 3000;
    /// A player's middle is this far above their feet (units).
    inline constexpr int kNetMiddleUp = 36;
    /// What a power-up gives, while it is carried: a point of health
    /// (regeneration) or armour (the portable HEV) this often, up to the
    /// most -- and, without it, a point of what is over 100 lost as often;
    /// and (the backpack) a round for the gun in hand this often, and a
    /// grenade for the MP5's launcher this often.
    inline constexpr int kNetPowerupPointMs = 500, kNetPowerupMost = 150, kNetBackpackMs = 750,
                         kNetBackpackGrenadeMs = 10000;
    /// The accelerator: each hit this many times as hard, in fifths (the
    /// game's 1.6), to the nearest point.
    inline constexpr int kNetAcceleratorFifths = 8;
    inline constexpr int netAccelerated(int hurt) { return (hurt * kNetAcceleratorFifths + 2) / 5; }
    /// A mortar's gun turned here is told the others this often at most;
    /// what the player here used fires a mortar as theirs this long after.
    inline constexpr int kNetMortarAimMs = 100, kNetMortarUsedMs = 2000;
#endif
    /// A mounted gun turned here is told the others this often at most.
    inline constexpr int kNetTankAimMs = 100;

    /// Player `p` as last heard (this console's own: as it last said).
    inline const NetPlayer &netPlayer(const NetMatch &match, int p)
    {
        if (p == match.me)
            return match.mine;
        // (No match: nobody else.)
        static const NetPlayer nobody;
        if (match.links == nullptr)
            return nobody;
        return match.role == NetMatch::Role::Host ? match.host().players[p] : match.client().players[p];
    }
    /// Whether this console has its place in the game: the host always; a
    /// client once the host has said which player it is.
    inline bool netPlaced(const NetMatch &match)
    {
        return match.role == NetMatch::Role::Host || (match.role == NetMatch::Role::Client && match.me != 0);
    }
    inline bool netHere(const NetMatch &match, int p)
    {
#ifndef HLDS_CHILD
        // (At the door, it is not in yet.)
        if ((match.strangers >> p) & 1u)
            return false;
#endif
        return p == match.me || (netPlayer(match, p).flags & kNetHere) != 0;
    }
    /// Whether player `p` only watches ...
    inline bool netWatching(const NetMatch &match, int p) { return ((match.watching >> p) & 1) != 0; }
    /// ... or is there to play: on the scores, on a team, one of those the
    /// rules let play.
    inline bool netPlays(const NetMatch &match, int p) { return netHere(match, p) && !netWatching(match, p); }
    inline int netPlayerCount(const NetMatch &match)
    {
        int count = 0;
        for (int p = 0; p < kNetPlayers; ++p)
            count += netPlays(match, p) ? 1 : 0;
        return count;
    }

    /// Say something to everyone.
    __attribute__((noinline)) inline void netSay(NetMatch &match, NetEvent event)
    {
        event.from = static_cast<std::uint8_t>(match.me);
        if (match.role == NetMatch::Role::Host)
            match.host().out.add(event);
        else if (match.role == NetMatch::Role::Client)
            match.client().out.add(event);
    }
    /// What went off, as a Burst says it (NetEvent::a): a grenade's blast
    /// (a rocket's, a satchel's, a penguin's), a spore's splash, the
    /// displacer's ball.
    inline constexpr std::uint8_t kNetBurstGrenade = 0, kNetBurstSpore = 1, kNetBurstDisplacer = 2;
    /// The Burst a projectile of kind `kind` makes when it is gone, + 1 (0:
    /// none -- a bolt, a snark, a hornet, what is only seen).
    inline std::uint8_t netBurstOf(std::uint8_t kind)
    {
        if (kind == kShotGrenade || kind == kShotContact || kind == kShotRocket || kind == kShotSatchel)
            return kNetBurstGrenade + 1;
#if HLDS_WITH(OPFOR)
        if (kind == kShotPenguin)
            return kNetBurstGrenade + 1;
        if (kind == kShotSporeRocket || kind == kShotSporeThrown)
            return kNetBurstSpore + 1;
#endif
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
        if (kind == kShotDisplacer)
            return kNetBurstDisplacer + 1;
#endif
        return 0;
    }

#if HLDS_WITH(OPFOR)
    /// How long another player's glow shell is kept on after the last frame
    /// of theirs that said it shows (kNetShocked), ms.
    inline constexpr std::uint16_t kNetShellHoldMs = 150;
#endif

    inline NetEvent netEvent(NetEventType type, int a = 0, int v0 = 0, int v1 = 0, int v2 = 0, int v3 = 0,
                             int v4 = 0, int v5 = 0)
    {
        NetEvent e;
        e.type = type;
        e.a = static_cast<std::uint8_t>(a);
        const int v[6] = {v0, v1, v2, v3, v4, v5};
        for (int i = 0; i < 6; ++i)
            e.v[i] = static_cast<std::int16_t>(v[i]);
        return e;
    }
    /// Player `p`'s Score, as the host says it.
    inline NetEvent netScoreOf(const NetMatch &match, int p)
    {
        return netEvent(NetEventType::Score, p, match.frags[p], match.deaths[p], match.teamFrags[1], match.teamFrags[2],
#if HLDS_WITH(OPFOR)
                        match.ctfPoints[p]);
#else
                        0);
#endif
    }
    /// What the scores show of player `p`: their frags -- and in Capture the
    /// Flag, their points with them, as the game's.
    inline int netShownFrags(const NetMatch &match, int p)
    {
#if HLDS_WITH(OPFOR)
        if (match.rules.ctf())
            return match.frags[p] + match.ctfPoints[p];
#endif
        return match.frags[p];
    }

#ifndef HLDS_CHILD
    /// Whom someone watching may follow, in the order the touch screen has
    /// them: everyone else who plays. How many.
    inline int netWatchList(const NetMatch &match, std::int8_t (&who)[kNetPlayers])
    {
        int count = 0;
        for (int p = 0; p < kNetPlayers; ++p)
        {
            if (p != match.me && netPlays(match, p))
                who[count++] = static_cast<std::int8_t>(p);
        }
        return count;
    }

    namespace detail
    {
        inline void netChatKeep(NetMatch &match, int who, const char *text)
        {
            NetChatLog *log = match.chatLog;
            if (log == nullptr)
                return;
            NetChatLine &line = log->lines[log->next];
            line.who = static_cast<std::uint8_t>(who);
            std::size_t n = 0;
            for (; n < sizeof(line.text) - 1 && text[n] != 0; ++n)
                line.text[n] = text[n];
            line.text[n] = 0;
            log->next = (log->next + 1) % NetChatLog::kLines;
            ++log->stamp;
        }
    } // namespace detail

    /// Say `text` to everyone (what is past kNetChatBytes - 1 letters cut
    /// off), and keep it as this console's own. False (nothing said) if it is
    /// empty, or the events waiting to go are too many for it.
    /// (Always folded into its caller: on a console that is the DSi's own
    /// code, and a copy of its own would be in the memory a DS has.)
    __attribute__((always_inline)) inline bool netSayChat(NetMatch &match, const char *text)
    {
        std::size_t length = 0;
        while (length < static_cast<std::size_t>(kNetChatBytes - 1) && text[length] != 0)
            ++length;
        if (length == 0 || match.role == NetMatch::Role::Off || match.chatLog == nullptr)
            return false;
        NetOutbox &out = match.role == NetMatch::Role::Host ? match.host().out : match.client().out;
        if (out.count >= NetOutbox::kMost - 32)
            return false;
        const int pieces = static_cast<int>((length + 11) / 12);
        for (int p = 0; p < pieces; ++p)
        {
            NetEvent e = netEvent(NetEventType::Chat, p | (p == pieces - 1 ? kNetChatLast : 0));
            std::memset(e.text, 0, sizeof(e.text));
            const std::size_t from = static_cast<std::size_t>(p) * 12;
            std::memcpy(e.text, text + from, length - from < 12 ? length - from : 12);
            netSay(match, e);
        }
        char kept[kNetChatBytes] = {};
        std::memcpy(kept, text, length);
        detail::netChatKeep(match, match.me, kept);
        return true;
    }
#endif

    /// Whether `a` and `b` are on one team, and may not hurt each other.
    inline bool netTeammates(const NetMatch &match, int a, int b)
    {
        if (match.isCoop())
            return a != b;
        return match.rules.teams() && !match.rules.has(kRuleFriendlyFire) && a != b && a >= 0 && b >= 0 &&
               a < kNetPlayers && b < kNetPlayers && match.profiles[a].team != 0 &&
               match.profiles[a].team == match.profiles[b].team;
    }

    /// The player the crosshair is on, looking from `eye` along `forward`
    /// (Q12): the nearest other one in the game and alive whose body (16
    /// units across from its middle, 36 up and down) the line passes
    /// through, before a wall, 2048 units at most. -1: none. (The game's
    /// status line: who it is. A name, not a shot: its body as a column.)
    inline int netAimedPlayer(const LogicWorld &w, const NetMatch &match, const fx *eye, const fx *forward)
    {
        if (!match.playing || match.firstActor < 0 || w.actors == nullptr || w.world == nullptr)
            return -1;
        const fx far[3] = {eye[0] + forward[0] * 2048, eye[1] + forward[1] * 2048, eye[2] + forward[2] * 2048};
        // (The wall's way along it: Q30 of 2048 units.)
        fx nearest = traceShot(*w.world, eye, far).fraction >> 7;
        int who = -1;
        for (int p = 0; p < kNetPlayers; ++p)
        {
            constexpr std::uint8_t kThere = kNetHere | kNetAlive | kNetInGame;
            if (p == match.me || (netPlayer(match, p).flags & kThere) != kThere)
                continue;
            const ActorState &body = w.actors->states[match.firstActor + p];
            if (!body.active)
                continue;
            fx to[3];
            std::int64_t along = 0;
            for (int i = 0; i < 3; ++i)
            {
                to[i] = body.pos[i] - eye[i];
                along += static_cast<std::int64_t>(to[i]) * forward[i];
            }
            const fx at = static_cast<fx>(along >> kFxShift);
            if (at <= 0 || at >= nearest)
                continue;
            bool in = true;
            for (int i = 0; i < 3; ++i)
            {
                const fx off = to[i] - static_cast<fx>((static_cast<std::int64_t>(forward[i]) * at) >> kFxShift);
                const fx most = fxFromInt(i == 2 ? 36 : 16);
                in = in && off < most && off > -most;
            }
            if (in)
            {
                nearest = at;
                who = p;
            }
        }
        return who;
    }

    /// What a Profile says of `profile`.
    inline NetEvent netProfileEvent(const NetProfile &profile)
    {
        return netEvent(NetEventType::Profile, 0, profile.model, profile.top | profile.bottom << 8, profile.asked,
                        profile.sprayColour, static_cast<int>(profile.sprayHash & 0xFFFF),
                        static_cast<int>(profile.sprayHash >> 16));
    }
    /// Piece `piece` of `profile`'s spray, as a SprayPiece.
    inline NetEvent netSprayPiece(const NetProfile &profile, int piece)
    {
        NetEvent e = netEvent(NetEventType::SprayPiece, piece);
        for (int i = 0; i < 6; ++i)
        {
            const int at = piece * 12 + i * 2;
            const int low = at < kNetSprayBytes ? profile.spray[at] : 0;
            const int high = at + 1 < kNetSprayBytes ? profile.spray[at + 1] : 0;
            e.v[i] = static_cast<std::int16_t>(low | high << 8);
        }
        return e;
    }
    /// A wall's facing (Q12) as Spray's v[3..4]: ten bits each of x, y and
    /// z, in 512ths.
    inline void netPackNormal(const fx *normal, std::int16_t &low, std::int16_t &high)
    {
        std::uint32_t bits = 0;
        for (int i = 0; i < 3; ++i)
        {
            int n = normal[i] >> 3;
            n = n < -511 ? -511 : (n > 511 ? 511 : n);
            bits |= (static_cast<std::uint32_t>(n) & 0x3FF) << (i * 10);
        }
        low = static_cast<std::int16_t>(bits & 0xFFFF);
        high = static_cast<std::int16_t>(bits >> 16);
    }
    inline void netUnpackNormal(std::int16_t low, std::int16_t high, fx *normal)
    {
        const std::uint32_t bits = static_cast<std::uint16_t>(low) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(high)) << 16;
        for (int i = 0; i < 3; ++i)
        {
            int n = static_cast<int>((bits >> (i * 10)) & 0x3FF);
            n = n >= 512 ? n - 1024 : n;
            normal[i] = n << 3;
        }
    }

    /// The host: client `p` is let go, and not let back in while its game
    /// lasts (the oldest forgotten when there are more than it keeps).
    inline void netBan(NetMatch &match, int p)
    {
        if (p < 1 || p >= kNetPlayers)
            return;
        const NetHost::Client &client = match.host().clients[p];
        NetMatch::NetBan ban;
        ban.console = client.console;
        ban.token = client.console != 0 ? 0 : client.token;
        constexpr int kMost = sizeof(match.banned) / sizeof(match.banned[0]);
        for (int n = kMost - 1; n > 0; --n)
            match.banned[n] = match.banned[n - 1];
        match.banned[0] = ban;
    }

    /// ... whether client `p` is one it let go.
    inline bool netBanned(const NetMatch &match, int p)
    {
        const NetHost::Client &client = match.host().clients[p];
        for (const NetMatch::NetBan &ban : match.banned)
        {
            if ((ban.console != 0 && ban.console == client.console) || (ban.token != 0 && ban.token == client.token))
                return true;
        }
        return false;
    }

    namespace detail
    {
        inline void netNotice(NetMatch &match, NetEventType type, int who, int other = kNetPlayers)
        {
            if (match.noticeCount >= NetMatch::kMostNotices)
                return;
            NetNotice &notice = match.notices[match.noticeCount++];
            notice.type = type;
            notice.who = static_cast<std::uint8_t>(who);
            notice.other = static_cast<std::uint8_t>(other);
            // (What the killer holds as it is heard: a grenade thrown just
            // before they changed weapon is put down to the new one.)
            notice.weapon = type == NetEventType::Died && other < kNetPlayers && other != who
                                ? netPlayer(match, other).weapon
                                : static_cast<std::uint8_t>(0);
        }

        /// Where player `p` is, as someone the map's logic can be asked
        /// about: the middle of them, standing or crouched.
        /// Another player's egon, as it fires there: its beam drawn here,
        /// from their hands along their aim to what it meets, and its
        /// wind-up, hum and wind-down heard where they are. (What it does
        /// to anyone is theirs to say, as any shot's.)
        inline void netEgon(NetMatch &match, LogicWorld &w, int p, const ActorState &actor, const NetPlayer &heard,
                            bool alive, int ms)
        {
            const bool on = alive && heard.weapon == kWeaponEgon && (heard.flags & kNetFiring) != 0;
            std::int32_t &firedMs = match.egonMs[p];
            if (!on)
            {
                if (firedMs >= 0)
                {
                    egonQuiet(w, 1 + p);
                    if (w.heard != nullptr)
                        w.heard->add(CommonSound::EgonOff, actor.pos, 100, kRadiusLarge);
                    firedMs = -1;
                }
                return;
            }
            // Their eye (their model's middle is its origin), and their aim.
            const bool crouched = (heard.flags & kNetCrouched) != 0;
            const fx eye[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(crouched ? 12 : 28)};
            // (One sum for both angles: the sine is long, written out.)
            const std::uint16_t angle[2] = {heard.yaw,
                                            static_cast<std::uint16_t>(static_cast<std::int32_t>(heard.pitch) << 8)};
            fx sine[2], cosine[2];
            for (int k = 0; k < 2; ++k)
                fxSinCos(angle[k], sine[k], cosine[k]);
            const fx sy = sine[0], cy = cosine[0], sp = sine[1], cp = cosine[1];
            const fx forward[3] = {fxMul(cp, cy), fxMul(cp, sy), sp};
            const fx right[3] = {sy, -cy, 0};
            // (Their gun's end: ahead, to the right and down, as the
            // player's own.)
            fx muzzle[3], reached[3];
            for (int i = 0; i < 3; ++i)
                muzzle[i] = eye[i] + forward[i] * 16 + right[i] * 5 - fxFromInt(i == 2 ? 10 : 0);
            beamReach(w, eye, forward, 2048, match.firstActor + p, reached);
            if (w.actors != nullptr)
                egonBeam(*w.actors, 1 + p, muzzle, reached, ms);
            if (w.heard != nullptr)
            {
                if (firedMs < 0)
                    w.heard->add(static_cast<std::uint16_t>(CommonSound::EgonWindup), actor.pos, 127, kRadiusLarge,
                                 kSoundLoopOn, 100, soundTagEgon(1 + p, false));
                // (Its hum from two seconds on, said again where they are
                // now each tenth of one: a loop going round is moved, not
                // started again.)
                const std::int32_t was = firedMs < 0 ? 0 : firedMs;
                if (was + ms >= 2000 && was / 100 != (was + ms) / 100)
                    w.heard->add(static_cast<std::uint16_t>(CommonSound::EgonRun), actor.pos, 124, kRadiusLarge,
                                 kSoundLoopOn, 125, soundTagEgon(1 + p, true));
            }
            firedMs = (firedMs < 0 ? 0 : firedMs) + ms;
            if (firedMs > 600000)
                firedMs = 600000;
        }

        inline PlayerState netGhost(const NetMatch &match, const LogicWorld &w, int p)
        {
            const NetPlayer &heard = netPlayer(match, p);
            PlayerState ghost;
            for (int i = 0; i < 3; ++i)
            {
                ghost.origin[i] = p == match.me ? heard.pos[i] * 1024 : match.glide[p].pos[i];
                ghost.velocity[i] = heard.velocity[i] * 8 * kFxOne;
            }
            ghost.ducked = (heard.flags & kNetCrouched) != 0;
            ghost.onGround = (heard.flags & kNetOnGround) != 0;
            ghost.health = 100;
            fx sine, cosine;
            fxSinCos(heard.yaw, sine, cosine);
            ghost.facingXY[0] = cosine;
            ghost.facingXY[1] = sine;
            // What they stand on, for the lifts: looked for under them.
            if (ghost.onGround && w.world != nullptr)
            {
                const fx below[3] = {ghost.origin[0], ghost.origin[1], ghost.origin[2] - fxFromInt(4)};
                ghost.groundMover = traceAll(*w.world, ghost.ducked, ghost.origin, below).mover;
            }
            return ghost;
        }

        /// A death, as every console hears it: for the match's facts.
        inline void netCount(NetMatch &match, int victim, int killer)
        {
            if (match.over || victim < 0 || victim >= kNetPlayers)
                return;
            match.streaks[victim] = 0;
            if (killer >= kNetPlayers || killer == victim)
            {
                ++match.suicides[victim];
                return;
            }
            ++match.kills[killer];
            if (++match.streaks[killer] > match.bestStreaks[killer])
                match.bestStreaks[killer] = match.streaks[killer];
        }

        /// The match has just ended: the scores kept as they stand.
        inline void netFinalTake(NetMatch &match)
        {
            NetFinal &final = match.final;
            const std::uint16_t stamp = final.stamp;
            final = NetFinal();
            final.stamp = static_cast<std::uint16_t>(stamp + 1);
            for (int p = 0; p < kNetPlayers; ++p)
            {
                if (!netPlays(match, p))
                    continue;
                NetFinal::Row &row = final.rows[p];
                std::memcpy(row.name, match.names[p], kNetTextBytes);
                row.frags = static_cast<std::int16_t>(netShownFrags(match, p));
                row.deaths = match.deaths[p];
                const NetProfile &profile = match.profiles[p];
                row.top = profile.known ? profile.top : 30;
                row.bottom = profile.known ? profile.bottom : 6;
                row.team = profile.team;
                int at = final.count++;
                for (; at > 0; --at)
                {
                    const NetFinal::Row &other = final.rows[final.order[at - 1]];
                    if (other.frags > row.frags || (other.frags == row.frags && other.deaths <= row.deaths))
                        break;
                    final.order[at] = final.order[at - 1];
                }
                final.order[at] = static_cast<std::uint8_t>(p);
                if (match.rules.totals)
                {
                    match.sessionFrags[p] = static_cast<std::int16_t>(match.sessionFrags[p] + row.frags);
                    match.sessionDeaths[p] = static_cast<std::int16_t>(match.sessionDeaths[p] + row.deaths);
                }
                if (match.kills[p] > final.kills)
                {
                    final.kills = match.kills[p];
                    final.mostKills = static_cast<std::uint8_t>(p);
                }
                if (match.bestStreaks[p] > final.streak)
                {
                    final.streak = match.bestStreaks[p];
                    final.longestStreak = static_cast<std::uint8_t>(p);
                }
                if (match.suicides[p] > final.suicides)
                {
                    final.suicides = match.suicides[p];
                    final.mostSuicides = static_cast<std::uint8_t>(p);
                }
            }
            final.teamFrags[1] = match.teamFrags[1];
            final.teamFrags[2] = match.teamFrags[2];
#if HLDS_WITH(OPFOR)
            // (Capture the Flag: the team with more captures wins; they are
            // what the scores' head shows.)
            if (match.rules.ctf())
            {
                final.teamFrags[1] = match.captures[1];
                final.teamFrags[2] = match.captures[2];
            }
#endif
            if (match.rules.teams() && final.teamFrags[1] != final.teamFrags[2])
                final.winnerTeam = final.teamFrags[1] > final.teamFrags[2] ? 1 : 2;
        }

        /// The host: how many have chosen map `slot`, to everyone.
        inline void netSayTally(NetMatch &match, int slot)
        {
            if (slot >= 0)
                match.host().out.add(netEvent(NetEventType::NextTally, slot, match.vote.tally[slot]));
        }

        /// Who has gone since it ended: greyed where they are.
        inline void netFinalWatch(NetMatch &match)
        {
            NetFinal &final = match.final;
            for (int n = 0; n < final.count; ++n)
            {
                NetFinal::Row &row = final.rows[final.order[n]];
                if (!row.gone && !netHere(match, final.order[n]))
                {
                    row.gone = true;
                    ++final.stamp;
                }
            }
        }

#if HLDS_WITH(OPFOR)
        /// The host, in Capture the Flag: `n` points to player `p`, told to
        /// everyone.
        inline void netCtfAward(NetMatch &match, int p, int n)
        {
            if (p >= kNetPlayers || n == 0)
                return;
            match.ctfPoints[p] = static_cast<std::int16_t>(match.ctfPoints[p] + n);
            match.host().out.add(netScoreOf(match, p));
        }
        /// The host: player `victim` hurt by `from`, now.
        inline void netCtfShot(NetMatch &match, int victim, int from)
        {
            if (victim < kNetPlayers && from < kNetPlayers)
            {
                match.shotBy[victim] = static_cast<std::uint8_t>(from);
                match.shotAtMs[victim] = match.playedMs;
            }
        }
        /// How long after a carrier's flag fell their death still counts as
        /// the carrier's (the host may hear of the one before the other).
        inline constexpr std::int32_t kNetFlagFellMs = 2000;
        /// The host, in Capture the Flag: the points a death gives, as the
        /// game's: a flag's carrier killed, two to their killer; someone
        /// killed near the killer's own stand, one; and one to each carrier
        /// the dead had hurt not long before.
        inline void netCtfKilled(NetMatch &match, int victim, int killer)
        {
            if (!match.rules.ctf() || killer >= kNetPlayers || victim >= kNetPlayers)
                return;
            const int mine = match.profiles[killer].team, theirs = match.profiles[victim].team;
            bool carried = match.playedMs - match.flagFellMs[victim] <= kNetFlagFellMs;
            for (int t = 1; t <= 2; ++t)
                carried = carried || (match.flags[t].state == kNetFlagCarried && match.flags[t].carrier == victim);
            if (carried && mine != theirs)
                netCtfAward(match, killer, 2);
            if (killer == victim)
                return;
            if ((mine == 1 || mine == 2) && match.ctfBase[mine] >= 0)
            {
                const NetPlayer &dead = netPlayer(match, victim);
                std::int64_t far = 0;
                for (int i = 0; i < 3; ++i)
                {
                    const std::int64_t d = dead.pos[i] / 4 - fxToInt(match.ctfBaseAt[mine][i]);
                    far += d * d;
                }
                if (far <= static_cast<std::int64_t>(match.baseDefendDist) * match.baseDefendDist)
                    netCtfAward(match, killer, 1);
            }
            for (int t = 1; t <= 2; ++t)
            {
                const int c = match.flags[t].carrier;
                if (match.flags[t].state == kNetFlagCarried && c < kNetPlayers && match.shotBy[c] == victim &&
                    match.playedMs - match.shotAtMs[c] < match.defendCarrierMs)
                    netCtfAward(match, c, 1);
            }
        }
#endif

        /// The host: player `victim` has died, by `killer` (or by nobody
        /// else). The scores, to everyone.
        inline void netScore(NetMatch &match, int victim, int killer)
        {
            // (The match over, the scores are final: a death still on its way
            // counts for nothing.)
            if (match.over)
                return;
#if HLDS_WITH(OPFOR)
            netCtfKilled(match, victim, killer);
#endif
            ++match.deaths[victim];
            // (In teamplay, a teammate killed costs the killer a frag, as a
            // death by one's own hand does: the game's teamplay rules.)
            const bool teamkill = match.rules.teams() && killer < kNetPlayers && killer != victim &&
                                  match.profiles[killer].team != 0 &&
                                  match.profiles[killer].team == match.profiles[victim].team;
            if (killer < kNetPlayers && killer != victim)
                match.frags[killer] = static_cast<std::int16_t>(match.frags[killer] + (teamkill ? -1 : 1));
            else
                --match.frags[victim];
            match.teamFrags[1] = match.teamFrags[2] = 0;
            for (int p = 0; p < kNetPlayers; ++p)
            {
                const int team = match.profiles[p].team;
                if (match.rules.teams() && (team == 1 || team == 2) && netHere(match, p))
                    match.teamFrags[team] = static_cast<std::int16_t>(match.teamFrags[team] + match.frags[p]);
            }
            for (int p : {victim, killer})
            {
                if (p < kNetPlayers)
                    match.host().out.add(netScoreOf(match, p));
            }
        }

        /// The host: the team player `p` is to play for -- what they asked,
        /// if that leaves the teams no more than one apart; else the smaller
        /// (the first, if they are as big) -- told to everyone.
        inline void netPickTeam(NetMatch &match, int p)
        {
            int team = 0;
            if (match.rules.teams() && !netWatching(match, p) && ((match.strangers >> p) & 1u) == 0)
            {
                int count[3] = {0, 0, 0};
                for (int q = 0; q < kNetPlayers; ++q)
                {
                    const int t = match.profiles[q].team;
                    if (q != p && (t == 1 || t == 2) && netHere(match, q))
                        ++count[t];
                }
                const int asked = match.profiles[p].asked;
                if ((asked == 1 || asked == 2) && count[asked] <= count[3 - asked])
                    team = asked;
                else
                    team = count[2] < count[1] ? 2 : 1;
            }
            match.profiles[p].team = static_cast<std::uint8_t>(team);
            ++match.profileStamp;
            match.host().out.add(netEvent(NetEventType::Team, p, team));
        }

        /// The host: everything a console that has just come needs to know
        /// of the others -- the rules, everyone's profile and team, their
        /// sprays again -- to everyone (those that had it lose nothing).
        inline void netTellAll(NetMatch &match)
        {
            NetEvent rules = netEvent(NetEventType::Rules, 0, match.rules.mode, match.rules.flags, match.rules.most,
                                    static_cast<int>(match.rules.mapHash & 0xFFFF), static_cast<int>(match.rules.mapHash >> 16),
                                    match.rules.frags | match.rules.minutes << 8);
            match.host().out.add(netEvent(NetEventType::RulesMore, match.rules.demoMusic, match.rules.chatSeconds, match.rules.nextMode,
                                        match.rules.totals ? 1 : 0, match.rules.voteSeconds, match.rules.demo, match.rules.demoLongest));
            match.host().out.add(rules);
            match.host().out.add(netEvent(NetEventType::Watch, 0, match.watching));
            for (int p = 0; p < kNetPlayers; ++p)
            {
                if (!match.profiles[p].known || !netHere(match, p))
                    continue;
                NetEvent profile = netProfileEvent(match.profiles[p]);
                profile.from = static_cast<std::uint8_t>(p);
                match.host().out.add(profile);
                match.host().out.add(netEvent(NetEventType::Team, p, match.profiles[p].team));
                match.relayed[p] = 0;
            }
            // (The host's own spray: from its first piece again.)
            if (match.myProfile.sprayHash != 0)
                match.sprayNext = 0;
        }
    } // namespace detail

    /// The host: places `a` and `b` change players -- one held for a player
    /// whose link was lost comes back where the radio now puts their console
    /// (and whoever's was held there, if anyone's, goes to theirs). All of
    /// each moves; everyone is told who is where now (a name comes again
    /// with its player's Hello, a score with netCatchUp).
    inline void netSwapSeats(NetMatch &match, int a, int b)
    {
        if (a == b || a < 1 || b < 1 || a >= kNetPlayers || b >= kNetPlayers)
            return;
        auto swap = [](auto &x, auto &y)
        {
            const auto was = x;
            x = y;
            y = was;
        };
        char name[kNetTextBytes];
        std::memcpy(name, match.names[a], kNetTextBytes);
        std::memcpy(match.names[a], match.names[b], kNetTextBytes);
        std::memcpy(match.names[b], name, kNetTextBytes);
        swap(match.frags[a], match.frags[b]);
#if HLDS_WITH(OPFOR)
        swap(match.ctfPoints[a], match.ctfPoints[b]);
#endif
        swap(match.deaths[a], match.deaths[b]);
        swap(match.kills[a], match.kills[b]);
        swap(match.streaks[a], match.streaks[b]);
        swap(match.bestStreaks[a], match.bestStreaks[b]);
        swap(match.suicides[a], match.suicides[b]);
        swap(match.sessionFrags[a], match.sessionFrags[b]);
        swap(match.sessionDeaths[a], match.sessionDeaths[b]);
        swap(match.profiles[a], match.profiles[b]);
        swap(match.characterModel[a], match.characterModel[b]);
        if (netWatching(match, a) != netWatching(match, b))
        {
            match.watching = static_cast<std::uint8_t>(match.watching ^ (1u << a | 1u << b));
            match.host().out.add(netEvent(NetEventType::Watch, 0, match.watching));
        }
        match.sprays[a] = match.sprays[b] = NetSprayMark();
        match.relayed[a] = match.relayed[b] = 0;
        ++match.profileStamp;
        for (int p : {a, b})
        {
            NetEvent roster;
            roster.type = NetEventType::Roster;
            roster.a = static_cast<std::uint8_t>(p);
            std::memcpy(roster.text, match.names[p], kNetTextBytes);
            match.host().out.add(roster);
            match.host().out.add(netScoreOf(match, p));
        }
    }

    /// The host: what a player come back mid-match needs once their map is up
    /// (whose match began at nought there, and who heard nothing while it
    /// loaded): everyone's name, look and team, everyone's score, and what has
    /// been taken and is not back yet -- as much of that as leaves the stream
    /// room (the rest shows where it lay, and is not theirs to take).
    inline void netCatchUp(NetMatch &match)
    {
        NetOutbox &out = match.host().out;
        for (int p = 0; p < kNetPlayers; ++p)
        {
            if (match.names[p][0] == 0)
                continue;
            NetEvent roster;
            roster.type = NetEventType::Roster;
            roster.a = static_cast<std::uint8_t>(p);
            std::memcpy(roster.text, match.names[p], kNetTextBytes);
            out.add(roster);
        }
        detail::netTellAll(match);
        for (int p = 0; p < kNetPlayers; ++p)
        {
            if (match.names[p][0] != 0 || match.frags[p] != 0 || match.deaths[p] != 0)
                out.add(netScoreOf(match, p));
        }
        for (const NetMatch::Taken &slot : match.taken)
        {
            if (out.count >= NetOutbox::kMost - 16)
                break;
            if (slot.actor >= 0)
                out.add(netEvent(NetEventType::Taken, kNetPlayers, slot.actor, 0));
        }
        // (And the boxes the dead left, as they were left.)
        for (int b = 0; b < match.boxCount; ++b)
        {
            if (out.count >= NetOutbox::kMost - 16)
                break;
            if (match.boxMs[b] > 0)
                out.add(match.boxSaid[b]);
        }
#if HLDS_WITH(OPFOR)
        // (And the map's pictures on the screen.)
        for (int s = 0; s < kHudIconSlots; ++s)
        {
            if (match.iconShown[s] != 0)
                out.add(netEvent(NetEventType::Icon, s, match.iconShown[s]));
        }
#endif
    }

    namespace detail
    {

        /// A player's spray is put on the wall at `at`, facing `normal`: in
        /// the place of their last.
        inline void netSprayPlace(NetMatch &match, int p, const fx *at, const fx *normal)
        {
            if (p < 0 || p >= kNetPlayers)
                return;
            NetSprayMark &mark = match.sprays[p];
            mark.active = true;
            for (int i = 0; i < 3; ++i)
            {
                mark.at[i] = at[i];
                mark.normal[i] = normal[i];
            }
        }

        /// Where `player` keeps the rounds in `weapon` (null: it has no
        /// clip), and what they carry for it (`carried`; null: nothing) --
        /// as when it is in hand.
        inline __attribute__((noinline)) std::int16_t *weaponRounds(PlayerState &player, int weapon,
                                                                     std::int16_t *&carried)
        {
            const std::uint8_t held = player.inv.current;
            player.inv.current = static_cast<std::uint8_t>(weapon);
            std::int16_t *clip = gunClip(player);
            carried = gunSpare(player);
            if (carried == nullptr)
                carried = weaponStock(player);
            player.inv.current = held;
            return clip;
        }

        /// The most there may be of what `what` points at, of `player`'s.
        inline int carriedMost(const PlayerState &player, const std::int16_t *what)
        {
            const Inventory &inv = player.inv;
            if (what == &inv.ammo9mm)
                return 250;
            if (what == &inv.ammoBuck)
                return 125;
            if (what == &inv.ammo357)
                return 36;
            if (what == &inv.grenades || what == &inv.ammoAr)
                return 10;
            const Arsenal *ars = player.arsenal;
            if (ars == nullptr)
                return 0;
            if (what == &ars->bolts)
                return 50;
            if (what == &ars->rockets || what == &ars->satchels || what == &ars->tripmines)
                return 5;
            if (what == &ars->uranium)
                return 100;
            if (what == &ars->hornets)
                return 8;
            if (what == &ars->snarks)
                return 15;
            if (what >= ars->of && what < ars->of + kOfAmmoCount)
                return arsenalOfMost()[what - ars->of];
            return 0;
        }

        /// What is in a box a player left, given (CWeaponBox::Touch): what
        /// was carried for its weapon first, then the weapon -- with the
        /// rounds in it, to one who has none; to one who has, those rounds
        /// alone, as what they carry (ExtractClipAmmo).
        inline bool droppedBoxTake(PlayerState &player, const ActorState &box, std::uint32_t &got)
        {
            const int weapon = box.gun;
            Inventory &inv = player.inv;
            const std::uint8_t held = inv.current;
            std::int16_t *spare = nullptr;
            std::int16_t *clip = weaponRounds(player, weapon, spare);
            auto add = [&](std::int16_t *what, int amount)
            {
                if (what == nullptr)
                    return;
                const int most = carriedMost(player, what);
                if (amount > 0 && *what < most)
                    *what = static_cast<std::int16_t>(*what + amount > most ? most : *what + amount);
            };
            add(spare, box.mood);
            if (weapon == kWeaponMp5)
                add(&inv.ammoAr, box.bursts);
            Arsenal *ars = player.arsenal;
            const bool rpg = weapon == kWeaponRpg && ars != nullptr;
            if (weapon == kWeaponNone || weapon >= kWeaponCount)
                return true;
            if (hasWeapon(player, weapon))
            {
                if (clip != nullptr || rpg)
                    add(rpg ? &ars->rockets : spare, box.ammo);
                return true;
            }
            giveWeapon(player, weapon);
            if (!hasWeapon(player, weapon))
                return true;
            got |= kGotWeapon;
            if (clip != nullptr)
                *clip = box.ammo;
            else if (rpg && box.ammo > 0)
                ars->have |= kArsenalRpgLoaded;
            // (Taken out if it weighs more than what is in hand: the game's
            // FShouldSwitchWeapon in a match.)
            if (held == kWeaponNone || weaponWeight(weapon) > weaponWeight(held))
                inv.current = static_cast<std::uint8_t>(weapon);
            return true;
        }

        /// Actor `index`, a box a player left, taken here: it goes, whatever
        /// it held, with the game's sound of a gun picked up.
        inline __attribute__((noinline)) void netBoxTake(LogicWorld &w, PlayerState &player, int index)
        {
            ActorWorld &a = *w.actors;
            ActorState &box = a.states[index];
            droppedBoxTake(player, box, a.got);
            a.got |= kGotItem;
            if (w.heard != nullptr)
                w.heard->add(CommonSound::GunPickup, nullptr);
            box.active = false;
            actorPlaceBox(a, index);
        }

        /// Player `p` no longer at the mounted gun they had, if any.
        inline void netTankLetGo(NetMatch &match, LogicWorld &w, int p)
        {
            const int tank = match.tankOf[p] - 1;
            match.tankOf[p] = 0;
            if (tank < 0 || tank >= w.recordCount)
                return;
            w.states[tank].phase = 0;
            w.states[tank].timer = -1;
        }

        /// Another player at a mounted gun (a Tank event): it is theirs,
        /// turning to where they turn it -- nobody here may take it -- and
        /// what they fired is seen and heard.
        inline void netTankApply(NetMatch &match, LogicWorld &w, int from, const NetEvent &event)
        {
            const int tank = event.v[0];
            if (match.tankOf[from] != tank + 1 || event.a == kNetTankLetGo)
                netTankLetGo(match, w, from);
            if (event.a == kNetTankLetGo)
                return;
            match.tankOf[from] = static_cast<std::int16_t>(tank + 1);
            LogicState &state = w.states[tank];
            state.phase = 1;
            state.travel[0] = static_cast<std::uint16_t>(event.v[1]);
            state.travel[1] = event.v[2];
            if (event.a != kNetTankFired)
                return;
            const fx at[3] = {event.v[3] * 1024, event.v[4] * 1024, event.v[5] * 1024};
            PlayerState ghost = netGhost(match, w, from);
            const bool sharing = w.sharing;
            w.sharing = false;
            tankShown(w, ghost, tank, at);
            w.sharing = sharing;
        }

        /// The mounted gun this console's player mans, told the others:
        /// taken and turned (no more often than kNetTankAimMs), each round
        /// fired, let go. And one whose player has gone is let go here.
        inline void netTankTick(NetMatch &match, LogicWorld &w, int ms)
        {
            for (int p = 0; p < kNetPlayers; ++p)
            {
                if (match.tankOf[p] != 0 && !netHere(match, p))
                    netTankLetGo(match, w, p);
            }
            const int held = tankManned(w), was = match.tankHeld;
            LogicWorld::TankShot &shot = w.tankShot.value;
            if (held != was)
            {
                match.tankHeld = static_cast<std::int16_t>(held);
                match.tankAimSaid = -1;
                match.tankAimMs = 0;
            }
            if (match.tankAimMs > 0)
                match.tankAimMs -= ms;
            // (one taken in place of another lets go of the first where it is told)
            NetEvent event = netEvent(NetEventType::Tank, kNetTankLetGo, was);
            if (held < 0)
            {
                shot.tank = -1;
                if (was >= 0)
                    netSay(match, event);
                return;
            }
            const LogicState &state = w.states[held];
            const int yaw = static_cast<std::uint16_t>(state.travel[0]), pitch = static_cast<std::int16_t>(state.travel[1]);
            const std::int32_t aim = yaw | (pitch & 0xFFFF) << 16;
            event.v[0] = static_cast<std::int16_t>(held);
            event.v[1] = static_cast<std::int16_t>(yaw);
            event.v[2] = static_cast<std::int16_t>(pitch);
            if (shot.tank == held)
            {
                event.a = kNetTankFired;
                for (int k = 0; k < 3; ++k)
                    event.v[3 + k] = static_cast<std::int16_t>(shot.at[k] >> 10);
            }
            else if (aim != match.tankAimSaid && match.tankAimMs <= 0)
                event.a = kNetTankTurned;
            else
                return;
            netSay(match, event);
            shot.tank = -1;
            match.tankAimSaid = aim;
            match.tankAimMs = kNetTankAimMs;
        }

#if HLDS_WITH(OPFOR)
        /// The host: the map's pictures on the screen (ctf_hudicon) as its
        /// map has them, the others told of each change.
        inline void netIconTick(NetMatch &match, const LogicWorld &w)
        {
            std::int16_t shown[kHudIconSlots] = {};
            for (int r = 0; r < w.recordCount; ++r)
            {
                const LogicRecord &record = w.records[r];
                if (record.kind == static_cast<std::uint8_t>(LogicKind::HudIcon) && w.states[r].running &&
                    record.extra[0] < static_cast<std::uint32_t>(kHudIconSlots))
                    shown[record.extra[0]] = static_cast<std::int16_t>(r + 1);
            }
            for (int s = 0; s < kHudIconSlots; ++s)
            {
                if (shown[s] == match.iconShown[s])
                    continue;
                match.iconShown[s] = shown[s];
                netSay(match, netEvent(NetEventType::Icon, s, shown[s]));
            }
        }
#endif

        /// The map's boxes for the dead (the converter's, EntityCook.cpp):
        /// its first dormant weaponbox, and how many like it follow.
        inline void netBoxesFind(NetMatch &match, const ActorWorld &a)
        {
            match.boxFirst = -1;
            match.boxCount = 0;
            const int records = a.records == nullptr ? 0 : (a.recordCount < a.count ? a.recordCount : a.count);
            auto isBox = [&](int i)
            {
                const ActorRecord &record = a.records[i];
                return record.kind == static_cast<std::uint8_t>(ActorKind::Item) && (record.flags & kActorDormant) &&
                       static_cast<std::uint8_t>(record.item) == static_cast<std::uint8_t>(ItemKind::Weaponbox);
            };
            for (int i = 0; i < records && match.boxFirst < 0; ++i)
            {
                if (!isBox(i))
                    continue;
                match.boxFirst = static_cast<std::int16_t>(i);
                while (i + match.boxCount < records && match.boxCount < kNetBoxes && isBox(i + match.boxCount))
                    ++match.boxCount;
            }
            for (std::int32_t &ms : match.boxMs)
                ms = 0;
        }

        /// The Box event of a box: the box (its kNetBoxes), which way it
        /// faces (65536ths of a turn), what is in it; from where (Q12), and
        /// how fast it goes (units a second).
        inline NetEvent netBoxEvent(int box, std::uint16_t yaw, int weapon, int grenades, int rounds, int carried,
                                     const fx *at, const int *velocity)
        {
            auto within = [](int v, int most) { return v < 0 ? 0 : (v > most ? most : v); };
            auto speed = [](int v, int shift)
            {
                const int s = v >> shift;
                return (s < -127 ? -127 : (s > 127 ? 127 : s)) & 0xFF;
            };
            // (Up rounded up: never under what it lies on.)
            return netEvent(NetEventType::Box, (box & 15) | (yaw >> 12) << 4,
                            within(weapon, 31) | within(grenades, 15) << 5 | within(rounds, 127) << 9,
                            within(carried, 255) | speed(velocity[2], 4) << 8, fxToInt(at[0]), fxToInt(at[1]),
                            (at[2] + kFxOne - 1) >> kFxShift, speed(velocity[0], 3) | speed(velocity[1], 3) << 8);
        }

        /// What this console's player, dead, leaves (PackDeadPlayerItems, a
        /// match's GR_PLR_DROP_GUN_ACTIVE and GR_PLR_DROP_AMMO_ACTIVE): the
        /// weapon in hand, with the rounds in it, and all that is carried
        /// for it; thrown from where they were at their speed and a fifth
        /// more, facing their way.
        inline NetEvent netBoxOf(PlayerState &player, std::uint16_t yaw)
        {
            const int weapon = player.inv.current < kWeaponCount ? player.inv.current : kWeaponNone;
            std::int16_t *carried = nullptr;
            const std::int16_t *clip = weaponRounds(player, weapon, carried);
            const Arsenal *ars = player.arsenal;
            const int rounds = clip != nullptr ? *clip
                               : weapon == kWeaponRpg && ars != nullptr && (ars->have & kArsenalRpgLoaded) ? 1
                                                                                                            : 0;
            // (A fifth more: 13107 65536ths.)
            int velocity[3];
            for (int i = 0; i < 3; ++i)
            {
                const int units = fxToInt(player.velocity[i]);
                velocity[i] = units + ((units * 13107) >> 16);
            }
            return netBoxEvent(0, yaw, weapon, weapon == kWeaponMp5 ? player.inv.ammoAr : 0, rounds,
                               carried != nullptr ? *carried : 0, player.origin, velocity);
        }

        /// Box event `event`'s box put down, and thrown.
        inline void netBoxPut(NetMatch &match, LogicWorld &w, const NetEvent &event)
        {
            const int box = event.a & 15;
            if (w.actors == nullptr || w.world == nullptr || box >= match.boxCount)
                return;
            ActorWorld &a = *w.actors;
            const int index = match.boxFirst + box;
            actorSetup(a, index, a.records[index], *w.world);
            ActorState &left = a.states[index];
            left.flags &= static_cast<std::uint8_t>(~kActorDormant);
            left.yaw = static_cast<std::uint16_t>((event.a >> 4) << 12);
            const auto bits = static_cast<std::uint16_t>(event.v[0]);
            left.gun = static_cast<std::uint8_t>(bits & 31);
            left.bursts = static_cast<std::uint8_t>((bits >> 5) & 15);
            left.ammo = static_cast<std::uint8_t>(bits >> 9);
            left.mood = static_cast<std::uint8_t>(event.v[1] & 0xFF);
            for (int i = 0; i < 3; ++i)
                left.pos[i] = fxFromInt(event.v[2 + i]);
            left.velocity[0] = fxFromInt(static_cast<std::int8_t>(event.v[5] & 0xFF) * 8);
            left.velocity[1] = fxFromInt(static_cast<std::int8_t>((event.v[5] >> 8) & 0xFF) * 8);
            left.velocity[2] = fxFromInt(static_cast<std::int8_t>((event.v[1] >> 8) & 0xFF) * 16);
            left.airborne = true;
            left.groundMover = -1;
            actorPlaceBox(a, index);
            match.boxMs[box] = kNetBoxMs;
            match.boxSaid[box] = event;
        }

        /// The host: a box left, put down in the next free place -- or, if
        /// all are taken, in the place of the one that has lain longest --
        /// and the others told which.
        inline void netBoxLeave(NetMatch &match, LogicWorld &w, const NetEvent &event)
        {
            if (match.boxCount == 0)
                return;
            int box = 0;
            for (int b = 1; b < match.boxCount && match.boxMs[box] != 0; ++b)
            {
                if (match.boxMs[b] < match.boxMs[box])
                    box = b;
            }
            NetEvent put = event;
            put.a = static_cast<std::uint8_t>((event.a & 0xF0) | box);
            netBoxPut(match, w, put);
            match.host().out.add(put);
        }

        /// The host: the item that is actor `index` is `who`'s; it is back
        /// after its time.
        inline void netGrant(NetMatch &match, LogicWorld &w, PlayerState &player, int index, int who)
        {
            ActorWorld &a = *w.actors;
            if (index < 0 || index >= a.count || !a.states[index].active ||
                a.states[index].kind != static_cast<std::uint8_t>(ActorKind::Item))
                return; // (someone else has it already)
            const auto item = static_cast<ItemKind>(a.states[index].item);
#if HLDS_WITH(OPFOR)
            // (A power-up: one at a time. Theirs until they die: away till
            // then, and not on the clock of the rest.)
            NetMatch::NetPowerup *powerup = nullptr;
            bool carries = false;
            for (NetMatch::NetPowerup &up : match.powerups)
            {
                carries = carries || (up.away && up.carrier == who);
                if (up.actor == index)
                    powerup = &up;
            }
            if (powerup != nullptr && carries)
                return;
#endif
            // (Weapons stay: a weapon is given, and is still there for the
            // next -- who has not got it: HlMonsters.hpp asks only then.)
            const bool stays = !match.isCoop() && match.rules.has(kRuleWeaponsStay) && itemViewModel(item) != nullptr;
            const bool left = index >= match.boxFirst && index < match.boxFirst + match.boxCount;
            if (who == match.me && left)
                netBoxTake(w, player, index);
            else if (who == match.me)
                itemPickUp(w, player, index);
            a.states[index].active = stays;
            actorPlaceBox(a, index);
            match.host().out.add(netEvent(NetEventType::Taken, who, index, stays ? 1 : 0));
            if (stays || match.isCoop()) // (a mission's things are there once)
                return;
            // (A box a player left: gone for good.)
            if (left)
            {
                match.boxMs[index - match.boxFirst] = 0;
                return;
            }
#if HLDS_WITH(OPFOR)
            if (powerup != nullptr)
            {
                powerup->carrier = static_cast<std::uint8_t>(who);
                powerup->away = true;
                powerup->awayMs = 0;
                return;
            }
#endif
            for (NetMatch::Taken &slot : match.taken)
            {
                if (slot.actor >= 0)
                    continue;
                slot.actor = static_cast<std::int16_t>(index);
                slot.ms = item == ItemKind::HealthKit || item == ItemKind::Battery || item == ItemKind::LongJump
                              ? kNetItemBackMs
                              : kNetWeaponBackMs;
                break;
            }
        }

        inline int netSpot(NetMatch &match);
        inline void netPutAt(NetMatch &match, PlayerState &player, int s);
        /// An event from another console, taken here.
#if HLDS_WITH(OPFOR)
        /// How often a flag's carrier is told again what to do with it.
        inline constexpr int kNetCtfRemindMs = 20000;
        /// NetMatch::ctfHeard: a flag taken by Black Mesa, by Opposing Force;
        /// a capture by each; a round from the backpack.
        inline constexpr std::uint8_t kCtfHeardTakenBm = 1, kCtfHeardTakenOf = 2, kCtfHeardCaptureBm = 4,
                                      kCtfHeardCaptureOf = 8, kCtfHeardBackpack = 16;
        /// What has happened to the flag of `team` (kNetFlag*, by `who`), as
        /// the game says it to this console's player in the middle of the
        /// screen: whether it is theirs, and whose team did it. Nothing when
        /// it is dropped, or comes back by itself; nothing to one on no team.
        inline void netCtfSaid(NetMatch &match, int who, int team, int what)
        {
            // (Heard by all, by the team that took or captured it: the
            // other's flag.)
            const bool byBlackMesa = team != kCtfBlackMesa;
            if (what == kNetFlagTaken)
                match.ctfHeard |= byBlackMesa ? kCtfHeardTakenBm : kCtfHeardTakenOf;
            else if (what == kNetFlagCaptured)
                match.ctfHeard |= byBlackMesa ? kCtfHeardCaptureBm : kCtfHeardCaptureOf;
            if (match.me >= kNetPlayers)
                return;
            const int mine = match.profiles[match.me].team;
            if (mine != kCtfBlackMesa && mine != kCtfOpposingForce)
                return;
            const bool ours = team == mine, me = who == match.me;
            if (what == kNetFlagTaken)
            {
                match.ctfLine = static_cast<std::int8_t>(
                    ours ? kCtfLineLost
                         : !me ? kCtfLineTeamGot
                               : (match.flags[mine].state == kNetFlagHome ? kCtfLineGot : kCtfLineMissing));
                if (me)
                    match.ctfRemindMs = kNetCtfRemindMs;
            }
            else if (what == kNetFlagCaptured)
                match.ctfLine = static_cast<std::int8_t>(ours ? kCtfLineOursCaptured : me ? kCtfLineCaptured : kCtfLineTeamCaptured);
            else if (what == kNetFlagReturned && who < kNetPlayers)
                match.ctfLine = static_cast<std::int8_t>(ours ? kCtfLineOursBack : kCtfLineTheirsBack);
        }

        /// Every console: the line for its player to see, from the map's
        /// own (kMessageCtf); and the carrier's reminder, each twenty
        /// seconds they keep the flag.
        inline void netCtfLines(NetMatch &match, LogicWorld &w, int ms)
        {
            if (!match.rules.ctf() || match.me >= kNetPlayers)
                return;
            const int mine = match.profiles[match.me].team;
            bool carrying = false;
            for (int t = 1; t <= 2; ++t)
                carrying = carrying || (match.flags[t].state == kNetFlagCarried && match.flags[t].carrier == match.me);
            if (carrying && (mine == kCtfBlackMesa || mine == kCtfOpposingForce) && (match.ctfRemindMs -= ms) <= 0)
            {
                match.ctfRemindMs = kNetCtfRemindMs;
                match.ctfLine = static_cast<std::int8_t>(match.flags[mine].state == kNetFlagHome ? kCtfLineGot : kCtfLineMissing);
            }
            if (match.ctfLine < 0)
                return;
            const int line = match.ctfLine;
            match.ctfLine = -1;
            const LevelView *level = w.level;
            for (std::uint32_t i = 0; level != nullptr && i < level->messageCount; ++i)
            {
                if (!(level->messages[i].flags & kMessageCtf))
                    continue;
                // (The map's lines are together, in order.)
                const std::uint32_t at = i + static_cast<std::uint32_t>(line);
                if (at < level->messageCount && (level->messages[at].flags & kMessageCtf) && w.shownCount < 4)
                    w.shown[w.shownCount++] = static_cast<std::uint16_t>(at);
                return;
            }
        }

        /// The host: the flag of `team` says what has happened to it (it is
        /// as it now is), to everyone, and here.
        inline void netFlagSay(NetMatch &match, int team, int what, int who, bool quiet = false)
        {
            const NetMatch::NetFlag &flag = match.flags[team];
            match.host().out.add(netEvent(NetEventType::Flag, who, team | what << 2 | (quiet ? 128 : 0),
                                          flag.pos[0] / 1024, flag.pos[1] / 1024, flag.pos[2] / 1024,
                                          (match.captures[1] & 0xFF) | (match.captures[2] & 0xFF) << 8));
            if (!quiet)
            {
                netNotice(match, NetEventType::Flag, who, team | what << 2);
                netCtfSaid(match, who, team, what);
            }
        }

        /// A client: what the host says of a flag.
        inline void netFlagHeard(NetMatch &match, const NetEvent &event)
        {
            const int team = event.v[0] & 3, what = (event.v[0] >> 2) & 3;
            if (team != 1 && team != 2)
                return;
            NetMatch::NetFlag &flag = match.flags[team];
            flag.state = what == kNetFlagTaken ? kNetFlagCarried : what == kNetFlagLost ? kNetFlagDropped : kNetFlagHome;
            flag.carrier = what == kNetFlagTaken && event.a < kNetPlayers ? event.a : kNetPlayers;
            for (int i = 0; i < 3; ++i)
                flag.pos[i] = static_cast<fx>(event.v[1 + i]) * 1024;
            const auto both = static_cast<std::uint16_t>(event.v[4]);
            match.captures[1] = static_cast<std::int16_t>(both & 0xFF);
            match.captures[2] = static_cast<std::int16_t>(both >> 8);
            if (!(event.v[0] & 128))
            {
                netNotice(match, NetEventType::Flag, event.a, team | what << 2);
                netCtfSaid(match, event.a, team, what);
            }
        }
#endif

        /// The host: console `from` is in, called `name`: everyone's name to
        /// everyone, as the newcomer has none yet, and what else it needs.
        inline void netWelcome(NetMatch &match, int from, const char *name)
        {
            std::memcpy(match.names[from], name, kNetTextBytes);
            match.names[from][kNetTextBytes - 1] = 0;
            for (int p = 0; p < kNetPlayers; ++p)
            {
                if (!netHere(match, p) && p != from)
                    continue;
                NetEvent roster;
                roster.type = NetEventType::Roster;
                roster.a = static_cast<std::uint8_t>(p);
                std::memcpy(roster.text, match.names[p], kNetTextBytes);
                match.host().out.add(roster);
            }
            netTellAll(match);
            netNotice(match, NetEventType::Hello, from);
        }

        /// The host: player `p` would watch, or play: done, unless as many
        /// play already as may -- and everyone told who watches, either way.
        /// (Not once the match is over: its scores are taken. And never the
        /// host's own: the others' match hangs on that console, whose player
        /// is one of them.)
        inline void netSetWatch(NetMatch &match, int p, bool watch)
        {
            if (watch != netWatching(match, p) && !match.over &&
                (watch ? p != match.me : netPlayerCount(match) < match.rules.most))
            {
                match.watching = static_cast<std::uint8_t>(match.watching ^ 1u << p);
                netPickTeam(match, p);
                if (p != match.me)
                    netNotice(match, NetEventType::Watch, p, watch ? 1 : 0);
            }
            match.host().out.add(netEvent(NetEventType::Watch, 0, match.watching));
        }

        inline void netApply(NetMatch &match, LogicWorld &w, PlayerState &player, const NetEvent &event)
        {
            // (No map is loaded in the lobby: `playing` guards everything
            // that touches one.)
            const int from = event.from;
            const bool host = match.role == NetMatch::Role::Host;
            // (Every event is a player's: one said to be no one's is not
            // the game's, whatever else it says.)
            if (from >= kNetPlayers)
                return;
#if HLDS_WITH(DECAY)
            if (coopApply(match, w, player, event))
                return;
#endif
            switch (event.type)
            {
            case NetEventType::Hello:
                if (host && from > 0 && from < kNetPlayers)
                {
                    // (One it has let go, come back.)
                    if (netBanned(match, from))
                    {
                        match.host().out.add(netEvent(NetEventType::Bye, from, kNetRefuseKicked));
                        break;
                    }
                    // (A match on, and no place held for it: the host is
                    // asked, if it would be; else nobody new.)
                    if (match.strangers & 1u << from)
                    {
#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
                        // (A mission: its key says whether it may, NetGame.)
                        if (match.isCoop())
                        {
                            std::memcpy(match.knockNames[from], event.text, kNetTextBytes);
                            match.knockNames[from][kNetTextBytes - 1] = 0;
                            break;
                        }
#endif
#ifndef HLDS_CHILD
                        if (match.doorOpen && !match.over)
                        {
                            // (How it looks, it says next: kept for then.)
                            match.profiles[from] = NetProfile();
                            std::memcpy(match.knockNames[from], event.text, kNetTextBytes);
                            match.knockNames[from][kNetTextBytes - 1] = 0;
                            match.knocking = static_cast<std::uint8_t>(match.knocking | 1u << from);
                            match.host().out.add(netEvent(NetEventType::Door, from,
                                                          static_cast<int>(match.rules.mapHash & 0xFFFF),
                                                          static_cast<int>(match.rules.mapHash >> 16)));
                            break;
                        }
#endif
                        match.host().out.add(netEvent(NetEventType::Bye, from, kNetRefuseMatchOn));
                        break;
                    }
                    // (More than the rules let play: told so, and nothing more.
                    // Counted as they came: the host and those it has let in,
                    // whom it knows by name. Who watches is not counted, back
                    // to their place either.)
                    int here = netWatching(match, from) ? 1 : 2;
                    for (int p = 1; p < kNetPlayers; ++p)
                        here += p != from && match.names[p][0] != 0 && netPlays(match, p) ? 1 : 0;
                    if (here > match.rules.most)
                    {
                        match.host().out.add(netEvent(NetEventType::Bye, from, kNetRefuseFull));
                        break;
                    }
                    netWelcome(match, from, event.text);
                }
                break;
            case NetEventType::Roster:
                if (!host && event.a < kNetPlayers)
                {
                    std::memcpy(match.names[event.a], event.text, kNetTextBytes);
                    match.names[event.a][kNetTextBytes - 1] = 0;
#ifndef HLDS_CHILD
                    // (Its own: it is in.)
                    match.atDoor = match.atDoor && event.a != match.me;
#endif
                }
                break;
            case NetEventType::Shot:
#if HLDS_WITH(DECAY)
                if (host && match.isCoop() && match.playing)
                    coopShotHeard(match, w, event.a, event.v[2] != 0);
#endif
                if (from != match.me && from < kNetPlayers && match.playing && w.heard != nullptr &&
                    event.a > kWeaponCrowbar && event.a < kWeaponCount && event.a != kWeaponGrenade &&
                    event.a != kWeaponEgon && event.a != kWeaponSatchel && event.a != kWeaponTripmine)
                {
#if HLDS_WITH(DECAY)
                    if (match.isCoop() && event.a >= kWeaponFirstOpFor)
                    {
                        coopShotShow(match, w, from, event);
                        break;
                    }
#endif
                    // (Its own. Not the egon's, which fires a dozen times a
                    // second, nor what is only put down.)
                    CommonSound shot = event.a == kWeaponGauss       ? CommonSound::GaussFire
                                       : event.a == kWeaponRpg       ? CommonSound::RocketFire
                                       : event.a == kWeaponHornetgun ? CommonSound::HornetFire1
                                       : event.a == kWeaponSnark     ? CommonSound::SnarkDeploy
                                                                     : gunKind(event.a).fire[0];
#if HLDS_WITH(OPFOR)
                    // (Opposing Force's: none for a blow, heard where it
                    // lands; the spore launcher's other trigger its own.)
                    switch (event.a)
                    {
                    case kWeaponKnife:
                    case kWeaponPipeWrench: shot = CommonSound::Count; break;
                    case kWeaponGrapple: shot = CommonSound::GrappleFire; break;
                    case kWeaponEagle: shot = CommonSound::EagleShot; break;
                    case kWeaponM249: shot = CommonSound::SawFire1; break;
                    case kWeaponDisplacer: shot = CommonSound::DisplacerFire; break;
                    case kWeaponSniper: shot = CommonSound::SniperFire; break;
                    case kWeaponSpores: shot = event.v[2] != 0 ? CommonSound::SporeAltFire : CommonSound::SporeFire; break;
                    case kWeaponShock: shot = CommonSound::ShockFire; break;
                    case kWeaponPenguin: shot = CommonSound::SnarkHunt2; break;
                    default: break;
                    }
                    if (shot != CommonSound::Count)
#endif
                    w.heard->add(shot, match.glide[from].pos, 110, kRadiusLarge);
                }
                break;
            case NetEventType::Hit:
#if HLDS_WITH(OPFOR)
                if (host && match.playing && event.v[0] > 0 && !netTeammates(match, from, event.a))
                    netCtfShot(match, event.a, from);
#endif
                if (event.a == match.me && from != match.me && match.playing && !match.over && player.health > 0 &&
                    event.v[0] > 0 && static_cast<std::uint8_t>(event.v[1]) == match.spawns &&
                    !netTeammates(match, from, match.me))
                {
                    playerHurt(player, event.v[0], from < kNetPlayers ? match.glide[from].pos : nullptr);
                    match.blamed = from;
                    match.blameMs = kNetBlameMs;
#if HLDS_WITH(OPFOR)
                    if (event.v[2] > match.shellMs)
                        match.shellMs = event.v[2];
#endif
                }
                break;
#if HLDS_WITH(OPFOR)
            case NetEventType::Away:
                // The displacer's ball met this player (this life of
                // theirs): to one of the places players come in at, as the
                // game's ball sends a player in a match.
                if (event.a == match.me && from != match.me && match.playing && !match.over && player.health > 0 &&
                    static_cast<std::uint8_t>(event.v[0]) == match.spawns)
                {
                    const int s = netSpot(match);
                    if (s >= 0)
                    {
                        netPutAt(match, player, s);
                        for (int i = 0; i < 3; ++i)
                            player.velocity[i] = 0;
                        player.origin[2] += kFxOne;
                        player.onGround = false;
                        player.groundMover = -1;
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::DisplacerSelf, nullptr, 127, 0);
                    }
                }
                break;
#endif
            case NetEventType::Burst:
                if (from != match.me && match.playing && !match.over)
                {
                    // (Seen and heard: who it hurt is told by who let it go.)
                    const fx at[3] = {event.v[0] * 1024, event.v[1] * 1024, event.v[2] * 1024};
#if HLDS_WITH(DECAY)
                    if (match.isCoop() && event.a == kNetBurstDisplacer)
                    {
                        if (w.actors != nullptr)
                            effectAdd(*w.actors, kEffectRing, at, nullptr, decay::displacer::kReach, 400).colour =
                                decay::displacer::kRingColour;
                        break;
                    }
#endif
#if HLDS_WITH(OPFOR)
                    if (event.a == kNetBurstSpore)
                    {
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::SporeImpact, at, 127, kRadiusLarge);
                        if (w.actors != nullptr)
                        {
                            effectAdd(*w.actors, kEffectSplat, at, nullptr, 64, 500);
                            Effect &glow = effectAdd(*w.actors, kEffectSprite, at, nullptr, 48, 300);
                            glow.sprite = static_cast<std::uint16_t>(CommonSprite::Glow);
                            glow.colour = 0x1388; // (green, as the spore's own)
                        }
                        break;
                    }
                    if (event.a == kNetBurstDisplacer)
                    {
                        if (w.heard != nullptr)
                            w.heard->add(CommonSound::DisplacerTeleport, at, 127, kRadiusLarge);
                        break;
                    }
#endif
                    explodeAt(w, player, at, 100, true, true, false, grenadeSmoke(100), true);
                }
                break;
            case NetEventType::Died:
                if (from != match.me && !match.over)
                {
                    netNotice(match, NetEventType::Died, from, event.a);
                    netCount(match, from, event.a);
                }
                if (host)
                    netScore(match, from, event.a);
#if HLDS_WITH(DECAY)
                if (host && match.isCoop() && from != match.me)
                    coopDied(match, w, player, from);
#endif
                break;
            case NetEventType::Score:
                if (!host && event.a < kNetPlayers)
                {
                    match.frags[event.a] = event.v[0];
                    match.deaths[event.a] = event.v[1];
                    match.teamFrags[1] = event.v[2];
                    match.teamFrags[2] = event.v[3];
#if HLDS_WITH(OPFOR)
                    match.ctfPoints[event.a] = event.v[4];
#endif
                }
                break;
            case NetEventType::Rules:
                if (!host)
                {
                    match.rules.mode = static_cast<std::uint8_t>(event.v[0]);
                    match.rules.flags = static_cast<std::uint16_t>(event.v[1]);
                    match.rules.most = static_cast<std::uint8_t>(event.v[2] < 2 ? 2 : (event.v[2] > kNetPlayers ? kNetPlayers : event.v[2]));
                    match.rules.mapHash = static_cast<std::uint16_t>(event.v[3]) |
                                          static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[4])) << 16;
                    match.rules.frags = static_cast<std::uint8_t>(event.v[5] & 0xFF);
                    match.rules.minutes = static_cast<std::uint8_t>((event.v[5] >> 8) & 0xFF);
                    ++match.profileStamp; // (what the lobby shows has changed)
                }
                break;
            case NetEventType::NextDecided:
                if (!host)
                {
                    std::memcpy(match.nextName, event.text, kNetTextBytes);
                    match.nextName[kNetTextBytes - 1] = 0;
                    // (By a vote: all of its name is known.)
                    if (event.a >= 1 && event.a <= match.vote.count)
                        std::memcpy(match.nextName, match.vote.names[event.a - 1], NetVote::kNameBytes);
                    ++match.final.stamp;
                    match.vote.decided = static_cast<std::int8_t>(event.a >= 1 && event.a <= NetVote::kMost ? event.a - 1 : -1);
                    ++match.vote.stamp;
                }
                break;
            case NetEventType::NextTurn:
                if (!host)
                {
                    match.vote.chooser = static_cast<std::int8_t>(event.a < kNetPlayers ? event.a : -1);
                    ++match.vote.stamp;
                }
                break;
            case NetEventType::NextOpen:
                if (!host)
                {
                    match.vote.open = true;
                    ++match.vote.stamp;
                }
                break;
            case NetEventType::NextMap:
                // (The vote given up, before it came to anything.)
                if (!host && event.a == kNetVoteCancel)
                    match.vote = NetVote();
                else if (!host)
                    match.vote.setName(event.a & ~kNetVoteNameRest, (event.a & kNetVoteNameRest) != 0, event.text);
                break;
            case NetEventType::NextPick:
                if (host && match.vote.cast(from, event.a))
                    netSayTally(match, event.a);
                break;
            case NetEventType::NextTally:
                if (!host)
                {
                    if (event.a < NetVote::kMost)
                        match.vote.tally[event.a] = static_cast<std::uint8_t>(event.v[0]);
                    ++match.vote.stamp;
                }
                break;
            case NetEventType::RulesMore:
                if (!host)
                {
                    match.rules.chatSeconds = static_cast<std::uint8_t>(event.v[0] < 5 ? 5 : (event.v[0] > 30 ? 30 : event.v[0]));
                    match.rules.nextMode = static_cast<std::uint8_t>(event.v[1]);
                    match.rules.totals = event.v[2] != 0;
                    match.rules.demo = static_cast<std::uint8_t>(event.v[4]);
                    match.rules.demoLongest = static_cast<std::uint16_t>(event.v[5]);
                    match.rules.demoMusic = event.a;
                    match.rules.voteSeconds = static_cast<std::uint8_t>(event.v[3] < 5 ? 5 : (event.v[3] > 150 ? 150 : event.v[3]));
                }
                break;
            case NetEventType::Profile:
                if (from < kNetPlayers)
                {
                    NetProfile &profile = match.profiles[from];
                    const std::uint32_t hash =
                        static_cast<std::uint16_t>(event.v[4]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[5])) << 16;
                    if (hash != profile.sprayHash)
                        profile.pieces = 0;
                    profile.known = true;
                    profile.model = static_cast<std::uint8_t>(event.v[0] >= 0 && event.v[0] < kCharacterCount ? event.v[0] : 0);
                    profile.top = static_cast<std::uint8_t>(event.v[1] & 0xFF);
                    profile.bottom = static_cast<std::uint8_t>((event.v[1] >> 8) & 0xFF);
                    profile.asked = static_cast<std::uint8_t>(event.v[2]);
                    profile.sprayColour = static_cast<std::uint8_t>(event.v[3]);
                    profile.sprayHash = hash;
                    ++match.profileStamp;
                    if (host && from != match.me)
                        netPickTeam(match, from);
                }
                break;
            case NetEventType::SprayPiece:
                if (from < kNetPlayers && event.a < kNetSprayPieces)
                {
                    NetProfile &profile = match.profiles[from];
                    for (int i = 0; i < 12; ++i)
                    {
                        const int at = event.a * 12 + i;
                        if (at < kNetSprayBytes)
                            profile.spray[at] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(event.v[i / 2]) >> ((i & 1) * 8));
                    }
                    profile.pieces |= 1u << event.a;
                    ++match.profileStamp;
                }
                break;
#if HLDS_WITH(OPFOR)
            case NetEventType::Flag:
                if (!host)
                    detail::netFlagHeard(match, event);
                break;
            case NetEventType::Aim:
                // A mortar's gun, as the player who turned it has it.
                if (from != match.me && event.v[0] >= 0 && event.v[0] < w.recordCount && w.actors != nullptr &&
                    w.records[event.v[0]].kind == static_cast<std::uint8_t>(LogicKind::Mortar))
                {
                    for (int i = 0; i < w.actors->count; ++i)
                    {
                        ActorState &gun = w.actors->states[i];
                        if (gun.kind == static_cast<std::uint8_t>(ActorKind::Mortar) &&
                            gun.name == w.records[event.v[0]].name)
                        {
                            gun.aimPitch = event.v[1];
                            gun.aimYaw = event.v[2];
                        }
                    }
                }
                break;
#endif
            case NetEventType::Team:
                if (!host && event.a < kNetPlayers)
                {
                    match.profiles[event.a].team = static_cast<std::uint8_t>(event.v[0] == 1 || event.v[0] == 2 ? event.v[0] : 0);
                    ++match.profileStamp;
                }
                break;
#ifndef HLDS_CHILD
            case NetEventType::Chat:
                // (Its own, back from the host: kept already, as it was said.)
                if (match.chatLog != nullptr && from != match.me && from < kNetPlayers && (event.a & 0x7F) < kNetChatPieces)
                {
                    char *in = match.chatLog->in[from];
                    const int at = (event.a & 0x7F) * 12;
                    std::memcpy(in + at, event.text, 12);
                    if (event.a & kNetChatLast)
                    {
                        in[at + 12 < kNetChatBytes ? at + 12 : kNetChatBytes - 1] = 0;
                        detail::netChatKeep(match, from, in);
                        std::memset(in, 0, kNetChatBytes);
                    }
                }
                break;
#endif
            case NetEventType::Spray:
                if (from != match.me && from < kNetPlayers && match.playing)
                {
                    const fx at[3] = {event.v[0] * 1024, event.v[1] * 1024, event.v[2] * 1024};
                    fx normal[3];
                    netUnpackNormal(event.v[3], event.v[4], normal);
                    netSprayPlace(match, from, at, normal);
                }
                break;
            case NetEventType::Take:
                if (host && match.playing)
                    netGrant(match, w, player, event.v[0], from);
                break;
            case NetEventType::Tank:
                if (from != match.me && match.playing && event.v[0] >= 0 && event.v[0] < w.recordCount &&
                    w.records[event.v[0]].kind == static_cast<std::uint8_t>(LogicKind::Tank))
                    netTankApply(match, w, from, event);
                break;
#if HLDS_WITH(OPFOR)
            case NetEventType::Icon:
                if (from == 0 && !host && event.a < kHudIconSlots &&
                    (event.v[0] == 0 ||
                     (event.v[0] <= w.recordCount &&
                      w.records[event.v[0] - 1].kind == static_cast<std::uint8_t>(LogicKind::HudIcon))))
                    match.iconShown[event.a] = event.v[0];
                break;
#endif
            case NetEventType::Box:
                // (A client's, for the host to put somewhere; the host's,
                // where it is.)
                if (match.playing && !match.over)
                {
                    if (host)
                        netBoxLeave(match, w, event);
                    else
                        netBoxPut(match, w, event);
                }
                break;
            case NetEventType::Taken:
                if (!host && match.playing && event.v[0] >= 0 && event.v[0] < w.actors->count)
                {
                    ActorWorld &a = *w.actors;
                    const bool left = event.v[0] >= match.boxFirst && event.v[0] < match.boxFirst + match.boxCount;
                    // (A mission's may be seen to go before this has come.)
                    const bool lies = a.states[event.v[0]].active || match.isCoop();
                    if (event.a == match.me && lies && left)
                        netBoxTake(w, player, event.v[0]);
                    else if (event.a == match.me && lies)
                        itemPickUp(w, player, event.v[0]);
                    // (v[1]: weapons stay, and so does this.)
                    a.states[event.v[0]].active = event.v[1] != 0;
                    actorPlaceBox(a, event.v[0]);
                }
                break;
            case NetEventType::Back:
                if (!host && match.playing && event.v[0] >= 0 && event.v[0] < w.actors->count)
                {
#if HLDS_WITH(OPFOR)
                    // (v[4] 1: back somewhere else, at v[1..3] -- a power-up.)
                    if (event.v[4] == 1)
                    {
                        for (int i = 0; i < 3; ++i)
                            w.actors->states[event.v[0]].pos[i] = static_cast<fx>(event.v[1 + i]) * 1024;
                    }
#endif
                    w.actors->states[event.v[0]].active = true;
                    actorPlaceBox(*w.actors, event.v[0]);
                }
                break;
            case NetEventType::Fire:
                if (from != match.me && from < kNetPlayers && match.playing && event.v[0] >= 0 &&
                    event.v[0] < w.recordCount)
                {
                    // As they did it, by someone standing where they stand;
                    // and nothing of it told back.
                    PlayerState ghost = netGhost(match, w, from);
                    const bool sharing = w.sharing;
#if HLDS_WITH(DECAY)
                    if (match.isCoop() && (!host || (event.a == 0 && logicContinuousUse(w.records[event.v[0]]))))
                        break; // (a charger's is the partner's own to take; they say how much)
#endif
                    w.sharing = false;
                    if (event.a == 0)
                        logicUse(w, ghost, event.v[0], -1, kUseSet);
                    else
                        logicStrike(w, ghost, event.v[0], event.v[1]);
                    w.sharing = sharing;
                }
                break;
            case NetEventType::Bye:
                // (The host's to a client it will not have: for that one
                // alone, and the match goes on for the rest.)
                if (from == 0 && (event.v[0] == kNetRefuseFull || event.v[0] == kNetRefuseKicked || event.v[0] == kNetRefuseLate ||
                                  event.v[0] == kNetRefuseNoRoom || event.v[0] == kNetRefuseIdle ||
                                  event.v[0] == kNetRefuseMatchOn || event.v[0] == kNetRefuseNo || event.v[0] == kNetRefuseMission ||
                                  event.v[0] == kNetRefuseUnlike))
                {
                    if (event.a != match.me || match.me == 0)
                        break;
                    match.refused = static_cast<std::uint8_t>(event.v[0]);
                }
                if (match.passedCount < NetMatch::kMostNotices)
                    match.passed[match.passedCount++] = event;
                break;
            case NetEventType::Watch:
                if (host)
                {
                    if (from != match.me)
                        netSetWatch(match, from, event.v[0] != 0);
                }
                else
                {
                    const auto was = static_cast<unsigned>(match.watching);
                    match.watching = static_cast<std::uint8_t>(event.v[0]);
                    ++match.profileStamp;
                    for (int p = 0; p < kNetPlayers && match.playing; ++p)
                    {
                        if (((was ^ match.watching) >> p) & 1u && p != match.me)
                            netNotice(match, NetEventType::Watch, p, netWatching(match, p) ? 1 : 0);
                    }
                }
                break;
            case NetEventType::Door:
                if (!host && event.a == match.me && match.me != 0)
                {
#ifndef HLDS_CHILD
                    match.atDoor = true;
                    match.doorMap = static_cast<std::uint16_t>(event.v[0]) |
                                    static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[1])) << 16;
#else
                    // (A console sent the game comes in with a match's start alone.)
                    match.refused = kNetRefuseMatchOn;
#endif
                }
                break;
            case NetEventType::Quiet:
                if (!host && event.a < kNetPlayers && event.a != match.me)
                    netNotice(match, NetEventType::Quiet, event.a, event.v[0] != 0 ? 1 : 0);
                break;
            case NetEventType::End:
                // (v[0] 1: given up, with no scores to show.)
                if (!match.over && event.v[0] != 1)
                {
                    match.endDraw = static_cast<std::uint16_t>(event.v[1]);
                    netFinalTake(match);
                }
                if (!match.over && !match.isCoop()) // (a mission says its own end)
                    netNotice(match, NetEventType::End, 0);
                match.over = true;
                [[fallthrough]];
            case NetEventType::Start:
            case NetEventType::Ready:
            case NetEventType::Go:
            case NetEventType::Cancel:
            case NetEventType::Room:
            case NetEventType::Fetch:
            case NetEventType::FetchHave:
            case NetEventType::FetchAgain:
            case NetEventType::FetchNone:
            case NetEventType::DemoWant:
            case NetEventType::DemoHello:
            case NetEventType::DemoHave:
            case NetEventType::MapSum:
            case NetEventType::MapHave:
            case NetEventType::CoopKey:
            case NetEventType::CoopKept:
            case NetEventType::CoopOffer:
            case NetEventType::CoopSeat:
                if (match.passedCount < NetMatch::kMostNotices)
                    match.passed[match.passedCount++] = event;
                break;
            default:
                break;
            }
        }
    } // namespace detail

    // ---------------------------------------------------------- the frames

    /// This console's frame for the air; 0 if there is none to send. (A
    /// client's: `room` bytes at most.)
    inline int netWrite(NetMatch &match, std::uint8_t *bytes, int room = kNetReplyBytes)
    {
        if (match.role == NetMatch::Role::Host)
        {
#ifndef HLDS_CHILD
            // (Who is at the door is nobody the others know of.)
            for (unsigned rest = match.strangers; rest != 0; rest &= rest - 1)
                match.host().players[__builtin_ctz(rest)] = NetPlayer();
#endif
#if HLDS_WITH(DECAY)
            if (match.isCoop())
                return coopFrameWrite(match, bytes, netHostWrite(match.host(), match.mine, bytes, coopFrameRoom(match, kNetCmdBytes)), kNetCmdBytes);
#endif
            return netHostWrite(match.host(), match.mine, bytes);
        }
#if HLDS_WITH(DECAY)
        if (match.role == NetMatch::Role::Client && match.isCoop())
            return coopFrameWrite(match, bytes, netClientWrite(match.client(), match.mine, bytes, coopFrameRoom(match, room)), room);
#endif
        if (match.role == NetMatch::Role::Client)
            return netClientWrite(match.client(), match.mine, bytes, room);
        return 0;
    }
    /// A frame from the air: from client `who`, if this is the host (the
    /// radio says which).
    inline void netRead(NetMatch &match, const std::uint8_t *bytes, int size, int who = 0)
    {
        if (match.role == NetMatch::Role::Host)
            netHostRead(match.host(), who, bytes, size);
        else if (match.role == NetMatch::Role::Client)
            netClientRead(match.client(), bytes, size);
#if HLDS_WITH(DECAY)
        if (match.isCoop() && size > 3)
            coopFrameRead(match, bytes, size, who);
#endif
    }

    // ------------------------------------------------------------ the match

    /// Become the host, or a client. A client is told by the host which
    /// player it is; `token` is what it calls itself until then (anything
    /// but 0, and not what another client is likely to choose).
    /// (The host's.) Whether a player is doing nothing: neither moving,
    /// turning nor changing weapon, as its frames say. A player is idle once
    /// that has lasted the host's minutes (Settings: hostIdleMinutes).
    struct NetIdleWatch
    {
        std::int16_t pos[3] = {0, 0, 0};
        std::uint16_t yaw = 0;
        std::int8_t pitch = 0;
        std::uint8_t weapon = 0;
        std::uint32_t since = 0; ///< when it last did something (or was not counted)

        /// The player as last heard, at `now` (any clock, in `most`'s
        /// units); `counting`: whether it is to be counted now (in a match,
        /// its map loaded). True once it has done nothing for `most` (0:
        /// never).
        bool step(const NetPlayer &p, bool counting, std::uint32_t now, std::uint32_t most)
        {
            const bool same = pos[0] == p.pos[0] && pos[1] == p.pos[1] && pos[2] == p.pos[2] && yaw == p.yaw &&
                              pitch == p.pitch && weapon == p.weapon;
            if (!counting || most == 0 || !same)
            {
                for (int i = 0; i < 3; ++i)
                    pos[i] = p.pos[i];
                yaw = p.yaw;
                pitch = p.pitch;
                weapon = p.weapon;
                since = now;
                return false;
            }
            return now - since >= most;
        }
    };

    /// A match begins, its exchanges kept in `links` (its owner's, from
    /// now until the match is let go: renew(match) forgets them).
    inline void netBegin(NetMatch &match, NetLinks &links, NetMatch::Role role, std::uint16_t token, const char *name)
    {
        renew(match);
        renew(links);
        match.links = &links;
        match.role = role;
        match.me = 0;
        match.client().token = token != 0 ? token : 1;
        match.mine.flags = kNetHere;
        std::strncpy(match.myName, name, kNetTextBytes - 1);
        std::strncpy(match.names[0], role == NetMatch::Role::Host ? name : "", kNetTextBytes - 1);
        if (role == NetMatch::Role::Client)
        {
            NetEvent hello;
            hello.type = NetEventType::Hello;
            std::strncpy(hello.text, name, kNetTextBytes - 1);
            netSay(match, hello);
        }
    }

    namespace detail
    {
        /// A new life given what the map's game_player_equip give
        /// (LogicKind::PlayerEquip), each thing as if picked up: false if
        /// the map has none, and the crowbar and the pistol are given.
        /// A team's give only to a player of `team`. (Those used only, or
        /// with another master, give nothing here, but still stand in for
        /// them.) Opposing Force's maps have them, and Decay's, whose
        /// players have nothing but the suit where there is none, and are
        /// given what one that waits to be used gives too.
        inline bool netEquip(LogicWorld &w, PlayerState &player, int team)
        {
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
            bool any = activeGame == kGameDecay;
#if HLDS_WITH(DECAY)
            if (slavePlayers)
            {
                player.inv.have = 0;
                giveWeapon(player, kWeaponVorti);
                player.inv.current = kWeaponVorti;
                return true;
            }
#endif
            if (any)
                player.inv.have = 1;
            for (int r = 0; r < w.recordCount; ++r)
            {
                const LogicRecord &record = w.records[r];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::PlayerEquip))
                    continue;
                if (!any)
                    player.inv.have = 1; // (the suit)
                any = true;
                // (A team's: theirs only. Another master's: nobody's here.)
                if ((record.extra[0] & 1) || w.aux == nullptr ||
                    (record.extra[1] != 0 ? record.extra[1] != static_cast<std::uint32_t>(team) : record.master != 0))
                    continue;
                for (int a = 0; a < record.auxCount; ++a)
                {
                    // (What the level holds is checked here, not by its
                    // reader: things there are, at most 20 of each.)
                    const LogicAux &thing = w.aux[record.firstAux + a];
                    if (thing.pad >= static_cast<std::uint16_t>(ItemKind::Count))
                        continue;
                    std::uint32_t got = 0;
                    for (std::uint32_t n = 0; n < thing.delayMs && n < 20; ++n)
                        itemTake(player, static_cast<std::uint8_t>(thing.pad), got);
                }
            }
            if (any && !hasWeapon(player, player.inv.current))
                player.inv.current = weaponAfter(player);
            return any;
#else
            (void)w;
            (void)player;
            (void)team;
            return false;
#endif
        }
    } // namespace detail

    namespace detail
    {
        /// Where a player comes in: any of the places nobody is near, by
        /// chance (as the game does); if there is someone near every one,
        /// the one they are farthest from. -1: the map has none.
        inline int netSpot(NetMatch &match)
        {
#if HLDS_WITH(DECAY)
            // (A mission's two have a place each.)
            if (match.isCoop() && match.spawnCount > 0)
                return match.seat(match.me) < match.spawnCount ? match.seat(match.me) : 0;
#endif
            int best = -1, clear = 0;
            std::int64_t bestNearest = -1;
#if HLDS_WITH(OPFOR)
            // (Capture the Flag: the player's team's places; with none, those
            // for either team; with none, any.)
            int want = kNetSpawnAny;
            if (match.rules.ctf())
            {
                const int team = match.profiles[match.me].team;
                for (int s = 0; s < match.spawnCount; ++s)
                {
                    const int its = match.spawnPoints[s].team;
                    if (its == team && team != 0)
                        want = team;
                    else if (its == 0 && want == kNetSpawnAny)
                        want = 0;
                }
            }
#endif
            for (int s = 0; s < match.spawnCount; ++s)
            {
#if HLDS_WITH(OPFOR)
                if (want != kNetSpawnAny && match.spawnPoints[s].team != want)
                    continue;
#endif
                std::int64_t nearest = INT64_MAX / 2;
                for (int p = 0; p < kNetPlayers; ++p)
                {
                    if (p == match.me || !(netPlayer(match, p).flags & kNetAlive))
                        continue;
                    std::int64_t far = 0;
                    for (int i = 0; i < 3; ++i)
                    {
                        const std::int64_t d = fxToInt(match.spawnPoints[s].pos[i]) - netPlayer(match, p).pos[i] / 4;
                        far += d * d;
                    }
                    nearest = far < nearest ? far : nearest;
                }
                if (nearest >= 384 * 384)
                {
                    // (Each clear place in turn has one chance in as many as
                    // there have been of being the one: any of them, evenly.)
                    match.seed = match.seed * 1664525u + 1013904223u;
                    if (((match.seed >> 16) % static_cast<std::uint32_t>(++clear)) == 0)
                        best = s;
                }
                else if (clear == 0 && nearest > bestNearest)
                {
                    bestNearest = nearest;
                    best = s;
                }
            }
            return best;
        }
        /// The player put at place `s`, facing its way.
        inline void netPutAt(NetMatch &match, PlayerState &player, int s)
        {
            for (int i = 0; i < 3; ++i)
                player.origin[i] = match.spawnPoints[s].pos[i];
            fx sine, cosine;
            fxSinCos(match.spawnPoints[s].yaw, sine, cosine);
            player.facingXY[0] = cosine;
            player.facingXY[1] = sine;
        }
    } // namespace detail

    /// The local player is put into the map, at one of its places to come
    /// in at, as they are when the game starts them.
    inline void netSpawn(NetMatch &match, LogicWorld &w, PlayerState &player)
    {
        const int best = detail::netSpot(match);
        {
            // (A new life carries nothing of the last: the later weapons
            // neither -- but they are still the game's to keep.)
            Arsenal *keep = player.arsenal;
            const Cheats *cheats = player.cheats;
            player = PlayerState();
            player.arsenal = keep;
            player.cheats = cheats;
            if (keep != nullptr)
                *keep = Arsenal();
        }
        if (best >= 0)
            detail::netPutAt(match, player, best);
        if (!detail::netEquip(w, player, match.profiles[match.me].team))
        {
            player.inv.have = static_cast<std::uint8_t>(1u | (1u << kWeaponCrowbar) | (1u << kWeaponGlock));
            player.inv.current = kWeaponGlock;
            player.inv.clipGlock = 17;
            player.inv.ammo9mm = 68;
        }
        ++match.spawns;
        match.wasAlive = true;
        match.deadMs = 0;
        match.blamed = kNetPlayers;
        match.blameMs = 0;
#if HLDS_WITH(OPFOR)
        match.shellMs = 0;
#endif
        match.respawned = true;
        if (w.actors != nullptr)
            w.actors->wanted = -1;
        netSay(match, netEvent(NetEventType::Spawned));
    }

#ifndef HLDS_CHILD
    /// Where the body of someone who watches is kept, each way (units): out
    /// of any map, touching nothing.
    inline constexpr int kNetNowhere = 8100;

    /// The local player leaves the world to watch: nobody is hit there, takes
    /// anything or sets anything off. (No death: the score stays. A flag or
    /// a power-up they had is let go by the host, which sees them gone.)
    inline void netStepOut(NetMatch &match, LogicWorld &w, PlayerState &player)
    {
        Arsenal *keep = player.arsenal;
        const Cheats *cheats = player.cheats;
        const bool silent = player.suit.silent;
        tankRelease(w);
        egonQuiet(w, 0);
        player = PlayerState();
        player.arsenal = keep;
        player.cheats = cheats;
        player.suit.silent = silent;
        if (keep != nullptr)
            *keep = Arsenal();
        player.inv.have = 0;
        player.inv.current = kWeaponNone;
        player.onGround = false;
        for (int i = 0; i < 3; ++i)
            player.origin[i] = fxFromInt(kNetNowhere);
        match.steppedOut = true;
        match.watched = -1;
        match.watchMode = NetWatchMode::Behind;
        detail::netNotice(match, NetEventType::Watch, match.me, 1); // (how to look about)
        match.wasAlive = false;
        match.deadMs = 0;
        match.blamed = kNetPlayers;
        match.blameMs = 0;
#if HLDS_WITH(OPFOR)
        match.shellMs = 0;
#endif
        if (w.actors != nullptr)
            w.actors->wanted = -1;
    }

    /// This console's player would watch, or play: the host says whether
    /// they do (netWatching). Not while a match's scores are shown. (The
    /// host's own player never watches.)
    inline void netAskWatch(NetMatch &match, bool watch)
    {
        if (match.role == NetMatch::Role::Host)
            detail::netSetWatch(match, match.me, watch);
        else
            netSay(match, netEvent(NetEventType::Watch, 0, watch ? 1 : 0));
    }

    /// The host: the console at place `p`, at the door, is let in: to watch
    /// until it asks to play, or (`watch` false: the match over) to play.
    inline void netLetIn(NetMatch &match, int p, bool watch = true)
    {
        const std::uint32_t bit = 1u << p;
        match.strangers &= ~bit;
        match.knocking = static_cast<std::uint8_t>(match.knocking & ~bit);
        match.watching = static_cast<std::uint8_t>(watch ? match.watching | bit : match.watching & ~bit);
        match.frags[p] = match.deaths[p] = 0;
        match.kills[p] = match.streaks[p] = match.bestStreaks[p] = match.suicides[p] = 0;
        match.sessionFrags[p] = match.sessionDeaths[p] = 0;
        match.profiles[p].team = 0;
        match.host().players[p].flags = kNetHere;
        detail::netWelcome(match, p, match.knockNames[p]);
        detail::netPickTeam(match, p);
    }

    /// The host: whoever was at place `p` is gone, and their place is not
    /// kept: who comes there next begins as anyone does.
    inline void netSeatEmpty(NetMatch &match, int p)
    {
        const std::uint32_t bit = 1u << p;
        match.strangers &= ~bit;
        match.knocking = static_cast<std::uint8_t>(match.knocking & ~bit);
        if (netWatching(match, p))
        {
            match.watching = static_cast<std::uint8_t>(match.watching & ~bit);
            match.host().out.add(netEvent(NetEventType::Watch, 0, match.watching));
        }
    }
#endif

    /// The map is loaded: the match begins on this console. `firstActor` is
    /// the first of kNetPlayers actor slots that are the map's to spare,
    /// `model` the players' model in its ModelRefs (-1: it has none, and
    /// the others are not seen).
    inline void netStart(NetMatch &match, LogicWorld &w, PlayerState &player, int firstActor, int model,
                         const NetSpawn *spawns, int spawnCount, std::uint32_t seed)
    {
        ActorWorld &a = *w.actors;
        match.firstActor = firstActor;
        match.model = model;
        match.spawnPoints = spawns;
        match.spawnCount = spawnCount;
        match.seed = seed | 1;
        match.playing = true;
        player.suit.silent = true;
        match.over = false;
        match.warned = match.warnDue = false;
        match.nextName[0] = 0;
        match.vote = NetVote();
        match.playedMs = 0;
        match.strangers = 0;
        for (int p = 0; p < kNetPlayers; ++p)
        {
            match.kills[p] = match.streaks[p] = match.bestStreaks[p] = match.suicides[p] = 0;
            // (A seat someone else has taken, or nobody: its totals are not theirs.)
            if (!netHere(match, p) || std::strncmp(match.final.rows[p].name, match.names[p], kNetTextBytes) != 0)
                match.sessionFrags[p] = match.sessionDeaths[p] = 0;
        }
        for (int p = 0; p < kNetPlayers; ++p)
        {
            match.frags[p] = match.deaths[p] = 0;
#if HLDS_WITH(OPFOR)
            match.ctfPoints[p] = 0;
#endif
            match.glide[p] = NetGlide();
            match.pose[p] = 0;
        }
        for (NetMatch::Taken &slot : match.taken)
            slot = NetMatch::Taken();
        a.shared = true;
        a.wanted = -1;
        w.sharing = true;
        // (A mission of Decay's goes by the campaign's rules, whatever the
        // host has set for its matches: a fall costs by its speed, the lamp
        // is theirs to light, the autoaim each player's own to choose.)
        const bool mission = match.isCoop();
        w.weaponsStay.value = !mission && match.rules.has(kRuleWeaponsStay);
        w.flatFalls.value = !mission && !match.rules.has(kRuleRealisticFall);
        w.lampBanned.value = !mission && !match.rules.has(kRuleFlashlight);
        w.matchAutoaim.value = mission ? -1 : match.rules.has(kRuleAutoaim) ? 1 : 0;
#if HLDS_WITH(OPFOR)
        w.mortarMatch.value = LogicWorld::MortarMatch();
        w.mortarMatch.value.on = true;
        match.mortarAim = -1;
#endif
        match.sprayWaitMs = 0;
        for (NetSprayMark &mark : match.sprays)
            mark = NetSprayMark();
        for (int t = 0; t < 3; ++t)
            match.teamFrags[t] = 0;
        w.struckCount = 0;
        // Nobody of the map's own is in a match: no monsters, no people.
        // What lies about to be taken stays, and the furniture.
        // (But a mission of Decay's is all of it, alive.)
        for (int i = 0; i < a.count && !match.isCoop(); ++i)
        {
            ActorState &actor = a.states[i];
            // (And Opposing Force's mortars: the map's guns.)
            const bool stays = actor.kind == static_cast<std::uint8_t>(ActorKind::Item) ||
#if HLDS_WITH(OPFOR)
                               actor.kind == static_cast<std::uint8_t>(ActorKind::Mortar) ||
#endif
                               actor.kind == static_cast<std::uint8_t>(ActorKind::Furniture);
            if (actor.active && !stays)
            {
                aiSquadLeave(a, i);
                actor.active = false;
                actorPlaceBox(a, i);
            }
        }
        for (int s = 0; s < kMaxProjectiles; ++s)
            match.shotWas[s] = 0;
        // (Nobody at a mounted gun. In a mission come back to, whoever was.)
#if HLDS_WITH(DECAY)
        const bool resumes = match.isCoop() && match.resumes;
#else
        constexpr bool resumes = false;
#endif
        if (!resumes)
            tankRelease(w);
        for (int r = 0; r < w.recordCount && !resumes; ++r)
        {
            if (w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Tank))
                w.states[r].phase = 0;
        }
        match.tankHeld = -1;
        for (std::int16_t &tank : match.tankOf)
            tank = 0;
        w.tankShot.value = LogicWorld::TankShot();
#if HLDS_WITH(OPFOR)
        // (No picture on the screen yet: the host says.)
        match.icons = false;
        for (int r = 0; r < w.recordCount; ++r)
            match.icons = match.icons || w.records[r].kind == static_cast<std::uint8_t>(LogicKind::HudIcon);
        for (std::int16_t &icon : match.iconShown)
            icon = 0;
#endif
        // (No box left by anyone yet.)
        detail::netBoxesFind(match, a);
        for (int b = 0; b < match.boxCount; ++b)
        {
            a.states[match.boxFirst + b].active = false;
            actorPlaceBox(a, match.boxFirst + b);
        }
        match.steppedOut = false;
#if HLDS_WITH(DECAY)
        if (match.isCoop())
            coopStart(match, w);
        if (resumes)
        {
            coopTakeUp(match, w, player);
            return;
        }
#endif
#ifndef HLDS_CHILD
        if (netWatching(match, match.me))
        {
            // (Seen first from where they would have come in.)
            if (const int s = detail::netSpot(match); s >= 0)
            {
                for (int i = 0; i < 3; ++i)
                    match.mine.pos[i] = static_cast<std::int16_t>(match.spawnPoints[s].pos[i] >> 10);
            }
            netStepOut(match, w, player);
            return;
        }
#endif
        netSpawn(match, w, player);
    }

    /// The local player used the map's record `index` (a button, a door, a
    /// charger): the others are told.
    inline void netUsed(NetMatch &match, int index)
    {
        // (A mission's host uses it, and what comes of it is said.)
        if (match.playing && !(match.isCoop() && match.role == NetMatch::Role::Host))
            netSay(match, netEvent(NetEventType::Fire, 0, index));
    }

    /// How this console's player looks (after netBegin): to everyone once it
    /// has its place, with its spray (`spray`: kNetSprayBytes; null, none).
    inline void netSetProfile(NetMatch &match, NetProfile profile, const std::uint8_t *spray)
    {
        profile.known = true;
        profile.team = match.profiles[match.me].team;
        if (spray != nullptr)
        {
            std::memcpy(profile.spray, spray, kNetSprayBytes);
            profile.sprayHash = netSprayHash(profile.spray);
            profile.pieces = kNetSprayAll;
        }
        else
        {
            profile.sprayHash = 0;
            profile.pieces = 0;
        }
        match.myProfile = profile;
        if (!netPlaced(match))
            return; // (said once the host has said who this console is)
        match.profiles[match.me] = profile;
        ++match.profileStamp;
        netSay(match, netProfileEvent(profile));
        match.sprayNext = spray != nullptr ? 0 : kNetSprayPieces;
        if (match.role == NetMatch::Role::Host)
            detail::netPickTeam(match, match.me);
    }

    /// The host: the rules (before Start; again whenever they change). The
    /// mode changed, the teams are picked again, every player in turn; else
    /// only who has none yet is given one.
    inline void netSetRules(NetMatch &match, const NetRules &rules)
    {
        if (match.role != NetMatch::Role::Host)
            return;
        const bool again = rules.mode != match.rules.mode;
        match.rules = rules;
        match.rules.most = static_cast<std::uint8_t>(rules.most < 2 ? 2 : (rules.most > kNetPlayers ? kNetPlayers : rules.most));
        match.host().out.add(netEvent(NetEventType::Rules, 0, match.rules.mode, match.rules.flags, match.rules.most,
                                    static_cast<int>(match.rules.mapHash & 0xFFFF), static_cast<int>(match.rules.mapHash >> 16),
                                    match.rules.frags | match.rules.minutes << 8));
        match.host().out.add(netEvent(NetEventType::RulesMore, match.rules.demoMusic, match.rules.chatSeconds, match.rules.nextMode,
                                    match.rules.totals ? 1 : 0, match.rules.voteSeconds, match.rules.demo, match.rules.demoLongest));
        for (int p = 0; p < kNetPlayers && again; ++p)
            match.profiles[p].team = 0;
        for (int p = 0; p < kNetPlayers; ++p)
        {
            if (netPlays(match, p) && (again || (match.rules.teams() && match.profiles[p].team == 0)))
                detail::netPickTeam(match, p);
        }
    }

    /// Who player `p` is seen as (HlCharacters.hpp): who they chose; in
    /// Capture the Flag, one of their team's.
    inline int netCharacter(const NetMatch &match, int p)
    {
#if HLDS_WITH(OPFOR)
        if (match.rules.ctf())
            return ctfCharacter(match.profiles[p].model, match.profiles[p].team);
#endif
        return match.profiles[p].model;
    }

    /// The team this console's player would rather be on (1, 2; 0: either):
    /// the host says whether they are.
    inline void netAskTeam(NetMatch &match, int team)
    {
        NetProfile profile = match.myProfile;
        profile.asked = static_cast<std::uint8_t>(team == 1 || team == 2 ? team : 0);
        const bool spray = profile.sprayHash != 0;
        netSetProfile(match, profile, spray ? match.myProfile.spray : nullptr);
        match.sprayNext = kNetSprayPieces; // (the spray is not sent again for that)
    }

    /// The local player sprays (the game's impulse 201): their spray on the
    /// wall kNetSprayReach ahead of `eye` along `forward` (Q12), if there is
    /// one, in the place of their last. False if there is no wall there, it
    /// is too soon after the last, or they have no spray.
    inline bool netSpray(NetMatch &match, LogicWorld &w, const PlayerState &player, const fx *eye, const fx *forward)
    {
        if (!match.playing || match.sprayWaitMs > 0 || player.health <= 0 || w.world == nullptr ||
            !match.profiles[match.me].sprayWhole())
            return false;
        fx to[3];
        for (int i = 0; i < 3; ++i)
            to[i] = eye[i] + forward[i] * kNetSprayReach;
        // (On the world: not on what moves, which would leave it behind.)
        const Trace t = detail::pointTrace(*w.world, eye, to);
        if (!t.hit || t.mover >= 0 || t.fraction >= kFractionOne)
            return false;
        fx normal[3];
        for (int i = 0; i < 3; ++i)
            normal[i] = t.normal[i] >> 18; // (Q30 to Q12)
        detail::netSprayPlace(match, match.me, t.endPos, normal);
        match.sprayWaitMs = kNetSprayWaitMs;
        NetEvent spray = netEvent(NetEventType::Spray, 0, t.endPos[0] >> 10, t.endPos[1] >> 10, t.endPos[2] >> 10);
        netPackNormal(normal, spray.v[3], spray.v[4]);
        netSay(match, spray);
        return true;
    }

    namespace detail
    {
        /// A client: which player it is, once the host has said.
        inline void netPlace(NetMatch &match)
        {
            if (match.role == NetMatch::Role::Client && match.me == 0 && match.client().me != 0)
            {
                match.me = match.client().me;
                std::memcpy(match.names[match.me], match.myName, kNetTextBytes);
                // How this console's player looks, to everyone, now that
                // they know who it is.
                if (match.myProfile.known)
                {
                    match.profiles[match.me] = match.myProfile;
                    ++match.profileStamp;
                    netSay(match, netProfileEvent(match.myProfile));
                    match.sprayNext = 0;
                }
            }
        }

        /// Once a frame: this console's spray, a little at a time; and on
        /// the host, the others' passed on -- while there is room for them
        /// beside what a match says (a spray is not worth a lost link).
        inline void netShare(NetMatch &match)
        {
            if (!netPlaced(match))
                return;
            const bool host = match.role == NetMatch::Role::Host;
            const NetOutbox &out = host ? match.host().out : match.client().out;
            for (int n = 0; n < 2 && match.sprayNext < kNetSprayPieces && out.count < NetOutbox::kMost - 32; ++n)
                netSay(match, netSprayPiece(match.myProfile, match.sprayNext++));
            if (!host)
                return;
            for (int p = 1; p < kNetPlayers; ++p)
            {
                const std::uint32_t pending = match.profiles[p].pieces & ~match.relayed[p];
                for (int piece = 0; piece < kNetSprayPieces && match.host().out.count < NetOutbox::kMost - 32; ++piece)
                {
                    if (!(pending & (1u << piece)))
                        continue;
                    NetEvent e = netSprayPiece(match.profiles[p], piece);
                    e.from = static_cast<std::uint8_t>(p);
                    match.host().out.add(e);
                    match.relayed[p] |= 1u << piece;
                }
            }
        }

        /// The events that have come, taken; and on the host, passed on.
#if HLDS_WITH(OPFOR)
        /// Opposing Force's mortars, this console's side: what its player
        /// used is theirs to fire for two seconds; the gun they turn, told.
        inline void netMortarTick(NetMatch &match, LogicWorld &w, int ms)
        {
            LogicWorld::MortarMatch &m = w.mortarMatch.value;
            if (m.usedHere >= 0 && (m.usedHereMs += ms) > kNetMortarUsedMs)
                m.usedHere = -1;
            if (m.turned >= 0)
                match.mortarAim = m.turned;
            m.turned = -1;
            if (match.mortarAimMs > 0)
                match.mortarAimMs -= ms;
            if (match.mortarAim < 0 || match.mortarAimMs > 0 || w.actors == nullptr)
                return;
            const LogicRecord &record = w.records[match.mortarAim];
            for (int i = 0; i < w.actors->count; ++i)
            {
                const ActorState &gun = w.actors->states[i];
                if (gun.kind != static_cast<std::uint8_t>(ActorKind::Mortar) || gun.name != record.name)
                    continue;
                netSay(match, netEvent(NetEventType::Aim, 0, match.mortarAim, static_cast<std::int16_t>(gun.aimPitch),
                                       static_cast<std::int16_t>(gun.aimYaw)));
                break;
            }
            match.mortarAim = -1;
            match.mortarAimMs = kNetMortarAimMs;
        }
#endif
#if HLDS_WITH(DECAY)
        /// What is heard while a mission stands still: who comes and goes,
        /// and what is fetched. What is of the map waits its turn.
        inline bool netHeardHeld(const NetEvent &event)
        {
            switch (event.type)
            {
            case NetEventType::Hello:
            case NetEventType::Profile:
            case NetEventType::SprayPiece:
            case NetEventType::Roster:
            case NetEventType::Bye:
            case NetEventType::Quiet:
            case NetEventType::End:
            case NetEventType::Start:
            case NetEventType::Ready:
            case NetEventType::Go:
            case NetEventType::Cancel:
            case NetEventType::Fetch:
            case NetEventType::FetchHave:
            case NetEventType::FetchAgain:
            case NetEventType::FetchNone:
            case NetEventType::MapSum:
            case NetEventType::MapHave:
            case NetEventType::CoopKey:
            case NetEventType::CoopKept:
            case NetEventType::CoopOffer:
            case NetEventType::CoopSeat:
            case NetEventType::Chat: return true;
            default: return false;
            }
        }
#endif

        inline void netEvents(NetMatch &match, LogicWorld &w, PlayerState &player)
        {
            const bool host = match.role == NetMatch::Role::Host;
#if HLDS_WITH(DECAY)
            const bool held = match.isCoop() && coopHeld(match);
            const auto next = [held](auto &in, NetEvent &event) { return held ? in.takeIf(event, netHeardHeld) : in.take(event); };
#else
            const auto next = [](auto &in, NetEvent &event) { return in.take(event); };
#endif
            NetEvent event;
            if (host)
            {
                for (int c = 1; c < kNetPlayers; ++c)
                {
                    while (match.host().clients[c].here && next(match.host().clients[c].in, event))
                    {
#ifndef HLDS_CHILD
                        // (At the door: who it is, and no more than that.)
                        if ((match.strangers >> c) & 1u)
                        {
                            if (event.type == NetEventType::Hello || event.type == NetEventType::Profile ||
                                event.type == NetEventType::SprayPiece || event.type == NetEventType::Room ||
                                event.type == NetEventType::CoopKey)
                                detail::netApply(match, w, player, event);
                            continue;
                        }
#endif
                        detail::netApply(match, w, player, event);
                        // What the other clients need of it, passed on.
                        switch (event.type)
                        {
                        case NetEventType::Shot:
                        case NetEventType::Hit:
#if HLDS_WITH(OPFOR)
                        case NetEventType::Away:
                        case NetEventType::Aim:
#endif
                        case NetEventType::Burst:
                        case NetEventType::Died:
                        case NetEventType::Spawned:
                        case NetEventType::Fire:
                        case NetEventType::Tank:
                        case NetEventType::Bye:
                        case NetEventType::Profile:
                        case NetEventType::Spray:
                        case NetEventType::Chat:
                            match.host().out.add(event);
                            break;
                        default:
                            break;
                        }
                    }
                }
            }
            else
            {
                while (next(match.client().in, event))
                    detail::netApply(match, w, player, event);
            }
        }
    } // namespace detail

    namespace detail
    {
        /// Where this console's player is, and how, for the next frame.
        inline void netMine(NetMatch &match, const PlayerState &player, std::uint16_t yaw, std::int32_t pitch, std::uint32_t did, bool lamp)
        {
            NetPlayer &mine = match.mine;
            // (Watching: nowhere, and last seen where they left the world.)
            for (int i = 0; i < 3 && !match.steppedOut; ++i)
            {
                const std::int32_t quarter = player.origin[i] >> 10;
                mine.pos[i] = static_cast<std::int16_t>(quarter < -32768 ? -32768 : (quarter > 32767 ? 32767 : quarter));
                const std::int32_t speed = fxToInt(player.velocity[i]) / 8;
                mine.velocity[i] = static_cast<std::int8_t>(speed < -127 ? -127 : (speed > 127 ? 127 : speed));
            }
            mine.yaw = yaw;
            mine.pitch = static_cast<std::int8_t>(pitch >> 8);
            mine.weapon = player.inv.current;
            mine.health = static_cast<std::uint8_t>(player.health < 0 ? 0 : (player.health > 255 ? 255 : player.health));
            mine.spawns = match.spawns;
            mine.flags = static_cast<std::uint8_t>(kNetHere | (match.playing ? kNetInGame : 0) |
                                                   (match.playing && player.health > 0 ? kNetAlive : 0) |
                                                   (player.ducked ? kNetCrouched : 0) | (player.onGround ? kNetOnGround : 0) |
                                                   ((did & (kWeaponFired | kWeaponBeam)) ? kNetFiring : 0) |
                                                   (lamp ? kNetLamp : 0));
#if HLDS_WITH(OPFOR)
            if (match.shellMs > 0)
                mine.flags = static_cast<std::uint8_t>(mine.flags | kNetShocked);
#endif
#ifndef HLDS_CHILD
            if (match.steppedOut)
                mine.flags = kNetHere;
#endif
        }
    } // namespace detail

    /// Once a frame while there is no map loaded (the lobby): who is here,
    /// what they are called, and whatever else is said. (`none` and `nobody`
    /// are never looked at: nothing that needs a map is done.)
    inline void netLobby(NetMatch &match, LogicWorld &none, PlayerState &nobody)
    {
        if (match.role == NetMatch::Role::Off)
            return;
        detail::netPlace(match);
        match.mine = NetPlayer();
        match.mine.flags = kNetHere;
        detail::netEvents(match, none, nobody);
        detail::netShare(match);
    }

    /// Once a frame, after the game's own tick. `yaw` and `pitch` are the
    /// view's (65536 to the circle), `did` what weaponsTick said it did
    /// (kWeapon*), `lamp` whether the suit's lamp is on.
    /// The host: the match is over, for everyone -- its limits reached, or
    /// by its END MATCH.
    inline void netEndMatch(NetMatch &match)
    {
        if (match.role != NetMatch::Role::Host || !match.playing || match.over)
            return;
        match.endDraw = static_cast<std::uint16_t>((match.seed * 2654435761u + static_cast<std::uint32_t>(match.playedMs)) >> 16);
        detail::netFinalTake(match);
        match.over = true;
        match.host().out.add(netEvent(NetEventType::End, 0, 0, static_cast<std::int16_t>(match.endDraw)));
        if (!match.isCoop()) // (a mission says its own end)
            detail::netNotice(match, NetEventType::End, 0);
    }

    /// Where a map is shown from between matches: one of its
    /// info_intermission, by `draw` (the game takes one at random, and every
    /// console here the same one); with none, where a player first comes in
    /// (`spawn` then, the eye being over the middle). Null if neither.
    inline const EntityRecord *netIntermissionPoint(const LevelView &view, std::uint32_t draw, bool &spawn)
    {
        spawn = false;
        std::uint32_t points = 0;
        for (std::uint32_t e = 0; e < view.entityCount; ++e)
            points += view.entities[e].classId == static_cast<std::uint16_t>(EntityClass::InfoIntermission) ? 1 : 0;
        std::uint32_t wanted = points != 0 ? draw % points : 0;
        for (std::uint32_t e = 0; e < view.entityCount; ++e)
        {
            if (view.entities[e].classId == static_cast<std::uint16_t>(EntityClass::InfoIntermission) && wanted-- == 0)
                return &view.entities[e];
        }
        for (std::uint32_t e = 0; e < view.entityCount; ++e)
        {
            if (view.entities[e].classId == static_cast<std::uint16_t>(EntityClass::InfoPlayerDeathmatch))
            {
                spawn = true;
                return &view.entities[e];
            }
        }
#if HLDS_WITH(DECAY)
        // (A mission's maps have only where its two begin.)
        for (std::uint32_t e = 0; activeGame == kGameDecay && e < view.entityCount; ++e)
        {
            if (view.entities[e].classId == static_cast<std::uint16_t>(EntityClass::InfoPlayerStart))
            {
                spawn = true;
                return &view.entities[e];
            }
        }
#endif
        return nullptr;
    }

    /// Who chooses the next map when the winner does: the top player still
    /// here -- in teamplay, of the winning team, if there is one. -1: nobody.
    inline int netWinnerChooser(const NetFinal &final, bool teams)
    {
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int n = 0; n < final.count; ++n)
            {
                const NetFinal::Row &row = final.rows[final.order[n]];
                if (row.gone)
                    continue;
                // (The winners first; if all of them have left, whoever is first.)
                if (pass == 1 || !teams || final.winnerTeam == 0 || row.team == final.winnerTeam)
                    return final.order[n];
            }
        }
        return -1;
    }

    /// What the top of the final scores says.
    inline void netFinalTitle(const NetMatch &match, char *line, int room)
    {
        const NetFinal &final = match.final;
        const auto size = static_cast<std::size_t>(room);
        if (match.rules.teams())
        {
#if HLDS_WITH(OPFOR)
            if (match.rules.ctf() && final.winnerTeam != 0)
            {
                std::snprintf(line, size, "%s WINS", final.winnerTeam == kCtfBlackMesa ? "BLACK MESA" : "OPPOSING FORCE");
                return;
            }
#endif
            if (final.winnerTeam != 0)
                std::snprintf(line, size, "TEAM %d WINS", final.winnerTeam);
            else
                std::snprintf(line, size, "A DRAW");
            return;
        }
        const NetFinal::Row *first = final.count > 0 ? &final.rows[final.order[0]] : nullptr;
        const NetFinal::Row *second = final.count > 1 ? &final.rows[final.order[1]] : nullptr;
        if (first == nullptr || (second != nullptr && second->frags == first->frags && second->deaths == first->deaths))
            std::snprintf(line, size, "A DRAW");
        else
            std::snprintf(line, size, "%s WINS", first->name[0] != 0 ? first->name : "...");
    }

    /// The match's facts, in a line ("" if nothing happened).
    inline void netFinalFacts(const NetFinal &final, char *line, int room)
    {
        int at = 0;
        line[0] = 0;
        const auto add = [&](const char *what, int who, int many)
        {
            if (who >= kNetPlayers || at >= room - 1)
                return;
            at += std::snprintf(line + at, static_cast<std::size_t>(room - at), "%s%s %.8s %d", at != 0 ? "  " : "", what,
                                final.rows[who].name, many);
        };
        add("Kills", final.mostKills, final.kills);
        add("Streak", final.longestStreak, final.streak);
        add("Suicides", final.mostSuicides, final.suicides);
    }

    /// This console's player votes for the vote's map `slot`.
    inline void netVotePick(NetMatch &match, int slot)
    {
        if (slot < 0 || slot >= match.vote.count || match.vote.decided >= 0)
            return;
        if (match.role == NetMatch::Role::Host)
        {
            if (match.vote.cast(match.me, slot))
                detail::netSayTally(match, slot);
            return;
        }
        if (match.vote.choice[match.me] >= 0)
            return;
        match.vote.choice[match.me] = static_cast<std::int8_t>(slot);
        ++match.vote.stamp;
        netSay(match, netEvent(NetEventType::NextPick, slot));
    }

    /// Whether the last minute of a time limit has just begun. (Not for a
    /// limit of a minute: that would be said as the match begins.)
    inline bool netLastMinute(const NetMatch &match)
    {
        return match.playing && !match.over && !match.warned && match.minuteLimit >= 2 &&
               match.playedMs >= (match.minuteLimit - 1) * 60000;
    }

    /// What a death says: who, whom, and with what, in `room` (at least 40)
    /// bytes. Each name is cut, not the words, so that it all fits a line.
    inline void netKillLine(char *line, int room, const char *killer, const char *victim, std::uint8_t weapon)
    {
        static constexpr const char *const kNames[kWeaponRows] = {
            "",       "crowbar",  "9mm",      "shotgun", "grenade", "MP5",  ".357", "crossbow",
            "satchel", "tripmine", "snark",   "RPG",     "gauss",   "egon", "hornet",
#if HLDS_WITH(OPFOR)
            // Opposing Force's.
            "knife",   "wrench",   "barnacle", "eagle",  "M249",    "displacer", "sniper", "spore", "shock", "penguin",
#elif HLDS_WITH(DECAY)
            "", "", "", "", "claws", "displacer",
#endif
#if HLDS_WITH(HUNGER)
            // (They Hunger's: never in a match.)
            "", "", "", "", "", "", "",
#endif
        };
        const char *with = weapon < kWeaponRows ? kNames[weapon] : "";
        if (with[0] != 0)
            std::snprintf(line, static_cast<std::size_t>(room), "%.10s killed %.10s (%s)", killer, victim, with);
        else
            std::snprintf(line, static_cast<std::size_t>(room), "%.11s killed %.11s", killer, victim);
    }

#if HLDS_WITH(OPFOR)
    namespace detail
    {
        /// Capture the Flag on the map just loaded: each team's flag at home,
        /// where the map stands it; its power-ups, and the places they come
        /// back at; the map's rules (info_ctfdetect).
        inline void netCtfStart(NetMatch &match, const LevelView &view)
        {
            for (NetMatch::NetFlag &flag : match.flags)
                flag = NetMatch::NetFlag();
            for (NetMatch::NetPowerup &up : match.powerups)
                up = NetMatch::NetPowerup();
            match.captures[1] = match.captures[2] = 0;
            match.ctfBase[1] = match.ctfBase[2] = -1;
            for (int p = 0; p < kNetPlayers; ++p)
            {
                match.shotBy[p] = kNetPlayers;
                match.flagFellMs[p] = -0x40000000;
            }
            match.returnedBy[1] = match.returnedBy[2] = kNetPlayers;
            match.ctfLightCount = 0;
            match.flagReturnMs = match.powerupBackMs = 30000;
            match.captureMost = 0;
            match.baseDefendDist = 192;
            match.defendCarrierMs = match.captureAssistMs = 10000;
            match.flagRepeatMs = 0;
            match.powerupSpotCount = 0;
            match.powerupLastSpot = -1;
            match.powerupDraw = 1;
            match.powerupsToPlace = true;
            match.healthPointMs = match.armorPointMs = match.backpackMs = match.backpackGrenadeMs = 0;
            match.ctfLine = -1;
            match.ctfRemindMs = 0;
            match.ctfHeard = 0;
            match.charging[0] = match.charging[1] = match.chargeHeard[0] = match.chargeHeard[1] = false;
            if (!match.rules.ctf())
                return;
            int powerups = 0;
            for (std::uint32_t i = 0; i < view.actorCount; ++i)
            {
                const ActorRecord &actor = view.actors[i];
                const std::uint32_t team = actor.item & kCtfTeamMask;
                if (actor.kind == static_cast<std::uint8_t>(ActorKind::CtfBase) && (team == 1 || team == 2))
                {
                    match.ctfBase[team] = static_cast<std::int16_t>(i);
                    for (int k = 0; k < 3; ++k)
                        match.ctfBaseAt[team][k] = actor.origin[k];
                }
                if (actor.kind == static_cast<std::uint8_t>(ActorKind::CtfFlag) && (team == 1 || team == 2))
                {
                    match.flags[team].actor = static_cast<int>(i);
                    for (int k = 0; k < 3; ++k)
                        match.flags[team].home[k] = match.flags[team].pos[k] = actor.origin[k];
                }
                const auto item = static_cast<ItemKind>(actor.item & 0xFF);
                if (actor.kind == static_cast<std::uint8_t>(ActorKind::Item) && item >= ItemKind::CtfRegeneration &&
                    item <= ItemKind::CtfAccelerator && powerups < NetMatch::kMostPowerups)
                    match.powerups[powerups++].actor = static_cast<std::int16_t>(i);
            }
            for (std::uint32_t e = 0; e < view.entityCount; ++e)
            {
                const EntityRecord &entity = view.entities[e];
                if (entity.classId == static_cast<std::uint16_t>(EntityClass::CtfDetect))
                {
                    match.flagReturnMs = static_cast<std::int32_t>(entity.reserved[0] & 0xFFFF) * 1000;
                    match.powerupBackMs = static_cast<std::int32_t>(entity.reserved[0] >> 16) * 1000;
                    match.captureMost = entity.flags;
                    // (A map cooked before 151 has the game's own.)
                    if (view.header != nullptr && view.header->version >= 151)
                    {
                        match.baseDefendDist = static_cast<int>(entity.reserved[1] & 0xFFFF);
                        match.defendCarrierMs = static_cast<std::int32_t>((entity.reserved[1] >> 16) & 0xFF) * 1000;
                        match.captureAssistMs = static_cast<std::int32_t>(entity.reserved[1] >> 24) * 1000;
                    }
                }
                else if (entity.classId == static_cast<std::uint16_t>(EntityClass::CtfPowerupSpawn) &&
                         match.powerupSpotCount < NetMatch::kMostPowerupSpots)
                {
                    for (int k = 0; k < 3; ++k)
                        match.powerupSpots[match.powerupSpotCount][k] = static_cast<std::int16_t>(entity.origin[k] >> 10);
                    match.powerupSpotTeam[match.powerupSpotCount] = static_cast<std::uint8_t>(entity.flags & kCtfTeamMask);
                    ++match.powerupSpotCount;
                }
            }
        }

        /// The host, in Capture the Flag: the place a power-up (`self`, its
        /// slot) comes back at, as the game picks it (-1: none free, the
        /// map's own place for it). A place is free with no other power-up
        /// -- lying, or where it was taken -- within 128 units. Going on from
        /// the last place taken, each free one is kept at even odds, or the
        /// last free one seen. While Opposing Force is behind (the game's
        /// only way of telling: Black Mesa behind is never seen) its places
        /// are looked at first -- only its, two or more behind; one behind,
        /// each of its or either team's at even odds.
        inline int netPowerupSpot(NetMatch &match, const ActorWorld &a, int self, bool level = false)
        {
            auto coin = [&]
            {
                match.powerupDraw = match.powerupDraw * 1103515245u + 12345u;
                return ((match.powerupDraw >> 16) & 1u) != 0;
            };
            // (Its box against the place, as the game's sphere: -16..16 about
            // its feet, 0..48 above.)
            auto taken = [&](int s)
            {
                for (int k = 0; k < NetMatch::kMostPowerups; ++k)
                {
                    const int actor = match.powerups[k].actor;
                    if (k == self || actor < 0 || actor >= a.count)
                        continue;
                    std::int64_t far = 0;
                    for (int i = 0; i < 3; ++i)
                    {
                        const int at = match.powerupSpots[s][i] >> 2, from = fxToInt(a.states[actor].pos[i]);
                        const int low = from + (i == 2 ? 0 : -16), high = from + (i == 2 ? 48 : 16);
                        const int d = at < low ? low - at : at > high ? at - high : 0;
                        far += static_cast<std::int64_t>(d) * d;
                    }
                    if (far <= 128 * 128)
                        return true;
                }
                return false;
            };
            const int count = match.powerupSpotCount;
            const int behind = level ? 0 : match.captures[1] - match.captures[2];
            int chosen = -1, spot = -1;
            for (int pass = 0; pass < 2; ++pass)
            {
                spot = -1;
                for (int s = pass == 0 ? match.powerupLastSpot + 1 : 0; s < count; ++s)
                {
                    const int team = match.powerupSpotTeam[s];
                    const bool looked = behind <= 0 ||
                                        (behind == 1 && ((coin() && team == 0) || (coin() && team == kCtfOpposingForce))) ||
                                        (behind > 1 && team == kCtfOpposingForce);
                    if (!looked || taken(s))
                        continue;
                    chosen = s;
                    if (coin())
                    {
                        spot = s;
                        break;
                    }
                }
                if (spot >= 0 || match.powerupLastSpot < 0)
                    break;
            }
            // (None of those free: any place free, its team aside.)
            if (spot < 0 && chosen < 0)
            {
                for (int s = 0; s < count; ++s)
                {
                    if (taken(s))
                        continue;
                    chosen = s;
                    if (coin())
                    {
                        spot = s;
                        break;
                    }
                }
            }
            match.powerupLastSpot = spot;
            return chosen;
        }

        /// A power-up's actor put at place `s` (-1: the map's own for it), on
        /// the floor under it as an item is.
        inline void netPowerupPut(NetMatch &match, LogicWorld &w, int index, int s)
        {
            ActorState &actor = w.actors->states[index];
            if (s < 0 && (w.level == nullptr || index >= static_cast<int>(w.level->actorCount)))
                return;
            fx from[3], to[3];
            for (int i = 0; i < 3; ++i)
                from[i] = to[i] =
                    s >= 0 ? static_cast<fx>(match.powerupSpots[s][i]) * 1024 : w.level->actors[index].origin[i];
            from[2] += fxFromInt(16);
            to[2] -= fxFromInt(256);
            const Trace down = w.world != nullptr ? pointTrace(*w.world, from, to) : Trace();
            const bool floor = w.world != nullptr && !down.startSolid && down.hit;
            for (int i = 0; i < 3; ++i)
                actor.pos[i] = floor ? down.endPos[i] : from[i];
            if (!floor)
                actor.pos[2] -= fxFromInt(16);
            actorPlaceBox(*w.actors, index);
        }

        /// Every console, in Capture the Flag, once at the start: the
        /// power-ups of flag 4 each put at one of the map's places for them,
        /// as the game does a tenth of a second in -- the scores level, each
        /// in turn, with those before it already moved. Each console from
        /// the same draw, so all put them alike, one come in late too.
        inline void netCtfPlace(NetMatch &match, LogicWorld &w)
        {
            if (!match.powerupsToPlace || w.actors == nullptr || w.actors->records == nullptr)
                return;
            match.powerupsToPlace = false;
            const ActorWorld &a = *w.actors;
            for (int k = 0; k < NetMatch::kMostPowerups; ++k)
            {
                const int index = match.powerups[k].actor;
                if (index < 0 || index >= a.count || index >= static_cast<int>(a.recordCount) ||
                    !(a.records[index].item & kItemCtfRandomPlace))
                    continue;
                const int s = netPowerupSpot(match, a, k, true);
                if (s >= 0)
                    netPowerupPut(match, w, index, s);
            }
        }

        /// The host, in Capture the Flag: who has touched which flag. An
        /// enemy takes it, at home or lying; its own team sends it home from
        /// where it lies; its carrier, at their own flag while that is home,
        /// captures it. Carried, it falls where its carrier dies or leaves;
        /// lying, it goes home after the map's time.
        inline void netCtfHost(NetMatch &match, LogicWorld &w, const PlayerState &player, int ms)
        {
            // The points the map's own triggers gave (op4cp_park's: its
            // points held): to the teams, and everyone told, as a flag's news
            // would tell them -- each flag as it is, said quietly.
            const std::uint32_t points = w.ctf.value.points;
            w.ctf.value.points = 0;
            if (points != 0 && match.rules.ctf() && !match.over)
            {
                match.captures[1] = static_cast<std::int16_t>(match.captures[1] + (points & 0xFFFF));
                match.captures[2] = static_cast<std::int16_t>(match.captures[2] + (points >> 16));
                for (int t = 1; t <= 2; ++t)
                {
                    const NetMatch::NetFlag &flag = match.flags[t];
                    netFlagSay(match, t,
                               flag.state == kNetFlagCarried   ? kNetFlagTaken
                               : flag.state == kNetFlagDropped ? kNetFlagLost
                                                               : kNetFlagReturned,
                               flag.state == kNetFlagCarried ? flag.carrier : kNetPlayers, true);
                }
            }
            if (!match.rules.ctf() || match.over)
                return;
            // Each player's middle, in units, if they are alive here; and
            // whether they are crouched.
            int at[kNetPlayers][3];
            bool alive[kNetPlayers], low[kNetPlayers];
            for (int p = 0; p < kNetPlayers; ++p)
            {
                const NetPlayer &heard = netPlayer(match, p);
                alive[p] = netPlays(match, p) && (p == match.me ? player.health > 0
                                                               : (heard.flags & kNetAlive) && (heard.flags & kNetInGame));
                // (One gone to watch: where they were as they went.)
                const bool here = p == match.me && !match.steppedOut;
                low[p] = here ? player.ducked : (heard.flags & kNetCrouched) != 0;
                for (int i = 0; i < 3; ++i)
                    at[p][i] = here ? fxToInt(player.origin[i]) : heard.pos[i] / 4;
            }
            const auto touches = [&](int p, const fx *spot)
            {
                const int dx = at[p][0] - fxToInt(spot[0]), dy = at[p][1] - fxToInt(spot[1]),
                          dz = at[p][2] - fxToInt(spot[2]);
                return dx >= -kNetFlagReach && dx <= kNetFlagReach && dy >= -kNetFlagReach && dy <= kNetFlagReach &&
                       dz >= (low[p] ? kNetFlagLowCrouched : kNetFlagLow) &&
                       dz <= (low[p] ? kNetFlagHighCrouched : kNetFlagHigh);
            };
            for (int t = 1; t <= 2; ++t)
            {
                NetMatch::NetFlag &flag = match.flags[t];
                if (flag.actor < 0)
                    continue;
                if (flag.state == kNetFlagCarried)
                {
                    const int c = flag.carrier;
                    if (c >= kNetPlayers || !alive[c])
                    {
                        // (Where they were, fallen to the floor.)
                        if (c < kNetPlayers)
                        {
                            fx from[3], to[3];
                            for (int i = 0; i < 3; ++i)
                                from[i] = to[i] = fxFromInt(at[c][i]);
                            to[2] -= fxFromInt(512);
                            if (w.world != nullptr)
                            {
                                const Trace down = pointTrace(*w.world, from, to);
                                for (int i = 0; i < 3; ++i)
                                    flag.pos[i] = down.endPos[i];
                            }
                            else
                            {
                                for (int i = 0; i < 3; ++i)
                                    flag.pos[i] = from[i];
                                flag.pos[2] -= fxFromInt(kNetMiddleUp);
                            }
                        }
                        else
                        {
                            for (int i = 0; i < 3; ++i)
                                flag.pos[i] = flag.home[i];
                        }
                        flag.state = kNetFlagDropped;
                        flag.lyingMs = 0;
                        flag.carrier = kNetPlayers;
                        if (c < kNetPlayers)
                            match.flagFellMs[c] = match.playedMs;
                        netFlagSay(match, t, kNetFlagLost, c);
                        continue;
                    }
                    const int own = match.profiles[c].team;
                    if ((own == 1 || own == 2) && own != t && match.flags[own].actor >= 0 &&
                        match.flags[own].state == kNetFlagHome && touches(c, match.flags[own].home))
                    {
                        ++match.captures[own];
                        flag.state = kNetFlagHome;
                        flag.carrier = kNetPlayers;
                        netFlagSay(match, t, kNetFlagCaptured, c);
                        // (Ten; and one more if their own flag was sent home
                        // not long before -- to the capturer, as the game
                        // gives it, not to who sent it.)
                        netCtfAward(match, c,
                                    10 + (match.returnedBy[own] < kNetPlayers &&
                                          match.playedMs - match.returnedAtMs[own] < match.captureAssistMs));
                    }
                    continue;
                }
                if (flag.state == kNetFlagDropped && (flag.lyingMs += ms) >= match.flagReturnMs)
                {
                    flag.state = kNetFlagHome;
                    netFlagSay(match, t, kNetFlagReturned, kNetPlayers);
                    continue;
                }
                const fx *spot = flag.state == kNetFlagHome ? flag.home : flag.pos;
                for (int p = 0; p < kNetPlayers; ++p)
                {
                    const int team = match.profiles[p].team;
                    if (!alive[p] || (team != 1 && team != 2) || !touches(p, spot))
                        continue;
                    if (team != t)
                    {
                        flag.state = kNetFlagCarried;
                        flag.carrier = static_cast<std::uint8_t>(p);
                        netFlagSay(match, t, kNetFlagTaken, p);
                        netCtfAward(match, p, 1);
                        break;
                    }
                    if (flag.state == kNetFlagDropped)
                    {
                        flag.state = kNetFlagHome;
                        netFlagSay(match, t, kNetFlagReturned, p);
                        match.returnedBy[t] = static_cast<std::uint8_t>(p);
                        match.returnedAtMs[t] = match.playedMs;
                        netCtfAward(match, p, 1);
                        break;
                    }
                }
            }
            // The power-ups whose carrier has died or gone: back after the
            // map's time, at one of its places for them.
            for (NetMatch::NetPowerup &up : match.powerups)
            {
                if (up.actor < 0 || !up.away || w.actors == nullptr || up.actor >= w.actors->count)
                    continue;
                if (up.carrier < kNetPlayers)
                {
                    if (alive[up.carrier])
                        continue;
                    up.carrier = kNetPlayers;
                    up.awayMs = 0;
                }
                if ((up.awayMs += ms) < match.powerupBackMs)
                    continue;
                ActorState &actor = w.actors->states[up.actor];
                netPowerupPut(match, w, up.actor, netPowerupSpot(match, *w.actors, static_cast<int>(&up - match.powerups)));
                actor.active = true;
                actorPlaceBox(*w.actors, up.actor);
                up.away = false;
                match.host().out.add(netEvent(NetEventType::Back, 0, up.actor, actor.pos[0] >> 10, actor.pos[1] >> 10,
                                              actor.pos[2] >> 10, 1));
            }
            // (Both again, now and then, for whoever came late.)
            if ((match.flagRepeatMs -= ms) <= 0)
            {
                match.flagRepeatMs = kNetFlagRepeatMs;
                for (int t = 1; t <= 2; ++t)
                {
                    const NetMatch::NetFlag &flag = match.flags[t];
                    netFlagSay(match, t,
                               flag.state == kNetFlagCarried   ? kNetFlagTaken
                               : flag.state == kNetFlagDropped ? kNetFlagLost
                                                               : kNetFlagReturned,
                               flag.state == kNetFlagCarried ? flag.carrier : kNetPlayers, true);
                }
            }
        }

        /// This console's player, alive, with a power-up: what it gives over
        /// time, as the game's. Regeneration and the portable HEV a point of
        /// health or armour each half second, to 150; without them, what is
        /// over 100 is lost as fast. The backpack a round for the gun in
        /// hand each 0.75 s (none for one that fires no rounds), and a
        /// grenade for the MP5's launcher each ten seconds with it. (The
        /// long jump is worn: kArsenalLongJump. The accelerator is in their
        /// hits: netTick.)
        inline void netPowerupTick(NetMatch &match, PlayerState &player, int ms)
        {
            const int carried = player.health > 0 ? powerupCarried(player) : 0;
            // (Its charging heard from a point given until one is due with
            // none to give, or it is gone.)
            match.charging[0] = match.charging[0] && carried == kPowerupRegeneration;
            match.charging[1] = match.charging[1] && carried == kPowerupPortableHev;
            if (player.health <= 0)
                return;
            Inventory &inv = player.inv;
            auto due = [ms](std::int32_t &left)
            {
                left -= ms;
                if (left > 0)
                    return false;
                left = 0; // (due again at once, as the game's time is)
                return true;
            };
            if (due(match.healthPointMs))
            {
                if (carried == kPowerupRegeneration)
                {
                    match.charging[0] = player.health < kNetPowerupMost;
                    if (player.health < kNetPowerupMost)
                        ++player.health;
                    match.healthPointMs = kNetPowerupPointMs;
                }
                else if (player.health > 100)
                {
                    --player.health;
                    match.healthPointMs = kNetPowerupPointMs;
                }
            }
            if (due(match.armorPointMs))
            {
                if (carried == kPowerupPortableHev)
                {
                    match.charging[1] = (inv.have & kHaveSuit) && inv.armor < kNetPowerupMost;
                    if ((inv.have & kHaveSuit) && inv.armor < kNetPowerupMost)
                        ++inv.armor;
                    match.armorPointMs = kNetPowerupPointMs;
                }
                else if (inv.armor > 100)
                {
                    --inv.armor;
                    match.armorPointMs = kNetPowerupPointMs;
                }
            }
            const bool grenade = due(match.backpackGrenadeMs);
            if (carried != kPowerupBackpack || !due(match.backpackMs))
                return;
            match.backpackMs = kNetBackpackMs;
            // (The gun in hand's own rounds, as many as it carries at most;
            // heard each time, a full one too, as the game's.)
            Arsenal *ars = player.arsenal;
            match.ctfHeard |= kCtfHeardBackpack;
            auto one = [](std::int16_t &what, int most)
            {
                if (what < most)
                    ++what;
            };
            switch (inv.current)
            {
            case kWeaponGlock: one(inv.ammo9mm, 250); break;
            case kWeaponMp5:
                one(inv.ammo9mm, 250);
                if (grenade)
                {
                    one(inv.ammoAr, 10);
                    match.backpackGrenadeMs = kNetBackpackGrenadeMs;
                }
                break;
            case kWeaponPython:
            case kWeaponEagle: one(inv.ammo357, 36); break;
            case kWeaponShotgun: one(inv.ammoBuck, 125); break;
            case kWeaponGrenade: one(inv.grenades, 10); break;
            default:
                if (ars == nullptr)
                {
                    match.ctfHeard &= static_cast<std::uint8_t>(~kCtfHeardBackpack);
                    break;
                }
                switch (inv.current)
                {
                case kWeaponCrossbow: one(ars->bolts, 50); break;
                case kWeaponRpg: one(ars->rockets, 5); break;
                case kWeaponGauss:
                case kWeaponEgon:
                case kWeaponDisplacer: one(ars->uranium, 100); break;
                case kWeaponM249: one(ars->of[kOf556], kArsenalOfMost[kOf556]); break;
                case kWeaponSniper: one(ars->of[kOf762], kArsenalOfMost[kOf762]); break;
                case kWeaponSpores: one(ars->of[kOfSpores], 20); break;
                default: // (a blow, or what grows or is laid: nothing)
                    match.ctfHeard &= static_cast<std::uint8_t>(~kCtfHeardBackpack);
                    break;
                }
                break;
            }
        }

        /// This console, in Capture the Flag: what it hears of it -- a flag
        /// taken or captured, everywhere, by the team's own sound; its
        /// player's backpack round, at half; their power-up's charging,
        /// going round while it charges.
        inline void netCtfSounds(NetMatch &match, LogicWorld &w)
        {
            if (w.heard == nullptr)
                return;
            static constexpr CommonSound kOnce[] = {CommonSound::CtfFlagTakenBm, CommonSound::CtfFlagTakenOf,
                                                    CommonSound::CtfCaptureBm, CommonSound::CtfCaptureOf,
                                                    CommonSound::CtfBackpack};
            for (int i = 0; i < 5; ++i)
            {
                if (match.ctfHeard & 1u << i)
                    w.heard->add(kOnce[i], nullptr, i == 4 ? 63 : 127, kRadiusEverywhere);
            }
            match.ctfHeard = 0;
            for (int k = 0; k < 2; ++k)
            {
                const CommonSound sound = k == 0 ? CommonSound::CtfHealthCharge : CommonSound::CtfArmorCharge;
                if (match.charging[k] == match.chargeHeard[k] || static_cast<std::uint16_t>(sound) >= w.heard->commons)
                    continue;
                match.chargeHeard[k] = match.charging[k];
                w.heard->add(match.charging[k] ? static_cast<std::uint16_t>(sound) : kNoSound, nullptr, 127,
                             kRadiusEverywhere, match.charging[k] ? kSoundLoopOn : kSoundLoopOff, 100,
                             soundTagCharge(k == 1));
            }
        }

        /// Every console, in Capture the Flag: each flag's model where the
        /// flag is -- at home, on its carrier's back (not this console's
        /// own: it would be about the eye), lying -- in its clip for that.
        inline void netCtfShow(NetMatch &match, LogicWorld &w, const PlayerState &player)
        {
            match.ctfLightCount = 0;
            if (!match.rules.ctf() || w.actors == nullptr)
                return;
            ActorWorld &a = *w.actors;
            auto light = [&](const fx *at, int team)
            {
                if (match.ctfLightCount >= 4)
                    return;
                for (int i = 0; i < 3; ++i)
                    match.ctfLightAt[match.ctfLightCount][i] = at[i];
                match.ctfLightTeam[match.ctfLightCount++] = static_cast<std::uint8_t>(team);
            };
            // Each stand: its team's light, always; its second skin while its
            // flag is away (a stand's skins are all cooked).
            for (int t = 1; t <= 2; ++t)
            {
                if (match.ctfBase[t] < 0)
                    continue;
                ActorState &base = a.states[match.ctfBase[t]];
                base.skin = static_cast<std::uint8_t>(match.flags[t].actor >= 0 && match.flags[t].state != kNetFlagHome);
                light(base.pos, t);
            }
            for (int t = 1; t <= 2; ++t)
            {
                NetMatch::NetFlag &flag = match.flags[t];
                if (flag.actor < 0)
                    continue;
                ActorState &actor = a.states[flag.actor];
                bool shown = true;
                if (flag.state == kNetFlagCarried)
                {
                    const int c = flag.carrier;
                    // (Its light goes with it, about its carrier's middle.)
                    if (c == match.me)
                        light(player.origin, t);
                    else if (c < kNetPlayers && match.firstActor >= 0 && a.states[match.firstActor + c].active)
                        light(a.states[match.firstActor + c].pos, t);
                    shown = c != match.me && c < kNetPlayers && match.firstActor >= 0;
                    if (shown)
                    {
                        const ActorState &body = a.states[match.firstActor + c];
                        for (int i = 0; i < 3; ++i)
                            actor.pos[i] = body.pos[i];
                        actor.pos[2] -= fxFromInt(kNetMiddleUp);
                        actor.yaw = body.yaw;
                        shown = body.active;
                    }
                }
                else
                {
                    for (int i = 0; i < 3; ++i)
                        actor.pos[i] = flag.state == kNetFlagHome ? flag.home[i] : flag.pos[i];
                }
                actor.active = shown;
                if (flag.state != flag.shown && flag.state < 3)
                {
                    actorPlay(a, actor, nameHash(kCtfFlagClips[flag.state]), false);
                    flag.shown = flag.state;
                }
                actorPlaceBox(a, flag.actor);
            }
        }
    } // namespace detail
#endif

    inline void netTick(NetMatch &match, LogicWorld &w, PlayerState &player, std::uint16_t yaw, std::int32_t pitch,
                        std::uint32_t did, bool lamp, int ms)
    {
        if (match.role == NetMatch::Role::Off)
            return;
        if (!match.playing)
        {
            // (No map: only what is said in the lobby.)
            static LogicWorld none;
            static PlayerState nobody;
            netLobby(match, none, nobody);
            return;
        }
#if HLDS_WITH(DECAY)
        // (The two of a mission out of touch: it stands still. Whoever runs
        // the game runs no step of it meanwhile, but goes on calling this.)
        if (match.isCoop())
        {
            coopHoldStep(match, ms);
            if (coopHeld(match))
            {
                detail::netPlace(match);
                detail::netMine(match, player, yaw, pitch, 0, lamp);
                detail::netEvents(match, w, player);
                detail::netShare(match);
                return;
            }
        }
#endif
        ActorWorld &a = *w.actors;
        const bool host = match.role == NetMatch::Role::Host;
        detail::netPlace(match);

#ifndef HLDS_CHILD
        // ---- in to play, or out to watch, as the host has it
        if (match.playing && !match.over && netWatching(match, match.me) != match.steppedOut)
        {
            if (!match.steppedOut)
            {
                netStepOut(match, w, player);
            }
            else
            {
                match.steppedOut = false;
                netSpawn(match, w, player);
            }
        }
#endif

        // ---- what this console's player did
        if (match.playing)
        {
            // What their shots and blows took off the others: a claim each.
            for (int p = 0; p < kNetPlayers && match.firstActor >= 0; ++p)
            {
                ActorState &actor = a.states[match.firstActor + p];
                if (p == match.me || !actor.active || actor.kind != static_cast<std::uint8_t>(ActorKind::Player))
                    continue;
                int hurt = kNetActorHealth - actor.health;
                actor.health = kNetActorHealth;
#if HLDS_WITH(OPFOR)
                // (The accelerator: harder, 1.6 times, to the nearest.)
                if (hurt > 0 && powerupCarried(player) == kPowerupAccelerator)
                    hurt = netAccelerated(hurt);
#endif
#if HLDS_WITH(OPFOR)
                // (Met by the displacer's ball: sent away, by their console.)
                if (actor.flags & kActorSentAway)
                {
                    actor.flags = static_cast<std::uint8_t>(actor.flags & ~kActorSentAway);
                    if (player.health > 0 && !match.over && !netTeammates(match, match.me, p))
                        netSay(match, netEvent(NetEventType::Away, p, netPlayer(match, p).spawns));
                }
#endif
                // (Which of their lives it was: a hit on one that is over
                // by the time it arrives is not taken by the next.)
                // (Nor on a teammate, without friendly fire.)
                // (And the glow shell a shock bolt gave them here, for their
                // console to show the others.)
#if HLDS_WITH(OPFOR)
                if (hurt > 0 && player.health > 0 && !match.over && !netTeammates(match, match.me, p) && host)
                    detail::netCtfShot(match, p, match.me);
#endif
                if (hurt > 0 && player.health > 0 && !match.over && !netTeammates(match, match.me, p))
                    netSay(match, netEvent(NetEventType::Hit, p, hurt > 30000 ? 30000 : hurt, netPlayer(match, p).spawns,
#if HLDS_WITH(OPFOR)
                                           actor.shellMs.value > 30000 ? 30000 : actor.shellMs.value));
#else
                                           0));
#endif
            }
            // What they struck of the map's.
            for (int n = 0; n < w.struckCount; ++n)
                netSay(match, netEvent(NetEventType::Fire, 1, w.struck[n * 2], w.struck[n * 2 + 1]));
            w.struckCount = 0;
            if (match.sprayWaitMs > 0)
                match.sprayWaitMs -= ms;
#if HLDS_WITH(OPFOR)
            detail::netPowerupTick(match, player, ms);
            detail::netMortarTick(match, w, ms);
#endif
            detail::netTankTick(match, w, ms);
#if HLDS_WITH(OPFOR)
            if (host && match.icons)
                detail::netIconTick(match, w);
#endif
            // What they would pick up.
            if (a.wanted >= 0)
            {
                if (host)
                    detail::netGrant(match, w, player, a.wanted, match.me);
                else
                    netSay(match, netEvent(NetEventType::Take, 0, a.wanted));
                // (Asked once: it is asked again if they are still on it a
                // second from now and nobody has it.)
                a.wanted = -2;
            }
            if (did & kWeaponFired)
                netSay(match, netEvent(NetEventType::Shot, player.inv.current, yaw, pitch,
                                       (did & kWeaponSecondary) ? 1 : 0));
#if HLDS_WITH(DECAY)
            if (match.isCoop())
                coopTell(match, w, player);
#endif
            // A grenade that was in flight and is not: it went off there.
            for (int s = 0; s < kMaxProjectiles; ++s)
            {
#if HLDS_WITH(DECAY)
                // (A mission's host's are shown there as they fly; and the
                // partner tells of its own.)
                if (match.isCoop() && (host || (match.shotWas[s] == 0 && coopTheirs(match, s))))
                    continue;
#endif
                const Projectile &shot = a.shots[s];
                const std::uint8_t now = shot.active ? netBurstOf(shot.kind) : 0;
                const bool is = now != 0;
                if (match.shotWas[s] != 0 && match.shotWas[s] != now)
                    netSay(match, netEvent(NetEventType::Burst, match.shotWas[s] - 1, match.shotAt[s][0] >> 10,
                                           match.shotAt[s][1] >> 10, match.shotAt[s][2] >> 10));
                match.shotWas[s] = now;
                for (int i = 0; is && i < 3; ++i)
                    match.shotAt[s][i] = shot.pos[i];
            }
            // Their death; and after a while, their return.
            if (match.blameMs > 0)
                match.blameMs -= ms;
#if HLDS_WITH(OPFOR)
            // (Their glow shell: gone at once when they die.)
            match.shellMs = player.health <= 0 || match.shellMs <= ms ? 0 : match.shellMs - ms;
#endif
            if (player.health <= 0)
            {
                if (match.wasAlive && !match.over)
                {
                    match.wasAlive = false;
                    match.deadMs = 0;
#if HLDS_WITH(OPFOR)
                    // (A power-up is let go: the host puts it back.)
                    if (player.arsenal != nullptr)
                        player.arsenal->haveOf = static_cast<std::uint16_t>(player.arsenal->haveOf & ~kArsenalOfPowerup);
#endif
                    const int killer = match.blameMs > 0 ? match.blamed : kNetPlayers;
                    netSay(match, netEvent(NetEventType::Died, killer));
                    // (What they held, left in a box: the host says where.)
                    if (match.boxCount > 0)
                    {
                        const NetEvent box = detail::netBoxOf(player, yaw);
                        if (host)
                            detail::netBoxLeave(match, w, box);
                        else
                            netSay(match, box);
                    }
                    detail::netNotice(match, NetEventType::Died, match.me, killer);
                    detail::netCount(match, match.me, killer);
                    if (host)
                        detail::netScore(match, match.me, killer);
#if HLDS_WITH(DECAY)
                    if (match.isCoop())
                        coopDied(match, w, player, match.me);
#endif
                }
                match.deadMs += ms;
#if HLDS_WITH(DECAY)
                // (A mission is lost with either of them: nobody comes back.)
                if (match.isCoop() && coopLostBy(w, match.me) >= 0)
                    match.deadMs = 0;
#endif
                if (match.deadMs >= kNetRespawnMs && !match.over)
                    netSpawn(match, w, player);
            }
        }
        // (The pickup asked for a second ago and not given: ask again.)
        if (a.wanted == -2 && ((match.playedMs / 1000) != ((match.playedMs + ms) / 1000)))
            a.wanted = -1;

        // ---- where they are, for the next frame
        detail::netMine(match, player, yaw, pitch, did, lamp);

        // ---- what the others did
        detail::netEvents(match, w, player);
        detail::netShare(match);

        // ---- the others, here
        for (int p = 0; p < kNetPlayers && match.firstActor >= 0; ++p)
        {
            if (p == match.me)
                continue;
            ActorState &actor = a.states[match.firstActor + p];
            const NetPlayer &heard = netPlayer(match, p);
            const bool here = (heard.flags & kNetHere) && (heard.flags & kNetInGame) && match.model >= 0;
            if (!here)
            {
                if (actor.active)
                {
                    actor.active = false;
                    actorPlaceBox(a, match.firstActor + p);
                }
                if (match.egonMs[p] >= 0)
                {
                    egonQuiet(w, 1 + p);
                    match.egonMs[p] = -1;
                }
                match.glide[p].placed = false;
                match.pose[p] = 0;
                continue;
            }
            netGlide(match.glide[p], heard, ms);
            const bool alive = (heard.flags & kNetAlive) != 0;
            const bool crouched = (heard.flags & kNetCrouched) != 0;
            if (!actor.active || actor.kind != static_cast<std::uint8_t>(ActorKind::Player))
            {
                actor = ActorState();
                actor.active = true;
                actor.kind = static_cast<std::uint8_t>(ActorKind::Player);
                actor.model = static_cast<std::uint16_t>(match.model);
                actor.health = kNetActorHealth;
                match.pose[p] = 0;
            }
            actor.model = static_cast<std::uint16_t>(match.characterModel[p] != 0 ? match.characterModel[p] : match.model);
#if HLDS_WITH(DECAY)
            if (match.isCoop())
                actor.body = match.seat(p) == 0 && !slavePlayers ? 1 : 0; // (Gina's head is the model's second)
#endif
            // (Where their middle is: the players' model has its origin
            // there, as the game's player has -- not at their feet, as most
            // actors' do. HlActors.hpp's boxes for a Player know it.)
            actor.pos[0] = match.glide[p].pos[0];
            actor.pos[1] = match.glide[p].pos[1];
            actor.pos[2] = match.glide[p].pos[2];
            actor.yaw = heard.yaw;
            actor.mood = crouched ? 1 : 0;
            actor.flags = alive ? kActorSolid : 0;
            // (Dead, they are no longer shot at: what is dead is passed by.)
            actor.ai = alive ? 0 : kAiDead;
#if HLDS_WITH(OPFOR)
            // (Their glow shell, while their console says it shows: kept on
            // a little past each frame that says so, for one that is lost;
            // one a bolt gave them here runs as it was given.)
            if (alive && (heard.flags & kNetShocked) && actor.shellMs.value < kNetShellHoldMs)
                actor.shellMs.value = kNetShellHoldMs;
#endif
            // What they are doing, as a body does it.
            const int speed = (heard.velocity[0] < 0 ? -heard.velocity[0] : heard.velocity[0]) +
                              (heard.velocity[1] < 0 ? -heard.velocity[1] : heard.velocity[1]);
            const std::uint8_t pose = !alive ? kPoseDead
                                      : !(heard.flags & kNetOnGround) ? kPoseJump
                                      : crouched ? (speed > 2 ? kPoseCrawl : kPoseCrouch)
                                      : speed > 22 ? kPoseRun
                                      : speed > 2 ? kPoseWalk
                                                  : kPoseIdle;
            if (pose != match.pose[p])
            {
                static constexpr std::uint32_t kClips[] = {0,
                                                           nameHash("look_idle"),
                                                           nameHash("walk"),
                                                           nameHash("run"),
                                                           nameHash("crouch_idle"),
                                                           nameHash("crawl"),
                                                           nameHash("jump"),
                                                           nameHash("die_simple")};
                actorPlay(a, actor, kClips[pose], pose == kPoseDead || pose == kPoseJump);
                match.pose[p] = pose;
            }
            actorPlaceBox(a, match.firstActor + p);
            detail::netEgon(match, w, p, actor, heard, alive && !match.over, ms);
            // ... and walking into the map's things here, as they do there.
            if (alive)
            {
                if (match.isCoop())
                    continue; // (the host's alone, and its own way: coopShow)
                PlayerState ghost = detail::netGhost(match, w, p);
#if HLDS_WITH(OPFOR)
                w.ctf.value.touchTeam = match.profiles[p].team; // (for the map's team triggers)
#endif
                logicGhostTouch(w, ghost);
            }
        }
#if HLDS_WITH(DECAY)
        if (match.isCoop())
            coopShow(match, w, player, ms);
#endif
#if HLDS_WITH(OPFOR)
        // (... and this console's player's, for theirs.)
        w.ctf.value.touchTeam = match.me < kNetPlayers ? match.profiles[match.me].team : 0;
#endif

#if HLDS_WITH(OPFOR)
        detail::netCtfPlace(match, w);
        detail::netCtfShow(match, w, player);
        detail::netCtfLines(match, w, ms);
        detail::netCtfSounds(match, w);
#endif

        // ---- the host's own business
        match.playedMs += ms;
        if (netLastMinute(match))
            match.warned = match.warnDue = true;
        if (match.over)
            detail::netFinalWatch(match);
#if HLDS_WITH(OPFOR)
        // (The points the map's own triggers gave are the host's to count.)
        if (!host)
            w.ctf.value.points = 0;
#endif
        if (!host)
            return;
        for (NetMatch::Taken &slot : match.taken)
        {
            if (slot.actor < 0 || (slot.ms -= ms) > 0)
                continue;
            a.states[slot.actor].active = true;
            actorPlaceBox(a, slot.actor);
            match.host().out.add(netEvent(NetEventType::Back, 0, slot.actor));
            slot.actor = -1;
        }
        // (A box left, gone after its time: nobody's.)
        for (int b = 0; b < match.boxCount; ++b)
        {
            if (match.boxMs[b] == 0 || (match.boxMs[b] -= ms) > 0)
                continue;
            match.boxMs[b] = 0;
            const int index = match.boxFirst + b;
            a.states[index].active = false;
            actorPlaceBox(a, index);
            match.host().out.add(netEvent(NetEventType::Taken, kNetPlayers, index, 0));
        }
#if HLDS_WITH(OPFOR)
        detail::netCtfHost(match, w, player, ms);
#endif
        if (!match.over)
        {
            bool done = match.minuteLimit > 0 && match.playedMs >= match.minuteLimit * 60000;
            // (In teamplay, a team's frags: the game's teamplay rules.)
            for (int p = 0; p < kNetPlayers && !match.rules.teams(); ++p)
                done = done || (match.fragLimit > 0 && match.frags[p] >= match.fragLimit);
            for (int t = 1; t <= 2 && match.rules.teams() && !match.rules.ctf(); ++t)
                done = done || (match.fragLimit > 0 && match.teamFrags[t] >= match.fragLimit);
#if HLDS_WITH(OPFOR)
            // (Capture the Flag: a team's captures, to the host's limit --
            // no more than the map's own most, if it has one.)
            if (match.rules.ctf())
            {
                int most = match.fragLimit;
                if (match.captureMost > 0 && (most <= 0 || match.captureMost < most))
                    most = match.captureMost;
                for (int t = 1; t <= 2; ++t)
                    done = done || (most > 0 && match.captures[t] >= most);
            }
#endif
            if (done)
                netEndMatch(match);
        }
    }
} // namespace hldata

#if HLDS_WITH(DECAY)
#include "HlCoopGame.hpp"
#endif
