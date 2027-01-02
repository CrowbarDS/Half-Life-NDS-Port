#pragma once

// What makes a map do things: doors, buttons, triggers and the wiring between
// them.
//
// In the PC game every one of these is an object with virtual Use, Touch and
// Think, driven by an engine that calls them. Here they are rows of a table
// (LogicRecord, HlLevel.hpp) that the converter filled in from the map's
// entity lump, a second table of live state, and one function per event --
// the design of the PS1 port this project follows. It is far less general and
// that is the point: the whole of it fits in the instruction cache's worth of
// code and a few kilobytes of state.
//
// The BEHAVIOUR, though, is the PC game's, rule for rule, because maps are
// built against the details: a door fires its target at BOTH ends of its
// travel; a door that has a name cannot be opened by walking into it; a button
// resets the multisource it feeds when it pops back out. Each rule below is
// from the SDK (dlls/doors.cpp, buttons.cpp, triggers.cpp, subs.cpp).
//
// HOW THINGS TALK. Every entity may have a NAME and a TARGET. Firing a target
// means "use" every entity with that name. Using does a different thing per
// kind (logicUse). A fire can be delayed -- that is the event queue -- and can
// remove entities by name first (killtarget).
//
// TIME is milliseconds, advanced once per displayed frame by however long the
// frame took.
//
// std-only and inline, like the collision it sits on: the host tests run it.

#include "HlGameBuild.hpp"
#include "HlFullGuest.hpp"
#include <cstring>

#include "HlAchEvents.hpp"
#include "HlActors.hpp"
#include "HlLevelReader.hpp"
#include "HlLightStyle.hpp"
#include "HlPlayerMove.hpp"
#include "HlProfileParts.hpp"
#include "HlSound.hpp"
#include "HlSkill.hpp"
#include "HlSprite.hpp"
#include "HlWalk.hpp"

namespace hldata
{
    /// A brush entity as it is right now. The renderer draws from this and the
    /// collision is kept in step with it (logicPlaceBrush).
    struct BrushState
    {
        fx pos[3];
        bool active; ///< present: drawn, and solid if its record says so
        /// How it is turned about `pos`: pitch, yaw, roll, in turns (65536
        /// to the circle). Only doors on hinges and fans are ever not 0.
        std::uint16_t angles[3];
        /// How solid it is drawn, if something (an env_render) has said
        /// otherwise than its record: 1..31, or kBrushUnseen; 0: as made.
        std::uint8_t look;
        /// Which face its '+' textures show: 0 their own, 1 the other (the
        /// game's "frame": a button pressed in, a light fixture switched
        /// off, a charger with nothing left). Worked out each tick from what
        /// the thing is doing.
        std::uint8_t frame;
        /// How far a conveyor's belt has slid: texels (Q12), round and
        /// round every 1024.
        fx scroll;
    };
    inline constexpr std::uint8_t kBrushUnseen = 32;

    enum class MoveState : std::uint8_t
    {
        AtBottom, ///< where it starts
        GoingUp,
        AtTop,
        GoingDown,
    };

    /// The live half of a LogicRecord.
    struct LogicState
    {
        MoveState move = MoveState::AtBottom;
        bool dead = false;    ///< removed, or used up
        bool running = false; ///< a multi_manager with targets still to fire
        std::int32_t timer = -1; ///< ms until its pending "think"; -1 = none
        /// Q30: how far along its travel. For a pushable (which has no
        /// travel) it is instead 1 while the game's pev->friction for it is
        /// still the 0 CPushable::Spawn leaves: its first slide on the floor
        /// is not slowed (pushableTick), after which the engine makes it 1.
        std::int32_t phase = 0;
        /// A multisource's inputs that are on. For a train: the path corner it
        /// last arrived at. For a rotating door: the angle it rests at. For a
        /// multi_manager: one more than who set it going (its activator, a
        /// record index: detail::activatorOf), 0 none known.
        std::uint32_t bits = 0;
        fx speed = 0;            ///< a train's current speed: corners change it
        std::int16_t master = -1; ///< its multisource, as a record index; -1 = none
        /// A mover's position at phase 0. For a pushable: ms until its scrape
        /// may be heard again, and what holds it still (pushableTick).
        fx base[3] = {0, 0, 0};
        fx travel[3] = {0, 0, 0}; ///< ... and its whole travel from there
        /// What it fires, if a trigger_changetarget has given it something
        /// else to (a name id); 0: the map's own (LogicRecord::target).
        std::uint16_t target = 0;
        /// The damage a func_guntarget has taken this ride. For a
        /// scripted_sequence that takes its actor at the start: non-zero once
        /// it has (the game's CineThink takes it once, never again). For a
        /// multisource: non-zero if all its inputs were on at some time this
        /// tick (logicMasterAllows).
        std::int32_t hurt = 0;
    };

    struct LogicEvent
    {
        bool active = false;
        std::uint8_t useType = kUseToggle;
        std::uint16_t target = 0;
        std::uint16_t killTarget = 0;
        std::int16_t caller = -1;
        std::int32_t ms = 0;
    };

    // The states that outlive a map (env_global): a handful of named switches
    // one map sets and a later one reads. They are the caller's, not the
    // LogicWorld's, because the LogicWorld is torn down with its map.
    inline constexpr std::uint8_t kGlobalOff = 0;
    inline constexpr std::uint8_t kGlobalOn = 1;
    inline constexpr std::uint8_t kGlobalDead = 2;
    inline constexpr int kMaxGlobals = 32;
    /// Not a map's switch: how hard the world pulls the player, in percent
    /// (PlayerState::gravityPercent), kept among the switches so that it goes
    /// into the next map and into a save as they do.
    inline constexpr std::uint32_t kGlobalPlayerGravity = nameHash("!player_gravity");
    /// ... and how hard the game is (kSkillEasy..kSkillHard: HlSkill.hpp),
    /// set as a game is begun; a game that has none is MEDIUM.
    inline constexpr std::uint32_t kGlobalSkill = nameHash("!skill");
    /// ... and whether the player is held where they stand (the game's
    /// FL_FROZEN, which is the player's own): kGlobalOn from a camera that
    /// takes the controls, or a trigger_playerfreeze, until it gives them
    /// back -- in the next map too, and in a save (logicFrozen).
    inline constexpr std::uint32_t kGlobalPlayerFrozen = nameHash("!player_frozen");

    struct Globals
    {
        std::uint32_t hash[kMaxGlobals] = {};
        std::uint8_t state[kMaxGlobals] = {};
        int count = 0;

        /// The state called `name`, or -1 if nothing has set it yet.
        int get(std::uint32_t name) const
        {
            for (int i = 0; i < count; ++i)
            {
                if (hash[i] == name)
                    return state[i];
            }
            return -1;
        }

        void set(std::uint32_t name, std::uint8_t value)
        {
            for (int i = 0; i < count; ++i)
            {
                if (hash[i] == name)
                {
                    state[i] = value;
                    return;
                }
            }
            if (count < kMaxGlobals)
            {
                hash[count] = name;
                state[count++] = value;
            }
        }
    };

    inline constexpr int kMaxLogicEvents = 128;
    /// A chain of entities firing each other stops here. Maps do not go this
    /// deep; a loop in a map's wiring would otherwise never end.
    inline constexpr int kMaxFireDepth = 8;
    /// How close the player's box has to come to a door for that to count as
    /// touching it.
    inline constexpr fx kTouchSlack = fxFromInt(1);
    /// USE reaches this far, and only works on what is roughly ahead.
    inline constexpr fx kUseRange = fxFromInt(64);
    inline constexpr fx kUseMinFacing = 2048; // cos 60 in Q12

    /// How many actors a map has room for beside its own: the visitors from
    /// the map before; or, on a multiplayer map (one with a place a match's
    /// player comes in at), the players of a match (HlActors.hpp).
    inline bool matchMap(const LevelView &view)
    {
        for (std::uint32_t e = 0; e < view.entityCount; ++e)
        {
            if (view.entities[e].classId == static_cast<std::uint16_t>(EntityClass::InfoPlayerDeathmatch))
                return true;
        }
        return false;
    }
    inline int spareActorsOf(const LevelView &view)
    {
        return matchMap(view) ? kMaxMatchPlayers : kMaxVisitors;
    }
    /// How many of those may come with a mind of their own: the visitors
    /// (the monster that follows the player through keeps fighting).
    inline int spareMindsOf(const LevelView &view)
    {
        return matchMap(view) ? 0 : kMaxVisitors;
    }

    /// Everything the logic works on. The pointers are the caller's arrays:
    /// level data is read, live state is written.
    struct LogicWorld;
    struct PlayerState;
    struct SkillData;
    struct AiCtx;
    /// What an expansion's family (HlShift.hpp, HlOpfor.hpp) does in the
    /// core's place: set as it is loaded, cleared as it goes. (The core
    /// names none of its code: none of it is in the program.) Each hook is
    /// only in the programs of the games whose family sets it.
    struct ExpansionHooks
    {
#if HLDS_WITH(SHIFT)
        /// An item it has (its armour; its batteries, by its numbers): true
        /// if it is one of its, `took` then whether it was taken.
        bool (*itemTake)(PlayerState &, std::uint8_t item, std::uint32_t &got, const SkillData &, bool &took) = nullptr;
#endif
#if HLDS_WITH(HALFLIFE) && HLDS_WITH(UNITS)
        /// The PlayStation 2 maps' own (HlPs2.hpp): LogicKind::EyeScanner,
        /// WarpBall and TriggerRandom used, and each frame; and what is seen
        /// of a charger, each frame.
        void (*ps2Use)(LogicWorld &, PlayerState &, int index, int caller, int useType, int depth) = nullptr;
        void (*ps2Tick)(LogicWorld &, PlayerState &, int index, int ms) = nullptr;
        void (*chargerShow)(LogicWorld &, const PlayerState &, int index, int ms) = nullptr;
        /// ... and where the ends of a beam of one are (kBeamCarried).
        void (*beamCarried)(const LogicWorld &, const LogicRecord &, fx *from, fx *to) = nullptr;
#endif
#if HLDS_WITH(SHIFT) || HLDS_WITH(OPFOR)
        /// Its logic kinds (the map rules, LogicKind::GameCounter on, and
        /// LogicKind::WarpBall): used, and each frame.
        void (*logicUse)(LogicWorld &, PlayerState &, int index, int useType, int depth) = nullptr;
        void (*logicTick)(LogicWorld &, PlayerState &, int index, int ms) = nullptr;
#endif
#if HLDS_WITH(SHIFT)
        /// A monster_generic of its (kActorHeadTurns), as it thinks.
        void (*genericRunAI)(AiCtx &) = nullptr;
#endif
#if HLDS_WITH(OPFOR)
        /// Where the points of a wire of its are (LogicKind::Wire): its
        /// segments + 1 of them, three each, top first; null if it has not
        /// been hung yet (it hangs straight down).
        const fx *(*wirePoints)(const LogicWorld &, int index) = nullptr;
        /// All its wires' points, and where each was a step before: `count`
        /// of each, the map's wires one after another. Kept in a save, so
        /// that a rope loaded swings on as it did.
        void (*wireArrays)(const LogicWorld &, fx (*&points)[3], fx (*&before)[3], int &count) = nullptr;
#endif
    };
    inline ExpansionHooks expansionHooks;

    /// What a frame goes through the records for, a list of each
    /// (LogicWorld::NameIndex::walks): most of a big map's records are
    /// glows, sounds and marks, which most of these have nothing to do with.
    enum RecordWalk : std::uint8_t
    {
        kWalkTick,    ///< the logic's own: timers, movement, the player's touches
        kWalkLights,  ///< the switched lights
        kWalkShown,   ///< what a brush shows of its textures; conveyors
        kWalkPushes,  ///< what pushes monsters
        kWalkHurts,   ///< what hurts them
        kWalkJumps,   ///< ... and throws them
        kWalkCrushes, ///< the movers that hurt what they come into
        kWalkMakers,  ///< makers, chargers, guns
        kWalkEffects, ///< the effects with something to work out
        kWalkDrawn,   ///< sprites and beams
        kWalkLoops,   ///< what may be heard for as long as it is on
        kWalkBoxes,   ///< the boxes that can be pushed
        kWalks,
    };

    struct LogicWorld
    {
        const LogicRecord *records = nullptr;
        int recordCount = 0;
        const LogicAux *aux = nullptr;
        const PathCorner *corners = nullptr;
        const Brush *brushes = nullptr;
        int brushCount = 0;
        /// The level's models, for the shapes of trigger volumes that are
        /// not boxes (LogicRecord::pad); may be null.
        Unsaved<const Model *> models;
        Unsaved<int> modelCount;

        LogicState *states = nullptr;      ///< one per record
        BrushState *brushStates = nullptr; ///< one per brush
        MoverHull *movers = nullptr;       ///< one per brush: the collision's copy
        MoveWorld *world = nullptr;        ///< the world those movers belong to
        /// Room for the planes of the box hulls of the boxes there are
        /// (moverMakeBox): kBoxPlanes for each size of box (logicBoxSizes),
        /// given by whoever made the world. None: the boxes are met by their
        /// brushes' own clip hulls, and are not grown by the engine's unit.
        Plane *boxPlanes = nullptr;

        /// The ladder volumes, one per record of kind Ladder in record order:
        /// the collision's copy, which the logic switches off if a ladder is
        /// removed.
        LadderVolume *ladders = nullptr;

        Globals *globals = nullptr; ///< may be null: then every state is unknown
        /// The map's actors; may be null (then scripts find nobody).
        ActorWorld *actors = nullptr;
        /// By name id, the hash of the name: how a clip's event, which knows
        /// a target only by hash, finds it. May be null.
        const std::uint32_t *nameHashes = nullptr;
        int nameCount = 0;
        /// The records by name, so that what is fired by name is found
        /// without looking at every record (logicIndexNames fills it, at
        /// logicInit): for each name id, its first record + 1 (0: none), with
        /// kNamedCorner if a track corner has it too; for each record, the
        /// next of its name + 1 (0: the last); and the multisources, whose
        /// latch is let go each tick. Room given by whoever made the world:
        /// nameCount, recordCount and recordCount of each. Null: every
        /// record is looked at, as before.
        struct NameIndex
        {
            std::uint16_t *first = nullptr;
            std::uint16_t *next = nullptr;
            std::uint16_t *sources = nullptr;
            int sourceCount = 0;
#ifndef HLDS_CHILD // (a guest's program has no room for the lists)
            /// The records of each RecordWalk, in their order, one list
            /// after another: walk k's from walkFrom[k] to walkFrom[k + 1].
            /// Room for logicWalksRoom() of them, or null: every record is
            /// looked at.
            std::uint16_t *walks = nullptr;
            std::uint16_t walkFrom[kWalks + 1] = {};
#endif
        };
        Unsaved<NameIndex> byName;

        /// What each record sounds like (the level's LogicSounds), and where
        /// what is heard is put for the caller to play. Either may be null:
        /// then nothing is heard.
        const LogicSound *sounds = nullptr;
        SoundQueue *heard = nullptr;
        /// The level itself, for what has to be looked up in it (what a
        /// wall is made of); may be null.
        const LevelView *level = nullptr;
        /// The sounds the map's models make in their clips, by the hash of
        /// their names (the level's ModelSounds, sorted); may be null.
        const ModelSound *modelSounds = nullptr;
        int modelSoundCount = 0;
        /// What the doors and buttons that last said they are locked (or now
        /// work) have said: until each may play its sound again, and its line
        /// -- the game's own waits for each (PlayLockSounds: a door's sound
        /// 3 s, a button's 0.5 s, a line 6 s) -- and how far through its
        /// group of lines each kind is (SENTENCEG_PlaySequentialSz: in turn,
        /// the last one twice, then no more). The last few; `record` the
        /// record index + 1, 0 for none. Saved, unlike the game's: a save
        /// loaded, or the map come back to, goes on with the next line.
        struct LockWait
        {
            std::uint16_t record = 0;
            std::uint8_t lockedNext = 0;   ///< the game's iLockedSentence
            std::uint8_t unlockedNext = 0; ///< ... iUnlockedSentence
            std::uint8_t saidAll = 0;      ///< bEOFLocked (1), bEOFUnlocked (2)
            std::int32_t soundMs = 0;
            std::int32_t lineMs = 0;
        };
        /// (No map has more than two doors or buttons with lines: one with
        /// a place in its lines is let go only if all the others have one.)
        static constexpr int kLockWaits = 8;
        struct LockSaid
        {
            /// (Where the one wait of all of them was, written still -- 0 --
            /// so that a save keeps the layout it had.)
            std::int32_t unused = 0;
            LockWait waits[kLockWaits];
        };
        LockSaid lockSaid;
        /// (Where the doors and buttons that had refused the player were
        /// listed, when only those said they were unlocked: no longer used,
        /// all 0, kept so that a save keeps the layout it had.)
        static constexpr int kRefused = 8;
        std::uint16_t refused[kRefused] = {};
        int refusedNext = 0;
        /// How many of the map's own marks are kept on the walls at once.
        int marksLimit = 16;
        /// Until the map's own marks are next looked at (detail::marksNear).
        std::int32_t marksDueMs = 0;
        /// ... and the ways between the nodes (detail::linksTick).
        std::int32_t linksDueMs = 0;
        /// What soldiers call out (Section::Speech), if the map has it; and
        /// after it, what the people say (kTalkTableAt: AiWorld::speechCount
        /// says if it is that long).
        const std::uint16_t *speech = nullptr;
        /// Set when the map starts a track of music: its number. The caller
        /// plays it, and sets this back to -1.
        int musicRequest = -1;
        /// What the map has asked to be written on the screen since the
        /// caller last looked (indices into the level's Messages): the
        /// caller shows them and sets the count back to 0.
        std::uint16_t shown[4] = {};
        int shownCount = 0;
        /// What the achievements are told of (HlAchEvents.hpp): the
        /// caller's, and emptied by it. Null: nothing is told.
        AchEvents *achievements = nullptr;
        /// What has broken since the caller last looked (record indices):
        /// the caller throws its pieces and sets the count back to 0. And
        /// the way the blow that last struck something was going (Q12),
        /// for which way they are thrown.
        std::uint16_t broke[4] = {};
        int brokeCount = 0;
        /// Which switched lights are off (a bit per style under
        /// kLightStyles): worked out each tick from the Light records.
        std::uint64_t stylesOff = 0;
        /// The level's strings (its Strings section), for what is read from
        /// them as the map goes: a light's pattern.
        Unsaved<const char *> strings;
        /// How each switched light (style 32 on) shines while it is on: its
        /// pattern (lights.cpp's m_iszPattern), or null for steady. Worked
        /// out each tick with stylesOff.
        Unsaved<std::array<const char *, kLightStyles - 32>> stylePattern;
        fx struckFrom[3] = {0, 0, 0};

        /// One byte per path corner, the caller's: what has changed about a
        /// track node since the map started (kNodeOff, kNodeSpent). May be
        /// null on a map with no track.
        std::uint8_t *cornerState = nullptr;
        int cornerCount = 0;
        /// Set when something has put the player somewhere else facing a
        /// given way (a teleport): the caller sets the view to `faceYaw` and
        /// clears it.
        bool faceSet = false;
        std::uint16_t faceYaw = 0;
        /// How far the player's view has been turned by what they are riding
        /// this tick, in turns: the caller adds it to the view and clears it.
        std::int32_t viewTurn = 0;

        LogicEvent events[kMaxLogicEvents];
        int eventsDropped = 0; ///< fires lost because the queue was full

        // What is seen and felt (HlEffects.hpp). The view's shake: how long
        // it has left, of how long, and how far it throws the eye at its
        // worst. The screen's fade: how far it is over the picture now, of
        // 255 (the game's alpha), and in what colour (RGB15; black unless
        // the env_fade said otherwise): the caller shows it.
        std::int32_t shakeMs = 0, shakeWholeMs = 0;
        fx shakeAmplitude = 0;
        bool fading = false, fadeFrom = false;
        std::int32_t fadeMs = 0, fadeWholeMs = 0, fadeHoldMs = 0;
        std::uint8_t fadeDark = 0, fadeLevel = 0;
        std::uint16_t fadeColour = 0;
        std::uint32_t effectSeed = 4711;
        /// The level's Sprites, for how many frames each has; may be null.
        const SpriteRef *sprites = nullptr;
        int spriteCount = 0;

        /// Set when the map asks for the game to be saved: the caller does
        /// it, and clears this.
        bool saveRequested = false;
        /// A game between consoles (HlNetGame.hpp): what the player's shots
        /// and blows have struck of the map's breakable things this tick --
        /// the record and how hard, in pairs -- for the other consoles to
        /// be told. Only kept while `sharing`; whoever reads it empties it.
        bool sharing = false;
        /// The player holds USE: a box they walk into is not pushed (it is
        /// theirs to pull, logicPull). Whoever reads the buttons sets it.
        Unsaved<bool> useHeld;
        /// ... as it was during the player's last move, whose touch of a box
        /// this tick's shove is (the game's CPushable::Touch asks of the
        /// buttons at the touch): logicTick keeps it, at its end.
        Unsaved<bool> useHeldAtTouch;
        /// The guns' aim is NOT to bend towards a monster near it (it may on
        /// EASY and MEDIUM: the game's sv_aim, HlAutoaim.hpp). The caller's
        /// setting, given each frame: not the game's state.
        Unsaved<bool> noAutoaim;
#ifndef HLDS_CHILD
        /// Whom the player's Lock-On holds on to (HlAimMarks.hpp): an actor
        /// and kLockFirst, kLockNone, or kLockOff while the setting is off.
        Unsaved<std::int16_t> lockedOn;
#endif
        /// A match between consoles' rules, as its host set them
        /// (HlNetGame.hpp's netStart; not the game's state): a weapon lying
        /// about stays where it is when taken, and is not taken by whoever
        /// has it already (mp_weaponstay); a fall costs a flat 10, not by
        /// how hard it was (mp_falldamage 0); the lamp is not to be lit
        /// (mp_flashlight 0); the guns' autoaim is the host's to say, not
        /// the player's (0 off, 1 on; -1: the player's).
        Unsaved<bool> weaponsStay;
        Unsaved<bool> flatFalls;
        Unsaved<bool> lampBanned;
        Unsaved<std::int8_t> matchAutoaim{-1};
#if HLDS_WITH(OPFOR)
        /// Opposing Force's mortars in a match (HlOpforMortar.hpp): `on`
        /// from netStart to the next map. What the player here last used,
        /// while fresh (-1: nothing; HlNetGame.hpp ages it): a mortar it
        /// fires fires their shell, which hurts -- the other consoles' is
        /// only seen. And the mortar whose gun they turned, for the others
        /// to be told (-1: none).
        struct MortarMatch
        {
            bool on = false;
            std::int16_t usedHere = -1;
            std::int32_t usedHereMs = 0;
            std::int16_t turned = -1;
        };
        Unsaved<MortarMatch> mortarMatch;
        /// The env_laser a laser tank fires through, while its shot is
        /// worked out (its name; 0: none): the gene worm's eyes are each
        /// blinded by their own (HlOpforBoss.hpp).
        Unsaved<std::uint16_t> laserFiring;
        /// Capture the Flag: the team of whoever is being seen walking into
        /// things (a game between consoles sets it, HlNetGame.hpp; 0: none);
        /// and the points the map's own triggers have given each team since
        /// the host last took them (LogicKind::CtfGeneric), team 1 low 16
        /// bits, 2 high (CtfShare).
        struct CtfShare
        {
            std::uint8_t touchTeam = 0;
            std::uint32_t points = 0;
        };
        Unsaved<CtfShare> ctf;
#endif
        /// The RPG's laser dot, while it is in hand with its laser on: what
        /// the rockets in flight steer for (the game's laser_spot). Set by
        /// weaponsTick each tick: not the game's state.
        struct LaserSpot
        {
            bool on = false;
            fx at[3] = {0, 0, 0};
        };
        Unsaved<LaserSpot> laser;
        /// A round the player here fired from the mounted gun they man, in a
        /// game between consoles (`sharing`): the gun's record (-1: none
        /// since HlNetGame.hpp last looked), and where the round stopped --
        /// for the others to see.
        struct TankShot
        {
            std::int16_t tank = -1;
            fx at[3] = {0, 0, 0};
        };
        Unsaved<TankShot> tankShot;
        std::int16_t struck[16] = {};
        int struckCount = 0;
        /// The boxes that can be pushed, as record indices: looked up once
        /// (-1: not yet), for whatever moves and has to ask what is in its
        /// way (detail::moveBrush).
        std::int16_t pushables[48] = {};
        int pushableCount = -1;

        /// The ChangeLevel record that has been set off, or -1. The logic only
        /// says so: changing map is the caller's to do, between frames.
        int pendingChange = -1;
        /// The game is lost (LogicKind::LoadSaved): ms until the last save is
        /// to be loaded, -1 none -- and, once it has counted down to 0, the
        /// caller does it and sets it back to -1.
        std::int32_t reloadMs = -1;
        /// The end of a part of the game (LogicKind::EndSection): the caller
        /// goes back to the title, and clears this.
        bool endSection = false;
#if HLDS_WITH(DECAY)
        /// The mission is over (LogicKind::MissionEnd): ms until what comes
        /// next, -1 while it goes on -- and at 0 the caller sees to it, by
        /// whether it was won, and whether the map says to stay.
        std::int32_t missionEndMs = -1;
        bool missionWon = false, missionStays = false;
        /// The two consoles of a mission (HlCoopGame.hpp).
        struct Coop
        {
            /// The partner's console: the map is the host's to run, and only
            /// what is done to the player here is done here.
            bool guest = false;
            /// What the player here holds USE on (a box, a wheel): its
            /// record, said each frame, -1 for nothing. The partner's is the
            /// host's to pull and to turn.
            std::int16_t heldOn = -1;
            /// The host's: the other player, as their console last said,
            /// while they are in the map; null, nobody.
            PlayerState *partner = nullptr;
            /// Played by two: a trigger meant for one of them, or for both,
            /// is (kFor*). Someone alone, trying a map, sets off them all.
            bool two = false;
            /// ... by one, who is now the one and now the other
            /// (HlCoopSolo.hpp): what the other sets off is theirs to see.
            bool solo = false;
            /// ... and the brushes placed since that other was last moved
            /// with them, a bit each (HlCoopSync.hpp's kCoopBrushes).
            std::uint32_t placed[16] = {};
            void place(int brush)
            {
                if (solo && brush < 512)
                    placed[brush >> 5] |= 1u << (brush & 31);
            }
            /// The host's player is Colette, the map's second (NetMatch::seat).
            bool swapped = false;
            /// The host's, for the partner's console to be told (HlCoopGame.hpp):
            /// what the map has written on the screen; that everything they
            /// carry is taken from them; that the ground has shaken; and the
            /// camera they look through (-1: their own eyes).
            std::uint16_t shown[4] = {};
            std::uint8_t shownCount = 0;
            bool stripped = false, shaken = false;
            std::int16_t camera = -1;
            std::int16_t music = -1; ///< ... and the track it has started
            /// The host's: how many each of the two has killed.
            std::uint16_t kills[2] = {};
            std::int16_t endBy = -1; ///< (missionEndMs) the end that was come to
            /// The mirrored laser, worked out from what its records say
            /// (HlDecay.hpp): the mirrors its beams were last placed by, and
            /// its colour now (RGB15; -1: each record's own).
            std::uint32_t laserKey = 0xFFFFFFFFu;
            std::int32_t laserColour = -1;
        };
        Unsaved<Coop> coop;
#endif
        /// The Camera record the view is from, -1 none; and how long it has
        /// still to be (ms). The caller sets the view from it after the
        /// player's own (cameraView).
        std::int16_t camera = -1;
        std::int32_t cameraLeftMs = 0;
#if HLDS_WITH(HUNGER)
        /// ... one that moves (They Hunger's: detail::cameraMove; the rest of where it is
        /// on its way is in its LogicState): the way it heads, a unit
        /// vector, and its velocity, which turns that way slowly. Both kept
        /// in a save, as the game's pev->velocity is.
        struct CameraGlide
        {
            fx heading[3] = {0, 0, 0};
            fx velocity[3] = {0, 0, 0};
        };
        CameraGlide cameraGlide;
#endif
    };

    /// How hard the game is (kSkillEasy..kSkillHard): as its switches say,
    /// MEDIUM if they say nothing (a game from before there was a choice, a
    /// test with no switches).
    inline int skillLevelOf(const LogicWorld &w)
    {
        const int level = w.globals != nullptr ? w.globals->get(kGlobalSkill) : -1;
        return level >= kSkillEasy && level <= kSkillHard ? level : kSkillMedium;
    }
#if HLDS_WITH(OPFOR)
    /// The blow of a gene worm's claw (LogicKind::TriggerHurt with
    /// kGeneWormHit) at the skill played.
    inline int geneWormHit(const LogicWorld &w, const LogicRecord &record)
    {
        return static_cast<int>((record.extra[2] >> (8 * (skillLevelOf(w) - kSkillEasy))) & 0xFF);
    }
    /// ... and how it sounds where it lands: one of a claw's three, 95 to
    /// 105.
    inline void clawStrikeHeard(LogicWorld &w, const fx *at);
#endif
    /// ... and its numbers (skill.cfg's, for that level).
    inline const SkillData &skillOf(const LogicWorld &w)
    {
        return skillData(skillLevelOf(w));
    }

    /// How much a wall charger holds, at the game's level (its Spawn's
    /// gSkillData.healthchargerCapacity, suitchargerCapacity).
    inline int chargerCapacity(const LogicWorld &w, const LogicRecord &record)
    {
        return record.kind == static_cast<std::uint8_t>(LogicKind::SuitCharger) ? skillOf(w).suitcharger
                                                                                : skillOf(w).healthcharger;
    }

    /// What is used again each frame while USE is held on it
    /// (FCAP_CONTINUOUS_USE): the wall chargers, and Opposing Force's
    /// mortar wheels. (A box too, but that is logicPull's.)
    inline bool logicContinuousUse(const LogicRecord &record)
    {
        return record.kind == static_cast<std::uint8_t>(LogicKind::HealthCharger) ||
#if HLDS_WITH(OPFOR)
               record.kind == static_cast<std::uint8_t>(LogicKind::MortarWheel) ||
#endif
               record.kind == static_cast<std::uint8_t>(LogicKind::SuitCharger);
    }

    inline constexpr std::uint8_t kNodeOff = 1;   ///< the track ends before this node
    inline constexpr std::uint8_t kNodeSpent = 2; ///< its fire-once target has fired
    inline constexpr std::uint8_t kNodeAlt = 4;   ///< switched onto its branch (PathCorner::alt)

    /// Whether the global state a record depends on lets it work: it names
    /// none, or the one it names is on.
    inline bool logicGlobalAllows(const LogicWorld &w, const LogicRecord &record)
    {
        return record.globalState == 0 ||
               (w.globals != nullptr && w.globals->get(record.globalState) == kGlobalOn);
    }

    // ------------------------------------------------------------------ brushes

    /// Put a brush somewhere, turned by `angles` (pitch, yaw, roll; null for
    /// not turned), for the renderer and the collision alike.
    inline void logicPlaceBrushTurned(LogicWorld &w, int index, const fx *pos,
                                      const std::uint16_t *angles)
    {
        const Brush &brush = w.brushes[index];
        BrushState &state = w.brushStates[index];
        MoverHull &mover = w.movers[index];
#if HLDS_WITH(DECAY)
        w.coop.value.place(index);
#endif
        const std::uint16_t turn[3] = {angles != nullptr ? angles[0] : std::uint16_t(0),
                                       angles != nullptr ? angles[1] : std::uint16_t(0),
                                       angles != nullptr ? angles[2] : std::uint16_t(0)};
        for (int a = 0; a < 3; ++a)
            state.angles[a] = turn[a];
        // Exactly the identity when it is not turned, not to a third of a
        // unit in the last place: this is what tells the trace it need not
        // turn anything.
        mover.turned = turn[0] != 0 || turn[1] != 0 || turn[2] != 0;
        if (mover.turned)
        {
            anglesToAxes(turn, mover.axes);
        }
        else
        {
            for (int i = 0; i < 9; ++i)
                mover.axes[i] = (i % 4 == 0) ? (1 << kNormalShift) : 0;
        }

        // A brush that turns sweeps a circle round its pivot (a ball, if it
        // tumbles): the box that holds it at any angle is the pivot plus or
        // minus the furthest its corners get from it.
        const bool pivots = (brush.flags & kBrushHasPivot) != 0;
        const bool tumbles = pivots && (brush.flags & kBrushTumbles) != 0;
        fx reach = 0;
        if (pivots)
        {
            for (int corner = 0; corner < 8; ++corner)
            {
                const fx far[3] = {
                    fxFromInt((corner & 1) ? brush.maxs[0] : brush.mins[0]) - brush.origin[0],
                    fxFromInt((corner & 2) ? brush.maxs[1] : brush.mins[1]) - brush.origin[1],
                    tumbles ? fxFromInt((corner & 4) ? brush.maxs[2] : brush.mins[2]) -
                                  brush.origin[2]
                            : 0};
                const fx length = fxLength(far);
                if (length > reach)
                    reach = length;
            }
        }
        // A box (moverIsBox) is met as its bounds grown by a unit each way:
        // the engine's loader spreads every brush model's bounds so (its
        // Mod_LoadSubmodels), and a box's bounds are its model's. Its own
        // space is centred on it, where its hulls' planes are.
        const bool box = moverIsBox(mover);
        for (int a = 0; a < 3; ++a)
        {
            state.pos[a] = pos[a];
            mover.origin[a] = pos[a];
            if (box)
                mover.origin[a] += (fxFromInt(brush.mins[a]) + fxFromInt(brush.maxs[a])) / 2 - brush.origin[a];
            // The record's bounds are where the brush was built; it has moved
            // by however far it now is from its origin.
            const fx shift = pos[a] - brush.origin[a];
            mover.mins[a] = fxFromInt(brush.mins[a]) + shift - (box ? kFxOne : 0);
            mover.maxs[a] = fxFromInt(brush.maxs[a]) + shift + (box ? kFxOne : 0);
            if (pivots && (a < 2 || tumbles))
            {
                mover.mins[a] = pos[a] - reach;
                mover.maxs[a] = pos[a] + reach;
            }
        }
        mover.solid = (brush.flags & kBrushSolid) != 0 && state.active;
        mover.present = state.active;
        mover.contents = static_cast<std::int8_t>(brush.kind);
        if (w.world != nullptr)
            moverReachSet(*w.world, index);
    }

    /// The same for the ordinary case: turned about the vertical only.
    inline void logicPlaceBrush(LogicWorld &w, int index, const fx *pos, std::uint16_t yaw = 0)
    {
        const std::uint16_t angles[3] = {0, yaw, 0};
        logicPlaceBrushTurned(w, index, pos, angles);
    }

    /// Move a brush without turning it from how it is turned now.
    inline void logicMoveBrushTo(LogicWorld &w, int index, const fx *pos)
    {
        const std::uint16_t angles[3] = {w.brushStates[index].angles[0],
                                         w.brushStates[index].angles[1],
                                         w.brushStates[index].angles[2]};
        logicPlaceBrushTurned(w, index, pos, angles);
    }

    inline void logicSetBrushActive(LogicWorld &w, int index, bool active)
    {
        w.brushStates[index].active = active;
        logicMoveBrushTo(w, index, w.brushStates[index].pos);
    }

    namespace detail
    {
        inline bool playerInsideBrush(const LogicWorld &w, const PlayerState &player, int index)
        {
            const MoverHull &mover = w.movers[index];
            if (!mover.solid || !nearMover(mover, player.ducked, player.origin, player.origin))
                return false;
            fx local[3];
            toMoverSpace(mover, player.origin, local);
            return !hullPositionFree(player.ducked ? mover.crouched : mover.standing, local);
        }

        /// Shove the player by `delta`, stopped by the world and by every
        /// brush except the one doing the shoving.
        inline void pushPlayer(LogicWorld &w, PlayerState &player, int pusher, const fx *delta)
        {
            const bool wasSolid = w.movers[pusher].solid;
            w.movers[pusher].solid = false;
            moverReachSet(*w.world, pusher);
            const fx to[3] = {player.origin[0] + delta[0], player.origin[1] + delta[1],
                              player.origin[2] + delta[2]};
            const Trace tr = traceAll(*w.world, player.ducked, player.origin, to);
            for (int a = 0; a < 3; ++a)
                player.origin[a] = tr.endPos[a];
            w.movers[pusher].solid = wasSolid;
            moverReachSet(*w.world, pusher);
        }

        inline bool boxShove(LogicWorld &w, PlayerState &player, int record, const fx *delta);

#if HLDS_WITH(DECAY)
        /// The host: whether the partner is caught by mover `index`, which
        /// has just gone `delta`: in it, with nowhere to go that way. Where
        /// they are is a little old, and their own console carries them and
        /// shoves them; so one it reaches is only caught if there is no room
        /// ahead of it at all, however far into them it already is. (Nor is
        /// one just behind it, who pushes it: said to a quarter of a unit,
        /// they may be a hair in it.)
        [[gnu::noinline]] inline bool partnerCaught(LogicWorld &w, int index, const fx *delta)
        {
            PlayerState *partner = w.coop.value.partner;
            if (partner == nullptr || partner->health <= 0 || !playerInsideBrush(w, *partner, index))
                return false;
            const fx length = fxLength(delta);
            const fx stood[3] = {partner->origin[0], partner->origin[1], partner->origin[2]};
            bool caught = true;
            for (const int reach : {-4, 16, 64})
            {
                if (!caught || length <= 0)
                    break;
                fx way[3];
                for (int a = 0; a < 3; ++a)
                    way[a] = static_cast<fx>(static_cast<std::int64_t>(delta[a]) * fxFromInt(reach) / length);
                pushPlayer(w, *partner, index, way);
                caught = playerInsideBrush(w, *partner, index);
                for (int a = 0; a < 3; ++a)
                    partner->origin[a] = stood[a];
            }
            return caught;
        }
#endif

        /// A box's reach each way from its middle, as the engine has it:
        /// its model's bounds grown by a unit each way (logicPlaceBrush).
        inline void boxHalf(const Brush &brush, fx *half)
        {
            for (int a = 0; a < 3; ++a)
                half[a] = fxFromInt(brush.maxs[a] - brush.mins[a]) / 2 + kFxOne;
        }

        /// A box's bounds at rest, whole units: grown by the engine's unit
        /// each way if it is met as a box (moverIsBox), else as built.
        [[gnu::noinline]] inline void boxSpan(const LogicWorld &w, int brush, int *lo, int *hi)
        {
            const Brush &built = w.brushes[brush];
            const int grow = moverIsBox(w.movers[brush]) ? 1 : 0;
            for (int a = 0; a < 3; ++a)
            {
                lo[a] = built.mins[a] - grow;
                hi[a] = built.maxs[a] + grow;
            }
        }

        /// Make every box (func_pushable: the only brush entity the game
        /// makes SOLID_BBOX) a mover met as a box, its hulls' planes shared
        /// with every other box of its size, in `planes` (w.boxPlanes). Where
        /// they then are is the caller's to set (logicPlaceBrush). With no
        /// planes, and no movers, only counts the sizes (logicBoxSizes).
        [[gnu::noinline]] inline int boxSizesMake(const LogicRecord *records, int recordCount, const Brush *brushes,
                                                  Plane *planes, MoverHull *movers)
        {
            fx seen[48][3]; // (each size by its half-sizes)
            int sizes = 0;
            for (int i = 0; i < recordCount; ++i)
            {
                const LogicRecord &record = records[i];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::Pushable) || record.brush == kNoBrush)
                    continue;
                fx half[3];
                boxHalf(brushes[record.brush], half);
                int size = 0;
                while (size < sizes && std::memcmp(seen[size], half, sizeof(half)) != 0)
                    ++size;
                if (size == sizes)
                {
                    if (sizes == 48) // (never, in the game's maps)
                        continue;
                    std::memcpy(seen[size], half, sizeof(half));
                    if (planes != nullptr)
                        boxHullPlanes(half, &planes[size * kBoxPlanes]);
                    ++sizes;
                }
                if (planes != nullptr && movers != nullptr)
                    moverMakeBox(movers[record.brush], &planes[size * kBoxPlanes]);
            }
            return sizes;
        }
        inline void boxHullsSet(LogicWorld &w)
        {
            if (w.boxPlanes != nullptr)
                boxSizesMake(w.records, w.recordCount, w.brushes, w.boxPlanes, w.movers);
        }

        /// The boxes there are to push, found once.
        inline void pushableList(LogicWorld &w)
        {
            if (w.pushableCount >= 0)
                return;
            w.pushableCount = 0;
            for (int i = 0; i < w.recordCount && w.pushableCount < 48; ++i)
            {
                if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::Pushable) && w.records[i].brush != kNoBrush)
                    w.pushables[w.pushableCount++] = static_cast<std::int16_t>(i);
            }
        }
        inline bool boxInMover(const LogicWorld &w, int record, int mover);
        inline bool boxStandsOn(LogicWorld &w, int record, int mover);
        inline void crushPlayer(LogicWorld &w, PlayerState &player, int index, int ms);
        inline bool playerStuckBesides(LogicWorld &w, const PlayerState &player, int index);

        /// One riding what turns about the upright is turned with it, by
        /// `turn` about `pivot`: where they stand on it, and their view.
        inline void turnRider(LogicWorld &w, PlayerState &player, const fx *pivot, std::int16_t turn)
        {
            if (turn == 0)
                return;
            const fx x = player.origin[0] - pivot[0];
            const fx y = player.origin[1] - pivot[1];
            std::int32_t sine, cosine;
            fxSinCosFine(static_cast<std::uint16_t>(turn), sine, cosine);
            player.origin[0] = pivot[0] + static_cast<fx>((static_cast<std::int64_t>(x) * cosine -
                                                           static_cast<std::int64_t>(y) * sine) >>
                                                          kNormalShift);
            player.origin[1] = pivot[1] + static_cast<fx>((static_cast<std::int64_t>(x) * sine +
                                                           static_cast<std::int64_t>(y) * cosine) >>
                                                          kNormalShift);
            w.viewTurn += turn;
        }

        /// How far a point is taken by what turns about `pivot` from the
        /// angles `from` to the angles `to`: where it is in the brush's own
        /// space as it stood, carried to where that is now (the engine's
        /// SV_PushRotate).
        inline void arcDelta(const std::uint16_t *from, const std::uint16_t *to, const fx *pivot, const fx *point,
                             fx *delta)
        {
            std::int32_t a[9], b[9];
            anglesToAxes(from, a);
            anglesToAxes(to, b);
            const fx d[3] = {point[0] - pivot[0], point[1] - pivot[1], point[2] - pivot[2]};
            fx local[3];
            for (int j = 0; j < 3; ++j)
                local[j] = static_cast<fx>((static_cast<std::int64_t>(d[0]) * a[j] + static_cast<std::int64_t>(d[1]) * a[3 + j] +
                                            static_cast<std::int64_t>(d[2]) * a[6 + j]) >> kNormalShift);
            for (int i = 0; i < 3; ++i)
                delta[i] = static_cast<fx>((static_cast<std::int64_t>(local[0]) * b[3 * i] + static_cast<std::int64_t>(local[1]) * b[3 * i + 1] +
                                            static_cast<std::int64_t>(local[2]) * b[3 * i + 2]) >> kNormalShift) - d[i];
        }

        /// The tossed things lying on brush `index`: a bit each, in the shots
        /// (a grenade, a satchel, a scrap thrown out) and in the gibs that lie
        /// still, found by a point a little under each meeting it -- where
        /// its own fall stopped it. Only those over the brush's top are
        /// looked at.
        struct Tossed
        {
            std::uint32_t shots = 0;
            std::uint32_t gibs = 0;
        };
        [[gnu::noinline]] HL_COLD Tossed tossedOn(const LogicWorld &w, int index)
        {
            static_assert(kMaxProjectiles <= 32 && kMaxGibs <= 32, "a bit each");
            Tossed on;
            if (w.actors == nullptr || w.world == nullptr)
                return on;
            const MoverHull &mover = w.movers[index];
            auto lies = [&](const fx *pos)
            {
                for (int a = 0; a < 2; ++a)
                {
                    if (pos[a] < mover.mins[a] - kFxOne || pos[a] > mover.maxs[a] + kFxOne)
                        return false;
                }
                if (pos[2] < mover.mins[2] || pos[2] > mover.maxs[2] + fxFromInt(4))
                    return false;
                const fx under[3] = {pos[0], pos[1], pos[2] - fxFromInt(2)};
                const Trace t = traceToss(*w.world, pos, under);
                return !t.startSolid && t.fraction < kFractionOne && t.mover == index;
            };
            for (int n = 0; n < kMaxProjectiles; ++n)
            {
                const Projectile &shot = w.actors->shots[n];
                if (shot.active && (shot.kind == kShotGrenade || shot.kind == kShotSatchel || shot.kind == kShotGib) &&
                    lies(shot.pos))
                    on.shots |= 1u << n;
            }
            for (int n = 0; n < kMaxGibs; ++n)
            {
                const Gib &gib = w.actors->gibs[n];
                if (gib.active && gib.resting && lies(gib.pos))
                    on.gibs |= 1u << n;
            }
            return on;
        }

        /// Move a brush to `pos`, carrying the player if they stand on it and
        /// pushing them if it runs into them -- and likewise the boxes that
        /// can be pushed: one standing on it goes where it goes, one in its
        /// way is pushed along. False -- with the brush put back, and the
        /// player where they were -- if the player or a box ends up with
        /// nowhere to go: it is BLOCKED (`by`, if given, says by which player,
        /// if it is by one).
        inline bool moveBrush(LogicWorld &w, PlayerState &player, int index, const fx *pos,
                              PlayerState **by = nullptr)
        {
            fx old[3], delta[3];
            for (int a = 0; a < 3; ++a)
            {
                old[a] = w.brushStates[index].pos[a];
                delta[a] = pos[a] - old[a];
            }
            const fx stood[3] = {player.origin[0], player.origin[1], player.origin[2]};
            const bool rider = player.onGround && player.groundMover == index;
            // (Which boxes stand on it, before it moves from under them.)
            pushableList(w);
            std::uint64_t riding = 0;
            const MoverHull &before = w.movers[index];
            // (... and what was thrown and lies on it, and the pieces of what
            // came apart: taken where it goes, once it has gone -- a grenade
            // on a lift going up is not left in it, nor one on a train
            // behind, as the game's pusher moves whatever rests on it.)
            const Tossed tossed = before.solid ? tossedOn(w, index) : Tossed{};
            auto carry = [&]()
            {
                for (int n = 0; n < kMaxProjectiles; ++n)
                {
                    for (int a = 0; (tossed.shots & (1u << n)) && a < 3; ++a)
                        w.actors->shots[n].pos[a] += delta[a];
                }
                for (int n = 0; n < kMaxGibs; ++n)
                {
                    for (int a = 0; (tossed.gibs & (1u << n)) && a < 3; ++a)
                        w.actors->gibs[n].pos[a] += delta[a];
                }
                return true;
            };
            for (int n = 0; n < w.pushableCount && before.solid; ++n)
            {
                const int box = w.records[w.pushables[n]].brush;
                const MoverHull &other = w.movers[box];
                if (box == index || !other.solid || !w.brushStates[box].active)
                    continue;
                const fx gap = other.mins[2] - before.maxs[2];
                if (gap < -fxFromInt(1) || gap > fxFromInt(2))
                    continue;
                const bool over = other.maxs[0] > before.mins[0] + fxFromInt(1) &&
                                  other.mins[0] < before.maxs[0] - fxFromInt(1) &&
                                  other.maxs[1] > before.mins[1] + fxFromInt(1) &&
                                  other.mins[1] < before.maxs[1] - fxFromInt(1);
                // (One that only meets it at an edge stands on it if that is
                // the floor its own shape finds, as the game's ground entity:
                // hldemo3's crate on the rails that carry it.)
                const bool edge = !over && other.maxs[0] >= before.mins[0] && other.mins[0] <= before.maxs[0] &&
                                  other.maxs[1] >= before.mins[1] && other.mins[1] <= before.maxs[1];
                if (over || (edge && boxStandsOn(w, w.pushables[n], index)))
                    riding |= std::uint64_t(1) << n;
            }
            logicMoveBrushTo(w, index, pos);
            if (!w.movers[index].solid)
                return true;
            auto refuse = [&]()
            {
                logicMoveBrushTo(w, index, old);
                for (int a = 0; a < 3; ++a)
                    player.origin[a] = stood[a];
                return false;
            };
            if (rider)
                pushPlayer(w, player, index, delta);
            if (playerInsideBrush(w, player, index))
            {
                pushPlayer(w, player, index, delta);
                if (playerInsideBrush(w, player, index))
                {
                    if (by != nullptr)
                        *by = &player;
                    return refuse();
                }
            }
#if HLDS_WITH(DECAY)
            if (partnerCaught(w, index, delta))
            {
                if (by != nullptr)
                    *by = w.coop.value.partner;
                return refuse();
            }
#endif
            // The boxes: carried, pushed, or in the way. (Not when this is
            // itself a box being shoved by another: one deep is enough.)
            static int depth = 0;
            if (depth >= 2)
                return carry();
            ++depth;
            bool blocked = false;
            const MoverHull &mover = w.movers[index];
            for (int n = 0; n < w.pushableCount && !blocked; ++n)
            {
                const int box = w.records[w.pushables[n]].brush;
                const MoverHull &other = w.movers[box];
                if (box == index || !other.solid || !w.brushStates[box].active)
                    continue;
                // (In its way: within its outer box, and then truly within
                // IT -- a fence round a box, a lift with rails, has the box
                // inside its outer box and nowhere near its bars.)
                auto inside = [&]()
                {
                    const fx slack = fxFromInt(1);
                    return other.maxs[0] > mover.mins[0] + slack && other.mins[0] < mover.maxs[0] - slack &&
                           other.maxs[1] > mover.mins[1] + slack && other.mins[1] < mover.maxs[1] - slack &&
                           other.maxs[2] > mover.mins[2] + slack && other.mins[2] < mover.maxs[2] - slack &&
                           boxInMover(w, w.pushables[n], index);
                };
                if (riding & (std::uint64_t(1) << n))
                {
                    // (Up and down it follows its floor by itself.)
                    const fx along[3] = {delta[0], delta[1], 0};
                    if (along[0] != 0 || along[1] != 0)
                        boxShove(w, player, w.pushables[n], along);
                }
                else if (inside())
                {
                    boxShove(w, player, w.pushables[n], delta);
                    blocked = inside();
                }
            }
            --depth;
            return blocked ? refuse() : carry();
        }

        HL_HOT bool playerTouchesBox(const PlayerState &player, const fx *mins, const fx *maxs,
                                     fx slack)
        {
            for (int a = 0; a < 3; ++a)
            {
                const fx half = (a == 2 ? kPlayerHalfHeight[player.ducked ? 1 : 0]
                                        : kPlayerHalfWidth) +
                                slack;
                if (player.origin[a] + half < mins[a] || player.origin[a] - half > maxs[a])
                    return false;
            }
            return true;
        }

        /// Whether `middle`, the middle of a box the size of a standing (or
        /// `crouched`) player's, is inside trigger volume `record`'s brush's
        /// hull for that size, as the game's touch test has it
        /// (SV_TouchLinks); true for a volume that is a box, whose box test
        /// is all of it.
        [[gnu::noinline]] inline bool inVolumeBrush(const LogicWorld &w, const LogicRecord &record, const fx *middle,
                                                    bool crouched)
        {
            if (record.pad == 0 || w.models.value == nullptr || record.pad >= w.modelCount.value || w.world == nullptr)
                return true;
            const Model &model = w.models.value[record.pad];
            const Hull &like = crouched ? w.world->crouched : w.world->standing;
            const Hull shape{like.nodes, like.planes, like.planeTypes, crouched ? model.clipCrouched : model.clipStanding};
            return hullPointContents(shape, shape.root, middle) == kContentsSolid;
        }

        /// Whether the player is in a trigger volume: in its box, and -- for
        /// one that is not a box -- with their origin inside its brush's
        /// hull for their size.
        inline bool playerInVolume(const LogicWorld &w, const PlayerState &player, const LogicRecord &record)
        {
            const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]), fxFromInt(record.mins[2])};
            const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]), fxFromInt(record.maxs[2])};
            return playerTouchesBox(player, mins, maxs, 0) && inVolumeBrush(w, record, player.origin, player.ducked);
        }

        /// Whether box `box` (a Pushable record), where it is now, is in the
        /// bounds of volume `record`.
        inline bool boxInVolume(const LogicWorld &w, int box, const LogicRecord &record)
        {
            const LogicRecord &other = w.records[box];
            if (other.brush == kNoBrush || w.states[box].dead || !w.brushStates[other.brush].active)
                return false;
            const Brush &brush = w.brushes[other.brush];
            const BrushState &at = w.brushStates[other.brush];
            for (int k = 0; k < 3; ++k)
            {
                const fx lo = fxFromInt(brush.mins[k]) + at.pos[k] - brush.origin[k];
                const fx hi = fxFromInt(brush.maxs[k]) + at.pos[k] - brush.origin[k];
                if (lo > fxFromInt(record.maxs[k]) || hi < fxFromInt(record.mins[k]))
                    return false;
            }
            return true;
        }

        /// The ladders' models, in the order of their records (the order the
        /// ladders are made in, logicInit): MoveWorld::ladderModels. One the
        /// level has no such model of is a box.
        inline void ladderModelsOf(const LogicRecord *records, int recordCount, int modelCount, std::uint16_t *out)
        {
            int slot = 0;
            for (int i = 0; i < recordCount; ++i)
            {
                if (records[i].kind != static_cast<std::uint8_t>(LogicKind::Ladder))
                    continue;
                out[slot++] = records[i].pad < modelCount ? records[i].pad : std::uint16_t(0);
            }
        }

        /// Whether the player is in one of the volumes of the landmark
        /// `landmark` (its nameHash) -- or the map has none of them, and so
        /// the player is everywhere they could need to be.
        inline bool inTransition(const LogicWorld &w, const PlayerState &player, std::uint32_t landmark)
        {
            bool any = false;
            for (int i = 0; i < w.recordCount; ++i)
            {
                const LogicRecord &record = w.records[i];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::Transition) || record.extra[0] != landmark)
                    continue;
                const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]),
                                    fxFromInt(record.mins[2])};
                const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]),
                                    fxFromInt(record.maxs[2])};
                if (playerTouchesBox(player, mins, maxs, 0))
                    return true;
                any = true;
            }
            return !any;
        }
    } // namespace detail

    // ------------------------------------------------------------------ firing

    /// Whether walk `walk` has anything to do with a record, ever: by what
    /// the map says of it alone, never by how it is just now.
    inline bool recordWalked(RecordWalk walk, const LogicRecord &record, const SpriteRef *sprites, int spriteCount)
    {
        const auto kind = static_cast<LogicKind>(record.kind);
        const bool brush = record.brush != kNoBrush;
        switch (walk)
        {
        case kWalkTick:
            // (All but those that never have a timer, do not move and are
            // not touched.)
            return brush || (kind != LogicKind::Sprite && kind != LogicKind::Ambient && kind != LogicKind::Mark &&
                             kind != LogicKind::Light && kind != LogicKind::Target);
        case kWalkLights:
            return kind == LogicKind::Light && record.extra[0] >= 32 && record.extra[0] < kLightStyles;
        case kWalkShown:
            return brush && (kind == LogicKind::Button || kind == LogicKind::Static || kind == LogicKind::ButtonTarget ||
                             kind == LogicKind::HealthCharger || kind == LogicKind::SuitCharger ||
                             kind == LogicKind::Conveyor);
        case kWalkPushes:
            return kind == LogicKind::TriggerPush && !(record.flags & kLogicFireOnce);
        case kWalkHurts:
            return kind == LogicKind::TriggerHurt;
        case kWalkJumps:
            return kind == LogicKind::MonsterJump;
        case kWalkCrushes:
            return brush && record.damage != 0 &&
                   (kind == LogicKind::Door || kind == LogicKind::DoorRotating || kind == LogicKind::Train);
        case kWalkMakers:
            return kind == LogicKind::Maker || kind == LogicKind::HealthCharger || kind == LogicKind::SuitCharger ||
                   kind == LogicKind::Tank || kind == LogicKind::MortarField || kind == LogicKind::Repel;
        case kWalkEffects:
            // (A sprite known to be of one frame that does not go out by
            // itself, or whose frames stand still, is always the same.)
            if (kind == LogicKind::Sprite)
                return (record.extra[3] & 1) != 0 ||
                       (record.extra[1] != 0 &&
                        !(sprites != nullptr && record.extra[0] < static_cast<std::uint32_t>(spriteCount) &&
                          sprites[record.extra[0]].sourceFrames == 1));
            return kind == LogicKind::Beam || kind == LogicKind::WarpBall || kind == LogicKind::SpriteTrain ||
                   kind == LogicKind::Wire || kind == LogicKind::BlowerCannon || kind == LogicKind::XenReturn ||
                   kind == LogicKind::Mortar || kind == LogicKind::MortarWheel || kind == LogicKind::Spark ||
                   kind == LogicKind::EyeScanner || kind == LogicKind::MissionEnd ||
                   kind == LogicKind::ModelTrain || kind == LogicKind::MirroredLaser ||
                   kind == LogicKind::SlaveCollar || kind == LogicKind::EmitterTarget ||
                   kind == LogicKind::HitCounter || kind == LogicKind::Shooter;
        case kWalkDrawn:
            return kind == LogicKind::Sprite || kind == LogicKind::Beam || kind == LogicKind::SpriteTrain;
        case kWalkLoops:
            return (kind == LogicKind::Ambient && (record.flags & kLogicToggle)) || kind == LogicKind::TrackTrain ||
                   kind == LogicKind::Rotating;
        case kWalkBoxes:
            return brush && kind == LogicKind::Pushable;
        default:
            return true;
        }
    }

    /// The records a walk goes through: `for n < count`, `list[n]`.
    struct RecordList
    {
        const std::uint16_t *at;
        int count;
        int operator[](int n) const { return at != nullptr ? at[n] : n; }
    };
    inline RecordList recordsOf([[maybe_unused]] const LogicWorld &w, [[maybe_unused]] RecordWalk walk)
    {
#ifndef HLDS_CHILD
        const LogicWorld::NameIndex &n = w.byName.value;
        if (n.walks != nullptr)
            return {n.walks + n.walkFrom[walk], n.walkFrom[walk + 1] - n.walkFrom[walk]};
#endif
        return {nullptr, w.recordCount};
    }

#ifndef HLDS_CHILD
    /// How many places the lists of a map's records take (NameIndex::walks).
    inline int logicWalksRoom(const LogicRecord *records, int recordCount, const SpriteRef *sprites, int spriteCount)
    {
        int room = 0;
        for (int walk = 0; walk < kWalks; ++walk)
            for (int i = 0; i < recordCount; ++i)
                room += recordWalked(static_cast<RecordWalk>(walk), records[i], sprites, spriteCount);
        return room;
    }

    /// The lists filled (logicInit does it).
    inline void logicListWalks(LogicWorld &w)
    {
        LogicWorld::NameIndex &n = w.byName.value;
        if (n.walks == nullptr)
            return;
        // (More than an index of it can say: every record looked at.)
        if (w.recordCount > 0xFFFF || logicWalksRoom(w.records, w.recordCount, w.sprites, w.spriteCount) > 0xFFFF)
        {
            n.walks = nullptr;
            return;
        }
        int at = 0;
        for (int walk = 0; walk < kWalks; ++walk)
        {
            n.walkFrom[walk] = static_cast<std::uint16_t>(at);
            for (int i = 0; i < w.recordCount; ++i)
            {
                if (recordWalked(static_cast<RecordWalk>(walk), w.records[i], w.sprites, w.spriteCount))
                    n.walks[at++] = static_cast<std::uint16_t>(i);
            }
        }
        n.walkFrom[kWalks] = static_cast<std::uint16_t>(at);
    }
#endif

    /// In LogicWorld::NameIndex's `first`: a track corner has the name too.
    inline constexpr std::uint16_t kNamedCorner = 0x8000;

    /// LogicWorld::byName filled from the records and the corners, if it
    /// has its room. (Left empty -- every record looked at -- if the map has
    /// more records than it can count, or a name past its names.)
    inline void logicIndexNames(LogicWorld &w)
    {
        LogicWorld::NameIndex &n = w.byName.value;
        n.sourceCount = 0;
        if (n.first == nullptr || n.next == nullptr || n.sources == nullptr)
            return;
        bool fits = w.recordCount < static_cast<int>(kNamedCorner) && w.nameCount > 0;
        for (int i = 0; i < w.recordCount && fits; ++i)
            fits = w.records[i].name < w.nameCount;
        for (int c = 0; c < w.cornerCount && fits; ++c)
            fits = w.corners[c].name < w.nameCount;
        if (!fits)
        {
            n = LogicWorld::NameIndex();
            return;
        }
        for (int k = 0; k < w.nameCount; ++k)
            n.first[k] = 0;
        // (Backwards, each put in front: each name's records in their order.)
        for (int i = w.recordCount - 1; i >= 0; --i)
        {
            const std::uint16_t name = w.records[i].name;
            n.next[i] = name != 0 ? static_cast<std::uint16_t>(n.first[name] & ~kNamedCorner) : 0;
            if (name != 0)
                n.first[name] = static_cast<std::uint16_t>((n.first[name] & kNamedCorner) | (i + 1));
        }
        for (int c = 0; c < w.cornerCount; ++c)
        {
            if (w.corners[c].name != 0)
                n.first[w.corners[c].name] |= kNamedCorner;
        }
        for (int i = 0; i < w.recordCount; ++i)
        {
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::MultiSource))
                n.sources[n.sourceCount++] = static_cast<std::uint16_t>(i);
        }
    }

    /// The first record called `name` (not 0), or -1; and the one after
    /// `index` called what it is, or -1. In record order.
    inline int logicFirstNamed(const LogicWorld &w, std::uint16_t name)
    {
        const LogicWorld::NameIndex &n = w.byName.value;
        if (n.first != nullptr)
            return name < w.nameCount ? static_cast<int>(n.first[name] & ~kNamedCorner) - 1 : -1;
        for (int i = 0; i < w.recordCount; ++i)
        {
            if (w.records[i].name == name)
                return i;
        }
        return -1;
    }
    inline int logicNextNamed(const LogicWorld &w, int index)
    {
        const LogicWorld::NameIndex &n = w.byName.value;
        if (n.next != nullptr)
            return static_cast<int>(n.next[index]) - 1;
        const std::uint16_t name = w.records[index].name;
        for (int i = index + 1; i < w.recordCount; ++i)
        {
            if (w.records[i].name == name)
                return i;
        }
        return -1;
    }
    /// Whether a track corner may be called `name`.
    inline bool logicCornerNamed(const LogicWorld &w, std::uint16_t name)
    {
        const LogicWorld::NameIndex &n = w.byName.value;
        if (n.first == nullptr)
            return w.cornerState != nullptr;
        return w.cornerState != nullptr && name < w.nameCount && (n.first[name] & kNamedCorner) != 0;
    }

    /// LogicWorld::lockedOn: the setting off; nobody, though it may be; and
    /// what is added to an actor's number.
    inline constexpr std::int16_t kLockOff = 0, kLockNone = 1, kLockFirst = 2;

    inline void logicUse(LogicWorld &w, PlayerState &player, int index, int caller, int useType,
                         int depth = 0);
    namespace detail
    {
        inline void chargerUse(LogicWorld &w, PlayerState &player, int index); // (HlMonsters.hpp)
    }

    /// Use every live entity called `name`.
    /// (HlEffects.hpp: the env_ entities that are only seen and felt.)
    inline void effectUse(LogicWorld &w, PlayerState &player, int index, int useType);
    /// The camera looked through (LogicWorld::camera) turned on towards what
    /// it looks at, over `ms` (HlEffects.hpp).
    inline void cameraTurn(LogicWorld &w, const PlayerState &player, int ms);

    inline void logicFire(LogicWorld &w, PlayerState &player, std::uint16_t name, int caller,
                          int useType, int depth)
    {
        if (name == 0)
            return;
#if HLDS_WITH(DECAY)
        if (w.coop.value.guest)
            return; // (the host's to fire)
#endif
        if (depth > kMaxFireDepth)
        {
            HL_FIRE_TOO_DEEP();
            return;
        }
        HL_FIRE_NOTED(name, caller, depth);
        HL_DIAG(fire, name, caller);
        bool answered = false;
        for (int i = logicFirstNamed(w, name); i >= 0; i = logicNextNamed(w, i))
        {
            if (!w.states[i].dead)
            {
                answered = true;
                logicUse(w, player, i, caller, useType, depth + 1);
            }
        }
        // A track node by that name is switched: on or off, or, if it has a
        // branch, onto it or back (CPathTrack::Use). "On" is a node that is
        // open, or one that goes the usual way; ON and OFF only ever switch
        // it to that, the rest always switch it.
        for (int c = 0; logicCornerNamed(w, name) && c < w.cornerCount; ++c)
        {
            if (w.corners[c].name != name)
                continue;
            answered = true;
            const std::uint8_t bit = w.corners[c].alt != kNoCorner ? kNodeAlt : kNodeOff;
            const bool on = !(w.cornerState[c] & bit);
            if ((useType == kUseOn && on) || (useType == kUseOff && !on))
                continue;
            w.cornerState[c] ^= bit;
        }
        // A turret or a monster by that name is switched: it finds out when
        // it next thinks (HlMonsters.hpp, HlAi.hpp).
        for (int i = 0; w.actors != nullptr && i < w.actors->count; ++i)
        {
            ActorState &actor = w.actors->states[i];
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
            // (... and Opposing Force's nuclear bomb: HlMonsters.hpp.)
            const bool bomb = actor.kind == static_cast<std::uint8_t>(ActorKind::NuclearBomb);
#else
            constexpr bool bomb = false;
#endif
            if (actor.active && actor.name == name && (isTurret(actor.kind) || actorThinks(actor.kind) || bomb))
            {
                answered = true;
                actor.switched = static_cast<std::uint8_t>(1 + useType);
            }
        }
        // (Only what something still there answered to: a name whose
        // entities are gone is fired at nothing -- c5a1's loser_mm is,
        // once the offer is taken.)
        if (answered && w.achievements != nullptr && w.nameHashes != nullptr && name < w.nameCount &&
            w.achievements->watches(w.nameHashes[name]))
            w.achievements->push(AchEventType::Fired, w.nameHashes[name]);
    }

    inline void aiSquadLeave(ActorWorld &a, int index); // (HlAi.hpp)
    inline bool aiHeld(const ActorWorld &a, int index);  // (HlAi.hpp)

    /// Remove every entity called `name`: it stops working, and if it is a
    /// brush it is gone from the map.
    inline void logicKill(LogicWorld &w, std::uint16_t name)
    {
        if (name == 0)
            return;
        // (Someone, as well as something: the people and monsters a map
        // has done with are taken away like this.)
        for (int i = 0; w.actors != nullptr && i < w.actors->count; ++i)
        {
            ActorState &actor = w.actors->states[i];
            if (!actor.active || actor.name != name)
                continue;
            if (actor.script >= 0 && actor.script < w.recordCount)
                w.states[actor.script].dead = true;
            aiSquadLeave(*w.actors, i);
            actor.active = false;
            actorPlaceBox(*w.actors, i);
        }
        for (int i = logicFirstNamed(w, name); i >= 0; i = logicNextNamed(w, i))
        {
            w.states[i].dead = true;
            w.states[i].timer = -1;
            // A multi_manager taken away fires nothing more: what it has
            // still to fire goes with it (its think is gone -- but what is
            // due now goes off, as the think that removed it fires it).
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::MultiManager))
            {
                for (LogicEvent &event : w.events)
                {
                    if (event.active && event.caller == i && event.ms > 0)
                        event.active = false;
                }
            }
            if (w.records[i].brush != kNoBrush)
            {
                logicSetBrushActive(w, w.records[i].brush, false);
                if (w.actors != nullptr)
                    decalsOffBrush(*w.actors, w.records[i].brush);
            }
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::Ladder) &&
                w.ladders != nullptr)
            {
                // Its place in the ladder list is how many ladders come
                // before it.
                int slot = 0;
                for (int k = 0; k < i; ++k)
                    slot += w.records[k].kind == static_cast<std::uint8_t>(LogicKind::Ladder);
                w.ladders[slot].active = false;
            }
        }
    }

    namespace detail
    {
        /// Who is behind a use by `caller` (a record index, or -1): the
        /// game's activator. A multi_manager passes on the one that set it
        /// going; anything else is its own.
        inline int activatorOf(const LogicWorld &w, int caller)
        {
            if (caller < 0 || caller >= w.recordCount ||
                w.records[caller].kind != static_cast<std::uint8_t>(LogicKind::MultiManager))
                return caller;
            return static_cast<int>(w.states[caller].bits) - 1;
        }

        /// Has multi_manager `index` still something queued to fire?
        inline bool managerPending(const LogicWorld &w, int index)
        {
            for (const LogicEvent &event : w.events)
            {
                if (event.active && event.caller == index)
                    return true;
            }
            return false;
        }
    } // namespace detail

    inline void logicEnqueue(LogicWorld &w, std::uint16_t target, std::uint16_t killTarget,
                             int useType, int caller, std::int32_t ms)
    {
        for (LogicEvent &event : w.events)
        {
            if (event.active)
                continue;
            event.active = true;
            event.target = target;
            event.killTarget = killTarget;
            event.useType = static_cast<std::uint8_t>(useType);
            event.caller = static_cast<std::int16_t>(caller);
            event.ms = ms;
            return;
        }
        ++w.eventsDropped;
    }

    /// What an entity does when it "fires": remove its killtarget and use its
    /// target -- after its delay, if it has one.
    /// What record `index` fires: what a trigger_changetarget gave it, or
    /// the map's own.
    inline std::uint16_t logicTargetOf(const LogicWorld &w, int index)
    {
        const std::uint16_t changed = w.states[index].target;
        return changed != 0 ? changed : w.records[index].target;
    }

    /// How much of what lies about and goes on at once this console has room
    /// for -- a DSi twice as much, and keeps it longer (`dsi`) -- set as a map
    /// is made, and again over a state laid back (a save made on the other
    /// kind of console brings its own); what lies beyond is let go.
    inline void consoleLimits(ActorWorld &actors, LogicWorld &w, bool dsi)
    {
        actors.gibLimit = dsi ? kMaxGibs : kMaxGibs / 2;
        actors.shotLimit = dsi ? kShotsKept : kShotsKept / 2;
        actors.effectLimit = dsi ? kMaxEffects : kMaxEffects / 2;
        actors.decalLimit = dsi ? kMaxDecals : 32;
        actors.pieceLimit = dsi ? kMaxPieces : 24;
        // (... and keeps them longer: the small things half as long again,
        // the marks twice.)
        actors.lifePercent = dsi ? 150 : 100;
        actors.markLifePercent = dsi ? 200 : 100;
        w.marksLimit = dsi ? 32 : 16;
        for (int i = actors.gibLimit; i < kMaxGibs; ++i)
            actors.gibs[i].active = false;
        for (int i = actors.shotLimit; i < kMaxProjectiles; ++i)
            actors.shots[i].active = false;
        for (int i = actors.effectLimit; i < kMaxEffects; ++i)
            actors.effects[i].kind = 0;
        for (int i = actors.decalLimit; i < kMaxDecals; ++i)
            actors.decals[i].active = false;
        for (int i = actors.pieceLimit; i < kMaxPieces; ++i)
            actors.pieces[i].kind = 0;
    }

    /// What a DS without an Expansion Pak leaves out of the map
    /// (actorDsiOnly): not there, and never made. After actorsInit, and again
    /// after a state is laid back (one from a DSi or a Pak's DS has them).
    /// `hasRoom`: Global::hasRoom.
    inline void consoleActors(LogicWorld &w, bool hasRoom)
    {
        if (hasRoom || w.actors == nullptr || w.actors->records == nullptr)
            return;
        ActorWorld &a = *w.actors;
        for (int i = 0; i < a.recordCount && i < a.count; ++i)
        {
            if (!actorDsiOnly(a.records[i].kind))
                continue;
            a.states[i].active = false;
            actorPlaceBox(a, i);
        }
    }

    inline void logicUseTargets(LogicWorld &w, PlayerState &player, int index, int useType,
                                int depth)
    {
        const LogicRecord &record = w.records[index];
        if (record.delayMs != 0)
        {
            logicEnqueue(w, logicTargetOf(w, index), record.killTarget, useType, index,
                         static_cast<std::int32_t>(record.delayMs));
            return;
        }
        logicKill(w, record.killTarget);
        logicFire(w, player, logicTargetOf(w, index), index, useType, depth);
    }

    /// Whether the player is held where they stand (the game's FL_FROZEN):
    /// none of what they do is taken meanwhile -- the game runs none of
    /// their commands, so they neither move, use nor fire, and their
    /// weapon's times stand still. They do look round: the game's view is
    /// the player's own, and asks no server.
    [[gnu::noinline]] inline bool logicFrozen(const LogicWorld &w)
    {
        return w.globals != nullptr && w.globals->get(kGlobalPlayerFrozen) == kGlobalOn;
    }

    /// The player held or let go (the game's EnableControl): by a camera
    /// that takes the controls, as it begins and ends, and by a
    /// trigger_playerfreeze.
    [[gnu::noinline]] inline void logicSetFrozen(LogicWorld &w, bool frozen)
    {
        if (w.globals != nullptr)
            w.globals->set(kGlobalPlayerFrozen, frozen ? kGlobalOn : kGlobalOff);
    }

    inline bool logicMasterAllows(const LogicWorld &w, int index)
    {
        const int master = w.states[index].master;
        if (master < 0)
            return true;
        const std::uint32_t all = w.records[master].auxCount >= 32
                                      ? 0xFFFFFFFFu
                                      : ((1u << w.records[master].auxCount) - 1u);
        // (Or all on at some time this tick, if no longer: see the
        // multisource's latch in logicUse.)
        return (w.states[master].bits == all || w.states[master].hurt != 0) &&
               logicGlobalAllows(w, w.records[master]);
    }

    // ------------------------------------------------------------------ movers

    /// What takes its time over moving, and is heard for as long as it does:
    /// its move sound goes round (if it is one that does) until it stops.
    inline bool moverLoops(LogicKind kind)
    {
        return kind == LogicKind::Door || kind == LogicKind::DoorRotating || kind == LogicKind::Train ||
               kind == LogicKind::PlatRot || kind == LogicKind::MomentaryDoor;
    }

    /// Whether such a mover is moving, and so is still to be heard: what the
    /// sound looks at, in case its stop was never heard. A train going
    /// straight through a corner is at it for a tick (a wait of 0): it goes
    /// on, and nothing will start its sound again.
    inline bool moverSounding(const LogicRecord &record, const LogicState &state)
    {
        if (state.dead)
            return false;
        if (record.kind == static_cast<std::uint8_t>(LogicKind::MomentaryDoor))
            return state.running;
        const bool moving = state.move == MoveState::GoingUp || state.move == MoveState::GoingDown;
        if (record.kind == static_cast<std::uint8_t>(LogicKind::Train))
            return state.running && (moving || state.timer == 0);
        return moving;
    }

    namespace detail
    {
        /// The sound of record `index` -- its moving or its stopping -- is
        /// heard from the middle of its brush (or from where it is, for
        /// something with none).
        inline void recordSound(LogicWorld &w, int index, bool stopping)
        {
            if (w.heard == nullptr || w.sounds == nullptr)
                return;
            const LogicRecord &record = w.records[index];
            // What takes its time over moving is heard for as long as it
            // does (if its sound is one that goes round), and no longer.
            const bool travels = moverLoops(static_cast<LogicKind>(record.kind));
            if (stopping && travels)
                w.heard->add(kNoSound, nullptr, 0, 0, kSoundLoopOff, 100, static_cast<std::uint16_t>(index));
            const std::uint16_t sound = stopping ? w.sounds[index].stop : w.sounds[index].move;
            if (sound == kNoSound)
                return;
            fx at[3] = {record.move[0], record.move[1], record.move[2]};
            if (record.brush != kNoBrush)
            {
                const MoverHull &hull = w.movers[record.brush];
                for (int a = 0; a < 3; ++a)
                    at[a] = (hull.mins[a] + hull.maxs[a]) / 2;
            }
            if (!stopping && travels)
            {
                w.heard->add(sound, at, moverVolume(record), kRadiusLarge, kSoundLoopOn, 100,
                             static_cast<std::uint16_t>(index));
                return;
            }
            w.heard->add(sound, at, moverVolume(record), kRadiusLarge);
        }

        /// A map's mark (LogicKind::Mark), on whatever is within a hand's
        /// breadth of where it was put. Put again where it already is, it
        /// simply stays (HlActors.hpp, decalAdd).
        inline void markPlace(LogicWorld &w, const LogicRecord &record)
        {
            if (w.actors == nullptr || w.world == nullptr)
                return;
            // (A sign whose wall the converter found: towards that wall
            // first, so that one near a corner is on the floor it was put
            // on and not the wall beside it. Then every way, as before.)
            // Still on its wall from an earlier look -- in the store yet,
            // and still this mark: its time begun again, and not looked for
            // again (up to seven traces each, every half second).
            ActorWorld &a = *w.actors;
            const int index = static_cast<int>(&record - w.records);
            const auto picture = static_cast<std::uint8_t>(record.extra[0]);
            const int limit = a.decalLimit < 1 ? 1 : (a.decalLimit > kMaxDecals ? kMaxDecals : a.decalLimit);
            for (int i = 0; i < limit; ++i)
            {
                Decal &decal = a.decals[i];
                if (a.decalRecord[i] != index + 1 || !decal.active || !(decal.turn & kDecalTheMaps) ||
                    decal.picture != picture)
                    continue;
                // (On a brush entity: kept from where it is, and going with
                // it -- there for as long as the brush is, unseen while it
                // is hidden; gone with it when it is broken or taken away,
                // decalsOffBrush.)
                if (decal.brush >= 0)
                {
                    decal.leftMs = decalLife(picture) / 100 * a.markLifePercent;
                    return;
                }
                bool near = true;
                for (int k = 0; k < 3; ++k)
                {
                    const fx gap = decal.at[k] - record.move[k];
                    near = near && gap <= fxFromInt(8) && gap >= -fxFromInt(8);
                }
                if (!near)
                    continue;
                decal.leftMs = decalLife(picture) / 100 * a.markLifePercent;
                return;
            }
            // (Which of the store's it is, once it is put there.)
            auto placed = [&](const Decal &decal) {
                const int slot = static_cast<int>(&decal - a.decals);
                if (slot >= 0 && slot < kMaxDecals)
                    a.decalRecord[slot] = static_cast<std::int16_t>(index + 1);
            };
            // Into the store: a sign as one of the map's sprites, as large as
            // its picture (a texel a unit), its colour its own, lying as the
            // wall's texture lies (`turn`); a mark in the colour of its kind.
            auto put = [&](const fx *at, const fx *normal, int brush, std::uint8_t turn) {
                if (picture == kDecalSign)
                {
                    const std::uint32_t sprite = record.extra[2];
                    if (w.level == nullptr || sprite >= w.level->spriteCount)
                        return;
                    const SpriteRef &ref = w.level->sprites[sprite];
                    const int half = (ref.worldWidth > ref.worldHeight ? ref.worldWidth : ref.worldHeight) / 2;
                    Decal &decal =
                        decalAdd(*w.actors, picture, at, normal, half, static_cast<std::uint16_t>(sprite), brush, true);
                    decal.turn = static_cast<std::uint8_t>(kDecalTheMaps | turn);
                    placed(decal);
                    return;
                }
                const int family = decalFamily(picture);
                placed(decalAdd(*w.actors, picture, at, normal, static_cast<int>(record.extra[1]),
                                family == 8 ? kMarkAlien
                                            : (family == 5 ? kMarkBlood
                                                           : (family == 10 ? kMarkSoot
                                                                           : (family == 30 ? kMarkWall : kMarkShot))),
                                brush, true));
            };
            const std::uint8_t cookedTurn =
                static_cast<std::uint8_t>((record.extra[3] >> 1) & (kSignTurnMask | kSignMirror));
            // Laid by the converter, as the game lays it (format 86): where,
            // on what and which way are known, and nothing is looked for.
            if (record.extra[3] & kMarkCooked)
            {
                if (record.extra[3] & kMarkNowhere)
                    return;
                const int brush = static_cast<int>(record.extra[3] >> kMarkBrushShift) - 1;
                const fx normal[3] = {record.mins[0] >> 2, record.mins[1] >> 2, record.mins[2] >> 2};
                fx at[3] = {record.move[0], record.move[1], record.move[2]};
                if (brush >= 0)
                {
                    // On a brush: kept from where the brush began (its
                    // record's origin), wherever it is now -- the way it is
                    // drawn from where it is.
                    // (Not while it is not there: broken or taken away, it
                    // never is again; switched off, it is put back with it.)
                    if (w.world->brushes == nullptr || brush >= w.world->moverCount ||
                        (w.world->brushes[brush].flags & kBrushHasPivot) ||
                        (w.brushStates != nullptr && !w.brushStates[brush].active))
                        return;
                    for (int k = 0; k < 3; ++k)
                        at[k] -= w.world->brushes[brush].origin[k];
                }
                put(at, normal, brush, cookedTurn);
                return;
            }
            const bool known = (record.extra[3] & 1u) != 0;
            static constexpr std::int8_t kWays[7][3] = {{0, 0, 0},  {1, 0, 0},  {-1, 0, 0}, {0, 1, 0},
                                                        {0, -1, 0}, {0, 0, 1},  {0, 0, -1}};
            for (int k = known ? 0 : 1; k < 7; ++k)
            {
                const auto &way = kWays[k];
                // (Way 0: against the wall's normal, Q14 -> six units.)
                const fx step[3] = {k == 0 ? -record.mins[0] * 6 >> 2 : fxFromInt(way[0] * 6),
                                    k == 0 ? -record.mins[1] * 6 >> 2 : fxFromInt(way[1] * 6),
                                    k == 0 ? -record.mins[2] * 6 >> 2 : fxFromInt(way[2] * 6)};
                const fx from[3] = {record.move[0] - step[0], record.move[1] - step[1], record.move[2] - step[2]};
                const fx to[3] = {record.move[0] + step[0], record.move[1] + step[1], record.move[2] + step[2]};
                fx at[3], normal[3];
                int on = -1;
                // (Where a round would put it: not on the air a hand's
                // breadth in front of a crate, and not on the sky.)
                if (!traceShotWall(*w.world, from, to, at, normal, &on, true, true))
                    continue;
                // On a brush entity, it is that brush's: kept from where it
                // is, going with it, and gone when it is broken. (None on
                // one that turns.)
                const bool onBrush = on >= 0 && w.world->brushes != nullptr && w.world->movers != nullptr &&
                                     on < w.world->moverCount;
                if (onBrush && !markLocal(*w.world, on, at, at))
                    continue;
                // (A sign lies as its wall's texture does on the wall the
                // converter found, and upright on any other.)
                put(at, normal, onBrush ? on : -1, k == 0 ? cookedTurn : 0);
                return;
            }
        }

        /// The marks that were on the map from the start, where the player
        /// is: the nearest (`marksLimit` of them, within `kMarkSight` units) are
        /// kept on the walls, out of the same store as the marks shots
        /// leave; the rest wait until the player comes near. A map may have
        /// a hundred and more, and the hardware has polygons for a handful.
        inline constexpr int kMarksNear = 32;  ///< the most (a DS keeps half: LogicWorld::marksLimit)
        /// Signs past `marksLimit`, on a DS: one letter each, a word must
        /// not lose some (the Hazard Course's two panes say twenty).
        inline constexpr int kSignsMore = 8;
        inline constexpr int kMarkSight = 640;
        inline void marksNear(LogicWorld &w, const PlayerState &player)
        {
            int near[kMarksNear];
            fx nearD[kMarksNear];
            int count = 0;
            const int limit = w.marksLimit < 1 ? 1 : (w.marksLimit > kMarksNear ? kMarksNear : w.marksLimit);
            const int most = limit + kSignsMore > kMarksNear ? kMarksNear : limit + kSignsMore;
            for (int i = 0; i < w.recordCount; ++i)
            {
                const LogicRecord &record = w.records[i];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::Mark) || !(record.flags & kLogicStartOpen) ||
                    w.states[i].dead)
                    continue;
                const fx d[3] = {record.move[0] - player.origin[0], record.move[1] - player.origin[1],
                                 record.move[2] - player.origin[2]};
                const fx distance = fxLength(d);
                if (distance > fxFromInt(kMarkSight))
                    continue;
                int at = count < most ? count : most - 1;
                if (count >= most && distance >= nearD[at])
                    continue;
                while (at > 0 && nearD[at - 1] > distance)
                {
                    near[at] = near[at - 1];
                    nearD[at] = nearD[at - 1];
                    --at;
                }
                near[at] = i;
                nearD[at] = distance;
                if (count < most)
                    ++count;
            }
            for (int n = 0; n < count; ++n)
            {
                if (n < limit || w.records[near[n]].extra[0] == kDecalSign)
                    markPlace(w, w.records[near[n]]);
            }
        }

        /// The ways between the path nodes, as they are now: a link that
        /// passes through a door is open, or shut (and opens for whoever
        /// opens doors), or no way at all (locked; or something that has to
        /// be broken and has not been). And the doors those who walk have
        /// asked for are opened.
        inline void doorActivate(LogicWorld &w, const PlayerState &player, int index);
        inline void touchDoor(LogicWorld &w, PlayerState &player, int index);
        inline void linksTick(LogicWorld &w, const PlayerState &player)
        {
            if (w.actors == nullptr)
                return;
            ActorWorld &a = *w.actors;
            // Which record has each brush (few hundred of each at most).
            constexpr int kBrushes = 1024;
            std::int16_t recordOf[kBrushes];
            const int brushes = w.brushCount < kBrushes ? w.brushCount : kBrushes;
            for (int b = 0; b < brushes; ++b)
                recordOf[b] = -1;
            for (int i = 0; i < w.recordCount; ++i)
            {
                if (w.records[i].brush < brushes && recordOf[w.records[i].brush] < 0)
                    recordOf[w.records[i].brush] = static_cast<std::int16_t>(i);
            }
            // The doors the walkers have come up to on their ways (the game's
            // OpenDoorAndWait): each opened, and the others of its name and
            // class with it -- not one the monsters may not open, which they
            // find shut. (One held shut by its master: doorActivate says so.)
            for (int n = 0; n < a.doorsWanted; ++n)
            {
                const int brush = a.doorWanted[n];
                const int index = brush < brushes ? recordOf[brush] : -1;
                if (index < 0 || w.states[index].dead)
                    continue;
                const LogicRecord &wanted = w.records[index];
                const auto kind = static_cast<LogicKind>(wanted.kind);
                if ((kind != LogicKind::Door && kind != LogicKind::DoorRotating) ||
                    (wanted.flags & kLogicNoMonsters))
                    continue;
                if (w.states[index].move == MoveState::AtBottom)
                    doorActivate(w, player, index);
                if (wanted.name == 0)
                    continue;
                for (int i = logicFirstNamed(w, wanted.name); i >= 0; i = logicNextNamed(w, i))
                {
                    if (i != index && w.records[i].kind == wanted.kind &&
                        !w.states[i].dead && w.states[i].move == MoveState::AtBottom)
                        doorActivate(w, player, i);
                }
            }
            a.doorsWanted = 0;
            if (a.linkShut == nullptr || a.links == nullptr)
                return;
            for (int l = 0; l < a.linkCount; ++l)
            {
                const int brush = a.links[l].brush;
                std::uint8_t shut = kLinkOpen;
                const int index = brush < brushes ? recordOf[brush] : -1;
                if (brush != kNoBrush && index >= 0 && !w.states[index].dead)
                {
                    const LogicRecord &record = w.records[index];
                    const auto kind = static_cast<LogicKind>(record.kind);
                    if (kind == LogicKind::Door || kind == LogicKind::DoorRotating)
                    {
                        const MoveState move = w.states[index].move;
                        // (A shut door is a way for those who open doors, as
                        // in the game's routing tables -- one that waits for
                        // a button too, which a monster opens when it comes
                        // to it, and one the monsters may not open, which it
                        // then finds shut. Not one held shut by a master.)
                        if (move == MoveState::AtTop || move == MoveState::GoingUp)
                            shut = kLinkOpen;
                        else if (logicMasterAllows(w, index))
                            shut = kLinkDoor;
                        else
                            shut = kLinkNoWay;
                    }
                    else if (kind == LogicKind::Breakable)
                    {
                        // Something to be broken: a way, as the game's tables
                        // have it -- whoever takes it comes up against it.
                        shut = kLinkOpen;
                    }
                    else
                    {
                        // A wall that is there for now (or a box to push:
                        // never a way of the game's).
                        shut = (w.movers != nullptr && w.movers[brush].solid) ? kLinkNoWay : kLinkOpen;
                    }
                }
                a.linkShut[l] = shut;
            }
        }

        /// A door's or a button's locked (or unlocked: `unlocked`) sound and
        /// line, from the middle of it, as the game's PlayLockSounds: each
        /// only once its own wait is over (a door's sound every 3 s at most,
        /// a button's every half second, a line every 6 s); the line at 0.85
        /// of full, and the sound at a quarter when the line comes with it
        /// this time (so the line is heard), full when alone. The lines of
        /// its group in turn, the last one twice, then none; one of the
        /// other kind starts this kind over (its "said all" stays).
        inline void lockSay(LogicWorld &w, int index, std::uint16_t sound, std::uint16_t line, bool unlocked)
        {
            // (Its own, or the one to let go: a free one, else whichever
            // keeps no place in its lines, else whichever ends first.)
            LogicWorld::LockWait *wait = nullptr, *spare = nullptr;
            auto keep = [](const LogicWorld::LockWait &one) -> std::int64_t
            {
                if (one.record == 0)
                    return -1;
                const std::int32_t left = one.soundMs > one.lineMs ? one.soundMs : one.lineMs;
                const bool placed = (one.lockedNext | one.unlockedNext | one.saidAll) != 0;
                return (placed ? std::int64_t(1) << 32 : 0) + left;
            };
            for (LogicWorld::LockWait &one : w.lockSaid.waits)
            {
                if (one.record == index + 1)
                {
                    wait = &one;
                    break;
                }
                if (spare == nullptr || keep(one) < keep(*spare))
                    spare = &one;
            }
            if (wait == nullptr)
            {
                wait = spare;
                *wait = LogicWorld::LockWait();
                wait->record = static_cast<std::uint16_t>(index + 1);
            }
            const std::uint8_t all = unlocked ? 2 : 1;
            const bool playSound = sound != kNoSound && wait->soundMs <= 0;
            const bool playLine = line != kNoSound && !(wait->saidAll & all) && wait->lineMs <= 0;
            if (!playSound && !playLine)
                return;
            const LogicRecord &record = w.records[index];
            fx at[3] = {record.move[0], record.move[1], record.move[2]};
            if (record.brush != kNoBrush)
            {
                const MoverHull &hull = w.movers[record.brush];
                for (int a = 0; a < 3; ++a)
                    at[a] = (hull.mins[a] + hull.maxs[a]) / 2;
            }
            if (playSound)
            {
                w.heard->add(sound, at, playLine ? 32 : 127, kRadiusLarge);
                wait->soundMs = record.kind == static_cast<std::uint8_t>(LogicKind::Button) ? 500 : 3000;
            }
            if (playLine)
            {
                // (The group's lines follow its first: SentenceRecord::kin.)
                const int count = 1 + (w.level != nullptr && line < w.level->sentenceCount
                                           ? w.level->sentences[line].kin
                                           : 0);
                std::uint8_t &next = unlocked ? wait->unlockedNext : wait->lockedNext;
                const int pick = next < count ? next : count - 1;
                if (pick + 1 == next)
                    wait->saidAll |= all;
                next = static_cast<std::uint8_t>(pick + 1);
                (unlocked ? wait->lockedNext : wait->unlockedNext) = 0;
                w.heard->add(static_cast<std::uint16_t>(line + pick), at, 108, kRadiusLarge, kSoundSentence);
                wait->lineMs = 6000;
            }
        }

        /// What a door or a button that will not work for the player says
        /// for itself: its locked sound and its line, each as often as its
        /// wait lets it however often it is tried.
        inline void lockedSound(LogicWorld &w, int index)
        {
            if (w.heard == nullptr || w.sounds == nullptr)
                return;
            const LogicSound &sound = w.sounds[index];
            if (sound.locked == kNoSound && sound.lockedLine == kNoSound)
                return;
            lockSay(w, index, sound.locked, sound.lockedLine, false);
        }

        /// A door opens, or a button is pressed, whoever it is for: its
        /// unlocked sound and line, as the game's play them each time. (Its
        /// wait is the locked sound's too: walked into just after a trigger
        /// opened it, a door says nothing.)
        inline void unlockedSound(LogicWorld &w, int index)
        {
            if (w.heard == nullptr || w.sounds == nullptr)
                return;
            const LogicSound &sound = w.sounds[index];
            lockSay(w, index, sound.unlocked, sound.unlockedLine, true);
        }

        inline void moverStart(LogicWorld &w, int index, MoveState direction)
        {
            // A door sounds whichever way it goes; a button when it is
            // pressed, not when it comes back.
            if (w.records[index].kind != static_cast<std::uint8_t>(LogicKind::Button) ||
                direction == MoveState::GoingUp)
                recordSound(w, index, false);
            w.states[index].move = direction;
            w.states[index].timer = -1;
        }

        /// A door or button has arrived at one end of its travel.
        inline void moverArrived(LogicWorld &w, PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            const bool top = state.move == MoveState::GoingUp;
            state.move = top ? MoveState::AtTop : MoveState::AtBottom;
            recordSound(w, index, true);

            if (record.kind == static_cast<std::uint8_t>(LogicKind::Door) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::DoorRotating))
            {
                // A door fires its target at BOTH ends, and its second target
                // at the end where it is shut.
                if (top)
                {
                    if (!(record.flags & kLogicToggle) && record.waitMs >= 0)
                        state.timer = record.waitMs; // then it goes back by itself
                    if (record.flags & kLogicStartOpen)
                        logicFire(w, player, record.netName, index, kUseToggle, 0);
                }
                else if (!(record.flags & kLogicStartOpen))
                {
                    logicFire(w, player, record.netName, index, kUseToggle, 0);
                }
                logicUseTargets(w, player, index, kUseToggle, 0);
                return;
            }

            // A button.
            if (top)
            {
                // Pushed in: it fires, and pops back out after its wait unless
                // it is a toggle or is made to stay in (wait -1).
                if (!(record.flags & kLogicToggle) && record.waitMs >= 0)
                    state.timer = record.waitMs;
                logicUseTargets(w, player, index, kUseToggle, 0);
                return;
            }
            // Back out. A toggle fires again; and any multisource it feeds is
            // used once more, which turns this button's input back off.
            if (record.flags & kLogicToggle)
                logicUseTargets(w, player, index, kUseToggle, 0);
            if (record.target != 0)
            {
                for (int i = logicFirstNamed(w, record.target); i >= 0; i = logicNextNamed(w, i))
                {
                    if (!w.states[i].dead &&
                        w.records[i].kind == static_cast<std::uint8_t>(LogicKind::MultiSource))
                        logicUse(w, player, i, index, kUseToggle, 1);
                }
            }
        }

        /// What a brush on hinges is turned by at rest, before its hinge
        /// turns it (the game's CRotDoor opens FROM its angles): extra[1..3],
        /// pitch, yaw and roll. (0 from a converter before it was kept.)
        inline void hingeRest(const LogicRecord &record, std::uint16_t *angles)
        {
            for (int a = 0; a < 3; ++a)
                angles[a] = static_cast<std::uint16_t>(record.extra[1 + a]);
        }

        inline void moverTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (state.move != MoveState::GoingUp && state.move != MoveState::GoingDown)
                return;
            const bool up = state.move == MoveState::GoingUp;

            // (A door on hinges; or a button that turns: a valve's wheel.)
            const bool rotating =
                record.kind == static_cast<std::uint8_t>(LogicKind::DoorRotating) ||
                (record.kind == static_cast<std::uint8_t>(LogicKind::Button) && (record.flags & kLogicTurns));
            // How much of the travel this much time covers, in Q30. For a
            // rotating door the travel is an angle and the speed an angular
            // one, in the same unit, so the same division serves.
            const fx distance = rotating ? (state.travel[0] < 0 ? -state.travel[0] : state.travel[0])
                                         : fxLength(state.travel);
            std::int32_t step = kFractionOne;
            if (distance > 0 && record.speed > 0)
            {
                const std::int64_t travelMs =
                    (static_cast<std::int64_t>(distance) * 1000) / record.speed;
                if (travelMs > ms)
                    step = static_cast<std::int32_t>(
                        (static_cast<std::int64_t>(ms) << kFractionShift) / travelMs);
            }
            std::int32_t phase = up ? state.phase + step : state.phase - step;
            if (phase > kFractionOne || phase < state.phase - step - 1)
                phase = kFractionOne; // past the end (and guards the add's overflow)
            if (phase < 0)
                phase = 0;

            if (record.brush != kNoBrush && rotating)
            {
                // Turned, not moved.
                const int axis = static_cast<int>(record.extra[0] % 3);
                std::uint16_t angles[3];
                hingeRest(record, angles);
                const std::uint16_t before = w.brushStates[record.brush].angles[axis];
                // From the angle it rests at (state.bits), by its travel.
                angles[axis] = static_cast<std::uint16_t>(
                    angles[axis] + state.bits +
                    static_cast<std::uint32_t>(
                        (static_cast<std::int64_t>(state.travel[0]) * phase) >> kFractionShift));
                std::uint16_t was[3] = {angles[0], angles[1], angles[2]};
                was[axis] = before;
                // Whoever stands on it turns with it, and whoever it turns
                // into is shoved round with it (SV_PushRotate): c1a4f's
                // bucket swings the player across its shaft; c1a4j's pipe,
                // turning down about its length, takes the player in it down
                // to the table (issue #16). About the upright, on a hinge
                // not itself tipped, their view turns too.
                const bool rider =
                    player.onGround && player.groundMover == static_cast<std::int16_t>(record.brush);
                const bool upright = rider && axis == kYaw && angles[0] == 0 && angles[2] == 0;
                const auto turn = static_cast<std::int16_t>(angles[axis] - before);
                const fx stood[3] = {player.origin[0], player.origin[1], player.origin[2]};
                const bool stuckBefore = rider && playerStuckBesides(w, player, record.brush);
                if (upright)
                    turnRider(w, player, state.base, turn);
                else if (rider)
                {
                    fx delta[3];
                    arcDelta(was, angles, state.base, player.origin, delta);
                    pushPlayer(w, player, record.brush, delta);
                }
                logicPlaceBrushTurned(w, record.brush, state.base, angles);
                if (!rider && playerInsideBrush(w, player, record.brush))
                {
                    fx delta[3];
                    arcDelta(was, angles, state.base, player.origin, delta);
                    pushPlayer(w, player, record.brush, delta);
                }
                PlayerState *caught = playerInsideBrush(w, player, record.brush) ||
                                              (rider && !stuckBefore && playerStuckBesides(w, player, record.brush))
                                          ? &player
                                          : nullptr;
#if HLDS_WITH(DECAY)
                if (caught == nullptr && w.coop.value.partner != nullptr && playerInsideBrush(w, *w.coop.value.partner, record.brush))
                {
                    fx delta[3];
                    arcDelta(was, angles, state.base, w.coop.value.partner->origin, delta);
                    if (partnerCaught(w, record.brush, delta))
                        caught = w.coop.value.partner;
                }
#endif
                if (caught != nullptr)
                {
                    for (int a = 0; a < 3; ++a)
                        player.origin[a] = stood[a];
                    if (upright)
                        w.viewTurn -= turn;
                    angles[axis] = before;
                    logicPlaceBrushTurned(w, record.brush, state.base, angles);
                    crushPlayer(w, *caught, index, ms);
                    if (record.waitMs >= 0)
                        state.move = up ? MoveState::GoingDown : MoveState::GoingUp;
                    return;
                }
            }
            else if (record.brush != kNoBrush)
            {
                fx pos[3];
                for (int a = 0; a < 3; ++a)
                {
                    pos[a] = state.base[a] +
                             static_cast<fx>((static_cast<std::int64_t>(state.travel[a]) * phase) >>
                                             kFractionShift);
                }
                PlayerState *by = nullptr;
                if (!moveBrush(w, player, record.brush, pos, &by))
                {
                    // Something is in the way: the player is hurt by it, if
                    // it hurts. A door that returns by itself turns round;
                    // one that waits for ever just keeps trying.
                    if (by != nullptr)
                        crushPlayer(w, *by, index, ms);
                    if (record.kind == static_cast<std::uint8_t>(LogicKind::Door) &&
                        record.waitMs >= 0)
                        state.move = up ? MoveState::GoingDown : MoveState::GoingUp;
                    return;
                }
            }
            state.phase = phase;
            if (phase == (up ? kFractionOne : 0))
                moverArrived(w, player, index);
        }

        /// The player has walked into a door (or a button) that opens by a
        /// touch: one held shut by its master says it is locked, as the
        /// game's DoorTouch does; otherwise it is used.
        inline void touchDoor(LogicWorld &w, PlayerState &player, int index)
        {
            const auto kind = static_cast<LogicKind>(w.records[index].kind);
            if ((kind == LogicKind::Door || kind == LogicKind::DoorRotating) && !logicMasterAllows(w, index))
            {
                lockedSound(w, index);
                return;
            }
            logicUse(w, player, index, -1, kUseToggle);
        }

        inline void doorActivate(LogicWorld &w, const PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            // (Held shut by its master, it says nothing: only the player
            // walking into it hears that it is locked -- touchDoor. A trigger
            // that fires it too soon, a monster that wants it, are not told.)
            if (!logicMasterAllows(w, index))
                return;
            if (record.kind == static_cast<std::uint8_t>(LogicKind::DoorRotating) &&
                state.move == MoveState::AtBottom && record.extra[0] % 3 == kYaw &&
                !(record.flags & (kLogicOneWay | kLogicStartOpen)) && record.brush != kNoBrush)
            {
                // It opens AWAY from the player: which way that is depends on
                // which side of the hinge they are and which way they face.
                // The game's test: the turn from "hinge to player" to "hinge to
                // a point just ahead of the player". Only a door on an upright
                // hinge (the game's own rule): a lever that tips or rolls
                // always goes the way the map says. And the way the map says
                // is what is turned round (its sign kept: a negative distance,
                // "reverse direction").
                const fx *pivot = w.brushStates[record.brush].pos;
                const std::int64_t vx = player.origin[0] - pivot[0];
                const std::int64_t vy = player.origin[1] - pivot[1];
                const std::int64_t nx = vx + player.facingXY[0] * 10;
                const std::int64_t ny = vy + player.facingXY[1] * 10;
                const bool flip = (vx * ny - vy * nx) < 0;
                state.travel[0] = flip ? -record.move[0] : record.move[0];
            }
            if ((record.flags & kLogicToggle) && state.move == MoveState::AtTop)
                moverStart(w, index, MoveState::GoingDown);
            else
            {
                // (Opening, not a toggle's closing: the game's says so then.)
                unlockedSound(w, index);
                moverStart(w, index, MoveState::GoingUp);
            }
        }
    } // namespace detail

    // ------------------------------------------------------------------ trains

    namespace detail
    {
        /// A train's state.bits is the corner it is at, or last left; with
        /// this bit, the corner it is HEADING to (a train that came from the
        /// map before, on its way to a corner no corner of this map leads to).
        inline constexpr std::uint32_t kTrainHeading = 0x10000;
        /// ... and with this one, it is going straight through the corner it
        /// is at (a wait of 0): its sound goes on, and is not started again.
        /// Anything else it sets off from is a stop, and it is heard setting off.
        inline constexpr std::uint32_t kTrainPassing = 0x20000;

        /// Where a train's brush has to be for its middle to be on a corner.
        inline void trainPosAt(const LogicWorld &w, int index, std::uint16_t corner, fx *out)
        {
            const LogicRecord &record = w.records[index];
            for (int a = 0; a < 3; ++a)
            {
                // The brush is placed by its origin, and its middle is `move`
                // away from the origin it was built at.
                out[a] = w.corners[corner].pos[a] - record.move[a] +
                         w.brushes[record.brush].origin[a];
            }
        }

        inline void trainArrived(LogicWorld &w, PlayerState &player, int index, std::uint16_t corner);

        /// The corner a train goes on to from `corner`: its branch, if a
        /// trigger_changetarget has switched it there, else its next.
        inline std::uint16_t cornerNext(const LogicWorld &w, std::uint16_t corner)
        {
            const PathCorner &here = w.corners[corner];
            return here.alt != kNoCorner && w.cornerState != nullptr && (w.cornerState[corner] & kNodeAlt)
                       ? here.alt
                       : here.next;
        }

        /// Set off for the corner after the one the train is at.
        inline void trainNext(LogicWorld &w, PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            const bool passing = (state.bits & kTrainPassing) != 0;
            state.bits &= ~kTrainPassing;
            const auto at = static_cast<std::uint16_t>(state.bits);
            if (record.brush == kNoBrush || at == kNoCorner)
                return;
            if (state.bits & kTrainHeading)
            {
                // On its way to `at` itself (stopped on the way, and set
                // off again): on to it, from where it is.
                fx target[3];
                trainPosAt(w, index, at, target);
                for (int a = 0; a < 3; ++a)
                {
                    state.base[a] = w.brushStates[record.brush].pos[a];
                    state.travel[a] = target[a] - state.base[a];
                }
                state.phase = 0;
                state.move = MoveState::GoingUp;
                state.timer = -1;
                state.running = true;
                if (!passing)
                    recordSound(w, index, false);
                return;
            }
            const PathCorner &here = w.corners[at];
            const std::uint16_t next = cornerNext(w, at);
            if (next == kNoCorner)
            {
                state.running = false; // the end of the line
                return;
            }
            // The speed is the one given by the corner being LEFT.
            if (here.speed != 0)
                state.speed = here.speed;

            fx target[3];
            trainPosAt(w, index, next, target);
            // A corner it is put on, not taken to (the game's
            // SF_CORNER_TELEPORT, which is the flag of the corner it goes TO:
            // CFuncTrain::Next) -- ba_elevator's lift into its shaft from
            // where it waits across the map, a loop's way back to its start.
            if (w.corners[next].flags & kCornerTeleport)
            {
                // (Put there, as the game's UTIL_SetOrigin: nobody on it is
                // taken along -- ba_elevator's scientists stay in the shaft as
                // the stand-in lift goes, and the real one comes under them.)
                logicMoveBrushTo(w, record.brush, target);
                trainArrived(w, player, index, next);
                // (Put there from a stop: what comes after is setting off.)
                if (!passing)
                    state.bits &= ~kTrainPassing;
                return;
            }
            for (int a = 0; a < 3; ++a)
            {
                state.base[a] = w.brushStates[record.brush].pos[a];
                state.travel[a] = target[a] - state.base[a];
            }
            state.phase = 0;
            state.move = MoveState::GoingUp;
            state.timer = -1;
            // (Heard setting off from where it had stopped -- at a corner, or
            // on its way, or as the map begins: not at every corner of a
            // route it goes straight through.)
            if (!passing)
                recordSound(w, index, false);
            state.running = true;
        }

        inline void trainArrived(LogicWorld &w, PlayerState &player, int index, std::uint16_t corner)
        {
            LogicState &state = w.states[index];
            const PathCorner &here = w.corners[corner];
            state.bits = corner;
            state.move = MoveState::AtBottom;
            // (... and stopping, where it stops.)
            if (here.waitMs > 0 || (here.flags & kCornerWaitForUse) || here.next == kNoCorner)
                recordSound(w, index, true);
            // (A corner that says what it fires once: the first train past
            // it, as the game clears its message -- of0a0's go_cliff.)
            if (!(here.flags & kCornerFireOnce) || w.cornerState == nullptr || !(w.cornerState[corner] & kNodeSpent))
            {
                if ((here.flags & kCornerFireOnce) && w.cornerState != nullptr)
                    w.cornerState[corner] |= kNodeSpent;
                logicFire(w, player, here.fireTarget, index, kUseToggle, 0);
            }
            if (here.flags & kCornerWaitForUse)
            {
                state.running = false;
                state.timer = -1;
                return;
            }
            // Its wait, then on. A wait of 0 is "next tick", which keeps a
            // route of corners with no waits from being walked in one go.
            state.timer = here.waitMs > 0 ? here.waitMs : 0;
            if (here.waitMs <= 0 && here.next != kNoCorner)
                state.bits |= kTrainPassing;
        }

        inline void trainTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (state.move != MoveState::GoingUp || record.brush == kNoBrush)
                return;
            const fx distance = fxLength(state.travel);
            std::int32_t step = kFractionOne;
            if (distance > 0 && state.speed > 0)
            {
                const std::int64_t travelMs =
                    (static_cast<std::int64_t>(distance) * 1000) / state.speed;
                if (travelMs > ms)
                    step = static_cast<std::int32_t>(
                        (static_cast<std::int64_t>(ms) << kFractionShift) / travelMs);
            }
            std::int32_t phase = state.phase + step;
            if (phase > kFractionOne || phase < state.phase)
                phase = kFractionOne;
            fx pos[3];
            for (int a = 0; a < 3; ++a)
            {
                pos[a] = state.base[a] +
                         static_cast<fx>((static_cast<std::int64_t>(state.travel[a]) * phase) >>
                                         kFractionShift);
            }
            // A blocked train does not turn round: it waits, pushing -- and
            // hurting the player in its way.
            PlayerState *by = nullptr;
            if (!moveBrush(w, player, record.brush, pos, &by))
            {
                if (by != nullptr)
                    crushPlayer(w, *by, index, ms);
                return;
            }
            state.phase = phase;
            if (phase == kFractionOne)
                trainArrived(w, player, index,
                             (state.bits & kTrainHeading) ? static_cast<std::uint16_t>(state.bits)
                                                         : cornerNext(w, static_cast<std::uint16_t>(state.bits)));
        }
    } // namespace detail

    // ------------------------------------------------------------------ damage

    /// Hurt the player, as playerTakeDamage (or, with a negative amount,
    /// heal them: never past 100). Dying is the caller's to act on: it sees
    /// health at 0 or below. `kinds`: what kinds of hurt it is that the
    /// display shows (kHurt*); `type`: what kind it is (kDmg*).
    inline void logicHurt(PlayerState &player, std::int32_t amount, std::uint8_t kinds = 0,
                          std::uint32_t type = kDmgGeneric)
    {
        if (amount > 0)
        {
            playerTakeDamage(player, amount, type, nullptr, kinds);
            return;
        }
        player.health -= amount;
        if (player.health > 100)
            player.health = 100;
    }

    /// How big the smoke a grenade leaves is (CGrenade::Smoke), in tenths
    /// of the sprite's size: (damage - 50) * 0.8.
    inline constexpr int grenadeSmoke(int damage)
    {
        return damage <= 50 ? 0 : ((damage - 50) * 4 / 5 > 255 ? 255 : (damage - 50) * 4 / 5);
    }
    /// ... and an env_explosion's (and so a breakable's, ExplosionCreate):
    /// (magnitude - 50) * 0.6, and 10 at least.
    inline constexpr int explosionSmoke(int magnitude)
    {
        return (magnitude - 50) * 3 / 5 < 10 ? 10 : ((magnitude - 50) * 3 / 5 > 255 ? 255 : (magnitude - 50) * 3 / 5);
    }

    // (HlEffects.hpp: what goes off when something explosive breaks.)
    inline void explodeAt(LogicWorld &w, PlayerState &player, const fx *at, int size, bool fireball, bool sound,
                          bool hurts, int smoke = 0, bool showers = false, const fx *pushFrom = nullptr,
                          const fx *scorch = nullptr);

    namespace detail
    {
        /// The mover `index` (a door, a train) is held up by the player: its
        /// "dmg" hurts them -- a door's each time (CBaseDoor::Blocked), a
        /// train's no more than every half second (CFuncTrain::Blocked:
        /// state.hurt is the ms until it can again).
        inline void crushPlayer(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (record.damage == 0)
                return;
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Train))
            {
                if ((state.hurt -= ms) > 0)
                    return;
                state.hurt = 500;
            }
            logicHurt(player, record.damage, 0, kDmgCrush);
        }

        /// What a breaking box had in it (its "spawnobject", a kind of item
        /// in the record's pad): the item the converter kept where the box's
        /// middle is at rest, put where its middle is now and let down to the
        /// floor -- the game's Create at VecBModelOrigin, and the item's
        /// DROP_TO_FLOOR.
        inline void breakSpill(LogicWorld &w, const LogicRecord &record)
        {
            if (record.pad == 0 || record.brush == kNoBrush || record.brush >= w.brushCount || w.brushes == nullptr ||
                w.actors == nullptr || w.actors->records == nullptr || w.world == nullptr)
                return;
            const Brush &brush = w.brushes[record.brush];
            const BrushState &now = w.brushStates[record.brush];
            fx rest[3], here[3];
            for (int a = 0; a < 3; ++a)
            {
                rest[a] = fxFromInt(brush.mins[a] + brush.maxs[a]) / 2;
                here[a] = rest[a] + now.pos[a] - brush.origin[a];
            }
            ActorWorld &a = *w.actors;
            for (int slot = 0; slot < a.recordCount && slot < a.count; ++slot)
            {
                const ActorRecord &item = a.records[slot];
                if (item.kind != static_cast<std::uint8_t>(ActorKind::Item) || !(item.flags & kActorDormant) ||
                    item.item != record.pad || a.states[slot].active)
                    continue;
                // (Its bounds are whole units, rounded out: near enough.)
                const fx d[3] = {item.origin[0] - rest[0], item.origin[1] - rest[1], item.origin[2] - rest[2]};
                if (!fxLengthAtMost(d, fxFromInt(4)))
                    continue;
                actorSetup(a, slot, item, *w.world);
                ActorState &spilled = a.states[slot];
                spilled.flags &= static_cast<std::uint8_t>(~kActorDormant);
                for (int k = 0; k < 3; ++k)
                    spilled.pos[k] = here[k];
                itemToFloor(*w.world, spilled, fxFromInt(256));
                actorPlaceBox(a, slot);
                return;
            }
        }

        inline std::uint32_t logicChance(LogicWorld &w);
        inline bool isBreakable(const LogicRecord &record);

        /// Whether the common sound `sound` is there to be heard: a map
        /// cooked before it was common has not got it, and one with no use
        /// for it has not kept it.
        inline bool commonThere(const LogicWorld &w, CommonSound sound)
        {
            const std::uint16_t i = static_cast<std::uint16_t>(sound);
            return w.heard != nullptr && i < w.heard->commons &&
                   (w.level == nullptr || w.level->soundThere(i));
        }

        /// Where something with a brush is heard from: its middle as it is
        /// now. (Else where it is.)
        inline void recordMiddle(const LogicWorld &w, const LogicRecord &record, fx *at)
        {
            for (int a = 0; a < 3; ++a)
                at[a] = record.move[a];
            if (record.brush != kNoBrush)
            {
                const MoverHull &hull = w.movers[record.brush];
                for (int a = 0; a < 3; ++a)
                    at[a] = (hull.mins[a] + hull.maxs[a]) / 2;
            }
        }

        /// What breaks, struck and left standing, is heard (the game's
        /// CBreakable::DamageSound): a sound of what it is made of, at 0.75
        /// to 1, at its own pitch two times in three and else at 95 to 129.
        inline void breakableStruck(LogicWorld &w, int index)
        {
            const BreakSounds sounds = breakSounds(breakMaterial(w.records[index]));
            if (sounds.struckCount == 0 || w.heard == nullptr)
                return;
            const std::uint32_t r = logicChance(w), p = logicChance(w);
            CommonSound first = sounds.struck;
            int count = sounds.struckCount;
            if (sounds.orMetal && (r & 1))
            {
                first = CommonSound::DebrisMetal1;
                count = 2;
            }
            // (Of `count` by a multiply, not a divide.)
            const CommonSound sound =
                static_cast<CommonSound>(static_cast<int>(first) + static_cast<int>((((r >> 1) & 0xFFu) * count) >> 8));
            if (!commonThere(w, sound))
                return;
            const int pitch = ((p & 0xFFFFu) * 3 >> 16) != 0 ? 100 : 95 + static_cast<int>((((p >> 16) & 0xFFu) * 35) >> 8);
            fx at[3];
            recordMiddle(w, w.records[index], at);
            w.heard->add(static_cast<std::uint16_t>(sound), at, 95 + static_cast<int>((((r >> 9) & 0xFFu) * 33) >> 8),
                         kRadiusLarge, 0, pitch);
        }

        /// ... and breaking (the game's CBreakable::Die): one of its two
        /// sounds, at 95 to 124 (the middle of that is its own pitch), and
        /// the louder the harder the blow that broke it -- `health` what it
        /// had left, below nothing by as much as that blow was more than
        /// enough. False for a map cooked before these sounds were common:
        /// its own one is heard instead.
        inline bool breakableBroke(LogicWorld &w, int index, std::int32_t health)
        {
            if (w.heard == nullptr)
                return true;
            if (static_cast<std::uint16_t>(CommonSound::BustCeiling) >= w.heard->commons)
                return false;
            const BreakSounds sounds = breakSounds(breakMaterial(w.records[index]));
            if (sounds.bustCount == 0)
                return true; // (one of no material breaks without a sound)
            const std::uint32_t r = logicChance(w);
            CommonSound sound =
                static_cast<CommonSound>(static_cast<int>(sounds.bust) + (sounds.bustCount > 1 ? static_cast<int>(r & 1) : 0));
            // (A map with room for only the first of the two has that one.)
            if (!commonThere(w, sound))
                sound = sounds.bust;
            if (!commonThere(w, sound))
                return true;
            int pitch = 95 + static_cast<int>((((r >> 1) & 0xFFu) * 30) >> 8);
            if (pitch > 97 && pitch < 103)
                pitch = 100;
            // 0.85..1, and a hundredth more for each point of health past
            // nothing (or still left, for what is broken by its name).
            const std::int32_t past = health < 0 ? -health : health;
            const int volume = 108 + static_cast<int>((((r >> 9) & 0xFFu) * 20) >> 8) +
                               (past > 100 ? 127 : static_cast<int>(past * 127 / 100));
            fx at[3];
            recordMiddle(w, w.records[index], at);
            w.heard->add(static_cast<std::uint16_t>(sound), at, volume > 127 ? 127 : volume, kRadiusLarge, 0, pitch);
            return true;
        }

        /// It breaks: gone from the map, whoever stood on it left in the air,
        /// what it had in it let out, and its targets fired. `health`: what
        /// it had left (below nothing by as much as the blow that broke it
        /// was more than enough); left out, what it had not taken yet.
        inline void breakIt(LogicWorld &w, PlayerState &player, int index, int depth,
                            std::int32_t health = 0x7FFFFFFF)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (state.dead)
                return;
            if (health == 0x7FFFFFFF)
            {
                const std::int32_t taken =
                    record.kind == static_cast<std::uint8_t>(LogicKind::Pushable) ? state.timer : state.phase;
                health = static_cast<std::int32_t>(record.extra[0]) - (taken > 0 ? taken : 0);
            }
            state.dead = true;
            state.timer = -1;
            if (w.brokeCount < 4)
                w.broke[w.brokeCount++] = static_cast<std::uint16_t>(index);
            if (w.achievements != nullptr)
                w.achievements->push(AchEventType::Broke, 0);
            if (!breakableBroke(w, index, health))
                recordSound(w, index, false); // what it is made of, breaking
            fx middle[3];
            recordMiddle(w, record, middle);
            if (record.brush != kNoBrush)
            {
                if (player.groundMover == static_cast<int>(record.brush))
                {
                    player.onGround = false;
                    player.groundMover = -1;
                }
                logicSetBrushActive(w, record.brush, false);
                // (The marks on it go with it: at once, not when its pieces
                // are thrown.)
                if (w.actors != nullptr)
                {
                    decalsOffBrush(*w.actors, record.brush);
                    // (... and what lay on it falls.)
                    if (w.brushes != nullptr && w.brushStates != nullptr && record.brush < w.brushCount)
                    {
                        const Brush &brush = w.brushes[record.brush];
                        const BrushState &now = w.brushStates[record.brush];
                        fx mins[3], maxs[3];
                        for (int k = 0; k < 3; ++k)
                        {
                            mins[k] = fxFromInt(brush.mins[k]) + now.pos[k] - brush.origin[k];
                            maxs[k] = fxFromInt(brush.maxs[k]) + now.pos[k] - brush.origin[k];
                        }
                        wakeOnTop(*w.actors, mins, maxs);
                    }
                }
            }
            breakSpill(w, record);
            logicUseTargets(w, player, index, kUseToggle, depth);
            // And one with an "explodemagnitude" goes off, last of all, at
            // its middle (ExplosionCreate). A row of them sets each other
            // off, each inside the last's blast: four deep at most, the
            // rest going off without hurting -- the stack is a DS's.
            if (record.damage > 0 && isBreakable(record))
            {
                static int chain = 0;
                const bool hurts = chain < 4;
                ++chain;
                explodeAt(w, player, middle, record.damage, true, true, hurts, explosionSmoke(record.damage), true);
                --chain;
            }
        }

        inline bool isBreakable(const LogicRecord &record)
        {
            return record.kind == static_cast<std::uint8_t>(LogicKind::Breakable) ||
                   (record.kind == static_cast<std::uint8_t>(LogicKind::Pushable) &&
                    (record.flags & kLogicBreaks));
        }

        /// Whether a record, once used up (LogicState::dead), stays used up
        /// in a map that is come back to: a trigger that fires once, a
        /// monstermaker that has made all it makes, a scene that has been
        /// played, a line said once, a relay that removes itself. (The game
        /// keeps every entity of a map left; this is what of it would
        /// otherwise be seen to happen again -- the zombie of c1a1's maker.)
        inline bool staysSpent(const LogicRecord &record)
        {
            switch (static_cast<LogicKind>(record.kind))
            {
            case LogicKind::TriggerOnce:
            case LogicKind::Maker:
            case LogicKind::Script:
            case LogicKind::Sentence:
                return true;
            default:
                // (A trigger_auto marked so in a map cooked since, once it
                // has fired: one that is not fires again on every visit, as
                // in the game, and so does one whose global was not on.)
                return (record.flags & kLogicFireOnce) != 0 &&
                       (record.kind == static_cast<std::uint8_t>(LogicKind::TriggerRelay) ||
                        record.kind == static_cast<std::uint8_t>(LogicKind::TriggerAuto) ||
                        record.kind == static_cast<std::uint8_t>(LogicKind::Message));
            }
        }

        /// A trigger_auto gone that never fired: one that fires once, held
        /// back by a global, everything it is aimed at untouched since the
        /// map began -- a multisource still without its input, a relay that
        /// removes itself still there, a monstermaker never set going, a
        /// door that stays where it is sent still shut. (Builds before let
        /// such a one die unfired, and their saves keep it so -- c1a4i's
        /// rocket button locked for good, c2a1's gate shut; and a map begun
        /// afresh, come back to, has its multisources all off.)
        inline bool autoUnfired(const LogicWorld &w, int index)
        {
            const LogicRecord &record = w.records[index];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::TriggerAuto) || !w.states[index].dead ||
                !(record.flags & kLogicFireOnce) || record.globalState == 0 || record.killTarget != 0)
                return false;
            const std::uint16_t name = logicTargetOf(w, index);
            if (name == 0)
                return false;
            bool any = false;
            for (int m = 0; m < w.recordCount; ++m)
            {
                const LogicRecord &target = w.records[m];
                if (target.name != name)
                    continue;
                const LogicState &was = w.states[m];
                switch (static_cast<LogicKind>(target.kind))
                {
                case LogicKind::MultiSource:
                    break;
                case LogicKind::TriggerRelay:
                    if (!(target.flags & kLogicFireOnce) || was.dead)
                        return false;
                    any = true;
                    continue;
                case LogicKind::Maker:
                    if (was.dead || was.running || was.phase != 0)
                        return false;
                    any = true;
                    continue;
                case LogicKind::Door:
                case LogicKind::DoorRotating:
                    if (!(target.flags & kLogicToggle) || was.move != MoveState::AtBottom || was.phase != 0)
                        return false;
                    any = true;
                    continue;
                default:
                    return false;
                }
                int input = -1;
                for (int a = 0; a < target.auxCount && a < 32; ++a)
                {
                    if (w.aux[target.firstAux + a].target == index)
                        input = a;
                }
                if (input < 0 || (w.states[m].bits & (1u << input)) != 0)
                    return false;
                any = true;
            }
            return any;
        }

        /// The trigger_autos held back by a global, of a map come back to
        /// (or of a save laid back), look again a tenth of a second in, as
        /// the game's do each time a map is restored; those gone unfired
        /// come back first. (Those held back by nothing fired as the map
        /// first began, and are left as they are.)
        inline void autoRearm(LogicWorld &w)
        {
            for (int i = 0; i < w.recordCount; ++i)
            {
                if (w.records[i].kind != static_cast<std::uint8_t>(LogicKind::TriggerAuto) ||
                    w.records[i].globalState == 0)
                    continue;
                if (autoUnfired(w, i))
                    w.states[i].dead = false;
                if (!w.states[i].dead && w.states[i].timer < 0)
                    w.states[i].timer = 100;
            }
        }
    } // namespace detail

    // ------------------------------------------------------------------ round 39's

    namespace detail
    {
        /// A button that a shot presses (kLogicShotPresses).
        inline bool shotPresses(const LogicRecord &record)
        {
            return record.kind == static_cast<std::uint8_t>(LogicKind::Button) && (record.flags & kLogicShotPresses);
        }

        /// What shots and blows land on, of the brushes: what breaks, and
        /// those that only take note (a func_guntarget, a button_target, a
        /// button with "health").
        inline bool takesBlows(const LogicRecord &record)
        {
            return isBreakable(record) || record.kind == static_cast<std::uint8_t>(LogicKind::GunTarget) ||
                   record.kind == static_cast<std::uint8_t>(LogicKind::ButtonTarget) || shotPresses(record);
        }

        /// The record whose brush is `mover` and that a blow to it can
        /// reach -- something that breaks, a target -- or -1.
        inline int blowTaker(const LogicWorld &w, int mover)
        {
            for (int i = 0; i < w.recordCount; ++i)
            {
                if (w.records[i].brush == static_cast<std::uint16_t>(mover) && !w.states[i].dead &&
                    takesBlows(w.records[i]))
                    return i;
            }
            return -1;
        }

        /// The game's chance for what talks to itself (a speaker): 24 bits.
        inline std::uint32_t logicChance(LogicWorld &w)
        {
            w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
            return w.effectSeed >> 8;
        }

        /// The view goes back to the player's, and the camera fires what it
        /// was looking at (the game's: its target, toggled).
        inline void cameraEnd(LogicWorld &w, PlayerState &player)
        {
            const int index = w.camera;
            w.camera = -1;
            w.cameraLeftMs = 0;
#if HLDS_WITH(HUNGER)
            if (index >= 0 && index < w.recordCount)
                w.states[index].bits = 0;
#endif
            if (index >= 0 && index < w.recordCount)
            {
                // One that took the controls gives them back -- to the
                // living: the dead stay held -- and a trigger_playerfreeze's
                // hold goes with them.
                if ((w.records[index].extra[0] & 4) && player.health > 0)
                    logicSetFrozen(w, false);
                logicUseTargets(w, player, index, kUseToggle, 0);
            }
        }

#if HLDS_WITH(HUNGER)
        /// How the speed goes to `goal`, at `rate` units a second each
        /// second, over `ms`.
        inline fx cameraApproach(fx speed, fx goal, std::uint32_t rate, int ms)
        {
            const fx step = fxTimesMs(fxFromInt(static_cast<int>(rate)), ms);
            return speed < goal ? (goal - speed < step ? goal : speed + step)
                                : (speed - goal < step ? goal : speed - step);
        }

        /// A camera that moves along path corners (Camera's extra[2] >> 16),
        /// as the game's trigger_camera: it goes by its velocity; that turns
        /// towards where it heads at its speed, half of the way each half
        /// second or so (so it rounds a corner, and lags a little behind its
        /// count); its speed goes to the corner's at its rate, or down to
        /// nothing while a corner holds it. It counts itself at a corner
        /// once its speed has carried it as far as the corner was, then
        /// fires what the corner names and makes for the next -- the first,
        /// the one it was sent to, at once, wherever it is. Its state: bits
        /// the corner it makes for + 1 (0: it stays), phase how far it has
        /// still to go there by that count, speed its speed, travel[2] the
        /// speed it makes for, timer the ms a corner still holds it.
        inline void cameraHead(LogicWorld &w, const LogicState &state, const PathCorner &there)
        {
            fx *heading = w.cameraGlide.heading;
            const fx d[3] = {there.pos[0] - state.base[0], there.pos[1] - state.base[1], there.pos[2] - state.base[2]};
            const fx flat[3] = {d[0], d[1], 0};
            // (Its way as a yaw and a pitch, turned back into a unit vector:
            // no divide.)
            fx sy = 0, cy = 0, sp = 0, cp = 0;
            fxSinCos(fxAtan2Turns(d[1], d[0]), sy, cy);
            fxSinCos(fxAtan2Turns(d[2], fxLength(flat)), sp, cp);
            heading[0] = fxMul(cp, cy);
            heading[1] = fxMul(cp, sy);
            heading[2] = sp;
        }

        inline void cameraMove(LogicWorld &w, PlayerState &player, int ms)
        {
            const int index = w.camera;
            if (index < 0 || index >= w.recordCount)
                return;
            LogicState &state = w.states[index];
            LogicWorld::CameraGlide &glide = w.cameraGlide;
            for (int a = 0; a < 3; ++a)
                state.base[a] += fxTimesMs(glide.velocity[a], ms);
            if (state.bits == 0 || state.bits > static_cast<std::uint32_t>(w.cornerCount) || w.corners == nullptr)
                return;
            state.phase -= fxTimesMs(state.speed, ms);
            if (state.phase <= 0)
            {
                const auto at = static_cast<std::uint16_t>(state.bits - 1);
                const PathCorner &here = w.corners[at];
                if (here.fireTarget != 0 &&
                    (!(here.flags & kCornerFireOnce) || w.cornerState == nullptr || !(w.cornerState[at] & kNodeSpent)))
                {
                    if ((here.flags & kCornerFireOnce) && w.cornerState != nullptr)
                        w.cornerState[at] |= kNodeSpent;
                    logicFire(w, player, here.fireTarget, index, kUseToggle, 0);
                    // (What it fired may have ended it, or sent it elsewhere.)
                    if (w.camera != index || state.bits != static_cast<std::uint32_t>(at) + 1)
                        return;
                }
                const std::uint16_t next = here.next;
                if (next == kNoCorner || next >= w.cornerCount)
                {
                    state.bits = 0;
                    for (int a = 0; a < 3; ++a)
                        glide.velocity[a] = 0;
                    return;
                }
                const PathCorner &there = w.corners[next];
                state.bits = static_cast<std::uint32_t>(next) + 1;
                if (there.speed != 0)
                    state.travel[2] = there.speed;
                state.timer = there.waitMs;
                const fx d[3] = {there.pos[0] - state.base[0], there.pos[1] - state.base[1],
                                 there.pos[2] - state.base[2]};
                state.phase = fxLength(d);
                for (int a = 0; a < 3; ++a)
                    glide.heading[a] = 0;
                if (state.phase > 0)
                    cameraHead(w, state, there);
            }
            else if ((glide.heading[0] | glide.heading[1] | glide.heading[2]) == 0)
            {
                // (Loaded on its way: the way it was heading is not kept.)
                cameraHead(w, state, w.corners[state.bits - 1]);
            }
            const LogicRecord &record = w.records[index];
            if (state.timer > 0)
            {
                state.timer -= ms;
                state.speed = cameraApproach(state.speed, 0, record.extra[3] >> 16, ms);
            }
            else
                state.speed = cameraApproach(state.speed, state.travel[2], record.extra[3] & 0xFFFFu, ms);
            // (Twice the frame's share of a second, Q12: ms * 4096 * 2 / 1000.)
            const fx share = ms >= 500 ? kFxOne : static_cast<fx>((ms * 8389) >> 10);
            for (int a = 0; a < 3; ++a)
                glide.velocity[a] =
                    fxMul(fxMul(glide.heading[a], state.speed), share) + fxMul(glide.velocity[a], kFxOne - share);
        }
#endif

        inline void cameraUse(LogicWorld &w, PlayerState &player, int index, int useType)
        {
            const LogicRecord &record = w.records[index];
#if HLDS_WITH(DECAY)
            // (Set off by the partner, it is theirs: their console's to
            // look through.)
            if (LogicWorld::Coop &coop = w.coop.value; &player == coop.partner && !coop.solo)
            {
                const bool look = useType == kUseToggle ? coop.camera != index : useType != kUseOff;
                if (look)
                    coop.camera = static_cast<std::int16_t>(index);
                else if (coop.camera == index)
                    coop.camera = -1;
                return;
            }
#endif
            const bool on = useType == kUseToggle ? w.camera != index : useType != kUseOff;
            if (!on)
            {
                if (w.camera == index)
                    cameraEnd(w, player);
                return;
            }
            // (One with nothing to look at is not looked through: the game's.)
            if (!(record.extra[0] & 2) && record.target == 0)
                return;
            LogicState &state = w.states[index];
            for (int a = 0; a < 3; ++a)
                state.base[a] = (record.extra[0] & 1) ? player.origin[a] : record.move[a];
            if (record.extra[0] & 1)
                state.base[2] += player.viewHeight;
            // Which way it looks (cameraTurn): as the map turned it, the
            // first time; after, where it was left -- the game's keeps its
            // angles. (travel[0], [1]: yaw and pitch, turns << 16; hurt: set.)
            if (state.hurt == 0)
            {
                state.travel[0] = static_cast<fx>((record.extra[1] & 0xFFFFu) << 16);
                state.travel[1] = static_cast<fx>(static_cast<std::int16_t>(record.extra[1] >> 16)) * 65536;
                state.hurt = 1;
            }
            w.camera = static_cast<std::int16_t>(index);
            w.cameraLeftMs = record.waitMs > 0 ? record.waitMs : 0;
#if HLDS_WITH(HUNGER)
            // One that moves sets out at its own speed, as slowly as the
            // corner it is sent to holds it, and counts itself there at once
            // (cameraMove).
            const std::uint32_t path = record.extra[2] >> 16;
            state.bits = 0;
            for (int a = 0; a < 3; ++a)
                w.cameraGlide.velocity[a] = w.cameraGlide.heading[a] = 0;
            if (path != 0 && w.corners != nullptr && static_cast<int>(path) <= w.cornerCount)
            {
                const PathCorner &first = w.corners[path - 1];
                state.bits = path;
                state.speed = state.travel[2] = record.speed;
                if (first.speed != 0)
                    state.travel[2] = first.speed;
                state.timer = first.waitMs;
                state.phase = 0;
            }
#endif
            // (One that takes the controls holds the player where they
            // stand: logicFrozen.)
            if (record.extra[0] & 4)
                logicSetFrozen(w, true);
#if HLDS_WITH(HUNGER)
            if (state.bits != 0)
                cameraMove(w, player, 0);
#endif
        }

        inline void speakerUse(LogicWorld &w, int index, int useType)
        {
            LogicState &state = w.states[index];
            const bool on = useType == kUseToggle ? !state.running : useType != kUseOff;
            // Switched on, it speaks straight away.
            if (on && !state.running)
                state.timer = 100;
            state.running = on;
        }

        inline void speakerTick(LogicWorld &w, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (!state.running || state.timer < 0)
                return;
            state.timer -= ms;
            if (state.timer > 0)
                return;
            // One of its lines, and the next a while on -- a quarter of a
            // minute to over two.
            if (w.heard != nullptr && record.auxCount > 0 && w.aux != nullptr)
            {
                const LogicAux &line = w.aux[record.firstAux + logicChance(w) % record.auxCount];
                // (From where it is, at the game's attenuation 0.3.)
                w.heard->add(line.target, record.move, static_cast<int>(record.extra[0]), 3333, kSoundSentence);
            }
            state.timer = 15000 + static_cast<std::int32_t>(logicChance(w) % 120000);
        }

        inline void gunTargetUse(LogicWorld &w, PlayerState &player, int index, int useType)
        {
            LogicState &state = w.states[index];
            const bool on = useType == kUseToggle ? !state.running : useType != kUseOff;
            if (on && !state.running)
            {
                // Whole again, and off along its path.
                state.hurt = 0;
                state.running = true;
                trainNext(w, player, index);
            }
            else if (!on && state.running)
            {
                state.running = false;
                state.move = MoveState::AtBottom;
                state.timer = -1;
                state.bits &= ~kTrainPassing;
            }
        }

        /// Hit while it rides: when it has taken all it takes it stops, and
        /// fires its `message` (netName).
        inline void gunTargetHurt(LogicWorld &w, PlayerState &player, int index, std::int32_t damage)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (!state.running)
                return;
            state.hurt += damage;
            if (state.hurt < static_cast<std::int32_t>(record.extra[0]))
                return;
            state.running = false;
            state.move = MoveState::AtBottom;
            state.timer = -1;
            state.bits &= ~detail::kTrainPassing;
            logicFire(w, player, record.netName, index, kUseToggle, 0);
        }

        /// Its other frame, and its targets switched to match: on with it,
        /// off with it.
        inline void buttonTargetToggle(LogicWorld &w, PlayerState &player, int index, int depth)
        {
            LogicState &state = w.states[index];
            state.bits ^= 1u;
            logicFire(w, player, logicTargetOf(w, index), index, (state.bits & 1u) ? kUseOn : kUseOff, depth);
        }

        inline void bloodUse(LogicWorld &w, PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            if (w.actors == nullptr)
                return;
            fx at[3];
            for (int a = 0; a < 3; ++a)
                at[a] = (record.extra[2] & 4) ? player.origin[a] : record.move[a];
            if (record.extra[2] & 4)
                at[2] += player.viewHeight;
            // Which way it goes: anywhere, or the way the map points it.
            std::uint16_t yaw = static_cast<std::uint16_t>(record.extra[3]);
            std::uint16_t pitch = static_cast<std::uint16_t>(record.extra[3] >> 16);
            if (record.extra[2] & 1)
            {
                yaw = static_cast<std::uint16_t>(logicChance(w));
                pitch = static_cast<std::uint16_t>(logicChance(w) & 0x3FFF);
            }
            fx sy, cy, sp, cp;
            fxSinCos(yaw, sy, cy);
            fxSinCos(pitch, sp, cp);
            const fx along[3] = {fxMulShort(cy, cp), fxMulShort(sy, cp), -sp}; // (16-bit sines)
            const bool yellow = record.extra[0] != 0;
            const int bursts = record.extra[1] > 150 ? 3 : 1;
            for (int n = 0; n < bursts; ++n)
            {
                fx where[3];
                for (int a = 0; a < 3; ++a)
                    where[a] = at[a] + along[a] * (8 * n);
                effectAdd(*w.actors, kEffectBlood, where, nullptr, yellow ? 1 : 0, 400);
            }
            if ((record.extra[2] & 8) && w.world != nullptr)
            {
                // (The game's env_blood: one stain, along its way as far as
                // twice its amount -- CBlood::Use.)
                // (The monsters' chances drawn once, as they were here.)
                w.actors->seed = w.actors->seed * 1664525u + 1013904223u;
                const int reach = record.extra[1] * 2 > 0 ? record.extra[1] * 2 : 1;
                const fx to[3] = {at[0] + along[0] * reach, at[1] + along[1] * reach, at[2] + along[2] * reach};
                markBloodLine(*w.actors, *w.world, at, to, yellow);
            }
        }
    } // namespace detail

    /// A blow from the player: `damage` off what the thing can take, and it
    /// breaks when that runs out. Nothing happens to what only its name can
    /// break, or to the glass that never does.
    /// A blow of `damage`, of the kind `type` (kDmg*), to what breaks (or a
    /// gun target, a button target). `byPlayer`: the player's own -- the
    /// only blow that breaks what one crowbar blow breaks.
    inline void logicStrike(LogicWorld &w, PlayerState &player, int index, std::int32_t damage,
                            std::uint32_t type = kDmgGeneric, bool byPlayer = false)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
#if HLDS_WITH(DECAY)
        // (The partner's console: told, and the host does it.)
        if (w.coop.value.guest)
        {
            if (!state.dead && w.struckCount < 8)
            {
                if ((type & kDmgClub) && detail::isBreakable(record))
                    damage = (record.flags & kLogicInstant) && byPlayer ? 32000 : damage * 2;
                w.struck[w.struckCount * 2] = static_cast<std::int16_t>(index);
                w.struck[w.struckCount * 2 + 1] = static_cast<std::int16_t>(damage > 32000 ? 32000 : damage);
                ++w.struckCount;
            }
            return;
        }
#endif
        if (!state.dead && record.kind == static_cast<std::uint8_t>(LogicKind::GunTarget))
        {
            detail::gunTargetHurt(w, player, index, damage);
            return;
        }
        if (!state.dead && record.kind == static_cast<std::uint8_t>(LogicKind::ButtonTarget))
        {
            detail::buttonTargetToggle(w, player, index, 0);
            return;
        }
        if (!state.dead && detail::shotPresses(record))
        {
            // Pressed, as a touch would (moving, or in and not to be pressed
            // again: nothing) -- and so on the other consoles of a match.
            if (w.sharing && w.struckCount < 8)
            {
                w.struck[w.struckCount * 2] = static_cast<std::int16_t>(index);
                w.struck[w.struckCount * 2 + 1] = 1;
                ++w.struckCount;
            }
            logicUse(w, player, index, -1, kUseToggle, 0);
            return;
        }
        if (state.dead || !detail::isBreakable(record) || (record.flags & kLogicTriggerOnly) ||
            breakMaterial(record) == 7)
            return;
        // CBreakable::TakeDamage: the crowbar's blow does twice (breakables
        // take double from it), a poisoned dart a tenth; and one marked to
        // break at a crowbar's blow does, at the player's.
        if (type & kDmgClub)
            damage *= 2;
        if (type & kDmgPoison)
            damage /= 10;
        if ((record.flags & kLogicInstant) && byPlayer && (type & kDmgClub))
            damage = 0x7FFFFF;
        if (w.sharing && w.struckCount < 8)
        {
            w.struck[w.struckCount * 2] = static_cast<std::int16_t>(index);
            w.struck[w.struckCount * 2 + 1] = static_cast<std::int16_t>(damage > 32000 ? 32000 : damage);
            ++w.struckCount;
        }
        // state.phase holds the damage taken so far (a box that is pushed
        // keeps its own count apart from where it is).
        std::int32_t &taken = record.kind == static_cast<std::uint8_t>(LogicKind::Pushable)
                                  ? state.timer
                                  : state.phase;
        if (taken < 0)
            taken = 0;
        taken += damage;
        if (taken >= static_cast<std::int32_t>(record.extra[0]))
        {
            const std::int32_t health = static_cast<std::int32_t>(record.extra[0]) - taken;
            taken = -1;
            detail::breakIt(w, player, index, 0, health);
        }
        else
        {
            // (Struck, and still standing: heard.)
            detail::breakableStruck(w, index);
        }
    }

    // ------------------------------------------------------------------ boxes

    namespace detail
    {
        /// A box that can be pushed: shoved by the player walking into it,
        /// slowed by the floor, pulled down by gravity, stopped by the world.
        /// Its velocity is state.travel; state.bits is whether it rests on
        /// something.
        /// Where a box's middle is, for its move: the middle of its box as
        /// it stands -- but as high as the middle of one of the player's
        /// hulls whose feet are where the box's bottom is (a hull taller
        /// than the box would otherwise start out sunk in the floor).
        inline void boxMiddle(const LogicWorld &w, int brush, bool crouched, fx *middle)
        {
            const Brush &built = w.brushes[brush];
            const fx *pos = w.brushStates[brush].pos;
            int lo[3], hi[3];
            boxSpan(w, brush, lo, hi);
            for (int a = 0; a < 3; ++a)
                middle[a] = (fxFromInt(lo[a]) + fxFromInt(hi[a])) / 2 + (pos[a] - built.origin[a]);
            middle[2] = fxFromInt(lo[2]) + (pos[2] - built.origin[2]) + kPlayerHalfHeight[crouched ? 1 : 0];
        }

        /// How the world meets a box (one met as a box: moverIsBox), as the
        /// engine meets anything that is not a brush (SV_HullForBsp): not as
        /// itself, but as the one of the map's hulls its size picks -- the
        /// large one (64 each way) for anything wider than 36, else a
        /// person's, crouched if it is no taller than 36 -- laid with its
        /// lower corner on the box's. (So a box 42 across is met as one 64
        /// across, and stays that far off a wall on its far side; one 112
        /// long goes into one by as much. The doors, lifts and trains it
        /// meets are met by the box as wide as it is: boxTrace.)
        struct BoxWorld
        {
            const Hull *hull = nullptr; ///< null: not met so (boxTrace's shapes, then)
            fx offset[3] = {0, 0, 0};   ///< from the box's middle (boxMiddle) to the hull's point
        };
        [[gnu::noinline]] inline BoxWorld boxWorld(const LogicWorld &w, int brush, bool crouched)
        {
            BoxWorld out;
            if (!moverIsBox(w.movers[brush]))
                return out;
            int lo[3], hi[3];
            boxSpan(w, brush, lo, hi);
            fx half[3];
            if (hi[0] - lo[0] > 36)
            {
                if (w.world->large.nodes == nullptr)
                    return out;
                out.hull = &w.world->large;
                half[0] = half[1] = half[2] = fxFromInt(32);
            }
            else
            {
                const bool low = hi[2] - lo[2] <= 36;
                out.hull = low ? &w.world->crouched : &w.world->standing;
                half[0] = half[1] = fxFromInt(16);
                half[2] = low ? fxFromInt(18) : fxFromInt(36);
            }
            for (int a = 0; a < 3; ++a)
            {
                const fx middle = a < 2 ? (fxFromInt(lo[a]) + fxFromInt(hi[a])) / 2
                                        : fxFromInt(lo[2]) + kPlayerHalfHeight[crouched ? 1 : 0];
                out.offset[a] = fxFromInt(lo[a]) + half[a] - middle;
            }
            return out;
        }

        /// The brushes, as the engine meets a box it meets by the large hull
        /// (boxWorld) in a map whose brushes have it (largeBrushes): each by
        /// its own, the box's point where the world's is (`a` to `b`, in the
        /// world) -- a turned one turned round it, as the engine does. Other
        /// boxes are not met here (boxTrace's box against box), nor box
        /// `self`. `best` is what was met nearest so far, if `any`.
        /// A brush is asked only once the box's own bounds, swept by the move
        /// (`lo`, `hi`: where it starts; and `b` - `a`), come within its bounds,
        /// each spread a unit as the engine links them (SV_ClipToLinks): so a
        /// box whose hull reaches past it is asked late, already in the
        /// brush's hull, and there it stops (ba_canal1b's crate by the big
        /// crate). A move that only starts in one gets out of it.
        [[gnu::noinline]] inline Trace boxStopped(const fx *a, const fx *b);
        [[gnu::noinline]] inline void boxLargeBrushes(const LogicWorld &w, int self, const fx *a, const fx *b,
                                                      const fx *lo, const fx *hi, Trace &best, bool &any)
        {
            const MoveWorld &world = *w.world;
            fx sweptLo[3], sweptHi[3];
            for (int k = 0; k < 3; ++k)
            {
                const fx d = b[k] - a[k];
                sweptLo[k] = (d < 0 ? lo[k] + d : lo[k]) - kFxOne;
                sweptHi[k] = (d > 0 ? hi[k] + d : hi[k]) + kFxOne;
            }
            for (int m = 0; m < world.moverCount; ++m)
            {
                const MoverHull &mover = world.movers[m];
                if (m == self || !mover.solid || moverIsBox(mover))
                    continue;
                const std::int32_t root = world.models[world.brushes[m].model].clipLarge;
                if (root < 0)
                    continue;
                bool apart = false;
                for (int k = 0; k < 3 && !apart; ++k)
                    apart = sweptHi[k] < mover.mins[k] - kFxOne || sweptLo[k] > mover.maxs[k] + kFxOne;
                if (apart)
                    continue;
                fx la[3], lb[3];
                toMoverSpace(mover, a, la);
                toMoverSpace(mover, b, lb);
                const Trace t =
                    traceHull(Hull{world.standing.nodes, world.standing.planes, world.standing.planeTypes, root}, la, lb);
                if (t.allSolid)
                {
#if HLDS_WITH(DECAY)
                    // (But one that has come down on top of it lets it go:
                    // dy_accident1's cart has to be drawn on into the lift
                    // from under the lift's door, or the mission stops there.)
                    if (activeGame == kGameDecay && mover.mins[2] > hi[2] - fxFromInt(2))
                        continue;
#endif
                    // (In it all the way: the engine's box is stuck, and goes
                    // nowhere.)
                    best = boxStopped(a, b);
                    best.mover = static_cast<std::int16_t>(m);
                    any = true;
                    return;
                }
                if (t.startSolid || (any && t.fraction >= best.fraction))
                    continue;
                best = t;
                best.startSolid = best.allSolid = false;
                turnToWorld(mover, t.normal, best.normal);
                std::int64_t shift = 0;
                for (int i = 0; i < 3; ++i)
                {
                    const std::int64_t along = static_cast<std::int64_t>(b[i] - a[i]) * t.fraction;
                    best.endPos[i] = mover.turned ? a[i] + static_cast<fx>(along >= 0 ? along >> kFractionShift
                                                                                  : -((-along) >> kFractionShift))
                                                  : t.endPos[i] + mover.origin[i];
                    shift += static_cast<std::int64_t>(best.normal[i]) * mover.origin[i];
                }
                best.dist = t.dist + static_cast<fx>(shift >> kNormalShift);
                best.mover = static_cast<std::int16_t>(m);
                any = true;
            }
        }

        /// Whether a box (by its record) is inside the solid of brush
        /// `mover`, as the box is wide: any of the person-wide shapes it is
        /// made of (boxTrace) is.
        inline bool boxInMover(const LogicWorld &w, int record, int mover)
        {
            const int brush = w.records[record].brush;
            const bool crouched = w.records[record].extra[3] != 0;
            int lo[3], hi[3];
            boxSpan(w, brush, lo, hi);
            const MoverHull &hull = w.movers[mover];
            fx middle[3];
            boxMiddle(w, brush, crouched, middle);
            // (A box the brushes meet by their large hull: that hull, at its
            // one point -- boxLargeBrushes.)
            if (w.world->largeBrushes && !moverIsBox(hull))
            {
                const BoxWorld engine = boxWorld(w, brush, crouched);
                const std::int32_t root = w.world->models[w.world->brushes[mover].model].clipLarge;
                if (engine.hull == &w.world->large && root >= 0)
                {
                    const fx at[3] = {middle[0] + engine.offset[0], middle[1] + engine.offset[1],
                                      middle[2] + engine.offset[2]};
                    fx local[3];
                    toMoverSpace(hull, at, local);
                    return !hullPositionFree(
                        Hull{w.world->standing.nodes, w.world->standing.planes, w.world->standing.planeTypes, root},
                        local);
                }
            }
            const int over[2] = {hi[0] - lo[0] - 32, hi[1] - lo[1] - 32};
            int count[2];
            for (int a = 0; a < 2; ++a)
                count[a] = over[a] <= 0 ? 1 : (over[a] + 31) / 32 + 1 > 5 ? 5 : (over[a] + 31) / 32 + 1;
            for (int i = 0; i < count[0]; ++i)
            {
                for (int j = 0; j < count[1]; ++j)
                {
                    const fx at[3] = {
                        middle[0] + (count[0] == 1 ? 0 : fxFromInt(-over[0]) / 2 + fxFromInt(over[0]) * i / (count[0] - 1)),
                        middle[1] + (count[1] == 1 ? 0 : fxFromInt(-over[1]) / 2 + fxFromInt(over[1]) * j / (count[1] - 1)),
                        middle[2]};
                    fx local[3];
                    toMoverSpace(hull, at, local);
                    if (!hullPositionFree(crouched ? hull.crouched : hull.standing, local))
                        return true;
                }
            }
            return false;
        }

        /// Whether a box with its middle at `middle` is clear of the world's
        /// solid: the person-wide shape it is moved as, at every eight
        /// units across it. (What a move ends on is asked this as well as
        /// being swept: a sweep of its corners can end with something
        /// between them -- the map's collision juts out a little at the
        /// point of a slanted wall, and where it does is narrower than a
        /// person.)
        inline bool boxFits(const LogicWorld &w, int brush, bool crouched, const fx *middle)
        {
            // (Met by the engine's hull: one place, at its offset. Else
            // the person-wide shape every eight units across it.)
            const BoxWorld engine = boxWorld(w, brush, crouched);
            int lo[3], hi[3];
            boxSpan(w, brush, lo, hi);
            const bool one = engine.hull != nullptr;
            const int over[2] = {one ? 0 : hi[0] - lo[0] - 32, one ? 0 : hi[1] - lo[1] - 32};
            const Hull &hull = one ? *engine.hull : crouched ? w.world->crouched : w.world->standing;
            for (int x = 0;; x += 8)
            {
                const int ox = over[0] <= 0 ? 0 : (x > over[0] ? over[0] : x) - over[0] / 2;
                for (int y = 0;; y += 8)
                {
                    const int oy = over[1] <= 0 ? 0 : (y > over[1] ? over[1] : y) - over[1] / 2;
                    const fx at[3] = {middle[0] + fxFromInt(ox) + engine.offset[0], middle[1] + fxFromInt(oy) + engine.offset[1],
                                      middle[2] + engine.offset[2]};
                    if (!hullPositionFree(hull, at))
                        return false;
                    if (over[1] <= 0 || y >= over[1])
                        break;
                }
                if (over[0] <= 0 || x >= over[0])
                    break;
            }
            return true;
        }

        /// A move from `a` to `b` that goes nowhere: stopped where it is,
        /// against the way it was going (boxTrace's, for a shape that starts
        /// in solid and would end in it too).
        [[gnu::noinline]] inline Trace boxStopped(const fx *a, const fx *b)
        {
            Trace t;
            t.fraction = 0;
            for (int k = 0; k < 3; ++k)
                t.endPos[k] = a[k];
            const fx along[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            const fx far = fxLength(along);
            for (int k = 0; k < 3; ++k)
                t.normal[k] = far > 0 ? -static_cast<std::int32_t>((static_cast<std::int64_t>(along[k]) << kNormalShift) / far) : 0;
            return t;
        }

        /// When a box `half` across each way from its middle, at `centre`,
        /// moving by `move`, meets the box `mins`..`maxs` (boxTrace's box
        /// against another): a fraction of the move (Q30), and the axis it
        /// meets it along in `stopAxis`; -1 if it does not before `best` (at
        /// most kFractionOne). One already in it may only move out of it, the
        /// short way: 0, along that, if it goes any other.
        inline std::int64_t boxMeetsBox(const fx *mins, const fx *maxs, const fx *half, const fx *centre,
                                        const fx *move, std::int64_t best, int &stopAxis)
        {
            // Wholly beyond a face of it -- starting past it, and ending past
            // it or on it -- it never meets it: what the slab test below finds
            // (an entry at the very end, or none before the start), without
            // its divides. tools/hlds-convert/tests/test_divfree.cpp holds this
            // to what it was, bit for bit.
            for (int k = 0; k < 3; ++k)
            {
                const fx lo = mins[k] - half[k] - centre[k], hi = maxs[k] + half[k] - centre[k];
                if ((lo > 0 && move[k] <= lo) || (hi < 0 && move[k] >= hi))
                {
                    stopAxis = -1;
                    return -1;
                }
            }
            // When, along the move, it comes to touch on every side at once
            // -- and until when.
            std::int64_t enter = -1, leave = kFractionOne;
            int axis = -1;
            bool apart = false;
            fx least = 0;
            int leastAxis = -1;
            bool in = true;
            for (int k = 0; k < 3; ++k)
            {
                const fx lo = mins[k] - half[k] - centre[k], hi = maxs[k] + half[k] - centre[k];
                // (How far into it on this side, at the start.)
                const fx depth = -lo < hi ? -lo : hi;
                if (lo >= 0 || hi <= 0)
                    in = false;
                else if (leastAxis < 0 || depth < least)
                {
                    least = depth;
                    leastAxis = k;
                }
                if (move[k] == 0)
                {
                    if (lo >= 0 || hi <= 0)
                        apart = true;
                    continue;
                }
                std::int64_t t0 = (static_cast<std::int64_t>(lo) << kFractionShift) / move[k];
                std::int64_t t1 = (static_cast<std::int64_t>(hi) << kFractionShift) / move[k];
                if (t0 > t1)
                {
                    const std::int64_t swap = t0;
                    t0 = t1;
                    t1 = swap;
                }
                if (t0 > enter)
                {
                    enter = t0;
                    axis = k;
                }
                leave = t1 < leave ? t1 : leave;
            }
            std::int64_t stop = -1;
            stopAxis = axis;
            if (in)
            {
                // In it already: only out, the short way.
                const fx lo = mins[leastAxis] - half[leastAxis] - centre[leastAxis];
                const fx hi = maxs[leastAxis] + half[leastAxis] - centre[leastAxis];
                const bool outwards = (-lo < hi) ? move[leastAxis] <= 0 : move[leastAxis] >= 0;
                const bool sideways = move[leastAxis] == 0;
                if (!outwards || (sideways && least > fxFromInt(1)))
                {
                    stop = 0;
                    stopAxis = leastAxis;
                }
            }
            else if (!apart && axis >= 0 && enter >= 0 && enter < leave && enter < best)
            {
                stop = enter;
            }
            return stop;
        }

        /// A box moved from `from` to `to` (its middle: boxMiddle), through
        /// the world and everything solid in it but itself -- AS WIDE AND AS
        /// DEEP AS IT IS. The map's collision knows only shapes a person
        /// wide; so a wider box is that shape at each of its corners (and
        /// between, for a long one), and goes as far as the first of them
        /// to meet something. (It used to be one such shape at its middle:
        /// a crate 64 across went 16 units into every wall, and into
        /// whatever stood beside it.)
        /// (`probing`: a look for what is there, not a move -- a corner
        /// that starts in the world's solid then simply says nothing.)
        inline Trace boxTrace(LogicWorld &w, int brush, bool crouched, const fx *from, const fx *to, bool probing = false)
        {
            int lo[3], hi[3];
            boxSpan(w, brush, lo, hi);
            const int over[2] = {hi[0] - lo[0] - 32, hi[1] - lo[1] - 32};
            int count[2];
            for (int a = 0; a < 2; ++a)
                count[a] = over[a] <= 0 ? 1 : (over[a] + 31) / 32 + 1 > 5 ? 5 : (over[a] + 31) / 32 + 1;
            // (How far above the standing shape's middle the crouched one's
            // is when their tops are the box's: 0, it is as tall or taller.)
            const int height = hi[2] - lo[2];
            const fx rise = height < 72 ? fxFromInt(height - 54) : 0;
            const bool was = w.movers[brush].solid;
            w.movers[brush].solid = false;
            moverReachSet(*w.world, brush);
            // A box the engine meets by a person's hull (one no wider than
            // 36) is that one shape, at its offset, against the world and
            // every brush alike: the brushes have those hulls too. One met by
            // the large hull meets the world by it (below), and what moves
            // by the shapes here, the world left out of them.
            const BoxWorld engine = boxWorld(w, brush, crouched);
            const bool single = engine.hull != nullptr && engine.hull != &w.world->large;
            if (single)
                count[0] = count[1] = 1;
            // (Met by the large hull, and the brushes have it too: they are
            // met by it, below, as the world is -- the shapes meet neither,
            // only the actors.)
            const bool largeBrushes = engine.hull != nullptr && !single && w.world->largeBrushes;
            // (Which of a person's hulls the shapes are.)
            const bool low = single ? engine.hull == &w.world->crouched : crouched;
            MoveWorld others;
            const MoveWorld *shapes = w.world;
            if (engine.hull != nullptr && !single)
            {
                others = *w.world;
                others.standing.root = others.crouched.root = kContentsEmpty;
                if (largeBrushes)
                {
                    others.moverCount = 0;
                    others.moversOnly = nullptr;
                }
                shapes = &others;
            }
            const fx lift3 = single ? engine.offset[2] : 0;
            // A brush that is turned (a door on a hinge) is met by one shape
            // at the box's middle, not by its corners, as the game meets it
            // with one hull: the shapes' room is grown along the brush's own
            // axes, and turned, a lid stood open would catch a corner well
            // clear of it (c2a3's barrels). The corners pass it by.
            int turned[8];
            int turnedCount = 0;
            if ((count[0] > 1 || count[1] > 1) && !largeBrushes)
            {
                for (int m = 0; m < w.world->moverCount && turnedCount < 8; ++m)
                {
                    if (m != brush && w.movers[m].turned && w.movers[m].solid)
                    {
                        turned[turnedCount++] = m;
                        w.movers[m].solid = false;
                        moverReachSet(*w.world, m);
                    }
                }
            }
            Trace best;
            bool any = false, stuck = false;
            for (int i = 0; i < count[0]; ++i)
            {
                for (int j = 0; j < count[1]; ++j)
                {
                    const fx off[2] = {single ? engine.offset[0]
                                       : count[0] == 1 ? 0 : fxFromInt(-over[0]) / 2 + fxFromInt(over[0]) * i / (count[0] - 1),
                                       single ? engine.offset[1]
                                       : count[1] == 1 ? 0 : fxFromInt(-over[1]) / 2 + fxFromInt(over[1]) * j / (count[1] - 1)};
                    const fx a[3] = {from[0] + off[0], from[1] + off[1], from[2] + lift3};
                    const fx b[3] = {to[0] + off[0], to[1] + off[1], to[2] + lift3};
                    Trace t = traceAll(*shapes, low, a, b);
                    // A corner that starts in the world's solid (a box the
                    // map built into a wall; a hair's breadth of rounding)
                    // may come out of it, and that is all: a move that
                    // leaves it there goes nowhere.
                    if (t.startSolid || t.allSolid)
                    {
                        stuck = true;
                        if (probing || (engine.hull != nullptr && !single) ||
                            hullPositionFree(low ? w.world->crouched : w.world->standing, b))
                            continue;
                        t = boxStopped(a, b);
                    }
                    // Going up, a box lower than the standing shape is met
                    // at its own top too, by the crouched shape level with
                    // it: what is just above it (c2a3's barrels, under the
                    // lid of their cage) is otherwise already inside that
                    // shape, and a thing that moves lets through what is in
                    // it.
                    if (!single && !crouched && rise > 0 && b[2] > a[2])
                    {
                        const fx at[3] = {a[0], a[1], a[2] + rise}, till[3] = {b[0], b[1], b[2] + rise};
                        Trace top = traceAll(*shapes, true, at, till);
                        if (!top.startSolid && !top.allSolid && top.fraction < t.fraction)
                        {
                            top.endPos[2] -= rise;
                            t = top;
                        }
                    }
                    if (any && t.fraction >= best.fraction)
                        continue;
                    t.endPos[0] -= off[0];
                    t.endPos[1] -= off[1];
                    t.endPos[2] -= lift3;
                    best = t;
                    any = true;
                }
            }
            if (turnedCount > 0)
            {
                for (int k = 0; k < turnedCount; ++k)
                {
                    w.movers[turned[k]].solid = true;
                    moverReachSet(*w.world, turned[k]);
                }
                // (The crouched shape, at the box's mid-height: the standing
                // one's room above and below, turned on its side by a lid
                // stood open, would reach out further than the box does.)
                const fx lift = fxFromInt(height / 2) - kPlayerHalfHeight[crouched ? 1 : 0];
                const fx a[3] = {from[0], from[1], from[2] + lift}, b[3] = {to[0], to[1], to[2] + lift};
                Trace t = traceAll(*shapes, true, a, b);
                if (any && !t.startSolid && !t.allSolid && t.fraction < best.fraction)
                {
                    t.endPos[2] -= lift;
                    best = t;
                }
            }
            w.movers[brush].solid = was;
            moverReachSet(*w.world, brush);
            // The world, as the engine meets the box (boxWorld): as one more
            // of the shapes above, by the same rule for starting in solid.
            if (engine.hull != nullptr && !single)
            {
                const fx a[3] = {from[0] + engine.offset[0], from[1] + engine.offset[1], from[2] + engine.offset[2]};
                const fx b[3] = {to[0] + engine.offset[0], to[1] + engine.offset[1], to[2] + engine.offset[2]};
                Trace t = traceHull(*engine.hull, a, b);
                bool say = true;
                if (t.startSolid || t.allSolid)
                {
                    stuck = true;
                    if (probing || hullPositionFree(*engine.hull, b))
                        say = false;
                    else
                        t = boxStopped(a, b);
                }
                if (say && (!any || t.fraction < best.fraction))
                {
                    for (int k = 0; k < 3; ++k)
                        t.endPos[k] -= engine.offset[k];
                    t.mover = -1;
                    best = t;
                    any = true;
                }
                if (largeBrushes)
                {
                    // (Back from the hull's point to the box's middle, as
                    // the world's.)
                    Trace near = best;
                    bool met = false;
                    const fx boxLo[3] = {from[0] - fxFromInt(hi[0] - lo[0]) / 2, from[1] - fxFromInt(hi[1] - lo[1]) / 2,
                                         from[2] - kPlayerHalfHeight[crouched ? 1 : 0]};
                    const fx boxHi[3] = {boxLo[0] + fxFromInt(hi[0] - lo[0]), boxLo[1] + fxFromInt(hi[1] - lo[1]),
                                         boxLo[2] + fxFromInt(hi[2] - lo[2])};
                    boxLargeBrushes(w, brush, a, b, boxLo, boxHi, near, met);
                    if (met && (!any || near.fraction < best.fraction))
                    {
                        for (int k = 0; k < 3; ++k)
                            near.endPos[k] -= engine.offset[k];
                        best = near;
                        any = true;
                    }
                }
            }
            // Against the other boxes, box against box: what is above is
            // blind to anything a corner has got the least way into (as a
            // door is to someone it closes on), and two boxes sliding past
            // each other's corners would then sink into each other. A box
            // that is already in another may only move out of it.
            if (any)
            {
                pushableList(w);
                const fx half[3] = {fxFromInt(hi[0] - lo[0]) / 2, fxFromInt(hi[1] - lo[1]) / 2,
                                    fxFromInt(hi[2] - lo[2]) / 2};
                const fx centre[3] = {from[0], from[1], from[2] - kPlayerHalfHeight[crouched ? 1 : 0] + half[2]};
                const fx move[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
                for (int n = 0; n < w.pushableCount; ++n)
                {
                    const int other = w.records[w.pushables[n]].brush;
                    const MoverHull &hull = w.movers[other];
                    if (other == brush || !hull.solid || !w.brushStates[other].active)
                        continue;
                    int stopAxis = -1;
                    const std::int64_t stop = boxMeetsBox(hull.mins, hull.maxs, half, centre, move, best.fraction, stopAxis);
                    if (stop < 0 || stop >= best.fraction)
                        continue;
                    best.fraction = static_cast<std::int32_t>(stop);
                    for (int k = 0; k < 3; ++k)
                    {
                        best.endPos[k] = from[k] + static_cast<fx>((static_cast<std::int64_t>(move[k]) * stop) >> kFractionShift);
                        best.normal[k] = 0;
                    }
                    best.normal[stopAxis] = move[stopAxis] > 0 ? -(1 << kNormalShift) : (1 << kNormalShift);
                    best.mover = static_cast<std::int16_t>(other);
                }
            }
            if (!any)
            {
                // (All of it is in something: it does not move.)
                best = Trace();
                best.startSolid = stuck;
                best.allSolid = stuck;
                best.fraction = 0;
                for (int k = 0; k < 3; ++k)
                    best.endPos[k] = from[k];
            }
            return best;
        }

        /// Whether the floor a box (by its record) finds under itself is
        /// brush `mover`: looked for as the box looks for its floor.
        inline bool boxStandsOn(LogicWorld &w, int record, int mover)
        {
            const int brush = w.records[record].brush;
            const bool crouched = w.records[record].extra[3] != 0;
            fx middle[3];
            boxMiddle(w, brush, crouched, middle);
            const fx under[3] = {middle[0], middle[1], middle[2] - fxFromInt(2)};
            const fx above[3] = {middle[0], middle[1], middle[2] + fxFromInt(8)};
            const Trace floor = boxTrace(w, brush, crouched, above, under, true);
            return !floor.startSolid && floor.fraction < kFractionOne && floor.normal[2] >= kFloorNormalZ &&
                   floor.mover == mover;
        }

        /// A box's scrape along the floor, no oftener than the game has it.
        inline void boxScrape(LogicWorld &w, int index)
        {
            LogicState &state = w.states[index];
            if (state.base[0] > 0 || state.bits == 0 || w.heard == nullptr)
                return;
            state.base[0] = 700;
            w.effectSeed = w.effectSeed * 1664525u + 1013904223u;
            const MoverHull &hull = w.movers[w.records[index].brush];
            const fx from[3] = {(hull.mins[0] + hull.maxs[0]) / 2, (hull.mins[1] + hull.maxs[1]) / 2, hull.mins[2]};
            const int which = static_cast<int>((w.effectSeed >> 12) % 3);
            w.heard->add(which == 0 ? CommonSound::PushBox1 : (which == 1 ? CommonSound::PushBox2 : CommonSound::PushBox3),
                         from, 64, kRadiusLarge);
        }

        /// A box no faster than its top speed, its direction kept.
        [[gnu::noinline]] inline void boxLimit(const LogicRecord &record, fx *v)
        {
            const fx flat[3] = {v[0], v[1], 0};
            const fx speed = fxLength(flat);
            const fx top = static_cast<fx>(record.extra[2]);
            if (speed > top && speed > 0)
            {
                v[0] = static_cast<fx>((static_cast<std::int64_t>(v[0]) * top) / speed);
                v[1] = static_cast<fx>((static_cast<std::int64_t>(v[1]) * top) / speed);
            }
        }

        /// How far into water a box is, as the game's FL_FLOAT has it: its
        /// level (0 dry, 1 its foot wet, 3 its middle) and the depth of its
        /// foot below the surface, which is found by halving, six times, the
        /// part of it the surface is in.
        inline int boxInWater(const LogicWorld &w, int brush, fx *depth)
        {
            *depth = 0;
            if (w.world == nullptr)
                return 0;
            const MoverHull &hull = w.movers[brush];
            const fx middle[3] = {(hull.mins[0] + hull.maxs[0]) / 2, (hull.mins[1] + hull.maxs[1]) / 2,
                                  (hull.mins[2] + hull.maxs[2]) / 2};
            const fx foot[3] = {middle[0], middle[1], hull.mins[2] + kFxOne};
            if (!isLiquid(pointContents(*w.world, foot)))
                return 0;
            const int level = isLiquid(pointContents(*w.world, middle)) ? 3 : 1;
            const fx top[3] = {middle[0], middle[1], hull.maxs[2]};
            const fx start = hull.mins[2] - middle[2];
            if (level == 3 && pointContents(*w.world, top) == kContentsWater)
            {
                *depth = hull.maxs[2] - hull.mins[2];
                return level;
            }
            fx out = level == 3 ? hull.maxs[2] - middle[2] : 0, in = level == 3 ? 0 : start, offset = 0;
            for (int n = 0; n < 6; ++n)
            {
                offset = (out - in) / 2 + in;
                const fx at[3] = {middle[0], middle[1], middle[2] + offset};
                (pointContents(*w.world, at) == kContentsWater ? in : out) = offset;
            }
            *depth = offset - start;
            return level;
        }

        /// Another box met side on is shoved on, as the game's pushable is
        /// by anything that touches it: a quarter of the speed along the
        /// floor of the one that meets it, up to its own top speed. (It moves
        /// on its own tick; the one that met it stops at it, as it did.)
        [[gnu::noinline]] inline void boxShoveOn(LogicWorld &w, int brush, const fx *v)
        {
            // (The list is made: the trace that met it made it.)
            for (int n = 0; n < w.pushableCount; ++n)
            {
                const int other = w.pushables[n];
                if (w.records[other].brush != brush)
                    continue;
                fx *shoved = w.states[other].travel;
                shoved[0] += v[0] / 4;
                shoved[1] += v[1] / 4;
                boxLimit(w.records[other], shoved);
                return;
            }
        }

        /// A box at rest is looked at again every half second; the first
        /// time, after a part of it of its own (its record's), from 1 to 466
        /// ms, so that a map's boxes do not all look on one frame.
        constexpr std::int32_t boxLookOffset(int index) { return 1 + ((index * 7) & 15) * 31; }

        /// What brush `brush` carries whatever stands on it at, if it is a
        /// conveyor that runs (units a second, Q12): into `out`. False, and
        /// `out` untouched, if it carries nothing.
        HL_FULL_APART bool conveyorCarry(const LogicWorld &w, int brush, fx *out)
#if HL_FULL_HAS_BODY
        {
            if (brush < 0 || brush >= w.brushCount)
                return false;
            const std::uint16_t r = w.brushes[brush].logic;
            if (r == kNoLogic || r >= w.recordCount)
                return false;
            const LogicRecord &record = w.records[r];
            const LogicState &state = w.states[r];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::Conveyor) || (record.extra[0] & 1) || state.dead ||
                !w.brushStates[brush].active)
                return false;
            const int way = (state.bits & 1) ? -1 : 1;
            for (int a = 0; a < 3; ++a)
                out[a] = record.move[a] * way;
            return true;
        }
#else
        ;
#endif

#ifndef HLDS_CHILD
        /// How box `box` and brush `by`, which holds it up or in, stand: the
        /// same number for as long as neither moves, turns, or comes or goes.
        /// 0, never the same, for a conveyor, which may start to run under
        /// it with nothing of that to see.
        [[gnu::noinline]] inline std::uint32_t boxHeldAs(const LogicWorld &w, int box, int by)
        {
            if (by < 0 || by >= w.brushCount)
                return 0;
            const std::uint16_t r = w.brushes[by].logic;
            if (r != kNoLogic && r < w.recordCount && w.records[r].kind == static_cast<std::uint8_t>(LogicKind::Conveyor))
                return 0;
            const BrushState &on = w.brushStates[by];
            std::uint32_t sum = (on.active ? 2u : 0u) | (w.movers[by].solid ? 4u : 0u);
            for (int a = 0; a < 3; ++a)
            {
                sum = (sum ^ static_cast<std::uint32_t>(on.pos[a])) * 0x01000193u;
                sum = (sum ^ on.angles[a]) * 0x01000193u;
                sum = (sum ^ static_cast<std::uint32_t>(w.brushStates[box].pos[a])) * 0x01000193u;
            }
            return sum | 1u;
        }
#endif

        inline void pushableTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (record.brush == kNoBrush || !w.brushStates[record.brush].active)
                return;
            const int brush = record.brush;
            fx *v = state.travel;
            // (Only one that floats is looked at for water: `speed`. And only
            // once it is known to be more than at rest -- below -- unless the
            // player is on it or at it now, for whom the water counts first.)
            fx depth = 0;
#if HLDS_WITH(DECAY)
            // (Decay's other player pushes it too, and stands on it.)
            PlayerState *const partner = w.coop.value.partner;
            const bool byPartner = partner != nullptr && partner->touchedMover == brush;
            const bool atIt = player.groundMover == brush || player.touchedMover == brush || byPartner ||
                              (partner != nullptr && partner->groundMover == brush);
#else
            constexpr bool byPartner = false;
            const bool atIt = player.groundMover == brush || player.touchedMover == brush;
#endif
            int wet = record.speed > 0 && atIt ? boxInWater(w, brush, &depth) : 0;

            // The shove: the player's own speed along the floor, added to the
            // box's, up to the fastest it can go. Only from someone with
            // their feet on the ground, or swimming at one afloat (a tenth of
            // it then), and not from someone standing on it -- who, jumping
            // off one afloat, sends it down a little.
            if (state.base[0] > 0)
                state.base[0] -= ms; // (until its scrape may be heard again)
            const auto shove = [&](const PlayerState &by, bool pulling)
            {
                if (by.groundMover == brush && by.onGround && wet > 0)
                    v[2] += by.velocity[2] / 10;
                if (by.touchedMover == brush && (by.onGround || wet > 0) && by.groundMover != brush && !pulling)
                {
                    if (by.touchVelocity[0] != 0 || by.touchVelocity[1] != 0)
                        boxScrape(w, index);
                    v[0] += by.onGround ? by.touchVelocity[0] : by.touchVelocity[0] / 10;
                    v[1] += by.onGround ? by.touchVelocity[1] : by.touchVelocity[1] / 10;
                    boxLimit(record, v);
                    // (The game's CPushable::Move gives the pusher the box's
                    // speed too, but the engine puts back the speed the player's
                    // move ended with once the touches are done: the pusher keeps
                    // their own, stopped by the box's face, and so stops when
                    // they stop pushing.)
                }
            };
            shove(player, w.useHeldAtTouch.value);
#if HLDS_WITH(DECAY)
            if (partner != nullptr)
                shove(*partner, false); // (one they pull is not said to be touched)
#endif

            // At rest on a floor with nobody at it, there is nothing to work
            // out: the floor is looked at again only twice a second (it may
            // be something that breaks). state.speed counts down to that.
            // The same for one wedged where it is (3, below).
            // (A map's boxes all come to rest on its first frame: each first
            // waits a part of the half second of its own, so that they do not
            // all look on the same frame from then on -- a dozen looks at
            // once, every half second, on ba_canal1.)
            // (On a brush, or held against one's side with nowhere to fall:
            // the same, for as long as that brush stands as it did --
            // base[1], one more than which; base[2], how: boxHeldAs. Ten
            // crates of dy_uplink, two of them so, took 3.7 ms a frame.)
#ifndef HLDS_CHILD
            const bool held = state.base[1] != 0 && state.bits != 1 && state.bits != 3 &&
                              boxHeldAs(w, brush, state.base[1] - 1) == static_cast<std::uint32_t>(state.base[2]) &&
                              !playerInsideBrush(w, player, brush);
#else
            constexpr bool held = false;
#endif
            if ((state.bits == 1 || state.bits == 3 || held) && v[0] == 0 && v[1] == 0 && v[2] == 0 &&
                player.touchedMover != brush && !byPartner)
            {
                if (state.speed == 0)
                {
                    state.speed = boxLookOffset(index);
                    return;
                }
                state.speed -= ms;
                if (state.speed > 0)
                    return;
                state.speed = 500;
                // Wedged, and still in the world's solid where it is: only a
                // touch or a shove can move it (the world does not), so that
                // is all there is to know -- not its floor and its move
                // traced again, a box's corners each, for the same answer.
                // (Wedged against something that moves, it fits the world:
                // looked at in full.)
                if (state.bits == 3)
                {
                    fx middle[3];
                    boxMiddle(w, brush, record.extra[3] != 0, middle);
                    if (!boxFits(w, brush, record.extra[3] != 0, middle))
                        return;
                }
            }
#ifndef HLDS_CHILD
            state.base[1] = 0;
            const auto heldBy = [&](int by)
            {
                const std::uint32_t as = boxHeldAs(w, brush, by);
                state.base[1] = as != 0 ? by + 1 : 0;
                state.base[2] = static_cast<fx>(as);
            };
#endif
            if (record.speed > 0 && !atIt)
                wet = boxInWater(w, brush, &depth);
            // (At rest on the world when last looked at: see byCorner.)
            const bool onWorld = state.bits == 1;

            const bool crouched = record.extra[3] != 0;
            const Brush &built = w.brushes[brush];
            // The box moves as itself, through the world AND what else is
            // solid in it -- the lift it is delivered on, the fence round
            // it, a door, another box -- but not through itself.
            auto trace = [&](const fx *from, const fx *to) { return boxTrace(w, brush, crouched, from, to); };

            // The player is in it (carried into it, set down on it by a
            // load, stood up into it): one of the two gets out of the other
            // -- the box, by the shortest way, as far as it can go; and the
            // player the rest of the way.
            if (playerInsideBrush(w, player, brush))
            {
                const MoverHull &hull = w.movers[brush];
                const fx half = fxFromInt(16);
                const fx out[4] = {hull.maxs[0] - (player.origin[0] - half), (player.origin[0] + half) - hull.mins[0],
                                   hull.maxs[1] - (player.origin[1] - half), (player.origin[1] + half) - hull.mins[1]};
                int way = 0;
                for (int k = 1; k < 4; ++k)
                    way = out[k] < out[way] ? k : way;
                fx delta[3] = {0, 0, 0};
                delta[way >> 1] = (way & 1) ? out[way] + fxFromInt(1) : -(out[way] + fxFromInt(1));
                fx middle[3];
                boxMiddle(w, brush, crouched, middle);
                const fx to[3] = {middle[0] + delta[0], middle[1] + delta[1], middle[2]};
                const Trace gone = trace(middle, to);
                const fx *at = w.brushStates[brush].pos;
                const fx went[3] = {gone.endPos[0] - middle[0], gone.endPos[1] - middle[1], 0};
                const fx there[3] = {at[0] + went[0], at[1] + went[1], at[2]};
                if (!gone.startSolid)
                    logicMoveBrushTo(w, brush, there);
                if (playerInsideBrush(w, player, brush))
                {
                    const fx rest[3] = {-(delta[0] - (gone.startSolid ? 0 : went[0])),
                                        -(delta[1] - (gone.startSolid ? 0 : went[1])), 0};
                    pushPlayer(w, player, brush, rest);
                }
                v[0] = v[1] = 0;
                state.bits = 0; // (looked at again from here)
            }

            const fx *pos = w.brushStates[brush].pos;
            fx middle[3];
            boxMiddle(w, brush, crouched, middle);
            const fx was[3] = {middle[0], middle[1], middle[2]};

            // Is there floor under it? Looked for from a little above where
            // it is: a floor that is itself coming up (a lift) is then found
            // on top of where it was, and the box goes up with it, instead of
            // being found already inside and fallen through.
            const fx under[3] = {middle[0], middle[1], middle[2] - fxFromInt(2)};
            const fx above[3] = {middle[0], middle[1], middle[2] + fxFromInt(8)};
            Trace floor = boxTrace(w, brush, crouched, above, under, true);
            // (No room above it to look from -- or something upright stops the
            // look where it starts: another box it is set against, as two of
            // c1a3a's are, 2 units into each other. Then from where it is.
            // Found there, it rests, as the game's does; not found, it would
            // fall every frame onto the floor it stands on, never at rest and
            // traced in full each time. And one whose large hull is in a
            // brush's where it is, as c1a0's chair is in the monitor's by it,
            // is in it up there as well: that is no floor to be raised to,
            // or it goes up a look at a time till it stands on top.)
            if (floor.startSolid ||
                (floor.fraction == 0 && (floor.normal[2] < kFloorNormalZ || w.world->largeBrushes)))
                floor = trace(middle, under);
            // (On it, not over it: one with floor a little way under it falls
            // to it -- as one does, picked up a unit when it is spawned.)
            bool resting = !floor.startSolid && floor.fraction < kFractionOne &&
                           floor.normal[2] >= kFloorNormalZ && floor.endPos[2] >= middle[2] - fxFromInt(1) / 16;
            // ... or, going along, as the engine has it after a move
            // (SV_Physics_Step): on the ground while a point a unit under any
            // corner of its bounds, as it is met, is in the world's solid. So
            // a box pushed over an edge stands till its last corner is past
            // it -- not till the hull its size picks is, a unit or two sooner.
            // And still, once on the ground so: the engine moves a box on the
            // ground with no speed not at all, nor looks for its floor again
            // (of1a4b's cart, stopped with its hull's point just off the
            // rail it was pushed along, stays where it is).
            // (The world only: a point in a brush entity is not asked. Not
            // afloat, where the water has its say.)
            bool byCorner = false;
            if (!resting && wet == 0 && (v[0] != 0 || v[1] != 0 || onWorld) && moverIsBox(w.movers[brush]))
            {
                const MoverHull &met = w.movers[brush];
                for (int corner = 0; corner < 4 && !byCorner; ++corner)
                {
                    const fx p[3] = {(corner & 1) ? met.maxs[0] : met.mins[0], (corner & 2) ? met.maxs[1] : met.mins[1],
                                     met.mins[2] - kFxOne};
                    byCorner = pointContents(*w.world, p) == kContentsSolid;
                }
                resting = byCorner;
            }
            // (1: at rest on the world, which stays where it is; 2: on
            // something that may move, which has to be watched; 3, set by the
            // move below: wedged in the world, nowhere to go. On by a corner,
            // the world's: the probe found no floor to be raised to.)
            state.bits = resting ? (!byCorner && floor.mover >= 0 ? 2 : 1) : 0;
            bool raised = false;
            if (resting)
            {
                if (!byCorner && floor.endPos[2] > middle[2] + kDistEpsilon)
                {
                    middle[2] = floor.endPos[2];
                    raised = true;
                }
                if (v[2] < 0)
                    v[2] = 0;
                // The floor's friction, as it slows the player.
                const fx flat[3] = {v[0], v[1], 0};
                const fx speed = fxLength(flat);
                if (speed > 0)
                {
                    // (Its first slide is not slowed, and from then on is:
                    // the game's pev->friction, 0 from its spawn, made 1 by
                    // the engine's first step with it -- LogicState::phase,
                    // reused for a pushable.)
                    const int friction = state.phase != 0 ? 0 : 4;
                    state.phase = 0;
                    const fx control = speed < fxFromInt(100) ? fxFromInt(100) : speed;
                    const fx drop = static_cast<fx>((static_cast<std::int64_t>(control) * friction * ms) / 1000);
                    const fx left = speed > drop ? speed - drop : 0;
                    v[0] = static_cast<fx>((static_cast<std::int64_t>(v[0]) * left) / speed);
                    v[1] = static_cast<fx>((static_cast<std::int64_t>(v[1]) * left) / speed);
                }
            }
            else if (wet < 2)
            {
                // (Its foot only in water, it falls as if it weren't: the
                // game adds gravity for that, and again for the float below.)
                v[2] -= fxTimesMs(fxFromInt(800), ms);
            }
            // Afloat: gravity, and the water's lift, as deep as it is in it
            // times its buoyancy. At the surface its bobbing dies away within
            // half a second or so, as the game's does (4 a second, the
            // water's friction on the player); under it, it comes up as fast
            // as the lift takes it (c2a3's barrels, let out of their cage).
            // On the bottom, a lift too weak to raise it does nothing.
            if (wet > 0)
            {
                const fx lift = fxMul(depth, record.speed) - fxFromInt(800);
                if (!resting || lift > 0)
                    v[2] += fxTimesMs(lift, ms);
                if (depth < fxFromInt(built.maxs[2] - built.mins[2]))
                    v[2] -= static_cast<fx>((static_cast<std::int64_t>(v[2]) * 4 * ms) / 1000);
            }
            // On a conveyor that runs, it is carried along as the player is:
            // the engine's base velocity, which is not its own speed and is
            // not slowed by friction (ba_canal2's canal floor takes the
            // crates that drop into it down the canal).
            fx carry[3] = {0, 0, 0};
            if (fullGuest() && resting && !byCorner && floor.mover >= 0)
                conveyorCarry(w, floor.mover, carry);
            if (v[0] == 0 && v[1] == 0 && v[2] == 0 && !raised && carry[0] == 0 && carry[1] == 0 && carry[2] == 0)
            {
#ifndef HLDS_CHILD
                if (state.bits == 2)
                    heldBy(floor.mover);
#endif
                return;
            }
            for (int a = 0; a < 3; ++a)
                v[a] += carry[a];

            // The move, sliding along what it meets: twice is enough for a
            // box on a floor against a wall.
            fx at[3] = {middle[0], middle[1], middle[2]};
            int against = -1; // (the brush that stopped it)
            std::int32_t left = ms;
            for (int bump = 0; bump < 2 && left > 0; ++bump)
            {
                const fx to[3] = {
                    at[0] + static_cast<fx>((static_cast<std::int64_t>(v[0]) * left) / 1000),
                    at[1] + static_cast<fx>((static_cast<std::int64_t>(v[1]) * left) / 1000),
                    at[2] + static_cast<fx>((static_cast<std::int64_t>(v[2]) * left) / 1000)};
                const Trace tr = trace(at, to);
                if (tr.startSolid || tr.allSolid)
                {
                    // Wedged where the map put it -- a little into the
                    // world's floor or a wall, as some of the game's are --
                    // and only falling, nobody pushing: it stays, as it
                    // would, but is looked at again twice a second, as one
                    // at rest is, not every frame for nothing (each look, a
                    // box's corners traced: dozens of traces). A touch or a
                    // shove looks at once.
                    if (!resting && v[0] == 0 && v[1] == 0 && bump == 0)
                    {
                        state.bits = 3;
                        // (Its next look 500 ms on -- or, the first time, in
                        // its own part of the half second.)
                        state.speed = state.speed > 0 ? 500 : boxLookOffset(index);
                    }
                    v[0] = v[1] = v[2] = 0;
                    break;
                }
                // (Stopped by something upright, it stays stopped: the
                // engine moves a box as it flies (SV_FlyMove), with no step
                // up, so it never climbs even a lip of a few units --
                // ba_canal1b's crate, pushed into the raised floor by the
                // pit, stays below it.)
                for (int a = 0; a < 3; ++a)
                    at[a] = tr.endPos[a];
                if (tr.fraction >= kFractionOne)
                    break;
                against = tr.mover;
                if (tr.mover >= 0 && tr.mover != brush && tr.normal[2] == 0)
                    boxShoveOn(w, tr.mover, v);
                // Take away the part of the velocity that goes into what was
                // hit.
                std::int64_t into = 0;
                for (int a = 0; a < 3; ++a)
                    into += static_cast<std::int64_t>(v[a]) * tr.normal[a];
                into >>= kNormalShift;
                for (int a = 0; a < 3; ++a)
                    v[a] -= static_cast<fx>((into * tr.normal[a]) >> kNormalShift);
                left = static_cast<std::int32_t>(
                    (static_cast<std::int64_t>(left) * (kFractionOne - tr.fraction)) >> kFractionShift);
            }
            for (int a = 0; a < 3; ++a)
                v[a] -= carry[a];
            // (Where it has come to is somewhere it can be -- or, having
            // been somewhere it could, it stays there.)
            if (!boxFits(w, brush, crouched, at) && boxFits(w, brush, crouched, was))
            {
                v[0] = v[1] = 0;
                if (v[2] > 0)
                    v[2] = 0;
                return;
            }
            fx moved[3];
            for (int a = 0; a < 3; ++a)
                moved[a] = pos[a] + (at[a] - was[a]);
            // It carries whoever stands on it, and does not move into the
            // player: blocked, it stops -- and does not go on gathering
            // speed while it is held up.
            if (!moveBrush(w, player, brush, moved))
                v[0] = v[1] = v[2] = 0;
#ifndef HLDS_CHILD
            // (It went nowhere, and has no speed: held where it is.)
            if (!resting && against >= 0 && v[0] == 0 && v[1] == 0 && v[2] == 0 && at[0] == was[0] && at[1] == was[1] &&
                at[2] == was[2])
                heldBy(against);
#endif
        }

        /// A box shoved by `delta` by something else that moves (a door, a
        /// lift, a train it stands on): as far as it can go. True if it
        /// went anywhere.
        inline bool boxShove(LogicWorld &w, PlayerState &player, int record, const fx *delta)
        {
            const int brush = w.records[record].brush;
            const bool crouched = w.records[record].extra[3] != 0;
            fx middle[3];
            boxMiddle(w, brush, crouched, middle);
            const fx to[3] = {middle[0] + delta[0], middle[1] + delta[1], middle[2] + delta[2]};
            const Trace tr = boxTrace(w, brush, crouched, middle, to);
            if (tr.startSolid || tr.allSolid ||
                (!boxFits(w, brush, crouched, tr.endPos) && boxFits(w, brush, crouched, middle)))
                return false;
            const fx *pos = w.brushStates[brush].pos;
            const fx moved[3] = {pos[0] + (tr.endPos[0] - middle[0]), pos[1] + (tr.endPos[1] - middle[1]),
                                 pos[2] + (tr.endPos[2] - middle[2])};
            if (moved[0] == pos[0] && moved[1] == pos[1] && moved[2] == pos[2])
                return false;
            w.states[record].bits = 0; // (its footing is looked at again)
            return moveBrush(w, player, brush, moved);
        }

        /// trigger_push `index`, for the boxes in it (CTriggerPush::Touch is
        /// anyone's): once, its speed added to theirs; otherwise their base
        /// velocity while they are in it -- here, moved by it this frame, as
        /// far as they can go. (ba_canal2's canal: pushes off its walls and
        /// down onto its conveyors.)
        inline void pushBoxes(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
#if HLDS_WITH(DECAY)
            if (w.coop.value.guest)
                return; // (the host's to move)
#endif
            pushableList(w);
            if (w.pushableCount <= 0 || !logicMasterAllows(w, index))
                return;
            for (int n = 0; n < w.pushableCount; ++n)
            {
                const int box = w.pushables[n];
                if (!boxInVolume(w, box, record))
                    continue;
                // (Pushed down while at rest on its floor, it goes nowhere:
                // not traced for it. The shaft over ba_canal2's canal holds
                // seven crates in such a push.)
                if (record.move[0] == 0 && record.move[1] == 0 && record.move[2] <= 0 && w.states[box].bits != 0 &&
                    !(record.flags & kLogicFireOnce))
                    continue;
                if (record.flags & kLogicFireOnce)
                {
                    for (int a = 0; a < 3; ++a)
                        w.states[box].travel[a] += record.move[a];
                    w.states[box].bits = 0;
                    continue;
                }
                const fx delta[3] = {static_cast<fx>((static_cast<std::int64_t>(record.move[0]) * ms) / 1000),
                                     static_cast<fx>((static_cast<std::int64_t>(record.move[1]) * ms) / 1000),
                                     static_cast<fx>((static_cast<std::int64_t>(record.move[2]) * ms) / 1000)};
                boxShove(w, player, box, delta);
            }
        }
    } // namespace detail

    // ------------------------------------------------------------------ the tram

    namespace detail
    {
        inline constexpr MoveState kCarried = MoveState::GoingDown; ///< a track train on a platform

        inline bool nodeOpen(const LogicWorld &w, std::uint16_t node, bool move)
        {
            if (node == kNoCorner)
                return false;
            return !move || w.cornerState == nullptr || !(w.cornerState[node] & kNodeOff);
        }

        /// Where the track goes on from `node`: onto its branch if it has
        /// been switched there (not a branch that is only the way back),
        /// else to its next.
        inline std::uint16_t trackNext(const LogicWorld &w, std::uint16_t node)
        {
            const PathCorner &here = w.corners[node];
            if (here.alt != kNoCorner && !(here.flags & kCornerAltReverse) && w.cornerState != nullptr &&
                (w.cornerState[node] & kNodeAlt))
                return here.alt;
            return here.next;
        }

        inline void nodeSwitch(LogicWorld &w, std::uint16_t node, bool on)
        {
            if (node == kNoCorner || w.cornerState == nullptr)
                return;
            if (on)
                w.cornerState[node] &= static_cast<std::uint8_t>(~kNodeOff);
            else
                w.cornerState[node] |= kNodeOff;
        }

        /// The point `dist` further along the track from `p`, which is on the
        /// stretch that leaves `node`. Returns the node whose stretch that
        /// point is on, or kNoCorner if the track ends first (and `p` is then
        /// as far as it goes). `move` is whether a switched-off node ends the
        /// track: it does for where the train GOES, not for which way it
        /// looks. This is the game's CPathTrack::LookAhead, forwards.
        inline std::uint16_t trackAhead(const LogicWorld &w, std::uint16_t node, fx *p, fx dist,
                                        bool move)
        {
            const fx whole = dist;
            std::uint16_t at = node;
            for (int guard = 0; dist > 0 && guard < 256; ++guard)
            {
                const std::uint16_t next = trackNext(w, at);
                if (!nodeOpen(w, next, move))
                {
                    // The end of the track. For where the train LOOKS, the
                    // track is taken to run straight on from its last stretch
                    // -- or a train resting at the end would have no way to
                    // face.
                    for (int prev = 0; prev < w.cornerCount && !move; ++prev)
                    {
                        if (trackNext(w, static_cast<std::uint16_t>(prev)) != at)
                            continue;
                        const fx dir[3] = {w.corners[at].pos[0] - w.corners[prev].pos[0],
                                           w.corners[at].pos[1] - w.corners[prev].pos[1],
                                           w.corners[at].pos[2] - w.corners[prev].pos[2]};
                        const fx length = fxLength(dir);
                        for (int a = 0; a < 3 && length > 0; ++a)
                            p[a] += static_cast<fx>((static_cast<std::int64_t>(dir[a]) * dist) /
                                                    length);
                        break;
                    }
                    return kNoCorner;
                }
                const fx *to = w.corners[next].pos;
                const fx dir[3] = {to[0] - p[0], to[1] - p[1], to[2] - p[2]};
                const fx length = fxLength(dir);
                if (length == 0 && !nodeOpen(w, trackNext(w, next), move))
                    return dist == whole ? kNoCorner : at; // up against a dead end
                if (length > dist)
                {
                    for (int a = 0; a < 3; ++a)
                        p[a] += static_cast<fx>((static_cast<std::int64_t>(dir[a]) * dist) / length);
                    return at;
                }
                dist -= length;
                for (int a = 0; a < 3; ++a)
                    p[a] = to[a];
                at = next;
            }
            return at;
        }

        /// The node whose stretch leads INTO `node` (its path_track's
        /// "previous"), or kNoCorner: one switched onto a branch that is
        /// the way back, that branch; else whichever leads here now.
        inline std::uint16_t trackPrevious(const LogicWorld &w, std::uint16_t node)
        {
            const PathCorner &here = w.corners[node];
            if (here.alt != kNoCorner && (here.flags & kCornerAltReverse) && w.cornerState != nullptr &&
                (w.cornerState[node] & kNodeAlt))
                return here.alt;
            for (int c = 0; c < w.cornerCount; ++c)
            {
                if (c != node && trackNext(w, static_cast<std::uint16_t>(c)) == node)
                    return static_cast<std::uint16_t>(c);
            }
            return kNoCorner;
        }

        /// trackAhead backwards: the point `dist` further BACK along the
        /// track from `p`, which is on the stretch that leaves `node`.
        /// Returns the node whose stretch it is then on; or kNoCorner if the
        /// track's start comes first, `p` is left there, and `start` says
        /// which node that is.
        inline std::uint16_t trackBehind(const LogicWorld &w, std::uint16_t node, fx *p, fx dist, bool move,
                                         std::uint16_t &start)
        {
            std::uint16_t at = node;
            start = node;
            for (int guard = 0; dist > 0 && guard < 256; ++guard)
            {
                const fx *to = w.corners[at].pos;
                const fx dir[3] = {to[0] - p[0], to[1] - p[1], to[2] - p[2]};
                const fx length = fxLength(dir);
                if (length > dist)
                {
                    for (int a = 0; a < 3; ++a)
                        p[a] += static_cast<fx>((static_cast<std::int64_t>(dir[a]) * dist) / length);
                    return at;
                }
                dist -= length;
                for (int a = 0; a < 3; ++a)
                    p[a] = to[a];
                const std::uint16_t prev = trackPrevious(w, at);
                if (!nodeOpen(w, prev, move))
                {
                    start = at;
                    return kNoCorner;
                }
                at = prev;
            }
            return at;
        }

        /// Whether the player is IN a car: inside the box it was built as,
        /// taken in the car's own space, since it turns.
        inline bool playerAboard(const LogicWorld &w, const PlayerState &player, int index)
        {
            const Brush &built = w.brushes[index];
            fx local[3];
            toMoverSpace(w.movers[index], player.origin, local);
            for (int a = 0; a < 3; ++a)
            {
                if (local[a] < fxFromInt(built.mins[a]) - built.origin[a] ||
                    local[a] > fxFromInt(built.maxs[a]) - built.origin[a])
                    return false;
            }
            return true;
        }

        /// The player is inside what brush `index` is made of: out, by the
        /// shortest of a few ways tried in order -- up first, then sideways,
        /// a little further each time. What a rider is owed when the car
        /// they are in has moved onto them.
        /// Whether the player, where they are, is inside something other than
        /// brush `index`: the world, or another brush. (A trace from inside a
        /// brush passes out of it: the brushes are asked one by one.)
        inline bool playerStuckBesides(LogicWorld &w, const PlayerState &player, int index)
        {
            const bool was = w.movers[index].solid;
            w.movers[index].solid = false;
            moverReachSet(*w.world, index);
            const Trace here = traceAll(*w.world, player.ducked, player.origin, player.origin);
            w.movers[index].solid = was;
            moverReachSet(*w.world, index);
            if (here.startSolid)
                return true;
            for (int m = 0; m < w.brushCount; ++m)
            {
                if (m == index || !w.movers[m].solid || !w.brushStates[m].active)
                    continue;
                // (Only what stands still: what moves too -- a tram's doors,
                // which go after the tram itself each tick -- would hold up
                // what carries them.)
                const std::uint16_t logic = w.brushes[m].logic;
                if (logic != kNoLogic && logic < w.recordCount)
                {
                    const auto kind = static_cast<LogicKind>(w.records[logic].kind);
                    if (kind != LogicKind::Breakable && kind != LogicKind::WallToggle && kind != LogicKind::Pushable)
                        continue;
                }
                if (playerInsideBrush(w, player, m))
                    return true;
            }
            return false;
        }

        inline void pushOutOfBrush(LogicWorld &w, PlayerState &player, int index)
        {
            static constexpr std::int8_t kWays[6][3] = {{0, 0, 1},  {1, 0, 0}, {-1, 0, 0},
                                                        {0, 1, 0},  {0, -1, 0}, {0, 0, -1}};
            const fx from[3] = {player.origin[0], player.origin[1], player.origin[2]};
            for (fx reach = kFxOne / 8; reach <= fxFromInt(8); reach *= 2)
            {
                for (const auto &way : kWays)
                {
                    for (int a = 0; a < 3; ++a)
                        player.origin[a] = from[a] + way[a] * reach;
                    // (Out of it, and into nothing else.)
                    if (!playerInsideBrush(w, player, index) && !playerStuckBesides(w, player, index))
                        return;
                }
            }
            for (int a = 0; a < 3; ++a)
                player.origin[a] = from[a];
        }

        /// Put a brush at `pos` turned to `yaw`, taking whoever rides it
        /// along: moved with it, turned round its origin with it, and their
        /// view turned as far.
        ///
        /// A rider goes exactly where the brush goes. They are not traced
        /// through the world on the way (what is inside a car cannot meet
        /// anything the car does not), and where the brush does not turn
        /// they are moved by the very same amount, so that where they stand
        /// in it does not change by a hair however long the ride.
        /// Whoever it is blocked by, or null.
        inline PlayerState *carryBrush(LogicWorld &w, PlayerState &player, int index, const fx *pos,
                                       std::uint16_t yaw)
        {
            const BrushState &state = w.brushStates[index];
            // Standing on it -- or, for a car one rides INSIDE, simply within
            // it: going down a shaft the floor drops away from the feet every
            // frame, and a rider who is "in the air" must not be left behind
            // or turned late.
            bool rider = player.onGround && player.groundMover == index;
            if (!rider && (w.brushes[index].flags & kBrushRoams) && w.movers[index].solid)
                rider = playerAboard(w, player, index);
            const auto turn = static_cast<std::int16_t>(yaw - state.angles[kYaw]);
            const fx stood[3] = {player.origin[0], player.origin[1], player.origin[2]};
            const fx moved[3] = {pos[0] - state.pos[0], pos[1] - state.pos[1], pos[2] - state.pos[2]};
            // (Only what the move itself puts them into: one already a hair
            // into a wall where they stand is not held up by it.)
            // (Not a car one rides inside, turned with it round its own
            // origin: its walls are its own to hold them.)
            const bool checked = rider && w.movers[index].solid && !(w.brushes[index].flags & kBrushRoams);
            const bool stuckBefore = checked && playerStuckBesides(w, player, index);
            if (rider)
            {
                turnRider(w, player, state.pos, turn);
                for (int a = 0; a < 3; ++a)
                    player.origin[a] += pos[a] - state.pos[a];
            }
            const std::uint16_t angles[3] = {0, yaw, 0};
            logicPlaceBrushTurned(w, index, pos, angles);
            if (checked && !stuckBefore)
            {
                // Carried into something (a lift into a ceiling): it cannot
                // take them there, and is blocked by them (SV_PushMove).
                if (playerStuckBesides(w, player, index))
                {
                    for (int a = 0; a < 3; ++a)
                        player.origin[a] = stood[a];
                    if (turn != 0)
                        w.viewTurn -= turn;
                    return &player;
                }
            }
            if (w.movers[index].solid && playerInsideBrush(w, player, index))
            {
                // In its way: shoved as far as it went (SV_PushMove), however
                // fast that is -- and failing that (what it turned into
                // them), nudged out.
                const fx there[3] = {player.origin[0], player.origin[1], player.origin[2]};
                pushPlayer(w, player, index, moved);
                if (playerInsideBrush(w, player, index))
                {
                    for (int a = 0; a < 3; ++a)
                        player.origin[a] = there[a];
                    pushOutOfBrush(w, player, index);
                }
                // Nowhere to put them: it is blocked by them.
                if (playerInsideBrush(w, player, index))
                    return &player;
            }
#if HLDS_WITH(DECAY)
            // (Not a car they ride inside: where they are in it is their own
            // console's.)
            if (w.coop.value.partner != nullptr && !((w.brushes[index].flags & kBrushRoams) && playerAboard(w, *w.coop.value.partner, index)) &&
                partnerCaught(w, index, moved))
            {
                if (rider)
                {
                    for (int a = 0; a < 3; ++a)
                        player.origin[a] = stood[a];
                    if (turn != 0)
                        w.viewTurn -= turn;
                }
                return w.coop.value.partner;
            }
#endif
            return nullptr;
        }

        /// Back where it was (a blocked pusher does not move: SV_PushMove).
        inline void brushPutBack(LogicWorld &w, int index, const fx *pos, std::uint16_t yaw)
        {
            const std::uint16_t angles[3] = {0, yaw, 0};
            logicPlaceBrushTurned(w, index, pos, angles);
        }

        /// The player, in the way of what moves or touching what hurts, is
        /// shoved off it at `speed` (Q12 units a second), away from its
        /// middle.
        inline void shoveFromBrush(LogicWorld &w, PlayerState &player, int index, fx speed)
        {
            const MoverHull &hull = w.movers[index];
            const fx d[3] = {player.origin[0] - (hull.mins[0] + hull.maxs[0]) / 2,
                             player.origin[1] - (hull.mins[1] + hull.maxs[1]) / 2,
                             player.origin[2] - (hull.mins[2] + hull.maxs[2]) / 2};
            const fx length = fxLength(d);
            for (int a = 0; a < 3 && length > 0; ++a)
                player.velocity[a] = static_cast<fx>((static_cast<std::int64_t>(d[a]) * speed) / length);
        }

        /// Which way a track train at `pos` on the stretch leaving `node`
        /// should face. False if the track gives no direction there.
        inline bool trackFacing(const LogicWorld &w, const LogicRecord &record, std::uint16_t node,
                                const fx *pos, std::uint16_t &yaw)
        {
            const fx height = static_cast<fx>(record.extra[1]);
            fx wheels = static_cast<fx>(record.extra[0]);
            if (wheels <= 0)
                wheels = fxFromInt(100);
            fx front[3] = {pos[0], pos[1], pos[2] - height};
            trackAhead(w, node, front, wheels, false);
            const fx dx = front[0] - pos[0];
            const fx dy = front[1] - pos[1];
            if (dx == 0 && dy == 0)
                return false;
            // "The train actually points west": its front is its -X.
            yaw = static_cast<std::uint16_t>(fxAtan2Turns(dy, dx) + 32768);
            return true;
        }

        /// A track train's LogicState::phase: the player has its controls.
        inline constexpr std::int32_t kTrainDriven = 1;
        /// ... and, from bit 4, what the display shows of how it goes (the
        /// player's m_iTrain): set as they take the controls and at each
        /// press, not as the train goes -- one at a dead end still shows the
        /// speed it was asked for.
        inline constexpr int kTrainShownShift = 4;
        inline constexpr std::int32_t kTrainShownMask = 7 << kTrainShownShift;

        /// TrainSpeed (player.cpp): which of the display's pictures `speed`
        /// of `whole` is -- the game's frames of sprites/640_train.spr: 0
        /// stopped, 1 to 3 slow to fast, 4 backwards.
        inline int trainPicture(fx speed, fx whole)
        {
            if (speed < 0)
                return 4;
            if (speed == 0)
                return 0;
            const std::int64_t hundredths = (static_cast<std::int64_t>(speed) * 100) / (whole > 0 ? whole : 1);
            return hundredths < 33 ? 1 : (hundredths < 66 ? 2 : 3);
        }
        inline void trainShow(LogicWorld &w, int index)
        {
            LogicState &state = w.states[index];
            state.phase = (state.phase & ~kTrainShownMask) |
                          (trainPicture(state.speed, w.records[index].speed) << kTrainShownShift);
        }

        /// It sets off: its start, as loud as its engine (UpdateSound,
        /// ttrain_start1; the engine itself is Sound.arm.cpp's loop).
        inline void trainStarts(LogicWorld &w, int index)
        {
            const LogicRecord &record = w.records[index];
            if (w.heard == nullptr || record.brush == kNoBrush)
                return;
            const MoverHull &hull = w.movers[record.brush];
            const fx at[3] = {(hull.mins[0] + hull.maxs[0]) / 2, (hull.mins[1] + hull.maxs[1]) / 2,
                              (hull.mins[2] + hull.maxs[2]) / 2};
#if HLDS_WITH(HUNGER)
            // (They Hunger's train may have a start of its own: its sound's
            // "locked".)
            if (w.sounds != nullptr && w.sounds[index].locked != kNoSound)
            {
                w.heard->add(w.sounds[index].locked, at, moverVolume(record), kRadiusLarge);
                return;
            }
#endif
            w.heard->add(CommonSound::TrainStart, at, moverVolume(record), kRadiusLarge);
        }

        /// It has come to a stop: its brakes (its engine is the sound loop's
        /// to stop: Sound.arm.cpp keeps it going for as long as it moves).
        inline void trainBrakes(LogicWorld &w, int index)
        {
            const LogicRecord &record = w.records[index];
            if (w.heard == nullptr || w.sounds == nullptr || w.sounds[index].stop == kNoSound ||
                record.brush == kNoBrush)
                return;
            const MoverHull &hull = w.movers[record.brush];
            const fx at[3] = {(hull.mins[0] + hull.maxs[0]) / 2, (hull.mins[1] + hull.maxs[1]) / 2,
                              (hull.mins[2] + hull.maxs[2]) / 2};
            w.heard->add(w.sounds[index].stop, at, moverVolume(record), kRadiusLarge);
        }

        /// CFuncTrackTrain::Blocked: one who rides it is lifted (as much as
        /// its speed, up to 50); anyone else is shoved off at its "dmg", and
        /// crushed by as much.
        inline void trackTrainBlocked(LogicWorld &w, PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            const LogicState &state = w.states[index];
            if (player.onGround && player.groundMover == static_cast<int>(record.brush))
            {
                fx lift = state.speed < 0 ? -state.speed : state.speed;
                if (lift > fxFromInt(50))
                    lift = fxFromInt(50);
                if (player.velocity[2] == 0)
                    player.velocity[2] += lift;
                return;
            }
            shoveFromBrush(w, player, record.brush, fxFromInt(record.damage));
            if (record.damage > 0)
                logicHurt(player, record.damage, 0, kDmgCrush);
        }

        inline void trackTrainTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            const auto node = static_cast<std::uint16_t>(state.bits);
            if (record.brush == kNoBrush || state.move == kCarried || state.speed == 0 ||
                node == kNoCorner)
                return;
            const fx height = static_cast<fx>(record.extra[1]);
            const BrushState &brush = w.brushStates[record.brush];
            const fx pos[3] = {brush.pos[0], brush.pos[1], brush.pos[2]};

            // Where it will be a tenth of a second on, along the track: it
            // heads for that, covering this tick's share of the tenth. (Driven
            // backwards, back along it.)
            const bool backwards = state.speed < 0;
            fx ahead[3] = {pos[0], pos[1], pos[2] - height};
            std::uint16_t start = node;
            const std::uint16_t next = backwards ? trackBehind(w, node, ahead, -state.speed / 10, true, start)
                                                 : trackAhead(w, node, ahead, state.speed / 10, true);
            ahead[2] += height;

            if (next == kNoCorner)
            {
                // The track ends. On to the end of it at the speed it had,
                // and there it stops and says so.
                const fx left[3] = {ahead[0] - pos[0], ahead[1] - pos[1], ahead[2] - pos[2]};
                const fx distance = fxLength(left);
                const fx step = fxTimesMs(backwards ? -state.speed : state.speed, ms);
                if (distance > step && step > 0)
                {
                    fx to[3];
                    for (int a = 0; a < 3; ++a)
                        to[a] = pos[a] + static_cast<fx>((static_cast<std::int64_t>(left[a]) * step) /
                                                         distance);
                    if (PlayerState *by = carryBrush(w, player, record.brush, to, brush.angles[kYaw]))
                    {
                        brushPutBack(w, record.brush, pos, brush.angles[kYaw]);
                        trackTrainBlocked(w, *by, index);
                    }
                    return;
                }
                if (PlayerState *by = carryBrush(w, player, record.brush, ahead, brush.angles[kYaw]))
                {
                    brushPutBack(w, record.brush, pos, brush.angles[kYaw]);
                    trackTrainBlocked(w, *by, index);
                    return;
                }
                state.speed = 0;
                trainBrakes(w, index);
                std::uint16_t last = node;
                for (int guard = 0; guard < 256 && !backwards && nodeOpen(w, trackNext(w, last), true); ++guard)
                    last = trackNext(w, last);
                if (backwards)
                    last = start;
                state.bits = last;
                logicFire(w, player, w.corners[last].netName, index, kUseToggle, 0);
                return;
            }

            std::uint16_t yaw = brush.angles[kYaw];
            std::uint16_t want = yaw;
            // Ten times the error a second, as the game turns it.
            const std::int32_t share = ms >= 100 ? 1000 : ms * 10; // thousandths of the way
            if (trackFacing(w, record, node, pos, want))
            {
                const auto error = static_cast<std::int16_t>(want - yaw);
                yaw = static_cast<std::uint16_t>(yaw + (error * share) / 1000);
            }
            fx to[3];
            for (int a = 0; a < 3; ++a)
                to[a] = pos[a] + static_cast<fx>(
                                     (static_cast<std::int64_t>(ahead[a] - pos[a]) * share) / 1000);
            if (PlayerState *by = carryBrush(w, player, record.brush, to, yaw))
            {
                brushPutBack(w, record.brush, pos, brush.angles[kYaw]);
                trackTrainBlocked(w, *by, index);
                return;
            }

            if (next != node)
            {
                // Onto the next stretch: its node has things to say -- going
                // backwards, the node it has just gone back past.
                state.bits = next;
                const std::uint16_t said = backwards ? node : next;
                const PathCorner &passed = w.corners[said];
                const bool spent = w.cornerState != nullptr && (w.cornerState[said] & kNodeSpent);
                if (passed.flags & kCornerDisableTrain)
                {
                    state.running = true; // from here on the track drives it
                    state.phase &= ~kTrainDriven;
                }
                if (((record.flags & kLogicSelfDriven) || state.running) && passed.speed != 0)
                {
                    if (state.speed == 0)
                        trainStarts(w, index);
                    state.speed = passed.speed;
                }
                if (passed.fireTarget != 0 && !spent)
                {
                    if ((passed.flags & kCornerFireOnce) && w.cornerState != nullptr)
                        w.cornerState[said] |= kNodeSpent;
                    logicFire(w, player, passed.fireTarget, index, kUseToggle, 0);
                }
            }
        }

        /// The track node nearest `pos` (the train's origin, so `height` above
        /// the track), within 1024 units; kNoCorner if there is none.
        inline std::uint16_t trackNearest(const LogicWorld &w, const fx *pos, fx height)
        {
            std::uint16_t best = kNoCorner;
            fx bestDistance = fxFromInt(1024);
            for (int i = 0; i < w.cornerCount; ++i)
            {
                const fx d[3] = {w.corners[i].pos[0] - pos[0], w.corners[i].pos[1] - pos[1],
                                 w.corners[i].pos[2] + height - pos[2]};
                // Far off on any one axis is far off: and keeps the length's
                // squares inside 64 bits' comfortable half.
                if (d[0] > bestDistance || d[0] < -bestDistance || d[1] > bestDistance ||
                    d[1] < -bestDistance || d[2] > bestDistance || d[2] < -bestDistance)
                    continue;
                const fx distance = fxLength(d);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = static_cast<std::uint16_t>(i);
                }
            }
            return best;
        }

        inline int trackChangeTrain(const LogicWorld &w, const LogicRecord &record)
        {
            if (record.extra[3] == 0 || record.extra[3] > 0xFFFFu)
                return -1;
            for (int i = logicFirstNamed(w, static_cast<std::uint16_t>(record.extra[3])); i >= 0;
                 i = logicNextNamed(w, i))
            {
                if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::TrackTrain))
                    return i;
            }
            return -1;
        }

        // A track change's state, in a door's terms (as saves have it): the
        // top is phase 0; phase is the share of the way down. It is never
        // anywhere else at rest.
        inline constexpr MoveState kLiftAtTop = MoveState::AtBottom;
        inline constexpr MoveState kLiftSinking = MoveState::GoingUp;
        inline constexpr MoveState kLiftAtFoot = MoveState::AtTop;
        inline constexpr MoveState kLiftRising = MoveState::GoingDown;

        /// Which of its track nodes are open, as it is now. A trackchange's
        /// own nodes: the top one only while it is up there, the bottom one
        /// only while it is down; both shut while it moves. An autochange's:
        /// the way on from the end it starts at is shut, that from the
        /// other end open, the end it carries its train to.
        inline void trackChangeNodes(LogicWorld &w, const LogicRecord &record, const LogicState &state)
        {
            const auto top = static_cast<std::uint16_t>(record.extra[1]);
            const auto bottom = static_cast<std::uint16_t>(record.extra[2]);
            if (record.flags & kLogicSelfDriven)
            {
                const bool toTop = (record.flags & kLogicStartOpen) != 0;
                if (top != kNoCorner)
                    nodeSwitch(w, w.corners[top].next, toTop);
                if (bottom != kNoCorner)
                    nodeSwitch(w, w.corners[bottom].next, !toTop);
                return;
            }
            nodeSwitch(w, top, state.move == kLiftAtTop);
            nodeSwitch(w, bottom, state.move == kLiftAtFoot);
        }

        enum class LiftTrain : std::uint8_t
        {
            Safe,     ///< nowhere near: it goes without it
            Blocking, ///< in the way, or moving: it does not go
            Following ///< at rest on it: it goes with it
        };

        /// EvaluateTrain: where its train is, against track node `node` (the
        /// one at the end the lift is at).
        inline LiftTrain trackChangeEvaluate(const LogicWorld &w, int index, std::uint16_t node)
        {
            const LogicRecord &record = w.records[index];
            const int train = static_cast<int>(w.states[index].bits);
            if (node == kNoCorner || train >= w.recordCount || record.brush == kNoBrush ||
                w.records[train].brush == kNoBrush)
                return LiftTrain::Safe;
            const LogicState &riding = w.states[train];
            const auto on = static_cast<std::uint16_t>(riding.bits);
            if (on == kNoCorner ||
                (on != node && w.corners[node].next != on && w.corners[on].next != node))
                return LiftTrain::Safe;
            if (riding.speed != 0)
                return LiftTrain::Blocking;
            const fx *platform = w.brushStates[record.brush].pos;
            const fx *car = w.brushStates[w.records[train].brush].pos;
            const fx apart[3] = {car[0] - platform[0], car[1] - platform[1], 0};
            fx wheels = static_cast<fx>(w.records[train].extra[0]);
            if (wheels <= 0)
                wheels = fxFromInt(100);
            const fx length = fxLength(apart);
            if (length < wheels)
                return LiftTrain::Following;
            if (length > wheels + fxFromInt(150))
                return LiftTrain::Safe;
            return LiftTrain::Blocking;
        }

        /// Set off, down from the top or up from the bottom, with its train
        /// on board if `following` (as far from its middle as it is now).
        inline void trackChangeStart(LogicWorld &w, int index, bool following)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            const int train = static_cast<int>(state.bits);
            state.running = following && train < w.recordCount;
            if (state.running)
            {
                LogicState &riding = w.states[train];
                const BrushState &car = w.brushStates[w.records[train].brush];
                const fx *platform = w.brushStates[record.brush].pos;
                riding.move = kCarried;
                for (int a = 0; a < 3; ++a)
                    riding.base[a] = car.pos[a] - platform[a];
                riding.travel[0] = car.angles[kYaw];
            }
            state.move = state.move == kLiftAtTop ? kLiftSinking : kLiftRising;
            trackChangeNodes(w, record, state);
        }

        inline void trackChangeTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            const bool down = state.move == kLiftSinking;
            if ((!down && state.move != kLiftRising) || record.brush == kNoBrush)
                return;
            // (waitMs: the share of the way it goes in a millisecond.)
            std::int64_t step = static_cast<std::int64_t>(record.waitMs > 0 ? record.waitMs : kFractionOne) * ms;
            std::int64_t phase = state.phase + (down ? step : -step);
            phase = phase > kFractionOne ? kFractionOne : (phase < 0 ? 0 : phase);
            state.phase = static_cast<std::int32_t>(phase);
            const bool there = down ? phase == kFractionOne : phase == 0;

            fx pos[3];
            for (int a = 0; a < 3; ++a)
                pos[a] = state.base[a] +
                         static_cast<fx>((static_cast<std::int64_t>(state.travel[a]) * phase) >>
                                         kFractionShift);
            // Turned its whole turn at the top, not at all at the bottom.
            const auto rotation = static_cast<std::int32_t>(record.extra[0]);
            const auto turned = static_cast<std::int32_t>(
                (static_cast<std::int64_t>(rotation) * (kFractionOne - phase)) >> kFractionShift);
            carryBrush(w, player, record.brush, pos, static_cast<std::uint16_t>(turned));

            // Its train goes with it: as far from the platform's middle as it
            // was, turned round it as far as the platform has turned since.
            const int train = static_cast<int>(state.bits);
            if (state.running && train < w.recordCount && w.records[train].brush != kNoBrush)
            {
                LogicState &riding = w.states[train];
                const auto since = static_cast<std::uint16_t>(turned - (down ? rotation : 0));
                fx sine, cosine;
                fxSinCos(since, sine, cosine);
                const fx to[3] = {
                    pos[0] + fxMul(riding.base[0], cosine) - fxMul(riding.base[1], sine),
                    pos[1] + fxMul(riding.base[0], sine) + fxMul(riding.base[1], cosine),
                    pos[2] + riding.base[2]};
                carryBrush(w, player, w.records[train].brush, to,
                           static_cast<std::uint16_t>(riding.travel[0] + since));
                if (there)
                {
                    // Onto the track at that end. An autochange sends it on;
                    // a trackchange leaves it for its driver.
                    riding.move = MoveState::AtBottom;
                    riding.bits = down ? record.extra[2] : record.extra[1];
                    riding.speed = (record.flags & kLogicSelfDriven) ? w.records[train].speed : 0;
                }
            }
            if (there)
            {
                state.move = down ? kLiftAtFoot : kLiftAtTop;
                state.running = false;
                trackChangeNodes(w, record, state);
            }
        }
    } // namespace detail

    // ------------------------------------------------------------------ scripts

    namespace detail
    {
        // What a script is up to (LogicState::phase).
        inline constexpr std::int32_t kScriptIdle = 0;    ///< has no actor
        inline constexpr std::int32_t kScriptHolding = 1; ///< has one, waiting to be told
        inline constexpr std::int32_t kScriptMoving = 2;
        inline constexpr std::int32_t kScriptPlaying = 3;

        // How hard a script may take its actor (SS_INTERRUPT_*): one that
        // is idle; one it names, alert as well; an aiscripted_sequence's.
        inline constexpr int kInterruptIdle = 0;
        inline constexpr int kInterruptByName = 1;
        inline constexpr int kInterruptAi = 2;

        /// Whether a script may have actor `actor` now (CanPlaySequence: its
        /// state, as its mind has it -- HlAiPeople.hpp).
        inline bool actorCanPlaySequence(LogicWorld &w, int actor, bool overrideState, int interruptLevel);
        /// A monster's mind, when its script lets it go: idle, or (an
        /// aiscripted_sequence's, `ambush`) lying in wait -- HlMonsters.hpp.
        inline void scriptRouse(LogicWorld &w, int actorIndex, bool ambush);
        /// How many thinks an actor takes to turn by `turn` (65536ths of a
        /// circle) where it stands, as the game's FACE_IDEAL turns it: at
        /// its yaw_speed, or its turn clip's -- HlAiPeople.hpp.
        inline int actorTurnThinks(LogicWorld &w, int actorIndex, int turn);
        /// Whether a script's actor turns to the script's facing before it
        /// plays (the game's FACE_SCRIPT and FACE_IDEAL: a walk's or a
        /// run's, or one that only turns), not put facing it at once.
        /// From a script's being enabled to its clip's start: a think.
        inline constexpr int kScriptEnableMs = 100;
        /// From a script's taking its actor to its walk's first step.
        inline constexpr int kScriptSetOffMs = 150;
        inline bool scriptFaces(const LogicRecord &record)
        {
            return record.extra[3] == kScriptMoveWalk || record.extra[3] == kScriptMoveRun ||
                   record.extra[3] == kScriptMoveTurn;
        }

        // A script's own (LogicState), besides `phase`, `bits` (its actor)
        // and `travel` (the walk's tries and time): base[0] is the game's
        // m_iDelay -- how many of the scripts of its name have an actor
        // still on the way to its mark; base[1] that they have all got
        // there, which starts it; base[2] that it may not be broken off now
        // (event 1001).
        inline bool scriptIsAi(const LogicRecord &record) { return (record.pad & kScriptAi) != 0; }

        /// How far above its feet a walker's place is: a hologram's (and any
        /// monster_generic of the player's shape) is the middle of its body,
        /// as the game has it -- its box is moved from there, 36 below
        /// (t0a0's cjumper, crouched under a pipe: its feet's box clears it,
        /// one lifted 36 more did not). The walk's own (HlWalk.hpp) go by
        /// the feet; the script's mark is where its place is to be.
        inline fx scriptLift(const ActorState &actor) { return actorCentred(actor) ? fxFromInt(36) : 0; }

#ifndef HLDS_CHILD
        // A walk's way (walkScriptWay) is asked of the worker and taken up a
        // fixed number of frames on, worked out by then or not: travel[2]
        // counts them down. Where the walker goes, and when, are then the
        // same whatever the worker's pace -- a DS's, a DSi's, none. Meanwhile
        // it waits where it stands, idle; or, on from a path node, goes on by
        // the nodes alone.

        /// The question, from where the walker is now.
        inline ThinkSlot scriptWayQuestion(const LogicRecord &record, const ActorState &actor)
        {
            ThinkSlot asked;
            asked.kind = kThinkScript;
            asked.state = kThinkAsked;
            // (First of those waiting, with a fight's: it has a frame it is
            // due by, and missed, the frame works it out itself.)
            asked.band = kThinkBandFight;
            const fx *mark = record.move;
            const bool round = actor.target[0] != mark[0] || actor.target[1] != mark[1] || actor.target[2] != mark[2];
            const fx d[3] = {actor.target[0] - actor.pos[0], actor.target[1] - actor.pos[1], 0};
            for (int a = 0; a < 3; ++a)
            {
                asked.at[a] = actor.target[a];
                asked.out[a] = actor.pos[a];
            }
            // (A walk is worked out from the feet: a hologram's place is its
            // middle -- scriptLift.)
            asked.at[2] -= scriptLift(actor);
            asked.out[2] -= scriptLift(actor);
            asked.small = kWalkStanding;
            // (Its first plan, and each while it has none, looks along the
            // whole way, as the game's route does -- ofboot3's race, with no
            // path nodes, is legs of 1,500 units.)
            asked.reach = static_cast<std::int16_t>(actor.hasGoal ? walkReach(true) : kWalkRouteReach);
            // (No plan: a way round what stands in it, people too -- not on
            // the way round already, nor with the mark a few steps off.)
            asked.least = !round && fxLength(d) > fxFromInt(48) ? 1 : 0;
            asked.basis = actor.fromNode;
            return asked;
        }

        /// Asked: the frames to its answer -- more the further it goes, as
        /// a way there asks more of the hulls (c1a0's walkers, 1,200 units
        /// round the lobby: 2,000 traces, 60 ms of a DSi's, two asked at
        /// once): 2, and one for each 64 units, 20 at most.
        inline void scriptWayAsk(LogicWorld &w, LogicState &state, ActorState &actor, const LogicRecord &record)
        {
            const int index = static_cast<int>(state.bits);
            ThinkQueue *q = w.actors->think;
            if (q != nullptr && q->slots != nullptr && index < q->count)
            {
                // (Whatever this actor's monster asked before is put away: a
                // late answer to it is thrown away -- thinkRunOne.)
                ThinkSlot &slot = q->slots[index];
                slot = scriptWayQuestion(record, actor);
                if (q->deferred)
                    thinkAsked(*q, slot);
                else
                    slot.askedFrame = q->frame;
            }
            const fx d[3] = {actor.target[0] - actor.pos[0], actor.target[1] - actor.pos[1], 0};
            const std::int32_t far = fxToInt(fxLength(d)) / 64;
            state.travel[2] = 2 + (far < 18 ? far : 18);
            actor.thinkMs = 60000;
        }

        /// Due: the worker's answer, or, if it has none yet (or none was
        /// asked of it: no worker), the same worked out now.
        inline void scriptWayTake(LogicWorld &w, LogicState &state, ActorState &actor, const LogicRecord &record)
        {
            const int index = static_cast<int>(state.bits);
            ThinkQueue *q = w.actors->think;
            ThinkSlot *slot = q != nullptr && q->slots != nullptr && index < q->count ? &q->slots[index] : nullptr;
            const bool ours = slot != nullptr && slot->kind == kThinkScript;
            ThinkSlot answer;
            if (ours && slot->state == kThinkDone)
            {
                answer = *slot;
                slot->state = kThinkFree;
                thinkTaken(*q, answer);
            }
            else
            {
                // (Not worked out yet, or being worked out: done here, and
                // the worker's thrown away. Lost -- a save laid back, a
                // monster's question asked over it -- asked again as it
                // stands now.)
                ThinkSlot asked = ours && (slot->state == kThinkAsked || slot->state == kThinkWorking)
                                      ? *slot
                                      : scriptWayQuestion(record, actor);
                if (ours && q->deferred && slot->state != kThinkFree)
                    ++q->gaveUp;
                if (ours)
                    slot->state = kThinkFree;
                answer = walkScriptWay(*w.actors, *w.world, index, asked);
            }
            // On from the node it asked at, by the nodes, and past the next
            // one since: an answer for where it no longer is. Asked again.
            if (actor.hasGoal && answer.basis != actor.fromNode)
            {
                actor.thinkMs = 0;
                return;
            }
            actor.thinkMs = 60000;
            if (!answer.found)
            {
                // (No way: looked for again in a second, waiting.)
                actor.hasGoal = false;
                actor.goalNode = -1;
                actor.thinkMs = 1000;
                return;
            }
            for (int a = 0; a < 3; ++a)
                actor.goal[a] = answer.out[a];
            actor.hasGoal = true;
            if (answer.least != 0)
            {
                // A corner round what stands in the way: made for first, then
                // on to the mark (scriptTick).
                for (int a = 0; a < 3; ++a)
                    actor.target[a] = answer.out[a];
                actor.target[2] += scriptLift(actor);
                actor.goalNode = actor.fromNode = -1;
                state.travel[1] = 0;
                return;
            }
            actor.goalNode = answer.goalNode;
            actor.fromNode = answer.fromNode;
            detail::walkWantDoor(*w.actors, answer.door);
        }

        /// The walk's clip (or the run's) while it walks; its rest while it
        /// waits for its way, or is held with none.
        inline void scriptWalkPose(LogicWorld &w, const LogicRecord &record, ActorState &actor, bool walking)
        {
            if (!walking)
            {
                if (actor.clip != actor.restClip)
                    actorRest(actor);
                return;
            }
            const ModelView *model = actorModel(*w.actors, actor);
            const std::uint32_t clip = actorMoveClip(model, record.extra[3] == kScriptMoveRun);
            if (model != nullptr && model->findClip(clip) != actor.clip)
                actorPlay(*w.actors, actor, clip, false);
        }

        /// Its way put away: at its mark, or put there.
        inline void scriptWayDone(LogicWorld &w, LogicState &state)
        {
            const int index = static_cast<int>(state.bits);
            ThinkQueue *q = w.actors->think;
            if (q != nullptr && q->slots != nullptr && index < q->count && q->slots[index].kind == kThinkScript)
                q->slots[index].state = kThinkFree;
            state.travel[2] = 0;
        }
#endif

        /// DelayStart: each scripted_sequence of the script's name (and the
        /// script itself, with none) has one more on its way (`more`), or
        /// one fewer -- none left, and they all start.
        inline void scriptDelayStart(LogicWorld &w, int index, bool more)
        {
            const std::uint16_t name = w.records[index].name;
            for (int i = 0; i < w.recordCount; ++i)
            {
                const LogicRecord &other = w.records[i];
                if (other.kind != static_cast<std::uint8_t>(LogicKind::Script) || scriptIsAi(other) ||
                    (i != index && (name == 0 || other.name != name)))
                    continue;
                LogicState &state = w.states[i];
                if (more)
                {
                    ++state.base[0];
                }
                else if (--state.base[0] <= 0)
                {
                    state.base[0] = 0;
                    state.base[1] = 1;
                }
            }
        }

        /// Whether another script of this one's name still has its actor
        /// settling on its mark (scriptArrived's time).
        inline bool scriptNameSettling(const LogicWorld &w, int index)
        {
            const std::uint16_t name = w.records[index].name;
            if (name == 0)
                return false;
            for (int i = logicFirstNamed(w, name); i >= 0; i = logicNextNamed(w, i))
            {
                if (i != index && w.records[i].kind == static_cast<std::uint8_t>(LogicKind::Script) &&
                    w.states[i].phase == kScriptHolding && w.states[i].timer > 0)
                    return true;
            }
            return false;
        }

        /// The actor a script is for: by name, or the nearest free one of a
        /// kind within its radius -- one that may be taken now. -1 if there
        /// is none it can have.
        inline int scriptFindActor(LogicWorld &w, int index)
        {
            if (w.actors == nullptr)
                return -1;
            const LogicRecord &record = w.records[index];
            const bool overrideState = (record.pad & kScriptOverrideState) != 0 || scriptIsAi(record);
            int best = -1;
            fx bestDistance = fxFromInt(record.waitMs > 0 ? record.waitMs : 512);
            for (int i = 0; i < w.actors->count; ++i)
            {
                const ActorState &actor = w.actors->states[i];
                // (Nor one of the people who has been killed: the dead
                // play no scenes. 5 and up: HlMonsters.hpp, kAiDying.)
                if (!actor.active || (actor.script >= 0 && actor.script != index) ||
                    ((actor.kind == static_cast<std::uint8_t>(ActorKind::Scientist) ||
                      actor.kind == static_cast<std::uint8_t>(ActorKind::Guard) ||
                      isOpForIn(actor.kind, kOpForPeople) ||
                      actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter)) &&
                     actor.ai >= 5))
                    continue;
                if (record.extra[0] != 0)
                {
                    if (actor.name == record.extra[0] &&
                        actorCanPlaySequence(w, i, overrideState, scriptIsAi(record) ? kInterruptAi : kInterruptByName))
                        return i;
                    continue;
                }
                if (record.damage == 0 || actor.kind != record.damage - 1 ||
                    !actorCanPlaySequence(w, i, overrideState, scriptIsAi(record) ? kInterruptAi : kInterruptIdle))
                    continue;
                const fx d[3] = {actor.pos[0] - record.move[0], actor.pos[1] - record.move[1],
                                 actor.pos[2] - record.move[2]};
                if (d[0] > bestDistance || d[0] < -bestDistance || d[1] > bestDistance ||
                    d[1] < -bestDistance || d[2] > bestDistance || d[2] < -bestDistance)
                    continue;
                const fx distance = fxLength(d);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = i;
                }
            }
            return best;
        }

        /// Whether anyone the script could take is in the map at all, free
        /// or not: of its name, or of its class. (Not one of the people who
        /// has been killed: he will never be free -- and what waits on him
        /// is let go on, as when there is nobody.)
        inline bool scriptActorHere(const LogicWorld &w, int index)
        {
            const LogicRecord &record = w.records[index];
            for (int i = 0; i < w.actors->count; ++i)
            {
                const ActorState &actor = w.actors->states[i];
                const bool person = actor.kind == static_cast<std::uint8_t>(ActorKind::Scientist) ||
                                    actor.kind == static_cast<std::uint8_t>(ActorKind::Guard) ||
                                    isOpForIn(actor.kind, kOpForPeople) ||
                                    actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter);
                if (!actor.active || (person && actor.ai >= 5))
                    continue;
                if (record.extra[0] != 0 ? actor.name == record.extra[0]
                                         : (record.damage != 0 && actor.kind == record.damage - 1))
                    return true;
            }
            return false;
        }

        inline void scriptDone(LogicWorld &w, PlayerState &player, int index);

        /// The actor is on its mark, facing as the script says: act it out.
        inline void scriptPlay(LogicWorld &w, PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            ActorState &actor = w.actors->states[state.bits];
            state.phase = kScriptPlaying;
            actor.scriptPhase = kActorPlaying;
            state.timer = 0;
            state.travel[1] = 0;
            // No clip to play (the script was only a walk), or one this map's
            // model was not given: it is over as it begins -- and nothing was
            // played, so it stays on its mark (the game's CineCleanup moves a
            // monster to where its clip left it only "if we actually played a
            // sequence": not by the walk's clip, still in hand -- hldemo1's
            // gargantua ran 50 units past each of its marks).
            if (!actorPlay(*w.actors, actor, record.extra[2], true))
            {
                actor.scriptPhase = kActorHeld;
                scriptDone(w, player, index);
            }
        }

        /// The actor has got to its mark. A script that has been told to
        /// start (or never needs telling) plays; one that is still waiting
        /// has its actor wait there, in the idle clip if it has one.
        inline void scriptArrived(LogicWorld &w, PlayerState &player, int index, bool walked)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            ActorState &actor = w.actors->states[state.bits];
            // One with an idle clip and no name waits for good if it puts its
            // actor on the mark at once (that is how the map sits someone
            // down), or has nothing else to play; else it plays as soon as
            // it has its actor, as the game's (its start time is only put
            // off for those, CCineMonster::PossessEntity). And none plays
            // while another of its name has an actor still on the way
            // (DelayStart): all of them at once.
            const bool waits = (record.flags & kLogicUseOnly) ||
                               (record.extra[1] != 0 && (record.extra[3] == kScriptMoveInstant || record.extra[2] == 0));
            if ((state.running || state.base[1] != 0 || !waits) && state.base[0] <= 0)
            {
                // Not at once: the game's monster comes to its clip by its
                // tasks, a think (a tenth of a second) each. After a walk or
                // a run: the walk seen to be over (two thinks and a half on
                // from the frame it got there; three after a run). Then --
                // and at once for one that has no walk to make -- planted and
                // turned to the script's facing (a think, or a think for each
                // the turn takes), and the script enabled; its clip begins a
                // think on. One that only plays where it stands: a think.
                // (Measured on the game's own logs, tools/ref/diag:
                // garg_finale's seven marks, the c1a0 scenes' people.)
                const int turns =
                    scriptFaces(record)
                        ? actorTurnThinks(w, static_cast<int>(state.bits),
                                          static_cast<std::int16_t>(static_cast<std::uint16_t>(record.speed) - actor.yaw))
                        : 0;
                const int lead = !walked ? 0 : record.extra[3] == kScriptMoveRun ? 300 : 250;
                state.phase = kScriptHolding;
                actor.scriptPhase = kActorHeld;
                state.timer = lead + turns * 100 + kScriptEnableMs;
                // (travel[1]: how long it has left when it begins to turn.)
                state.travel[1] = turns * 100 + kScriptEnableMs;
                actorRest(actor);
                return;
            }
            state.phase = kScriptHolding;
            actor.scriptPhase = kActorHeld;
            // (An aiscripted_sequence's idle too, as the game plays it while
            // its monster waits: of1a1's zombie breathing on the table.)
            if (actorPlay(*w.actors, actor, record.extra[1], false))
            {
                // Waiting on the first frame of what it will do, if that is
                // what its idle is.
                actor.frozen = record.extra[1] == record.extra[2];
            }
            else
            {
                actorRest(actor);
            }
        }

        /// Get the actor to the mark the way the script says. The game does
        /// this the moment a script takes its actor -- which for a script
        /// with an idle clip is as the map starts, long before it is told to
        /// play: the scientist is already at the console when the player
        /// comes in.
        /// A brush that moves under one put where the script is is their
        /// ground, from where they are: ba_maint's G-Man, put in the passing
        /// tram as it sets off, rides it away -- the game's push takes him --
        /// not left behind. (Not on a DS sent the game: what it has no room
        /// for.)
        HL_FULL_PART void scriptGround(LogicWorld &w, ActorState &actor)
#if HL_FULL_HAS_BODY
        {
            const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36 + 1)};
            const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
            const Trace tr = traceAll(*w.world, false, from, to);
            actor.groundMover = -1;
            if (!tr.startSolid && !tr.allSolid && tr.fraction < kFractionOne && tr.mover >= 0 &&
                tr.mover < w.brushCount)
            {
                actor.groundMover = tr.mover;
                for (int k = 0; k < 3; ++k)
                    actor.groundAt[k] = w.brushStates[tr.mover].pos[k];
            }
        }
#else
        ;
#endif

        inline void scriptApproach(LogicWorld &w, PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            ActorState &actor = w.actors->states[state.bits];
            const auto yaw = static_cast<std::uint16_t>(record.speed);
            switch (record.extra[3])
            {
            case kScriptMoveWalk:
            case kScriptMoveRun:
            {
                const bool run = record.extra[3] == kScriptMoveRun;
                const std::uint32_t clip = actorMoveClip(actorModel(*w.actors, actor), run);
                actor.speed = actorClipSpeed(*w.actors, actor, clip, fxFromInt(run ? 270 : 60));
                for (int a = 0; a < 3; ++a)
                    actor.target[a] = record.move[a];
                const fx d[3] = {actor.target[0] - actor.pos[0], actor.target[1] - actor.pos[1], 0};
                const fx distance = fxLength(d);
                // Already there (to within a step): no walk to make. (Turned
                // to the script's facing as it settles: scriptTick.)
                if (distance < fxFromInt(8))
                    break;
                // There is no finding a way round things: it walks straight
                // at the mark, and if it has not got there in half as long
                // again as the walk should take (and two seconds), it is put
                // there.
                actor.moveMs = static_cast<std::int32_t>(
                                   (static_cast<std::int64_t>(distance) * 3000) / actor.speed) +
                               4000;
                actor.thinkMs = 0;
                actor.stuckMs = 0;
                actor.hasGoal = false;
                actor.goalNode = actor.fromNode = -1;
                state.travel[1] = 0;
#ifndef HLDS_CHILD
                // (Its walk played once it has a way, standing meanwhile:
                // asked now, while it sets off.)
                scriptWalkPose(w, record, actor, false);
                scriptWayAsk(w, state, actor, record);
#else
                actorPlay(*w.actors, actor, clip, false);
#endif
                actor.scriptPhase = kActorMoving;
                state.phase = kScriptMoving;
                // (It sets off a think and a half on, as the game's does: its
                // script seen at its monster's next think, the walk begun at
                // the one after.)
                state.timer = kScriptSetOffMs;
                if (!scriptIsAi(record))
                    scriptDelayStart(w, index, true);
                return;
            }
            case kScriptMoveInstant:
                for (int a = 0; a < 3; ++a)
                    actor.pos[a] = record.move[a];
                // (What never walks -- a monster_generic, the halves of
                // c1a1's guard the laser cuts -- is put on the floor under
                // the mark itself, as the game puts it there: a person's box
                // by a wall would rest on the ledge beside it.)
                if (actorCentred(actor))
                    actorToFloorAs(*w.world, actor, fxFromInt(18), fxFromInt(36));
                else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) ||
                         actor.kind == static_cast<std::uint8_t>(ActorKind::Furniture) ||
                         actor.kind == static_cast<std::uint8_t>(ActorKind::Cycler))
                {
#if HLDS_WITH(OPFOR)
                    // An aiscripted_sequence lets a monster_generic fall
                    // (FL_ONGROUND cleared), onto whatever is under it, a
                    // brush too: of1a1's zombie onto the scanner's table,
                    // which it rides.
                    if (scriptIsAi(record) && actor.kind == static_cast<std::uint8_t>(ActorKind::Generic))
                    {
                        actor.airborne = true;
                        actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
                        actor.groundMover = -1;
                    }
                    else
#endif
                        pointToFloor(*w.world, actor.pos, fxFromInt(36));
                }
                else if (actor.kind != static_cast<std::uint8_t>(ActorKind::Pose) &&
                         actor.kind != static_cast<std::uint8_t>(ActorKind::Sitter))
                {
                    // A person: exactly where the script is, as the game puts
                    // them (UTIL_SetOrigin, their ground kept: no drop and no
                    // fall) -- Barney at his desk in c1a0, Rosenberg in
                    // ba_tram2's seat, whose idles sit them as the map's
                    // author placed them. An aiscripted_sequence lets them
                    // fall (FL_ONGROUND cleared): onto the floor.
                    if (scriptIsAi(record))
                        actorToFloor(*w.world, actor, fxFromInt(18), fxFromInt(36));
                    else if (fullGuest())
                        scriptGround(w, actor);
                }
                actor.yaw = yaw;
                break;
            case kScriptMoveTurn:
                (void)yaw; // (turned as it settles: scriptTick)
                break;
            default:
                break;
            }
            scriptArrived(w, player, index, false);
        }

        /// Take the script's actor, if it can be had, and set it on its way.
        inline bool scriptPossess(LogicWorld &w, PlayerState &player, int index)
        {
            LogicState &state = w.states[index];
            const int found = scriptFindActor(w, index);
            if (found < 0)
                return false;
            ActorState &actor = w.actors->states[found];
            actor.script = static_cast<std::int16_t>(index);
            actor.scriptPhase = kActorHeld;
            state.bits = static_cast<std::uint32_t>(found);
            state.base[2] = 0; // (interruptible, until its clip says not)
            scriptApproach(w, player, index);
            return true;
        }


        /// Where one a script lets go drops from `from` to `to`: onto the
        /// world or a brush (scriptDone).
        HL_FULL_PART Trace scriptDrop(const LogicWorld &w, const ActorState &actor, const fx *from, const fx *to)
#if HL_FULL_HAS_BODY
        {
            Trace tr = traceAll(*w.world, false, from, to);
            // (Begun in the roof -- of0a0's sergeant, in the Osprey's low
            // cabin: the game's drop, from a unit up, goes on out of it to
            // the floor, which this does a step at a time.)
            if (tr.startSolid)
            {
                ActorState lower = actor;
                if (actorToFloorThrough(*w.world, lower, fxFromInt(1), fxFromInt(256)))
                {
                    const fx at[3] = {actor.pos[0], actor.pos[1], lower.pos[2] + fxFromInt(36)};
                    tr = traceAll(*w.world, false, at, to);
                }
            }
            return tr;
        }
#else
        ;
#endif

        inline void scriptDone(LogicWorld &w, PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            ActorState &actor = w.actors->states[state.bits];
            // What acting it out has done (GoldSrc's CineCleanup): a clip
            // with the "dead" event leaves a body, as it lies on the last
            // frame -- where the clip has it, which may be far from where it
            // stands (a scientist's fall down a shaft). Else the actor is
            // where the clip's root ended, across (unless that is no way at
            // all), then let down to a floor within 256 units; with none, as
            // high as the clip ended, and falling.
            const ModelView *model = actorModel(*w.actors, actor);
            const bool played = model != nullptr && actor.clip >= 0 && actor.scriptPhase == kActorPlaying;
            const bool dies = played && (model->clips[actor.clip].flags & kClipDies) != 0;
            fx endUp = 0;
            const fx was[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
            if (played && !dies && !(record.pad & kScriptNoScriptMovement))
            {
                const ModelClip &clip = model->clips[actor.clip];
                fx sine, cosine;
                fxSinCos(actor.yaw, sine, cosine);
                const fx dx = fxMul(clip.endOffset[0], cosine) - fxMul(clip.endOffset[1], sine);
                const fx dy = fxMul(clip.endOffset[0], sine) + fxMul(clip.endOffset[1], cosine);
                const fx d[3] = {dx, dy, 0};
                if (!fxLengthBelow(d, fxFromInt(8)))
                {
                    actor.pos[0] += dx;
                    actor.pos[1] += dy;
                }
                endUp = fxFromInt(clip.endUp);
            }
            if (dies)
            {
                actor.frozen = true;
                actor.ai = kAiDead;
                actor.flags &= static_cast<std::uint8_t>(~kActorSolid);
                actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
                // (The body stays only if the map says so; else it fades.)
                if (!(record.pad & kScriptLeaveCorpse))
                    corpseFadeStart(actor);
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Furniture) ||
                     actor.kind == static_cast<std::uint8_t>(ActorKind::Pose))
            {
                // A prop stays as the script left it.
                actor.frozen = true;
            }
            else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter))
            {
                actorRest(actor); // (in his chair: not let down to the floor)
            }
            // (Let down onto the floor only by a script that had a clip to
            // play and may move its actor -- the game's CineCleanup, "if we
            // actually played a sequence": one that only put them somewhere,
            // or walked them, leaves them where it did -- ba_maint's G-Man,
            // put in the tram a little above its floor, rides it there.)
            else if (record.extra[2] == 0 || (record.pad & kScriptNoScriptMovement))
            {
                actorRest(actor);
            }
            else if (actorCentred(actor))
            {
                actorRest(actor);
                actorToFloorAs(*w.world, actor, fxFromInt(18), fxFromInt(256));
            }
            else
            {
                actorRest(actor);
                // (Onto the world or a brush, as the game drops them: a
                // brush that moves takes them along -- ba_maint's G-Man, put
                // on the passing tram, rides it away. A DS sent the game
                // keeps the world alone: what it has no room for.)
                const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36 + 18)};
                const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36 - 256)};
                const Trace tr =
                    fullGuest() ? scriptDrop(w, actor, from, to) : traceHull(w.world->standing, from, to);
                if (tr.startSolid || tr.allSolid)
                {
                    // (In something: back where the clip began.)
                    for (int k = 0; k < 3; ++k)
                        actor.pos[k] = was[k];
                }
                else if (tr.fraction < kFractionOne)
                {
                    actor.pos[2] = tr.endPos[2] - fxFromInt(36);
                    if (fullGuest())
                        actor.groundMover = -2; // (what is under them, looked for again)
                }
                else if (played)
                {
                    // Nothing under them: where the clip left them, and down.
                    actor.pos[2] += endUp;
                    actor.airborne = true;
                    actor.velocity[0] = actor.velocity[1] = actor.velocity[2] = 0;
                    actor.groundMover = -1;
                }
            }
            actor.script = -1;
            actor.scriptPhase = kActorFree;
            // Its mind takes it back: idle, or (an aiscripted_sequence that
            // says so) lying in wait.
            if (!dies)
                scriptRouse(w, static_cast<int>(state.bits), scriptIsAi(record) && (record.pad & kScriptAmbush));
            state.phase = kScriptIdle;
            state.running = false;
            state.base[1] = 0;
            if (!(record.flags & kLogicToggle))
                state.dead = true;
            logicUseTargets(w, player, index, kUseToggle, 0);
        }

        /// Whether the player could see an actor whose feet are at `at`:
        /// in front of them, and nothing solid between their eyes and its
        /// middle. (A walker that cannot get to its mark is put on it -- but
        /// not while that is seen, from where it is or where it goes: the
        /// game's never jump.)
        inline bool scriptSeen(const LogicWorld &w, const PlayerState &player, const fx *at)
        {
            if (w.world == nullptr)
                return false;
            const fx eye[3] = {player.origin[0], player.origin[1], player.origin[2] + player.viewHeight};
            const fx middle[3] = {at[0], at[1], at[2] + fxFromInt(36)};
            const std::int64_t ahead = static_cast<std::int64_t>(middle[0] - eye[0]) * player.facingXY[0] +
                                       static_cast<std::int64_t>(middle[1] - eye[1]) * player.facingXY[1];
            if (ahead > 0 && lineClear(*w.world, eye, middle))
                return true;
            // ... or through a camera being looked through (Blue Shift's
            // monitors: the walkers seen on them are seen, and are not put
            // on their marks under the player's eyes).
            return w.camera >= 0 && w.camera < w.recordCount && lineClear(*w.world, w.states[w.camera].base, middle);
        }

#ifndef HLDS_CHILD
        /// The player's box, grown by a walker's (a person's): what the feet
        /// of one going round them keep out of.
        inline void scriptPlayerBox(const PlayerState &player, fx (*box)[3])
        {
            const fx tall = kPlayerHalfHeight[player.ducked ? 1 : 0];
            for (int a = 0; a < 2; ++a)
            {
                box[0][a] = player.origin[a] - kPlayerHalfWidth - fxFromInt(16);
                box[1][a] = player.origin[a] + kPlayerHalfWidth + fxFromInt(16);
            }
            box[0][2] = player.origin[2] - tall - fxFromInt(72);
            box[1][2] = player.origin[2] + tall;
        }

        /// Whether `at` is in the player's box so grown, or within `more`
        /// units of it.
        HL_COLD __attribute__((noinline)) bool scriptAtPlayer(const PlayerState &player, const fx *at, int more = 0)
        {
            fx box[2][3];
            scriptPlayerBox(player, box);
            for (int a = 0; a < 2; ++a)
            {
                box[0][a] -= fxFromInt(more);
                box[1][a] += fxFromInt(more);
            }
            return lineMeetsBox(at, at, box[0], box[1]);
        }

        /// Whether the player stands in the next 200 units of the walk from
        /// `feet` to `goal` (not at its feet already: that is a hold-up's).
        HL_COLD __attribute__((noinline)) bool scriptPlayerAhead(const PlayerState &player, const fx *feet,
                                                                const fx *goal)
        {
            fx box[2][3];
            scriptPlayerBox(player, box);
            if (!lineMeetsBox(feet, goal, box[0], box[1]))
                return false;
            const fx d[3] = {player.origin[0] - feet[0], player.origin[1] - feet[1], 0};
            return fxLengthBelow(d, fxFromInt(200 + 32));
        }

        /// A corner to make for first on the way from `feet` to `goal` round
        /// the player: just beside them, by a corner of their box (grown by
        /// the walker's), or by the two of one side of it. The game's own way
        /// round (FTriangulate) tries no nearer than three widths to the
        /// side, where a platform's pillars or a small room's walls are
        /// (c0a0e, c1a1b's scanner): its walkers have bent their route before
        /// they are there, or stand and wait. The shortest that can be
        /// walked; false if none can. With the player on `goal` itself, a
        /// turn of its way to `mark`: to the corner that is best for the
        /// mark, its way looked for again from there (false on it already).
        HL_COLD __attribute__((noinline)) bool scriptRoundPlayer(LogicWorld &w, int index, const PlayerState &player,
                                                                const fx *feet, const fx *goal, const fx *mark,
                                                                fx *corner)
        {
            fx box[2][3];
            scriptPlayerBox(player, box);
            // (Twelve units clear of it: a walker turns within eight of a
            // corner.)
            constexpr fx clearOf = fxFromInt(12);
            fx at[4][3];
            for (int k = 0; k < 4; ++k)
            {
                at[k][0] = k == 0 || k == 3 ? box[0][0] - clearOf : box[1][0] + clearOf;
                at[k][1] = k < 2 ? box[0][1] - clearOf : box[1][1] + clearOf;
                at[k][2] = feet[2];
            }
            auto legs = [&](const fx *from, const fx *to, fx &far)
            {
                const fx d[3] = {to[0] - from[0], to[1] - from[1], 0};
                far += fxLength(d);
                return !lineMeetsBox(from, to, box[0], box[1]);
            };
            auto clear = [&](const fx *from, const fx *to)
            {
                const fx d[3] = {to[0] - from[0], to[1] - from[1], 0};
                return walkClear(*w.world, w.actors, index, kWalkStanding, from, to, (fxLength(d) >> (kFxShift + 4)) + 2);
            };
            // Touching them already: straight away from them first, by the
            // side it is nearest; the way round is looked for from there.
            if (lineMeetsBox(feet, feet, box[0], box[1]))
            {
                int axis = 0, side = 0;
                fx least = 0x7FFFFFFF;
                for (int k = 0; k < 4; ++k)
                {
                    const fx in = k & 1 ? box[1][k >> 1] - feet[k >> 1] : feet[k >> 1] - box[0][k >> 1];
                    if (in < least)
                    {
                        least = in;
                        axis = k >> 1;
                        side = k & 1;
                    }
                }
                for (int a = 0; a < 3; ++a)
                    corner[a] = feet[a];
                corner[axis] = side != 0 ? box[1][axis] + clearOf : box[0][axis] - clearOf;
                return clear(feet, corner);
            }
            // (The sums first, for all of them; the walks, which trace, only
            // for one that would be shorter than what is found.)
            fx best = 0x7FFFFFFF;
            if (lineMeetsBox(goal, goal, box[0], box[1]))
            {
                if (lineMeetsBox(mark, mark, box[0], box[1]))
                    return false;
                bool there = false;
                for (int k = 0; k < 4; ++k)
                {
                    const fx on[3] = {mark[0] - at[k][0], mark[1] - at[k][1], 0};
                    fx far = 0;
                    const bool open = legs(feet, at[k], far);
                    const bool here = far <= fxFromInt(8);
                    far += fxLength(on);
                    if (!open || far >= best || !(here || clear(feet, at[k])))
                        continue;
                    best = far;
                    there = here;
                    for (int a = 0; a < 3; ++a)
                        corner[a] = at[k][a];
                }
                return best != 0x7FFFFFFF && !there;
            }
            for (int k = 0; k < 4; ++k)
            {
                fx first = 0;
                if (!legs(feet, at[k], first) || first >= best)
                    continue;
                fx straight = first;
                if (legs(at[k], goal, straight) && straight < best && clear(feet, at[k]) && clear(at[k], goal))
                {
                    best = straight;
                    for (int a = 0; a < 3; ++a)
                        corner[a] = at[k][a];
                    continue;
                }
                for (int by = 1; by < 4; by += 2)
                {
                    const fx *second = at[(k + by) & 3];
                    fx far = first;
                    if (legs(at[k], second, far) && legs(second, goal, far) && far < best && clear(feet, at[k]) &&
                        clear(at[k], second) && clear(second, goal))
                    {
                        best = far;
                        for (int a = 0; a < 3; ++a)
                            corner[a] = at[k][a];
                    }
                }
            }
            return best != 0x7FFFFFFF;
        }

        /// Whether the path nodes lead to `mark` clear of the player: the last
        /// leg, from the node nearest it.
        HL_COLD __attribute__((noinline)) bool scriptNodesPass(const LogicWorld &w, const PlayerState &player,
                                                              const fx *mark)
        {
            const int last = w.actors->nodeCount > 0 ? pathNearest(*w.actors, *w.world, mark) : -1;
            if (last < 0)
                return false;
            fx box[2][3];
            scriptPlayerBox(player, box);
            return !lineMeetsBox(w.actors->nodes[last].pos, mark, box[0], box[1]);
        }

        /// A way round what holds a scripted walker up, to where it was
        /// going: round the player (scriptRoundPlayer), or past whatever else
        /// stands at its feet (FTriangulate). A corner to make for first.
        HL_COLD __attribute__((noinline)) bool scriptRound(LogicWorld &w, LogicState &state, ActorState &actor,
                                                          const LogicRecord &record, const PlayerState &player,
                                                          const fx *feet, bool byPlayer)
        {
            const int index = static_cast<int>(state.bits);
            const fx mark[3] = {record.move[0], record.move[1], record.move[2] - scriptLift(actor)};
            fx corner[3];
            if (!(byPlayer ? scriptRoundPlayer(w, index, player, feet, actor.goal, mark, corner)
                           : walkTriangulate(*w.world, w.actors, index, kWalkStanding, feet, actor.goal, fxFromInt(32),
                                             0, corner)))
                return false;
            // (The player on the turn it was making for: from the corner on to
            // the mark instead.)
            if (byPlayer && actor.goalNode == -1 && scriptAtPlayer(player, actor.goal))
            {
                for (int a = 0; a < 3; ++a)
                    actor.target[a] = record.move[a];
            }
            // (The node kept meanwhile where no plan reads it: none is made
            // while it walks there. None on the way straight to its mark:
            // from the corner, on to it.)
            actor.fromNode = actor.goalNode;
            for (int a = 0; a < 3; ++a)
                actor.goal[a] = corner[a];
            actor.goalNode = kWalkDetour;
            actor.hasGoal = true;
            actor.thinkMs = 60000;
            state.travel[1] = 0;
            return true;
        }
#endif

        inline void scriptTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (w.actors == nullptr)
                return;
            // Waiting for its actor to be free (or to exist): asked for again
            // every second.
            if (state.phase == kScriptIdle)
            {
                if (!state.running && (!(record.flags & kLogicStartOpen) || state.hurt != 0))
                    return;
                state.timer -= ms;
                if (state.timer > 0)
                    return;
                // (No longer waiting: a script that settles where it stands
                // sets its own time as it takes its actor -- scriptArrived.)
                state.timer = -1;
                if (!scriptPossess(w, player, index))
                {
                    state.timer = 1000;
                    // Nobody to act it out -- an actor this port does not
                    // have yet, or one that is not in this map. After a few
                    // tries the script is taken as played, so that the door
                    // that waits on it still opens. But one who IS here and
                    // only busy (in another scene, not free to be taken) is
                    // waited for, as the game waits: c0a0e's tram door opens
                    // when its guard has pushed its button, not three seconds
                    // after his scene first asked for him.
                    if (scriptActorHere(w, index))
                        state.travel[0] = 0;
                    else if (++state.travel[0] >= 3)
                    {
                        state.dead = !(record.flags & kLogicToggle);
                        state.running = false;
                        state.travel[0] = 0;
                        logicUseTargets(w, player, index, kUseToggle, 0);
                    }
                    return;
                }
                state.travel[0] = 0;
                state.hurt = 1;
                return;
            }
            ActorState &actor = w.actors->states[state.bits];
            if (state.phase == kScriptHolding)
            {
                // Turning to the script's facing in the thinks it turns in
                // (scriptArrived), the turn spread over them as it is shown.
                if (scriptFaces(record) && state.timer > kScriptEnableMs && state.timer <= state.travel[1])
                {
                    const int off = static_cast<std::int16_t>(static_cast<std::uint16_t>(record.speed) - actor.yaw);
                    const int left = state.timer - kScriptEnableMs;
                    const int by = ms >= left ? off : (off * ms) / left; // (a few frames a mark, not a hot path)
                    actor.yaw = static_cast<std::uint16_t>(actor.yaw + by);
                }
                // Settling, its tasks' thinks (scriptArrived): then it plays.
                if (state.timer > 0)
                {
                    state.timer -= ms;
                    if (state.timer <= 0)
                    {
                        state.timer = 0;
                        actor.yaw = scriptFaces(record) ? static_cast<std::uint16_t>(record.speed) : actor.yaw;
                        scriptPlay(w, player, index);
                    }
                    return;
                }
            }
            // Held, and the last of its name has got to its mark: it plays --
            // with that one, once it has settled there (the game's DelayStart
            // lets them all go as the last one's script is enabled).
            if (state.phase == kScriptHolding && state.base[1] != 0 && state.base[0] <= 0 &&
                !scriptNameSettling(w, index))
            {
                scriptPlay(w, player, index);
                return;
            }
            if (state.phase == kScriptMoving && state.timer > 0)
            {
                state.timer -= ms;
#ifndef HLDS_CHILD
                if (state.travel[2] > 1)
                    --state.travel[2];
#endif
                return;
            }
#ifndef HLDS_CHILD
            // Caught on its way by a barnacle (or on a rope): what holds it
            // moves it, and it does not walk on, nor is it put on its mark
            // out of the barnacle's mouth -- the game's victim leaves its
            // walk for the barnacle's (c1a3a's lucky2, under the one on the
            // stairs). Let go, it walks on from where it lands.
            if (state.phase == kScriptMoving && aiHeld(*w.actors, static_cast<int>(state.bits)))
            {
                state.travel[1] = 0;
                return;
            }
#endif
            if (state.phase == kScriptMoving)
            {
                // The mark is the record's; `target` is the mark too, or, on
                // its way round what stood in the way (below), the corner it
                // goes by first.
                const fx *mark = record.move;
                const bool round = actor.target[0] != mark[0] || actor.target[1] != mark[1] || actor.target[2] != mark[2];
                const fx d[3] = {actor.target[0] - actor.pos[0], actor.target[1] - actor.pos[1], 0};
                const fx distance = fxLength(d);
                const fx step = fxTimesMs(actor.speed, ms);
                actor.moveMs -= ms;
                // Round it: on to the mark.
                if (round && (distance <= step || distance < fxFromInt(6)))
                {
                    // (Straight on: that way was found clear with the corner.
                    // Its plan is made again meanwhile.)
                    for (int a = 0; a < 3; ++a)
                        actor.target[a] = actor.goal[a] = mark[a];
                    actor.goal[2] -= scriptLift(actor);
                    actor.hasGoal = true;
                    actor.goalNode = actor.fromNode = -1;
                    actor.thinkMs = 0;
                    state.travel[1] = 0;
                    return;
                }
                // (The walk itself stops short by a few units: near enough.
                // Out of time, it is put there -- once neither where it is
                // nor its mark is in the player's sight.)
                if (distance <= step || distance < fxFromInt(6) || step <= 0 ||
                    (actor.moveMs <= 0 && !scriptSeen(w, player, actor.pos) && !scriptSeen(w, player, mark)))
                {
                    for (int a = 0; a < 3; ++a)
                        actor.pos[a] = actor.target[a] = mark[a];
#ifndef HLDS_CHILD
                    scriptWayDone(w, state);
#endif
                    // A mark is often drawn a little above the floor it
                    // means.
                    actorToFloorAs(*w.world, actor, fxFromInt(18), fxFromInt(36));
                    // (Turned to the script's facing as it settles: scriptTick.)
                    if (!scriptIsAi(record))
                        scriptDelayStart(w, index, false);
                    scriptArrived(w, player, index, true);
                    return;
                }
                // It walks there as anything with legs does: round what is
                // in the way, by the path nodes if not straight (HlWalk.hpp).
                // (Its first plan, and each while it has none, looks along
                // the whole way, as the game's route does -- ofboot3's race,
                // with no path nodes, is legs of 1,500 units.)
#ifndef HLDS_CHILD
                // At the corner it went round by to a path node (below): on
                // to that node, as the game's route goes on to its next
                // waypoint -- not straight for the mark while a plan is made
                // (a worker's may come late, from wherever that has led it).
                if (actor.goalNode == kWalkDetour && actor.fromNode >= 0 && actor.fromNode < w.actors->nodeCount)
                {
                    const fx left[3] = {actor.goal[0] - actor.pos[0], actor.goal[1] - actor.pos[1], 0};
                    if (fxLengthBelow(left, fxFromInt(9)))
                    {
                        for (int a = 0; a < 3; ++a)
                            actor.goal[a] = w.actors->nodes[actor.fromNode].pos[a];
                        actor.goalNode = actor.fromNode;
                        actor.fromNode = -1;
                    }
                }
#endif
#ifndef HLDS_CHILD
                // Its way (straight, round what is in the way, by the nodes;
                // with none, round whoever stands in it -- walkScriptWay):
                // taken up when due (scriptWayAsk), and asked when it wants
                // one -- at a node, past a corner, held up a second (walkTick),
                // or a second after there was none.
                if (state.travel[2] > 0 && --state.travel[2] == 0)
                    scriptWayTake(w, state, actor, record);
                if (!actor.hasGoal && state.travel[2] == 0)
                    actor.thinkMs -= ms;
                if (actor.thinkMs <= 0)
                {
                    // At a node, on to the next by the nodes alone meanwhile
                    // (as the game's route goes on), not stood on it.
                    if (actor.hasGoal && actor.goalNode == -1 && actor.fromNode >= 0)
                    {
                        int door = -1;
                        const fx lift = scriptLift(actor);
                        const fx to[3] = {actor.target[0], actor.target[1], actor.target[2] - lift};
                        actor.pos[2] -= lift;
                        detail::walkPlanInto(*w.actors, *w.world, static_cast<int>(state.bits), actor, kWalkStanding,
                                             to, 0, door, true);
                        actor.pos[2] += lift;
                        detail::walkWantDoor(*w.actors, door);
                    }
                    if (state.travel[2] == 0)
                        scriptWayAsk(w, state, actor, record);
                    actor.thinkMs = 60000;
                }
                // Waiting for it, with nowhere to go meanwhile: it stands.
                // (A second held with none, as it was: below.)
                if (!actor.hasGoal && state.travel[2] > 0)
                {
                    scriptWalkPose(w, record, actor, false);
                    if (state.travel[1] > 0)
                        state.travel[1] += ms;
                    if (state.travel[1] >= 3000 && distance > fxFromInt(48))
                        actor.moveMs = 0;
                    return;
                }
#endif
                // (The walk goes by the feet, the script by its place.)
                const fx lift = scriptLift(actor);
                const fx to[3] = {actor.target[0], actor.target[1], actor.target[2] - lift};
                actor.pos[2] -= lift;
#ifndef HLDS_CHILD
                // Ten times a second a look along its way for the player, as
                // the game's Move has (DIST_TO_CHECK): gone round while there
                // is room to. Found out only at their feet, there is no
                // corner to be had past one stood straight ahead, and it
                // waited there for ever (c0a0e's guard, on the platform).
                // (travel[0]: ms to the next; a second, if there is no way.)
                if ((state.travel[0] -= ms) <= 0 && actor.hasGoal && actor.goalNode != kWalkDetour)
                {
                    // (A path node the player stands on is as good as reached:
                    // nobody can get to it. On to the next from here.)
                    if (actor.goalNode >= 0 && scriptAtPlayer(player, actor.goal) &&
                        scriptAtPlayer(player, actor.pos, 96))
                    {
                        actor.fromNode = actor.goalNode;
                        actor.goalNode = -1;
                        actor.thinkMs = 0;
                        actor.pos[2] += lift;
                        return;
                    }
                    state.travel[0] = scriptPlayerAhead(player, actor.pos, actor.goal) &&
                                              !scriptRound(w, state, actor, record, player, actor.pos, true)
                                          ? 1000
                                          : 100;
                }
                const int went = actor.hasGoal
                                     ? walkTick(*w.actors, *w.world, static_cast<int>(state.bits), false,
                                                to, actor.speed, ms, &player, fxFromInt(16),
                                                fxFromInt(72), true, nullptr, 0)
                                     : kWalkNoWay;
#else
                const int went = walkTick(*w.actors, *w.world, static_cast<int>(state.bits), false,
                                          to, actor.speed, ms, &player, fxFromInt(16),
                                          fxFromInt(72), true, nullptr, actor.hasGoal ? 0 : kWalkRouteReach);
#endif
                const fx feet[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
                actor.pos[2] += lift;
                const bool byPlayer = went == kWalkBlocked &&
                                      detail::boxInPlayer(player, feet, fxFromInt(16) + kWalkStep, fxFromInt(72));
#ifndef HLDS_CHILD
                // (Its walk, but stood while the player holds it up.)
                scriptWalkPose(w, record, actor, !byPlayer && (actor.hasGoal || distance <= fxFromInt(48)));
#endif
                if (went == kWalkMoved)
                    return;
#ifndef HLDS_CHILD
                // On its way to a path node, held up by what stands between
                // (a corner it was put by: of0a0's medic, crouched at his
                // door), or anywhere on its way by the player: a way round to
                // where it was going, as the game's Move looks for one to its
                // next waypoint (FTriangulate) -- then on to it (above), and
                // on from there. Looked for once, and again each second it is
                // still held (by the player, whose wait is not counted: as
                // the walk's own held-up second begins). (c1a1b's scientist,
                // led to the retinal scanner, goes round the player stood
                // between him and his mark.)
                if (went == kWalkBlocked && (actor.goalNode >= 0 || byPlayer) && actor.goalNode != kWalkDetour &&
                    (byPlayer ? actor.stuckMs <= ms
                              : state.travel[1] == 0 || state.travel[1] / 1000 != (state.travel[1] + ms) / 1000))
                {
                    if (scriptRound(w, state, actor, record, player, feet, byPlayer))
                        return;
                    // No way round the player on its way straight to the
                    // mark: its way made again, as the game's Move does, by
                    // the nodes -- the game's route sees the player in the
                    // way of a straight walk, where the plan does not. (Not
                    // if their last leg meets the player too: it went back
                    // to the node and here again, over and over.)
                    if (byPlayer && actor.goalNode == -1 && scriptNodesPass(w, player, to))
                    {
                        const fx kept[3] = {actor.goal[0], actor.goal[1], actor.goal[2]};
                        int door = -1;
                        actor.fromNode = -1;
                        actor.pos[2] -= lift;
                        detail::walkPlanInto(*w.actors, *w.world, static_cast<int>(state.bits), actor, kWalkStanding,
                                             to, 0, door, true);
                        actor.pos[2] += lift;
                        if (actor.hasGoal && actor.goalNode >= 0)
                        {
                            detail::walkWantDoor(*w.actors, door);
                            actor.thinkMs = 60000;
                            return;
                        }
                        for (int a = 0; a < 3; ++a)
                            actor.goal[a] = kept[a];
                        actor.goalNode = -1;
                        actor.hasGoal = true;
                    }
                }
#endif
                // Held up, or no way known. state.travel[1] counts how long
                // -- but not while it is the player in the way, right by it,
                // with no way round them: it waits for them to move.
                // (Nor is that wait taken off the time it has to get there:
                // it was put on its mark when that ran out, and into the
                // player, if they stood on it. The game's waits.)
                if (!byPlayer)
                    state.travel[1] += ms;
                else
                    actor.moveMs += ms;
                if (distance > fxFromInt(48))
                {
                    // Three seconds of that and it is put on its mark (when
                    // out of sight, above): better to appear there than to go
                    // through a wall to it, and what waits on the script must
                    // not wait for ever.
                    if (state.travel[1] >= 3000)
                        actor.moveMs = 0;
                    return;
                }
                // A mark is often hard against something (the guard's is at
                // the tram's door; a scientist's at the desk he leans on),
                // and then the last of the way is not a walk the rules
                // allow: those few steps are taken straight.
                const fx on[2] = {static_cast<fx>((static_cast<std::int64_t>(d[0]) * step) / distance),
                                  static_cast<fx>((static_cast<std::int64_t>(d[1]) * step) / distance)};
#ifndef HLDS_CHILD
                // (Not into the player, stood on the mark or before it.)
                const fx next[3] = {feet[0] + on[0], feet[1] + on[1], feet[2]};
                if (byPlayer && detail::boxInPlayer(player, next, fxFromInt(16), fxFromInt(72)))
                    return;
#endif
                actor.yaw = fxAtan2Turns(d[1], d[0]);
                actor.pos[0] += on[0];
                actor.pos[1] += on[1];
                if (!actorToFloorAs(*w.world, actor, fxFromInt(18), fxFromInt(36)))
                    actor.pos[2] += static_cast<fx>(
                        (static_cast<std::int64_t>(actor.target[2] - actor.pos[2]) * step) / distance);
                return;
            }
            if (state.phase == kScriptPlaying)
            {
                // Over when its clip is -- seen, as the game sees it, at its
                // monster's next think: a whole tenth of a second on from
                // the think the clip began at (state.timer: how long it has
                // played; travel[1]: when it is seen to be over).
                state.timer += ms;
                if (actor.finished && state.travel[1] == 0)
                    state.travel[1] = ((state.timer + 99) / 100) * 100;
                if (actor.finished && state.timer >= state.travel[1])
                    scriptDone(w, player, index);
            }
        }

        /// CanInterrupt: the map lets it be broken off, its clip has not
        /// said otherwise, and its actor is alive.
        inline bool scriptCanInterrupt(const LogicWorld &w, int index)
        {
            if (index < 0 || index >= w.recordCount ||
                w.records[index].kind != static_cast<std::uint8_t>(LogicKind::Script))
                return false;
            const LogicState &state = w.states[index];
            if ((w.records[index].pad & kScriptNoInterrupt) || state.base[2] != 0)
                return false;
            if (w.actors != nullptr && state.phase != kScriptIdle && state.bits < static_cast<std::uint32_t>(w.actors->count))
                return w.actors->states[state.bits].ai < 5; // (kAiDying: HlActors.hpp)
            return true;
        }

        /// ScriptEntityCancel: a scripted_sequence (not an aiscripted one)
        /// lets its actor go where it stands, its scene unplayed; the
        /// script itself is ready again.
        inline void scriptEntityCancel(LogicWorld &w, int index)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (scriptIsAi(record) || state.phase == kScriptIdle || w.actors == nullptr ||
                state.bits >= static_cast<std::uint32_t>(w.actors->count))
                return;
            ActorState &actor = w.actors->states[state.bits];
            if (actor.script == index)
            {
                if (actor.scriptPhase == kActorMoving)
                    scriptDelayStart(w, index, false);
                // CineCleanup, for a scene that has a clip to play: the
                // actor is put where its body is in the clip it is in (its
                // root bone; a sitter's is in front of the wall he leans
                // on), unless that is less than 8 away, and let down to the
                // floor -- back where it was if that is in something.
                const ModelView *model = actorModel(*w.actors, actor);
                if (record.extra[1] != 0 && !(record.pad & kScriptNoScriptMovement) && model != nullptr &&
                    actor.clip >= 0 && actor.ai < 5 && w.world != nullptr)
                {
                    static BoneMatrix bones[kModelMaxBones];
                    poseModel(*model, actor.clip, actor.frame, bones, nullptr, actor.blend.value);
                    fx sine, cosine;
                    fxSinCos(actor.yaw, sine, cosine);
                    const fx root[2] = {actor.pos[0] + fxMul(bones[0].t[0], cosine) - fxMul(bones[0].t[1], sine),
                                        actor.pos[1] + fxMul(bones[0].t[0], sine) + fxMul(bones[0].t[1], cosine)};
                    const fx d[3] = {root[0] - actor.pos[0], root[1] - actor.pos[1], 0};
                    if (!fxLengthBelow(d, fxFromInt(8)))
                    {
                        const fx was[3] = {actor.pos[0], actor.pos[1], actor.pos[2]};
                        actor.pos[0] = root[0];
                        actor.pos[1] = root[1];
                        const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36 + 1)};
                        const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36 - 256)};
                        const Trace tr = traceHull(w.world->standing, from, to);
                        if (tr.startSolid || tr.allSolid)
                        {
                            for (int k = 0; k < 3; ++k)
                                actor.pos[k] = was[k];
                        }
                        else if (tr.fraction < kFractionOne)
                        {
                            actor.pos[2] = tr.endPos[2] - fxFromInt(36);
                        }
                    }
                }
                actor.script = -1;
                actor.scriptPhase = kActorFree;
                if (actor.ai < 5)
                    actorRest(actor);
                scriptRouse(w, static_cast<int>(state.bits), false);
            }
            state.phase = kScriptIdle;
            state.running = false;
            state.base[1] = 0;
            state.timer = -1;
        }

        /// CancelScript: every script of its name lets go (or it alone, with
        /// none).
        inline void scriptCancel(LogicWorld &w, PlayerState &player, int index)
        {
            (void)player;
            if (index < 0 || index >= w.recordCount)
                return;
            const std::uint16_t name = w.records[index].name;
            if (name == 0)
            {
                scriptEntityCancel(w, index);
                return;
            }
            for (int i = logicFirstNamed(w, name); i >= 0; i = logicNextNamed(w, i))
            {
                if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::Script))
                    scriptEntityCancel(w, i);
            }
        }

        /// Someone able to say the line of the scripted_sentence at
        /// `index` says it, and its targets fire; false if there is nobody
        /// (HlAiTalk.hpp).
        inline bool sentenceSpeak(LogicWorld &w, PlayerState &player, int index);

        /// A scripted_sentence's thinking (FindThink, DelayThink): it looks
        /// for its speaker when told, or by itself if it has no name; said,
        /// it waits out the line and its refire before it may be again.
        inline void sentenceTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (state.dead || state.phase < 0)
                return;
            state.phase -= ms;
            if (state.phase > 0)
                return;
            if (!state.running)
            {
                // DelayThink: ready again.
                state.running = true;
                state.phase = (record.flags & kLogicStartOpen) ? 100 : -1;
                return;
            }
            if (sentenceSpeak(w, player, index))
            {
                if (record.maxs[0] & kSentenceOnce)
                    state.dead = true;
                state.running = false;
                state.phase = static_cast<std::int32_t>(record.extra[1] + record.extra[3]);
                if (state.phase <= 0)
                    state.phase = 1;
            }
            else
            {
                state.phase = static_cast<std::int32_t>(record.extra[3]) + 500;
            }
        }

        /// Every actor's clip moved on, and the targets its clip's events
        /// name fired as they are passed.
        inline void xenEvent(LogicWorld &w, PlayerState &player, int index, std::uint32_t event); // (HlXen.hpp)

        inline void actorsTick(LogicWorld &w, PlayerState &player, int ms)
        {
            if (w.actors == nullptr)
                return;
            for (int i = 0; i < w.actors->count; ++i)
            {
                ActorState &actor = w.actors->states[i];
                if (!actor.active)
                    continue;
                const std::uint32_t before = actorAdvance(*w.actors, actor, ms);
                const ModelView *model = actorModel(*w.actors, actor);
                if (model != nullptr && actor.clip >= 0)
                {
                    const ModelClip &clip = model->clips[actor.clip];
                    // (A clip that goes round has come back to its start.)
                    const bool wrapped = actor.frame < before;
                    for (int e = 0; e < clip.eventCount; ++e)
                    {
                        const ModelEvent &event = model->events[clip.firstEvent + e];
                        const std::uint32_t at = static_cast<std::uint32_t>(event.frame) << 8;
                        // Passed this tick -- or the clip began on it, or
                        // went round past it.
                        const bool passed = wrapped ? (at > before || at <= actor.frame)
                                                    : ((before < at && at <= actor.frame) ||
                                                       (at == 0 && before == 0 && actor.frame > 0));
                        if (!passed)
                            continue;
                        // (The monster's own: its AI sees to those -- a plant's,
                        // HlXen.hpp.)
                        if (event.kind == kEventMonster)
                        {
                            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Xen))
                                xenEvent(w, player, i, event.target);
                            continue;
                        }
                        // The scene may (no longer) be broken off -- unless
                        // the map says it never may (AllowInterrupt).
                        if (event.kind == kEventInterrupt)
                        {
                            if (actor.script >= 0 && actor.script < w.recordCount &&
                                !(w.records[actor.script].pad & kScriptNoInterrupt))
                                w.states[actor.script].base[2] = event.target == 0 ? 1 : 0;
                            continue;
                        }
                        if (event.kind == kEventFire)
                        {
                            // (Whatever it is doing: the game's
                            // SCRIPT_EVENT_FIREEVENT is any clip's.)
                            if (w.nameHashes == nullptr)
                                continue;
                            for (int n = 1; n < w.nameCount; ++n)
                            {
                                if (w.nameHashes[n] == event.target)
                                    logicFire(w, player, static_cast<std::uint16_t>(n), actor.script,
                                              kUseToggle, 0);
                            }
                            continue;
                        }
                        // Its body hitting the floor, if there is floor
                        // under it: one of two thuds, the heavy one lower.
                        if (event.kind == kEventBodyDrop)
                        {
                            if (w.heard != nullptr && !actor.airborne)
                                w.heard->add(((actor.frame >> 8) ^ i) & 1 ? CommonSound::BodyDrop4
                                                                          : CommonSound::BodyDrop3,
                                             actor.pos, 127, kRadiusLarge, event.target != 0 ? 90 : 100);
                            continue;
                        }
                        // A sound of its own: a footstep in its walk, a
                        // word in its scene. From where it is -- its mouth,
                        // for what it says -- at full volume, heard only
                        // near (the game's ATTN_IDLE; Opposing Force's own
                        // further, ATTN_NORM).
                        if (w.heard == nullptr || w.modelSounds == nullptr)
                            continue;
                        int low = 0, high = w.modelSoundCount - 1, found = -1;
                        while (low <= high && found < 0)
                        {
                            const int middle = (low + high) / 2;
                            if (w.modelSounds[middle].hash == event.target)
                                found = middle;
                            else if (w.modelSounds[middle].hash < event.target)
                                low = middle + 1;
                            else
                                high = middle - 1;
                        }
                        if (found < 0)
                            continue;
                        const bool voice = event.kind == kEventVoice || event.kind == kEventVoiceFar;
                        const bool far = event.kind == kEventSoundFar || event.kind == kEventVoiceFar;
                        const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(voice ? 60 : 4)};
                        // (What it says is said on its voice, as its other
                        // lines are: a new line of its own cuts it, the
                        // world's sounds never.)
                        w.heard->add(w.modelSounds[found].sound, from, 127, far ? kRadiusMedium : kRadiusSmall,
                                     voice ? kSoundSpoken : std::uint8_t(0), 100,
                                     voice ? static_cast<std::uint16_t>(kSoundTagActor | i) : std::uint16_t(0));
                    }
                }
                actorPlaceBox(*w.actors, i);
            }
        }
    } // namespace detail

    // ------------------------------------------------------------------ fans

    namespace detail
    {
        /// How a turning platform is turned, `phase` (Q30) of the way along
        /// its travel: built turned, it is unturned at the far end (and the
        /// other way about for one that starts there).
        inline std::uint16_t platYaw(const LogicRecord &record, std::int32_t phase)
        {
            const auto turn = static_cast<std::int32_t>(record.extra[0]);
            const std::int32_t along = (record.flags & kLogicStartOpen) ? phase : kFractionOne - phase;
            return static_cast<std::uint16_t>((static_cast<std::int64_t>(turn) * along) >> kFractionShift);
        }

        /// A platform that travels and turns: whoever stands on it goes and
        /// turns with it.
        inline void platTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (record.brush == kNoBrush)
                return;
            // One that is not switched goes when stood on, and comes back
            // three seconds after it gets there.
            if (!(record.flags & kLogicToggle) && state.move == MoveState::AtBottom && player.onGround &&
                player.groundMover == static_cast<int>(record.brush))
                moverStart(w, index, MoveState::GoingUp);
            if (state.move != MoveState::GoingUp && state.move != MoveState::GoingDown)
                return;
            const bool up = state.move == MoveState::GoingUp;
            const fx distance = fxLength(state.travel);
            std::int32_t step = kFractionOne;
            if (distance > 0 && record.speed > 0)
            {
                const std::int64_t travelMs = (static_cast<std::int64_t>(distance) * 1000) / record.speed;
                if (travelMs > ms)
                    step = static_cast<std::int32_t>((static_cast<std::int64_t>(ms) << kFractionShift) / travelMs);
            }
            std::int32_t phase = up ? state.phase + step : state.phase - step;
            if (phase > kFractionOne || phase < state.phase - step - 1)
                phase = kFractionOne;
            if (phase < 0)
                phase = 0;
            fx pos[3];
            for (int a = 0; a < 3; ++a)
                pos[a] = state.base[a] + static_cast<fx>((static_cast<std::int64_t>(state.travel[a]) * phase) >> kFractionShift);
            const BrushState &was = w.brushStates[record.brush];
            const fx from[3] = {was.pos[0], was.pos[1], was.pos[2]};
            const std::uint16_t fromYaw = was.angles[kYaw];
            if (PlayerState *by = carryBrush(w, player, record.brush, pos, platYaw(record, phase)))
            {
                // CFuncPlat::Blocked: one point of crushing, and back the way
                // it came.
                brushPutBack(w, record.brush, from, fromYaw);
                logicHurt(*by, 1, 0, kDmgCrush);
                state.move = up ? MoveState::GoingDown : MoveState::GoingUp;
                return;
            }
            state.phase = phase;
            if (phase == (up ? kFractionOne : 0))
            {
                state.move = up ? MoveState::AtTop : MoveState::AtBottom;
                recordSound(w, index, true);
                if (up && !(record.flags & kLogicToggle))
                    state.timer = 3000;
                if (record.target != 0)
                    logicUseTargets(w, player, index, kUseToggle, 0);
            }
        }

        /// Where a pendulum began, turned as its "angles" were (the cook's
        /// move[1] and move[2]; none on a map cooked before), and `at` (Q8)
        /// round its axis from there.
        inline void pendulumAngles(const LogicRecord &record, std::int64_t at, std::uint16_t *angles)
        {
            const auto start = static_cast<std::uint32_t>(record.move[1]);
            angles[kPitch] = static_cast<std::uint16_t>(start);
            angles[kYaw] = static_cast<std::uint16_t>(start >> 16);
            angles[kRoll] = static_cast<std::uint16_t>(record.move[2]);
            angles[record.extra[0] % 3] = static_cast<std::uint16_t>(angles[record.extra[0] % 3] + (at >> 8));
        }

        /// A brush that swings (CPendulum::Swing): pulled towards the middle
        /// of its distance, so hard that from rest at one end it just reaches
        /// the other at its speed, and never faster; with damping, that most
        /// dies away until, slow enough, it stops at the middle. Its state:
        /// travel[0] how far round it is from where it began, `speed` how
        /// fast it turns, travel[1] the most it may (all Q8 of the record's
        /// units); bits 1 while it goes back to where it began.
        inline void pendulumTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (record.brush == kNoBrush || !state.running || record.speed <= 0 || record.move[0] == 0)
                return;
            const std::int64_t most = static_cast<std::int64_t>(record.speed) << 8;
            std::int64_t at = state.travel[0], speed = state.speed;
            if (state.bits & 1)
            {
                // Back to where it began, at its speed, and still.
                const std::int64_t step = most * ms / 1000;
                at = at > step ? at - step : (at < -step ? at + step : 0);
                if (at == 0)
                    state.running = false, state.bits = 0;
                speed = 0;
            }
            else
            {
                const std::int64_t distance = static_cast<std::int64_t>(record.move[0]) << 8;
                const std::int64_t accel = most * most / (2 * (distance < 0 ? -distance : distance));
                speed += (at - distance / 2 > 0 ? -accel : accel) * ms / 1000;
                std::int64_t limit = most;
                if (record.extra[1] != 0)
                {
                    // (m_damp is "damp" / 1000 a second -- extra[1] is in
                    // thousandths of "damp"; under 30 degrees a second it is
                    // done.)
                    std::int64_t damped = state.travel[1];
                    damped -= damped * static_cast<std::int64_t>(record.extra[1]) * ms / 1000000000;
                    state.travel[1] = static_cast<fx>(damped);
                    limit = damped;
                    if (damped < (static_cast<std::int64_t>(30 * 65536 / 360) << 8))
                    {
                        at = distance / 2;
                        speed = 0;
                        state.running = false;
                    }
                }
                speed = speed > limit ? limit : (speed < -limit ? -limit : speed);
                at += speed * ms / 1000;
            }
            state.travel[0] = static_cast<fx>(at);
            state.speed = static_cast<fx>(speed);
            std::uint16_t angles[3];
            pendulumAngles(record, at, angles);
            logicPlaceBrushTurned(w, record.brush, state.base, angles);
            // What it swings into is pushed out of its way; and what it
            // touches, its "dmg" hurts by how fast it goes -- dmg * speed /
            // 100, in degrees a second -- and throws (CPendulum::Touch).
            const bool inside = w.movers[record.brush].solid && playerInsideBrush(w, player, record.brush);
            if (inside)
                pushOutOfBrush(w, player, record.brush);
            if (record.damage > 0 && (inside || player.touchedMover == static_cast<int>(record.brush)))
            {
                const std::int64_t degrees = (static_cast<std::int64_t>(speed < 0 ? -speed : speed) * 360 / 65536) >> 8;
                const int hurt = static_cast<int>(record.damage * degrees / 100);
                shoveFromBrush(w, player, record.brush, fxFromInt(hurt));
                if (hurt > 0)
                    logicHurt(player, hurt, 0, kDmgCrush);
            }
        }

        /// A wheel where it is round to (`phase`, 0..65536 of its distance).
        inline void momentaryPlace(LogicWorld &w, int index)
        {
            const LogicRecord &record = w.records[index];
            const LogicState &state = w.states[index];
            if (record.brush == kNoBrush)
                return;
            std::uint16_t angles[3];
            hingeRest(record, angles);
            const int axis = static_cast<int>(record.extra[0] % 3);
            angles[axis] = static_cast<std::uint16_t>(
                angles[axis] + ((static_cast<std::int64_t>(record.move[0]) * state.phase) >> 16));
            logicPlaceBrushTurned(w, record.brush, state.base, angles);
        }

        /// A wheel turned by hand, a frame on: round at its speed, to its end
        /// -- or, let go of, one that goes back by itself (`state.bits` 1)
        /// back at its return speed (move[1]), to where it started. What it
        /// targets is told how far round it is: a momentary_door goes as far
        /// along, and anything else is used (USE_SET), as the game's
        /// UpdateTarget does while the wheel turns -- a door opens.
        inline void momentaryTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            // (Held: let go of when no USE has come for a tenth of a second.)
            if (state.running && state.hurt > 0 && (state.hurt -= ms) <= 0)
            {
                state.hurt = 0;
                state.running = false;
                if (record.move[1] > 0 && state.phase > 0)
                    state.bits = 1;
#if HLDS_WITH(DECAY)
                // (All the way round, one with something to do there does it,
                // and stays: its `netName`.)
                if (record.netName != 0 && state.phase >= 65536)
                {
                    state.bits = 0;
                    logicFire(w, player, record.netName, index, kUseToggle, 0);
                }
#endif
            }
            const bool returning = state.bits == 1;
            if (record.brush == kNoBrush || (!state.running && !returning))
                return;
            const std::int64_t distance = record.move[0] < 0 ? -record.move[0] : record.move[0];
            if (distance == 0)
            {
                state.running = false;
                state.bits = 0;
                return;
            }
            const fx speed = returning ? record.move[1] : record.speed;
            const std::int64_t step = (static_cast<std::int64_t>(speed) * ms * 65536) / (1000 * distance);
            std::int64_t at = state.phase + (returning || state.speed < 0 ? -step : step);
            if (at <= 0 || at >= 65536)
            {
                // (At its end, one that is held stays held: let go of there,
                // it may still go back.)
                at = at <= 0 ? 0 : 65536;
                if (state.hurt <= 0 || returning)
                    state.running = false;
                state.bits = 0;
            }
            state.phase = static_cast<std::int32_t>(at);
            momentaryPlace(w, index);
            for (int r = 0; r < w.recordCount && record.target != 0; ++r)
            {
                const LogicRecord &other = w.records[r];
                if (other.name == record.target && other.kind == static_cast<std::uint8_t>(LogicKind::MomentaryDoor))
                    w.states[r].timer = state.phase;
                // (Every wheel that moves the same thing goes round with
                // it, as far round as it is: UpdateAllButtons. A bridge
                // built as a wheel turns so.)
                if (r != index && other.target == record.target &&
                    other.kind == static_cast<std::uint8_t>(LogicKind::MomentaryButton))
                {
                    w.states[r].phase = state.phase;
                    momentaryPlace(w, r);
                }
            }
            // (Ten times a second, `timer` counting down to it: the game's
            // is each time the player's USE comes in, or its Return thinks --
            // which, all the way back, tells nothing more.)
            if (record.target != 0 && state.timer < 0 && (!returning || state.phase > 0))
            {
                state.timer = 100;
                logicFire(w, player, record.target, index, kUseSet, 0);
            }
        }

        /// What a wheel moves, a frame on: towards as far along as the wheel
        /// is round (`timer`), at its speed -- pushing the player and the
        /// boxes as a door does, and carrying what stands on it. Blocked, it
        /// stays where it is until the way is clear. Its move sound is heard
        /// from when it sets off (`running`), and its stop once it has been
        /// still a tenth of a second -- the game's door is moved again by
        /// each USE_SET, and stops when none has come for that long.
        inline void momentaryDoorTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (record.brush == kNoBrush)
                return;
            if (state.phase == state.timer)
            {
                // (`hurt`: how long it has been still.)
                if (state.running && (state.hurt += ms) >= 100)
                {
                    state.running = false;
                    recordSound(w, index, true);
                }
                return;
            }
            state.hurt = 0;
            if (!state.running)
            {
                state.running = true;
                recordSound(w, index, false);
            }
            const fx length = fxLength(record.move);
            const std::int64_t step =
                length > 0 ? (static_cast<std::int64_t>(record.speed) * ms * 65536) / (static_cast<std::int64_t>(length) * 1000) : 65536;
            const std::int64_t d = static_cast<std::int64_t>(state.timer) - state.phase;
            const std::int32_t to =
                static_cast<std::int32_t>(d > step ? state.phase + step : (d < -step ? state.phase - step : state.timer));
            fx pos[3];
            for (int a = 0; a < 3; ++a)
                pos[a] = state.base[a] + static_cast<fx>((static_cast<std::int64_t>(record.move[a]) * to) >> 16);
            if (moveBrush(w, player, record.brush, pos))
                state.phase = to;
        }

        inline void rotatingTick(LogicWorld &w, PlayerState &player, int index, int ms)
        {
            const LogicRecord &record = w.records[index];
            LogicState &state = w.states[index];
            if (record.brush == kNoBrush)
                return;

            // Its speed creeps towards full or towards nothing in steps of a
            // tenth of a second; state.phase counts the milliseconds between.
            const fx full = record.speed;
            const fx step = static_cast<fx>(record.extra[1]);
            const bool forwards = full >= 0;
            state.phase += ms;
            while (state.phase >= 100)
            {
                state.phase -= 100;
                fx magnitude = forwards ? state.speed : -state.speed;
                const fx top = forwards ? full : -full;
                if (state.running && magnitude < top)
                    magnitude = magnitude + step > top ? top : magnitude + step;
                else if (!state.running && magnitude > 0)
                    magnitude = magnitude - step < 0 ? 0 : magnitude - step;
                state.speed = forwards ? magnitude : -magnitude;
            }
            if (state.speed == 0)
                return;

            const int axis = static_cast<int>(record.extra[0] % 3);
            std::uint16_t angles[3] = {0, 0, 0};
            const std::uint16_t before = static_cast<std::uint16_t>(state.bits);
            const auto turn = fxTimesMs(state.speed, ms);
            angles[axis] = static_cast<std::uint16_t>(before + turn);
            // With the player nowhere near, only how it is DRAWN is kept up:
            // where its faces are for the collision is worked out again when
            // someone comes within reach of it. (Its box holds it at any
            // angle, so "near" does not depend on which.)
            const MoverHull &hull = w.movers[record.brush];
            if (!playerTouchesBox(player, hull.mins, hull.maxs, fxFromInt(96)))
            {
                w.brushStates[record.brush].angles[axis] = angles[axis];
                state.bits = angles[axis];
#if HLDS_WITH(DECAY)
                w.coop.value.place(record.brush);
#endif
                return;
            }
            const bool rider = player.onGround && player.groundMover == static_cast<int>(record.brush);
            const fx stood[3] = {player.origin[0], player.origin[1], player.origin[2]};
            logicPlaceBrushTurned(w, record.brush, state.base, angles);
            const bool met = !rider && playerInsideBrush(w, player, record.brush);
            if (rider || met)
            {
                // What it turns into, or carries, it carries round with it
                // (the engine's SV_PushRotate): where the player was in its
                // space as it stood, taken to where that is now.
                std::uint16_t was[3] = {0, 0, 0};
                was[axis] = before;
                fx delta[3];
                arcDelta(was, angles, w.movers[record.brush].origin, player.origin, delta);
                pushPlayer(w, player, record.brush, delta);
            }
            if (playerInsideBrush(w, player, record.brush))
            {
                // Blocked: it does not turn this frame, and its "dmg" crushes
                // (CFuncRotating::Blocked) -- and one that hurts by its touch
                // hurts by how fast it goes, and throws them off (HurtTouch:
                // a tenth of its degrees a second).
                angles[axis] = before;
                logicPlaceBrushTurned(w, record.brush, state.base, angles);
                for (int a = 0; a < 3; ++a)
                    player.origin[a] = stood[a]; // (put back, as the engine does)
                if (record.damage > 0)
                    logicHurt(player, record.damage, 0, kDmgCrush);
                if (record.flags & kLogicTouch)
                {
                    const fx speed = state.speed < 0 ? -state.speed : state.speed;
                    const int hurt = static_cast<int>((static_cast<std::int64_t>(speed) * 360 + 32768) / 65536 / 10);
                    shoveFromBrush(w, player, record.brush, fxFromInt(hurt));
                    if (hurt > 0)
                        logicHurt(player, hurt, 0, kDmgCrush);
                }
                return;
            }
            // (One that hurts by its touch hurts whoever it meets: carried
            // round by it, or walked into it.)
            if ((record.flags & kLogicTouch) && (met || player.touchedMover == static_cast<int>(record.brush)))
            {
                const fx speed = state.speed < 0 ? -state.speed : state.speed;
                const int hurt = static_cast<int>((static_cast<std::int64_t>(speed) * 360 + 32768) / 65536 / 10);
                shoveFromBrush(w, player, record.brush, fxFromInt(hurt));
                if (hurt > 0)
                    logicHurt(player, hurt, 0, kDmgCrush);
            }
            state.bits = angles[axis];
        }
    } // namespace detail

    // ------------------------------------------------------------------ use

#if HLDS_WITH(OPFOR)
    namespace detail
    {
        inline void ctfGenericGoes(LogicWorld &w, PlayerState &player, int i);
    }
#endif
#if HLDS_WITH(DECAY)
    namespace decay // (HlDecay.hpp)
    {
        inline void logicUse(LogicWorld &w, PlayerState &player, int index, int caller, int useType, int depth);
        inline void logicTick(LogicWorld &w, PlayerState &player, int index, int ms);
    } // namespace decay
#endif
#if HLDS_WITH(UNITS)
    namespace units // (HlUnits.hpp)
    {
        inline void chargerShow(LogicWorld &w, const PlayerState &player, int index, int ms);
        inline void beamCarried(const LogicWorld &w, const LogicRecord &record, fx *from, fx *to);
#if HLDS_WITH(HALFLIFE)
        inline void hitsForgotten(LogicWorld &w, int index);
        inline void hitsTick(LogicWorld &w, PlayerState &player, int index);
#endif
    }
#endif

    inline void logicUse(LogicWorld &w, PlayerState &player, int index, int caller, int useType,
                         int depth)
    {
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (state.dead)
            return;
#if HLDS_WITH(DECAY)
        // (The partner's console: a charger alone, which gives to the player
        // here; the rest is the host's to use.)
        if (w.coop.value.guest && !logicContinuousUse(record))
            return;
#endif

        switch (static_cast<LogicKind>(record.kind))
        {
        case LogicKind::Door:
        case LogicKind::DoorRotating:
            // Only from rest: at the bottom, or at the top if it is the kind
            // that stays there.
#if HLDS_WITH(DECAY)
            // (Decay's, of that kind, told ON only leave their bottom, and
            // told OFF only their top: what shuts its airlocks goes on
            // telling them for as long as the two stand inside.)
            if (activeGame == kGameDecay && (record.flags & kLogicToggle) && useType != kUseToggle &&
                state.move != (useType == kUseOn ? MoveState::AtBottom : MoveState::AtTop))
                break;
#endif
            if (state.move == MoveState::AtBottom ||
                ((record.flags & kLogicToggle) && state.move == MoveState::AtTop))
                detail::doorActivate(w, player, index);
            break;

        case LogicKind::Button:
            if (state.move == MoveState::GoingUp || state.move == MoveState::GoingDown)
                break;
            if (state.move == MoveState::AtTop)
            {
                // Already in: only a toggle that is not held in can be pressed
                // again, and that sends it back out.
                if ((record.flags & kLogicToggle) && record.waitMs >= 0)
                    detail::moverStart(w, index, MoveState::GoingDown);
                break;
            }
            if (logicMasterAllows(w, index))
            {
                detail::unlockedSound(w, index);
                detail::moverStart(w, index, MoveState::GoingUp);
            }
            else
                detail::lockedSound(w, index);
            break;

#if HLDS_WITH(OPFOR)
        case LogicKind::CtfGeneric:
            // (Used, by anyone: as if walked into by nobody.)
            if (state.timer < 0)
                detail::ctfGenericGoes(w, player, index);
            break;

        case LogicKind::HudIcon:
            // (CHUDIconTrigger::Use: shown, hidden or turned over -- and then
            // the only one shown in its slot.)
            if (!logicMasterAllows(w, index))
                break;
            logicUseTargets(w, player, index, kUseToggle, depth);
            state.running = useType == kUseOn ? true : (useType == kUseOff ? false : !state.running);
            for (int i = 0; state.running && i < w.recordCount; ++i)
            {
                if (i != index && w.records[i].kind == record.kind && w.records[i].extra[0] == record.extra[0])
                    w.states[i].running = false;
            }
            break;
#endif

        case LogicKind::Breakable:
            // By name it breaks at once, whatever it can take -- except the
            // glass that never does.
            if (breakMaterial(record) != 7)
                detail::breakIt(w, player, index, depth);
            break;

        case LogicKind::Pushable:
            if (record.flags & kLogicBreaks)
                detail::breakIt(w, player, index, depth);
            break;

        case LogicKind::TriggerHurt:
        case LogicKind::TriggerPush:
            // On and off. state.running is "off".
            state.running = useType == kUseOn ? false : (useType == kUseOff ? true : !state.running);
            break;

        case LogicKind::WallToggle:
            if (record.brush != kNoBrush)
            {
                const bool on = w.brushStates[record.brush].active;
                const bool want = useType == kUseOn ? true : (useType == kUseOff ? false : !on);
                logicSetBrushActive(w, record.brush, want);
            }
            break;

        case LogicKind::TriggerRelay:
            logicUseTargets(w, player, index, record.useType, depth);
            if (record.flags & kLogicFireOnce)
                state.dead = true;
            break;

        case LogicKind::MultiManager:
            if (state.running && !(record.flags & kLogicThread))
                break; // still working through the last use
            state.running = true;
            // Who set it going is who its targets are used by, as the game's
            // m_hActivator: a train's track change goes only for its train,
            // and a train passing a corner can set it off through a chain of
            // these (ba_tram3's change_mm2 -> change_mm3 -> goingdown).
            state.bits = static_cast<std::uint32_t>(detail::activatorOf(w, caller) + 1);
            for (int a = 0; a < record.auxCount; ++a)
            {
                const LogicAux &out = w.aux[record.firstAux + a];
#if HLDS_WITH(DECAY)
                if (record.flags & kLogicTakesAway)
                {
                    logicEnqueue(w, 0, out.target, kUseToggle, index, static_cast<std::int32_t>(out.delayMs));
                    continue;
                }
#endif
                logicEnqueue(w, out.target, 0, kUseToggle, index, static_cast<std::int32_t>(out.delayMs));
            }
            // Usable again once its last has gone off (logicTick), as the
            // game's think gives its use back; with nothing queued, at once.
            state.timer = -1;
            state.running = detail::managerPending(w, index);
            break;

        case LogicKind::MultiSource:
        {
            // Whoever used it has their input flipped; when all are on, it
            // fires. One with no inputs is on, and fires each time it is
            // used, as the game has it: Boot Camp's way out of ofboot2 and
            // ofboot3 is a door that, shutting, uses one (its netname), whose
            // target is the change of level.
            for (int a = 0; a < record.auxCount && a < 32; ++a)
            {
                if (w.aux[record.firstAux + a].target == caller)
                    state.bits ^= 1u << a;
            }
            const std::uint32_t all = record.auxCount >= 32 ? 0xFFFFFFFFu : ((1u << record.auxCount) - 1u);
            // It was on, if only for part of this tick: what it masters is
            // let through until the next. A slow frame can hold both its
            // switching on and off (Lambda Core's holding cells are on for a
            // tenth of a second), and the teleport it masters would never
            // see it on.
            if (state.bits == all)
                state.hurt = 1;
            if (logicMasterAllows(w, index) && state.bits == all && logicGlobalAllows(w, record))
                logicUseTargets(w, player, index, kUseToggle, depth);
            break;
        }

        case LogicKind::Train:
            // Used while stopped, it sets off; used while going, it stops
            // where it is and carries on to the same corner when used again.
            if (!state.running)
            {
                state.running = true;
                detail::trainNext(w, player, index);
            }
            else
            {
                state.running = false;
                state.move = MoveState::AtBottom;
                state.timer = -1;
                state.bits &= ~detail::kTrainPassing;
                // Heard stopping, as the game has it; and its move sound
                // stops with it, which in the game it does not (it went on
                // round until the train moved again).
                detail::recordSound(w, index, true);
            }
            break;

        case LogicKind::Sentence:
            // (Not while it is being said, or waiting to be said again.)
            if (state.running)
                state.phase = 0;
            break;

        case LogicKind::Script:
            // Told to start. Holding its actor already: off it goes. Without
            // one: it asks for it now, and keeps asking.
            if (w.actors == nullptr)
            {
                // No actors at all (nothing was cooked for them): the script
                // is over at once, so that what waits on it does not wait
                // for ever.
                state.dead = !(record.flags & kLogicToggle);
                logicUseTargets(w, player, index, kUseToggle, depth);
                break;
            }
            if (state.phase == detail::kScriptHolding)
            {
                // (Still settling on its mark: it plays when it has.)
                if (state.timer > 0)
                    state.running = true;
                else
                    detail::scriptPlay(w, player, index);
            }
            else if (state.phase == detail::kScriptMoving)
            {
                state.running = true; // it plays when it gets there
            }
            else if (state.phase == detail::kScriptIdle)
            {
                state.running = true;
                state.timer = 0;
            }
            break;

        case LogicKind::TrackTrain:
            // Started if it is stopped, stopped if it is going; "on" and
            // "off" only ever do the one.
            if (state.speed == 0)
            {
                if (useType != kUseOff && record.speed != 0)
                {
                    state.speed = record.speed;
                    detail::trainStarts(w, index);
                }
            }
            else if (useType != kUseOn)
            {
                state.speed = 0;
                detail::trainBrakes(w, index);
            }
            break;

        case LogicKind::TrackChange:
        {
            // Only at rest at either end. Its train, on the track it is at
            // the end of: at rest on it, it is carried; on its way, or near
            // but not on it, nothing happens; elsewhere, it goes without it.
            // An autochange is set off only by its train, and only from the
            // end it starts at: down from the top, or up from the bottom
            // (kLogicStartOpen: of1a5's lift).
            const bool top = state.move == detail::kLiftAtTop;
            if ((!top && state.move != detail::kLiftAtFoot) || record.brush == kNoBrush)
                break;
            const bool autoChange = (record.flags & kLogicSelfDriven) != 0;
            const int train = static_cast<int>(state.bits);
            const bool atStart = top == ((record.flags & kLogicStartOpen) == 0);
            if (autoChange && (!atStart || detail::activatorOf(w, caller) != train))
                break;
            const auto node = static_cast<std::uint16_t>(top ? record.extra[1] : record.extra[2]);
            const detail::LiftTrain code = detail::trackChangeEvaluate(w, index, node);
            if (code == detail::LiftTrain::Blocking || (autoChange && code != detail::LiftTrain::Following))
                break;
            detail::trackChangeStart(w, index, code == detail::LiftTrain::Following);
            break;
        }

        case LogicKind::Rotating:
            // Spinning, it is told to stop, and always winds down. Stopped,
            // it winds up if it is the kind that does, or is simply at speed.
            if (state.running)
            {
                state.running = false;
            }
            else
            {
                state.running = true;
                if (!(record.flags & kLogicToggle))
                    state.speed = record.speed;
            }
            break;

        case LogicKind::Tank:
            // One that is not for a player's hands is switched on and off;
            // one that is, is taken at its controls (tankUse, HlMonsters.hpp).
            if (!(record.maxs[0] & kTankCanControl))
            {
                const bool on = useType == kUseToggle ? !state.running : useType != kUseOff;
                state.running = on;
                state.timer = -1;
            }
            break;

        case LogicKind::Repel:
            // His rope (HlMilitary.hpp's repelTick), once.
            state.running = true;
            break;

        case LogicKind::MortarField:
            // Called in: the shells are on their way (mortarTick), on
            // whoever called them if that is how it aims.
            state.running = true;
            for (int a = 0; a < 3; ++a)
                state.base[a] = player.origin[a];
            break;

        case LogicKind::MomentaryButton:
            // Held (the player's USE, each frame it is: useHeld), as the game
            // has it: taken hold of again, it turns the other way, from its
            // start forwards and from its end back; it turns while the USE
            // goes on coming in, and is let go of a tenth of a second after
            // the last (`hurt`, the ms left). Then one that goes back by itself
            // does (CMomentaryRotButton::Off).
            if (w.useHeld.value)
            {
                if (state.hurt <= 0)
                {
                    if (state.bits == 1 || state.phase <= 0)
                        state.speed = 1;
                    else if (state.phase >= 65536)
                        state.speed = -1;
                    else
                        state.speed = -state.speed;
                    state.bits = 0;
                    detail::recordSound(w, index, false);
                }
                state.running = true;
                state.hurt = 100;
                break;
            }
            // Where USE is not known to be held (a guest's, in a match), from
            // one USE to the next -- or to its end, and back from there the
            // next time. Let go of, one that goes back by itself does, and
            // taken hold of again, it turns on from there.
            state.hurt = 0;
            if (state.running)
            {
                state.running = false;
                if (record.move[1] > 0 && state.phase > 0)
                    state.bits = 1;
            }
            else
            {
                if (state.bits == 1)
                    state.speed = 1;
                else if (state.phase >= 65536)
                    state.speed = -1;
                else if (state.phase <= 0)
                    state.speed = 1;
                state.bits = 0;
                state.running = true;
                detail::recordSound(w, index, false);
            }
            break;

        case LogicKind::ChangeLevel:
            // Not while the player is outside its landmark's volumes, if it
            // has any (LogicKind::Transition).
            if (!detail::inTransition(w, player, record.extra[1]))
                break;
            // Its own targets first, as the game does; then the map changes
            // -- at the end of this frame, by the caller.
            logicUseTargets(w, player, index, kUseToggle, depth);
            if (w.pendingChange < 0)
                w.pendingChange = index;
            break;

        case LogicKind::Ambient:
            // Something that loops is switched on and off (whoever plays the
            // sounds reads `running`); anything else is heard once, now.
            if (record.flags & kLogicToggle)
            {
                state.running = useType == kUseToggle ? !state.running : useType != kUseOff;
            }
            else if (w.heard != nullptr && useType != kUseOff && record.extra[3] != 0 && record.netName != 0 &&
                     w.actors != nullptr)
            {
                // A line with a speaker: from where they stand, if they are
                // there to say it; from everywhere, as before, if not.
                const fx *from = nullptr;
                fx mouth[3];
                int speaker = -1;
                for (int i = 0; i < w.actors->count && from == nullptr; ++i)
                {
                    const ActorState &actor = w.actors->states[i];
                    if (!actor.active || actor.name != record.netName)
                        continue;
                    mouth[0] = actor.pos[0];
                    mouth[1] = actor.pos[1];
                    mouth[2] = actor.pos[2] + fxFromInt(60);
                    from = mouth;
                    speaker = i;
                }
                // (Whose it is: their mouth moves as it is heard.)
                w.heard->add(static_cast<std::uint16_t>(record.extra[0]), from, static_cast<int>(record.extra[2]),
                             from != nullptr ? kRadiusLarge : kRadiusEverywhere,
                             speaker >= 0 ? kSoundSentence : std::uint8_t(kSoundSentence | kSoundLogic), record.pad,
                             speaker >= 0 ? static_cast<std::uint16_t>(kSoundTagActor | speaker)
                                          : static_cast<std::uint16_t>(index));
            }
            else if (w.heard != nullptr && useType != kUseOff)
            {
                w.heard->add(static_cast<std::uint16_t>(record.extra[0]),
                             record.extra[1] == 0 ? nullptr : record.move,
                             static_cast<int>(record.extra[2]), static_cast<int>(record.extra[1]),
                             static_cast<std::uint8_t>((record.extra[3] != 0 ? kSoundSentence : 0) | kSoundLogic),
                             record.pad, static_cast<std::uint16_t>(index));
            }
            // (A scripted_sentence's target fires as the line starts.)
            if (record.target != 0 || record.killTarget != 0)
                logicUseTargets(w, player, index, kUseToggle, depth);
            break;

        case LogicKind::Sprite:
        case LogicKind::Beam:
        case LogicKind::Explosion:
        case LogicKind::Shake:
        case LogicKind::Spark:
        case LogicKind::Shooter:
        case LogicKind::PitWormLock: // (its family's: HlEffects.hpp hands it on)
        case LogicKind::Render:
        case LogicKind::Fade:
            effectUse(w, player, index, useType);
            break;

        case LogicKind::Music:
            w.musicRequest = static_cast<int>(record.extra[0]);
#if HLDS_WITH(DECAY)
            w.coop.value.music = static_cast<std::int16_t>(record.extra[0]);
#endif
            state.dead = true; // a track is started once
            break;

        case LogicKind::Message:
            // (More at once than there is room for: the last stands.)
            if (w.shownCount == 4)
                --w.shownCount;
            w.shown[w.shownCount++] = static_cast<std::uint16_t>(record.extra[0]);
            if (record.flags & kLogicFireOnce)
                state.dead = true;
            break;

        case LogicKind::Maker:
            // One for each use, or on and off (HlMonsters.hpp does the
            // making: state.phase is how many are owed).
            if (record.flags & kLogicToggle)
                ++state.phase;
            else
                state.running = useType == kUseToggle ? !state.running : useType != kUseOff;
            break;

        case LogicKind::HealthCharger:
        case LogicKind::SuitCharger:
            // Used each frame USE is held on it (HlMonsters.hpp).
            detail::chargerUse(w, player, index);
            break;

        case LogicKind::EnvGlobal:
            if (w.globals != nullptr)
            {
                const int old = w.globals->get(record.extra[0]);
                std::uint8_t now = kGlobalOn;
                switch (record.extra[1])
                {
                case 0:  now = kGlobalOff; break;
                case 1:  now = kGlobalOn; break;
                case 2:  now = kGlobalDead; break;
                default: now = old == kGlobalOn ? kGlobalOff : kGlobalOn; break;
                }
                w.globals->set(record.extra[0], now);
            }
            break;

        case LogicKind::Static:
            // Something that is only there -- and, if it wears a '+'
            // texture, shows its other face while this is set: the light
            // fixtures a switch turns off and on.
            state.bits ^= 1;
            break;

        case LogicKind::Conveyor:
            state.bits ^= 1; // the other way
            break;

        case LogicKind::PlatRot:
            // From rest, to its other end.
            if (state.move == MoveState::AtBottom)
                detail::moverStart(w, index, MoveState::GoingUp);
            else if (state.move == MoveState::AtTop)
                detail::moverStart(w, index, MoveState::GoingDown);
            break;

        case LogicKind::Light:
            // On, off; "on" and "off" only ever do the one.
            state.bits = useType == kUseOn ? 0u : (useType == kUseOff ? 1u : (state.bits ^ 1u));
            break;

        case LogicKind::Mark:
            detail::markPlace(w, record);
            break;

        case LogicKind::Pendulum:
            // CPendulum::PendulumUse: one that swings stops where it is --
            // or goes back to where it began, at its speed -- and one that
            // is still sets off from where it is.
            if (state.running && state.bits == 0 && (record.extra[2] & 1))
                state.bits = 1;
            else if (state.running)
                state.running = false, state.speed = 0, state.bits = 0;
            else
                state.running = true, state.travel[1] = record.speed << 8, state.bits = 0;
            break;

        case LogicKind::Beverage:
            // CEnvBeverage::Use: a can, while there are any and none is
            // waiting to be taken -- the machine's own can (the converter's,
            // extra[1]: its actor plus one) put at the machine and let fall
            // into the tray, a point of health to whoever takes it then
            // (itemPickUp), and the machine's to give again after.
            // state.phase: a can is waiting.
            if (record.extra[1] != 0 && w.actors != nullptr && w.actors->records != nullptr && w.world != nullptr)
            {
                const int slot = static_cast<int>(record.extra[1]) - 1;
                ActorWorld &a = *w.actors;
                if (state.phase != 0 || state.bits >= record.extra[0] || slot >= a.count || slot >= a.recordCount)
                    break;
                ++state.bits;
                state.phase = 1;
                actorSetup(a, slot, a.records[slot], *w.world);
                ActorState &can = a.states[slot];
                can.flags &= static_cast<std::uint8_t>(~kActorDormant);
                for (int k = 0; k < 3; ++k)
                    can.pos[k] = record.move[k];
                // (Which drink: the map's, or any of the six for its 6.)
                can.skin = static_cast<std::uint8_t>(record.extra[2] == 6 ? detail::logicChance(w) % 6 : record.extra[2]);
                // Tossed (MOVETYPE_TOSS): it falls into the tray, and can be
                // taken only half a second on (CItemSoda's CanThink).
                can.airborne = true;
                can.velocity[0] = can.velocity[1] = can.velocity[2] = 0;
                can.groundMover = -1;
                can.cooldownMs = 500;
                actorPlaceBox(a, slot);
                break;
            }
            // (A card cooked before the machines had their cans: a point of
            // health at once, and a can seen falling.)
            if (state.bits < record.extra[0])
            {
                ++state.bits;
                logicHurt(player, -1);
                if (w.achievements != nullptr)
                    w.achievements->push(AchEventType::Soda, 0);
                if (w.actors != nullptr)
                {
                    const fx out[3] = {0, 0, -fxFromInt(40)};
                    Piece &can = pieceAdd(*w.actors, kPieceCan, record.move, out, 1500,
                                          lookRoll(*w.actors, record.move, static_cast<std::uint32_t>(state.bits)));
                    can.half = 2;
                    can.colour = static_cast<std::uint16_t>(26 | 6 << 5 | 5 << 10);
                }
            }
            break;

        case LogicKind::Funnel:
            if (w.actors != nullptr)
            {
                effectAdd(*w.actors, kEffectRing, record.move, nullptr, 160, 700);
            }
            break;

        case LogicKind::GameCounter:
        case LogicKind::GameCounterSet:
        case LogicKind::PlayerFreeze:
        case LogicKind::WarpBall:
        case LogicKind::SpriteTrain:
        case LogicKind::Wire:
        case LogicKind::BlowerCannon:
#if HLDS_WITH(OPFOR)
        case LogicKind::Mortar:
        case LogicKind::MortarWheel:
#endif
            // (The expansions' map rules, warp balls, sprite trains, wires,
            // cannons and mortars: their families', in their own programs
            // only. Decay's are its program's own.)
#if HLDS_WITH(DECAY)
            // (The host's suites have both programs in one: the disc's
            // Half-Life maps are played by the same.)
            if (activeGame == kGameDecay || activeEdition == kEditionPs2)
            {
                decay::logicUse(w, player, index, caller, useType, depth);
                break;
            }
#endif
#if HLDS_WITH(SHIFT) || HLDS_WITH(OPFOR)
            if (expansionHooks.logicUse != nullptr)
                expansionHooks.logicUse(w, player, index, useType, depth);
#elif HLDS_WITH(HALFLIFE) && HLDS_WITH(UNITS)
            if (expansionHooks.ps2Use != nullptr)
                expansionHooks.ps2Use(w, player, index, caller, useType, depth);
#endif
            break;
#if HLDS_WITH(UNITS) && !HLDS_WITH(DECAY)
        case LogicKind::EyeScanner:
        case LogicKind::TriggerRandom:
        case LogicKind::HitCounter:
            if (expansionHooks.ps2Use != nullptr)
                expansionHooks.ps2Use(w, player, index, caller, useType, depth);
            break;
#endif

#if HLDS_WITH(DECAY)
        case LogicKind::TriggerRandom:
        case LogicKind::TriggerBit:
        case LogicKind::EyeScanner:
        case LogicKind::MissionEnd:
        case LogicKind::ModelTrain:
        case LogicKind::MirroredLaser:
        case LogicKind::LaserMirror:
        case LogicKind::LaserColour:
        case LogicKind::SlaveCollar:
        case LogicKind::EmitterTarget:
            decay::logicUse(w, player, index, caller, useType, depth);
            break;
#endif
#if HLDS_WITH(DECAY) && HLDS_WITH(HALFLIFE)
        case LogicKind::HitCounter: units::hitsForgotten(w, index); break;
#endif

        case LogicKind::Counter:
            // The count-th use is the one that fires; then it is done.
            if (++state.phase >= static_cast<std::int32_t>(record.extra[0]))
            {
                state.dead = true;
                logicUseTargets(w, player, index, useType, depth);
            }
            break;

        case LogicKind::ChangeTarget:
            // (Its `target` names whose target is changed, not what it fires.)
            for (int i = record.target != 0 ? logicFirstNamed(w, record.target) : -1; i >= 0;
                 i = logicNextNamed(w, i))
                w.states[i].target = static_cast<std::uint16_t>(record.extra[0]);
            // ... or a path_corner's: onto its branch, or back.
            if (record.extra[1] != 0 && record.extra[1] <= static_cast<std::uint32_t>(w.cornerCount) &&
                w.cornerState != nullptr)
            {
                std::uint8_t &corner = w.cornerState[record.extra[1] - 1];
                corner = static_cast<std::uint8_t>(record.extra[2] != 0 ? corner | kNodeAlt : corner & ~kNodeAlt);
            }
            break;

        case LogicKind::WeaponStrip:
        {
            // Everything but the suit (bit 0 of Inventory::have).
#if HLDS_WITH(DECAY)
            if (&player == w.coop.value.partner)
                w.coop.value.stripped = true;
#endif
            Inventory &inv = player.inv;
            const std::uint8_t suit = static_cast<std::uint8_t>(inv.have & 1u);
            const std::int16_t armor = inv.armor;
            inv = Inventory();
            inv.have = suit;
            inv.armor = armor;
            if (player.arsenal != nullptr)
            {
                Arsenal &more = *player.arsenal;
                const std::int16_t antidotes = more.antidotes, cards = more.securityCards;
#if HLDS_WITH(HUNGER)
                // (... and which suit it is: they15 strips the player just
                // before They Hunger 2, whose suit is not taken twice.)
                const bool noHev = suitNoHev(player);
#endif
                more = Arsenal();
                more.antidotes = antidotes;
                more.securityCards = cards;
#if HLDS_WITH(HUNGER)
                suitTaken(player, noHev);
#endif
            }
            break;
        }

        case LogicKind::LoadSaved:
            // The screen goes dark, what it has to say is said, and the game
            // goes back to the last save (the caller's: LogicWorld::reloadMs).
            if (w.reloadMs >= 0)
                break;
            w.fadeFrom = false;
            w.fadeMs = 0;
            w.fadeWholeMs = static_cast<std::int32_t>(record.extra[0]);
            w.fadeHoldMs = static_cast<std::int32_t>(record.extra[1]) + 1000;
            w.fadeDark = static_cast<std::uint8_t>(record.extra[2] > 255 ? 255 : record.extra[2]);
            w.fadeColour = 0;
            w.fading = true;
            if (record.extra[3] != 0xFFFFFFFFu)
            {
                if (w.shownCount == 4)
                    --w.shownCount;
                w.shown[w.shownCount++] = static_cast<std::uint16_t>(record.extra[3]);
            }
            w.reloadMs = static_cast<std::int32_t>(record.extra[1]);
            break;

        case LogicKind::EndSection:
            w.endSection = true;
            break;

        case LogicKind::MonsterJump:
            // On, or off (it starts off when something switches it on).
            state.running = useType == kUseToggle ? !state.running : useType != kUseOff;
            break;

        case LogicKind::Camera:
            detail::cameraUse(w, player, index, useType);
            break;

        case LogicKind::Speaker:
            detail::speakerUse(w, index, useType);
            break;

        case LogicKind::GunTarget:
            detail::gunTargetUse(w, player, index, useType);
            break;

        case LogicKind::ButtonTarget:
            // Used by whatever names it, it turns -- unless told ON and on
            // already, or OFF and off (the game's ShouldToggle). Its flag
            // (kLogicUseOnly) is only whether the player may press it too:
            // ba_security2's lift is called through one, by relays.
            if (!((useType == kUseOn && (state.bits & 1u)) || (useType == kUseOff && !(state.bits & 1u))))
                detail::buttonTargetToggle(w, player, index, depth);
            break;

        case LogicKind::Blood:
            detail::bloodUse(w, player, index);
            break;

        default:
            // The triggers: a trigger volume cannot be "used", only
            // entered.
            break;
        }
    }

    // ------------------------------------------------------------------ per frame

    /// Set everything to how the map starts. Call once the arrays are in place.
    /// How many sizes of box there are among `records`: LogicWorld::boxPlanes
    /// wants kBoxPlanes planes for each.
    inline int logicBoxSizes(const LogicRecord *records, int recordCount, const Brush *brushes)
    {
        return detail::boxSizesMake(records, recordCount, brushes, nullptr, nullptr);
    }

    inline void logicInit(LogicWorld &w)
    {
        logicIndexNames(w);
#ifndef HLDS_CHILD
        logicListWalks(w);
#endif
        for (LogicEvent &event : w.events)
            event = LogicEvent();
        w.eventsDropped = 0;

#if HLDS_WITH(OPFOR)
        w.mortarMatch.value = LogicWorld::MortarMatch();
        w.laserFiring.value = 0;
        w.ctf.value = LogicWorld::CtfShare();
#endif
#if HLDS_WITH(DECAY)
        w.coop.value.laserKey = 0xFFFFFFFFu;
        w.coop.value.laserColour = -1;
#endif
        w.tankShot.value = LogicWorld::TankShot();
        w.viewTurn = 0;
        w.shakeMs = 0;
        w.fading = false;
        w.fadeLevel = 0;
        w.musicRequest = -1;
        for (int c = 0; c < w.cornerCount && w.cornerState != nullptr; ++c)
            w.cornerState[c] = (w.corners[c].flags & kCornerDisabled) ? kNodeOff : 0;

        for (int b = 0; b < w.brushCount; ++b)
        {
            w.brushStates[b].active = (w.brushes[b].flags & kBrushStartsOff) == 0;
            w.brushStates[b].look = (w.brushes[b].flags & kBrushStartsUnseen) ? kBrushUnseen : 0;
            w.brushStates[b].frame = 0;
            w.brushStates[b].scroll = 0;
            logicPlaceBrush(w, b, w.brushes[b].origin);
        }
        // (The boxes are met as boxes; placed below, as the game spawns them.)
        detail::boxHullsSet(w);
        int ladderSlot = 0;
        for (int i = 0; i < w.recordCount; ++i)
        {
            const LogicRecord &record = w.records[i];
            LogicState &state = w.states[i];
            state = LogicState();
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Maker) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::Ambient) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::Sprite) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::Beam) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::LaserMirror) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::SlaveCollar) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::Spark))
                state.running = (record.flags & kLogicStartOpen) != 0;
            // (A beam that strikes from the start does so a second in.)
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Beam) && state.running && beamLifeMs(record) != 0)
                state.phase = 1000;
            // A speaker that speaks from the start does so 5 to 15 seconds in.
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Speaker))
            {
                state.running = (record.flags & kLogicStartOpen) != 0;
                state.timer = state.running ? 5000 + static_cast<std::int32_t>(detail::logicChance(w) % 10000) : -1;
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::ButtonTarget))
                state.bits = (record.flags & kLogicStartOpen) ? 1u : 0u;
            if (record.kind == static_cast<std::uint8_t>(LogicKind::MonsterJump))
                state.running = (record.flags & kLogicStartOpen) == 0;
            // A scripted_sentence is ready to be said; with no name it
            // looks for its speaker a second in (and in `phase`, the ms to
            // its next look).
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Sentence))
            {
                state.running = true;
                state.phase = (record.flags & kLogicStartOpen) ? 1000 : -1;
            }

            if (record.kind == static_cast<std::uint8_t>(LogicKind::Ladder) && w.ladders != nullptr)
            {
                LadderVolume &ladder = w.ladders[ladderSlot++];
                for (int a = 0; a < 3; ++a)
                {
                    ladder.mins[a] = fxFromInt(record.mins[a]);
                    ladder.maxs[a] = fxFromInt(record.maxs[a]);
                }
                ladder.active = true;
            }

            // Its master, if that names a multisource. Anything else by that
            // name counts as "on", as it does on the PC.
            for (int m = 0; m < w.recordCount && record.master != 0; ++m)
            {
                if (w.records[m].name == record.master &&
                    w.records[m].kind == static_cast<std::uint8_t>(LogicKind::MultiSource))
                {
                    state.master = static_cast<std::int16_t>(m);
                    break;
                }
            }

            if (record.kind == static_cast<std::uint8_t>(LogicKind::GunTarget))
            {
                // On its first corner; ridden from the start if the map says.
                state.speed = record.speed;
                state.bits = record.firstAux;
                if (record.brush != kNoBrush && record.firstAux != kNoCorner)
                {
                    fx pos[3];
                    detail::trainPosAt(w, i, record.firstAux, pos);
                    logicPlaceBrush(w, record.brush, pos);
                    if (record.flags & kLogicStartOpen)
                    {
                        state.running = true;
                        state.timer = 100;
                    }
                }
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::Train))
            {
                // A train begins on its first corner. With no name it sets off
                // by itself; with one, it waits to be told.
                state.speed = record.speed;
                state.bits = record.firstAux;
                if (record.brush != kNoBrush && record.firstAux != kNoCorner)
                {
                    fx pos[3];
                    detail::trainPosAt(w, i, record.firstAux, pos);
                    // (Turned as it was made to be: a train keeps its
                    // angles for good -- the tram's door is a quarter turn
                    // round from how it was built.)
                    const std::uint16_t turned[3] = {static_cast<std::uint16_t>(record.extra[0]),
                                                     static_cast<std::uint16_t>(record.extra[1]),
                                                     static_cast<std::uint16_t>(record.extra[2])};
                    logicPlaceBrushTurned(w, record.brush, pos, turned);
                    if (record.name == 0)
                    {
                        state.running = true;
                        state.timer = 100;
                    }
                }
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::Tank))
            {
                // A gun on a mount rests turned as the map has it (its brush
                // is built pointing along x), on, or waiting to be, and has
                // not fired (`timer` -1: the game's m_fireLast 0).
                state.running = (record.flags & kLogicStartOpen) != 0;
                state.timer = -1;
                state.bits = record.extra[0];
                if (record.brush != kNoBrush)
                {
                    for (int a = 0; a < 3; ++a)
                        state.base[a] = w.brushes[record.brush].origin[a];
                    const std::uint16_t angles[3] = {static_cast<std::uint16_t>(state.bits >> 16),
                                                     static_cast<std::uint16_t>(state.bits), 0};
                    logicPlaceBrushTurned(w, record.brush, state.base, angles);
                }
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::MomentaryButton) ||
                     record.kind == static_cast<std::uint8_t>(LogicKind::MomentaryDoor))
            {
                // A wheel, and what it moves: where they were built, none of
                // the way round (`phase`, 0..65536); which way a wheel will go
                // when it is next used (`speed`, 1 on, -1 back); and where a
                // door is to go (`timer`).
                state.speed = 1;
                state.timer = 0;
                if (record.brush != kNoBrush)
                {
                    for (int a = 0; a < 3; ++a)
                        state.base[a] = w.brushes[record.brush].origin[a];
                    if (record.kind == static_cast<std::uint8_t>(LogicKind::MomentaryButton))
                    {
                        std::uint16_t angles[3];
                        detail::hingeRest(record, angles);
                        logicPlaceBrushTurned(w, record.brush, state.base, angles);
                    }
                }
            }
            else if (record.kind == static_cast<std::uint8_t>(LogicKind::DoorRotating) ||
                     (record.kind == static_cast<std::uint8_t>(LogicKind::Button) && (record.flags & kLogicTurns)))
            {
                // It turns where it stands: its base is its place, and its
                // travel an angle. One that starts open rests TURNED -- that
                // is its "bottom" -- and its travel is back to where it was
                // built, exactly as a sliding door that starts open rests at
                // the far end and travels home.
                const bool startOpen = (record.flags & kLogicStartOpen) != 0;
                if (record.brush != kNoBrush)
                {
                    for (int a = 0; a < 3; ++a)
                        state.base[a] = w.brushes[record.brush].origin[a];
                    state.bits = startOpen ? static_cast<std::uint16_t>(record.move[0]) : 0;
                    state.travel[0] = startOpen ? -record.move[0] : record.move[0];
                    std::uint16_t angles[3];
                    detail::hingeRest(record, angles);
                    angles[record.extra[0] % 3] = static_cast<std::uint16_t>(angles[record.extra[0] % 3] + state.bits);
                    logicPlaceBrushTurned(w, record.brush, state.base, angles);
                }
            }
            else if (record.brush != kNoBrush)
            {
                // A door that starts open sits at the far end of its travel
                // and "opens" back towards where it was built.
                const bool startOpen = (record.flags & kLogicStartOpen) != 0;
                for (int a = 0; a < 3; ++a)
                {
                    state.base[a] = w.brushes[record.brush].origin[a] +
                                    (startOpen ? record.move[a] : 0);
                    state.travel[a] = startOpen ? -record.move[a] : record.move[a];
                }
                if (startOpen)
                    logicPlaceBrush(w, record.brush, state.base);
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::PlatRot) && record.brush != kNoBrush)
                logicPlaceBrush(w, record.brush, state.base, detail::platYaw(record, 0));
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Light))
                state.bits = (record.flags & kLogicStartOpen) ? 1 : 0;
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Pendulum))
            {
                state.running = (record.flags & kLogicStartOpen) != 0;
                state.travel[1] = record.speed << 8;
                if (record.brush != kNoBrush)
                {
                    for (int a = 0; a < 3; ++a)
                        state.base[a] = w.brushes[record.brush].origin[a];
                    // (Turned where it begins, swinging or not.)
                    if (record.move[1] != 0 || record.move[2] != 0)
                    {
                        std::uint16_t angles[3];
                        detail::pendulumAngles(record, 0, angles);
                        logicPlaceBrushTurned(w, record.brush, state.base, angles);
                    }
                }
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::TriggerAuto))
                state.timer = 100; // a tenth of a second after the map starts
            if (record.kind == static_cast<std::uint8_t>(LogicKind::TriggerHurt) ||
                record.kind == static_cast<std::uint8_t>(LogicKind::TriggerPush))
            {
                // (state.running is "off": a place that hurts, or a current,
                // that something has yet to switch on.)
                state.running = (record.flags & kLogicStartOpen) != 0;
                continue;
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Script))
            {
                // One that starts by itself looks for its actor a second in.
                state.phase = detail::kScriptIdle;
                state.timer = 1000;
                continue;
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Pushable))
            {
                // Where it was built, at rest; nothing of a door's about it.
                for (int a = 0; a < 3; ++a)
                    state.base[a] = state.travel[a] = 0;
                // CPushable::Spawn: picked a unit up off the floor (it settles
                // back), and its friction 0 until its first slide (phase: see
                // LogicState).
                if (record.brush != kNoBrush)
                {
                    const fx *built = w.brushes[record.brush].origin;
                    const fx lifted[3] = {built[0], built[1], built[2] + kFxOne};
                    logicPlaceBrush(w, record.brush, lifted);
                }
                state.phase = 1;
                continue;
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::TrackTrain))
            {
                // On its first node, its own height above the track, facing
                // along it, at the speed the map starts it with.
                state.bits = record.firstAux;
                state.speed = static_cast<fx>(record.extra[3]);
                if (record.brush != kNoBrush && record.firstAux != kNoCorner)
                {
                    const fx *node = w.corners[record.firstAux].pos;
                    const fx pos[3] = {node[0], node[1], node[2] + static_cast<fx>(record.extra[1])};
                    // A track straight up or down (a lift's) gives no
                    // direction: that is 0, and turned about like any other.
                    std::uint16_t yaw = 32768;
                    detail::trackFacing(w, record, record.firstAux, pos, yaw);
                    logicPlaceBrush(w, record.brush, pos, yaw);
                }
                continue;
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::TrackChange))
            {
                // At the top, with the way on from the upper track closed:
                // a train that comes along stops on it.
                state.bits = static_cast<std::uint32_t>(detail::trackChangeTrain(w, record));
                const bool bottom = (record.flags & kLogicStartOpen) != 0;
                state.move = bottom ? detail::kLiftAtFoot : detail::kLiftAtTop;
                state.phase = bottom ? kFractionOne : 0;
                if (record.brush != kNoBrush)
                {
                    fx pos[3];
                    for (int a = 0; a < 3; ++a)
                    {
                        state.base[a] = w.brushes[record.brush].origin[a];
                        state.travel[a] = record.move[a];
                        pos[a] = state.base[a] + (bottom ? state.travel[a] : 0);
                    }
                    logicPlaceBrush(w, record.brush, pos,
                                    bottom ? std::uint16_t(0) : static_cast<std::uint16_t>(record.extra[0]));
                }
                detail::trackChangeNodes(w, record, state);
                continue;
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::Rotating))
            {
                // Its place is where it was built. One that starts on does so
                // a second and a half into the map, as the game has it.
                if (record.brush != kNoBrush)
                {
                    for (int a = 0; a < 3; ++a)
                        state.base[a] = w.brushes[record.brush].origin[a];
                }
                if (record.flags & kLogicStartOpen)
                    state.timer = 1500;
            }
            if (record.kind == static_cast<std::uint8_t>(LogicKind::EnvGlobal) &&
                (record.flags & kLogicStartOpen) && w.globals != nullptr &&
                w.globals->get(record.extra[0]) < 0)
                w.globals->set(record.extra[0], static_cast<std::uint8_t>(record.extra[2]));
        }
    }

    namespace detail
    {
#if HLDS_WITH(OPFOR)
        /// A Capture the Flag trigger of the map's goes: fires
        /// its target as it says, gives its team its points, and waits.
        inline void ctfGenericGoes(LogicWorld &w, PlayerState &player, int i)
        {
            const LogicRecord &record = w.records[i];
            logicUseTargets(w, player, i, static_cast<int>(record.extra[2]), 0);
            if (record.extra[1] != 0 && (record.extra[0] == kCtfBlackMesa || record.extra[0] == kCtfOpposingForce))
                w.ctf.value.points += (record.extra[1] & 0xFFFF) << (record.extra[0] == kCtfBlackMesa ? 0 : 16);
            w.states[i].timer = record.waitMs;
        }
#endif

#if HLDS_WITH(HUNGER)
        /// They Hunger's trigger writes message `id` on the screen, as an
        /// env_message does (more at once than there is room for: the last
        /// stands).
        [[gnu::noinline]] inline void triggerMessage(LogicWorld &w, std::uint32_t id)
        {
            if (w.shownCount == 4)
                --w.shownCount;
            w.shown[w.shownCount++] = static_cast<std::uint16_t>(id);
        }
#endif

#if HLDS_WITH(DECAY)
        /// Whether a trigger or a teleport meant for `whom` (kFor*) is for
        /// `player`: the first is Gina's.
        inline bool isFor(const LogicWorld &w, const PlayerState &player, std::uint32_t whom)
        {
            const LogicWorld::Coop &coop = w.coop.value;
            if (whom != kForFirst && whom != kForSecond)
                return true;
            return !coop.two || (whom == kForSecond) == ((coop.guest || &player == coop.partner) != coop.swapped);
        }
#endif

        /// What record `i` does on being walked into by `player`: a trigger
        /// that fires its targets, a door or a button that goes at a touch.
        /// (Apart from logicTick so that it can be asked of someone who is
        /// not this console's player: logicGhostTouch.)
        inline void touchedBy(LogicWorld &w, PlayerState &player, int i)
        {
            const LogicRecord &record = w.records[i];
            LogicState &state = w.states[i];
            const auto kind = static_cast<LogicKind>(record.kind);
#if HLDS_WITH(OPFOR)
            if (kind == LogicKind::CtfGeneric)
            {
                // Walked into by a player of its team (of either, if it has
                // none) -- one that scores a player is not, here.
                const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]), fxFromInt(record.mins[2])};
                const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]), fxFromInt(record.maxs[2])};
                if (state.timer < 0 && record.extra[3] == 0 &&
                    (record.extra[0] == 0 || record.extra[0] == w.ctf.value.touchTeam) &&
                    detail::playerTouchesBox(player, mins, maxs, 0) && logicMasterAllows(w, i))
                    ctfGenericGoes(w, player, i);
                return;
            }
#endif
            if ((kind == LogicKind::TriggerOnce || kind == LogicKind::TriggerMultiple) &&
                     state.timer < 0)
            {
                const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]),
                                    fxFromInt(record.mins[2])};
                const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]),
                                    fxFromInt(record.maxs[2])};
                // Whoever it is for: the player, unless it ignores them; and
                // if it says so, a box that is pushed into it (the sample
                // cart sets off the resonance cascade this way).
                bool touched = !(record.flags & kLogicNoPlayer) &&
                               detail::playerTouchesBox(player, mins, maxs, 0);
#if HLDS_WITH(DECAY)
                // (For both: asked for the host's player, each tick.)
                touched = touched && isFor(w, player, record.extra[3]) &&
                          (record.extra[3] != kForBoth || !w.coop.value.two ||
                           (w.coop.value.partner != nullptr && &player != w.coop.value.partner && w.coop.value.partner->health > 0 &&
                            detail::playerTouchesBox(*w.coop.value.partner, mins, maxs, 0)));
#endif
#if HLDS_WITH(HUNGER)
                const bool byPlayer = touched;
#endif
                const RecordList boxes = (record.flags & kLogicPushables) != 0 && !touched ? recordsOf(w, kWalkBoxes) : RecordList{nullptr, 0};
                for (int n = 0; !touched && n < boxes.count; ++n)
                {
                    const int b = boxes[n];
                    const LogicRecord &other = w.records[b];
                    if (other.kind != static_cast<std::uint8_t>(LogicKind::Pushable) ||
                        other.brush == kNoBrush || w.states[b].dead ||
                        !w.brushStates[other.brush].active)
                        continue;
                    // (Its own box where it now is -- not the one round its
                    // origin that holds it at any angle: c1a0e's cart, built
                    // round one, would set the cascade off a hundred units
                    // early.)
                    const Brush &brush = w.brushes[other.brush];
                    const BrushState &at = w.brushStates[other.brush];
                    fx lo[3], hi[3];
                    for (int k = 0; k < 3; ++k)
                    {
                        lo[k] = fxFromInt(brush.mins[k]) + at.pos[k] - brush.origin[k];
                        hi[k] = fxFromInt(brush.maxs[k]) + at.pos[k] - brush.origin[k];
                    }
#if HLDS_WITH(DECAY)
                    // (And met as the engine's hull for it, set at its low
                    // corner: 64 units of a longer one. dy_accident1's cart is
                    // 105 long, and with all of it the lift's door would come
                    // down on it, halfway in.)
                    if (activeGame == kGameDecay)
                        for (int k = 0; k < 2; ++k)
                            if (const fx most = lo[k] + fxFromInt(brush.maxs[0] - brush.mins[0] <= 36 ? 32 : 64); hi[k] > most)
                                hi[k] = most;
#endif
                    touched = lo[0] <= maxs[0] && hi[0] >= mins[0] && lo[1] <= maxs[1] && hi[1] >= mins[1] &&
                              lo[2] <= maxs[2] && hi[2] >= mins[2];
                }
                if (touched && logicMasterAllows(w, i))
                {
                    logicUseTargets(w, player, i, kUseToggle, 0);
#if HLDS_WITH(HUNGER)
                    // (They Hunger's: its message, when the player set it off.)
                    if (byPlayer && record.extra[3] != 0 && activeGame == kGameHunger)
                        detail::triggerMessage(w, record.extra[3] - 1);
#endif
                    if (kind == LogicKind::TriggerOnce || record.waitMs < 0)
                        state.dead = true;
                    else
                        state.timer = record.waitMs;
                }
            }
            else if ((record.flags & kLogicTouch) && record.brush != kNoBrush &&
                     state.move == MoveState::AtBottom && w.brushStates[record.brush].active)
            {
                const MoverHull &mover = w.movers[record.brush];
                // (A hinged door's quick-reject box is the whole circle it can
                // swing. Shut and not turned, it is touched by its own box, as
                // the engine has it: its bounds are the circle's only while it
                // is turned (SV_LinkEdict). ba_canal1's door behind a blocker
                // the power box's breaking takes away opened through it.)
                if (kind == LogicKind::DoorRotating && !mover.turned)
                {
                    const Brush &brush = w.brushes[record.brush];
                    const BrushState &at = w.brushStates[record.brush];
                    fx lo[3], hi[3];
                    for (int a = 0; a < 3; ++a)
                    {
                        lo[a] = fxFromInt(brush.mins[a]) + at.pos[a] - brush.origin[a];
                        hi[a] = fxFromInt(brush.maxs[a]) + at.pos[a] - brush.origin[a];
                    }
                    if (detail::playerTouchesBox(player, lo, hi, kTouchSlack))
                        touchDoor(w, player, i);
                }
                else if (detail::playerTouchesBox(player, mover.mins, mover.maxs, kTouchSlack))
                    touchDoor(w, player, i);
            }
        }
    } // namespace detail

    /// How often the map's own marks (detail::marksNear) and the ways between
    /// the nodes (detail::linksTick) are looked at. (A frame that looks at
    /// either puts its count back up: the sound, seeing that, waits a frame
    /// with its own timed work -- Sound::frame.)
    inline constexpr std::int32_t kMarksEveryMs = 500, kLinksEveryMs = 250;

    /// Advance everything by `ms` milliseconds.
    namespace detail
    {
        /// A trigger_hurt's blow, due now, to whatever is in it that can be
        /// hurt: a box that breaks, too (ba_canal2's mixer shreds the crates
        /// the canal brings it; CTriggerHurt's touch is anyone's). (Not on a
        /// DS sent the game: no match has one.)
        HL_FULL_PART void hurtBoxes(LogicWorld &w, PlayerState &player, int i, bool inside)
#if HL_FULL_HAS_BODY
        {
            const LogicRecord &record = w.records[i];
#if HLDS_WITH(DECAY)
            if (w.coop.value.guest)
                return; // (the host's to break)
#endif
            pushableList(w);
            if (w.pushableCount <= 0 || !logicMasterAllows(w, i))
                return;
            bool struck = false;
            for (int n = 0; n < w.pushableCount; ++n)
            {
                const int box = w.pushables[n];
                if (!isBreakable(w.records[box]) || !boxInVolume(w, box, record))
                    continue;
                logicStrike(w, player, box, static_cast<std::int32_t>(record.extra[0]) / 2, hurtKindsOf(record.extra[1]));
                struck = true;
            }
            if (struck && !inside)
                w.states[i].phase = 500;
        }
#else
        ;
#endif
    } // namespace detail

    inline void logicTick(LogicWorld &w, PlayerState &player, int ms)
    {
        {
            // (Timed as one part in a build that measures it: HlProfileParts.hpp.)
            HL_LOGIC_PART(Fires);
            for (LogicWorld::LockWait &wait : w.lockSaid.waits)
            {
                wait.soundMs = wait.soundMs > ms ? wait.soundMs - ms : 0;
                wait.lineMs = wait.lineMs > ms ? wait.lineMs - ms : 0;
            }
            // What the push fields push them by is said again each frame; and
            // how hard they are pulled is what the switches say (a map come into,
            // a save loaded).
            player.push.value = BaseVelocity();
            player.slip.value = 0;
            if (w.globals != nullptr)
            {
                const int gravity = w.globals->get(kGlobalPlayerGravity);
                if (gravity >= 0)
                    player.gravityPercent.value = static_cast<std::uint8_t>(gravity == 100 ? 0 : gravity);
            }
        }
        {
            // The map's own marks and the ways between the nodes, looked at
            // every so often -- one of the two a frame at most: the other,
            // due as well, waits for the next.
            w.marksDueMs -= ms;
            w.linksDueMs -= ms;
#if HLDS_WITH(DECAY)
            if (w.coop.value.guest)
                w.marksDueMs = w.linksDueMs = kMarksEveryMs; // (nobody here walks by them)
#endif
            if (w.marksDueMs <= 0)
            {
                HL_LOGIC_PART(Marks);
                w.marksDueMs = kMarksEveryMs;
                detail::marksNear(w, player);
            }
            else if (w.linksDueMs <= 0)
            {
                HL_LOGIC_PART(Links);
                w.linksDueMs = kLinksEveryMs;
                detail::linksTick(w, player);
            }
        }
        {
            HL_LOGIC_PART(Fires);
            // A view from elsewhere, for as long as it lasts; and the count down
            // to loading the last save (the caller's at 0).
#if HLDS_WITH(HUNGER)
            if (w.camera >= 0)
                detail::cameraMove(w, player, ms);
#endif
            if (w.camera >= 0)
                cameraTurn(w, player, ms);
            if (w.camera >= 0 && (w.cameraLeftMs -= ms) <= 0)
                detail::cameraEnd(w, player);
            if (w.reloadMs > 0)
                w.reloadMs = w.reloadMs > ms ? w.reloadMs - ms : 0;
#if HLDS_WITH(DECAY)
            if (w.missionEndMs > 0)
                w.missionEndMs = w.missionEndMs > ms ? w.missionEndMs - ms : 0;
#endif
            // 1. Fires that have come due. A fire can queue more with no delay, so
            //    go round until nothing is due. (A multisource's latch is for
            //    the tick it was on in: logicUse.)
            if (w.byName.value.sources != nullptr)
            {
                const LogicWorld::NameIndex &n = w.byName.value;
                for (int k = 0; k < n.sourceCount; ++k)
                    w.states[n.sources[k]].hurt = 0;
            }
            else
            {
                for (int i = 0; i < w.recordCount; ++i)
                {
                    if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::MultiSource))
                        w.states[i].hurt = 0;
                }
            }
            for (LogicEvent &event : w.events)
            {
                if (event.active)
                    event.ms -= ms;
            }
            for (int guard = 0; guard < kMaxLogicEvents; ++guard)
            {
                bool fired = false;
                for (LogicEvent &event : w.events)
                {
                    if (!event.active || event.ms > 0)
                        continue;
                    const LogicEvent due = event;
                    event.active = false;
                    logicKill(w, due.killTarget);
                    logicFire(w, player, due.target, due.caller, due.useType, 0);
                    fired = true;
                    // A multi_manager whose last has gone is usable again
                    // now, in this pass: what it set going with no delay may
                    // use it straight back (c1a1b's airlock, airamm and
                    // airamm2). Left for its timer, the use was lost in
                    // frames that came to its time exactly, and the doors
                    // stopped. (Used by what it fired, it was still busy, as
                    // in the game.)
                    if (due.caller >= 0 && due.caller < w.recordCount &&
                        w.records[due.caller].kind == static_cast<std::uint8_t>(LogicKind::MultiManager) &&
                        !detail::managerPending(w, due.caller))
                        w.states[due.caller].running = false;
                }
                HL_FIRE_ROUNDS(1);
                if (!fired)
                    break;
            }
        }
        {
            HL_LOGIC_PART(Clips);
            // The actors' clips, before the scripts look at where they have got to.
#if HLDS_WITH(DECAY)
            if (!w.coop.value.guest) // (the partner's: coopPartnerShow's)
#endif
            detail::actorsTick(w, player, ms);
        }

        {
            HL_LOGIC_PART(Movers);
            const RecordList ticked = recordsOf(w, kWalkTick);
            for (int n = 0; n < ticked.count; ++n)
            {
                const int i = ticked[n];
                const LogicRecord &record = w.records[i];
                LogicState &state = w.states[i];
                if (state.dead)
                    continue;
                const auto kind = static_cast<LogicKind>(record.kind);
                HL_LOGIC_RECORD(i, record.kind);
#if HLDS_WITH(DECAY)
                // (The partner's console: what is done to the player here.)
                if (w.coop.value.guest && kind != LogicKind::TriggerHurt && kind != LogicKind::TriggerPush &&
                    kind != LogicKind::TriggerTeleport && kind != LogicKind::TriggerGravity && kind != LogicKind::Friction)
                    continue;
#endif

                // 2. Whatever it was waiting to do. (A box's timer is not one: it
                //    is the damage it has taken; nor a gun's, its rounds' time,
                //    a mortar field's, its shells', nor a wheel's door's, where it
                //    is to go, nor a speaker's, its next line.)
                if (state.timer >= 0 && kind != LogicKind::Pushable && kind != LogicKind::Script &&
                    kind != LogicKind::Tank && kind != LogicKind::MortarField && kind != LogicKind::MomentaryDoor &&
                    kind != LogicKind::Speaker && kind != LogicKind::SpriteTrain && kind != LogicKind::Wire
#if HLDS_WITH(UNITS)
                    && kind != LogicKind::EyeScanner && kind != LogicKind::ModelTrain
#endif
#if HLDS_WITH(OPFOR)
                    && kind != LogicKind::BlowerCannon
#endif
                    )
                {
                    state.timer -= ms;
                    if (state.timer < 0)
                    {
                        state.timer = -1;
                        switch (kind)
                        {
                        case LogicKind::Door:
                        case LogicKind::DoorRotating:
                        case LogicKind::Button:
                            if (state.move == MoveState::AtTop)
                                detail::moverStart(w, i, MoveState::GoingDown);
                            break;
                        case LogicKind::TriggerAuto:
                            // One held back by a global is gone only once it has
                            // fired, and only if it fires once: while its global
                            // is not on it waits for the next time the map is
                            // come into (c1a4i's rocket button, unlocked by what
                            // is switched on elsewhere).
                            if (logicGlobalAllows(w, record))
                            {
                                logicUseTargets(w, player, i, record.useType, 0);
                                if ((record.flags & kLogicFireOnce) || record.globalState == 0)
                                    state.dead = true;
                            }
                            break;
                        case LogicKind::MultiManager:
                            // (Only from a save made while it timed itself:
                            // it is freed by its last fire now.)
                            state.running = false;
                            break;
                        case LogicKind::Rotating:
                            logicUse(w, player, i, -1, kUseToggle);
                            break;
                        case LogicKind::PlatRot:
                            if (state.move == MoveState::AtTop)
                                detail::moverStart(w, i, MoveState::GoingDown);
                            break;
                        case LogicKind::Breakable:
                            detail::breakIt(w, player, i, 0); // stood on, and its delay is up
                            break;
                        case LogicKind::Train:
                        case LogicKind::GunTarget:
                            if (state.running)
                                detail::trainNext(w, player, i);
                            break;
                        default:
                            break; // a trigger_multiple: simply armed again
                        }
                    }
                }

                // 3. Movement.
                if (kind == LogicKind::Door || kind == LogicKind::Button ||
                    kind == LogicKind::DoorRotating)
                    detail::moverTick(w, player, i, ms);
                else if (kind == LogicKind::Train || kind == LogicKind::GunTarget)
                    detail::trainTick(w, player, i, ms);
                else if (kind == LogicKind::Speaker)
                    detail::speakerTick(w, i, ms);
                else if (kind == LogicKind::Rotating)
                    detail::rotatingTick(w, player, i, ms);
                else if (kind == LogicKind::PlatRot)
                    detail::platTick(w, player, i, ms);
                else if (kind == LogicKind::Pendulum)
                    detail::pendulumTick(w, player, i, ms);
                else if (kind == LogicKind::Pushable)
                    detail::pushableTick(w, player, i, ms);
                else if (kind == LogicKind::Script)
                    detail::scriptTick(w, player, i, ms);
                else if (kind == LogicKind::Sentence)
                    detail::sentenceTick(w, player, i, ms);
                else if (kind == LogicKind::TrackTrain)
                    detail::trackTrainTick(w, player, i, ms);
                else if (kind == LogicKind::TrackChange)
                    detail::trackChangeTick(w, player, i, ms);
                else if (kind == LogicKind::MomentaryButton)
                    detail::momentaryTick(w, player, i, ms);
                else if (kind == LogicKind::MomentaryDoor)
                    detail::momentaryDoorTick(w, player, i, ms);

                // 4. The player walking into things.
                if (kind == LogicKind::Breakable && record.brush != kNoBrush && !state.dead)
                {
                    const bool on = player.onGround && player.groundMover == static_cast<int>(record.brush);
                    // Stood on, it gives way after its delay (a tenth of a second
                    // if it has none).
                    if ((record.flags & kLogicPressure) && on && state.timer < 0)
                        state.timer = record.delayMs > 0 ? static_cast<std::int32_t>(record.delayMs) : 100;
                    // Run into hard enough, it breaks, and that hurts.
                    if ((record.flags & kLogicTouch) && !(record.flags & kLogicTriggerOnly) &&
                        player.touchedMover == static_cast<int>(record.brush))
                    {
                        const std::int32_t blow = fxToInt(fxLength(player.velocity)) / 100;
                        if (blow >= static_cast<std::int32_t>(record.extra[0]) - state.phase)
                        {
                            logicHurt(player, blow / 4, 0, kDmgSlash);
                            detail::breakIt(w, player, i, 0, static_cast<std::int32_t>(record.extra[0]) - state.phase - blow);
                        }
                    }
                }
                else if (kind == LogicKind::EndSection && (record.flags & kLogicTouch) && !state.dead)
                {
                    const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]),
                                        fxFromInt(record.mins[2])};
                    const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]),
                                        fxFromInt(record.maxs[2])};
                    if (detail::playerTouchesBox(player, mins, maxs, 0))
                        logicUse(w, player, i, -1, kUseOn);
                }
                else if ((kind == LogicKind::Door || kind == LogicKind::DoorRotating) && record.name != 0 &&
                         record.brush != kNoBrush && !(record.flags & (kLogicUseOnly | kLogicTouch)) &&
                         player.touchedMover == static_cast<int>(record.brush))
                {
                    // DoorTouch: a door with a name opens for what names it,
                    // never for being walked into -- and the player who runs
                    // into it hears that it is locked, if it has a sound or a
                    // line for that (c1a0's door to the room where the G-Man
                    // argues, "nevergonnaopen"; the Hazard Course's, sent to
                    // a guest, too).
                    detail::lockedSound(w, i);
                }
                else if (kind == LogicKind::Music && (record.flags & kLogicTouch) && !state.dead)
                {
                    const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]),
                                        fxFromInt(record.mins[2])};
                    const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]),
                                        fxFromInt(record.maxs[2])};
                    if (detail::playerTouchesBox(player, mins, maxs, 0))
                        logicUse(w, player, i, -1, kUseOn);
                }
                else if (kind == LogicKind::TriggerHurt || kind == LogicKind::TriggerPush ||
                         kind == LogicKind::TriggerTeleport || kind == LogicKind::TriggerGravity ||
                         kind == LogicKind::Friction)
                {
                    const bool inside = detail::playerInVolume(w, player, record) && logicMasterAllows(w, i) &&
#if HLDS_WITH(DECAY)
                                        (kind != LogicKind::TriggerTeleport || detail::isFor(w, player, record.extra[3])) &&
#endif
                                        !(kind == LogicKind::TriggerHurt && (record.flags & kLogicNoPlayer));
                    if (kind == LogicKind::TriggerHurt)
                    {
                        // Half a second's worth every half second. state.phase
                        // counts the milliseconds to the next.
                        state.phase -= ms;
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD) // (the campaign's end only)
                        // (... or the gene worm's claw: its blow.)
                        const bool claw = (record.extra[2] & kGeneWormHit) != 0;
#else
                        constexpr bool claw = false;
#endif
                        // (Boxes in a canal: the campaign's, not a match's.)
                        if (fullGuest() && !state.running && state.phase <= 0 && !claw)
                            detail::hurtBoxes(w, player, i, inside);
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
                        if (inside && !state.running && state.phase <= 0 && claw)
                        {
                            // The gene worm's claw: its blow, a claw's sound
                            // where it lands, what it names each time, and
                            // two seconds before the next.
                            logicHurt(player, geneWormHit(w, record), hurtKindsOf(kDmgCrush), kDmgCrush);
                            clawStrikeHeard(w, player.origin);
                            state.phase = 2000;
                            if (record.target != 0)
                                logicUseTargets(w, player, i, kUseToggle, 0);
                        }
                        else
#endif
                        if (inside && !state.running && state.phase <= 0)
                        {
                            logicHurt(player, static_cast<std::int32_t>(record.extra[0]) / 2, hurtKindsOf(record.extra[1]),
                                      record.extra[1]);
                            state.phase = 500;
                            if (record.target != 0 && !(state.bits & 1))
                            {
                                state.bits |= 1;
                                logicUseTargets(w, player, i, kUseToggle, 0);
                            }
                        }
                        if (state.phase < 0)
                            state.phase = 0;
                    }
#ifndef HLDS_CHILD
                    else if (kind == LogicKind::TriggerPush && !inside && !state.running && !state.dead)
                        detail::pushBoxes(w, player, i, ms);
#endif
                    else if (kind == LogicKind::TriggerPush && inside && !state.running && !state.dead)
                    {
#ifndef HLDS_CHILD
                        detail::pushBoxes(w, player, i, ms);
#endif
                        // CTriggerPush::Touch. Once: its speed added to theirs, and
                        // it is gone. Otherwise their base velocity for as long
                        // as they are in it (the player's move makes of it a push
                        // up and a carry along: HlPlayerMove.hpp), what more than
                        // one push them by added together.
                        if (record.flags & kLogicFireOnce)
                        {
                            for (int a = 0; a < 3; ++a)
                                player.velocity[a] += record.move[a];
                            if (player.velocity[2] > 0)
                            {
                                player.onGround = false;
                                player.groundMover = -1;
                            }
                            state.dead = true;
                        }
                        else
                        {
                            for (int a = 0; a < 3; ++a)
                                player.push.value.v[a] += record.move[a];
                        }
                    }
                    else if (kind == LogicKind::Friction && inside)
                    {
                        // CFrictionModifier::ChangeFriction, for this frame (the
                        // game's move puts it back after each).
                        const int hold = record.extra[0] > 100 ? 100 : static_cast<int>(record.extra[0]);
                        player.slip.value = static_cast<std::uint8_t>(100 - hold);
                    }
                    else if (kind == LogicKind::TriggerGravity && inside)
                    {
                        // CTriggerGravity::GravityTouch: from now on, until
                        // another says otherwise.
                        const auto percent = static_cast<std::uint8_t>(record.extra[0] == 0 ? 100 : record.extra[0]);
                        player.gravityPercent.value = static_cast<std::uint8_t>(percent == 100 ? 0 : percent);
                        if (w.globals != nullptr)
                            w.globals->set(kGlobalPlayerGravity, percent);
                    }
                    else if (kind == LogicKind::TriggerTeleport && inside && !(record.flags & kLogicNoPlayer))
                    {
                        for (int a = 0; a < 3; ++a)
                        {
                            player.origin[a] = record.move[a];
                            player.velocity[a] = 0;
                        }
                        player.onGround = false;
                        player.groundMover = -1;
                        w.faceSet = true;
                        w.faceYaw = static_cast<std::uint16_t>(record.extra[0]);
                    }
                }
                else if (kind == LogicKind::AutoSave)
                {
                    const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]),
                                        fxFromInt(record.mins[2])};
                    const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]),
                                        fxFromInt(record.maxs[2])};
                    if (detail::playerTouchesBox(player, mins, maxs, 0) && logicMasterAllows(w, i))
                    {
                        w.saveRequested = true;
                        state.dead = true;
                    }
                }
                else if (kind == LogicKind::ChangeLevel)
                {
                    const fx mins[3] = {fxFromInt(record.mins[0]), fxFromInt(record.mins[1]),
                                        fxFromInt(record.mins[2])};
                    const fx maxs[3] = {fxFromInt(record.maxs[0]), fxFromInt(record.maxs[1]),
                                        fxFromInt(record.maxs[2])};
                    if ((record.flags & kLogicTouch) && w.pendingChange < 0 &&
                        detail::playerTouchesBox(player, mins, maxs, 0))
                        logicUse(w, player, i, -1, kUseToggle);
                }
                else
                    detail::touchedBy(w, player, i);
            }
        }

        {
            HL_LOGIC_PART(Lights);
            // 4. The switched lights: each style is as the last light of it
            //    says.
            w.stylesOff = 0;
            const RecordList lights = recordsOf(w, kWalkLights);
            for (int n = 0; n < lights.count; ++n)
            {
                const int i = lights[n];
                const LogicRecord &record = w.records[i];
                if (record.kind != static_cast<std::uint8_t>(LogicKind::Light) || record.extra[0] >= kLightStyles ||
                    record.extra[0] < 32)
                    continue;
                const std::uint64_t bit = std::uint64_t(1) << record.extra[0];
                const bool off = (w.states[i].bits & 1) != 0;
                w.stylesOff = off ? (w.stylesOff | bit) : (w.stylesOff & ~bit);
                // (On, it shines by its pattern, if it has one: CLight::Use.)
                w.stylePattern.value[record.extra[0] - 32] =
                    !off && record.extra[1] != 0 && w.strings.value != nullptr ? w.strings.value + record.extra[1] : nullptr;
            }

            // 5. What each brush shows of its textures, and the conveyors.
            const RecordList shown = recordsOf(w, kWalkShown);
            for (int n = 0; n < shown.count; ++n)
            {
                const int i = shown[n];
                const LogicRecord &record = w.records[i];
                const LogicState &state = w.states[i];
                if (record.brush == kNoBrush || record.brush >= w.brushCount)
                    continue;
                BrushState &brush = w.brushStates[record.brush];
                switch (static_cast<LogicKind>(record.kind))
                {
                case LogicKind::Button:
                    brush.frame = state.move != MoveState::AtBottom;
                    break;
                case LogicKind::Static:
                case LogicKind::ButtonTarget:
                    brush.frame = state.bits & 1;
                    break;
                case LogicKind::HealthCharger:
                case LogicKind::SuitCharger:
                    brush.frame = static_cast<int>(state.bits) >= chargerCapacity(w, record); // nothing left in it
                    break;
                case LogicKind::Conveyor:
                {
                    if (state.dead || !brush.active)
                        break;
                    const int way = (state.bits & 1) ? -1 : 1;
                    brush.scroll = (brush.scroll + static_cast<fx>((static_cast<std::int64_t>(record.speed) * way * ms) / 1000)) &
                                   (fxFromInt(1024) - 1);
                    // Whoever stands on it goes with it, as far as the world
                    // lets them.
                    if (!(record.extra[0] & 1) && player.onGround && player.groundMover == static_cast<int>(record.brush) &&
                        w.world != nullptr)
                    {
                        fx to[3];
                        for (int a = 0; a < 3; ++a)
                            to[a] = player.origin[a] + static_cast<fx>((static_cast<std::int64_t>(record.move[a]) * way * ms) / 1000);
                        if (positionFree(*w.world, player.ducked, to))
                        {
                            for (int a = 0; a < 3; ++a)
                                player.origin[a] = to[a];
                        }
                    }
                    break;
                }
                default:
                    break;
                }
            }
        }
        // (The USE the next tick's shoves are of: see useHeldAtTouch.)
        w.useHeldAtTouch.value = w.useHeld.value;
    }

    /// A game between consoles: someone who is not this console's player
    /// (`ghost`: where their own console says they are) walks into things
    /// here too -- the triggers they are in fire, the doors and buttons
    /// they touch go, the lift they stand on starts, what gives way under
    /// them begins to. Every console works that out for every player, so
    /// the same things move on all of them. Nothing is done TO the ghost:
    /// what hurts, pushes or carries someone is their own console's
    /// business.
    inline void logicGhostTouch(LogicWorld &w, PlayerState &ghost)
    {
        const bool sharing = w.sharing;
        w.sharing = false; // (nothing a ghost does is told back)
        const RecordList ticked = recordsOf(w, kWalkTick);
        for (int n = 0; n < ticked.count; ++n)
        {
            const int i = ticked[n];
            const LogicRecord &record = w.records[i];
            LogicState &state = w.states[i];
            if (state.dead)
                continue;
            const auto kind = static_cast<LogicKind>(record.kind);
            const bool on = record.brush != kNoBrush && ghost.onGround &&
                            ghost.groundMover == static_cast<int>(record.brush);
            if (kind == LogicKind::PlatRot)
            {
                if (!(record.flags & kLogicToggle) && state.move == MoveState::AtBottom && on)
                    detail::moverStart(w, i, MoveState::GoingUp);
            }
            else if (kind == LogicKind::Breakable)
            {
                if ((record.flags & kLogicPressure) && on && state.timer < 0)
                    state.timer = record.delayMs > 0 ? static_cast<std::int32_t>(record.delayMs) : 100;
            }
            else if (kind != LogicKind::TriggerHurt && kind != LogicKind::TriggerPush &&
                     kind != LogicKind::TriggerTeleport && kind != LogicKind::TriggerGravity &&
                     kind != LogicKind::Friction && kind != LogicKind::AutoSave &&
                     kind != LogicKind::ChangeLevel && kind != LogicKind::Music)
                detail::touchedBy(w, ghost, i);
        }
        w.sharing = sharing;
    }

    namespace detail
    {
        /// The box of a record that can be used, where it is now: its
        /// brush's (false: gone) -- or, of the chargers and scanners that are
        /// models, the record's own.
        inline bool usableBox(const LogicWorld &w, const LogicRecord &record, fx *mins, fx *maxs)
        {
            if (record.brush == kNoBrush)
            {
#if HLDS_WITH(UNITS) || HLDS_DS_CHILD
                for (int a = 0; a < 3; ++a)
                {
                    mins[a] = fxFromInt(record.mins[a]);
                    maxs[a] = fxFromInt(record.maxs[a]);
                }
                // (An eye scanner of the PC's Decay, in a map converted up to
                // v0.8.1: 15 under its place to 22 over it, where what is
                // seen is 28 to 72 over it.)
                if (record.kind == static_cast<std::uint8_t>(LogicKind::EyeScanner) &&
                    record.maxs[2] - record.mins[2] < 40)
                {
                    mins[2] += fxFromInt(43);
                    maxs[2] += fxFromInt(50);
                }
                return record.maxs[2] > record.mins[2];
#else
                return false;
#endif
            }
            if (w.movers == nullptr || !w.brushStates[record.brush].active)
                return false;
            const MoverHull &hull = w.movers[record.brush];
            for (int a = 0; a < 3; ++a)
            {
                mins[a] = hull.mins[a];
                maxs[a] = hull.maxs[a];
            }
            return true;
        }
    } // namespace detail

    /// What USE would work on: the nearest usable thing within reach that the
    /// player is facing. `forward` is the view direction, unit length, Q12.
    /// Returns a record index, or -1.
    inline int logicFindUsable(const LogicWorld &w, const fx *eye, const fx *forward,
                               bool toStrike = false)
    {
        int best = -1;
        fx bestFacing = kUseMinFacing;
        for (int i = 0; i < w.recordCount; ++i)
        {
            const LogicRecord &record = w.records[i];
            const auto kind = static_cast<LogicKind>(record.kind);
            // Asked what a blow would land on, the answer is what breaks;
            // asked what USE would work, it is buttons, the doors that open
            // by hand, and the boxes to pull.
            const bool usable =
                toStrike ? (detail::isBreakable(record) && !(record.flags & kLogicTriggerOnly) &&
                            breakMaterial(record) != 7)
                         : ((kind == LogicKind::Button && !(record.flags & kLogicTouch)) ||
                            (kind == LogicKind::MomentaryButton && !(record.flags & kLogicTriggerOnly)) ||
                            kind == LogicKind::HealthCharger || kind == LogicKind::SuitCharger ||
#if HLDS_WITH(OPFOR)
                            kind == LogicKind::MortarWheel ||
#endif
#if HLDS_WITH(UNITS)
                            kind == LogicKind::EyeScanner ||
#endif
                            kind == LogicKind::Pushable ||
                            ((kind == LogicKind::Door || kind == LogicKind::DoorRotating ||
                              kind == LogicKind::ButtonTarget) &&
                             (record.flags & kLogicUseOnly)));
            if (!usable || w.states[i].dead)
                continue;
            fx mins[3], maxs[3];
            if (!detail::usableBox(w, record, mins, maxs))
                continue;
            // The point of its box nearest the eye.
            fx to[3];
            for (int a = 0; a < 3; ++a)
            {
                const fx nearest = eye[a] < mins[a] ? mins[a] : (eye[a] > maxs[a] ? maxs[a] : eye[a]);
                to[a] = nearest - eye[a];
            }
            const fx distance = fxLength(to);
            if (distance > kUseRange)
                continue;
            // Inside its box counts as facing it.
            fx facing = kFxOne;
            if (distance > 0)
            {
                facing = static_cast<fx>((static_cast<std::int64_t>(to[0]) * forward[0] +
                                          static_cast<std::int64_t>(to[1]) * forward[1] +
                                          static_cast<std::int64_t>(to[2]) * forward[2]) /
                                         distance);
            }
            // (Of two faced as squarely, the first, as the game takes them:
            // c1a0d's microwave is five buttons in one box, each locked until
            // the one before it is pressed -- and pressed, it is gone into the
            // wall, and the next is the first.)
            if (best < 0 ? facing >= bestFacing : facing > bestFacing)
            {
                bestFacing = facing;
                best = i;
            }
        }
        return best;
    }

    /// USE held on a box (CPushable::Use): the player's own speed along the
    /// floor comes to it bit by bit -- a quarter a frame at the game's 60 --
    /// each way only while it is slower than they are. (USE held already has them
    /// at a third of their speed, MoveCommand::use: that keeps it in reach.)
    /// Only from someone with their feet on the ground, and not on the box.
    inline void logicPull(LogicWorld &w, const PlayerState &player, int index, int ms)
    {
        const LogicRecord &record = w.records[index];
        if (!player.onGround || player.groundMover == record.brush ||
            (player.velocity[0] == 0 && player.velocity[1] == 0))
            return;
        fx *v = w.states[index].travel;
        for (int a = 0; a < 2; ++a)
        {
            const fx gain = static_cast<fx>((static_cast<std::int64_t>(player.velocity[a]) * ms * 15) / 1000);
            const fx limit = player.velocity[a] - gain;
            if ((v[a] < 0 ? -v[a] : v[a]) < (limit < 0 ? -limit : limit))
                v[a] += gain;
        }
        detail::boxLimit(record, v);
        detail::boxScrape(w, index);
    }

    // ------------------------------------------------------------------ driving the tram
    //
    // The player at a track train's controls (player.cpp's PFLAG_ONTRAIN and
    // plats.cpp's Use with USE_SET): forward and back step its speed a
    // quarter of its whole at a press, through stopped to backwards. What
    // has them is the train's own state (LogicState::phase).

    /// The track train the player is driving, or -1.
    inline int trainDriven(const LogicWorld &w)
    {
        for (int i = 0; i < w.recordCount; ++i)
        {
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::TrackTrain) &&
                (w.states[i].phase & detail::kTrainDriven))
                return i;
        }
        return -1;
    }

    namespace detail
    {
        /// CFuncTrackTrain::OnControls: whether the player stands where train
        /// `index` is driven from -- its func_traincontrols, in its own
        /// space as it turns; with none, anywhere in it and up to 72 units
        /// above.
        inline bool trainOnControls(const LogicWorld &w, const PlayerState &player, int index)
        {
            const LogicRecord &record = w.records[index];
            const LogicState &state = w.states[index];
            if (record.brush == kNoBrush || (record.flags & kLogicSelfDriven) || state.running || state.dead ||
                state.move == kCarried)
                return false;
            const Brush &built = w.brushes[record.brush];
            const bool own = record.mins[0] != 0 || record.mins[1] != 0 || record.mins[2] != 0 ||
                             record.maxs[0] != 0 || record.maxs[1] != 0 || record.maxs[2] != 0;
            fx local[3];
            toMoverSpace(w.movers[record.brush], player.origin, local);
            for (int a = 0; a < 3; ++a)
            {
                const fx lo = fxFromInt(own ? record.mins[a] : built.mins[a]) - built.origin[a];
                const fx hi = fxFromInt(own ? record.maxs[a] : built.maxs[a] + (a == 2 ? 72 : 0)) - built.origin[a];
                if (local[a] < lo || local[a] > hi)
                    return false;
            }
            return true;
        }
    } // namespace detail

    /// Let go of the train, if the player is driving one. It goes on as it
    /// was going.
    inline void trainRelease(LogicWorld &w)
    {
        for (int i = 0; i < w.recordCount; ++i)
        {
            if (w.records[i].kind == static_cast<std::uint8_t>(LogicKind::TrackTrain))
                w.states[i].phase &= ~detail::kTrainDriven;
        }
    }

    /// The track train at whose controls the player stands, for USE to give
    /// them: its record, or -1.
    inline int trainToUse(const LogicWorld &w, const PlayerState &player)
    {
        if (!player.onGround || player.groundMover < 0)
            return -1;
        for (int i = 0; i < w.recordCount; ++i)
        {
            const LogicRecord &record = w.records[i];
            if (record.kind == static_cast<std::uint8_t>(LogicKind::TrackTrain) &&
                record.brush == static_cast<std::uint16_t>(player.groundMover) && detail::trainOnControls(w, player, i))
                return i;
        }
        return -1;
    }

    /// USE: standing on a train at its controls, take them; having them,
    /// let go. False if neither: USE is something else's.
    inline bool trainUse(LogicWorld &w, const PlayerState &player)
    {
        if (trainDriven(w) >= 0)
        {
            trainRelease(w);
            return true;
        }
        const int i = trainToUse(w, player);
        if (i < 0)
            return false;
        w.states[i].phase |= detail::kTrainDriven;
        detail::trainShow(w, i);
        if (w.heard != nullptr && w.sounds != nullptr && w.sounds[i].unlocked != kNoSound)
            w.heard->add(w.sounds[i].unlocked, nullptr, 102, 0);
        return true;
    }

    /// A frame of the player at the controls. `step` is +1 for a press of
    /// forward, -1 of back, 0 for neither. They let go by jumping, by
    /// stepping sideways, by leaving the train, or by dying; and the train
    /// lets go of them when its track takes it over.
    inline void trainControl(LogicWorld &w, const PlayerState &player, int step, bool side, bool jump)
    {
        const int index = trainDriven(w);
        if (index < 0)
            return;
        const LogicRecord &record = w.records[index];
        LogicState &state = w.states[index];
        if (player.health <= 0 || jump || side || !player.onGround ||
            player.groundMover != static_cast<int>(record.brush) || state.running)
        {
            trainRelease(w);
            return;
        }
        // (On a lift, it is the lift's: the driver keeps the controls, and
        // drives off when it has landed.)
        if (step == 0 || record.speed <= 0 || state.move == detail::kCarried)
            return;
        // (The game's sum: what quarter it is at, as a whole number, and a
        // quarter on or back from there.)
        int quarter = static_cast<int>((static_cast<std::int64_t>(state.speed) * 4) / record.speed) + step;
        quarter = quarter > 4 ? 4 : (quarter < -4 ? -4 : quarter);
        if ((record.flags & kLogicForwardOnly) && quarter < 0)
            quarter = 0;
        const fx was = state.speed;
        state.speed = static_cast<fx>((static_cast<std::int64_t>(record.speed) * quarter) / 4);
        detail::trainShow(w, index);
        if (was != 0 && state.speed == 0)
            detail::trainBrakes(w, index);
        else if (was == 0 && state.speed != 0)
            detail::trainStarts(w, index);
    }

    /// What the display shows of the train the player drives: the frame of
    /// the game's picture (detail::trainPicture), as of their last press;
    /// -1 if they drive none.
    inline int trainSpeedStep(const LogicWorld &w)
    {
        const int index = trainDriven(w);
        return index < 0 ? -1 : (w.states[index].phase & detail::kTrainShownMask) >> detail::kTrainShownShift;
    }
} // namespace hldata

// (The env_ entities that are only seen and felt are used from here and are
// in HlEffects.hpp, which comes with the monsters: an explosion hurts.)
#include "HlMonsters.hpp"
