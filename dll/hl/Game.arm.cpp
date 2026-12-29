#include "data/TextureStream.hpp"
#include "HlGameBuild.hpp"
#include "net/NetGame.hpp"
#include "game/Think.hpp"
#include "game/Game.hpp"

#include "HlDsRoom.hpp"
#include "HlMaterial.hpp"
#include "HlSaveState.hpp"
#include "HlVisitorCarry.hpp"
#include "HlMapStore.hpp"
#include "HlRenew.hpp"
#ifdef HLDS_COOP_BENCH
#include "HlCoopSync.hpp"
#endif

#include <cstdlib>
#include <cstring>
#include <new>

#include "DebugLog.hpp"
#include "Global.hpp"
#include "data/LevelFile.hpp"
#include "data/ModelCache.hpp"
#include "game/Input.hpp"
#include "game/Player.hpp"
#include "audio/Sound.hpp"
#include "render/HudDraw.hpp"
#include "platform/Rumble.hpp"
#include "render/ScreenFade.hpp"
#include "render/WaterWobble.hpp"
#include "render/TopText.hpp"
#include "render/BottomScreen.hpp"
#include "render/Camera.hpp"
#ifndef HLDS_CHILD
#include "render/WorldDraw.hpp"
#endif

// The game's half of Game (game/Game.hpp), in the game library: the engine's
// Game.cpp hands each call on to these through the GameFuncs table
// (GameApi.cpp). ARM code (the file name says so): the logic is inline in
// shared/ and is instantiated here, with its 64-bit arithmetic.

namespace hlrt
{
    namespace
    {
        using namespace hldata;

        /// The longest stretch of time advanced in one go. A frame that took
        /// longer -- a load, a hitch -- is played in slow motion rather than
        /// letting a door cover half its travel between two collision checks.
        constexpr int kMaxVblanks = 4;

        /// Where each of create()'s arrays goes in the one block reserve()
        /// takes: sizes from the level alone, each on eight.
        struct ArrayPlan
        {
            std::uint32_t brushStates, movers, reach, moverOrder, moverSlot, groupReach, states, ladders, ladderModels, corners, actorStates, actorBoxes,
                linkShut, aiSlots, aiHeld, boxPlanes, thrown, nameFirst, nameNext, sources, walks, total;
            int ladderCount, actorCount, sourceCount;
        };

        // (What the converter counts a map's actors and minds as needing on
        // a DS: HlDsRoom.hpp.)
        static_assert(sizeof(AiMonster) <= kDsMindBytes && sizeof(ActorState) <= kDsActorBytes);

