#pragma once

// Actors: the people and props of a map that are models, as they are right
// now.
//
// An actor is a place, a way it faces, and a clip of its model at some frame.
// Left alone it stands and loops its idle clip (or holds a pose, or cycles).
// A scripted sequence can take it over -- walk it to a mark, turn it, have it
// act something out -- and that half lives in HlLogic.hpp with the rest of
// what a map's wiring does; this file is the actor itself and the parts of it
// that need no wiring.
//
// There is no thinking here: what sees, hears and decides is HlAi.hpp's,
// on top of this.
//
// std-only and inline: the host tests run it.

#include <array>
#include <cstring>

#include "HlAnim.hpp"
#include "HlFullGuest.hpp"
#include "HlDiag.hpp"
#include "HlFields.hpp"
#include "HlMovers.hpp"
#include "HlUi.hpp"

namespace hldata
{
    // What a monster is doing (ActorState::ai).
    inline constexpr std::uint8_t kAiIdle = 0;
    inline constexpr std::uint8_t kAiChase = 1;
    inline constexpr std::uint8_t kAiAttack = 2;
    inline constexpr std::uint8_t kAiLeap = 3;
    inline constexpr std::uint8_t kAiFlinch = 4;
    inline constexpr std::uint8_t kAiDying = 5;
    inline constexpr std::uint8_t kAiDead = 6;

    /// A body that fades away once it has fallen (the game's FadeMonster:
    /// SUB_StartFadeOut, 255 to nothing at 70 a second), and is then gone:
    /// its time to go is kept in its ActorState::cooldownMs -- which nothing
    /// asks of the dead -- as kCorpseFading less what is left.
    inline constexpr std::int32_t kCorpseFadeMs = 3600;
    inline constexpr std::int32_t kCorpseFading = -1000000;
    /// How much of its fading a body has left (ms), or -1 if it is not fading.
    template <class Actor>
    inline int corpseFadeLeft(const Actor &actor)
    {
        const std::int32_t left = kCorpseFading - actor.cooldownMs;
        return actor.ai == kAiDead && left >= 0 && left <= kCorpseFadeMs ? static_cast<int>(left) : -1;
    }
    template <class Actor>
    inline void corpseFadeStart(Actor &actor)
    {
        if (corpseFadeLeft(actor) < 0)
            actor.cooldownMs = kCorpseFading - kCorpseFadeMs;
    }

    /// Actors that may arrive from the map before, on top of the map's own.
    inline constexpr int kMaxVisitors = 8;
    /// ... as many as came before save version 12 (and a run's index, a
    /// map's kept file, of before): what is read of those has this many.
    inline constexpr int kOldVisitors = 4;
    /// Whether this program reads what has kOldVisitors spare places. Not
    /// a Download Play child: it has no card, and what it lays is given it
    /// by a host of the same program.
#ifdef HLDS_CHILD
    inline constexpr bool kReadsFourVisitors = false;
#else
    inline constexpr bool kReadsFourVisitors = true;
#endif
    /// ... and on a multiplayer map, in their place, the players of a match
    /// between consoles (HlNet.hpp's kNetPlayers).
    inline constexpr int kMaxMatchPlayers = 8;
    inline constexpr int kMaxSpareActors = kMaxMatchPlayers > kMaxVisitors ? kMaxMatchPlayers : kMaxVisitors;

    // What a script is doing with the actor it has (ActorState::scriptPhase).
    inline constexpr std::uint8_t kActorFree = 0;
    inline constexpr std::uint8_t kActorHeld = 1;    ///< taken, waiting to be told to start
    inline constexpr std::uint8_t kActorMoving = 2;  ///< on its way to the mark
    inline constexpr std::uint8_t kActorPlaying = 3; ///< acting it out

    struct ActorState
    {
        bool active = false;
        fx pos[3] = {0, 0, 0}; ///< its feet
        std::uint16_t yaw = 0;
        std::uint16_t model = 0; ///< into the map's ModelRefs
        std::uint16_t name = 0;  ///< name id in THIS map; 0 = none
        std::uint32_t nameHash = 0;
        std::uint8_t body = 0;
        std::uint8_t skin = 0;   ///< which of its model's skins
        std::uint8_t kind = 0;   ///< ActorKind
        std::uint8_t flags = 0;  ///< kActor*
        std::uint8_t light = 24;
        std::int16_t clip = -1;  ///< of its model; -1: the model has none, it stands as built
        std::int16_t restClip = -1; ///< the clip it goes back to when nothing directs it
        /// What its clip's advance left over below a Q8 frame, in thousandths
        /// (advanceClip): the pace kept exact, a think's worth of frames each
        /// think. Kept in a save: without it a clip played on from a load is
        /// a hair off, and an event on the edge of a think's window falls the
        /// other side of it (test_savestate).
        std::uint16_t frameRest = 0;
        std::uint32_t frame = 0; ///< Q8, in the clip's frames
        bool once = false;       ///< the clip is played to its end and held, loop or not
        bool finished = false;   ///< ... and has got there
        bool frozen = false;     ///< held on this frame
        std::int16_t script = -1; ///< the logic record directing it, or -1
        std::uint8_t scriptPhase = kActorFree;
        // While moving to a mark:
        fx target[3] = {0, 0, 0};
        fx speed = 0;        ///< units a second
        std::int32_t moveMs = 0; ///< left before it is simply put there
        // What fights (HlMonsters.hpp):
        std::int16_t health = 0;
        std::uint8_t ai = 0;     ///< kAi*
        std::uint8_t struck = 0; ///< which blows of the attack being played have landed
        std::int32_t thinkMs = 0;    ///< until it next looks about, or plans its way
        std::int32_t cooldownMs = 0; ///< until it may attack again
        std::int32_t stuckMs = 0;    ///< how long it has been getting nowhere
        fx velocity[3] = {0, 0, 0};  ///< in the air
        std::uint32_t lastFrame = 0; ///< of its clip, a tick ago
        std::int16_t goalNode = -1;  ///< the path node it is walking to
        std::int16_t fromNode = -1;  ///< ... and the one it last stood on
        fx goal[3] = {0, 0, 0};
        bool hasGoal = false;
        /// A monster chasing (with `seen` and `lookMs` below, which a
        /// soldier uses too): whether it has seen what it is after at all,
        /// how long ago it last did; and where it was when it set out,
        /// which is where it goes back to when it gives up.
        bool hasSeen = false;
        std::int32_t lostMs = 0;
        fx home[3] = {0, 0, 0};
        bool goingHome = false;
        /// One of the people (HlPeople.hpp): what he is afraid of or
        /// shooting at (an actor, or -1), and whether he was following the
        /// player before he ran.
        std::int16_t foe = -1;
        bool wasFollowing = false;
        /// A guard (HlPeople.hpp): where what he is after was when he last
        /// saw it, whether he sees it now and has a clear shot at it; his
        /// pistol (0 in its holster, 1 coming out, 2 out). (`painMs`, a
        /// soldier's too, is how long until he may cry out again.)
        fx foeAt[3] = {0, 0, 0};
        bool foeSeen = false;
        bool clearShot = false;
        std::uint8_t gun = 0;
        std::int32_t gunMs = 0;
        /// A barnacle's tongue: how far it hangs below the mouth. (The big
        /// turret's eye, too: how bright, 0..255 -- not Q12.)
        fx reach = 0;
        /// What one of the people stands on (HlMonsters.hpp's peopleGround):
        /// a brush, by its number; -1 the world, or nothing the map gave
        /// them; -2 not yet looked at. Where that brush was a tick ago, so
        /// that they go where it goes; and whether they are falling --
        /// because it broke, or went from under them.
        std::int16_t groundMover = -2;
        fx groundAt[3] = {0, 0, 0};
        bool airborne = false;
        std::int32_t hurtMs = 0;     ///< until a place that hurts may hurt them again
        /// How far it has faded from sight, 0 (all there) to 235 (an
        /// assassin's cloak on DIFFICULT: 255 less its renderamt). Worked
        /// out again as it thinks, and not kept in a save, as the game's
        /// is not.
        Unsaved<std::uint8_t> cloak;
        /// The clip (plus one; 0: none) it plays half again as fast, until
        /// that clip is done -- an alien slave's zap on DIFFICULT (its
        /// framerate 1.5, which the next sequence puts back; kept in a save,
        /// as pev->framerate is).
        std::int16_t quickClip = 0;
        /// Where between its clip's two poses it is drawn, for a clip that
        /// blends by the aim's pitch: 0..255, the game's pev->blending[0]
        /// (HlAnim.hpp clipBlend). Set as it shoots; not kept in a save, the
        /// next shot sets it again.
        Unsaved<std::uint8_t> blend;
#if HLDS_WITH(OPFOR)
        /// How long its glow shell lasts yet, ms (0: none): what Opposing
        /// Force's shock bolt leaves on whoever it strikes and leaves alive,
        /// half a second more for each (shock::kShellPerHitMs). Gone at
        /// once when it dies. Not kept in a save. (In what was padding.)
        Unsaved<std::uint16_t> shellMs;
#endif
        std::uint8_t attack = 0;     ///< which of its kind's attacks it is making (kAttack*)
        std::uint8_t item = 0;       ///< ItemKind, for something to pick up
        std::uint16_t fires = 0;     ///< ... and the name id of what taking it fires
        // A turret (HlMonsters.hpp). Angles are 65536 to the circle: which
        // way the gun points in the world, and how far up; and where it is
        // being turned to.
        std::int32_t aimYaw = 0, aimPitch = 0;
        std::int32_t wantYaw = 0, wantPitch = 0;
        std::int32_t turnRate = 0; ///< degrees a second
        /// Something has switched it by name since it last thought: 1 + how
        /// (kUse*). 0: nothing has.
        std::uint8_t switched = 0;
        // A soldier (HlGrunt.hpp). (What he carries is in `item`: kGrunt*.)
        // (And a box a player left in a match, HlNetGame.hpp's: the weapon
        // in it in `gun`, the rounds in that in `ammo`, what was carried for
        // it in `mood`, the MP5's grenades in `bursts`.)
        std::uint8_t ammo = 0;      ///< rounds in his gun
        std::uint8_t mood = 0;      ///< kMood*
        std::uint8_t bursts = 0;    ///< left of the volley he is firing
        std::int16_t squad = -1;    ///< the actor who leads his squad (himself, if he does); -1: on his own
        std::int32_t grenadeMs = 0; ///< until he may think of a grenade again
        std::int32_t painMs = 0;    ///< until he may cry out again
        std::int32_t lookMs = 0;    ///< until he next looks about
        std::int32_t coverMs = 0;   ///< until it is worth looking for cover again
        fx seen[3] = {0, 0, 0};     ///< where whoever he is after was last seen
    };

