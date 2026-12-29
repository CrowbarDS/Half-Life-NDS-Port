#pragma once

#include "EngineObject.hpp"

// The running map: everything about it that changes.
//
// The level file is read-only tables. This holds the other half -- where each
// brush entity is right now, what each logic record is doing, the collision's
// picture of both -- and advances it, once per displayed frame:
//
//   1. the entity logic (shared/HlLogic.hpp): timers, doors and lifts moving,
//      triggers the player has walked into. Moving brushes carry and push the
//      player here.
//   2. USE, if the player pressed it.
//   3. the player's own movement, against the world as the logic left it.
//
// The order matters: a lift moves and takes the player with it BEFORE the
// player's move looks for the ground, or they would fall through it for a
// frame every frame.
//
// One arrays-and-a-loop design on purpose (see HlLogic.hpp). `game` is it.

#include <string>
#include <vector>

#include "HlFrameClock.hpp"
#include "HlGlobalEnts.hpp"
#include "HlLamp.hpp"
#include "HlLightStyle.hpp"
#include "HlMonsters.hpp"
#include "HlAimMarks.hpp"
#include "HlTouchLayout.hpp"
#if HLDS_WATCHES
#include "HlNetWatch.hpp"
#endif
#include "HlSave.hpp"
#include "HlTransition.hpp"
#include "HlVisitorMinds.hpp"

namespace hldata::detail
{
    struct StreamOut; // (HlSaveState.hpp)
    struct StreamIn;
}

namespace hlrt
{
    class Game
    {
    public:
        /// Everything the player can collide with. The player's movement and
        /// the logic both work on this one.
        hldata::MoveWorld world;
        hldata::LogicWorld logic;
        /// The map's actors: its own, and room for those who arrive with the
        /// player.
        hldata::ActorWorld actors;
        /// What the player holds, as an actor of its own: it is drawn at the
        /// eye, turned as the view is. Inactive on a map without one.
        hldata::ActorState held;
        /// What has been heard and not yet played (audio/Sound empties it).
        hldata::SoundQueue heard;
        /// The suit's lamp; and, while it is alight, where its light is this
        /// frame (`lampLit`: it has one): on what the middle of the view
        /// meets, Q12 units.
        hldata::LampState lamp;
        hldata::fx lampAt[3] = {0, 0, 0};
        /// The COMMAND line's cheats, for the session (not saved): the
        /// player's state points here.
        hldata::Cheats cheats;
#if HLDS_DEV && HLDS_WITH(DECAY)
        std::int32_t debugHold[2] = {}; ///< a trigger held by debug_fire.txt, for so long (ms)
#endif
        /// What the game has told the achievements this frame (the logic
        /// points here once a map is loaded: Achievements::attach).
        hldata::AchEvents achievements;
        /// Whether the crosshair is drawn (the COMMAND line's crosshair).
        bool crosshair = true;
        /// Whether the guns' aim may bend towards a monster (the OPTIONS'
        /// AUTOAIM, the game's sv_aim): put here each frame from the
        /// settings, for the game to give its logic.
        bool autoaim = false;
        /// The brackets round what USE would take, and Lock-On (the
        /// OPTIONS'; not on a console sent the game), put here likewise; and
        /// the boxes they are round this frame, in the world, for whoever
        /// draws them (AimMarks).
        bool useMarks = false;
#ifndef HLDS_CHILD
        bool lockOn = false;
#endif
        struct MarkBox
        {
            bool on = false;
            hldata::fx mins[3], maxs[3];
        };
        MarkBox useBox;
#ifndef HLDS_CHILD
        MarkBox lockBox;
#endif
        /// The models of what the player's weapons throw and leave about, by
        /// the projectile's kind (a hand grenade, the launcher's, and
        /// kShotBolt..kShotHornet), found by name when the map is set up: -1
        /// where the map has not got one (its mark is drawn instead).
        int thrownModel(int kind) const
        {
            if (kind == hldata::kShotGrenade)
                return grenade_[0];
            if (kind == hldata::kShotContact)
                return grenade_[1];
#if HLDS_WITH(OPFOR)
            if (kind == hldata::kShotPenguin)
                return penguin_;
            if (kind == hldata::kShotMortar)
                return mortarShell_;
#endif
            // (The monsters' snarks and hornets are the player's to look at.)
            if (kind == hldata::kShotSnarkFoe)
                kind = hldata::kShotSnark;
            else if (kind == hldata::kShotHornetFoe)
                kind = hldata::kShotHornet;
            else if (kind == hldata::kShotRocketFoe)
                kind = hldata::kShotRocket; // (a tank's: the RPG's rocket)
            return kind >= hldata::kShotBolt && kind <= hldata::kShotHornet ? thrown_[kind - hldata::kShotBolt] : -1;
        }
        /// ... of `shot` itself (They Hunger's TNT is a grenade drawn as its
        /// own w_tnt: kSpriteTnt).
        int thrownModel(const hldata::Projectile &shot) const
        {
#if HLDS_WITH(HUNGER)
            if (shot.kind == hldata::kShotGrenade && shot.sprite < 0x8000)
                return tnt_;
#endif
            return thrownModel(shot.kind);
        }
        /// The model (into the map's ModelRefs) a spent casing of piece
        /// kind `kind` is drawn as -- shell.mdl, shotgunshell.mdl -- or -1:
        /// another kind, or a map that has not got it (it is a triangle).
        int shellModel(int kind) const
        {
#if HLDS_WITH(OPFOR)
            // (... saw_shell.mdl and saw_link.mdl: the M249's.)
            if (kind == hldata::kPieceSawShell || kind == hldata::kPieceSawLink)
                return shell_[2 + kind - hldata::kPieceSawShell];
#endif
            return kind == hldata::kPieceShell ? shell_[0] : (kind == hldata::kPieceShotShell ? shell_[1] : -1);
        }
        bool lampLit = false;
        int lampRest = 0; ///< the battery's drain left over (lampTick)
        int lampDistance = 0; ///< how far off the lamp's light is, in units
        /// The switches that outlive a map. Not reset by create() or
        /// destroy(): only a new game clears them.
        hldata::Globals globals;
        /// What the maps share (HlGlobalEnts.hpp): which map each thing with
        /// a globalname is in, or that it is gone. Kept as globals are.
        std::vector<hldata::GlobalEnt> globalEnts;
        /// The hash of the name of the map create() is for: what its global
        /// entities are noted under. Set before create(); 0: none of that.
        std::uint32_t mapHash = 0;