        ArrayPlan planArrays(const LevelView &view)
        {
            ArrayPlan plan{};
            plan.ladderCount = 0;
            plan.sourceCount = 0;
            for (std::uint32_t i = 0; i < view.logicCount; ++i)
            {
                plan.ladderCount += view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Ladder);
                plan.sourceCount += view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::MultiSource);
            }
            // (On a multiplayer map, room for a match's players instead.)
            plan.actorCount = static_cast<int>(view.actorCount) + spareActorsOf(view);
            const std::uint32_t actors = static_cast<std::uint32_t>(plan.actorCount > 0 ? plan.actorCount : 1);
            std::uint32_t at = 0;
            // + 1: a level with no brushes or no logic still gets a valid pointer.
            auto take = [&](std::uint32_t &where, std::uint32_t bytes) {
                where = at;
                at += (bytes + 7) & ~7u;
            };
            take(plan.brushStates, (view.brushCount + 1) * sizeof(BrushState));
            take(plan.movers, (view.brushCount + 1) * sizeof(MoverHull));
            take(plan.reach, (view.brushCount + 1) * sizeof(MoverReach));
            take(plan.moverOrder, (view.brushCount + 1) * sizeof(std::uint16_t));
            take(plan.moverSlot, (view.brushCount + 1) * sizeof(std::uint16_t));
            take(plan.groupReach, (moverGroups(static_cast<int>(view.brushCount)) + 1) * sizeof(MoverReach));
            take(plan.states, (view.logicCount + 1) * sizeof(LogicState));
            take(plan.ladders, (plan.ladderCount + 1) * sizeof(LadderVolume));
            take(plan.ladderModels, (plan.ladderCount + 1) * sizeof(std::uint16_t));
            take(plan.corners, view.cornerCount + 1);
            take(plan.actorStates, actors * sizeof(ActorState));
            take(plan.actorBoxes, actors * sizeof(SolidBox));
            take(plan.linkShut, view.pathLinkCount + 1);
            take(plan.aiSlots, actors * sizeof(std::int16_t));
            take(plan.aiHeld, actors);
            take(plan.thrown, (view.logicCount + 8) / 8); // (a bit a record: Game::frame's breaks)
            // (The records by name: LogicWorld::byName.)
            take(plan.nameFirst, (view.nameCount + 1) * sizeof(std::uint16_t));
            take(plan.nameNext, (view.logicCount + 1) * sizeof(std::uint16_t));
            take(plan.sources, (plan.sourceCount + 1) * sizeof(std::uint16_t));
#ifndef HLDS_CHILD
            // (... and what each frame's walks go through: a DSi's, whose
            // maps are the big ones.)
            if (isDSiMode())
                take(plan.walks, (logicWalksRoom(view.logic, static_cast<int>(view.logicCount), view.sprites,
                                                 static_cast<int>(view.spriteCount)) +
                                  1) *
                                     sizeof(std::uint16_t));
#endif
            // (Its boxes' hulls: the planes of each size of box.)
            static_assert(kDsBoxSizeBytes == kBoxPlanes * sizeof(Plane), "HlDsRoom.hpp counts them so");
            take(plan.boxPlanes,
                 static_cast<std::uint32_t>(logicBoxSizes(view.logic, static_cast<int>(view.logicCount), view.brushes)) *
                     kBoxPlanes * sizeof(Plane));
            plan.total = at;
            return plan;
        }
    } // namespace

    bool Game::reserve()
    {
        const ArrayPlan plan = planArrays(level.view);
        if (arrays_ != nullptr && arraysBytes_ == plan.total)
            return true;
        std::free(arrays_);
        arrays_ = static_cast<std::uint8_t *>(std::malloc(plan.total));
        arraysBytes_ = arrays_ != nullptr ? plan.total : 0;
        return arrays_ != nullptr;
    }

    void Game::destroy()
    {
        hlrt::think.detach(); // (before what the worker reads goes)
        actors.ai = nullptr;
        std::free(aiMonsters_);
        aiMonsters_ = nullptr;
        aiSlots_ = nullptr;
        aiHeld_ = nullptr;
        linkShut_ = nullptr;
        actors.linkShut = nullptr;
        // (Every other array is in this one block.)
        std::free(arrays_);
        arrays_ = nullptr;
        arraysBytes_ = 0;
        cornerState_ = nullptr;
        actorStates_ = nullptr;
        actorBoxes_ = nullptr;
        renew(actors);
        ladders_ = nullptr;
        brushStates_ = nullptr;
        movers_ = nullptr;
        reach_ = nullptr;
        states_ = nullptr;
        renew(world);
        renew(logic);
        topText.clear();
        // (No camera's view, nor a train ridden in on, outlives its map: the
        // next one's start is its own.)
        cameraWas_ = -1;
        trainCarried_ = false;
        // (The lamp comes along as it is, as in the game: alight or out,
        // with what is left in it.)
    }

    HL_COLD_CODE bool Game::create()
    {
        // (What reserve() took for this level stays through the clearing.)
        std::uint8_t *const reserved = arrays_;
        const std::uint32_t reservedBytes = arraysBytes_;
        arrays_ = nullptr;
        destroy();
        arrays_ = reserved;
        arraysBytes_ = reservedBytes;
        // (Nothing of the changing lights has been worked out yet.)
        std::memset(styleValues_, 0xFF, sizeof(styleValues_));
        lightRunCount_ = lightRuns(level.view.lightPatches, level.view.lightPatchCount, lightRuns_, kLightRunsMost);
        stylesUsed_ = 0;
        for (int n = 0; n < lightRunCount_; ++n)
            stylesUsed_ |= lightRuns_[n].styles;
        // The chapter's name, half a second into the map (not from a save:
        // placeFromSave says so).
        startMessagesMs_ = 500;
        const LevelView &view = level.view;
        // (Every map says which chapter it is part of -- the converter saw
        // to it -- for whoever lists the saves.)
        for (std::uint32_t i = 0; i < view.messageCount; ++i)
        {
            if (!(view.messages[i].flags & kMessageChapter))
                continue;
            std::snprintf(chapter_, sizeof(chapter_), "%s", view.strings + view.messages[i].text);
            for (char &c : chapter_)
                c = c == '\n' || c == '\r' ? ' ' : c;
            break;
        }
        // (Said as a chapter begins, not again on each of its maps: every
        // map of They Hunger has the title. By what is said, not by the
        // name above: that title is not in its titles.txt, so names none.
        // A map begun again says what it said as it was come into.)
        if (titleMap_ != mapHash)
        {
            titleSaid_ = false;
            for (std::uint32_t i = 0; i < view.messageCount; ++i)
            {
                if ((view.messages[i].flags & (kMessageAtStart | kMessageLogo)) != kMessageAtStart)
                    continue;
                const std::uint32_t title = nameHash(view.strings + view.messages[i].text);
                titleSaid_ = title == title_;
                title_ = title;
                break;
            }
        }
        titleMap_ = mapHash;

        // Every array in one block, taken at the start of the map's load
        // (reserve), before the rest of the map broke the heap up: each one
        // apart, at the end of it, found no piece big enough on the tightest
        // maps (the actors' states, 264 bytes each).
        const ArrayPlan plan = planArrays(view);
        if (!reserve())
        {
            destroy();
            return false;
        }
        std::memset(arrays_, 0, plan.total);
        brushStates_ = reinterpret_cast<BrushState *>(arrays_ + plan.brushStates);
        movers_ = reinterpret_cast<MoverHull *>(arrays_ + plan.movers);
        reach_ = reinterpret_cast<MoverReach *>(arrays_ + plan.reach);
        states_ = reinterpret_cast<LogicState *>(arrays_ + plan.states);
        ladders_ = reinterpret_cast<LadderVolume *>(arrays_ + plan.ladders);
        cornerState_ = arrays_ + plan.corners;
        actorStates_ = reinterpret_cast<ActorState *>(arrays_ + plan.actorStates);
        actorBoxes_ = reinterpret_cast<SolidBox *>(arrays_ + plan.actorBoxes);
        linkShut_ = arrays_ + plan.linkShut;
        aiSlots_ = reinterpret_cast<std::int16_t *>(arrays_ + plan.aiSlots);
        aiHeld_ = arrays_ + plan.aiHeld;
        piecesOut_ = arrays_ + plan.thrown;
        piecesStale_ = true;
        const int ladderCount = plan.ladderCount;
        const int actorCount = plan.actorCount;
        for (std::uint32_t i = 0; i < view.brushCount; ++i)
        {
            const Model &model = view.models[view.brushes[i].model];
            new (&movers_[i]) MoverHull();
            movers_[i].standing =
                Hull{view.clipNodes, view.planes, view.planeTypes, model.clipStanding};
            movers_[i].crouched =
                Hull{view.clipNodes, view.planes, view.planeTypes, model.clipCrouched};
            // (Its collision may reach past its drawn box: a clip brush.)
            movers_[i].pad.value = view.brushes[i].pad;
        }

        world.standing =
            Hull{view.clipNodes, view.planes, view.planeTypes, view.models[0].clipStanding};
        world.crouched =
            Hull{view.clipNodes, view.planes, view.planeTypes, view.models[0].clipCrouched};
        world.large = Hull{view.clipNodes, view.planes, view.planeTypes, view.models[0].clipLarge};
        world.movers = movers_;
        world.brushes = view.brushes;
        world.models = view.models;
        world.largeBrushes = false;
        for (std::uint32_t b = 0; b < view.brushCount && !world.largeBrushes; ++b)
            world.largeBrushes = view.models[view.brushes[b].model].clipLarge >= 0;
        world.monsterClips = 0;
        for (std::uint32_t b = 0; b < view.brushCount; ++b)
            world.monsterClips += (view.brushes[b].flags & kBrushMonsterClip) ? 1 : 0;
        world.reach = reach_;
        world.moverOrder = reinterpret_cast<std::uint16_t *>(arrays_ + plan.moverOrder);
        world.moverSlot = reinterpret_cast<std::uint16_t *>(arrays_ + plan.moverSlot);
        world.groupReach = reinterpret_cast<MoverReach *>(arrays_ + plan.groupReach);
        world.moverCount = static_cast<int>(view.brushCount);
        world.nodes = view.nodes;
        world.leaves = view.leaves;
        world.headNode = view.models[0].headNode;
        world.vis = view.vis;
        world.visSize = view.visSize;
        world.visLeafCount = view.header->visLeafCount;
        world.ladders = ladders_;
        world.ladderCount = ladderCount;
        // (Which of them are not boxes: their models.)
        auto *ladderModels = reinterpret_cast<std::uint16_t *>(arrays_ + plan.ladderModels);
        detail::ladderModelsOf(view.logic, static_cast<int>(view.logicCount), static_cast<int>(view.modelCount), ladderModels);
        world.ladderModels = ladderModels;

        logic.records = view.logic;
        logic.strings.value = view.strings;
        logic.recordCount = static_cast<int>(view.logicCount);
        logic.aux = view.logicAux;
        logic.corners = view.corners;
        logic.brushes = view.brushes;
        logic.brushCount = static_cast<int>(view.brushCount);
        logic.models.value = view.models;
        logic.modelCount.value = static_cast<int>(view.modelCount);
        logic.states = states_;
        logic.brushStates = brushStates_;
        logic.movers = movers_;
        logic.boxPlanes = reinterpret_cast<Plane *>(arrays_ + plan.boxPlanes);
        logic.ladders = ladders_;
        logic.world = &world;
        logic.globals = &globals;
        // The models must be loaded by now (main loads them before this): an
        // actor is set up from its model's clips.
        actors.states = actorStates_;
        actors.count = actorCount;
        actors.models = modelCache.views();
        actors.modelCount = modelCache.count();
        gibModelsFind(actors, view.modelRefs, static_cast<int>(view.modelRefCount));
        breakGibsFind(breakGibs_, view.logic, static_cast<int>(view.logicCount), static_cast<int>(view.modelRefCount));
        actors.breakGibs = &breakGibs_;
        {
            // (In the order of the kinds: the bolt, the satchel, the player's
            // tripmine -- the held model's mine -- the snark, the rocket and
            // the hornet.)
            static const char *const kThrown[6] = {"crossbow_bolt", "w_satchel", "v_tripmine",
                                                   "w_squeak",      "rpgrocket", "hornet"};
            for (int k = 0; k < 6; ++k)
            {
                thrown_[k] = -1;
                for (std::uint32_t i = 0; i < view.modelRefCount; ++i)
                {
                    if (std::strcmp(view.modelRefs[i].name, kThrown[k]) == 0)
                        thrown_[k] = static_cast<std::int16_t>(i);
                }
            }
            // (... and the casings out of the guns: brass, a shotgun's.)
            static const char *const kShells[2] = {"shell", "shotgunshell"};
            // (... and the grenades: a hand grenade, the launcher's.)
            static const char *const kGrenades[2] = {"w_grenade", "grenade"};
            for (int k = 0; k < 2; ++k)
            {
                shell_[k] = grenade_[k] = -1;
                for (std::uint32_t i = 0; i < view.modelRefCount; ++i)
                {
                    if (std::strcmp(view.modelRefs[i].name, kShells[k]) == 0)
                        shell_[k] = static_cast<std::int16_t>(i);
                    if (std::strcmp(view.modelRefs[i].name, kGrenades[k]) == 0)
                        grenade_[k] = static_cast<std::int16_t>(i);
                }
            }
#if HLDS_WITH(HUNGER)
            // (... and They Hunger's TNT, thrown.)
            tnt_ = -1;
            for (std::uint32_t i = 0; i < view.modelRefCount; ++i)
            {
                if (std::strcmp(view.modelRefs[i].name, "w_tnt") == 0)
                    tnt_ = static_cast<std::int16_t>(i);
            }
#endif
#if HLDS_WITH(OPFOR)
            // (... and the M249's case and link.)
            static const char *const kSaw[2] = {"saw_shell", "saw_link"};
            for (int k = 0; k < 2; ++k)
            {
                shell_[2 + k] = -1;
                for (std::uint32_t i = 0; i < view.modelRefCount; ++i)
                {
                    if (std::strcmp(view.modelRefs[i].name, kSaw[k]) == 0)
                        shell_[2 + k] = static_cast<std::int16_t>(i);
                }
            }
            // (... and a penguin let go, and a mortar's shell.)
            penguin_ = mortarShell_ = -1;
            for (std::uint32_t i = 0; i < view.modelRefCount; ++i)
            {
                if (std::strcmp(view.modelRefs[i].name, "w_penguin") == 0)
                    penguin_ = static_cast<std::int16_t>(i);
                if (std::strcmp(view.modelRefs[i].name, "mortarshell") == 0)
                    mortarShell_ = static_cast<std::int16_t>(i);
            }
#endif
        }
        // (A DSi has the memory for twice as much lying about, and going on.)
        consoleLimits(actors, logic, isDSiMode());
        actors.boxes = actorBoxes_;
        world.boxes = actorBoxes_;
        world.boxCount = actorCount;
        logic.actors = &actors;
        logic.nameHashes = view.nameHashes;
        logic.sprites = view.sprites;
        logic.speech = view.speechCount != 0 ? view.speech : nullptr;
        logic.spriteCount = static_cast<int>(view.spriteCount);
        logic.nameCount = static_cast<int>(view.nameCount);
        logic.sounds = view.logicSoundCount != 0 ? view.logicSounds : nullptr;
        logic.heard = &heard;
        logic.level = &view;
        logic.modelSounds = view.modelSoundCount != 0 ? view.modelSounds : nullptr;
        logic.modelSoundCount = static_cast<int>(view.modelSoundCount);
        heard.count = 0;
        heard.dropped = 0;
        heard.commons = commonsOf(view.header->version);
        logic.cornerState = cornerState_;
        logic.cornerCount = static_cast<int>(view.cornerCount);
        logic.byName.value.first = reinterpret_cast<std::uint16_t *>(arrays_ + plan.nameFirst);
        logic.byName.value.next = reinterpret_cast<std::uint16_t *>(arrays_ + plan.nameNext);
        logic.byName.value.sources = reinterpret_cast<std::uint16_t *>(arrays_ + plan.sources);
#ifndef HLDS_CHILD
        logic.byName.value.walks = isDSiMode() ? reinterpret_cast<std::uint16_t *>(arrays_ + plan.walks) : nullptr;
#endif
        // Places every brush where the map starts it, for the renderer and
        // the collision alike.
        logicInit(logic);
        moverReachAll(world);
#if HLDS_WITH(OPFOR)
        actors.oldAllyGuns.value = view.header->version < 144;
#endif
        actorsInit(actors, view.actors, static_cast<int>(view.actorCount), view.nameHashes, world);
        consoleActors(logic, Global::hasRoom());
        actors.nodes = view.pathNodes;
        actors.links = view.pathLinks;
        actors.nodeCount = static_cast<int>(view.pathNodeCount);
        actors.linkCount = static_cast<int>(view.pathLinkCount);
        // (How each way between two nodes is just now: the logic keeps it.)
        actors.linkShut = linkShut_;
        actors.doorsWanted = 0;
        weapon_ = WeaponState();
        held = ActorState();
        inHand_ = -1;
        // (What the monsters think and hear: HlAi.hpp.)
        {
            // (And room for the minds of those who may come along.)
            const int thinkers = aiNeeded(actors) + spareMindsOf(view);
            std::free(aiMonsters_);
            aiMonsters_ = static_cast<AiMonster *>(std::malloc(sizeof(AiMonster) * (thinkers > 0 ? thinkers : 1)));
            if (aiMonsters_ != nullptr && aiSlots_ != nullptr && aiHeld_ != nullptr)
                aiAttach(actors, ai_, aiMonsters_, thinkers, aiSlots_, aiHeld_, actors.count);
            ai_.speechCount = static_cast<int>(view.speechCount);
            ai_.talkAt = static_cast<int>(view.talkAt);
            ai_.talkVoices = static_cast<int>(view.talkVoices);
            ai_.ownLines = static_cast<int>(view.ownLineCount);
        }
        // What the maps share is where the game says it is. (Not on a DS
        // sent the game: its maps begin afresh, and it has no room to spare.)
        if (fullGuest())
            globalsSettle(logic, view.entities, view.entityCount, globalEnts, mapHash);
        // (Their long thinking, outside the frame: game/Think.cpp.)
        hlrt::think.attach(logic);
        return true;
    }

    void Game::takeInHand()
    {
        static const char *const kModels[] = {nullptr,      "v_crowbar", "v_9mmhandgun", "v_shotgun",
                                              "v_grenade",  "v_9mmar",   "v_357",        "v_crossbow",
                                              "v_satchel",  "v_tripmine", "v_squeak",    "v_rpg",
                                              "v_gauss",    "v_egon",    "v_hgun",
#if HLDS_WITH(OPFOR)
                                              // Opposing Force's.
                                              "v_knife", "v_pipe_wrench", "v_bgrap", "v_desert_eagle", "v_saw",
                                              "v_displacer", "v_m40a1", "v_spore_launcher", "v_shock", "v_penguin",
#elif HLDS_WITH(HUNGER)
                                              // (No Opposing Force's here.)
                                              nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                              nullptr, nullptr,
#elif HLDS_WITH(DECAY)
                                              nullptr, nullptr, nullptr, nullptr, "v_slave", "v_displacer",
#endif
#if HLDS_WITH(HUNGER)
                                              // They Hunger's.
                                              "v_shovel", "v_tfc_spanner", "v_ap9", "v_taurus", "v_hkg36",
                                              "v_tfc_sniper", "v_tfc_medkit",
#endif
        };
        static const char *const kIdle[] = {nullptr, "idle1", "idle1", "sm_idle", "idle", "longidle", "idle1",
                                            "idle1", "idle1", "idle1", "idle1", "idle", "idle", "idle1", "idle1",
#if HLDS_WITH(OPFOR)
                                            "idle1", "idle1", "breathe", "idle1", "slowidle", "idle1", "slowidle",
                                            "idle",  "idle1", "idle1",
#elif HLDS_WITH(HUNGER)
                                            nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                            nullptr, nullptr,
#elif HLDS_WITH(DECAY)
                                            nullptr, nullptr, nullptr, nullptr, "idle1", "idle1",
#endif
#if HLDS_WITH(HUNGER)
                                            "idle1", "idle", "idle1", "idle1", "idle", "autoidle", "idle",
#endif
        };
        // (How each comes out: most say "draw"; the crossbow, the RPG and
        // the spore launcher "draw1", the MP5 "deploy", a snark, the
        // hornetgun, the barnacle and a penguin "up".)
        static const char *const kDraw[] = {nullptr, "draw", "draw", "draw", "draw", "deploy", "draw",
                                            "draw1", "draw", "draw", "up",   "draw1", "draw", "draw", "up",
#if HLDS_WITH(OPFOR)
                                            "draw",  "draw", "up",   "draw", "draw",  "draw", "draw", "draw1",
                                            "draw",  "up",
#elif HLDS_WITH(HUNGER)
                                            nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                            nullptr, nullptr,
#elif HLDS_WITH(DECAY)
                                            nullptr, nullptr, nullptr, nullptr, "idle1", "draw",
#endif
#if HLDS_WITH(HUNGER)
                                            "draw",  "draw", "draw", "draw2", "draw", "autodraw", "draw",
#endif
        };
        static_assert(sizeof(kIdle) / sizeof(kIdle[0]) == kWeaponRows && sizeof(kDraw) / sizeof(kDraw[0]) == kWeaponRows);
        static_assert(sizeof(kModels) / sizeof(kModels[0]) == kWeaponRows);
        const LevelView &view = level.view;
        const int weapon = player.state.inv.current;
        inHand_ = weapon;
        // (The satchel's hand is the radio while there are charges out.)
        radio_ = weapon == kWeaponSatchel && satchelsOut();
        held = ActorState();
        modelCache.wield(-1);
        if (weapon <= kWeaponNone || weapon >= kWeaponRows)
            return;
#if HLDS_WITH(HUNGER)
        const char *name = kModels[weapon];
        const char *idleClip = kIdle[weapon];
        const char *drawClip = kDraw[weapon];
        // (They Hunger's TNT and chaingun, in the hand grenade's and the
        // hornetgun's places.)
        if (weapon == kWeaponGrenade)
            name = "v_tnt";
        else if (weapon == kWeaponHornetgun)
        {
            name = "v_tfac";
            idleClip = "idle";
            drawClip = "draw";
        }
        if (name == nullptr)
            return;
#endif
        // By name: a map has the models of what can be held in it.
        for (std::uint32_t m = 0; m < view.modelRefCount; ++m)
        {
#if HLDS_WITH(HUNGER)
            if (std::strcmp(view.modelRefs[m].name, radio_ ? "v_satchel_radio" : name) != 0)
#else
            if (std::strcmp(view.modelRefs[m].name, radio_ ? "v_satchel_radio" : kModels[weapon]) != 0)
#endif
                continue;
            held.active = true;
            held.model = static_cast<std::uint16_t>(m);
            modelCache.wield(static_cast<int>(m)); // (its skin is put into video memory after the next blank)
            held.kind = static_cast<std::uint8_t>(ActorKind::Generic);
            held.light = 28;
            const ModelView *model = actorModel(actors, held);
            if (model == nullptr)
            {
                held.active = false;
                return;
            }
            if (model->header->clipCount != 0)
            {
#if HLDS_WITH(HUNGER)
                const int idle = model->findClip(nameHash(idleClip));
#else
                const int idle = model->findClip(nameHash(kIdle[weapon]));
#endif
                held.restClip = static_cast<std::int16_t>(idle < 0 ? 0 : idle);
            }
            actorRest(held);
#if HLDS_WITH(HUNGER)
            if (!actorPlay(actors, held, nameHash(drawClip), true))
#else
            if (!actorPlay(actors, held, nameHash(kDraw[weapon]), true))
#endif
                actorPlay(actors, held, nameHash("draw"), true);
            return;
        }
    }

    Arrival Game::makeArrival() const
    {
        const LevelView &view = level.view;
        Arrival arrival = hldata::makeArrival(logic, view.landmarks, view.landmarkCount,
                                              player.state, logic.pendingChange, view.modelRefs, leftWith_);
        arrival.yaw = camera.yaw;
        arrival.pitch = camera.pitch;
        trainCarried_ = arrival.train != 0 && trainDriven(logic) >= 0;
        if (fullGuest())
            carryLeave(logic, actors, view.entities, view.entityCount, view.landmarks, view.landmarkCount, globalEnts,
                       mapHash, arrival, leftWith_, carried_, minds_);
        return arrival;
    }

    bool Game::applyArrival(const Arrival &arrival)
    {
        const LevelView &view = level.view;
        came_ = arrival; // (for a save of this map: who came along is in it)
        std::int16_t at[kMaxVisitors];
        const bool landed = hldata::applyArrival(logic, view.landmarks, view.landmarkCount, view.nameHashes,
                                                 view.nameCount, player.state, arrival, view.modelRefs, &placed_, at);
        // What they thought, and what came along of what the maps share.
        if (fullGuest())
            carryArrive(logic, actors, view.entities, view.entityCount, view.landmarks, view.landmarkCount,
                        arrival.landmark, landed, at, globalEnts, mapHash, carried_, minds_);
        if (!landed)
            return false;
        camera.yaw = arrival.yaw;
        camera.pitch = arrival.pitch;
        if (trainCarried_)
            arrivalDriving(logic, arrival);
        trainCarried_ = false;
        return true;
    }

    void Game::resetProgress()
    {
        globals = Globals();
        globalEnts.clear();
        std::vector<GlobalCarried>().swap(carried_);
        minds_ = VisitorMinds();
        visited_.clear();
        playMs_ = 0;
        chapter_[0] = 0;
        title_ = titleMap_ = 0;
        came_ = Arrival();
        lamp = LampState();
    }

    void Game::rememberMap(std::uint32_t mapHash)
    {
        if (states_ == nullptr)
            return;
        SaveMapState *slot = nullptr;
        for (SaveMapState &map : visited_)
        {
            if (map.map == mapHash)
                slot = &map;
        }
        if (slot == nullptr)
        {
            visited_.emplace_back();
            slot = &visited_.back();
            slot->map = mapHash;
        }
        mapRemember(*slot, logic, actors);
        if (fullGuest())
            globalsNote(logic, level.view.entities, level.view.entityCount, globalEnts, mapHash);
    }

    void Game::settleVisited()
    {
        // Twice: the first copy may still be put in the small pieces left
        // between the old blocks; with those let go, the pieces join the
        // free heap around them, and the second copy goes low, where the
        // map left began.
        // (A copy as a save makes one: no more code than that.)
        for (int pass = 0; pass < 2; ++pass)
        {
            std::vector<SaveMapState> fresh;
            fresh = visited_;
            visited_.swap(fresh);
            if (fullGuest())
                carryTighten(globalEnts, carried_, minds_);
        }
    }

    void Game::restoreMap(std::uint32_t mapHash)
    {
        for (const SaveMapState &map : visited_)
        {
            if (map.map == mapHash)
                mapRestore(map, logic, actors);
        }
        piecesStale_ = true;
    }

    SaveData Game::snapshot(const std::string &map)
    {
        std::size_t middleAt = 0;
        std::uint32_t middleBytes = 0;
        SaveData save = snapshotParts(map, false, middleAt, middleBytes);
        return save;
    }

    SaveData Game::snapshotSplit(const std::string &map, std::size_t &middleAt, std::uint32_t &middleBytes)
    {
        return snapshotParts(map, true, middleAt, middleBytes);
    }

    bool Game::streamState(bool (*sink)(void *, const std::uint8_t *, std::size_t), void *context)
    {
        // (A kilobyte at a time, from here: nothing of it on the heap.)
        std::uint8_t piece[1024];
        hldata::detail::StreamOut out;
        out.sink = sink;
        out.context = context;
        out.buffer = piece;
        out.capacity = sizeof(piece);
        return streamMapState(out, logic, player.state, level.view.header->crc32) && out.flush();
    }

    HL_COLD_CODE SaveData Game::snapshotParts(const std::string &map, bool split, std::size_t &middleAt, std::uint32_t &middleBytes)
    {
        rememberMap(nameHash(map.c_str()));
        SaveData save;
        save.map = map;
        for (int a = 0; a < 3; ++a)
        {
            save.origin[a] = player.state.origin[a];
            save.velocity[a] = player.state.velocity[a];
        }
        save.yaw = camera.yaw;
        save.pitch = camera.pitch;
        save.ducked = player.state.ducked ? 1 : 0;
        save.health = player.state.health;
        const Inventory &inv = player.state.inv;
        save.weapons = inv.have;
        save.weapon = inv.current;
        save.clipGlock = inv.clipGlock;
        save.clipShotgun = inv.clipShotgun;
        save.ammo9mm = inv.ammo9mm;
        save.ammoBuck = inv.ammoBuck;
        save.armor = inv.armor;
        save.grenades = inv.grenades;
        save.clipMp5 = inv.clipMp5;
        save.clipPython = inv.clipPython;
        save.ammo357 = inv.ammo357;
        save.ammoAr = inv.ammoAr;
        save.arsenal = player.arsenal;
        save.lampOn = lamp.on ? 1 : 0;
        save.lampCharge = lamp.charge;
        for (int i = 0; i < globals.count; ++i)
        {
            save.globalHash.push_back(globals.hash[i]);
            save.globalState.push_back(globals.state[i]);
        }
        if (fullGuest())
            globalsToSave(globalEnts, save);
        for (int i = 0; i < logic.recordCount; ++i)
        {
            const LogicRecord &train = logic.records[i];
            if (train.kind != static_cast<std::uint8_t>(LogicKind::TrackTrain) ||
                train.extra[2] == 0 || train.brush == kNoBrush ||
                !detail::playerAboard(logic, player.state, train.brush))
                continue;
            save.train = train.extra[2];
            for (int a = 0; a < 3; ++a)
                save.trainPos[a] = brushStates_[train.brush].pos[a];
            save.trainYaw = brushStates_[train.brush].angles[kYaw];
            save.trainSpeed = states_[i].speed;
            // (Its second bit: the player has its controls.)
            save.trainSelfDriven = static_cast<std::uint8_t>((states_[i].running ? 1 : 0) |
                                                             ((states_[i].phase & detail::kTrainDriven) ? 2 : 0));
            break;
        }
        save.maps = visited_;

        // The whole of this map, as it is (HlSaveState.hpp); before it, how
        // the player came into it; after it, what is the console's own.
        hldata::appendArrival(save.state, came_);
        middleAt = save.state.size();
        if (split)
        {
            // (Made as it is written: streamState. Its length, from its
            // heading, as takeMapState would make it.)
            const hldata::detail::StateHeading heading =
                hldata::detail::stateHeading(logic, player.state, level.view.header->crc32);
            middleBytes = static_cast<std::uint32_t>(sizeof(heading) + heading.bytes);
        }
        else
        {
            const std::vector<std::uint8_t> state = takeMapState(logic, player.state, level.view.header->crc32);
            save.state.insert(save.state.end(), state.begin(), state.end());
            middleBytes = 0;
        }
        ConsoleKept kept{};
        kept.playMs = playMs_;
        kept.music = sound.musicTrack();
        kept.musicMs = sound.musicMs();
        std::memcpy(kept.chapter, chapter_, sizeof(kept.chapter));
        // (Under a heading of its own: another build's is passed over.)
        const ConsoleHeading console = consoleHeading(weapon_, player.view, kept);
        save.state.insert(save.state.end(), reinterpret_cast<const std::uint8_t *>(&console),
                          reinterpret_cast<const std::uint8_t *>(&console) + sizeof(console));
        hldata::appendState(save.state, weapon_);
        hldata::appendState(save.state, player.view);
        hldata::appendState(save.state, kept);
        // ... and what the monsters think (HlAiSave.hpp): a save without it
        // is read all the same.
        aiAppendState(save.state, actors);
        return save;
    }

    bool Game::arrivalOf(const SaveData &save, Arrival &out)
    {
        std::size_t at = 0;
        Arrival read;
        if (!hldata::readArrival(save.state.data(), save.state.size(), at, save.version, read) || !read.valid)
            return false;
        out = read;
        return true;
    }

    SaveHeading Game::heading(const std::string &map) const
    {
        SaveHeading h;
        std::snprintf(h.map, sizeof(h.map), "%s", map.c_str());
        std::snprintf(h.chapter, sizeof(h.chapter), "%s", chapter_);
        h.playSeconds = playSeconds();
        h.health = static_cast<std::uint8_t>(player.state.health < 0 ? 0 : (player.state.health > 255 ? 255 : player.state.health));
        return h;
    }

    HL_COLD_CODE bool Game::layState(const SaveData &save)
    {
        const std::uint8_t *bytes = save.state.data();
        const std::size_t size = save.state.size();
        std::size_t at = 0;
        Arrival came;
        if (!hldata::readArrival(bytes, size, at, save.version, came))
            return false;
        const std::size_t length = hldata::mapStateLength(bytes + at, size - at);
        // (All of it or none: the map's state, then the console's own, to
        // the last byte.) The console's: under a heading of its own from
        // version 9 -- another build's passed over, and the defaults kept --
        // and before that as it lay.
        WeaponState weapon;
        ViewState view;
        ConsoleKept kept;
        const ConsoleHeading want = consoleHeading(weapon, view, kept);
        ConsoleHeading have{};
        bool framed = save.version >= 9;
        if (framed && length != 0 && size - at >= length + sizeof(have))
            std::memcpy(&have, bytes + at + length, sizeof(have));
        const std::size_t own =
            framed ? sizeof(have) + have.bytes
                   : hldata::stateBytes(weapon) + hldata::stateBytes(view) + sizeof(ConsoleKept);
        // (What the monsters think may follow, in a block of its own: a save
        // written before, or by another build, has none, or one not read.)
        const std::size_t minds = length != 0 && size - at >= length + own
                                      ? size - at - length - own
                                      : 0;
        // (A block that is not this build's is left, and one of the map as
        // it was converted before: they think afresh.)
        bool sameMap = true;
        if (length == 0 || size - at < length + own ||
            (framed && std::memcmp(have.magic, kConsoleMagic, sizeof(have.magic)) != 0) ||
            !layMapState(bytes + at, length, logic, player.state, level.view.header->crc32, &sameMap))
            return false;
#if HLDS_WITH(DECAY)
        laidDigest = stateDigest();
#endif
        at += length;
        weapon_ = WeaponState();
        player.view = ViewState();
        if (!framed)
        {
            hldata::readState(bytes, size, at, weapon_);
            hldata::readState(bytes, size, at, player.view);
            std::memcpy(&kept, bytes + at, sizeof(kept));
            at += sizeof(kept);
        }
        else if (have.print == want.print && have.bytes == want.bytes)
        {
            at += sizeof(have);
            hldata::readState(bytes, size, at, weapon_);
            hldata::readState(bytes, size, at, player.view);
            hldata::readState(bytes, size, at, kept);
        }
        else
        {
            at += own;
        }
        weapon_.anim = nullptr;
        playMs_ = kept.playMs;
        std::memcpy(chapter_, kept.chapter, sizeof(chapter_));
        chapter_[sizeof(chapter_) - 1] = 0;
        if (minds != 0 && sameMap)
            hldata::aiLayState(bytes + at, minds, actors);
        came_ = came;
        afterLay();
        // The music that was playing, from where it was.
        sound.setMusic(kept.music, kept.musicMs);
        lastHealth_ = player.state.health;
        return true;
    }