    /// Something in flight: a bullsquid's spit, a hand grenade.
    struct Projectile
    {
        bool active = false;
        std::uint8_t kind = 0; ///< kShot*
        /// For kShotGib: the sprite it is drawn as (a shooter that throws
        /// sprites), or 0xFFFF for a plain scrap.
        std::uint16_t sprite = 0xFFFF;
        fx pos[3] = {0, 0, 0};
        fx velocity[3] = {0, 0, 0};
        std::int32_t leftMs = 0; ///< a grenade's fuse; the longest spit may fly
    };
    inline constexpr std::uint8_t kShotSpit = 1;
    inline constexpr std::uint8_t kShotGrenade = 2;
#if HLDS_WITH(HUNGER)
    /// They Hunger's TNT, which its player throws: a kShotGrenade whose
    /// `sprite` is this (0x7FFE once it has all but stopped, as a grenade's
    /// 0xFFFF goes to 0xFFFE), drawn as w_tnt.mdl -- its soldiers' are the
    /// game's grenades.
    inline constexpr std::uint16_t kSpriteTnt = 0x7FFF;
#endif
    inline constexpr std::uint8_t kShotGib = 3; ///< something thrown out (HlEffects.hpp): falls, bounces, goes
    inline constexpr std::uint8_t kShotContact = 4; ///< a launcher's grenade: goes off at what it touches
    /// A barnacle's tongue: as long as its bones make it with the slide at
    /// nothing (barnacle.mdl, Bone16..20), and the most the slide lets out
    /// (its controller's range, 1024) on top of that.
    inline constexpr fx kBarnacleTongueBones = fxFromInt(85);
    inline constexpr fx kBarnacleTongueMost = fxFromInt(1024 + 85);
    /// A crossbow's bolt: straight on, fast; into what it meets, or into the
    /// wall, where it stays a while (`sprite` 1: it is in the wall).
    inline constexpr std::uint8_t kShotBolt = 5;
    /// A satchel charge: thrown, it lies where it stops until it is set off
    /// (`sprite` 1).
    inline constexpr std::uint8_t kShotSatchel = 6;
    /// A tripmine the player put on a wall: `velocity` is the way its beam
    /// goes (unit, Q12). `sprite` 0 while it charges (`leftMs` to go), 1 armed
    /// (`leftMs` then the length its beam was, Q30 of kMineRange), 2 set off
    /// (`leftMs` until it goes).
    inline constexpr std::uint8_t kShotMine = 7;
    /// A snark: hops at whatever it can find to bite, and bursts when its
    /// time is up. `sprite`: how many bites (low byte), and until its next
    /// bite (high byte, in twentieths of a second).
    inline constexpr std::uint8_t kShotSnark = 8;
    /// The RPG's rocket: slow, then faster, steered at the laser's dot while
    /// that is on (`sprite`: 1 once lit), and off at what it touches.
    inline constexpr std::uint8_t kShotRocket = 9;
    /// A hornet from the hornetgun: `sprite` is 1 for the fast straight
    /// kind, else the homing one; it stings what it meets.
    inline constexpr std::uint8_t kShotHornet = 10;
    // ... and the monsters' own (HlAliens.hpp): after the player's, on the
    // player and those on their side.
    /// A snark a monstermaker made: as the player's, but after the player
    /// and the people, from the first.
    inline constexpr std::uint8_t kShotSnarkFoe = 11;
    /// An alien grunt's hornet: always homing, after the player and the
    /// people (not the aliens).
    inline constexpr std::uint8_t kShotHornetFoe = 12;
    /// A controller's head ball (CControllerHeadBall): slow, homing, a jolt
    /// when it reaches what it is after.
    inline constexpr std::uint8_t kShotHeadBall = 13;
    /// ... and its zap ball (CControllerZapBall): straight, and a jolt where
    /// it lands.
    inline constexpr std::uint8_t kShotZapBall = 14;
    /// A gargantua's stomp (CStomp): runs the way it was sent (`velocity`,
    /// a unit vector, Q12), faster and faster, as far as the wall it was
    /// aimed at. `leftMs` is not a time: its low 12 bits are how far it has
    /// still to go, in units, and the rest its speed, in sixteenths of a unit
    /// a second (kStomp*). `sprite` is how fast it gathers speed (the game's
    /// framerate), with kStompHitPlayer once it has hurt the player.
    inline constexpr std::uint8_t kShotStomp = 15;
    /// A rocket a tank fired (func_tankrocket: the game's rpg_rocket):
    /// flies as the player's does, but stops at the player too, and no
    /// laser of the player's steers it.
    inline constexpr std::uint8_t kShotRocketFoe = 16;
    /// Big momma's mortar of acid (CBMortar): thrown, it falls at the
    /// world's pull and bursts where it meets anything.
    inline constexpr std::uint8_t kShotMommaSpit = 17;
    /// The nihilanth's balls (CNihilanthHVR), its own to move
    /// (HlAliens.hpp): the zap, the one that takes the player away, and
    /// those it throws off as it dies.
    inline constexpr std::uint8_t kShotNihilZap = 18;
    inline constexpr std::uint8_t kShotNihilPortal = 19;
    inline constexpr std::uint8_t kShotNihilGreen = 20;
    /// Opposing Force's, from here: its family's to move (HlMonsters.hpp's
    /// FamilyHooks::shotTick). A shock roach's bolt (CShockBeam): straight
    /// and fast, a jolt to what it meets.
    inline constexpr std::uint8_t kShotFirstOpFor = 21;
    inline constexpr std::uint8_t kShotShockBeam = 21;
    /// A spore (CSpore): a shock trooper's is thrown, and bounces till it
    /// bursts (HlOpforTrooper.hpp). `sprite`: its fuse when what was about
    /// last heard it, in sixteenths of a second (0xFFFF: not yet).
    inline constexpr std::uint8_t kShotSpore = 22;
    /// A pit drone's spike (CPitdroneSpike): straight at 900 units a second,
    /// into what it meets; in the world it stays a while (HlOpforDrone.hpp).
    /// `sprite`: the drone that let it go, with kSpikeStuck once it is in
    /// the wall.
    inline constexpr std::uint8_t kShotPitSpike = 23;
    inline constexpr std::uint16_t kSpikeStuck = 0x8000;
    /// A gonome's guts (COFGonomeGuts): straight at 900 units a second, as
    /// a bullsquid's spit, into what they meet (HlOpforGonome.hpp).
    /// `sprite`: the gonome that threw them.
    inline constexpr std::uint8_t kShotGuts = 24;
    /// The displacer's ball (CDisplacerBall): at 500 units a second, arcs
    /// thrown about it, until it meets something -- which it may take away
    /// -- and then goes off (HlOpforDisplacer.hpp). `sprite`: its state.
    /// (Decay's too, its own way: HlDecayWeapons.hpp. Of both, `sprite`'s
    /// top bit is that it has met something, and `leftMs` its time to go off.)
    inline constexpr std::uint8_t kShotDisplacer = 25;
    inline constexpr std::uint16_t kDisplacerLanded = 0x8000;
    /// The spore launcher's (CSpore): its rocket, straight on at 2,400 units
    /// a second until it meets anything, and bursts; and its grenade, a
    /// spore as the shock trooper's but at the world's whole pull, bouncing
    /// back as fast as it came, for 2 s (HlOpforTrooper.hpp). `sprite` as
    /// a kShotSpore's.
    inline constexpr std::uint8_t kShotSporeRocket = 26;
    inline constexpr std::uint8_t kShotSporeThrown = 27;
    /// ... and the one a spore plant throws when it is shot: the launcher's
    /// grenade, but no one's -- it may strike the player.
    inline constexpr std::uint8_t kShotSporePlant = 28;
    /// A voltigore's charged bolt (COFChargedBolt): held before it while
    /// it charges, then straight on at 1,000 units a second into what it
    /// meets, a jolt there and about it (HlOpforVoltigore.hpp). `sprite`:
    /// the voltigore's index, and whether it is held or has met something.
    inline constexpr std::uint8_t kShotVoltigoreBolt = 29;
    /// A match's other player (ActorKind::Player) the displacer's ball has
    /// met: their own console sends them away (HlNetGame.hpp), and clears it.
    inline constexpr std::uint8_t kActorSentAway = 8;
    /// A penguin let go (CPenguinGrenade): a snark's hunt and bites (moved
    /// by HlMonsters.hpp, beside the snark's, not the family), but at its
    /// end a hand grenade's blast, the harder for each bite.
    inline constexpr std::uint8_t kShotPenguin = 30;
    /// A mortar's shell (CMortarShell): at the world's full pull, it goes
    /// off against the first thing it meets (HlOpforMortar.hpp). `sprite`:
    /// its mortar's record (kMortarShellRecord), whether it is a player's
    /// and whether its whistle has been heard.
    inline constexpr std::uint8_t kShotMortar = 31;
    /// A cloud the gene worm spits (COFGeneWormCloud): straight on at 1,000
    /// units a second, growing and fading, until it meets whoever may be
    /// hurt or the world (HlOpforBoss.hpp: the worm's to move, not the
    /// family's); in places of its own (kCloudShots).
    /// `leftMs`: how long it may still fly.
    inline constexpr std::uint8_t kShotGeneWormSpit = 32;
    /// The gene worm's portal (env_genewormspawn): the glow of its middle
    /// thrown out, which flies, stops and opens, and lets a shock trooper
    /// through (HlOpforBoss.hpp). `leftMs`: how long it has still to be;
    /// `sprite` how far it has got.
    inline constexpr std::uint8_t kShotGeneWormPortal = 33;
#if HLDS_WITH(HUNGER)
    /// They Hunger's flamethrower's flame (einar_flame: CEinarFlameRocket):
    /// straight on at 400 units a second for 1.1 s, gone at the first thing
    /// it meets, burning it if it can be hurt (HlHungerWeapons.hpp: the
    /// core's to move, in its game).
    inline constexpr std::uint8_t kShotFlame = 34;
#endif
    /// Whether a thrown thing of kind `kind` moves as a crouched person's box
    /// (HlMonsters.hpp): its `pos` is then that box's middle, kCrouchedFeet
    /// above the floor it lies on, and it is drawn that much lower.
    inline constexpr bool shotMovesAsBox(int kind)
    {
#if HLDS_WITH(OPFOR)
        return kind == kShotSnark || kind == kShotPenguin;
#else
        return kind == kShotSnark;
#endif
    }
    inline constexpr std::int32_t kStompLengthMask = 0xFFF;
    inline constexpr int kStompSpeedShift = 12;
    inline constexpr std::uint16_t kStompHitPlayer = 0x8000;
    /// How many may be in flight at once: all of these on a DSi, half on a
    /// DS (ActorWorld::shotLimit) ...
    inline constexpr int kShotsKept = 16;
#if HLDS_WITH(OPFOR)
    /// ... and past them, the gene worm's clouds' own places: its spit,
    /// a cloud a tenth of a second for two, all in the air as the game's
    /// are. Nothing else goes there, and no save keeps them: a cloud is
    /// gone in a second or so (HlSaveState.hpp).
    inline constexpr int kCloudShots = 16;
#else
    inline constexpr int kCloudShots = 0;
#endif
    inline constexpr int kMaxProjectiles = kShotsKept + kCloudShots;

    /// A piece of something that has come apart: one sub-model of a gib
    /// model (the game's hgibs, agibs, woodgibs ...), thrown, tumbling,
    /// bouncing, lying, and gone after a while. Seen only: it is in nobody's
    /// way.
    struct Gib
    {
        bool active = false;
        bool resting = false;
        std::uint16_t model = 0; ///< into the map's ModelRefs
        std::uint8_t body = 0;   ///< which piece of it
        fx pos[3] = {0, 0, 0};
        fx velocity[3] = {0, 0, 0};
        std::uint16_t yaw = 0, pitch = 0; ///< how it is turned
        std::int16_t spin = 0;            ///< ... and turns, 65536ths of a circle a millisecond
        std::int32_t leftMs = 0;
    };
    /// How many there may be at once: all of these on a DSi, half on a DS
    /// (ActorWorld::gibLimit).
    inline constexpr int kMaxGibs = 32;

    /// A mark left on a wall: a bullet's hole, blood, the scorch of a
    /// blast, the cracks in glass that has been shot (the game's decals:
    /// HlUi.hpp says which picture each is). `at` is in the world, or --
    /// for one on a brush, which moves with it and goes when it does --
    /// from the brush's place.
    struct Decal
    {
        bool active = false;
        std::uint8_t picture = 0;
        std::uint8_t half = 4;  ///< units from its middle to its edge
        std::uint8_t turn = 0;  ///< quarter turns, so that no two look alike (low two bits); kDecalTheMaps
        std::int16_t brush = -1;
        std::uint16_t colour = 0;
        fx at[3] = {0, 0, 0};
        fx normal[3] = {0, 0, kFxOne}; ///< Q12: the way the wall faces
        /// Until it is gone (its last second it fades). A crack lasts as
        /// long as its pane.
        std::int32_t leftMs = 0;
    };
    /// Decal::turn: a mark the map put there (an infodecal), never given up
    /// to one a fight leaves.
    inline constexpr std::uint8_t kDecalTheMaps = 0x80;
    /// Marks of one kind are one family: a new one that covers most of one
    /// of its family takes that one's place (decalAdd). Holes 0, red blood
    /// 5, an alien's 8, glass cracked 9, soot 10, spit 12; the map's own 30
    /// and its signs 31.
    constexpr int decalFamily(std::uint8_t picture)
    {
        return picture == kDecalSign                ? 31
               : picture >= kDecalMapFirst          ? 30
               : picture <= kDecalProof             ? 0
               : picture < kDecalAlien              ? 5
               : picture < kDecalScorch             ? 8
               : picture < kDecalSpit               ? 10
               : picture < kDecalCrack              ? 12
                                                    : 9;
    }
    /// How long each lasts (ms): holes a third of a minute, the rest two
    /// thirds. (The game's never go: a memory's choice -- docs/TECHNICAL.md,
    /// "Marks on walls".)
    constexpr std::int32_t decalLife(std::uint8_t picture)
    {
        return decalFamily(picture) == 0 ? 20000 : 40000;
    }
    /// (All of these on a DSi; ActorWorld::decalLimit of them on a DS.)
    inline constexpr int kMaxDecals = 64;

    /// A small thing thrown, tumbling, falling and soon gone, that is
    /// nothing but seen: a shard of what has been broken (a patch of its
    /// own texture), a spent casing, a soda can.
    struct Piece
    {
        std::uint8_t kind = 0;   ///< kPiece*; 0: none
        std::uint8_t half = 2;   ///< units from its middle to its edge
        std::uint8_t alpha = 31; ///< how solid it is drawn (glass is not)
        /// How many times it has landed (the low two bits: pieceLanded);
        /// and above them a shard's what it was broken off (a breakable's
        /// material, and one), for the sound of its landing.
        std::uint8_t bounces = 0;
        std::uint16_t texture = 0xFFFF; ///< kPieceShard: into the level's Textures
        std::uint8_t s = 0, t = 0;      ///< ... and where in it its patch is, in eighths
        std::uint16_t colour = 0x7FFF;
        std::uint16_t spin = 0;         ///< how it is turned, and how fast it turns
        std::int16_t spinRate = 0;      ///< 65536ths of a turn a millisecond
        std::int16_t weight = 256;      ///< how gravity takes it (256: as anything; less: it drifts)
        fx pos[3] = {0, 0, 0};
        fx velocity[3] = {0, 0, 0};
        std::int32_t leftMs = 0;
    };
    /// How many times a piece has landed: 2, it lies.
    constexpr int pieceLanded(const Piece &piece) { return piece.bounces & 3; }
    /// What a shard was broken off (a breakable's material), or -1.
    constexpr int pieceMaterial(const Piece &piece) { return (piece.bounces >> 4) - 1; }
    inline constexpr std::uint8_t kPieceShard = 1;
    // (2: free. Specks off a wall were drawn as flat triangles, which the
    // game has not got.)
    inline constexpr std::uint8_t kPieceShell = 3; ///< brass (models/shell.mdl); it rings once as it lands
    inline constexpr std::uint8_t kPieceShotShell = 4; ///< a shotgun's (models/shotgunshell.mdl); it rings too
    inline constexpr std::uint8_t kPieceCan = 5;       ///< a soda can out of its machine (plain, in `colour`)
#if HLDS_WITH(OPFOR)
    /// Opposing Force's M249's: its case and its belt's link, by turns
    /// (models/saw_shell.mdl, saw_link.mdl); each rings as brass does.
    inline constexpr std::uint8_t kPieceSawShell = 6;
    inline constexpr std::uint8_t kPieceSawLink = 7;
#endif
    inline constexpr int kMaxPieces = 64;

    /// What something breaks into looks like, by what it is made of (the
    /// game's func_breakable materials: 0 glass, 1 wood, 2 metal, 3 flesh, 4
    /// cinder block, 5 ceiling tile, 6 computer, 7 the glass that never
    /// breaks, 8 rock): how big a piece is, how solid it is drawn (glass is
    /// half see-through, as the game draws it), and how it falls (256 as
    /// anything; the game's pieces fall at half that, a ceiling tile's
    /// drift).
    struct BreakStyle
    {
        std::uint8_t half, alpha;
        std::int16_t weight;
    };
    inline constexpr BreakStyle breakStyle(int material)
    {
        switch (material)
        {
        case 0:
        case 7:  return {3, 16, 128}; // glass
        case 5:  return {4, 31, 110}; // ceiling tiles
        case 6:  return {3, 31, 128}; // a computer
        default: return {4, 31, 128}; // wood, metal, cinder block, rock, flesh
        }
    }

    /// Something seen for a moment, that is nothing but seen: an alien
    /// slave's bolt (from `a` to `b`), a burst (at `a`, `size` units across
    /// at its widest). Whoever draws the frame draws these.
    struct Effect
    {
        std::uint8_t kind = 0; ///< kEffect*; 0 = none
        fx a[3] = {0, 0, 0};
        fx b[3] = {0, 0, 0};
        std::int16_t size = 0;
        std::int16_t leftMs = 0;
        std::int16_t wholeMs = 0;
        /// For kEffectSprite: which of the map's sprites (played through
        /// once over its moment), and its colour (RGB555; 0x7FFF: its own).
        std::uint16_t sprite = 0xFFFF;
        std::uint16_t colour = 0x7FFF;
    };
    inline constexpr std::uint8_t kEffectBolt = 1;
    inline constexpr std::uint8_t kEffectBurst = 2; ///< an explosion
    inline constexpr std::uint8_t kEffectRing = 3;  ///< a houndeye's blast
    inline constexpr std::uint8_t kEffectSplat = 4; ///< spit landing
    inline constexpr std::uint8_t kEffectTracer = 5; ///< a round's line, from `a` to `b`
    inline constexpr std::uint8_t kEffectMuzzle = 6; ///< the flash at a gun's end
    inline constexpr std::uint8_t kEffectBlood = 7;  ///< where a shot lands on what bleeds (`size`: 1 if it bleeds yellow)
    /// A sprite of the map's, `size` units across (negative: sixteenths of
    /// the sprite's own size), going from `a` to `b` over its moment.
    inline constexpr std::uint8_t kEffectSprite = 8;
    /// A beam from `a` to `b`, `size` units wide, in `colour` (the gauss's,
    /// the egon's).
    inline constexpr std::uint8_t kEffectBeam = 9;
    /// An egon's beam, from its muzzle `a` to where it lands `b`, kept for
    /// as long as it fires (egonBeam): `size` says whose (kEgonMine, or
    /// 1 + a player of a match), `sprite` how long it has fired, in ms.
    inline constexpr std::uint8_t kEffectEgon = 10;
    /// Smoke (smokeAt): CommonSprite::Smoke played through once while it
    /// rises from `a` to `b`, `size` tenths of the sprite's own size, in
    /// `colour`; nothing is seen for its first `sprite` ms.
    inline constexpr std::uint8_t kEffectSmoke = 11;
    /// A glow left where something hot struck (the gauss's: the game's
    /// hotglow.spr, render mode glow, of a size in the world): at `a`,
    /// `size` units either way, `sprite` how bright (1..31), in `colour`;
    /// whole until its last two seconds, then fading out (the game's
    /// FTENT_FADEOUT, at its fade speed of 0.5).
    inline constexpr std::uint8_t kEffectGlow = 12;
    inline constexpr int kGlowFadeMs = 2000;
    /// The gauss's: hotglow.spr is 64 units across at its scale of 1, and
    /// orange ((255, 123, 0) at its brightest).
    inline constexpr int kGaussGlowHalf = 32;
    inline constexpr std::uint16_t kGaussGlowColour = 31 | 15 << 5;
    /// Sparks (sparksAdd): something thrown from `a` that throws a spray of
    /// streaks of light every tenth of a second for its first `sprite`
    /// tenths, each falling and fading within kSparkStreakMs; `colour` is
    /// the seed it is all drawn from. How it is thrown (`size`): kSparksLoose,
    /// the game's TE_SPARKS, or kSparksShower, a spark_shower. Its way is the
    /// drawing's to work out (EffectDraw: to the first wall in it, which
    /// stops it, where the game's bounces off), as it is first drawn: `b`
    /// then is where it stops, and `size` the ms it takes to get there.
    inline constexpr std::uint8_t kEffectSparks = 13;
    inline constexpr int kSparkStreakMs = 500;
    inline constexpr std::int16_t kSparksLoose = -1, kSparksShower = -2;
    /// The barnacle grapple's tongue (Opposing Force's), from the hand that
    /// holds it to its tip at `a` (`b`: the eyes it went from, for whether
    /// it is seen), kept for as long as it is out (grappleTongue).
    inline constexpr std::uint8_t kEffectTongue = 14;
    /// The dark grit a round throws off what it strikes (the game's bullet
    /// impact particles): from `a`, for kGritMs; `colour` is the seed each
    /// grain's way is drawn from (gritGrain). How many are seen is the
    /// drawing's: as many as the game throws for the distance it is seen
    /// from (gritCount).
    inline constexpr std::uint8_t kEffectGrit = 15;
    inline constexpr int kGritMs = 500;
    inline constexpr int kEgonMine = 0;
    /// How long a beam is still seen once nothing keeps it.
    inline constexpr int kEgonLingerMs = 80;
    /// (All of these on a DSi, half on a DS: ActorWorld::effectLimit.)
    inline constexpr int kMaxEffects = 48;