        /// The memory create() will need for the level just read, taken in
        /// one block before anything else of the map's: called at the start
        /// of its load, while the heap is still in one piece. (create()
        /// takes it itself if this was not called, or was for another level.)
        bool reserve();
        /// Allocate and initialise the live state for the loaded level.
        bool create();
        void destroy();

        /// Advance by `vblanks` sixtieths of a second.
        void frame(int vblanks);

        /// The ChangeLevel record the player has set off, or -1. main() acts
        /// on it between frames.
        int pendingChange() const { return logic.pendingChange; }
        /// What crosses to the next map, for the pending change.
        hldata::Arrival makeArrival() const;
        /// Put the player where `arrival` says they are in this map. False if
        /// it cannot (no such landmark): they stay at the map's own start.
        bool applyArrival(const hldata::Arrival &arrival);

        // ---- what outlives a map, and saving it ----

        /// Forget everything a game in progress has built up: a new game.
        void resetProgress();
        /// Note what is broken in the map that is loaded, under its name's
        /// hash. Call before the map is let go, and before saving.
        void rememberMap(std::uint32_t mapHash);
        /// What rememberMap keeps, made again where the heap is free now:
        /// noted as a map is left, it went into that map's last holes, and
        /// would part the heap under the next one. Call once the map left is
        /// let go, before the next is read.
        void settleVisited();
        /// Break again what was broken the last time this map was here. Call
        /// once the map is up.
        void restoreMap(std::uint32_t mapHash);
        /// Everything a save holds, for the map called `map`.
        hldata::SaveData snapshot(const std::string &map);
        /// The same without the map's own state -- its largest part, 100 KB
        /// and more -- which belongs at `middleAt` in its state and comes to
        /// `middleBytes`: streamState makes it, a piece at a time, as the
        /// save is written (SaveWriter's beginSplit). The game must not move
        /// in between.
        hldata::SaveData snapshotSplit(const std::string &map, std::size_t &middleAt, std::uint32_t &middleBytes);
        bool streamState(bool (*sink)(void *context, const std::uint8_t *bytes, std::size_t size), void *context);
        /// Take a save's switches and broken things as the game's own. Call
        /// BEFORE loading its map: the map reads the switches as it starts.
        void adoptProgress(const hldata::SaveData &save);
        /// Put the player (and the train they rode) where the save has them.
        /// Call once its map is up.
        void placeFromSave(const hldata::SaveData &save);
        /// Who came into a save's map with the player, if anyone did: what
        /// its map is to be begun with (loadLevel's arrival), so that they
        /// are there for the save's state to be laid over. False if it has
        /// none.
        static bool arrivalOf(const hldata::SaveData &save, hldata::Arrival &out);
        /// The whole of the map's state as the save has it, laid over the
        /// map just begun: every door, trigger and actor as it was. False
        /// if the save has none that fits this map as it is cooked -- the
        /// map is then as it begins, with the player put back (the older,
        /// coarser way). Call after placeFromSave.
        bool layState(const hldata::SaveData &save);
#if HLDS_WITH(DECAY)
        /// The CRC of the map's state as it is now (streamState): what two
        /// consoles compare before a mission goes on; and as layState had
        /// just laid it.
        std::uint32_t stateDigest();
        std::uint32_t laidDigest = 0;
        /// A player put into a mission as they were (HlMission.hpp): the
        /// weapon in their hand taken up afresh.
        void takenUp();
#endif
        /// What a save says of itself: where, the chapter, how long played.
        hldata::SaveHeading heading(const std::string &map) const;