#if HLDS_WITH(DECAY)
    std::uint32_t Game::stateDigest()
    {
        std::uint32_t crc = kCrcStart;
        const bool whole = streamState(
            [](void *context, const std::uint8_t *bytes, std::size_t size)
            {
                auto &so = *static_cast<std::uint32_t *>(context);
                so = crc32Update(so, bytes, size);
                return true;
            },
            &crc);
        return whole ? crc32Finish(crc) : 0;
    }

    void Game::takenUp()
    {
        weapon_ = WeaponState();
        weapon_.seed = 777u;
        player.view = ViewState();
        inHand_ = -1;
        lastHealth_ = player.state.health;
    }
#endif

    void Game::afterLay()
    {
        // What the map did as it began afresh is not what is to be heard
        // or shown now: what was going on when it was left is.
        heard.count = 0;
        logic.shownCount = 0;
        piecesStale_ = true; // (what was broken before is not thrown again)
        logic.saveRequested = false;
        logic.pendingChange = -1;
        logic.musicRequest = -1;
        logic.reloadMs = -1;
        logic.endSection = false;
#if HLDS_WITH(DECAY)
        logic.missionEndMs = -1;
#endif
#if HLDS_WITH(SHIFT) || HLDS_WITH(OPFOR)
        // (A save from before the hold was kept among the game's switches
        // has it in its trigger_playerfreezes.)
        if (globals.get(kGlobalPlayerFrozen) < 0)
        {
            for (int i = 0; i < logic.recordCount; ++i)
            {
                if (logic.records[i].kind == static_cast<std::uint8_t>(LogicKind::PlayerFreeze) && states_[i].running)
                    logicSetFrozen(logic, true);
            }
        }
#endif
        // The camera is not taken up again (it was shown as the state was
        // kept): one that held the player lets them go with it.
        if (logic.camera >= 0 && logic.camera < logic.recordCount && (logic.records[logic.camera].extra[0] & 4))
            logicSetFrozen(logic, false);
        logic.camera = -1;
        cameraWas_ = -1;
        startMessagesMs_ = -1;
        topText.clear();
        // (What was on its way somewhere goes on sounding as it goes.)
        for (int i = 0; i < logic.recordCount; ++i)
        {
            const MoveState move = states_[i].move;
            if (!states_[i].dead && (move == MoveState::GoingUp || move == MoveState::GoingDown))
                detail::recordSound(logic, i, false);
        }
        // The lights that change are worked out again, and the weapon in
        // hand taken up again; and what lies about kept to what this console
        // has room for (a state from the other kind of console brings its
        // own).
        std::memset(styleValues_, 0xFF, sizeof(styleValues_));
        inHand_ = -1;
        consoleLimits(actors, logic, isDSiMode());
        consoleActors(logic, Global::hasRoom());
        // (What the maps share: as the game says now, not as it was then.)
        if (fullGuest())
            globalsSettle(logic, level.view.entities, level.view.entityCount, globalEnts, mapHash);
    }

    std::uint32_t Game::storedBytes()
    {
        const std::uint32_t map =
            static_cast<std::uint32_t>(sizeof(detail::StateHeading)) +
            detail::stateHeading(logic, player.state, level.view.header->crc32).bytes;
        const std::uint32_t minds =
            actors.ai != nullptr
                ? static_cast<std::uint32_t>(sizeof(detail::AiStateHeading)) +
                      detail::aiStateHeading(*actors.ai, actors, aiStateCount(actors)).bytes
                : 0u;
        return map + minds;
    }

    bool Game::storeMap(detail::StreamOut &out)
    {
        // As it is left: not on its way out of itself, nor asking anything
        // of the console.
        logic.pendingChange = -1;
        logic.saveRequested = false;
        logic.reloadMs = -1;
        logic.endSection = false;
#if HLDS_WITH(DECAY)
        logic.missionEndMs = -1;
#endif
        logic.camera = -1;
        return streamMapState(out, logic, player.state, level.view.header->crc32) && aiStreamState(out, actors);
    }

    bool Game::layStored(detail::StreamIn &in, const std::int16_t *sentAway, std::uint8_t landed)
    {
        // (The player is the Arrival's, not who left: what the map kept of
        // them goes nowhere.)
        PlayerState left = player.state;
        storedMinds = false;
        bool sameMap = true;
        if (!layMapStateStream(in, logic, left, level.view.header->crc32, &sameMap))
            return false;
        storedMinds = sameMap && aiLayStream(in, actors);
        // Those who went along, and came into the map after: not here.
        runSendAway(actors, sentAway, landed);
        afterLay();
        return true;
    }

    void Game::adoptProgress(const SaveData &save)
    {
        // (Nothing of the game played before: the save's own time, company,
        // chapter and lamp are laid over these when it has them.)
        resetProgress();
        for (std::size_t i = 0; i < save.globalHash.size(); ++i)
            globals.set(save.globalHash[i], save.globalState[i] > kGlobalDead && save.globalHash[i] != kGlobalPlayerGravity &&
                                                    save.globalHash[i] != kGlobalSkill
                                                ? kGlobalOff
                                                : save.globalState[i]);
        visited_ = save.maps;
        if (fullGuest())
            globalsFromSave(save, globalEnts);
    }

    void Game::placeFromSave(const SaveData &save)
    {
        startMessagesMs_ = -1;
        for (int a = 0; a < 3; ++a)
        {
            player.state.origin[a] = save.origin[a];
            player.state.velocity[a] = save.velocity[a];
        }
        player.state.ducked = save.ducked != 0;
        player.state.viewHeight = player.state.ducked ? kDuckViewHeight : kViewHeight;
        player.state.health = save.health > 0 && save.health <= 100 ? save.health : 100;
        // What a file says they carry is kept within what can be carried.
        auto within = [](int value, int most)
        { return static_cast<std::int16_t>(value < 0 ? 0 : (value > most ? most : value)); };
        Inventory &inv = player.state.inv;
        inv.have = save.weapons & ((1u << kWeaponFirstMore) - 1u); // (bit 0 is the suit)
        inv.current = save.weapon < kWeaponCount ? save.weapon : kWeaponNone;
        // The later weapons (none, from a save made before they were).
        player.arsenal = save.arsenal;
        player.arsenal.have &= kArsenalKept; // (the weapons there are, and the RPG's state)
#if HLDS_WITH(HUNGER)
        // (Its suits all have no HEV in them: a save made after a build that
        // forgot so at a weapon strip is put right.)
        if (inv.have & kHaveSuit)
            player.arsenal.have |= kArsenalNoHev;
#endif
        player.arsenal.boltsClip = within(save.arsenal.boltsClip, 5);
        player.arsenal.bolts = within(save.arsenal.bolts, 50);
        player.arsenal.satchels = within(save.arsenal.satchels, 5);
        player.arsenal.tripmines = within(save.arsenal.tripmines, 5);
        player.arsenal.snarks = within(save.arsenal.snarks, 15);
        player.arsenal.rockets = within(save.arsenal.rockets, 5);
        player.arsenal.uranium = within(save.arsenal.uranium, 100);
        player.arsenal.hornets = within(save.arsenal.hornets, 8);
        // ... and Opposing Force's (none, from a save made before them).
        player.arsenal.haveOf &= kArsenalOfKept;
        for (int i = 0; i < kOfAmmoCount; ++i)
#if HLDS_WITH(HUNGER)
            player.arsenal.of[i] = within(save.arsenal.of[i], kArsenalThMost[i]);
#else
            player.arsenal.of[i] = within(save.arsenal.of[i], kArsenalOfMost[i]);
#endif
        player.state.arsenal = &player.arsenal;
        player.state.cheats = &cheats;
        inv.clipGlock = within(save.clipGlock, 17);
        inv.clipShotgun = within(save.clipShotgun, 8);
        inv.ammo9mm = within(save.ammo9mm, 250);
        inv.ammoBuck = within(save.ammoBuck, 125);
        inv.armor = within(save.armor, 100);
        inv.grenades = within(save.grenades, 10);
        inv.clipMp5 = within(save.clipMp5, 50);
        inv.clipPython = within(save.clipPython, 6);
        inv.ammo357 = within(save.ammo357, 36);
        inv.ammoAr = within(save.ammoAr, 10);
        lamp.on = save.lampOn != 0;
        lamp.charge = save.lampCharge < 0 ? 0 : (save.lampCharge > kLampFull ? kLampFull : save.lampCharge);
        if (inv.grenades == 0)
            inv.have &= static_cast<std::uint8_t>(~(1u << kWeaponGrenade));
        camera.yaw = save.yaw;
        camera.pitch = save.pitch;
        camera.clampPitch();
        for (int i = 0; i < logic.recordCount && save.train != 0; ++i)
        {
            const LogicRecord &train = logic.records[i];
            if (train.kind != static_cast<std::uint8_t>(LogicKind::TrackTrain) ||
                train.extra[2] != save.train || train.brush == kNoBrush)
                continue;
            logicPlaceBrush(logic, train.brush, save.trainPos, save.trainYaw);
            states_[i].speed = save.trainSpeed;
            states_[i].running = (save.trainSelfDriven & 1) != 0;
            if (save.trainSelfDriven & 2)
                states_[i].phase |= detail::kTrainDriven;
            const std::uint16_t node =
                detail::trackNearest(logic, save.trainPos, static_cast<fx>(train.extra[1]));
            if (node != kNoCorner)
                states_[i].bits = node;
            player.state.onGround = true;
            player.state.groundMover = static_cast<std::int16_t>(train.brush);
            break;
        }
    }