    // ------------------------------------------------------------- thinking
    //
    // What the actors work out that takes long -- a way to somewhere -- can
    // be worked out outside the frame: asked for in one tick, done while the console would otherwise
    // wait for the screen (a worker of the 3D engine's: source/game/Think.cpp),
    // and taken up in a later tick. HlThink.hpp does the work; here is only
    // where it is asked for and left. Nothing of it is saved: an actor
    // loaded from a save simply asks again.

    inline constexpr std::uint8_t kThinkPlan = 1;  ///< walkPlan: where to make for next
    inline constexpr std::uint8_t kThinkDetour = 2; ///< walkTriangulate: a way round what is in the way
    /// walkLookRound: a wall ahead on its way, seen coming, and a way round
    /// it (it goes on walking meanwhile).
    inline constexpr std::uint8_t kThinkLook = 3;
    /// FindCover's search over the nodes: one the threat (at `at`, its eyes
    /// out[0] above) has no line to, `least`..`reach` off, from the node
    /// `basis` on (the world's m_iLastCoverSearch). Answer: the node
    /// (goalNode, -1 none) and where the next search goes on from (fromNode).
    inline constexpr std::uint8_t kThinkCover = 4;
    /// BuildNearestRoute's: a node it can get to that sees the threat (at
    /// `at`, eyes out[0] above) from its own eyes (out[1]), `least`..`reach`
    /// from it. Answered as kThinkCover is.
    inline constexpr std::uint8_t kThinkNearRoute = 5;
    /// A scripted walk's way (walkScriptWay): from where it was (asked in
    /// out[], the node it was on in `basis`) to `at`, `reach` as walkPlan's;
    /// `least` 1 to look round what stands in it if there is no plan.
    /// Taken up a fixed number of frames after it is asked, worked out by
    /// then or not (scriptTick).
    inline constexpr std::uint8_t kThinkScript = 6;
    inline constexpr int kThinkKinds = 7; ///< (0, no question, and the six)

    /// How soon a question is worked out, of those waiting (ThinkSlot::band):
    /// a fight's first, then a walk's, then a walk to a mark.
    inline constexpr std::uint8_t kThinkBandIdle = 0;
    inline constexpr std::uint8_t kThinkBandWalk = 1;
    inline constexpr std::uint8_t kThinkBandFight = 2;
    /// Every so many questions the worker takes the next in turn, whatever
    /// its band, so that none waits for ever behind a fight.
    inline constexpr int kThinkTurnEvery = 4;

    inline constexpr std::uint8_t kThinkFree = 0;
    inline constexpr std::uint8_t kThinkAsked = 1;
    inline constexpr std::uint8_t kThinkWorking = 2;
    inline constexpr std::uint8_t kThinkDone = 3;

    /// One actor's question, and its answer.
    struct ThinkSlot
    {
        std::uint8_t kind = 0;
        std::uint8_t state = kThinkFree;
        /// How many of the asker's thinks have gone by with it asked and not
        /// yet taken up by the worker (it then works it out itself).
        std::uint8_t waited = 0;
        std::uint8_t band = kThinkBandWalk; ///< kThinkBand*
        // Asked: where to, or from what; how (crouched or not, how far a
        // straight walk is looked for, how near cover may be); and where the
        // actor was on its way (an answer to an older question is not taken).
        fx at[3] = {0, 0, 0};
        std::int16_t small = 0;
        std::int16_t reach = 0;
        std::int16_t least = 0;
        std::int16_t basis = -1;
        // Found.
        bool found = false;
        fx out[3] = {0, 0, 0};
        std::int16_t goalNode = -1;
        std::int16_t fromNode = -1;
        std::int16_t door = -1; ///< a shut door on the way, to be asked to open (a brush)
        /// The frame it was asked in (ThinkQueue::frame): how long its answer
        /// took, when taken up (thinkTaken).
        std::uint32_t askedFrame = 0;
    };

    /// The questions of all of them. `deferred`: asked and answered later
    /// (the console); otherwise every question is answered as it is asked,
    /// as it always was (the host's tests, and before the worker is up).
    struct ThinkQueue
    {
        ThinkSlot *slots = nullptr;
        int count = 0;
        bool deferred = false;
        /// Set while a map is being left: whatever is being worked out is
        /// finished at once, without stopping for the frame, and thrown away.
        volatile bool abort = false;
        int next = 0; ///< where the worker looks for the next question
        int picks = 0; ///< questions taken up, for kThinkTurnEvery
        /// A DSi's monsters take a worker's answer up the moment it is in,
        /// not at their next think (the engine sets it with the worker; not
        /// saved). They look no further for it than the game's do: its
        /// limits are a DSi's too (ways round, a straight walk, the nearest
        /// nodes, a wall seen coming).
        bool answersAtOnce = false;
        /// Frames gone by since the map was set up (monstersTick), and how
        /// long the answers took, asked to taken up -- for perf.txt, which
        /// reads and clears them (thinkTaken, ThinkWaits).
        std::uint32_t frame = 0;
        std::uint32_t taken = 0;       ///< answers taken up
        std::uint32_t takenFrames = 0; ///< ... the frames they took, in all
        std::uint32_t longest = 0;     ///< ... the longest
        /// ... and the same by kind (kThink*): answers, frames, longest.
        std::uint32_t takenOf[kThinkKinds] = {};
        std::uint32_t framesOf[kThinkKinds] = {};
        std::uint32_t longestOf[kThinkKinds] = {};
        std::uint32_t dropped = 0;     ///< answers to a walk's plan from where it no longer was
        std::uint32_t gaveUp = 0;      ///< questions not taken up in time: the asker worked them out
        /// Told of each question asked (the engine's: it wakes the worker,
        /// which otherwise sleeps); none on the host.
        void (*posted)() = nullptr;
    };

    /// A question asked: when -- and the worker woken for it.
    inline void thinkAsked(const ThinkQueue &q, ThinkSlot &slot)
    {
        slot.askedFrame = q.frame;
        if (q.posted != nullptr)
            q.posted();
    }
    /// Its answer taken up: how long it took, for perf.txt.
    inline void thinkTaken(ThinkQueue &q, const ThinkSlot &slot)
    {
        const std::uint32_t wait = q.frame - slot.askedFrame;
        ++q.taken;
        q.takenFrames += wait;
        if (wait > q.longest)
            q.longest = wait;
        const int kind = slot.kind < kThinkKinds ? slot.kind : 0;
        ++q.takenOf[kind];
        q.framesOf[kind] += wait;
        if (wait > q.longestOf[kind])
            q.longestOf[kind] = wait;
    }

    /// Where long work stops a moment for the frame (the console's worker
    /// sets it; null: never).
    inline void (*thinkYield)() = nullptr;
    /// Called every so often in a long loop: every `every` calls, a stop.
    inline void thinkPoint(int &counter, int every)
    {
#ifdef HLDS_CHILD
        // (The Download Play child has no worker: nothing ever stops.)
        (void)counter, (void)every;
#else
        if (thinkYield != nullptr && ++counter >= every)
        {
            counter = 0;
            thinkYield();
        }
#endif
    }

    struct AiWorld; // (HlAi.hpp)

    /// The models this map's breakables come apart into (breakGibRef), and
    /// what each is of (a breakable's material): how its pieces sound as
    /// they land, and whether they are see-through (glass). Found as the map
    /// is made (breakGibsFind); not saved.
    inline constexpr int kMaxBreakGibs = 12;
    struct BreakGibs
    {
        int count = 0;
        std::uint16_t model[kMaxBreakGibs] = {};
        std::uint8_t material[kMaxBreakGibs] = {};
    };
    inline void breakGibsFind(BreakGibs &out, const LogicRecord *records, int recordCount, int modelCount)
    {
        out.count = 0;
        for (int i = 0; i < recordCount; ++i)
        {
            const LogicRecord &record = records[i];
            if (record.kind != static_cast<std::uint8_t>(LogicKind::Breakable) &&
                record.kind != static_cast<std::uint8_t>(LogicKind::Pushable))
                continue;
            const int m = breakGibRef(record);
            if (m < 0 || m >= modelCount)
                continue;
            bool known = false;
            for (int k = 0; k < out.count && !known; ++k)
                known = out.model[k] == m;
            if (known || out.count == kMaxBreakGibs)
                continue;
            out.model[out.count] = static_cast<std::uint16_t>(m);
            out.material[out.count++] = static_cast<std::uint8_t>(breakMaterial(record));
        }
    }
    inline void aiShotBorn(AiWorld &ai, int slot); // (HlAi.hpp)

    /// The actors of the loaded map and the models they are made of.
    struct ActorWorld
    {
        ActorState *states = nullptr;
        int count = 0;              ///< the map's own, then kMaxVisitors spare
        const ModelView *models = nullptr; ///< by ModelRefs index; header null if not loaded
        int modelCount = 0;
        /// The collision's copy: one box per state (MoveWorld::boxes).
        SolidBox *boxes = nullptr;
        /// How the map starts each of them (the first `recordCount`): what a
        /// monstermaker sets one of its own back to.
        const ActorRecord *records = nullptr;
        int recordCount = 0;
        const std::uint32_t *nameHashes = nullptr;
        /// Where something that walks may stand, and the ways between
        /// (HlLevel.hpp, PathLink). May be none.
        const PathNode *nodes = nullptr;
        const PathLink *links = nullptr;
        int nodeCount = 0;
        int linkCount = 0;
        /// How each link is just now, a byte a link (kLink*), kept by the
        /// logic, which knows the doors; null: all of them are open.
        std::uint8_t *linkShut = nullptr;
        /// What is being thought out for them outside the frame (not saved:
        /// a pointer). Null: everything is worked out as it is asked.
        ThinkQueue *think = nullptr;
        /// What the monsters think, hear and remember (HlAi.hpp; not saved: a
        /// pointer). Null: they do not think.
        AiWorld *ai = nullptr;
        /// The doors those who walk have asked to have opened since the
        /// logic last looked (brush indices): it opens them.
        std::uint16_t doorWanted[4] = {};
        int doorsWanted = 0;
        std::uint32_t seed = 12345; ///< what little chance there is in a fight
        std::int32_t hurtLookMs = 0; ///< until the places that hurt are next looked at (HlMonsters.hpp)
        /// Set by what happens to the player's things this tick (kGot*): the
        /// caller shows it, and clears it.
        std::uint32_t got = 0;
        /// A game between consoles (HlNetGame.hpp): what lies about is
        /// everybody's. Touching something does not take it: it is noted
        /// in `wanted` (the actor; -1 none; -2 one has been asked for and
        /// no other is noted yet), and whoever runs the game says who has
        /// it.
        bool shared = false;
        std::int16_t wanted = -1;
        Projectile shots[kMaxProjectiles];
        Effect effects[kMaxEffects];
        Gib gibs[kMaxGibs];
        Decal decals[kMaxDecals];
        /// Which of the map's marks each is (its record, plus 1; 0: none):
        /// a mark still on its wall is not looked for again (marksNear).
        std::int16_t decalRecord[kMaxDecals] = {};
        int decalLimit = 24;
        int decalNext = 0; ///< (no longer used: marks give way by worth, decalAdd; kept for saves)
        Piece pieces[kMaxPieces];
        int pieceLimit = 24;
        /// How long the small things and the marks last, of what they are
        /// made to (a hundredth each): a DSi keeps them longer.
        int lifePercent = 100;
        int markLifePercent = 100;
        int gibLimit = kMaxGibs / 2;
        int shotLimit = kShotsKept / 2;
        int effectLimit = kMaxEffects / 2;
        /// Something loud enough to turn a head (a shot, a blast): where,
        /// and for how much longer it counts as just heard.
        fx noise[3] = {0, 0, 0};
        std::int32_t noiseMs = 0;
        /// Where the player is (kept each tick, for what is not told).
        fx foe[3] = {0, 0, 0};
        /// Until any soldier may speak again (they do not talk over each
        /// other), and which question one has asked that wants an answer
        /// (0: none; 1: "check in"; 2: any other).
        std::int32_t speakMs = 0;
        std::uint8_t asked = 0;
        /// The models a person and an alien come apart into (into `models`),
        /// or -1 where the map has not got them: then they do not come apart.
        std::int16_t humanGibs = -1, alienGibs = -1;
#if HLDS_WITH(OPFOR)
        /// ... and those a voltigore bursts into (vgibs): found again with
        /// the map, so no part of a save (one from before reads the same).
        Unsaved<std::int16_t> voltigoreGibs{-1};
        /// A map cooked before format 144: its soldiers of the player's side
        /// count their guns as hgrunt_opfor.mdl's group did not (none, MP5,
        /// shotgun, SAW), and not as it does (MP5, shotgun, SAW, none). Set
        /// with the map, so no part of a save: a save's state lays over the
        /// very map it was of.
        Unsaved<bool> oldAllyGuns{};
#endif
        /// ... and those of what breaks (not saved: a pointer). Null: none.
        const BreakGibs *breakGibs = nullptr;
    };

    /// Whether this map's monsters take a worker's answer up the moment it
    /// is in: a DSi's (ThinkQueue::answersAtOnce).
#ifdef HLDS_CHILD
    // (Never in the Download Play child, which has no worker.)
    inline constexpr bool answersAtOnce(const ActorWorld &) { return false; }
#else
    inline bool answersAtOnce(const ActorWorld &a) { return a.think != nullptr && a.think->answersAtOnce; }
#endif