        // ---- the maps left, kept to come back to (HlMapStore.hpp) ----

        /// How long what storeMap writes is.
        std::uint32_t storedBytes();
        /// The whole of the map as it is left -- its state and its monsters'
        /// minds -- through `out`. Call after makeArrival (who went along is
        /// leftWith()), before the map is let go.
        bool storeMap(hldata::detail::StreamOut &out);
        /// ... laid back over the map just begun (before applyArrival), and
        /// those of sentAway who `landed` (bit by bit) taken out of it. False
        /// if it does not fit the map as it is cooked -- or ran out part of
        /// the way, and the map is to be begun again.
        bool layStored(hldata::detail::StreamIn &in, const std::int16_t *sentAway, std::uint8_t landed);
        /// Whether the last layStored laid the monsters' minds as well (not:
        /// a block of another build's, and they think afresh).
        bool storedMinds = false;
        /// Which actors went along with the player at the last makeArrival
        /// (-1: none), and which of an Arrival's visitors the last
        /// applyArrival placed (bit by bit).
        const std::int16_t *leftWith() const { return leftWith_; }
        std::uint8_t placed() const { return placed_; }
        /// Seconds played, this game.
        std::uint32_t playSeconds() const { return static_cast<std::uint32_t>(playMs_ / 1000); }
        std::uint64_t playMs() const { return playMs_; }

        /// Where each brush entity is, for the renderer.
        const hldata::BrushState *brushStates() const { return brushStates_; }

        Game() = default;
        Game(const Game &) = delete;
        Game &operator=(const Game &) = delete;