#if HLDS_WATCHES
    HL_SMALL void Game::watchView(NetWatchInput ask, int ms)
    {
        NetMatch &match = netGame.match();
        if (!watchOn_)
        {
            watchOn_ = true;
            fx at[3];
            for (int i = 0; i < 3; ++i)
                at[i] = static_cast<fx>(match.mine.pos[i]) * 1024; // (the frame's are quarters of a unit)
            watch_.begin(at, camera.yaw);
            weapon_ = WeaponState();
            player.view = ViewState();
            lamp = LampState();
            logicSetFrozen(logic, false);
        }
        // (Turned as a player turns: Player::frame has done it.)
        watch_.yaw = camera.yaw;
        watch_.pitch = camera.pitch;
        watch_.step(match, logic, ask, ms);
        match.watchMode = watch_.shown();
        match.watched = match.watchMode == NetWatchMode::Free ? -1 : watch_.who;
        for (int i = 0; i < 3; ++i)
            camera.pos[i] = watch_.pos[i];
        camera.yaw = watch_.yaw;
        camera.pitch = static_cast<std::int16_t>(watch_.pitch);
        camera.kickPitch = camera.kickYaw = camera.roll = 0;
        camera.update();
    }
#endif

#ifdef HLDS_COOP_BENCH
    // (A development aid: build.py.)
    static void coopBench(LogicWorld &w, PlayerState &player, int first, int ms)
    {
        static struct
        {
            PlayerState partner;
            CoopMinds minds;
            CoopSender sender;
            const void *map;
            std::uint32_t monsters, writing, worstMonsters, worstWriting, bytes, most;
            int frames;
            bool two;
        } b;
        if (b.map != w.records)
        {
            b.map = w.records;
            b.frames = 0;
            b.two = false;
            b.monsters = b.writing = b.worstMonsters = b.worstWriting = b.bytes = b.most = 0;
        }
        player.health = player.health > 0 ? 100 : player.health;
        if (b.two)
        {
            // Beside the player, on whichever side there is room.
            b.partner.health = 100;
            b.partner.onGround = true;
            b.partner.ducked = player.ducked;
            b.partner.facingXY[0] = player.facingXY[0];
            b.partner.facingXY[1] = player.facingXY[1];
            for (int side = 1; side >= -1; side -= 2)
            {
                const fx at[3] = {player.origin[0] + player.facingXY[1] * 48 * side, player.origin[1] - player.facingXY[0] * 48 * side,
                                  player.origin[2]};
                if (side < 0 || positionFree(*w.world, player.ducked, at))
                {
                    for (int k = 0; k < 3; ++k)
                        b.partner.origin[k] = at[k];
                    break;
                }
            }
        }
        // Whoever the map would send in, sent in: the worst there can be.
        static int maker;
        if (b.frames % 45 == 10)
        {
            for (int tried = 0; tried < w.recordCount; ++tried)
            {
                maker = maker + 1 < w.recordCount ? maker + 1 : 0;
                if (w.records[maker].kind != static_cast<std::uint8_t>(LogicKind::Maker) || w.states[maker].dead)
                    continue;
                logicUse(w, player, maker, -1, kUseToggle);
                break;
            }
        }
        std::uint32_t from = DebugLog::Perf::now();
        monstersTick(w, player, ms);
        const std::uint32_t monsters = DebugLog::Perf::now() - from;
        b.monsters += monsters;
        b.worstMonsters = monsters > b.worstMonsters ? monsters : b.worstMonsters;
        if (b.two)
        {
            static std::uint8_t frame[480];
            from = DebugLog::Perf::now();
            if (w.heard != nullptr)
                coopHearHost(b.sender, *w.heard, b.partner);
            coopSeeHost(b.sender, *w.actors, b.partner);
            const int size = coopHostWrite(b.sender, w, ms, frame, sizeof(frame));
            coopHeard(b.sender, static_cast<std::uint16_t>(b.sender.frame - 1), ~0u);
            const std::uint32_t writing = DebugLog::Perf::now() - from;
            b.writing += writing;
            b.worstWriting = writing > b.worstWriting ? writing : b.worstWriting;
            b.bytes += static_cast<std::uint32_t>(size);
            b.most = static_cast<std::uint32_t>(size) > b.most ? static_cast<std::uint32_t>(size) : b.most;
        }
        if (++b.frames < 256)
            return;
        int fighting = 0;
        for (int i = 0; i < w.actors->count; ++i)
        {
            const AiMonster *m = aiFind(*w.actors, i);
            fighting += m != nullptr && w.actors->states[i].active && w.actors->states[i].ai < kAiDying && m->state == kStateCombat;
        }
        const auto micros = [](std::uint32_t ticks) { return static_cast<unsigned>((static_cast<std::uint64_t>(ticks) * 1000000u) / 33513982u); };
        if (std::FILE *log = std::fopen("sd:/_nds/hl_nds/data/coop.txt", "a"))
        {
            std::fprintf(log, "%d players: monsters %u us a frame (worst %u), partner's frame %u us (worst %u), %u bytes (most %u); %d fight\n",
                         b.two ? 2 : 1, micros(b.monsters / 256), micros(b.worstMonsters), micros(b.writing / 256), micros(b.worstWriting),
                         static_cast<unsigned>(b.bytes / 256), static_cast<unsigned>(b.most), fighting);
            std::fclose(log);
        }
        b.frames = 0;
        b.monsters = b.writing = b.worstMonsters = b.worstWriting = b.bytes = b.most = 0;
        b.two = !b.two;
        if (b.two)
        {
            b.partner = player;
            coopBegin(w, b.minds, player, b.partner, first, -1);
            coopSenderBegin(b.sender, w);
        }
        else
        {
            for (int i = 0; i < w.actors->count; ++i)
                coopMind(*w.actors, i, 0);
            w.actors->ai->coop = nullptr;
            for (int p = 0; p < kCoopPlayers; ++p)
            {
                w.actors->states[first + p].active = false;
                actorPlaceBox(*w.actors, first + p);
            }
        }
    }