    inline const ModelView *actorModel(const ActorWorld &a, const ActorState &actor)
    {
        if (actor.model >= a.modelCount || a.models == nullptr ||
            a.models[actor.model].header == nullptr)
            return nullptr;
        return &a.models[actor.model];
    }

    /// Start `actor` on the clip called `clip` (a nameHash; 0 or unknown:
    /// leave it on what it is doing and say so).
    inline bool actorPlay(const ActorWorld &a, ActorState &actor, std::uint32_t clip, bool once)
    {
        const ModelView *model = actorModel(a, actor);
        const int index = (model != nullptr && clip != 0) ? model->findClip(clip) : -1;
        if (index < 0)
            return false;
        actor.clip = static_cast<std::int16_t>(index);
        actor.frame = 0;
        actor.once = once;
        actor.finished = false;
        actor.frozen = false;
        return true;
    }

    /// What the actor's model has its bone controllers set to (poseModel's
    /// `controls`): how far a barnacle's tongue is out, to the nearest unit;
    /// which way a turret's gun is turned from the way the turret faces, and
    /// how far up (the game's signs: a turret on a ceiling is upside down,
    /// and both go the other way). False if they are all at rest.
    inline bool actorControls(const ActorState &actor, std::int32_t *controls)
    {
        for (int i = 0; i < kModelControls; ++i)
            controls[i] = 0; // (the mouth too: whoever draws sets it, from what is heard)
        // One of the people's head, turned to whom he talks to (HlAiTalk.hpp).
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Scientist) ||
            actor.kind == static_cast<std::uint8_t>(ActorKind::Guard) ||
            isOpForIn(actor.kind, kOpForTalkers) ||
            actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter) ||
            actor.kind == static_cast<std::uint8_t>(ActorKind::Gman) ||
            (actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) && (actor.flags & kActorHeadTurns)))
        {
            controls[0] = static_cast<std::int16_t>(actor.aimYaw);
            return controls[0] != 0;
        }
        if (isTurret(actor.kind))
        {
            const bool ceiling = (actor.flags & kActorCeiling) != 0;
            controls[0] = ceiling ? actor.yaw - actor.aimYaw : actor.aimYaw - actor.yaw;
            controls[1] = ceiling ? actor.aimPitch : -actor.aimPitch;
            return true;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Apache))
        {
            // Its gun, turned and tipped (HlMilitary.hpp).
            controls[0] = static_cast<std::int16_t>(actor.aimYaw);
            controls[1] = static_cast<std::int16_t>(actor.aimPitch);
            return controls[0] != 0 || controls[1] != 0;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Gargantua))
        {
            // Its arms turned to its flames' aim (FlameControls: m_flameY,
            // m_flameX; the model's pitch is the way HlAliens.hpp keeps it,
            // down positive).
            controls[0] = static_cast<std::int16_t>(actor.aimYaw);
            controls[1] = static_cast<std::int16_t>(actor.aimPitch);
            return controls[0] != 0 || controls[1] != 0;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Ichthyosaur))
        {
            // Its tail, against its turn (the game's yaw_adj / 4).
            controls[0] = -(static_cast<std::int16_t>(actor.wantYaw) / 4);
            return controls[0] != 0;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Osprey))
        {
            // Its rotors, tipped from up (0) to forward (a quarter turn
            // down) as it gathers speed.
            controls[0] = actor.aimPitch;
            return controls[0] != 0;
        }
#if HLDS_WITH(DECAY)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::FocusEmitter))
        {
            // Its lens, turned and tipped (HlDecay.hpp).
            controls[0] = static_cast<std::int16_t>(actor.aimYaw);
            controls[1] = static_cast<std::int16_t>(actor.aimPitch);
            return controls[0] != 0 || controls[1] != 0;
        }
        if (const PosePart part = posePart(actor); part != PosePart::None)
        {
            // (HlDecayUnits.hpp: an arm turned; the suit's two rings, one
            // each way; the tank sunk.)
            if (part == PosePart::HealthArm)
                controls[0] = actor.aimYaw;
            else if (part == PosePart::Tank)
                controls[0] = actor.reach;
            else if (part == PosePart::SuitArm)
            {
                controls[1] = actor.wantPitch;
                controls[2] = -actor.wantPitch;
                controls[3] = actor.aimYaw;
            }
            return controls[0] != 0 || controls[1] != 0 || controls[3] != 0;
        }
#endif
#if HLDS_WITH(OPFOR)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Mortar))
        {
            // Its gun tipped up and turned (HlOpforMortar.hpp).
            controls[0] = actor.aimPitch;
            controls[1] = actor.aimYaw;
            return true;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::GeneWorm))
        {
            // The gene worm's head turned to its enemy (HlOpforBoss.hpp).
            controls[0] = actor.wantYaw;
            return controls[0] != 0;
        }
        if (isOpForIn(actor.kind, kOpForBeasts))
        {
            // The pit worm's head turned (the game's controller 0 the other
            // way) and tipped, and its body turned (HlOpforBoss.hpp).
            controls[0] = -actor.wantYaw;
            controls[1] = actor.aimPitch;
            controls[2] = actor.aimYaw;
            return controls[0] != 0 || controls[1] != 0 || controls[2] != 0;
        }
#endif
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Barnacle))
        {
            // Its tongue let down to `reach`: the slide is what is added to
            // the length its bones already have (kBarnacleTongueBones -- what
            // the game's -100 makes up for), so that the tip is where it
            // grabs.
            const fx slide = actor.reach > kBarnacleTongueBones ? actor.reach - kBarnacleTongueBones : 0;
            controls[0] = -(slide & ~(kFxOne - 1));
            return true;
        }
        return false;
    }

    /// How it is tipped besides the way it faces, for what swims and flies
    /// that way (65536 to the circle: nose up, and rolled): false for the
    /// rest, which are turned about the upright alone.
    inline bool actorTilt(const ActorState &actor, std::int32_t &pitch, std::int32_t &roll)
    {
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Ichthyosaur))
        {
            pitch = actor.aimPitch;
            roll = actor.aimYaw;
            return true;
        }
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Apache) ||
            actor.kind == static_cast<std::uint8_t>(ActorKind::Boid))
        {
            pitch = actor.wantPitch;
            roll = actor.wantYaw;
            return true;
        }
        if (isOpForIn(actor.kind, kOpForPlants))
        {
            // (On a wall, or under a ceiling: its spawn's 90 degrees off the
            // map's pitch.)
            pitch = actor.aimPitch;
            roll = 0;
            return true;
        }
        return false;
    }

    /// How its model is turned in the world, as it is drawn: a matrix
    /// whose columns are the model's forward, left and up (Q12, row by
    /// row). About the upright the way it faces; swimming or flying, nosed
    /// up or down and rolled too (actorTilt); hung from a ceiling, turned
    /// over about the way it faces (the game's half turn of pitch, and of
    /// yaw to make up for it).
    inline void actorOrientation(const ActorState &actor, fx *turn)
    {
        fx sine, cosine;
        fxSinCos(actor.yaw, sine, cosine);
        if (actorHungOver(actor.kind, actor.flags))
        {
            const fx over[9] = {cosine, sine, 0, sine, -cosine, 0, 0, 0, -kFxOne};
            for (int k = 0; k < 9; ++k)
                turn[k] = over[k];
            return;
        }
        const fx flat[9] = {cosine, -sine, 0, sine, cosine, 0, 0, 0, kFxOne};
        for (int k = 0; k < 9; ++k)
            turn[k] = flat[k];
        std::int32_t tiltPitch = 0, tiltRoll = 0;
        if (!actorTilt(actor, tiltPitch, tiltRoll))
            return;
        fx sp, cp, sr, cr;
        fxSinCos(static_cast<std::uint16_t>(tiltPitch), sp, cp);
        fxSinCos(static_cast<std::uint16_t>(tiltRoll), sr, cr);
        // (Sines and cosines, and products of them: all 16-bit.)
        const fx forward[3] = {fxMulShort(cp, cosine), fxMulShort(cp, sine), sp};
        const fx left0[3] = {-sine, cosine, 0};
        const fx up0[3] = {-fxMulShort(sp, cosine), -fxMulShort(sp, sine), cp};
        for (int r = 0; r < 3; ++r)
        {
            turn[r * 3 + 0] = forward[r];
            turn[r * 3 + 1] = fxMulShort(left0[r], cr) + fxMulShort(up0[r], sr);
            turn[r * 3 + 2] = fxMulShort(up0[r], cr) - fxMulShort(left0[r], sr);
        }
    }

    /// Back to what it does when nothing directs it.
    inline void actorRest(ActorState &actor)
    {
        actor.clip = actor.restClip;
        actor.frame = 0;
        // (Someone sitting plays each of his ways of sitting through, then
        // takes up another: actorAdvance.)
        actor.once = actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter);
        actor.finished = false;
        actor.frozen = (actor.kind == static_cast<std::uint8_t>(ActorKind::Pose) && !poseMoves(actor)) ||
                       actor.kind == static_cast<std::uint8_t>(ActorKind::Furniture);
    }

    /// How much of a hologram is drawn (of 255), `along` units ahead of the
    /// eye along the view, as the game's CL_FxBlend has it: all of its 180
    /// up to 100 units, none at 500, and none behind the eye; give or take
    /// `noise` (-32..31), new each frame.
    inline int hologramBlend(int along, int noise)
    {
        if (along <= 0)
            return 0;
        int blend = along <= 100 ? 180 : 180 * (500 - along) / 400;
        blend += noise;
        return blend < 0 ? 0 : (blend > 255 ? 255 : blend);
    }

    /// The first clip of `model` that is for `activity` (its ModelClip flags,
    /// kClipActivityShift); -1 if none is.
    inline int clipOfActivity(const ModelView &model, std::uint8_t activity)
    {
        for (int c = 0; c < model.header->clipCount; ++c)
        {
            if (((model.clips[c].flags >> kClipActivityShift) & 0xFF) == activity)
                return c;
        }
        return -1;
    }

    /// The game's ACT_IDLE (HlAi.hpp's kActIdle: HlXen.hpp checks they agree).
    inline constexpr std::uint8_t kXenIdleActivity = 1;
    /// The game's ACT_WALK and ACT_RUN (HlAi.hpp's kActWalk and kActRun:
    /// HlXen.hpp checks they agree).
    inline constexpr std::uint8_t kMoveWalkActivity = 3;
    inline constexpr std::uint8_t kMoveRunActivity = 4;

    /// The clip a scripted walk (or run) plays, and goes at the pace of: as
    /// the game asks it, by activity, the model's first for walking
    /// (running); the one called "walk" ("run") in a model that does not
    /// say. (By name alone, an alien slave -- "walk1", "run1" -- or a grunt
    /// walking glided with neither, at the 60 or 270 units a second of no
    /// clip: a slave ran half as fast again as the game's, 172.)
    inline std::uint32_t actorMoveClip(const ModelView *model, bool run)
    {
        // (A DS sent the game, at its room's end, by name alone.)
        const int c = fullGuest() && model != nullptr
                          ? clipOfActivity(*model, run ? kMoveRunActivity : kMoveWalkActivity)
                          : -1;
        if (c >= 0)
            return model->clips[c].name;
        return nameHash(run ? "run" : "walk");
    }

    /// A plant of Xen as the map starts it: somewhere in its sway, at a
    /// pace of its own (0.7 to 1.4 of its clip's), as the game starts them
    /// at random -- the same each time here. A light shines.
    inline void xenStart(ActorState &actor, const ModelView &model, int index)
    {
        std::uint32_t roll = static_cast<std::uint32_t>(index) * 2654435761u ^
                             static_cast<std::uint32_t>(actor.pos[0] ^ (actor.pos[1] << 3));
        roll = roll * 1664525u + 1013904223u;
        const auto plant = static_cast<XenPlant>(actor.item);
        if (plant == XenPlant::Tree || plant == XenPlant::Light)
        {
            const int idle = clipOfActivity(model, kXenIdleActivity);
            if (idle >= 0)
                actor.clip = actor.restClip = static_cast<std::int16_t>(idle);
        }
        actor.frozen = false;
        actor.once = false;
        actor.attack = 0;
        actor.cooldownMs = 0;
        actor.reach = plant == XenPlant::Light ? 255 : 0;
        if (actor.clip >= 0 && actor.clip < model.header->clipCount && model.clips[actor.clip].frameCount > 1)
            actor.frame = ((roll >> 8) % (model.clips[actor.clip].frameCount - 1u)) << 8;
        actor.speed = static_cast<fx>(179 + (roll >> 20) % 180);
    }

    /// A point let fall from `pos` (HlWalk.hpp, which knows about lines):
    /// onto the world or a brush under it, at most `down` lower. False, and
    /// nothing moved, if it starts inside something or nothing is there.
    inline bool pointToFloor(const MoveWorld &world, fx *pos, fx down);
    /// Something put down (a dead man's gun, what a crate held): to the
    /// floor at once, as the game drops it -- or, with none within `down`,
    /// let fall from there (itemFall), not left in the air.
    inline void itemToFloor(const MoveWorld &world, ActorState &item, fx down)
    {
        if (pointToFloor(world, item.pos, down))
            return;
        item.airborne = true;
        item.velocity[0] = item.velocity[1] = item.velocity[2] = 0;
        item.groundMover = -1;
    }

    /// The five ways a scientist sits, in the order the game has them, and
    /// which he takes up after one is done: mostly plain sitting, as there.
    inline std::uint32_t sittingClip(int which)
    {
        static const char *const kNames[] = {"sitlookleft", "sitlookright", "sitscared", "sitting2",
                                             "sitting3"};
        return nameHash(kNames[which < 0 || which > 4 ? 4 : which]);
    }
    /// Which way of sitting comes next for `actor`: by chance, from his
    /// own count of them -- which is his, and goes into a save with him
    /// (nothing the game does by chance is kept anywhere but in its state).
    inline int sittingNext(ActorState &actor)
    {
        ++actor.struck;
        std::uint32_t roll = (static_cast<std::uint32_t>(actor.pos[0]) ^ (static_cast<std::uint32_t>(actor.pos[1]) << 7)) +
                             actor.struck * 2654435761u;
        roll = roll * 1664525u + 1013904223u;
        const int of = static_cast<int>((roll >> 16) % 100);
        return of < 40 ? 4 : (of < 50 ? 0 : (of < 60 ? 1 : (of < 80 ? 3 : 2)));
    }

    /// The game's own size for a kind of monster or person (UTIL_SetSize in
    /// its Spawn): half its width and its height, whole units. False for a
    /// prop (its model's box, actorPlaceBox) and for those whose box is
    /// not a box on the floor (a barnacle's hangs, a flier's or a boss's is
    /// its own): they keep the one they have.
#if HLDS_WITH(OPFOR)
    /// actorGameSize's Opposing Force kinds, apart: in the hot copy of it
    /// (actorPlaceBox, in ITCM) their cases would stretch the switch's
    /// table over every kind after the game's own.
    [[gnu::noinline]] inline bool actorGameSizeOpFor(std::uint8_t kind, int &half, int &height)
    {
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Otis:
        case ActorKind::GruntAlly:
        case ActorKind::MedicAlly:
        case ActorKind::TorchAlly:
        case ActorKind::MaleAssassin:
        case ActorKind::Gonome:
        case ActorKind::DrillSergeant:
        case ActorKind::Recruit:    half = 16; height = 72; return true;
        case ActorKind::ShockTrooper: half = 24; height = 72; return true;
        case ActorKind::ShockRoach: half = 12; height = 4; return true;
        case ActorKind::PitDrone:   half = 16; height = 48; return true;
        case ActorKind::Voltigore:  half = 80; height = 90; return true;
        case ActorKind::BabyVoltigore: half = 32; height = 36; return true;
        default:                    return false;
        }
    }