    private:
        hldata::BrushState *brushStates_ = nullptr;
        hldata::MoverHull *movers_ = nullptr;
        hldata::MoverReach *reach_ = nullptr; ///< MoveWorld::reach
        hldata::LogicState *states_ = nullptr;
        hldata::LadderVolume *ladders_ = nullptr;
        std::uint8_t *cornerState_ = nullptr;
        hldata::ActorState *actorStates_ = nullptr;
        hldata::SolidBox *actorBoxes_ = nullptr;
        /// The one block the arrays above (and linkShut_, aiSlots_, aiHeld_)
        /// are laid out in (reserve), and how big it is.
        std::uint8_t *arrays_ = nullptr;
        /// A bit for each logic record whose pieces have been thrown (it
        /// broke); `piecesStale_`, to be noted again from what is broken now
        /// (a map begun, a save laid) before the next break is looked at.
        std::uint8_t *piecesOut_ = nullptr;
        bool piecesStale_ = true;
        std::uint32_t arraysBytes_ = 0;
        /// Put in hand the model of the weapon the player has out.
        void takeInHand();
        hldata::WeaponState weapon_;
#ifndef HLDS_CHILD
        hldata::LockOn lock_;     ///< whom Lock-On holds on to
#endif
        hldata::UseMark mark_;    ///< what the brackets are round, and until it is looked for again
        std::int32_t markMs_ = 0;
        /// The weapons' command seed (weaponsTick): one more each tick, as
        /// the game's engine counts its commands. (Not in a save.)
        std::uint32_t shotSeed_ = 0;
        int inHand_ = -1; ///< the weapon `held` is the model of
        bool radio_ = false; ///< ... and it is the satchels' radio
        std::int16_t thrown_[6] = {-1, -1, -1, -1, -1, -1}; ///< thrownModel
#if HLDS_WITH(OPFOR)
        std::int16_t shell_[4] = {-1, -1, -1, -1};            ///< shellModel
        std::int16_t penguin_ = -1;                           ///< thrownModel: w_penguin
        std::int16_t mortarShell_ = -1;                       ///< thrownModel: mortarshell
#else
        std::int16_t shell_[2] = {-1, -1};                    ///< shellModel
#endif
        hldata::BreakGibs breakGibs_;                          ///< ActorWorld::breakGibs
        std::int16_t grenade_[2] = {-1, -1};                  ///< thrownModel: w_grenade, grenade
#if HLDS_WITH(HUNGER)
        std::int16_t tnt_ = -1;                               ///< thrownModel: w_tnt
#endif
        /// Whether any satchel charge is out (and so the radio in hand).
        bool satchelsOut() const
        {
            for (const hldata::Projectile &shot : actors.shots)
            {
                if (shot.active && shot.kind == hldata::kShotSatchel)
                    return true;
            }
            return false;
        }
        int lastHealth_ = 100;
        /// How strong each of the map's changing lights was when the
        /// vertices they reach were last worked out (HlLightStyle.hpp).
        std::uint16_t styleValues_[hldata::kLightStyles];
        /// The styles those lights are of, a bit each; and the stretches of
        /// the level's patches that the same styles reach. (A guest's
        /// program has no room for more than one: all of them.)
        std::uint64_t stylesUsed_ = 0;
#ifdef HLDS_CHILD
        static constexpr int kLightRunsMost = 1;
#else
        static constexpr int kLightRunsMost = 32;
#endif
        hldata::LightRun lightRuns_[kLightRunsMost];
        int lightRunCount_ = 0;
        /// Until what the map writes as it is come into is written (ms);
        /// negative: it has been, or is not to be.
        int startMessagesMs_ = -1;
        std::uint32_t stepCount_ = 0;
        std::uint32_t stepSeed_ = 0x2545F491u;
        /// Which of a step's four sounds is the next (PM_PlayStepSound):
        /// one foot then the other, each one of its two at random -- the
        /// first and third, the second and fourth. (A draw of its own:
        /// nothing of the game's chances is used up.)
        int nextStep()
        {
            stepSeed_ = stepSeed_ * 1664525u + 1013904223u;
            return static_cast<int>((stepCount_++ & 1) | ((stepSeed_ >> 30) & 2));
        }
        std::uint8_t *linkShut_ = nullptr; ///< ActorWorld::linkShut
        /// What the monsters think and hear (HlAi.hpp; ActorWorld::ai): a
        /// monster's worth for each actor that thinks, and a place for each
        /// actor.
        hldata::AiWorld ai_;
        hldata::AiMonster *aiMonsters_ = nullptr;
        std::int16_t *aiSlots_ = nullptr;
        std::uint8_t *aiHeld_ = nullptr;
        bool wasDeep_ = false; ///< the player was in water to the waist a frame ago
        std::uint32_t swimSeed_ = 1; ///< the chance in when a swimming sound is heard
        int trainForward_ = 0; ///< forward or back as it was held a frame ago: a press drives a train
        /// The view from a trigger_camera (LogicWorld::camera), put over the
        /// player's own after it is worked out -- whose yaw and pitch (the
        /// way the player looks, which is the camera's) are kept here
        /// meanwhile, and given back as it ends.
        void cameraView();
#if HLDS_WATCHES
        /// A match only watched (HlNetWatch.hpp): the camera put where whoever
        /// watches is looking from, by what they ask for.
        void watchView(hldata::NetWatchInput ask, int ms);
        hldata::NetWatchView watch_;
        bool watchOn_ = false;
#endif
        mutable std::int16_t leftWith_[hldata::kMaxVisitors] = {-1, -1, -1, -1, -1, -1, -1, -1};
        /// What of the map's global entities goes along (makeArrival), until
        /// the next map takes it (applyArrival).
        mutable std::vector<hldata::GlobalCarried> carried_;
        /// ... and what those who go along think, likewise.
        mutable hldata::VisitorMinds minds_;
        std::uint8_t placed_ = 0;
        int cameraWas_ = -1;
        std::uint16_t ownYaw_ = 0;
        std::int16_t ownPitch_ = 0;
        /// What laying a state back over the map (a save's, a map come back
        /// to) does besides: what it was doing at that moment is cleared,
        /// what moves sounds again, the limits are this console's.
        void afterLay();
        /// snapshot's and snapshotSplit's: the map's own state in it, or
        /// (`split`) only where it goes and how long it is.
        hldata::SaveData snapshotParts(const std::string &map, bool split, std::size_t &middleAt,
                                       std::uint32_t &middleBytes);
        /// The player left the last map at its train's controls (makeArrival),
        /// and has this one's (applyArrival).
        mutable bool trainCarried_ = false;
        std::vector<hldata::SaveMapState> visited_;
        std::uint64_t playMs_ = 0;
        int slowCarry_ = 0; ///< host_timescale: the part of a sixtieth not yet run (Q8)
        hldata::FrameClock clock_; ///< what each frame is in milliseconds (every part of the game the same)
        char chapter_[44] = {};
        std::uint32_t title_ = 0;    ///< the chapter's title last said as a map was come into (nameHash)
        std::uint32_t titleMap_ = 0; ///< the map titleSaid_ is about
        bool titleSaid_ = false;     ///< the maps before said this one's title: not said again
        /// How the player came into this map (who came with them is in
        /// it): kept for a save of the map.
        hldata::Arrival came_;
    };

    HL_ENGINE_OBJECT(Game, game);
} // namespace hlrt