#endif

    void Game::cameraView()
    {
        const int index = logic.camera;
        if (index < 0)
        {
            if (cameraWas_ >= 0)
            {
                camera.yaw = ownYaw_;
                camera.pitch = ownPitch_;
                cameraWas_ = -1;
                camera.update();
            }
            return;
        }
        if (cameraWas_ < 0)
        {
            ownYaw_ = camera.yaw;
            ownPitch_ = camera.pitch;
        }
        cameraWas_ = index;
        const LogicRecord &record = logic.records[index];
        const LogicState &state = logic.states[index];
        for (int a = 0; a < 3; ++a)
            camera.pos[a] = state.base[a];
        // At the player's eye, or at what it names (wherever that has got
        // to); with neither, straight on as the map turned it.
        fx at[3];
        const bool aimed = cameraLookAt(logic, record, player.state, at);
        if (record.extra[2] & 1)
        {
            // (Turned as the game's turns, by the logic: cameraTurn.)
            camera.yaw = static_cast<std::uint16_t>(static_cast<std::uint32_t>(state.travel[0]) >> 16);
            camera.pitch = static_cast<std::int16_t>(state.travel[1] >> 16);
        }
        else if (aimed)
        {
            const fx d[3] = {at[0] - camera.pos[0], at[1] - camera.pos[1], 0};
            camera.yaw = fxAtan2Turns(d[1], d[0]);
            camera.pitch = static_cast<std::int16_t>(fxAtan2Turns(at[2] - camera.pos[2], fxLength(d)));
        }
        else
        {
            camera.yaw = static_cast<std::uint16_t>(record.extra[1]);
            camera.pitch = 0;
        }
        camera.kickPitch = camera.kickYaw = camera.roll = 0;
        camera.update();
    }

    void Game::frame(int vblanks)
    {
        // Time slowed or hurried (host_timescale): the sixtieths run are the
        // scaled ones, a part left over carried to the next frame. A frame
        // with none to run still turns the view.
        if (cheats.timescale != 256 && (!netGame.playing() || netGame.solo()))
        {
            const int total = vblanks * cheats.timescale + slowCarry_;
            slowCarry_ = total & 255;
            vblanks = total >> 8;
            if (vblanks < 1)
            {
                player.turn();
                camera.update();
                return;
            }
        }
        else
        {
            slowCarry_ = 0;
        }
        if (vblanks < 1)
            vblanks = 1;
        if (vblanks > kMaxVblanks)
            vblanks = kMaxVblanks;
        // The frame in milliseconds, for everything that counts them: what
        // is left of a millisecond carried to the next frame, so the game
        // keeps the same time as the player's movement (HlFrameClock.hpp).
        const int ms = clock_.ms(vblanks);
        playMs_ += static_cast<std::uint64_t>(ms);
#ifdef HLDS_PROFILE
        // (The logic's parts, timed as the monsters' thinking is: added to
        // the profiler's sections once the frame's logic is done, below.)
        hldata::partClock = DebugLog::Perf::now;
#endif
        // Held where they stand (the game's FL_FROZEN: a camera that takes
        // the controls, a trigger_playerfreeze): the game runs none of the
        // player's commands, so nothing they do is taken -- and they are not
        // moved (Player::frame), their weapon's times stand still and their
        // feet are not heard. They look round all the same: the game's view
        // is the player's own, not the server's. (As the frame begins: the
        // game's command comes before the entities' thinks.)
#if HLDS_WATCHES
        // (Watching a match, they are nowhere in it: held there, and what is
        // pressed is for the view -- watchView.)
        const bool watching = netGame.steppedOut();
        NetWatchInput ask;
        if (watching)
        {
            ask.forward = input.moveForward * 4096;
            ask.side = input.moveSide * 4096;
            ask.up = input.watchUp * 4096;
            ask.pick = input.watchPick;
            ask.step = input.watchStep;
            ask.mode = input.watchView;
        }
        const bool frozen = watching || logicFrozen(logic);
#else
        const bool frozen = logicFrozen(logic);
#endif
#if HLDS_DEV && HLDS_WITH(DECAY)
        for (int n = 0; n < 2; ++n)
        {
            if (debugHold[n] > 0)
            {
                (n == 0 ? input.attack : input.second) = true;
                debugHold[n] -= ms;
            }
        }
#endif
        player.held = frozen;
        if (frozen)
        {
            input.moveForward = input.moveSide = 0;
            input.jump = input.duck = input.usePressed = input.useHeld = input.attack = input.second = false;
            input.reloadPressed = input.lampPressed = input.sprayPressed = false;
            input.weaponPick = input.weaponStep = input.weaponChoose = 0;
        }
#if HLDS_WITH(OPFOR)
        // (Or by a gonome's bite.)
        if (ai_.playerHeld)
        {
            input.moveForward = input.moveSide = 0;
            ai_.playerHeld = false;
        }
#endif
        std::uint32_t netDid = 0; // what the weapon did this frame, for a game between consoles
        int pulled = -1;          // a box pulled with USE held: after the move (below)
        // (A development aid: debug_start.txt's sixth number, the seconds
        // after which the player dies, once -- for seeing what dying goes
        // back to.)
        if (player.debugDieMs > 0 && (player.debugDieMs -= ms) <= 0)
        {
            player.debugDieMs = -1;
            logicHurt(player.state, 1000);
        }

        if (!player.noclip)
        {
            const DebugLog::Perf::Scope scope(DebugLog::Section::Logic);
            // (A box isn't pushed by someone holding USE, who is pulling it.
            // Not in a match: a guest's USE isn't sent as it is held.)
            // (Decay's is: LogicWorld::heldOn.)
            logic.useHeld.value = input.useHeld && (!netGame.playing() || activeGame == kGameDecay);
#if HLDS_WITH(DECAY)
            logic.coop.value.heldOn = -1;
#endif
            // (What the player stands in is theirs before a trigger moves
            // them: monstersTick's itemsTouch says why.)
            itemsTouch(logic, player.state);
            logicTick(logic, player.state, ms);
            // What the player rides has turned: so has their view.
            camera.yaw = static_cast<std::uint16_t>(camera.yaw + logic.viewTurn);
            logic.viewTurn = 0;
            if (logic.faceSet)
            {
                camera.yaw = logic.faceYaw;
                camera.pitch = 0;
                logic.faceSet = false;
            }

            if (input.usePressed)
            {
                // From the eyes, along the view as it was drawn last frame.
                const fx eye[3] = {player.state.origin[0], player.state.origin[1],
                                   player.state.origin[2] + player.state.viewHeight};
                // (At a train's controls or a gun's, USE takes them, or lets
                // go: a train's first, as the game's PlayerUse has it.)
                const int target = trainUse(logic, player.state) || tankUse(logic, player.state, camera.forward)
                                       ? -2
                                       : logicFindUsable(logic, eye, camera.forward);
                // (The game's PlayerUse says so: something used, its
                // wpn_select; nothing there to use, wpn_denyselect -- each
                // at four tenths.)
                constexpr int kUseVolume = 51;
                const bool box = target >= 0 && logic.records[target].kind == static_cast<std::uint8_t>(LogicKind::Pushable);
                if (target == -2)
                {
                }
                else if (target >= 0 && !box)
                {
#if HLDS_WITH(OPFOR)
                    // (What a mortar it fires does is this player's: HlOpforMortar.hpp.)
                    logic.mortarMatch.value.usedHere = static_cast<std::int16_t>(target);
                    logic.mortarMatch.value.usedHereMs = 0;
#endif
                    logicUse(logic, player.state, target, -1, kUseSet);
#if HLDS_WITH(DECAY)
                    // (A wheel is held, and said as it is.)
                    if (logic.records[target].kind == static_cast<std::uint8_t>(LogicKind::MomentaryButton))
                        logic.coop.value.heldOn = static_cast<std::int16_t>(target);
                    else
#endif
                    netGame.used(target); // (a game between consoles: they are told)
                    sound.ui(kUiSoundWeapon, kUseVolume);
                }
                else if (personUse(logic, player.state, eye, camera.forward)) // (a scientist or a guard: follow, or stay)
                    sound.ui(kUiSoundWeapon, kUseVolume);
                else if (box)
                {
                    sound.ui(kUiSoundWeapon, kUseVolume);
                    // (Pulled from the first frame of the press: the game's
                    // PlayerUse uses a continuous-use object while held.)
                    if (logic.useHeld.value)
                        pulled = target;
                }
                else
                    sound.ui(kUiSoundDeny, kUseVolume);
            }
            else if (input.useHeld && player.state.health > 0)
            {
                // Held: what goes on being used while it is (FCAP_CONTINUOUS_USE:
                // a wall charger) is used again, each frame -- whatever is
                // in view now, as the game's PlayerUse looks again.
                const fx eye[3] = {player.state.origin[0], player.state.origin[1],
                                   player.state.origin[2] + player.state.viewHeight};
                const int target = logicFindUsable(logic, eye, camera.forward);
                // (And a wheel, turned while it is held -- only where USE
                // is known to be held: not in a match.)
                const bool wheel = target >= 0 && logic.useHeld.value &&
                                   logic.records[target].kind == static_cast<std::uint8_t>(LogicKind::MomentaryButton);
                if (target >= 0 && (logicContinuousUse(logic.records[target]) || wheel))
                {
                    logicUse(logic, player.state, target, -1, kUseSet);
#if HLDS_WITH(DECAY)
                    if (wheel)
                        logic.coop.value.heldOn = static_cast<std::int16_t>(target);
#endif
                }
                else if (target >= 0 && logic.useHeld.value && logic.records[target].kind == static_cast<std::uint8_t>(LogicKind::Pushable))
                    pulled = target;
                else if (target < 0)
                    personHeld(logic, player.state, eye, camera.forward); // (a medic, healing while it is held)
            }
        }
        // What fights, what lies about, and what is in hand.

        // The lights that change: when any is not as strong as it was (a
        // switch, or a tenth of a second of a flicker), the colours of the
        // vertices they reach are worked out again, in the level's own
        // stream -- which is what is drawn from.
        if (stylesUsed_ != 0)
        {
            const std::uint64_t changed = lightStyleValues(Global::vblanks() / 6, logic.stylesOff, styleValues_,
                                                           logic.stylePattern.value.data(), stylesUsed_);
            // (Only what the ones that changed reach; and on a DSi, only as
            // it is drawn.)
            bool all = changed != 0;
#ifndef HLDS_CHILD
            if (all && worldDraw.lightsChanged(changed, styleValues_))
                all = false;
#endif
            for (int n = 0; all && n < lightRunCount_; ++n)
            {
                if ((lightRuns_[n].styles & changed) != 0)
                    lightPatchApply(level.view.lightPatches + lightRuns_[n].first, lightRuns_[n].count, styleValues_,
                                    const_cast<std::uint32_t *>(level.view.gxStream));
            }
        }

        // What the map writes on the screen: as it is come into, and when
        // something in it says.
        {
            const LevelView &view = level.view;
            if (startMessagesMs_ >= 0 && (startMessagesMs_ -= ms) < 0)
            {
                for (std::uint32_t i = 0; i < view.messageCount; ++i)
                {
                    if ((view.messages[i].flags & kMessageAtStart) &&
                        (!titleSaid_ || (view.messages[i].flags & kMessageLogo)))
                        topText.show(view.messages[i], view.strings + view.messages[i].text);
                }
            }
            for (int n = 0; n < logic.shownCount; ++n)
            {
#if HLDS_WITH(DECAY)
                // (On the partner's screen too: the host tells them.)
                if (LogicWorld::Coop &coop = logic.coop.value; coop.partner != nullptr && coop.shownCount < 4)
                    coop.shown[coop.shownCount++] = logic.shown[n];
#endif
                if (logic.shown[n] < view.messageCount)
                    topText.show(view.messages[logic.shown[n]], view.strings + view.messages[logic.shown[n]].text);
            }
            logic.shownCount = 0;
            topText.tick(ms);
        }

        // The lamp: its switch and its battery. (What it lights is the
        // renderer's business: HudDraw::drawLamp, ModelDraw.)
        {
            // (A match whose rules have no lamp: never lit.)
            const bool suit = (player.state.inv.have & kHaveSuit) != 0 && !logic.lampBanned.value;
            if (logic.lampBanned.value)
                lamp.on = false;
            // (A match's SPRAY: the game's impulse 201.)
            if (input.sprayPressed)
                netGame.spray();
            if (input.lampPressed && player.state.health > 0 && lampToggle(lamp, suit))
            {
                sound.ui(kUiSoundLamp, 127);
                // (A build that measures says how the textures stood at each
                // switch of the lamp: the lamp has been seen to leave places
                // flat on a console.)
                textureStream.report(lamp.on ? "lamp on" : "lamp off");
            }
            if (lampTick(lamp, ms, &lampRest))
                sound.ui(kUiSoundLamp, 127);
            lampLit = false;
            // (Opposing Force's lamp is night vision: no beam to aim, but the
            // view lit and washed green -- HudDraw, WorldDraw, ModelDraw.)
            const bool nightVision = lamp.on && activeGame == kGameOpFor;
            hudDraw.setNightVision(nightVision);
            if (lamp.on && !player.noclip && !nightVision)
            {
                // Where it shines: on what the middle of the view meets --
                // and with nothing within its reach, on nothing.
                const fx eye[3] = {player.state.origin[0], player.state.origin[1],
                                   player.state.origin[2] + player.state.viewHeight};
                const LampAim aim = lampAimAll(world, actors, eye, camera.forward);
                if (aim.hit)
                {
                    for (int a = 0; a < 3; ++a)
                        lampAt[a] = aim.at[a];
                    lampDistance = aim.distance;
                    lampLit = aim.distance < kLampReach;
                }
            }
            bottomScreen.setLamp(suit, lamp.on, lampPercent(lamp));
            hudDraw.setLamp(lamp.on, lampPercent(lamp), suit);
            hudDraw.setHurt(player.view.flash, player.view.pain);
        }
        // At a train's controls: a press of forward or back is its speed, and
        // the player's feet stay where they are. Stepping aside or jumping
        // lets go (trainControl).
        {
            const int forward = player.noclip ? 0 : input.moveForward;
            const int step = forward != 0 && forward != trainForward_ ? forward : 0;
            trainForward_ = forward;
            if (trainDriven(logic) >= 0)
            {
                trainControl(logic, player.state, step, input.moveSide != 0, input.jump);
                if (trainDriven(logic) >= 0)
                {
                    input.moveForward = 0;
                    player.state.velocity[0] = player.state.velocity[1] = 0;
                }
            }
        }
        player.frame(vblanks);
        // The box being pulled takes the speed of this frame's move, as the
        // game's PlayerUse does after the move: it then goes before the next.
        if (pulled >= 0)
        {
#if HLDS_WITH(DECAY)
            logic.coop.value.heldOn = static_cast<std::int16_t>(pulled); // (the partner's: the host pulls it)
            if (!logic.coop.value.guest)
#endif
            logicPull(logic, player.state, pulled, ms);
        }
        // The weapon in hand, after the move, as the game's are (its
        // PostThink): a round is fired from where the player now is, and what
        // a weapon does to the player (the gauss's kick) moves them next.
        if (!player.noclip)
        {
            const DebugLog::Perf::Scope scope(DebugLog::Section::Logic);
            const DebugLog::Perf::Scope weapons(DebugLog::Section::Weapons);
            const fx eye[3] = {player.state.origin[0], player.state.origin[1],
                               player.state.origin[2] + player.state.viewHeight};
            const bool alive = player.state.health > 0;
            // The crossbow's sight (and the sniper rifle's): the picture
            // narrows while it is up.
            {
#if HLDS_WITH(OPFOR)
                const bool zoom = player.arsenal.zoomed != 0 && (player.state.inv.current == kWeaponCrossbow ||
                                                                 player.state.inv.current == kWeaponSniper);
#elif HLDS_WITH(HUNGER)
                const bool zoom = player.arsenal.zoomed != 0 && (player.state.inv.current == kWeaponCrossbow ||
                                                                 player.state.inv.current == kWeaponHkg36 ||
                                                                 player.state.inv.current == kWeaponEinar1);
#else
                const bool zoom = player.arsenal.zoomed != 0 && player.state.inv.current == kWeaponCrossbow;
#endif
                if (zoom != camera.zoomed)
                {
                    camera.zoomed = zoom;
                    camera.refreshProjection();
                }
            }
            // (A slot touched -- the next of its kind of weapon -- or a step
            // to the weapon before or after.)
            // (A weapon taken from a slot's list on the touch screen is that
            // weapon: HlWeaponList.hpp.)
            const int pick = input.weaponChoose != 0 ? input.weaponChoose
                             : input.weaponPick != 0 ? weaponOfCategory(player.state, input.weaponPick)
                                                   : weaponStepped(player.state, input.weaponStep);
            // At a gun's controls: the fire button is the gun's, and what is
            // in hand is put away (the game's holstered weapon).
            const bool manning = tankManned(logic) >= 0;
            // (In a match, the host's to say.)
            logic.noAutoaim.value = logic.matchAutoaim.value >= 0 ? logic.matchAutoaim.value == 0 : !autoaim;
            if (manning)
                tankControl(logic, player.state, camera.yaw, camera.pitch, alive && input.attack, ms);
            {
                fx lockForward[3], lockRight[3], lockUp[3];
                viewBasis(camera.yaw, static_cast<std::uint16_t>(camera.pitch), lockForward, lockRight, lockUp);
#ifndef HLDS_CHILD
                // Lock-On turns the view, and the shot of this frame with it.
                lockTick(logic, player.state, lock_, lockOn && !manning && !frozen && logic.camera < 0, input.lockHeld, eye,
                         lockForward, lockRight, lockUp, camera.yaw, camera.pitch, ms);
                lockBox.on = lock_.target >= 0;
                if (lockBox.on)
                    targetBox(actors.states[lock_.target], lockBox.mins, lockBox.maxs);
#endif
                // What USE would take: looked for eight times a second, and
                // where it is each frame. (Every record is gone over.)
                markMs_ -= ms;
                if (!useMarks || frozen || logic.camera >= 0)
                {
                    mark_ = UseMark();
                    markMs_ = 0;
                }
                else if (markMs_ <= 0)
                {
                    mark_ = useMark(logic, player.state, lockForward);
                    markMs_ = 125;
                }
                useBox.on = mark_.any() && useMarkBox(logic, mark_, useBox.mins, useBox.maxs);
            }
            // Aimed where the player looks: the view without what the picture
            // alone adds (a kick, the lean). The game's kick is its client's,
            // and its rounds go straight on.
            hldata::fx aimForward[3], aimRight[3], aimUp[3];
            viewBasis(camera.yaw, static_cast<std::uint16_t>(camera.pitch), aimForward, aimRight, aimUp);
            const std::uint32_t did = netDid = weaponsTick(logic, player.state, weapon_, eye, aimForward,
                                                  aimRight, aimUp, alive && input.attack && !manning,
                                                  false, frozen ? 0 : ms, alive && input.second && !manning, alive && !manning ? pick : 0,
                                                  alive && input.reloadPressed && !manning, ++shotSeed_);
            // What has broken: its pieces, the game's model of them, thrown
            // from where it was -- along the blow that broke it, at 200, for
            // one that flies that way.
            auto throwPieces = [&](int index)
            {
                const LevelView &view = level.view;
                piecesOut_[index >> 3] = static_cast<std::uint8_t>(piecesOut_[index >> 3] | (1u << (index & 7)));
                const LogicRecord &record = view.logic[index];
                if (record.brush == kNoBrush || record.brush >= view.brushCount)
                    return;
                const Brush &brush = view.brushes[record.brush];
                const fx *pos = brushStates_[record.brush].pos;
                fx mins[3], maxs[3];
                for (int a = 0; a < 3; ++a)
                {
                    mins[a] = fxFromInt(brush.mins[a]) + pos[a] - brush.origin[a];
                    maxs[a] = fxFromInt(brush.maxs[a]) + pos[a] - brush.origin[a];
                }
                const fx along[3] = {logic.struckFrom[0] * 200, logic.struckFrom[1] * 200, logic.struckFrom[2] * 200};
                const int material = static_cast<int>(breakMaterial(record));
                const fx *way = (record.flags & kLogicDirected) ? along : nullptr;
                // (The game's model of its pieces, where it is loaded -- a
                // DSi's, and a DS's with the room -- or nothing: never flat
                // triangles in their place.)
                const int gibs = breakGibRef(record);
                if (gibs >= 0)
                    breakGibsBurst(actors, mins, maxs, material, gibs, way, &world);
                // (The marks that were on it went with it: breakIt.)
            };
            // (What was broken when the map began, or a save was laid, has
            // had its pieces: noted, not thrown.)
            if (piecesStale_)
            {
                for (int i = 0; i < logic.recordCount; ++i)
                {
                    if (states_[i].dead && detail::isBreakable(level.view.logic[i]))
                        piecesOut_[i >> 3] = static_cast<std::uint8_t>(piecesOut_[i >> 3] | (1u << (i & 7)));
                }
                piecesStale_ = false;
            }
            for (int n = 0; n < logic.brokeCount; ++n)
                throwPieces(logic.broke[n]);
            // The list holds four (LogicWorld, whose shape a save keeps): more
            // broken in one go -- a chain of crates blown up together, a
            // scripted collapse -- are found among those broken and not yet
            // thrown.
            if (logic.brokeCount == 4)
            {
                for (int i = 0; i < logic.recordCount; ++i)
                {
                    if (states_[i].dead && (piecesOut_[i >> 3] & (1u << (i & 7))) == 0 &&
                        detail::isBreakable(level.view.logic[i]))
                        throwPieces(i);
                }
            }
            logic.brokeCount = 0;
            // A spent case out of the breech: to the right, up a little,
            // and it falls. (When the weapon says: at the shot for the
            // pistol and the MP5, at the pump for the shotgun -- both
            // barrels' at once.) Where and how fast, the game's
            // EV_GetDefaultShellInfo: 20 ahead, 4 right and 12 down of the
            // eye (the shotgun's 32 and 6), out at 50 to 70 to the right, 100
            // to 150 up and 25 ahead.
            const bool shotgun = inHand_ == kWeaponShotgun;
            for (int n = 0; (did & kWeaponShell) && n < weapon_.shells; ++n)
            {
                static std::uint32_t toss = 3;
                toss = toss * 1664525u + 1013904223u;
#if HLDS_WITH(OPFOR)
                int ahead = shotgun ? 32 : 20, down = 12;
                std::uint8_t kind = shotgun ? kPieceShotShell : kPieceShell;
                // (The M249's from over the gun -- 28 back, 24 up -- a
                // link and a case by turns.)
                if (inHand_ == kWeaponM249)
                {
                    ahead = -28, down = -24;
                    kind = (weapon_.swingMiss & 1) ? kPieceSawLink : kPieceSawShell;
                }
#else
                const int ahead = shotgun ? 32 : 20, down = 12;
                const std::uint8_t kind = shotgun ? kPieceShotShell : kPieceShell;
#endif
                const int aside = shotgun ? 6 : 4;
                fx from[3], velocity[3];
                for (int a = 0; a < 3; ++a)
                {
                    from[a] = eye[a] + camera.forward[a] * ahead + camera.right[a] * aside - camera.up[a] * down;
                    velocity[a] = player.state.velocity[a] + camera.right[a] * (50 + static_cast<int>((toss >> 9) % 21)) +
                                  camera.up[a] * (100 + static_cast<int>((toss >> 15) % 51)) + camera.forward[a] * 25;
                }
                shellEject(actors, kind, from, velocity);
            }
            // A shot kicks the view, each weapon its own way.
            if (did & (kWeaponFired | kWeaponSecondary))
            {
                static std::uint32_t chance = 7;
                chance = chance * 1664525u + 1013904223u;
                // (Ten degrees for the MP5's grenade and both barrels; the
                // other second triggers kick as the first.)
                const bool heavy = (did & kWeaponSecondary) && (inHand_ == kWeaponMp5 || inHand_ == kWeaponShotgun);
#if HLDS_WITH(HUNGER)
                // (They Hunger's rifles: two degrees up through the sight;
                // from the hip, a degree either way as well. Its chaingun:
                // half a degree any way.)
                const bool rifle = inHand_ == kWeaponHkg36 || inHand_ == kWeaponEinar1;
                const bool sight = rifle && player.arsenal.zoomed != 0;
                const bool chain = inHand_ == kWeaponHornetgun;
                const fx kick = heavy   ? 10 * kViewDegree
                                : sight ? 2 * kViewDegree
                                : chain ? static_cast<fx>(static_cast<int>((chance >> 8) % (4096 + 1)) - 2048)
                                        : weaponKick(inHand_, chance >> 8);
                const fx aside = rifle && !sight ? static_cast<fx>(static_cast<int>((chance >> 18) % (2 * 4096 + 1)) - 4096)
                                 : chain         ? static_cast<fx>(static_cast<int>((chance >> 18) % (4096 + 1)) - 2048)
                                                 : 0;
                viewKick(player.view, kick, aside);
#else
                const fx kick = heavy ? 10 * kViewDegree : weaponKick(inHand_, chance >> 8);
                viewKick(player.view, kick);
#endif
                // (A Rumble Pak: as hard as the gun kicks -- the .357 most.)
                const int degrees = (kick < 0 ? -kick : kick) >> kFxShift;
                if (kick != 0)
                    rumble::kick(60 + (degrees > 10 ? 10 : degrees) * 18, 3 + (degrees >> 1));
            }
            // (The game's wpn_select is the player's choice of a weapon, heard
            // as it is asked for -- Input -- and not when one is drawn: what
            // is drawn because the last grenade has gone is silent.)
            if (player.state.inv.current != inHand_ ||
                (inHand_ == kWeaponSatchel && radio_ != satchelsOut()) ||
                (!held.active && modelCache.wantedHere()))
                takeInHand();
            // The RPG is held as it is: with its rocket in, or without.
            if (inHand_ == kWeaponRpg && held.active)
            {
                if (const ModelView *model = actorModel(actors, held))
                {
                    const bool loaded = (player.arsenal.have & kArsenalRpgLoaded) != 0;
                    const int idle = model->findClip(nameHash(loaded ? "idle" : "idle2"));
                    if (idle >= 0)
                        held.restClip = static_cast<std::int16_t>(idle);
                }
            }
#if HLDS_WITH(OPFOR)
            // The M249 shows the last of its belt (its body: the weapon's
            // own code keeps which).
            if (inHand_ == kWeaponM249 && held.active)
                held.body = weapon_.pumpShells;
#endif
#if HLDS_WITH(HUNGER)
            // They Hunger's pistol shows its silencer, when it is on.
            if (inHand_ == kWeaponGlock && held.active)
                held.body = (player.arsenal.haveOf & kArsenalThSilencer) != 0 ? 1 : 0;
#endif
            if (held.active)
            {
                // What the weapon's own code says the hand does.
                // (All of it is the weapon's own code's to say: which shot,
                // which reload, the pump, the pin, how it is held still.)
                if (weapon_.anim != nullptr)
                    actorPlay(actors, held, nameHash(weapon_.anim), true);
            }
            weapon_.anim = nullptr;
            actors.got &= kGotPictures; // (the display's, below)
        }
        // The monsters, and what else moves of itself (what is thrown or
        // fired, pieces, corpses), after the player's move and weapons -- as
        // the game's server runs each player's command first, then its
        // entities' thinks: they hear and see where the player is now, and a
        // round or a grenade let go this frame moves in it.
        if (!player.noclip)
        {
            const DebugLog::Perf::Scope scope(DebugLog::Section::Logic);
            {
                const DebugLog::Perf::Scope monsters(DebugLog::Section::Monsters);
#ifdef HLDS_PROFILE
                hldata::aiClock = DebugLog::Perf::now;
#endif
#ifdef HLDS_COOP_BENCH
                coopBench(logic, player.state, static_cast<int>(level.view.actorCount), ms);
#else
                monstersTick(logic, player.state, ms);
#endif
#ifdef HLDS_PROFILE
                DebugLog::Perf::add(DebugLog::Section::AiLook, hldata::aiSpent[0]);
                DebugLog::Perf::add(DebugLog::Section::AiSched, hldata::aiSpent[1]);
                DebugLog::Perf::add(DebugLog::Section::AiMove, hldata::aiSpent[2]);
                hldata::aiSpent[0] = hldata::aiSpent[1] = hldata::aiSpent[2] = 0;
#endif
            }
#ifdef HLDS_PROFILE
            // (The sections are in LogicPart's order, from Fires.)
            for (int p = 0; p < hldata::kLogicParts; ++p)
            {
                DebugLog::Perf::add(static_cast<DebugLog::Section>(static_cast<int>(DebugLog::Section::Fires) + p),
                                    hldata::partSpent[p]);
                hldata::partSpent[p] = 0;
            }
            DebugLog::Perf::noteKinds(hldata::kindSpent, hldata::kRecordKinds, hldata::recordWorstIndex,
                                      hldata::recordWorstKind, hldata::recordWorst);
            for (std::uint32_t &spent : hldata::kindSpent)
                spent = 0;
            hldata::recordWorst = 0;
            hldata::recordWorstIndex = -1;
            {
                // What was fired by name, its names put as the map's hashes.
                hldata::FireSeen seen[hldata::kFireTallies];
                int count = 0;
                auto hashOf = [&](int name) -> std::uint32_t
                {
                    return logic.nameHashes != nullptr && name > 0 && name < logic.nameCount ? logic.nameHashes[name]
                                                                                                : 0u;
                };
                for (const hldata::FireTally &t : hldata::fireCounts.tally)
                {
                    if (t.count == 0)
                        continue;
                    hldata::FireSeen &s = seen[count++];
                    s.name = hashOf(t.name);
                    s.count = t.count;
                    s.caller = t.caller;
                    if (t.caller >= 0 && t.caller < logic.recordCount)
                    {
                        s.callerKind = logic.records[t.caller].kind;
                        s.callerName = hashOf(logic.records[t.caller].name);
                    }
                }
                DebugLog::Perf::noteFires(hldata::fireCounts, seen, count);
                hldata::fireCounts = hldata::FireCounts{};
            }
#endif
            // A monster's blow to the player's view (its punchangle: the
            // game's pitch is down, the view's up).
            if (ai_.punch[0] != 0 || ai_.punch[1] != 0 || ai_.punch[2] != 0)
            {
                viewKick(player.view, -ai_.punch[0], ai_.punch[1], ai_.punch[2]);
                ai_.punch[0] = ai_.punch[1] = ai_.punch[2] = 0;
            }
        }
        cameraView();
#if HLDS_WATCHES
        if (watching)
            watchView(ask, ms);
        else
            watchOn_ = false;
#endif
        // A game between consoles: what this player did goes out, what the
        // others did comes in (HlNetGame.hpp). And a player just put back
        // into the map looks where that place faces, with a weapon as it
        // is first taken out.
        if (netGame.playing())
        {
#if HLDS_WITH(DECAY)
            if (CoopGame *coop = netGame.match().coop; coop != nullptr)
            {
                coop->lampOn = lamp.on; // (told the host, for a partner who comes back)
                coop->lampCharge = lamp.charge;
            }
#endif
            netGame.tick(camera.yaw, camera.pitch, netDid, lamp.on, ms);
            NetMatch &match = netGame.match();
            if (match.respawned)
            {
                match.respawned = false;
                // (Born again let go: the game's spawn clears the player's flags.)
                logicSetFrozen(logic, false);
                camera.yaw = fxAtan2Turns(player.state.facingXY[1], player.state.facingXY[0]);
                camera.pitch = 0;
                weapon_ = WeaponState();
                weapon_.seed = 777u + static_cast<std::uint32_t>(match.spawns) * 7919u;
                player.view = ViewState();
                lamp = LampState();
                lastHealth_ = player.state.health;
            }
        }
        // Their own footsteps, and what a blow sounds like from inside.
        if (!player.noclip)
        {
            // (A footstep, a rung, a slosh or a wade: HlPlayerMove.hpp.)
            const StepsHeard steps = frozen ? StepsHeard() : playerSteps(player.state, ms);
            int floorLouder = 0;
            static constexpr CommonSound kFirst[] = {CommonSound::Step1, CommonSound::Ladder1, CommonSound::Slosh1,
                                                     CommonSound::Wade1};
            CommonSound first = kFirst[static_cast<int>(steps.kind)];
            if (steps.count > 0 && steps.kind == StepKind::Floor)
            {
                // What the floor is made of (looked for once a step, not
                // once a frame: HlMaterial.hpp).
                const fx feet[3] = {player.state.origin[0], player.state.origin[1],
                                    player.state.origin[2] - (player.state.ducked ? kCrouchedFeet : kStandingFeet)};
                const int on = player.state.groundMover;
                switch (floorMaterial(level.view, feet, on, on >= 0 ? logic.brushStates[on].pos : nullptr))
                {
                case Material::Metal: first = CommonSound::Metal1; break;
                case Material::Dirt:
                    first = CommonSound::Dirt1;
                    floorLouder = 5;
                    break;
                case Material::Vent:
                    first = CommonSound::Duct1;
                    floorLouder = 20;
                    break;
                case Material::Grate: first = CommonSound::Grate1; break;
                case Material::Tile:  first = CommonSound::Tile1; break;
                case Material::Slosh: first = CommonSound::Slosh1; break;
                default: break;
                }
                // (A map cooked without that step has the plain one.)
                if (static_cast<std::uint32_t>(first) >= level.view.soundCount ||
                    !level.view.soundThere(static_cast<int>(first)))
                    first = CommonSound::Step1;
            }
            for (int n = steps.count; n > 0; --n)
                heard.add(static_cast<std::uint16_t>(static_cast<int>(first) + nextStep()), nullptr,
                          stepVolume(steps, floorLouder), 0);
            // Into the water to the waist, or out of it: heard.
            const bool deep = player.state.waterLevel >= 2;
            if (deep != wasDeep_)
                heard.add(static_cast<std::uint16_t>(static_cast<int>(CommonSound::Wade1) + nextStep()), nullptr, 127,
                          0);
            wasDeep_ = deep;
            // Under, short of breath: now and then a swimming sound, the
            // more often the less air is left (WaterMove: one frame in 32,
            // when a draw of 0 to 11 is at least the seconds left).
            if (player.state.waterLevel == 3)
            {
                swimSeed_ = swimSeed_ * 1664525u + 1013904223u;
                const int left = 12 - player.state.underMs / 1000;
                if (((swimSeed_ >> 8) & 31) == 0 && static_cast<int>((swimSeed_ >> 13) % 12) >= left)
                    heard.add(static_cast<CommonSound>(static_cast<int>(CommonSound::Swim1) + ((swimSeed_ >> 24) & 3)),
                              nullptr, 102);
            }
            if (player.state.health < lastHealth_ && player.state.health > 0)
                heard.add(CommonSound::Pain, nullptr, 110);
        }
        lastHealth_ = player.state.health;
        // What is held: its clip moves on, and a shot or a reload that is over
        // goes back to being held still.
        if (held.active)
        {
            // (... with the sounds its clip has in it: a magazine out and
            // in, where the hand does it.)
            weaponHandTick(logic, held, ms);
            // (The crowbar has no way of being held still but as its last
            // swing left it, or its being taken out: the game never plays
            // it another.)
            if (held.once && held.finished && inHand_ != kWeaponCrowbar)
                actorRest(held);
        }
        {
            Inventory &inv = player.state.inv;
            // (What is thrown or put down is a count of itself; a gun, what
            // is in it and what is carried for it.)
            const std::int16_t *stock = weaponStock(player.state);
            const std::int16_t *clip = gunClip(player.state), *spare = gunSpare(player.state);
            int first = stock != nullptr ? *stock : (clip != nullptr ? *clip : 0);
            int second = stock != nullptr ? 0 : (spare != nullptr ? *spare : 0);
            // (The RPG: the rocket in it, and those carried.)
            if (inv.current == kWeaponRpg)
            {
                first = (player.arsenal.have & kArsenalRpgLoaded) != 0 ? 1 : 0;
                second = player.arsenal.rockets;
            }
            // (Every weapon's bit, and the suit's.)
            const unsigned have = weaponBits(player.state) | (inv.have & 1u);
            unsigned dry = 0;
            for (unsigned rest = have & ~1u; rest != 0; rest &= rest - 1)
            {
                const int w = __builtin_ctz(rest);
                dry |= weaponDry(player.state, w) ? 1u << w : 0u;
            }
#if HLDS_WITH(HUNGER)
            // (They Hunger's guns hold their own.)
            const int holds = hunger::clipMost(inv.current) != 0 ? hunger::clipMost(inv.current) : gunKind(inv.current).holds;
            bottomScreen.setStatus(inv.current, first, second, have, dry,
                                   clip != nullptr && spare != nullptr && *clip < holds && *spare > 0);
#else
            bottomScreen.setStatus(inv.current, first, second, have, dry,
                                   clip != nullptr && spare != nullptr && *clip < gunKind(inv.current).holds &&
                                       *spare > 0);
#endif
            hudDraw.setStatus((inv.have & kHaveSuit) != 0, player.state.health, inv.armor, inv.current, first, second,
                              inv.current == kWeaponMp5 ? inv.ammoAr : -1);
#if HLDS_WITH(HUNGER)
            hudDraw.setNoHev(suitNoHev(player.state));
#endif
            hudDraw.setTaken((actors.got & kGotPictures) >> kGotPictureShift);
            actors.got &= ~kGotPictures;
#if HLDS_WITH(DECAY)
            hudDraw.setCharge(inv.current != kWeaponVorti || weapon_.loading != 1 ? 0
                              : weapon_.loadMs < decay::vorti::kLeastMs         ? 1
                                                                                : 2);
#endif
        }
        // With the eyes under, the liquid's fog (WorldDraw's), or in a map
        // cooked before it was kept, the picture dims; and, on a DSi, it
        // wobbles.
        const bool under = player.state.waterLevel == 3 && !player.noclip;
        bool dim = under;
        if (under && level.loaded())
        {
            const fx eye[3] = {player.state.origin[0], player.state.origin[1],
                               player.state.origin[2] + player.state.viewHeight};
            dim = hldata::liquidFogAt(world, level.view.header, eye) == 0;
        }
        screenFade.setDim(dim);
        // (Through a security monitor's camera, its picture torn and shaken
        // instead: the converter's mark, Blue Shift's scan lines before it.)
        const bool monitor = logic.camera >= 0 && (logic.records[logic.camera].extra[2] & 4u) != 0;
        waterWobble.frame(under, monitor);
    }
} // namespace hlrt