#endif
    inline bool actorGameSize(std::uint8_t kind, int &half, int &height)
    {
#if HLDS_WITH(OPFOR) && HLDS_WITH(HUNGER)
        if (kind >= kFirstOpForKind && kind < static_cast<std::uint8_t>(ActorKind::ZombieBull))
            return actorGameSizeOpFor(kind, half, height);
#elif HLDS_WITH(OPFOR)
        if (kind >= kFirstOpForKind)
            return actorGameSizeOpFor(kind, half, height);
#endif
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Headcrab:
        case ActorKind::BabyCrab:   half = 12; height = 24; return true;
        case ActorKind::Sitter:     half = 14; height = 36; return true;
        case ActorKind::Houndeye:   half = 16; height = 36; return true;
        case ActorKind::Zombie:
        case ActorKind::Slave:
        case ActorKind::Grunt:
        case ActorKind::Assassin:   half = 16; height = 72; return true;
        case ActorKind::Bullsquid:
#if HLDS_WITH(HUNGER)
        case ActorKind::ZombieBull:
#endif
        case ActorKind::AlienGrunt:
        case ActorKind::Controller:
        case ActorKind::Gargantua:
        case ActorKind::Tentacle:
        case ActorKind::BigMomma:   half = 32; height = 64; return true;
        case ActorKind::Cockroach:
        case ActorKind::Leech:      half = 1; height = 2; return true;
        case ActorKind::Snark:      half = 4; height = 8; return true;
#if HLDS_WITH(DECAY)
        case ActorKind::FocusEmitter: half = 30; height = 700; return true;
#endif
        default:                    return false;
        }
    }

    /// A prop's box from its model, within reason (a forklift is not a
    /// pillar 16 units wide, nor a wall).
    inline void actorModelBox(const ModelView &model, fx &half, fx &height)
    {
        int reach = 0;
        for (int i = 0; i < 2; ++i)
        {
            reach = reach > -model.header->mins[i] ? reach : -model.header->mins[i];
            reach = reach > model.header->maxs[i] ? reach : model.header->maxs[i];
        }
        half = fxFromInt(reach < 8 ? 8 : (reach > 48 ? 48 : reach));
        const int top = model.header->maxs[2];
        height = fxFromInt(top < 8 ? 8 : (top > 96 ? 96 : top));
    }
    /// A box `half` either way about the actor's feet and `height` up.
    inline void actorStandBox(const ActorState &actor, fx half, fx height, SolidBox &box)
    {
        for (int i = 0; i < 2; ++i)
        {
            box.mins[i] = actor.pos[i] - half;
            box.maxs[i] = actor.pos[i] + half;
        }
        box.mins[2] = actor.pos[2];
        box.maxs[2] = actor.pos[2] + height;
    }
#if HLDS_WITH(HUNGER)
    /// actorPlaceBox for They Hunger's megasquid and Cyber Franklin: the
    /// game's boxes (hungerBoxSize). (Thumb, out of the ITCM: one or two in
    /// all the game.)
    [[gnu::noinline]] HL_COLD void actorPlaceBoxHunger(const ActorState &actor, SolidBox &box)
    {
        int half = 0, height = 0;
        hungerBoxSize(actor, half, height);
        actorStandBox(actor, fxFromInt(half), fxFromInt(height), box);
    }
#endif
#if HLDS_WITH(OPFOR)
    /// actorPlaceBox for Opposing Force's kinds, apart and out of the ITCM:
    /// in it, they made the hot copy a third bigger.
    [[gnu::noinline]] inline void actorPlaceBoxOpFor(const ActorWorld &a, const ActorState &actor, SolidBox &box)
    {
        fx half = fxFromInt(16), height = fxFromInt(72);
        // (A spore plant's is the game's 32 each way about where it is,
        // whichever way it grows.)
        if (isOpForIn(actor.kind, kOpForPlants))
        {
            for (int i = 0; i < 3; ++i)
            {
                box.mins[i] = actor.pos[i] - half;
                box.maxs[i] = actor.pos[i] + half;
            }
            return;
        }
        int gameHalf = 0, gameHeight = 0;
        if (actorGameSizeOpFor(actor.kind, gameHalf, gameHeight))
        {
            half = fxFromInt(gameHalf);
            height = fxFromInt(gameHeight);
        }
        else if (const ModelView *model = actorModel(a, actor))
            actorModelBox(*model, half, height);
        actorStandBox(actor, half, height, box);
    }
#endif

    /// The box the player cannot walk into, kept where the actor is.
    HL_HOT void actorPlaceBox(const ActorWorld &a, int index)
    {
        if (a.boxes == nullptr)
            return;
        const ActorState &actor = a.states[index];
        SolidBox &box = a.boxes[index];
        box.active = actor.active && (actor.flags & kActorSolid) != 0;
        // A person's width and height; a monster's the game's
        // (actorGameSize); a prop's from its model, within reason (a
        // forklift is not a pillar 16 units wide, nor a wall).
        fx half = fxFromInt(16), height = fxFromInt(72);
#if HLDS_WITH(OPFOR)
        if (actor.kind >= kFirstOpForKind
#if HLDS_WITH(HUNGER)
            && actor.kind < static_cast<std::uint8_t>(ActorKind::ZombieBull)
#endif
        )
        {
            actorPlaceBoxOpFor(a, actor, box);
            return;
        }
#endif
#if HLDS_WITH(HUNGER)
        // (They Hunger's megasquid and Cyber Franklin: the game's boxes.)
        if (hungerOwnBox(actor))
        {
            actorPlaceBoxHunger(actor, box);
            return;
        }
#endif
        const ModelView *model = actorModel(a, actor);
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Xen))
        {
            // The game's own boxes for them (the big fungus's is its cap,
            // up on its legs: under it is walked through).
            static const std::int16_t kBoxes[][3] = {
                {4, 0, 32}, {16, 0, 64}, {40, 0, 120}, {48, 110, 240}, {30, 0, 188}, {80, 0, 32}};
            const int which = actor.item < static_cast<std::uint8_t>(XenPlant::Count) ? actor.item : 0;
            for (int i = 0; i < 2; ++i)
            {
                box.mins[i] = actor.pos[i] - fxFromInt(kBoxes[which][0]);
                box.maxs[i] = actor.pos[i] + fxFromInt(kBoxes[which][0]);
            }
            box.mins[2] = actor.pos[2] + fxFromInt(kBoxes[which][1]);
            box.maxs[2] = actor.pos[2] + fxFromInt(kBoxes[which][2]);
            return;
        }
        int gameHalf = 0, gameHeight = 0;
        if (actorGameSize(actor.kind, gameHalf, gameHeight))
        {
            half = fxFromInt(gameHalf);
            height = fxFromInt(gameHeight);
        }
        else if (model != nullptr && actor.kind >= static_cast<std::uint8_t>(ActorKind::Generic))
            actorModelBox(*model, half, height);
        actorStandBox(actor, half, height, box);
        // (Another player in a match: their origin is their middle, as the
        // game's player's is, and theirs is its box -- crouched, half.)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Player))
        {
            const fx halfHigh = fxFromInt(actor.mood != 0 ? 18 : 36);
            for (int i = 0; i < 2; ++i)
            {
                box.mins[i] = actor.pos[i] - fxFromInt(16);
                box.maxs[i] = actor.pos[i] + fxFromInt(16);
            }
            box.mins[2] = actor.pos[2] - halfHigh;
            box.maxs[2] = actor.pos[2] + halfHigh;
        }
        // (A barnacle hangs from where it is fixed: the game's box for it is
        // 32 square and 32 deep, below -- not up in the ceiling.)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Barnacle))
        {
            for (int i = 0; i < 2; ++i)
            {
                box.mins[i] = actor.pos[i] - fxFromInt(16);
                box.maxs[i] = actor.pos[i] + fxFromInt(16);
            }
            box.mins[2] = actor.pos[2] - fxFromInt(32);
            box.maxs[2] = actor.pos[2];
        }
        // (A turret is where it is fixed, as much below as above; under a
        // ceiling, all below.)
        if (isTurret(actor.kind))
        {
            box.mins[2] = actor.pos[2] - ((actor.flags & kActorCeiling) ? height : fxFromInt(16));
            if (actor.flags & kActorCeiling)
                box.maxs[2] = actor.pos[2] + fxFromInt(16);
        }
    }

    /// Stand an actor on the ground under it: looked for from `up` above its
    /// feet to `down` below them, as something the player's size (whose
    /// middle is 36 units above its feet). The ground is whatever is there --
    /// the world or a brush: c1a0d's scientist at the cart stands on a floor
    /// of grates (func_walls) over a pit. False, with the actor left where it
    /// is, if there is no ground in that reach or it stands where such a
    /// thing does not fit.
    inline bool actorToFloor(const MoveWorld &world, ActorState &actor, fx up, fx down);

    /// What is where it is put, not let down to a floor: a cycler, a Xen
    /// plant, what hangs from a ceiling, a tripmine, what flies and what
    /// swims -- and Opposing Force's mortar and gene worm.
    inline bool actorStaysPut(std::uint8_t kind)
    {
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Cycler:
        case ActorKind::Xen:
        case ActorKind::Barnacle:
        case ActorKind::Tripmine:
        case ActorKind::Controller:
        case ActorKind::Leech:
        case ActorKind::Osprey:
        case ActorKind::Ichthyosaur:
        case ActorKind::Tentacle:
        case ActorKind::Apache:
        case ActorKind::Nihilanth:
        case ActorKind::Boid:
#if HLDS_WITH(OPFOR)
        case ActorKind::Mortar:
        case ActorKind::GeneWorm:
#endif
#if HLDS_WITH(DECAY)
        case ActorKind::FocusEmitter:
#endif
            return true;
        default:
            return isTurret(kind) || isOpForIn(kind, kOpForPlants);
        }
    }

    /// Whether the actor's origin is the middle of its body (kActorCentred).
    inline bool actorCentred(const ActorState &actor)
    {
        return actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) && (actor.flags & kActorCentred) != 0;
    }

    /// actorToFloor, for one whose origin may be the middle of it: its feet
    /// 36 below are what come to the floor. (Not dropped -- left where it is
    /// -- if there is no room: the hologram on its projector.)
    inline bool actorToFloorAs(const MoveWorld &world, ActorState &actor, fx up, fx down)
    {
        if (!actorCentred(actor))
            return actorToFloor(world, actor, up, down);
        ActorState feet = actor;
        feet.pos[2] -= fxFromInt(36);
        if (!actorToFloor(world, feet, up, down))
            return false;
        actor.pos[2] = feet.pos[2] + fxFromInt(36);
        return true;
    }

    inline bool actorToFloor(const MoveWorld &world, ActorState &actor, fx up, fx down)
    {
        const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36) + up};
        const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36) - down};
        const Trace tr = traceAll(world, false, from, to);
        if (tr.startSolid || tr.allSolid || tr.fraction >= kFractionOne)
            return false;
        actor.pos[2] = tr.endPos[2] - fxFromInt(36);
        return true;
    }

    /// actorToFloor, begun inside something as the game's drop may be: its
    /// trace goes on out of what it starts in, down to the floor under it,
    /// and fails only if it never comes out (of0a0's sergeant, put by the map
    /// with his head in the Osprey's roof, stands on its floor). This one
    /// stops where it starts, so it is started again 4 lower each time, no
    /// lower than the feet.
    inline bool actorToFloorThrough(const MoveWorld &world, ActorState &actor, fx up, fx down)
    {
        fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36) + up};
        const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(36) - down};
        Trace tr = traceAll(world, false, from, to);
        while (tr.startSolid && from[2] - fxFromInt(4) > actor.pos[2] && from[2] - fxFromInt(4) > to[2])
        {
            from[2] -= fxFromInt(4);
            tr = traceAll(world, false, from, to);
        }
        if (tr.startSolid || tr.allSolid || tr.fraction >= kFractionOne)
            return false;
        // (Begun lower, the box can start below something thin -- a grate --
        // that a line straight down from where the map put it meets: then
        // it is not let through.)
        const fx feet = tr.endPos[2] - fxFromInt(36);
        if (from[2] != actor.pos[2] + fxFromInt(36) + up)
        {
            const fx top[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(1)};
            const fx bottom[3] = {actor.pos[0], actor.pos[1], feet + fxFromInt(1)};
            const Trace line = tracePoint(world, top, bottom);
            if (line.startSolid || line.fraction < kFractionOne)
                return false;
        }
        actor.pos[2] = feet;
        return true;
    }

    /// Let a small thing down onto what is under it -- the world, a brush
    /// (a chair is a func_wall), anyone already placed -- as the game drops
    /// what is 36 units tall or less: in its crouched box, whose middle is 18
    /// above the feet (an item's 16-unit box is given that hull too). From a
    /// unit above its feet to 256 below; left where it is if nothing is there.
    ///
    /// `half`: its own box's half width. The engine traces a box narrower
    /// than the hull's 16 with the hull's lowest corner on its own
    /// (SV_HullForBsp: the hull's clip_mins less the box's mins), so the
    /// hull it drops is that much off towards +x and +y: a seated
    /// scientist's (14) by 2 -- which, over the lobby's narrow seats, is 6.5
    /// lower than a hull about his middle would come to rest.
    inline void actorToFloorSmall(const MoveWorld &world, ActorState &actor, int half = 16)
    {
        const fx off = fxFromInt(16 - half);
        fx from[3] = {actor.pos[0] + off, actor.pos[1] + off, actor.pos[2] + fxFromInt(18 + 1)};
        const fx to[3] = {from[0], from[1], actor.pos[2] + fxFromInt(18 - 256)};
        // Started inside a brush entity, not the world (c1a0's office
        // chair, a func_pushable, round the scientist the map sits on it):
        // the game's drop finds no room and leaves him where the map put
        // him. (A trace leaves out a brush it starts inside: it would go on
        // through the chair to the floor. Not on a DS sent the game: no map
        // sent to one has anyone seated.)
        if (fullGuest() && hullPositionFree(world.crouched, from) && !positionFree(world, true, from))
            return;
        Trace tr = traceAll(world, true, from, to);
        // Started inside something (the cubicle round c1a0d's second sitter):
        // the game's trace goes on out of it to what is under it; this one
        // stops where it starts, so it is started again a little lower.
        for (int step = 0; step < 16 && tr.startSolid; ++step)
        {
            from[2] -= fxFromInt(4);
            tr = traceAll(world, true, from, to);
        }
        if (!tr.startSolid && !tr.allSolid && tr.fraction < kFractionOne)
            actor.pos[2] = tr.endPos[2] - fxFromInt(18);
    }

    /// Set one actor to how its record starts it: where it stands (let down
    /// onto the floor under it), which way it faces, in which clip.
    HL_COLD_CODE inline void actorSetup(ActorWorld &a, int index, const ActorRecord &record, const MoveWorld &world)
    {
        ActorState &actor = a.states[index];
        actor = ActorState();
        actor.active = true;
        actor.model = record.model;
        actor.name = record.name;
        actor.nameHash = a.nameHashes != nullptr ? a.nameHashes[record.name] : 0;
        actor.yaw = record.yaw;
        actor.body = record.body;
        // (A tripmine lying about is v_tripmine's mine alone, without the
        // hands: CTripmine::Spawn's body 3. A crate's did not say so.)
        if (record.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
            (record.item & 0xFFu) == static_cast<std::uint32_t>(ItemKind::Tripmine))
            actor.body = 3;
        // (An osprey's `item`, and an apache's, is where it flies: it has
        // the one skin.)
        const bool flies = record.kind == static_cast<std::uint8_t>(ActorKind::Osprey) ||
                           record.kind == static_cast<std::uint8_t>(ActorKind::Apache) ||
#if HLDS_WITH(DECAY)
                           record.kind == static_cast<std::uint8_t>(ActorKind::FocusEmitter) || // (its: a name)
#endif
                           record.kind == static_cast<std::uint8_t>(ActorKind::BigMomma) || // (hers: her path)
                           record.kind == static_cast<std::uint8_t>(ActorKind::Boid);       // (its: its leader)
        // (A plant of Xen's: which, and a light's colour; one skin.)
        const bool plant = record.kind == static_cast<std::uint8_t>(ActorKind::Xen);
        if (record.kind != static_cast<std::uint8_t>(ActorKind::Item) && !flies && !plant)
            actor.skin = static_cast<std::uint8_t>(record.item >> kActorSkinShift);
        actor.kind = record.kind;
        actor.flags = record.flags;
        actor.light = static_cast<std::uint8_t>(record.light & ~kActorLightFadeCorpse);
        // (An item's kind; a soldier's weapons; and for a soldier or a monster
        // that thinks, when it sets off what it sets off.)
        actor.item = record.kind == static_cast<std::uint8_t>(ActorKind::Item) ||
                             record.kind == static_cast<std::uint8_t>(ActorKind::Grunt) || plant ||
                             (actorThinks(record.kind) && !flies)
#if HLDS_WITH(DECAY)
                             || (activeGame == kGameDecay && isTurret(record.kind)) || posePart(record) != PosePart::None
#endif
                         ? static_cast<std::uint8_t>(record.item)
                         : std::uint8_t(0);
        // (... and a spore plant how it is tipped, the same way.)
        if (record.kind == static_cast<std::uint8_t>(ActorKind::Tripmine) || isOpForIn(record.kind, kOpForPlants))
        {
            // Which way it points (as a turret's gun: up is positive).
            actor.aimYaw = record.yaw;
            actor.aimPitch = static_cast<std::int32_t>(static_cast<std::int8_t>(record.item & 0xFF)) * 256;
        }
        actor.fires = record.target;
        for (int k = 0; k < 3; ++k)
            actor.pos[k] = record.origin[k];
        // Onto the floor, as the game drops what it spawns -- each kind as
        // the game does it. A body, and a piece of furniture, fall as a
        // point (they have no size there until they have landed); someone
        // sitting, and an item, come down in the low box they are given,
        // onto the chair or the shelf; a cycler and what hangs from a ceiling
        // stay put; the rest come down in the box they walk about in.
        const bool point = record.kind == static_cast<std::uint8_t>(ActorKind::Pose) ||
                           record.kind == static_cast<std::uint8_t>(ActorKind::Furniture);
        // (... and a weapon lying about: the game tosses it as a point,
        // CBasePlayerItem::FallInit, onto what is under it as it is drawn --
        // a brush too: ba_security2's pistol on the tray that lifts it to the
        // player.)
        const bool weapon = record.kind == static_cast<std::uint8_t>(ActorKind::Item) &&
                            itemIsWeapon(static_cast<ItemKind>(record.item & 0xFFu));
        const bool stays = actorStaysPut(record.kind) || posePart(record) != PosePart::None;
        if (stays)
        {
        }
        else if (actorCentred(actor))
        {
            // (StartMonster: a unit up and DROP_TO_FLOOR, its box's middle
            // where its origin is.)
            actorToFloorAs(world, actor, fxFromInt(1), fxFromInt(256));
        }
        else if (point)
        {
            pointToFloor(world, actor.pos, fxFromInt(256));
        }
        else if (weapon)
        {
            // (From 19 up: a brush is met as a crouching person's box, and a
            // line begun within 18 of its top is begun inside it -- the
            // tray is 4 under the pistol. What is met above where the map
            // put it is not what it lies on: then from a unit up.)
            for (const int up : {19, 1})
            {
                const fx from[3] = {actor.pos[0], actor.pos[1], actor.pos[2] + fxFromInt(up)};
                const fx to[3] = {actor.pos[0], actor.pos[1], actor.pos[2] - fxFromInt(256)};
                const Trace t = tracePoint(world, from, to);
                if (t.startSolid || t.fraction >= kFractionOne || t.endPos[2] > actor.pos[2] + fxFromInt(1))
                    continue;
                actor.pos[2] = t.endPos[2] < actor.pos[2] ? t.endPos[2] : actor.pos[2];
                break;
            }
        }
        else if (record.kind == static_cast<std::uint8_t>(ActorKind::Sitter) ||
                 record.kind == static_cast<std::uint8_t>(ActorKind::Item))
        {
            // (Onto the chair, not through it to the floor -- c1a0d's -- and
            // onto the floor of a case too low for the player: its suit.)
            // (A seated scientist's box is 28 across, the game's
            // CSittingScientist: an item's is the hull's own 32.)
            actorToFloorSmall(world, actor,
                              record.kind == static_cast<std::uint8_t>(ActorKind::Sitter) ? 14 : 16);
        }
        else if (!actorToFloorThrough(world, actor, fxFromInt(1), fxFromInt(256)))
        {
            // No room where the map has it (a map's author goes by the
            // model, not by the box it moves in): a stair's height up, or a
            // little to one side, is tried before it is left as it is.
            static const int kTry[][3] = {{0, 0, 18}, {16, 0, 0},  {-16, 0, 0},  {0, 16, 0},
                                          {0, -16, 0}, {16, 0, 18}, {-16, 0, 18}, {0, 16, 18},
                                          {0, -16, 18}, {0, 0, 36}};
            for (const int *offset : kTry)
            {
                ActorState moved = actor;
                for (int k = 0; k < 3; ++k)
                    moved.pos[k] += fxFromInt(offset[k]);
                if (actorToFloor(world, moved, fxFromInt(1), fxFromInt(256)))
                {
                    for (int k = 0; k < 3; ++k)
                        actor.pos[k] = moved.pos[k];
                    break;
                }
            }
        }

        const ModelView *model = actorModel(a, actor);
        // (A clip named that the model has not got: Opposing Force's
        // item_generic then holds its first, as the game's does.)
        bool unknownClip = false;
        if (model != nullptr && model->header->clipCount != 0)
        {
            int clip = record.clip != 0 ? model->findClip(record.clip) : 0;
            unknownClip = clip < 0;
            // (A monster_generic stands about as the game's does, in its
            // ACT_IDLE, if its model has one: not in its first sequence --
            // the hologram's is a walk.)
            if (record.clip == 0 && actor.kind == static_cast<std::uint8_t>(ActorKind::Generic))
            {
                const int idle = clipOfActivity(*model, kXenIdleActivity);
                clip = idle >= 0 ? idle : clip;
            }
            // (Each of those sitting starts in a way of his own.)
            if (actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter))
            {
                const int own = model->findClip(sittingClip(index % 5));
                clip = own >= 0 ? own : clip;
            }
            actor.restClip = static_cast<std::int16_t>(clip < 0 ? 0 : clip);
        }
        actorRest(actor);
        // A cycler runs its sequence; furniture and poses hold theirs.
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Cycler))
            actor.frozen = unknownClip;
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Xen) && model != nullptr)
            xenStart(actor, *model, index);
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Item))
            actor.frozen = true;
    }

    /// Set every actor to how the map starts it.
    inline void actorsInit(ActorWorld &a, const ActorRecord *records, int recordCount,
                           const std::uint32_t *nameHashes, const MoveWorld &world)
    {
        a.records = records;
        a.recordCount = recordCount;
        a.nameHashes = nameHashes;
        a.got = 0;
        a.noiseMs = a.speakMs = 0;
        a.asked = 0;
        for (Projectile &shot : a.shots)
            shot = Projectile();
        for (Effect &effect : a.effects)
            effect = Effect();
        for (Gib &gib : a.gibs)
            gib = Gib();
        for (int i = 0; i < a.count; ++i)
        {
            a.states[i] = ActorState();
            if (i < recordCount)
            {
                actorSetup(a, i, records[i], world);
                // Kept for a monstermaker: not there yet.
                if (records[i].flags & kActorDormant)
                    a.states[i].active = false;
            }
            actorPlaceBox(a, i);
        }
    }

    /// Advance one actor's clip by `ms`. Returns the frame it was at before
    /// (Q8), for whoever watches for the clip's events.
#ifdef HL_DSL
    // (In the game library, the engine's own, in ITCM: game/GameApi.hpp.)
    std::uint32_t actorAdvance(const ActorWorld &a, ActorState &actor, int ms);
#else
    inline std::uint32_t actorAdvance(const ActorWorld &a, ActorState &actor, int ms)
    {
        const std::uint32_t before = actor.frame;
        const ModelView *model = actorModel(a, actor);
        if (model == nullptr || actor.clip < 0 || actor.frozen || actor.finished)
            return before;
        ModelClip clip = model->clips[actor.clip];
        // A cycler goes round whatever the sequence says; a clip played
        // "once" stops at its end whatever it says.
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Cycler) ||
            actor.kind == static_cast<std::uint8_t>(ActorKind::Xen))
            clip.flags |= kClipLoops;
        if (actor.once)
            clip.flags &= static_cast<std::uint16_t>(~kClipLoops);
        // (A plant sways at a pace of its own: `speed`, Q8.)
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Xen) && actor.speed > 0)
            ms = static_cast<int>((static_cast<std::int64_t>(ms) * actor.speed) >> 8);
        // (Half again as fast: for the rest of this clip.)
        if (actor.quickClip != 0 && actor.quickClip == actor.clip + 1)
            ms = ms * 3 / 2;
        bool finished = false;
        actor.frame = advanceClip(clip, actor.frame, ms, finished, &actor.frameRest);
        actor.finished = finished;
        if (finished || actor.quickClip != actor.clip + 1)
            actor.quickClip = 0;
        // Someone sitting, left to himself, has done with one way of
        // sitting: another.
        // (With minds about -- HlAi.hpp -- his own sees to that: SittingThink.)
        if (finished && actor.kind == static_cast<std::uint8_t>(ActorKind::Sitter) &&
            actor.scriptPhase == kActorFree && actor.ai == 0 && a.ai == nullptr)
        {
            const int next = model->findClip(sittingClip(sittingNext(actor)));
            if (next >= 0)
            {
                actor.clip = static_cast<std::int16_t>(next);
                actor.frame = 0;
                actor.finished = false;
            }
        }
        return before;
    }
#endif

    /// How fast `clip` of the actor's model carries it, in Q12 units a
    /// second: its stride over its length. `fallback` if it says nothing.
    inline fx actorClipSpeed(const ActorWorld &a, const ActorState &actor, std::uint32_t clip,
                             fx fallback)
    {
        const ModelView *model = actorModel(a, actor);
        const int index = model != nullptr ? model->findClip(clip) : -1;
        if (index < 0)
            return fallback;
        const ModelClip &c = model->clips[index];
        const fx stride = fxLength(c.travel);
        if (stride <= 0 || c.frameCount < 2)
            return fallback;
        // stride * fps / (frames - 1); fps is Q8.
        return static_cast<fx>((static_cast<std::int64_t>(stride) * c.fps) / ((c.frameCount - 1) * 256));
    }
    /// Something to be seen for `ms` milliseconds (kEffect*). When all the
    /// places are taken the oldest gives way.
    inline Effect &effectAdd(ActorWorld &a, std::uint8_t kind, const fx *from, const fx *to, int size, int ms)
    {
        Effect *slot = &a.effects[0];
        const int limit = a.effectLimit < 1 ? 1 : (a.effectLimit > kMaxEffects ? kMaxEffects : a.effectLimit);
        for (int i = 0; i < limit; ++i)
        {
            Effect &effect = a.effects[i];
            if (effect.kind == 0)
            {
                slot = &effect;
                break;
            }
            if (effect.leftMs < slot->leftMs)
                slot = &effect;
        }
        slot->kind = kind;
        for (int i = 0; i < 3; ++i)
        {
            slot->a[i] = from[i];
            slot->b[i] = to != nullptr ? to[i] : from[i];
        }
        slot->size = static_cast<std::int16_t>(size);
        slot->leftMs = slot->wholeMs = static_cast<std::int16_t>(ms);
        slot->sprite = 0xFFFF;
        slot->colour = 0x7FFF;
        return *slot;
    }

    /// A glow (kEffectGlow) at `at`, `half` units either way, `alpha` bright
    /// (of 31), whole for `ms` and then fading.
    inline void glowAdd(ActorWorld &a, const fx *at, int half, int alpha, std::uint16_t colour, int ms)
    {
        if (alpha < 1)
            return;
        Effect &glow = effectAdd(a, kEffectGlow, at, nullptr, half < 1 ? 1 : half, ms + kGlowFadeMs);
        glow.sprite = static_cast<std::uint16_t>(alpha > 31 ? 31 : alpha);
        glow.colour = colour;
    }

    /// The grit a round throws off at `at` (kEffectGrit), drawn from `seed`.
    [[gnu::noinline]] inline void gritAdd(ActorWorld &a, const fx *at, std::uint16_t seed)
    {
        effectAdd(a, kEffectGrit, at, nullptr, 0, kGritMs).colour = seed;
    }

    /// A round's tracer (kEffectTracer) from `from` to `to`: seen for as long
    /// as the game's takes to fly it, at its 6000 units a second -- and for
    /// a frame or two at least, as the game draws one in the frame it is
    /// made (one shorter flies over that, a little slower).
    inline void tracerAdd(ActorWorld &a, const fx *from, const fx *to)
    {
        const fx d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
        const int ms = fxToInt(fxLength(d)) / 6;
        effectAdd(a, kEffectTracer, from, to, 0, ms < 60 ? 60 : (ms > 2000 ? 2000 : ms));
    }

    /// One step of the sparks' chance: their own, so that nothing of the
    /// fight's (ActorWorld::seed is read, not moved on) is taken by them.
    inline std::uint32_t sparkHash(std::uint32_t x)
    {
        x ^= x >> 16;
        x *= 0x7FEB352Du;
        x ^= x >> 15;
        x *= 0x846CA68Bu;
        x ^= x >> 16;
        return x;
    }

    /// The grit a round throws off where it lands (kEffectGrit), as the
    /// game's are: four grains for each hundred units it is seen from nearer
    /// than a thousand (at least four), each thrown its own way at 50 to 100
    /// units a second, falling at a particle's gravity (a twentieth of the
    /// world's: 40), in one of the four darkest greys of the game's palette,
    /// gone after half a second. `most`: the most this console draws.
    /// (`depth`: how far in front of the eye, in units.)
    inline constexpr int gritCount(int depth, int most)
    {
        const int near = depth < 0 ? 1000 : (depth > 1000 ? 0 : 1000 - depth);
        // (near / 100, without a divide: 41 / 4096 is within a grain of it.)
        int count = ((near * 41) >> 12) * 4;
        count = count < 4 ? 4 : count;
        return count > most ? most : count;
    }
    /// Grain `k` of the grit drawn from `seed`, `ms` after it was thrown from
    /// `from`: where it is (`at`) and its grey (RGB555).
    inline std::uint16_t gritGrain(std::uint16_t seed, int k, int ms, const fx *from, fx *at)
    {
        ms = ms < 0 ? 0 : (ms > kGritMs ? kGritMs : ms);
        std::uint32_t h = sparkHash(seed ^ static_cast<std::uint32_t>(k + 1) * 0x9E3779B9u);
        // (Each way -1..1 across, as a sixty-fourth; the speed 50..100.)
        const int speed = 50 + static_cast<int>(h % 51u);
        h = sparkHash(h);
        for (int i = 0; i < 3; ++i)
        {
            const int way = static_cast<int>((h >> (i * 8)) & 0x7F) - 64; // -64..63
            // (Units: speed * way / 64 a second, for ms / 1000 of it; in
            // Q12, speed * way * ms * 4096 / 64000 -- within 32 bits.)
            at[i] = from[i] + static_cast<fx>(speed * way * ms * 8 / 125);
        }
        // (Fallen 20 t^2, t in seconds: in Q12, ms^2 * 20 * 4096 / 10^6.)
        at[2] -= static_cast<fx>(ms * ms * 512 / 6250);
        // (The game's palette's first four: 0, 15, 31 and 47 of 255.)
        static constexpr std::uint8_t kGreys[4] = {0, 2, 4, 6};
        const std::uint16_t grey = kGreys[(h >> 24) & 3];
        return static_cast<std::uint16_t>(grey | grey << 5 | grey << 10);
    }

    /// Sparks' bursts: one each kSparkBurstMs, of kSparkStreaks streaks.
    inline constexpr int kSparkBurstMs = 100;
    inline constexpr int kSparkStreaks = 8;

    /// How bright (1..31) streak `k` of burst `burst` of the sparks drawn
    /// from `seed` (Effect::colour) is `age` ms after its burst; 0 once it
    /// is gone. `life`: how long it lasts (100..500 ms), `hash` its chance.
    [[gnu::always_inline]] inline int sparkStreakAlpha(std::uint16_t seed, int burst, int k, int age,
                                                       std::uint32_t &hash)
    {
        hash = sparkHash(seed ^ static_cast<std::uint32_t>(burst * kSparkStreaks + k) * 0x9E3779B9u);
        const int life = 100 + static_cast<int>(sparkHash(hash) % 401u);
        if (age < 0 || age >= life)
            return 0;
        const int fade = (life - age) * 62 / 1000;
        return fade > 31 ? 31 : fade;
    }

    /// ... and where it is: from `at` to `end` (Q12), thrown from `from`.
    /// A tracer particle's motion, damped across by 0.9 a second and
    /// falling at the world's gravity; as long as a twentieth of a second
    /// of its speed (the game's: its speed times half of up to a tenth).
    /// Returns its brightness, as sparkStreakAlpha; 0: `at` and `end` are
    /// not set.
    [[gnu::always_inline]] inline int sparkStreak(std::uint16_t seed, int burst, int k, int age, const fx *from,
                                                  fx *at, fx *end)
    {
        std::uint32_t h;
        const int alpha = sparkStreakAlpha(seed, burst, k, age, h);
        if (alpha < 1)
            return 0;
        const int life = 100 + static_cast<int>(sparkHash(h) % 401u);
        const int left = life - age;
        const int v[3] = {static_cast<int>(h % 401u) - 200, static_cast<int>((h >> 9) % 401u) - 200,
                          static_cast<int>((h >> 18) % 401u) - 200};
        // (Across: v t (1 - 0.45 t), 0.45 being 1843 of 4096; up: v t -
        // 400 t^2. t in ms.)
        const int damp = 4096 - 1843 * age / 1000;
        const int length = left < 100 ? left : 100; // ms of its speed, doubled
        for (int i = 0; i < 3; ++i)
        {
            const fx moved = fxFromInt(v[i]) * age / 1000;
            at[i] = from[i] + (i < 2 ? static_cast<fx>((static_cast<std::int64_t>(moved) * damp) >> 12) : moved);
            const int speed = i < 2 ? v[i] * (1000 - 9 * age / 10) / 1000 : v[i] - 800 * age / 1000;
            end[i] = at[i] + fxFromInt(speed) / 2000 * length;
        }
        const fx fall = fxFromInt(400) / 1000 * age / 1000 * age;
        at[2] -= fall;
        end[2] -= fall;
        return alpha;
    }

    /// Sparks at `at` (kEffectSparks), thrown as `how` says, from `seed`:
    /// throwing streaks for 0.5 to 1.5 s (the game's 0.5 to 1.5 of speed,
    /// lost a tenth at a time). A DSi's: a DS has half the effects, and
    /// draws no streaks.
    inline void sparksAdd(ActorWorld &a, const fx *at, std::int16_t how, std::uint32_t seed)
    {
        if (a.effectLimit < kMaxEffects)
            return;
        const int tenths = 5 + static_cast<int>(seed % 11u);
        Effect &sparks = effectAdd(a, kEffectSparks, at, nullptr, how, tenths * 100 + kSparkStreakMs);
        sparks.sprite = static_cast<std::uint16_t>(tenths);
        sparks.colour = static_cast<std::uint16_t>(sparkHash(seed) >> 8);
    }
    /// The game's UTIL_Sparks at `at` (TE_SPARKS).
    inline void sparksAdd(ActorWorld &a, const fx *at)
    {
        sparksAdd(a, at, kSparksLoose,
                  sparkHash(static_cast<std::uint32_t>(at[0] ^ (at[1] << 7) ^ (at[2] << 13)) ^ a.seed));
    }

    /// The egon beam of `owner` (kEffectEgon), from `from` to `to`: found
    /// again and moved while it fires, so that it is one beam and not one
    /// a tick; `ms` more of firing.
    inline Effect &egonBeam(ActorWorld &a, int owner, const fx *from, const fx *to, int ms)
    {
        for (Effect &effect : a.effects)
        {
            if (effect.kind != kEffectEgon || effect.size != owner)
                continue;
            for (int i = 0; i < 3; ++i)
            {
                effect.a[i] = from[i];
                effect.b[i] = to[i];
            }
            effect.leftMs = effect.wholeMs = static_cast<std::int16_t>(kEgonLingerMs);
            const int fired = effect.sprite + ms;
            effect.sprite = static_cast<std::uint16_t>(fired > 60000 ? 60000 : fired);
            return effect;
        }
        Effect &effect = effectAdd(a, kEffectEgon, from, to, owner, kEgonLingerMs);
        effect.sprite = 0;
        return effect;
    }

    /// The chances of something that is only seen (a piece, a mark's
    /// turn): from where it is, mixed with the actors' stream as it is now --
    /// read, never drawn from. How much of that there is differs between a
    /// DS and a DSi (their room for it); what the monsters draw must not.
    inline std::uint32_t lookRoll(const ActorWorld &a, const fx *at, std::uint32_t salt = 0)
    {
        std::uint32_t roll = a.seed ^ salt;
        for (int k = 0; k < 3; ++k)
            roll = (roll ^ static_cast<std::uint32_t>(at[k])) * 0x9E3779B1u;
        return roll ^ (roll >> 15);
    }

    inline constexpr std::uint8_t kLinkOpen = 0;   ///< nothing in the way
    inline constexpr std::uint8_t kLinkDoor = 1;   ///< a door that is shut, and opens for whoever can open doors
    inline constexpr std::uint8_t kLinkNoWay = 2;  ///< locked, or not broken yet

    /// Leave a mark: `picture` (a kDecal*), `half` units from its middle to
    /// its edge, in `colour`, on the wall at `at` that faces `normal`
    /// (Q12). The oldest gives way.
    /// What a mark is worth keeping, when one has to give way for another
    /// (decalAdd): a bullet's hole least, then blood and spit, then a
    /// blast's scorch and glass's crack; and what the map put there most --
    /// a passing shot never takes its place.
    constexpr int decalWorth(const Decal &decal)
    {
        const int family = decalFamily(decal.picture);
        if (decal.turn & kDecalTheMaps)
            return 3;
        return family == 0 ? 0 : (family == 10 || family == 9 ? 2 : 1);
    }

    /// A mark's direction across its wall (Q12, unit), as it is drawn
    /// (EffectDraw's shapeMake) and as its corners are looked for (markOn):
    /// square to `normal` and to the axis it is least along. Its other
    /// direction is normal x across. False if the normal has no length.
    inline bool markAcross(const fx *n, fx *across)
    {
        const fx size[3] = {n[0] < 0 ? -n[0] : n[0], n[1] < 0 ? -n[1] : n[1], n[2] < 0 ? -n[2] : n[2]};
        const int least = size[0] <= size[1] && size[0] <= size[2] ? 0 : (size[1] <= size[2] ? 1 : 2);
        fx axis[3] = {0, 0, 0};
        axis[least] = kFxOne;
        const fx cross[3] = {(n[1] * axis[2] - n[2] * axis[1]) >> 12, (n[2] * axis[0] - n[0] * axis[2]) >> 12,
                             (n[0] * axis[1] - n[1] * axis[0]) >> 12};
        const fx length = fxLength(cross);
        if (length < 64)
            return false;
        for (int i = 0; i < 3; ++i)
            across[i] = static_cast<fx>((static_cast<std::int64_t>(cross[i]) << 12) / length);
        return true;
    }

    /// The marks on brush entity `brush` go: it is gone for good (broken,
    /// taken away), and they were on its faces. (One only hidden for a time
    /// -- a func_wall_toggle -- keeps them, unseen while it is: the game's
    /// stay on its faces, and show again with it.)
    [[gnu::noinline]] inline void decalsOffBrush(ActorWorld &a, int brush)
    {
        for (Decal &decal : a.decals)
        {
            if (decal.active && decal.brush == brush)
                decal.active = false;
        }
    }

    /// What lies on the top of something that has gone (a crate broken):
    /// the pieces and the bits of it lying from its top to 8 over it, in
    /// its bounds (`mins`, `maxs`, where it was), fall again -- the game
    /// lets go of whatever stood on a breakable that breaks.
    [[gnu::noinline]] inline void wakeOnTop(ActorWorld &a, const fx *mins, const fx *maxs)
    {
        auto onTop = [&](const fx *pos)
        {
            return pos[0] >= mins[0] && pos[0] <= maxs[0] && pos[1] >= mins[1] && pos[1] <= maxs[1] &&
                   pos[2] >= maxs[2] - fxFromInt(1) && pos[2] <= maxs[2] + fxFromInt(8);
        };
        for (Gib &gib : a.gibs)
        {
            if (gib.active && gib.resting && onTop(gib.pos))
                gib.resting = false;
        }
        for (Piece &piece : a.pieces)
        {
            if (piece.kind != 0 && pieceLanded(piece) >= 2 && onTop(piece.pos))
                piece.bounces = static_cast<std::uint8_t>((piece.bounces & ~3) | 1);
        }
    }

    /// How far apart (units) the middles of two square marks of `oldHalf`
    /// and `newHalf` may be for the new to cover more than three fifths of
    /// the old (side by side along one of the wall's ways): 0 if it never
    /// can (one much smaller). The overlap is the shared length along the
    /// way, h_old + h_new - d, times the smaller side, over the old's area.
    constexpr int decalCoverReach(int oldHalf, int newHalf)
    {
        const int least = oldHalf < newHalf ? oldHalf : newHalf;
        if (least < 1)
            return 0;
        // (Wholly over it, it cannot cover more than its own size.)
        if (5 * least * least <= 3 * oldHalf * oldHalf)
            return 0;
        const int reach = oldHalf + newHalf - (6 * oldHalf * oldHalf + 5 * least - 1) / (5 * least);
        return reach > 0 ? reach : 0;
    }

    // (One copy: GCC kept a second, specialised one, 2 KB, in the program
    // that also had the first.)
    [[gnu::noinline, gnu::noclone]] inline Decal &decalAdd(ActorWorld &a, std::uint8_t picture, const fx *at,
                                                           const fx *normal, int half, std::uint16_t colour,
                                                           int brush = -1, bool exact = false)
    {
        const int limit = a.decalLimit < 1 ? 1 : (a.decalLimit > kMaxDecals ? kMaxDecals : a.decalLimit);
        const std::int32_t life = decalLife(picture) / 100 * a.markLifePercent;
        // (A sign may be larger: c2a5g's is 240 across.)
        const int largest = picture == kDecalSign ? 127 : 64;
        half = half < 1 ? 1 : (half > largest ? largest : half);
        const int family = decalFamily(picture);
        // One of its family there already -- on the same thing, facing the
        // same way -- that this one would cover more than three fifths of,
        // is this one: moved to the new place and begun again. Ten blows on
        // one spot are one mark, not ten sheets one on another for the
        // hardware to draw; a shotgun's pellets, apart, are each its own,
        // as the game's are. (The game's own rule is looser -- a new mark
        // takes an old one's place only where six lie over it -- and has
        // thousands of places: docs/TECHNICAL.md, "Marks on walls".)
        for (int i = 0; i < limit; ++i)
        {
            Decal &old = a.decals[i];
            if (!old.active || old.brush != brush || decalFamily(old.picture) != family)
                continue;
            // (A mark the map put there is itself and no other: it is this
            // one only if it is this picture in this very place. Two of
            // the map's stains side by side stay two.)
            if (exact)
            {
                const fx gap[3] = {old.at[0] - at[0], old.at[1] - at[1], old.at[2] - at[2]};
                if (old.picture != picture || !fxLengthAtMost(gap, fxFromInt(1)))
                    continue;
                old.leftMs = decalLife(picture) / 100 * a.markLifePercent;
                return old;
            }
            if (old.turn & kDecalTheMaps)
                continue; // (... nor is anything else ever it)
            const std::int64_t facing = static_cast<std::int64_t>(old.normal[0]) * normal[0] +
                                        static_cast<std::int64_t>(old.normal[1]) * normal[1] +
                                        static_cast<std::int64_t>(old.normal[2]) * normal[2];
            if (facing < (static_cast<std::int64_t>(kFxOne) * kFxOne * 9) / 10)
                continue;
            const fx d[3] = {old.at[0] - at[0], old.at[1] - at[1], old.at[2] - at[2]};
            if (!fxLengthAtMost(d, fxFromInt(decalCoverReach(old.half, half))))
                continue;
            old.half = static_cast<std::uint8_t>(old.half > half ? old.half : half);
            old.leftMs = life;
            for (int k = 0; k < 3; ++k)
            {
                old.at[k] = at[k];
                old.normal[k] = normal[k];
            }
            HL_DIAG(mark, diag::Mark{i, old.picture, old.at, old.normal, old.half, old.brush, true});
            return old;
        }
        // A place for it: a free one; else the one least worth keeping
        // (what has least time left, of those), if it is worth no more than
        // this one -- else the least of this one's own worth after all, so
        // that a mark is never refused.
        Decal probe;
        probe.picture = picture;
        probe.turn = exact ? kDecalTheMaps : 0;
        const int worth = decalWorth(probe);
        Decal *slot = nullptr;
        for (int i = 0; i < limit && slot == nullptr; ++i)
        {
            if (!a.decals[i].active)
                slot = &a.decals[i];
        }
        for (int pass = 0; pass < 2 && slot == nullptr; ++pass)
        {
            for (int i = 0; i < limit; ++i)
            {
                Decal &one = a.decals[i];
                const int its = decalWorth(one);
                if (pass == 0 && its > worth)
                    continue;
                if (slot == nullptr || its < decalWorth(*slot) ||
                    (its == decalWorth(*slot) && one.leftMs < slot->leftMs))
                    slot = &one;
            }
        }
        Decal &decal = *slot;
        decal.active = true;
        decal.leftMs = life;
        decal.picture = picture;
        decal.half = static_cast<std::uint8_t>(half);
        decal.turn = static_cast<std::uint8_t>(((lookRoll(a, at, picture) >> 12) & 3) | (exact ? kDecalTheMaps : 0));
        decal.brush = static_cast<std::int16_t>(brush);
        decal.colour = colour;
        for (int i = 0; i < 3; ++i)
        {
            decal.at[i] = at[i];
            decal.normal[i] = normal[i];
        }
        HL_DIAG(mark, diag::Mark{static_cast<int>(&decal - a.decals), decal.picture, decal.at, decal.normal, decal.half,
                                 decal.brush, false});
        return decal;
    }

    /// How many of the `limit` places for small things only casings and
    /// cans take: a crate's pieces, which there are many
    /// of at once, never fill them all, and the next shots' casings are seen.
    constexpr int pieceReserve(int limit) { return limit / 6; }

    /// Throw a small thing, turned and turning by `roll` (the thrower's
    /// chances: lookRoll). The one with least time left gives way (a shard,
    /// only in the places that are not kept: pieceReserve).
    inline Piece &pieceAdd(ActorWorld &a, std::uint8_t kind, const fx *pos, const fx *velocity, int ms,
                           std::uint32_t roll)
    {
        int limit = a.pieceLimit < 1 ? 1 : (a.pieceLimit > kMaxPieces ? kMaxPieces : a.pieceLimit);
        if (kind == kPieceShard)
            limit -= pieceReserve(limit);
        Piece *slot = &a.pieces[0];
        for (int i = 0; i < limit; ++i)
        {
            if (a.pieces[i].kind == 0)
            {
                slot = &a.pieces[i];
                break;
            }
            if (a.pieces[i].leftMs < slot->leftMs)
                slot = &a.pieces[i];
        }
        *slot = Piece();
        slot->kind = kind;
        roll = roll * 1664525u + 1013904223u;
        slot->spin = static_cast<std::uint16_t>(roll >> 8);
        slot->spinRate = static_cast<std::int16_t>(static_cast<int>((roll >> 12) % 161) - 80);
        for (int i = 0; i < 3; ++i)
        {
            slot->pos[i] = pos[i];
            slot->velocity[i] = velocity[i];
        }
        slot->leftMs = ms * a.lifePercent / 100;
        return *slot;
    }

    /// A spent casing out of a gun (the game's EjectBrass): `kind` is
    /// kPieceShell or kPieceShotShell (or the M249's kPieceSawShell and
    /// kPieceSawLink). It is drawn as the game's model of it
    /// where the map has it and there is room (ModelDraw.arm.cpp), and as a
    /// small triangle in its colour where not.
    inline Piece &shellEject(ActorWorld &a, std::uint8_t kind, const fx *from, const fx *velocity)
    {
        Piece &shell = pieceAdd(a, kind, from, velocity, 1200, lookRoll(a, velocity, lookRoll(a, from, kind)));
        shell.half = 1;
        shell.colour = static_cast<std::uint16_t>(kind == kPieceShotShell ? (24 | 5 << 5 | 4 << 10) : (27 | 21 << 5 | 6 << 10));
        return shell;
    }

    /// The marks, for `ms` more milliseconds: each goes when its time is
    /// up. Returns how many there are.
    inline int decalsTick(ActorWorld &a, int ms)
    {
        int live = 0;
        for (Decal &decal : a.decals)
        {
            if (!decal.active)
                continue;
            decal.leftMs -= ms;
            if (decal.leftMs <= 0)
                decal.active = false;
            else
                ++live;
        }
        return live;
    }

    /// Where in the box `mins`..`maxs` a piece of what has broken is
    /// thrown from, by `chance`: a spot out of the world's solid -- a box
    /// sunk into a wall, debris set into a ceiling -- tried for as often
    /// as the game's client tries (32 times); false if there is none, and
    /// that piece is not thrown. (No world: anywhere.)
    inline constexpr int kBurstTries = 32;
    template <class Chance>
    bool burstSpot(const MoveWorld *world, const fx *mins, const fx *maxs, Chance &chance, fx *at)
    {
        for (int tries = 0; tries < kBurstTries; ++tries)
        {
            for (int k = 0; k < 3; ++k)
                at[k] = mins[k] + static_cast<fx>((static_cast<std::int64_t>(maxs[k] - mins[k]) * (chance() & 255)) >> 8);
            if (world == nullptr || world->nodes == nullptr || pointContents(*world, at) != kContentsSolid)
                return true;
        }
        return false;
    }

    /// Something made of `material` and as big as the box `mins`..`maxs`
    /// has broken: its pieces, each a patch of one of `textures` (the
    /// thing's own; none: plain). As the game's (TE_BREAKMODEL, its client's
    /// R_BreakModel): one for each 12 by 12 units of its three sides
    /// together, a hundred at most (and no more than there is room for, less the
    /// places kept for casings);
    /// each from anywhere in it, at `along` (the blow's way, for one that
    /// flies that way; null, none) give or take 100 units a second across
    /// and up to 100 up; and gone after two and a half seconds and up to one
    /// more; each from where in it the `world` is not solid (burstSpot).
    /// Returns how many.
    inline int piecesBurst(ActorWorld &a, const fx *mins, const fx *maxs, int material, const std::uint16_t *textures,
                           int textureCount, const fx *along = nullptr, const MoveWorld *world = nullptr)
    {
        const BreakStyle style = breakStyle(material);
        const int size[3] = {fxToInt(maxs[0] - mins[0]), fxToInt(maxs[1] - mins[1]), fxToInt(maxs[2] - mins[2])};
        // (Its sides' areas by 432: a multiply, not a divide, for a constant.)
        int count = (size[0] * size[1] + size[1] * size[2] + size[2] * size[0]) / 432;
        const int limit = a.pieceLimit < 1 ? 1 : (a.pieceLimit > kMaxPieces ? kMaxPieces : a.pieceLimit);
        const int room = limit - pieceReserve(limit);
        count = count > 100 ? 100 : count;
        count = count > room ? room : count;
        // (Its chances its own: how many pieces there are room for differs
        // between a DS and a DSi.)
        std::uint32_t roll = lookRoll(a, maxs, lookRoll(a, mins, static_cast<std::uint32_t>(material)));
        auto chance = [&roll]() -> std::uint32_t
        {
            roll = roll * 1664525u + 1013904223u;
            return roll >> 8;
        };
        // (-100..100: 201 by a multiply.)
        auto either = [&chance]() { return static_cast<int>(((chance() & 0xFFFFu) * 201) >> 16) - 100; };
        int thrown = 0;
        for (int n = 0; n < count; ++n)
        {
            fx at[3], velocity[3];
            if (!burstSpot(world, mins, maxs, chance, at))
                continue;
            ++thrown;
            for (int k = 0; k < 3; ++k)
                velocity[k] = (along != nullptr ? along[k] : 0) +
                              fxFromInt(k == 2 ? static_cast<int>(((chance() & 0xFFFFu) * 101) >> 16) : either());
            Piece &piece = pieceAdd(a, kPieceShard, at, velocity, 2500 + static_cast<int>(((chance() & 0xFFFFu) * 1001) >> 16),
                                    chance());
            piece.half = static_cast<std::uint8_t>(style.half + chance() % 3);
            piece.alpha = style.alpha;
            piece.weight = style.weight;
            piece.bounces = static_cast<std::uint8_t>((material + 1) << 4);
            piece.texture = textureCount > 0 ? textures[chance() % static_cast<std::uint32_t>(textureCount)] : 0xFFFF;
            piece.s = static_cast<std::uint8_t>(chance() & 7);
            piece.t = static_cast<std::uint8_t>(chance() & 7);
            piece.colour = textureCount > 0 ? 0x7FFF : static_cast<std::uint16_t>(14 | 14 << 5 | 14 << 10);
        }
        return thrown;
    }

    /// Something set flying. Null if there is no room for another.
    inline Projectile *projectileAdd(ActorWorld &a, std::uint8_t kind, const fx *pos, const fx *velocity, int ms)
    {
        int first = 0;
        int limit = a.shotLimit < 1 ? 1 : (a.shotLimit > kShotsKept ? kShotsKept : a.shotLimit);
#if HLDS_WITH(OPFOR)
        if (kind == kShotGeneWormSpit)
        {
            first = kShotsKept;
            limit = kMaxProjectiles;
        }
#endif
        for (int i = first; i < limit; ++i)
        {
            Projectile &shot = a.shots[i];
            if (shot.active)
                continue;
            shot.active = true;
            // (Let go this frame: its timers start with the next. Kept by
            // the monsters' world, which a save leaves out: HlAi.hpp.)
            if (a.ai != nullptr)
                aiShotBorn(*a.ai, i);
            shot.kind = kind;
            shot.sprite = 0xFFFF;
            for (int i = 0; i < 3; ++i)
            {
                shot.pos[i] = pos[i];
                shot.velocity[i] = velocity[i];
            }
            shot.leftMs = ms;
            // A timed grenade's fuse is looked at by its think, ten times a
            // second from when it is let go, and it goes off at the think
            // after the one that finds it run out (TumbleThink, Detonate).
            if (kind == kShotGrenade)
                shot.leftMs = ((ms > 0 ? (ms + 99) / 100 : 1) + 1) * 100;
            return &shot;
        }
        return nullptr;
    }

    /// Throw a piece. When all the places are taken, the one with least
    /// time left gives way.
    inline Gib &gibAdd(ActorWorld &a, int model, int body, const fx *pos, const fx *velocity, int ms)
    {
        const int limit = a.gibLimit < 1 ? 1 : (a.gibLimit > kMaxGibs ? kMaxGibs : a.gibLimit);
        Gib *slot = &a.gibs[0];
        for (int i = 0; i < limit; ++i)
        {
            if (!a.gibs[i].active)
            {
                slot = &a.gibs[i];
                break;
            }
            if (a.gibs[i].leftMs < slot->leftMs)
                slot = &a.gibs[i];
        }
        *slot = Gib();
        slot->active = true;
        slot->model = static_cast<std::uint16_t>(model);
        slot->body = static_cast<std::uint8_t>(body);
        for (int i = 0; i < 3; ++i)
        {
            slot->pos[i] = pos[i];
            slot->velocity[i] = velocity[i];
        }
        slot->leftMs = ms;
        return *slot;
    }

    /// What the model `model` is the pieces of (a breakable's material), or
    /// -1: not a breakable's.
    inline int breakGibMaterial(const ActorWorld &a, int model)
    {
        const BreakGibs *gibs = a.breakGibs;
        for (int k = 0; gibs != nullptr && k < gibs->count; ++k)
        {
            if (gibs->model[k] == model)
                return gibs->material[k];
        }
        return -1;
    }

    /// Find, among the map's models, the two that things come apart into
    /// (by their names: the game's hgibs and agibs; and Opposing Force's
    /// voltigore's, vgibs).
    inline void gibModelsFind(ActorWorld &a, const ModelRef *refs, int count)
    {
        a.humanGibs = a.alienGibs = -1;
#if HLDS_WITH(OPFOR)
        a.voltigoreGibs.value = -1;
#endif
        for (int i = 0; i < count; ++i)
        {
            if (std::strcmp(refs[i].name, "hgibs") == 0)
                a.humanGibs = static_cast<std::int16_t>(i);
            else if (std::strcmp(refs[i].name, "agibs") == 0)
                a.alienGibs = static_cast<std::int16_t>(i);
#if HLDS_WITH(OPFOR)
            else if (std::strcmp(refs[i].name, "vgibs") == 0)
                a.voltigoreGibs.value = static_cast<std::int16_t>(i);
#endif
        }
    }

    /// How many pieces the gib model `model` has (its first body part's
    /// sub-models); 0 if the map has not got it.
    inline int gibPieces(const ActorWorld &a, int model)
    {
        if (model < 0 || model >= a.modelCount || a.models == nullptr || a.models[model].header == nullptr ||
            a.models[model].header->bodyPartCount == 0)
            return 0;
        return a.models[model].bodyParts[0].count;
    }

    /// Whether piece `body` of the gib model `model` has anything to draw.
    inline bool gibBodyDrawn(const ModelView &model, int body)
    {
        for (int b = 0; b < model.header->batchCount; ++b)
        {
            if (model.batches[b].polygons != 0 && model.batchInBody(model.batches[b], body))
                return true;
        }
        return false;
    }

    /// Something made of `material` and as big as the box `mins`..`maxs`
    /// has broken into pieces of the model `model` (its breakGibRef): as
    /// many as piecesBurst throws of its texture and from where, as fast,
    /// for as long -- each one of the model's pieces, tumbling -- and no
    /// more than there is room for. None (0) if the model is not loaded:
    /// then nothing is thrown (never flat triangles in their place).
    inline int breakGibsBurst(ActorWorld &a, const fx *mins, const fx *maxs, int material, int model,
                              const fx *along = nullptr, const MoveWorld *world = nullptr)
    {
        const int pieces = gibPieces(a, model);
        if (pieces == 0)
            return 0;
        const int size[3] = {fxToInt(maxs[0] - mins[0]), fxToInt(maxs[1] - mins[1]), fxToInt(maxs[2] - mins[2])};
        int count = (size[0] * size[1] + size[1] * size[2] + size[2] * size[0]) / 432;
        const int room = a.gibLimit < 1 ? 1 : (a.gibLimit > kMaxGibs ? kMaxGibs : a.gibLimit);
        count = count > 100 ? 100 : count;
        count = count > room ? room : count;
        // (Chances of their own, as piecesBurst's: lookRoll.)
        std::uint32_t roll = lookRoll(a, maxs, lookRoll(a, mins, static_cast<std::uint32_t>(material) + 0x6B00u));
        auto chance = [&roll]() -> std::uint32_t
        {
            roll = roll * 1664525u + 1013904223u;
            return roll >> 8;
        };
        auto within = [&chance](int n) { return static_cast<int>(((chance() & 0xFFFFu) * static_cast<std::uint32_t>(n)) >> 16); };
        int thrown = 0;
        for (int n = 0; n < count; ++n)
        {
            fx at[3], velocity[3];
            if (!burstSpot(world, mins, maxs, chance, at))
                continue;
            ++thrown;
            for (int k = 0; k < 3; ++k)
                velocity[k] = (along != nullptr ? along[k] : 0) + fxFromInt(k == 2 ? within(101) : within(201) - 100);
            const int ms = (2500 + within(1001)) * a.lifePercent / 100;
            // (A piece the cook has left nothing of -- glassgibs' first --
            // is passed over for the next.)
            int body = within(pieces);
            for (int tries = 1; tries < pieces && !gibBodyDrawn(a.models[model], body); ++tries)
                body = body + 1 == pieces ? 0 : body + 1;
            Gib &gib = gibAdd(a, model, body, at, velocity, ms);
            gib.yaw = static_cast<std::uint16_t>(chance());
            gib.pitch = static_cast<std::uint16_t>(chance());
            gib.spin = static_cast<std::int16_t>(30 + within(60));
        }
        return thrown;
    }
} // namespace hldata
