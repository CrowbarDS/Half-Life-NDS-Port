#pragma once

// The cooked level: the file the converter writes for each map and the DS
// reads, <card>/_nds/hl_nds/data/maps/<map>.hlm.
//
// THE SHAPE. A fixed header, a directory of sections, then the sections: each
// one a flat array of fixed-size records, 4-byte aligned. The DS reads the
// whole file into one heap block with one fread and points into it -- there is
// no parsing, no per-record allocation and nothing to free but the block.
// (yas is used for the manifest and the saves, where the data is a graph. A
// level is tables, and tables are what this is.)
//
// THE CONTRACT. LevelView::open() (HlLevelReader.hpp) checks every index a
// record holds into another section before anything uses it, the same promise
// the converter's BspFile makes about a .bsp. The renderer and the hull trace
// run in ITCM with no bounds checks; they can because of that one pass.
//
// VERSIONING. A level file says two things of itself, and this build knows
// three of its own (the "min and target" of it):
//
//   file   version     the format it was written in (the target of the
//                      converter that cooked it)
//   file   minReader   the oldest build that can read it: a change a build
//                      from before it cannot make sense of raises this to the
//                      new version; one it can (an unused field filled in) does
//                      not
//   build  kLevelVersion      the newest format this build writes and knows
//   build  kLevelMinVersion   the oldest format this build still reads
//   build  kLevelSaveSince    the oldest format whose SAVES this build still
//                      accepts (HlSave.hpp): what a save holds of a map is
//                      indices into its records, so only a change to those
//                      moves it
//
// Bump kLevelVersion on ANY change to a record or to what a field means.
// Then raise kLevelMinVersion (and kLevelMinReader) only if the old layout is
// no longer read, and kLevelSaveSince only if saves of the old one would no
// longer find what they point at. A file outside what a build reads is
// refused with "convert again": the source of truth is the player's copy of
// the game and re-cooking is cheap.
//
// Coordinates keep Half-Life's axes (X forward, Y left, Z up). The swap to the
// geometry engine's axes lives in the view matrix, not in the data.
//
// Formats named in comments (Q12, Q30, ...) are defined in HlFixed.hpp.

#include "HlGameBuild.hpp"
#include "HlGame.hpp"
#include <array>
#include <cstdint>
#include <cstring>

#include "HlFixed.hpp"
#include "HlTexture.hpp"

namespace hldata
{
    inline constexpr char kLevelMagic[4] = {'H', 'L', 'D', 'S'};
    inline constexpr std::uint16_t kLevelVersion = 159;
    /// The oldest level format this build reads. (49: a map's textures are
    /// stored in its archive as they are, never compressed, so that one that
    /// streams is read straight in during play. 50: each texture's record
    /// says how many colours its palette has, which is what a streamed one
    /// is given of palette memory; the record is longer. The maps of a
    /// converter before are refused, to be converted again. 70: a track
    /// node's record is longer, its name and its branch: the same. 71: a
    /// track change's flags and waitMs say what kind it is, where it starts
    /// and how fast it goes: without them the tram's lift would not move.
    /// 76: the common sounds are CommonSoundRefs of their own, and Sounds
    /// is the map's own only. 80: a path link's length is in sixteenths of
    /// a unit (kPathLinkShift), which a build before takes for whole units.)
    inline constexpr std::uint16_t kLevelMinVersion = 80;
    /// The oldest build that can read what it writes. (32: what the people
    /// say, after the soldiers' table in Section::Speech, which a build
    /// before would refuse; 33: the round 3 monsters, kinds a build before
    /// has not got; 34: round 4's, the same; 35: round 5's, and the
    /// tanks, mortar fields and wheels; 36: Xen's gravity volumes; 37: the
    /// shotgun shell's ring among the common sounds; 38: no surface across two
    /// leaves, the map's far distance in the header, transition volumes; 39:
    /// the counters, cameras, speakers, gun targets and the rest of round
    /// 39's kinds, Xen's plants, and three items; 40: func_friction's
    /// volumes, and beams that throw sparks. 41 -- a pendulum's damping and
    /// its going back, which a build of 40 reads as none -- and 42 -- the
    /// chargers' own sounds, which it does not play -- do not raise it. 43:
    /// a body falling among the common sounds, and the view models a map
    /// was not cooked with, named in its models to be loaded when needed.)
    /// 44: each node's own surfaces (NodeMarks, NodeSpans), as two sections
    /// a build before does not know of. 45: the long jump module, an item a
    /// build before would refuse. (46, how a box floats, 47, a tank's
    /// sprites, and 48, how a monster_generic is drawn, are in fields 45's
    /// builds leave alone: they read them.) 50: a texture's record is longer
    /// (its palette's colours), which a build before cannot read. (51: a
    /// spark that is switched says so, which a build of 50 reads as one it
    /// may switch anyway. 52: a spark's six sounds, in extra, which a build
    /// before leaves alone. 53: how loud a mover's sounds are, in its pad,
    /// which a build before plays at full. 54: four common sounds of
    /// swimming, a track train's start and a grenade's debris, after those a
    /// build before knows: it reads them as the map's own. 55: an air
    /// tank's own sound among them, the same. 56: what the suit says when
    /// it is taken, in its item word, which a build before refuses. 57: a
    /// wheel only turned by another, which a build before lets be used. 58:
    /// a map's signs, marks of a picture of its own (kDecalSign), which a
    /// build before draws as a speck. 59: triggers the monsters set off,
    /// some of them not the player's, which a build before lets the
    /// player set off. 60: a wheel's return speed, in move[1], which a
    /// build before leaves alone: its wheels stay where they are let go.
    /// 61: the egon's two sprites among the common ones, before the map's
    /// own, which a build before never draws: commonSpritesOf. 62: a ladder
    /// that is not a box names its model in `pad`, which a build before
    /// leaves alone: it climbs its bounds, as it did. 63: how far a brush's
    /// collision reaches past its box, in Brush::pad, which a build before
    /// leaves alone: it passes over the brush by its box, as it did.)
    /// 64: a twelfth group in the soldiers' table (what they call out at
    /// the sight of an alien), which moves the people's talk table after
    /// it: a build before would read it from the wrong place. 65: the
    /// hazard course's rats, a kind a build before has not got, and their
    /// model marked as a DSi's only (kModelRefDsiOnly), which it refuses.
    /// (66: a monstermaker's places past its first three, after every other
    /// actor, which a build of 65 leaves alone: it makes three at once.
    /// 67: the alien slave by its other name, monster_vortigaunt, and a
    /// monster_flyer on its own, after every other actor: a build before
    /// reads them as what they are.) 68: the switched light over a roach's
    /// floor, in its item's top bits, which a build before reads as a
    /// squad's name and may refuse the map for. (69: that light may be one
    /// that flickers by itself, which a build of 68 takes as none.) 70: a
    /// track node's record is longer (its name and its branch), which a
    /// build before cannot read. (72: the families the map needs, in the
    /// header's `families`, which a build before leaves alone. 73: six more
    /// common sounds, kCommonSoundsBefore73, which a build before takes
    /// for the map's own; and a texture of flesh, Material::Flesh, which
    /// it hears as concrete. 74: what breaks is heard from the common
    /// sounds, kCommonSoundsBefore74; its own is gone, and a build before
    /// hears it break in silence. 75: a Breakable's "explodemagnitude" and
    /// "explosion" (its damage, kLogicDirected), which a build before
    /// leaves alone. 76: the common sounds without their names, which a
    /// build before cannot read. 77: a brush the game adds to what is
    /// behind it wears its textures cooked as light (kTextureLight), whose
    /// files a build before does not look for. 78: a sprite's picture may
    /// be A5I3 (kTextureA5I3), which a build before draws as A3I5.) 79:
    /// the smoke among the common sprites, before the map's own, which a
    /// build before takes for the map's first: commonSpritesOf. 80: a path
    /// link's length in sixteenths of a unit, which a build before takes
    /// for whole units -- its monsters' ways all sixteen times too long.
    /// 81: a breakable's material shares extra[1] with the model of its
    /// pieces (breakGibRef), which a build before takes for its material.
    /// 83: the people's talk table says first how many voices it has
    /// (Opposing Force's), which a build before takes for its heading.
    /// 85: one common sound more (CommonSound::EagleShot), which a build
    /// before takes for the map's first own. 86: a map's mark may own a
    /// list (its pieces, MarkPieces), which a build before takes for names
    /// and refuses the map for. 87: sixteen common sounds more (Opposing
    /// Force's soldiers: CommonSound::AllyPain1 on), likewise. 88: four
    /// more (their medic's: CommonSound::EagleReload on), likewise. 89: ten
    /// more (the pipe wrench's: CommonSound::WrenchMiss1 on), likewise. 90:
    /// seven more (the knife's: CommonSound::KnifeSwing1 on), likewise. 91:
    /// two more (the Desert Eagle's sight: CommonSound::EagleSight on). 92:
    /// a monster_generic's low item bit says nothing hurts it
    /// (kGenericUnhurt), which a map cooked before sets from spawnflag 256.
    /// 93: one common sound more (a shock roach's bolt landing:
    /// CommonSound::ShockImpact), which a build before takes for the map's
    /// first own. 94: eight more (the shock trooper's: CommonSound::ShockFire
    /// on), likewise. 95: one more (his roach's bite: CommonSound::RoachBite),
    /// likewise. 96: two more (the shock rifle's charge, and its discharge
    /// under water: CommonSound::ShockRecharge on), likewise. 97: one more
    /// (a sniper rifle's shot: CommonSound::SniperFire), likewise. 98: seven
    /// more (a pit drone's alerts and pains: CommonSound::DroneAlert1 on),
    /// likewise. 99: seven more (a gonome's idles and pains:
    /// CommonSound::GonomeIdle1 on), likewise. 100: three more (the
    /// displacer's ball: CommonSound::DisplacerImpact on), likewise. 101:
    /// four more (the displacer's: CommonSound::DisplacerSpin on),
    /// likewise. 102: a place that hurts may be the monsters' alone
    /// (kLogicNoPlayer), which a build before would hurt the player in.
    /// 103: four more common sounds (the spore launcher's:
    /// CommonSound::SporeFire on), which a build before takes for the
    /// map's first own. 104: one more (a spore plant's: CommonSound::
    /// SporeAmmo), likewise. 105: eight more (a voltigore's alerts, pains
    /// and charge: CommonSound::VoltigoreAlert1 on), likewise. 106: seven
    /// more (the barnacle grapple's, and a barnacle's other two chews:
    /// CommonSound::GrappleFire on), likewise; and one more common sprite
    /// (its tongue: CommonSprite::Tongue), which a build before takes for
    /// the map's first own. 107: thirteen more common sounds (the pit
    /// worm's: CommonSound::PitWormAlert on), which a build before takes
    /// for the map's first own. 108: one more (the M249's reload:
    /// CommonSound::SawReload2), likewise. 109: five more (the sniper
    /// rifle's: CommonSound::SniperBolt1 on), likewise. 110: four more (a
    /// baby voltigore's: CommonSound::VoltigoreAttack1 on), likewise. 111:
    /// Section::Speech ends with the people's own lines (kOwnLineWords),
    /// which a build before takes for lines of the talk table and refuses
    /// the map for. 112: a kind and a voice more (the drill sergeant's:
    /// ActorKind::DrillSergeant, kVoiceDrill), which a build before has no
    /// table for. 113: the recruit's likewise: ActorKind::Recruit,
    /// kVoiceRecruit. 115: four more sounds (a rope's: CommonSound::RopeGrab
    /// on), which a build before takes for the map's first own. 117: an
    /// item more (the penguin: ItemKind::Penguin), which a build before
    /// refuses. 118: a logic kind more (what a match starts each life
    /// with: LogicKind::PlayerEquip), likewise. 119: Opposing Force's
    /// Capture the Flag -- two kinds (ActorKind::CtfFlag, CtfBase), five
    /// items (ItemKind::CtfRegeneration on) and three entity classes
    /// (EntityClass::CtfSpawn on), likewise. 120: a team's
    /// game_player_equip says its team (LogicKind::PlayerEquip's extra[1]),
    /// which a build before gives no one. 121: Opposing Force's mortar --
    /// a kind (ActorKind::Mortar) and two logic kinds (LogicKind::Mortar,
    /// MortarWheel), which a build before refuses. 122: Opposing Force's
    /// gene worm -- a kind (ActorKind::GeneWorm), which a build before
    /// refuses, and four more common sounds (its idle cries: CommonSound::
    /// GeneWormIdle1 on), which it takes for the map's first own. 123:
    /// Opposing Force's nuclear bomb -- a kind (ActorKind::NuclearBomb),
    /// which a build before refuses, and three more common sounds (its
    /// ticking and its button's: CommonSound::NukeTicking on), likewise.
    /// 124: Opposing Force's capture points -- a logic kind
    /// (LogicKind::CtfGeneric), which a build before refuses. 125: one
    /// more common sprite (a glow shell's picture: CommonSprite::
    /// ShellChrome), which a build before takes for the map's first own.
    /// 126: an ambient_generic's LogicSound holds how its pitch and volume
    /// change as it plays (AmbientRamp), which a build before takes for
    /// sounds it has not got. 127: twelve more common sounds (They
    /// Hunger's zombies' other voices: CommonSound::ZombieCopAlert on),
    /// which a build before takes for the map's first own. 128: a They
    /// Hunger track train's LogicSound "locked" is its own start, which a
    /// build before leaves for Half-Life's. 129: a They Hunger suit's
    /// item word may have kItemSuitNoHev, which a build before refuses.
    /// 130: a They Hunger zombie's, guard's, scientist's or apache's
    /// squad bits are its health (actorOwnHealth), which a build before
    /// may refuse as a name there is not. 131: They Hunger's weapons and
    /// their ammunition, items (ItemKind::Shovel on) a build before
    /// refuses. 132: two more common sounds (They Hunger's AP9's and
    /// Taurus's shots: CommonSound::Ap9Fire on), which a build before
    /// takes for the map's first own. 133: one more, They Hunger's
    /// rifles' shot, CommonSound::ThSniperFire. 134: three more, their
    /// chaingun's, CommonSound::ChaingunSpinUp on. 135: one more, their
    /// medkit's with no charge left, CommonSound::MedkitDeny. 136: their
    /// flamethrower's sound, CommonSound::FlameFire, and its flame's
    /// sprite, CommonSprite::Flame. 137: five more, its skeletons', from
    /// CommonSound::KellyBullet1; and the pistol set down with its silencer
    /// on, an item (ItemKind::SilencedGlock) a build before refuses. 138:
    /// twelve more, its chicken's and hand's, from CommonSound::ChickenIdle1;
    /// and those two, headcrabs a build before would take for one. 139:
    /// nineteen more, its zombie bull's, from CommonSound::BullWhip1; and
    /// that, a kind a build before refuses, and its megasquid, a bullsquid
    /// a build before would take for one. 140: six more, its baby
    /// kelly's and its houndeye's bite, from CommonSound::BabyKellyAlert;
    /// and those, an alien slave a build before would take for one, and a
    /// houndeye that bites, which one before would have blast. 141: seven
    /// more, its Cyber Franklin's, from CommonSound::FranklinAlert; and he,
    /// an alien grunt a build before would take for one. 143: a DSi's finer
    /// texture may be finer on one side only (kTextureDsiFinerKeepS, KeepT),
    /// which a build before would draw doubled on both. 144: Opposing
    /// Force's soldiers of the player's side count their guns as their
    /// model does, MP5 first and none last (ActorWorld::oldAllyGuns), which
    /// a build before would take for none first. 145: one more, Otis's
    /// shot, from CommonSound::OtisShot, which a build before would take
    /// for the map's first own. 146: a tentacle's top bits are how far it
    /// turns and what its taps sound of, which a build before would take
    /// for a squad's name. 147: Opposing Force's Black Ops who holds his
    /// place -- a logic kind (LogicKind::StandGround), which a build before
    /// refuses. 148, read by a build of 147: Capture the Flag's lines
    /// (kMessageCtf), which it leaves unsaid. 149: Capture the Flag's
    /// sounds, from CommonSound::CtfFlagTakenBm, which a build before would
    /// take for the map's first own. 150: a Capture the Flag power-up's
    /// kItemCtfRandomPlace, which a build before refuses. 151, read by a
    /// build of 150: Capture the Flag's scoring rules (EntityClass::
    /// CtfDetect's reserved[1]), which it does without. 152, read by a
    /// build of 150: on a map of a match, after all its actors, the boxes
    /// its players leave when they die (dormant weaponboxes, HlNetGame.hpp),
    /// which it leaves asleep. 153: Opposing Force's pictures on the screen
    /// of a map's own -- a logic kind (LogicKind::HudIcon), which a build
    /// before refuses: only a map that has one says so, kLevelHudIconReader.
    /// 154: a sky's four sides round the horizon twice as fine on a DSi
    /// (kTextureDsiFiner on a kTextureSky), which a build before would draw
    /// a quarter of: only a map that has them says so, kLevelSkyFinerReader.
    /// 155: an actor tinted by his floor's light (actorLightChannel), whom a
    /// build before draws dark.
    /// 156: the furniture of a heavy map in the world's surfaces
    /// (kBrushInWorld), and far copies of its parts (kLeafFar), which a build
    /// before would refuse: only a map that has them says so,
    /// kLevelFarCellReader. 157: Decay's wall units that move, and its still
    /// models that hang (PosePart), which a build before holds still, on the
    /// floor. 158: what the suit says of a battery, after a map's other
    /// lines (LevelHeader::powerLines): a build before says nothing. 159: how
    /// a beam's light comes and goes (kBeamFxShift): it keeps the same.)
    inline constexpr std::uint16_t kLevelMinReader = 150;
    /// The least reader of a map with a LogicKind::HudIcon (the converter
    /// writes it as the map's own minReader).
    inline constexpr std::uint16_t kLevelHudIconReader = 153;
    /// ... and of one whose sky a DSi has finer.
    inline constexpr std::uint16_t kLevelSkyFinerReader = 154;
    /// ... and of one with far copies (kLeafFar).
    inline constexpr std::uint16_t kLevelFarCellReader = 156;
    /// The oldest level format whose saves are still read.
    /// 26 -> 27 added multiplayer fields, 27 -> 28 added texture table fields,
    /// 28 -> 29 a func_train's global name (extra[3], 0 before: read as
    /// none), 29 -> 30 the later weapons' items (cooked after every other
    /// actor) and sounds (after the others: kCommonSoundsBefore30), 30 -> 31
    /// the last four weapons and the weaponbox (items cooked after even
    /// those, sounds after theirs: commonsOf), 31 -> 32 what the people say
    /// and a guard's pistol to drop (an item cooked after all of those),
    /// 32 -> 33 the cockroach, leech, alien grunt, controller and snark
    /// (cooked after every other actor; their sounds after the others) and
    /// the nodes in the air (after those on the ground and in the water),
    /// 33 -> 34 the osprey, gargantua, ichthyosaur, assassin, baby crab and
    /// dead scientist in the suit (cooked after every other actor, as round
    /// 3's are; their sounds after the others), none that a save points at;
    /// 34 -> 35 the tanks, mortar fields and wheels (records a map had none
    /// for: a save of such a map is of other records, and is refused) and
    /// round 5's monsters (after round 4's).
    inline constexpr std::uint16_t kLevelSaveSince = 26;
    /// LevelHeader::farUnits: never nearer than this, never farther than that.
    /// The most actors a map may have of its own (the converter refuses one
    /// with more, the reader does not read it): with the visitors, what the
    /// runtime's per-actor caches hold (ModelDraw::kActorSlots).
    inline constexpr int kMaxMapActors = 508;
    inline constexpr int kLevelFarLeast = 1536;
    inline constexpr int kLevelFarMost = 8192;
    /// What the 3D engine is given to draw, kept under the
    /// hardware's polygons and vertices limit.
    inline constexpr int kPassPolygons = 1700;
    inline constexpr int kPassVertices = 5200;
    /// A map whose worst view (the header's worst, as it is seen: the
    /// converter's flood through the portals from every leaf, every way --
    /// Portals.cpp's seenWorst) is more than a pass has room for: it has the
    /// fog on always (WorldDraw::govern), so that what is left out of its
    /// worst views at the far end is never an edge.
    inline constexpr bool levelIsHeavy(unsigned worstPolygons, unsigned worstVertices)
    {
        return worstVertices > kPassVertices || worstPolygons > kPassPolygons;
    }
    /// Whether this build can read a level file that says `version` and `minReader` of itself.
    inline constexpr bool levelVersionOk(std::uint16_t version, std::uint16_t minReader)
    {
        return version >= kLevelMinVersion && minReader <= kLevelVersion;
    }
    /// Whether a save made against maps of level format `version` is still about the maps this build reads.
    inline constexpr bool levelSaveVersionOk(std::uint16_t version)
    {
        return version >= kLevelSaveSince && version <= kLevelVersion;
    }

    enum class Section : std::uint16_t
    {
        Planes,     ///< Plane
        PlaneTypes, ///< u8, parallel to Planes: 0/1/2 = exactly +X/+Y/+Z, 3 = other
        Nodes,      ///< Node: the render tree (hull 0)
        Leaves,     ///< Leaf; leaf 0 is the shared solid leaf
        Marks,      ///< u16: surface indices, grouped per leaf
        Vis,        ///< u8: the BSP's run-length visibility rows, unchanged
        Surfaces,   ///< Surface: world model first, sorted by texture
        GxStream,   ///< u32: packed geometry-engine command words
        Models,     ///< Model; model 0 is the world
        ClipNodes,  ///< ClipNode: hulls 1 (standing) and 3 (crouched), and the world's 2 (large)
        Textures,   ///< TextureRef
        Entities,   ///< EntityRecord
        EntityText, ///< u8: empty (the entity lump was here; it is the converter's, and stays on the PC)
        LightPatch, ///< LightPatch: the vertex colours that lights which change change
        Brushes,    ///< Brush: the map's brush entities (doors, grates, glass...)
        BrushLeaves, ///< u16: the world leaves each brush touches, grouped per brush
        Logic,      ///< LogicRecord: the entities that do something
        LogicAux,   ///< LogicAux: lists hanging off logic records
        PathCorners, ///< PathCorner: the stops of every train's route
        NameHashes, ///< u32, indexed by name id: nameHash() of each name; [0] is 0
        Landmarks,  ///< Landmark: the points two neighbouring maps have in common
        Strings,    ///< u8: NUL-terminated strings records point into (map names)
        ModelRefs,  ///< ModelRef: the models the map's actors are made of
        Actors,     ///< ActorRecord: the people and props that are models
        PathNodes,  ///< PathNode: where something that walks can stand (info_node)
        PathNext,   ///< PathLink: the ways on from each node, grouped per node
        /// SoundRef: the map's own sounds, numbered after the common ones
        /// (CommonSounds; LevelView::sound has them all).
        Sounds,
        LogicSounds, ///< LogicSound, parallel to Logic: what each record sounds like
        Sentences,  ///< SentenceRecord: the spoken lines the map has
        SentenceWords, ///< SentenceWord: grouped per sentence
        Rooms,      ///< RoomRecord: what the map's rooms sound like (env_sound)
        Sprites,    ///< SpriteRef: the sprites the map draws (HlSprite.hpp); the common ones first
        /// u16, kSpeechGroups * kSpeechLines of them (or none): for each
        /// thing a soldier may call out, the Sentences that say it; 0xFFFF
        /// where there are fewer. Then the people's talk table (kVoice*),
        /// and from version 111 their own lines (kOwnLineWords).
        Speech,
        Messages,   ///< MessageRecord: what the map writes on the screen (env_message)
        ModelSounds, ///< ModelSound: the sounds the map's models make as they move, by name
        /// u16: surface indices, grouped per render-tree node: the surfaces
        /// that lie on each node's plane (the BSP's node.firstface), which
        /// the game draws whenever the node is gone through.
        NodeMarks,
        NodeSpans, ///< NodeSpan, parallel to Nodes: each node's run of NodeMarks
        /// CommonSoundRef, one for each of the common sounds (HlSound.hpp's
        /// CommonSound): how each is cooked, if the map keeps it. Its name
        /// is its path's: not in the file.
        CommonSounds,
        Count
    };
    inline constexpr int kSectionCount = static_cast<int>(Section::Count);

    struct SectionDir
    {
        std::uint32_t offset; ///< from the start of the file, a multiple of 4
        std::uint32_t size;   ///< in bytes, before padding
        std::uint32_t count;  ///< records
    };

    /// The lines the suit has for its power (sentences.txt's HEV_0P to
    /// HEV_19P): one for each five in a hundred.
    inline constexpr int kSuitPowerLines = 20;

    struct LevelHeader
    {
        char magic[4];
        std::uint16_t version;
        std::uint16_t sectionCount;
        std::uint32_t fileSize;
        std::uint32_t crc32; ///< of every byte after this header
        std::int16_t mins[3]; ///< world bounds, whole units
        std::int16_t maxs[3];
        std::uint16_t visLeafCount; ///< leaves 1..n have a visibility row
        /// The most the PVS of any one leaf lists, before the runtime's own
        /// frustum and distance culling. What the fog renderer is judged from.
        std::uint16_t worstPolygons;
        std::uint16_t worstVertices;
        /// The map's sky: one more than the index in Textures of the first
        /// of its six sides (in the order right, back, left, front, up,
        /// down); 0 for a map with no sky.
        std::uint16_t skyTexture;
        /// What the player holds: one more than the index in ModelRefs of the
        /// first-person model drawn in front of the view; 0 for none.
        std::uint16_t viewModel;
        /// The oldest build that can read this file.
        std::uint16_t minReader;
        /// The most texels of texture the PVS of any one leaf lists, at the
        /// sizes they are cooked at; what the streaming of textures is sized from.
        std::uint32_t worstTexels;
        /// How far anything of the map can be seen from anywhere in it (the
        /// converter's portal flood, Portals.cpp): the view is never drawn
        /// farther. Whole units, kLevelFarLeast..kLevelFarMost; 0 = not known.
        std::uint32_t farUnits;
        /// The game's families (GameFamily) the map's actors need, with
        /// kLevelFamiliesKnown: what is loaded before the map
        /// (source/game/Families.hpp). 0 in a file cooked before 72: every
        /// family is loaded.
        std::uint8_t families;
        std::uint8_t pad;
        /// What the suit says as a battery charges it (kSuitPowerLines of
        /// them, in a row): one more than the first's index in Sentences; 0
        /// in a map with no battery to take, or cooked before 158.
        std::uint16_t powerLines;
        /// The fogs of the map's liquids, as the eye in one sees it (a
        /// leaf's kLeafFog slot, 1..3, is which): kLiquidFog* words, 0 for
        /// none. (0 in a map cooked before they were kept: a dimmer view.)
        std::uint32_t liquidFogs[3];
    };
    inline constexpr int kLiquidFogs = 3;
    /// LevelHeader::liquidFogs: there is one; its colour (RGB555, the
    /// liquid texture's palette entry 3) in the low 15 bits, and its
    /// thickness (entry 4's red: HlFog.hpp liquidFogTable) in bits 16..23.
    inline constexpr std::uint32_t kLiquidFogThere = 1u << 31;
    inline constexpr std::uint16_t liquidFogColour(std::uint32_t fog) { return static_cast<std::uint16_t>(fog & 0x7FFF); }
    inline constexpr int liquidFogDensity(std::uint32_t fog) { return static_cast<int>((fog >> 16) & 0xFF); }

    struct Plane
    {
        std::int32_t normal[3]; ///< Q30
        fx dist;                ///< Q12
    };

    inline constexpr std::uint8_t kPlaneAxisX = 0;
    inline constexpr std::uint8_t kPlaneAxisY = 1;
    inline constexpr std::uint8_t kPlaneAxisZ = 2;
    inline constexpr std::uint8_t kPlaneOther = 3;

    struct Node
    {
        std::uint16_t plane;
        /// [0] in front of the plane, [1] behind. Negative: -(leaf + 1).
        std::int16_t children[2];
        std::int16_t mins[3]; ///< whole units
        std::int16_t maxs[3];
        std::uint16_t parent; ///< kNoParent at the root
    };
    inline constexpr std::uint16_t kNoParent = 0xFFFF;

    /// A node's own surfaces: `count` of NodeMarks from `first`.
    struct NodeSpan
    {
        std::uint16_t first;
        std::uint16_t count;
    };
    static_assert(sizeof(NodeSpan) == 4);

    struct Leaf
    {
        std::int32_t visOfs; ///< into Vis; -1 = sees everything
        std::int16_t mins[3];
        std::int16_t maxs[3];
        std::uint16_t firstMark;
        std::uint16_t markCount;
        std::uint16_t parent; ///< the node this leaf hangs from
        std::int8_t contents; ///< kContents*
        std::uint8_t flags;   ///< kLeaf*
    };
    /// Sky can be seen from this leaf: the sky box is drawn only then.
    inline constexpr std::uint8_t kLeafSeesSky = 1;
    /// Which of LevelHeader::liquidFogs (1..3) the eye in this leaf of
    /// liquid sees; 0: none. (A brush of liquid's leaves have its own.)
    inline constexpr int kLeafFogShift = 1;
    inline constexpr std::uint8_t kLeafFogMask = 3 << kLeafFogShift;
    /// Not a place: a simpler copy of a part of the map, drawn in its stead
    /// from afar (the converter's FarCells.hpp). After every real leaf. The
    /// part is the branch of the render tree under node `parent`, on its
    /// back side with kLeafFarBack; `mins`..`maxs` hold what is drawn of it,
    /// `visOfs` is how far off that is to be, in units.
    inline constexpr std::uint8_t kLeafFar = 8;
    inline constexpr std::uint8_t kLeafFarBack = 16;
    /// How much nearer the eye has to come before a copy is put away again
    /// than it was off when it came, in units: one who stands about that far
    /// off does not see the part change back and forth.
    inline constexpr std::int32_t kFarCellMargin = 32;
    /// The eye has gone further than this each way in one pass: it was put
    /// there, and did not walk (units).
    inline constexpr std::int32_t kFarEyeJump = 64;
    /// The distance (fx) of the plane, straight up, that every eye is in
    /// front of: a surface on it has several planes of its own.
    inline constexpr std::int32_t kPlaneBelowAll = -(32768 << 12);

    inline constexpr std::int8_t kContentsEmpty = -1;
    inline constexpr std::int8_t kContentsSolid = -2;
    inline constexpr std::int8_t kContentsWater = -3;
    inline constexpr std::int8_t kContentsSlime = -4;
    inline constexpr std::int8_t kContentsLava = -5;
    inline constexpr std::int8_t kContentsSky = -6;

    /// One drawable piece of the map: a ready-made run of geometry-engine
    /// commands and what the renderer needs to decide whether to send it.
    ///
    /// A surface is a GROUP of the map's faces -- neighbours on one plane with
    /// one texture -- so that vertices they share are sent once (the
    /// converter's MeshOptimize). One plane means one back-face test decides
    /// for all of it.
    struct Surface
    {
        std::uint32_t gxOfs;    ///< first word in GxStream
        std::uint16_t gxWords;
        /// Plane index in the low 15 bits; bit 15 set when the face looks down
        /// the plane's back, i.e. is visible from BEHIND it.
        std::uint16_t planeRef;
        std::int16_t center[3]; ///< whole units
        std::uint16_t radius;   ///< whole units, rounded up
        std::uint16_t texture;  ///< into Textures, or kNoTexture
        std::uint16_t polygons; ///< polygon RAM this surface uses
        std::uint16_t vertices; ///< vertex RAM this surface uses
        std::uint8_t flags;
        std::uint8_t pad;
    };
    /// A surface drawn in a flat colour (a brush with render mode "colour").
    inline constexpr std::uint16_t kNoTexture = 0xFFFF;
    inline constexpr std::uint16_t kSurfacePlaneBack = 0x8000;
    inline constexpr std::uint16_t kSurfacePlaneMask = 0x7FFF;
    /// Surface::flags: the surface lies inside a body of liquid, under its
    /// top -- only leaves full of liquid list it. The game's liquids in the
    /// world are opaque, so from out of the liquid it cannot be seen, and is
    /// not drawn (a floor 2 units under a pool would otherwise show through
    /// it: of1a4's slime). Set at load, not by the converter
    /// (markUnderLiquid).
    inline constexpr std::uint8_t kSurfaceUnderLiquid = 1;

    struct Model
    {
        std::int16_t mins[3]; ///< whole units
        std::int16_t maxs[3];
        fx origin[3];
        /// Root of the render tree: a node, or -(leaf + 1) for a model with no
        /// tree of its own.
        std::int32_t headNode;
        /// Roots in ClipNodes; negative when the whole hull is one contents value.
        std::int32_t clipStanding;
        std::int32_t clipCrouched;
        /// The hull of something 64 units across and as high (the game's
        /// third): the world's only. What is that wide may stand only where
        /// this is not solid. A brush's is empty.
        std::int32_t clipLarge;
        std::uint16_t firstSurface;
        std::uint16_t surfaceCount;
    };

    struct ClipNode
    {
        std::uint16_t plane;
        /// [0] in front, [1] behind. Negative: a kContents* value.
        std::int16_t children[2];
        std::uint16_t pad;
    };

    struct TextureRef
    {
        char name[16];        ///< lower-case, NUL padded; the file is tex/<name>.htx
        std::uint16_t width;  ///< as cooked: a power of two
        std::uint16_t height;
        std::uint16_t sourceWidth; ///< as the game had it
        std::uint16_t sourceHeight;
        std::uint32_t flags; ///< kTexture* (HlTexture.hpp)
        /// A texture that is more than one picture (the game's '+'
        /// textures): how many its cycle has, ten a second, this one first
        /// and the rest straight after it in Textures (1: it is still). And
        /// its other face -- what a brush shows when its "frame" is set: a
        /// light off, a button in, a charger empty -- where that starts and
        /// how many pictures it has (kNoTexture: it has none).
        std::uint8_t frames;
        std::uint8_t otherFrames;
        std::uint16_t other;
        /// The average of the texture's own colour, drawn in while the
        /// texture itself is not in video memory. 0x7FFF when not known.
        std::uint16_t average;
        /// The percentage of map leaves whose PVS lists a surface wearing it.
        /// The textures every view wants are kept resident in video memory.
        std::uint8_t share;
        /// How much smaller a console sent the map has it (every texture in
        /// video memory at once, none streamed): halvings of its width in
        /// the low four bits, of its height in the high four. The host's
        /// level only says it; the guest's has it done (the converter's
        /// Pack: its size, and its surfaces' coordinates) and says 0.
        std::uint8_t guestHalvings;
        /// How many colours its palette has, as cooked (two bytes each): a
        /// streamed texture is given that much of palette memory. 0 when it
        /// was not cooked (a map converted without textures).
        std::uint16_t paletteColours;
        std::uint16_t spare;
    };

    /// How a brush entity is drawn. From the entity's "rendermode" and
    /// "renderamt", by the rules the PC engine applies.
    enum class RenderClass : std::uint8_t
    {
        Opaque, ///< like the world
        /// "Solid" mode: '{' textures have real holes. Those textures are
        /// A3I5; the polygons are sent at full alpha.
        Cutout,
        /// "Texture", "glow" and "additive" modes: the whole brush is
        /// see-through by `alpha`. Glass.
        Blend,
        Colour, ///< "colour" mode: no texture, a flat colour at `alpha`
        /// Not drawn at all -- a blended mode with amount 0, or a class that
        /// is never visible (triggers, ladders). It can still be solid.
        Hidden,
    };

    inline constexpr std::uint8_t kBrushSolid = 1;   ///< the player collides with it
    inline constexpr std::uint8_t kBrushHasPivot = 2; ///< built round its origin: it can turn
    inline constexpr std::uint8_t kBrushStartsOff = 4; ///< absent until something switches it on
    /// It turns about something other than the vertical, so the box that
    /// holds it at any angle is a cube round its pivot, not a square column.
    inline constexpr std::uint8_t kBrushTumbles = 8;
    /// It travels far from where it was built (a tram): which leaves it can
    /// be seen from is not known ahead of time, so it is tested against the
    /// view alone.
    inline constexpr std::uint8_t kBrushRoams = 16;
    /// Not seen until an env_render shows it (HlLogic's `look`).
    inline constexpr std::uint8_t kBrushStartsUnseen = 32;
    /// In the way of nothing but the monsters the map keeps out of it (a
    /// func_monsterclip: the game's FL_MONSTERCLIP; kActorLightMonsterClip).
    /// Never drawn, never solid to the player. (From level version 84.)
    inline constexpr std::uint8_t kBrushMonsterClip = 64;
    /// What it looks like is in the world's own surfaces, listed by the
    /// leaves (the furniture of a map too heavy to draw entity by entity):
    /// its Model has none, and it is only in the way. (From level version
    /// 156.)
    inline constexpr std::uint8_t kBrushInWorld = 128;

    /// One brush entity: a piece of the map that is its own object -- a door,
    /// a grate, a pane of glass, an invisible wall.
    ///
    /// Its geometry is a Model (surfaces and clip hulls) in the model's own
    /// space; `origin` is where that space sits in the world. For most brushes
    /// that is zero and the model is already in world coordinates; a brush
    /// made to turn is built round its pivot and placed by its origin.
    struct Brush
    {
        std::uint16_t model;       ///< into Models; never 0
        std::uint8_t renderClass;  ///< RenderClass
        std::uint8_t alpha;        ///< 1..31: the polygon alpha it is drawn with
        std::uint8_t flags;        ///< kBrush*
        /// For a body of liquid (func_water): what it is full of, as a
        /// kContents* value stored unsigned; 0 for every other brush.
        std::uint8_t kind;
        std::uint16_t colour;      ///< RGB555, for RenderClass::Colour
        fx origin[3];
        std::int16_t mins[3];      ///< world bounds at rest, whole units
        std::int16_t maxs[3];
        /// The world leaves its bounds touch, in BrushLeaves: it is drawn when
        /// any of them is visible.
        std::uint16_t firstLeaf;
        std::uint16_t leafCount;
        std::uint16_t logic;       ///< its LogicRecord, or kNoLogic if it only stands there
        /// How far what stops the player (its clip hulls) reaches past
        /// mins..maxs, in whole units (at most kBrushReachMost): a clip brush
        /// in front of a pane of glass. MoverHull::pad. (0 in a map cooked
        /// before 63.)
        std::uint16_t pad;
    };
    /// The most Brush::pad says: how far past a brush's box its collision
    /// is looked for at all. (In the game's own maps a clip brush reaches 21
    /// units past its box at most; what reaches further -- a few hundred
    /// units, in c1a4b -- is the hulls' own making: plates and wedges a few
    /// units thin, from the bevels the map compiler adds, where nobody can
    /// stand.)
    inline constexpr int kBrushReachMost = 256;
    inline constexpr std::uint16_t kNoLogic = 0xFFFF;

    // The three angles of a brush, in the order the game's maps give them.
    inline constexpr int kPitch = 0; ///< about the brush's Y: positive tips its front down
    inline constexpr int kYaw = 1;   ///< about the vertical: positive turns left
    inline constexpr int kRoll = 2;  ///< about the brush's X

    /// What a logic record is. The set is deliberately small: these are the
    /// entities that make the first chapters' doors open and lifts run.
    enum class LogicKind : std::uint8_t
    {
        /// Does nothing when used. It exists so that it can be NAMED: removed
        /// by a killtarget, or switched by something that only needs it to be
        /// there.
        Static,
        Door,
        Button,
        /// Something that breaks: it vanishes and fires its target. extra[0]
        /// is how much damage it takes, extra[1] what it is made of (7 is the
        /// glass that never breaks). It breaks when used by name; when stood
        /// on, if kLogicPressure; when hit, unless kLogicTriggerOnly. Its
        /// `damage`: the explosion it goes off with (its "explodemagnitude":
        /// 0, none).
        /// (extra[1]'s high half: the model its pieces are, breakGibRef.)
        Breakable,
        WallToggle,     ///< used: appears / disappears
        TriggerOnce,    ///< a volume: fires when the player enters, once
        TriggerMultiple, ///< ... and again after `waitMs`
        TriggerAuto,    ///< fires by itself when the map starts
        TriggerRelay,   ///< used: fires its target with its own use type
        MultiManager,   ///< used: fires a list of targets, each after its own delay
        MultiSource,    ///< an AND gate: fires when every entity targeting it is on
        /// A brush that travels from path corner to path corner. Lifts are
        /// these as often as they are doors.
        Train,
        /// Not something that acts: a volume (mins/maxs) inside which the
        /// player climbs. It is a logic record so that it can be removed by
        /// name like anything else. `pad`: for one that is not a box (a
        /// leaning or turned ladder), its model -- 0 for a box.
        Ladder,
        /// A door that turns about an axis through its origin: extra[0] says
        /// which angle it is (0 pitch, 1 yaw -- the ordinary hinge -- 2 roll).
        DoorRotating,
        /// The way into the next map: a volume (mins/maxs) that works by being
        /// walked into (kLogicTouch) or by being fired by name. extra[0] is
        /// the map's name in Strings, extra[1] the landmark's hash, extra[2]
        /// the hash of a name to fire in the new map and extra[3] how many
        /// milliseconds after arriving.
        ChangeLevel,
        /// Sets a state that outlives the map (extra[0]: its hash). extra[1]
        /// is what using it does: 0 off, 1 on, 2 dead, 3 toggle. With
        /// kLogicStartOpen it sets extra[2] (0 off, 1 on, 2 dead) when the
        /// map starts, if the state is not known yet.
        EnvGlobal,
        /// A brush that spins: a fan. extra[0] is the angle it turns (as for
        /// DoorRotating), `speed` its full speed in turns * 65536 a second
        /// (negative: the other way), extra[1] how much speed it gains or
        /// loses every tenth of a second while spinning up or down.
        /// kLogicStartOpen: spinning from the start. kLogicToggle: it spins UP
        /// gradually too (it always spins down gradually).
        Rotating,
        /// A train that follows a track of path_tracks and turns to face along
        /// it: the tram. Its brush is placed by its origin, `height`
        /// (extra[1], Q12) above the track. `speed` is its speed when
        /// started, extra[3] the speed it starts the map at (Q12), extra[0]
        /// the distance between its "wheels" (Q12): how far ahead it looks to
        /// know which way to face. extra[2] is the hash of its global name,
        /// by which the same train is found in the next map; firstAux is the
        /// track node it starts at. kLogicSelfDriven: track nodes set its
        /// speed, and nobody drives it. mins/maxs: where the player stands to
        /// drive it (its func_traincontrols), in the train's own space as it
        /// was built; all zero, its own box and 72 units above (the game's).
        /// kLogicForwardOnly: it is never driven backwards.
        TrackTrain,
        /// A platform that carries a train between the end of one track and
        /// the start of another, up or down. `move` is its travel from the
        /// top, extra[0] how far it turns on the way (turns * 65536, signed:
        /// at the top it is turned that far, at the bottom not at all),
        /// extra[1] the node of the upper track, extra[2] that of the lower,
        /// extra[3] the name id of its train. waitMs is the share of the way
        /// it covers in a millisecond (of kFractionOne). kLogicStartOpen: it
        /// starts at the bottom. kLogicSelfDriven: a func_trackautochange,
        /// set off by its train at the end it starts at, carrying it to the
        /// other and sending it on there; without, a
        /// func_trackchange, which anything uses and which leaves the train
        /// where it lands.
        TrackChange,
        /// A box the player shoves about. It is a Breakable as well if
        /// kLogicBreaks. extra[2] is the fastest it can be pushed (Q12 units
        /// a second), extra[3] which of the player's two hulls it moves
        /// through the world as (0 standing, 1 crouched). `speed`: how it
        /// floats, the lift a unit of its depth in water gives it (units a
        /// second, a second); 0, it sinks.
        Pushable,
        /// A volume (mins/maxs) that hurts whoever is in it: extra[0] is the
        /// damage a second (signed: a negative one heals). Used, it switches
        /// on and off; kLogicStartOpen is "starts off". extra[2] with
        /// kGeneWormHit: Opposing Force's gene worm's claw
        /// (trigger_geneworm_hit) -- one blow every two seconds instead, of
        /// its low three bytes' damage by skill (easy, medium, hard).
        TriggerHurt,
        /// A volume that pushes whoever is in it along `move` (Q12 units a
        /// second): the player's base velocity while they are in it, which
        /// upwards is an acceleration (pm_shared's). kLogicFireOnce: it adds
        /// `move` to their velocity once, and is gone.
        TriggerPush,
        /// A volume that puts whoever enters it at `move`, facing extra[0]
        /// (turns * 65536).
        TriggerTeleport,
        /// A volume that saves the game the first time the player enters it.
        AutoSave,
        /// A scripted sequence: takes an actor, has it walk to a mark and act
        /// something out, and fires its target when that is done. `move` is
        /// the mark and `speed` the way to face there (turns * 65536).
        /// extra[0] is the actor's name id, or 0 to take the nearest actor of
        /// kind `damage - 1` within `waitMs` units; extra[1] the clip to hold
        /// until triggered and extra[2] the clip to act out (nameHashes, 0 =
        /// none); extra[3] how it gets to the mark (kScriptMove*).
        /// kLogicStartOpen: it starts by itself.
        Script,
        /// A monstermaker: puts one of its actors (the dormant ones from
        /// extra[0], extra[1] of them) where it is. extra[2] is how many it
        /// may make in all (0: no end to them), `waitMs` the time between
        /// two while it is on (kLogicStartOpen: on from the start;
        /// kLogicToggle: one each time it is used instead). Its target is
        /// fired for each one made. From version 66, extra[3]: more places,
        /// past its first three, in a block after every other actor (the
        /// first in its low 16 bits, how many in its top 16): makerPlace.
        Maker,
        /// A wall unit that gives health (or, the other, armour) while USE
        /// is held on it. How much it holds is the game's level's
        /// (chargerCapacity); extra[0] is the easy level's, which a build of
        /// before level 42 used. Its LogicSound: `unlocked` as it starts,
        /// `move` its loop while it gives, `locked` as it refuses. Decay's,
        /// models (HlUnits.hpp; from version 157): extra[1] its arm, an
        /// actor, plus one; extra[2] the health one's tank, the same, or the
        /// suit one's arc, a Beam record, plus one.
        HealthCharger,
        SuitCharger,
        /// Something heard at a place (`move`): extra[0] is the sound (into
        /// Sounds), or a sentence if extra[3] is 1; extra[1] how far it
        /// carries in units (0: everywhere); extra[2] how loud, 0..127.
        /// kLogicToggle: it loops, and using it starts and stops it
        /// (kLogicStartOpen: it starts the map playing). Otherwise each use
        /// plays it once. Its target, if it has one, is fired when it is
        /// used (a scripted_sentence).
        Ambient,
        /// Starts a track of the game's music: extra[0] is its number. A
        /// volume (mins/maxs) walked into once (kLogicTouch), or used.
        Music,
        // What is only seen (and felt): HlEffects.hpp.
        /// A sprite at a place (`move`): env_sprite, env_glow, cycler_sprite.
        /// extra[0] is the sprite (into Sprites); extra[1] its frames a
        /// second (Q8); extra[2] its colour (RGB555) in the low 16 bits, how
        /// solid it is (1..31) in the next 8 and its scale (Q4) in the top 8;
        /// extra[3] bit 0: it plays through once and goes out; bit 1: it is a
        /// glow, seen through what it sits in; bit 2: a cycler_sprite, always
        /// there, whose frames using it stops and starts; the top 16: how
        /// many units off it is no longer drawn (0: any). Used, it is
        /// switched on and off (kLogicStartOpen: on from the start).
        Sprite,
        /// A beam from `move` to `mins` (whole units): env_beam, env_laser.
        /// extra[0] is its picture (into Sprites); extra[1] its width in
        /// tenths of a unit (low 16 bits) and how far lightning is thrown
        /// about (the rest); extra[2] colour and solidity as a Sprite's;
        /// extra[3] how long a strike lasts in ms (low 16 bits; 0: it stays
        /// while it is on) and how long until it strikes again (the rest).
        /// Its picture is along it once every hundred units, and `speed` is
        /// how many pictures a second it moves on by (Q12, either way; 0 in
        /// a map cooked before it was kept: still).
        /// `damage` is what it does a second to the first thing in its way
        /// (the player, a monster, something that breaks), where it stops.
        /// kLogicStartOpen: on from the start. kLogicToggle: switched on and
        /// off; otherwise each use is one strike.
        /// Its ends need not be fixed. `target` is the name id of what its
        /// start follows, `netName` of what its end follows (a brush, an
        /// actor: wherever that is now); 0: the place given. A list
        /// (firstAux, auxCount) is places its end is picked from at each
        /// strike (LogicAux: x, y, z in whole units in its three fields).
        /// `maxs[1]` is kBeam* flags: with kBeamRandom it has no end, and
        /// each strike goes to wherever the world stops a line of `maxs[0]`
        /// units in a direction taken at random.
        Beam,
        /// An explosion at `move`: extra[0] is its size (the game's
        /// "magnitude": its damage, and its reach by 2.5), extra[1] its
        /// flags as the game has them (1: no damage, 2: can go off again,
        /// 4: no fireball, 64: no sound).
        Explosion,
        /// Shakes the view: extra[0] how hard (units, Q8), extra[1] for how
        /// long (ms), extra[2] within how far of `move` (units; 0:
        /// everywhere).
        Shake,
        /// Sparks at `move`, at random moments no more than `waitMs` apart,
        /// while it is on (kLogicStartOpen: from the start). kLogicToggle:
        /// each use switches it; without it, using it does nothing.
        /// extra[0..2]: its sounds, two to a word (low half first);
        /// extra[3] how many (0 on a map cooked before: the one in its
        /// LogicSound's `move`).
        Spark,
        /// Throws things out from `move`: extra[0] is how many, extra[1]
        /// the time between two (ms), extra[2] how fast (units a second),
        /// extra[3] how long each lasts (ms). `mins` is the way, a unit
        /// vector in thousandths. kLogicToggle: it can do it again. What it
        /// throws: pieces of a model (`damage` is the model's index in
        /// ModelRefs, plus 1), or a sprite (`maxs[0]` is its index in
        /// Sprites, plus 1), or with neither plain scraps.
        Shooter,
        /// Changes how what it targets is drawn: extra[0] how solid (0..255,
        /// the game's "render amount"), extra[1] the game's render mode.
        Render,
        /// Fades the screen to black and back: extra[0] the fade (ms),
        /// extra[1] how long it holds (ms), extra[2] how dark (0..255),
        /// extra[3] bit 0: from black to clear, not the other way.
        Fade,
        /// Writes on the screen: extra[0] is which of the level's Messages.
        /// kLogicFireOnce: only the first time it is used.
        Message,
        /// A conveyor: a brush whose top carries whatever stands on it,
        /// `move` units a second (Q12), and whose belt -- its "scroll"
        /// texture -- slides `speed` texels a second (Q12, signed). Used,
        /// it runs the other way. extra[0] bit 0: it carries nothing.
        Conveyor,
        /// A platform that travels `move` from where it was built and turns
        /// extra[0] (turns * 65536, signed) about the vertical on the way,
        /// carrying whoever stands on it: the round lift. kLogicToggle: it
        /// goes when used and stays; otherwise it goes when stood on and
        /// comes back by itself. kLogicStartOpen: it starts at the far end.
        /// (Built where it is turned: it is the far end that is unturned.)
        PlatRot,
        /// A light that a switch turns on and off: extra[0] is its style
        /// (HlLevel: LightPatch). kLogicStartOpen: it starts off.
        Light,
        /// A mark that appears on the wall at `move` when it is used:
        /// extra[0] which (a kDecal*), extra[1] how big. A sign (kDecalSign):
        /// extra[2] its sprite, and extra[3] bit 0 that the wall it is on
        /// is known (format 82): `mins` is the way that wall faces (Q14),
        /// and extra[3] >> 1 is how the sign lies on it (kSignTurn*), as
        /// the wall's texture does in the game. 0 (a map cooked before):
        /// on whatever wall is near, upright.
        /// From format 86, kMarkCooked in extra[3]: what it is on and where
        /// were worked out by the converter, as the game does (MarkPieces):
        /// `move` is where on its wall (in the world, its brush where it
        /// begins), `mins` that wall's way (Q14), extra[3] >> 16 its brush +
        /// 1 (0: the world); none is looked for. kMarkNowhere: the game
        /// puts it on nothing. kMarkPieces: it is cut to the faces under
        /// it, its pieces its list (LogicAux, read as MarkPieces bytes).
        Mark,
        /// A brush that swings about its origin: `move[0]` is how far
        /// (turns * 65536), `speed` how fast at most (the same a second),
        /// extra[0] which angle, extra[1] its damping (the game's "damp", in
        /// thousandths: 0 swings for ever), extra[2] bit 0: stopped, it goes
        /// back to where it began. kLogicStartOpen: swinging from the start.
        /// Used, it starts and stops.
        Pendulum,
        /// A vending machine's works at `move`: used, a can drops out and
        /// does whoever takes it a point of good, extra[0] times.
        Beverage,
        /// The rush of light the incident's portals open with, at `move`.
        Funnel,
        /// Somebody says a line (scripted_sentence, from level version 32):
        /// extra[0] the sentence, extra[1] for how long (ms, the game's
        /// duration), extra[2] how loud (0..127), extra[3] how long after it
        /// may be said again (refire, ms). The speaker: by name (netName),
        /// or the nearest of a kind (damage: kind + 1) within waitMs units
        /// of `move`. mins[0] how far it carries (kRadius*), mins[1] the
        /// name id of who is spoken to (mins[2] 1: the player), maxs[0] the
        /// map's spawnflags (kSentence*). With no name it starts by itself.
        Sentence,
        // From level version 35 (HlMonsters.hpp's tankTick and the rest).
        /// A gun on a mount (func_tank, func_tanklaser, func_tankrocket,
        /// func_tankmortar): a brush that turns about its origin to aim --
        /// at the player, while it is on (kLogicStartOpen), or where a player
        /// at its controls looks. `move` is its barrel (forward, right, up,
        /// from the origin), `speed` how fast it turns about the vertical
        /// (degrees a second); extra[0] how it rests (yaw, and pitch << 16:
        /// turns, the brush's way, positive tipped down); extra[1] the
        /// degrees it may turn either way and how near is near enough to
        /// fire (yaw range, pitch range << 8, yaw tolerance << 16, pitch
        /// tolerance << 24); extra[2] its rounds a second (sixteenths, low 16
        /// bits), how fast it pitches (degrees a second << 16), its bullet
        /// (kTankBullet* << 24), its spread (<< 26) and what it fires
        /// (kTankGun... << 29); extra[3] how long it goes on firing at what
        /// it has lost sight of (ms). mins[0], mins[1] the nearest and the
        /// furthest it aims at (0: as far as it likes), mins[2] a mortar's
        /// blast; maxs[0] the map's spawnflags (kTank*). `damage` a round's
        /// (0: its bullet's own); netName a laser's env_laser; `target` is
        /// fired at each shot (the map's sound of it). maxs[1] and maxs[2]
        /// (from version 47): its flash's sprite and its smoke's, each the
        /// sprite in the low 12 bits (kTankSpriteNone: none) and its scale in
        /// quarters in the top 4.
        Tank,
        /// Where a player takes a tank's controls (func_tankcontrols): a
        /// volume, mins..maxs; `target` names the tank. USE inside it takes
        /// them, and again lets go.
        TankControls,
        /// Mortar fire on call (func_mortar_field): a volume, mins..maxs,
        /// over which, used, extra[0] shells fall, two and a half seconds on
        /// and a moment apart, extra[1] units about the spot -- chosen at
        /// random (extra[2] 0), on whoever set it off (1), or by two wheels
        /// across it (2: extra[3] the name ids of the one for x, and the one
        /// for y << 16).
        MortarField,
        /// A wheel turned by hand (momentary_rot_button): as a func_rot_button
        /// turns, extra[0] its axis and extra[1..3] how it rests; move[0] is
        /// how far it goes (turns * 65536), `speed` how fast (the same a
        /// second), move[1] how fast it goes back by itself when let go (0:
        /// it stays). Used, it turns, until used again or at the end; what
        /// it targets goes as far along as it is round (momentary_door), or
        /// is used.
        MomentaryButton,
        /// What a wheel moves (momentary_door): along `move`, at `speed`, to
        /// as far as the wheel that targets it is round.
        MomentaryDoor,
        /// A place on big momma's path (info_bigmomma: HlAliens.hpp's momma),
        /// at `move`: extra[0] the health she has from there (0: she goes on
        /// at once), extra[1] how near is there (units), waitMs how long she
        /// waits there, extra[2] the name id of what reaching it fires,
        /// extra[3] the nameHash of the clip she plays there and damage | pad
        /// << 16 of the one she plays on her way to it; mins[0] the map's
        /// spawnflags (1 run, 2 wait there for good), maxs[0] the way to face
        /// there (turns; 0: as she is); `target` names the next.
        MommaNode,
        /// A place with a name (info_target), where the map has a nihilanth
        /// that goes by them (n_min, n_max, its rechargers): at `move`. Taken
        /// away by a killtarget, it is not there.
        Target,
        /// A soldier who comes down a rope when told (monster_grunt_repel):
        /// from `move`, into the actor place extra[0] (kept for him, not
        /// there until then; kRepelNobody if he was left out).
        Repel,
        /// A volume (mins/maxs) that sets how hard the world pulls the player
        /// who touches it, for as long as nothing sets it again (Xen's
        /// trigger_gravity): extra[0] in percent of sv_gravity.
        TriggerGravity,
        /// Where the player must stand for a ChangeLevel to go
        /// (trigger_transition): a volume, mins..maxs; extra[0] the hash of
        /// its name, which is that of the landmark. A way out whose landmark
        /// has volumes does nothing while the player is in none of them --
        /// the door that shuts behind them as they arrive fires the way
        /// back, and it is the player walking on that keeps them there.
        Transition,
        // From level version 39.
        /// Counts the times it is used (trigger_counter): the extra[0]-th
        /// fires its targets, and it is spent.
        Counter,
        /// Gives another record a target of its own (trigger_changetarget):
        /// used, every record named `target` fires extra[0] (a name id) from
        /// then on, in place of what the map gave it (LogicState::target).
        /// Where `target` names a path_corner, extra[1] is that corner + 1
        /// (0: none), and the corner's `alt` the new way on from it: used,
        /// it switches the corner onto that way (extra[2] 1) or back onto
        /// its own `next` (extra[2] 0) -- of0a0's mountains, sent round to
        /// the cliff and back.
        ChangeTarget,
        /// Takes every weapon and all ammunition from the player, not the
        /// suit (player_weaponstrip).
        WeaponStrip,
        /// The game is lost (player_loadsaved): used, the screen fades to
        /// extra[2] of darkness (0..255) over extra[0] ms and holds it, shows
        /// message extra[3] (into Messages; 0xFFFFFFFF none), and extra[1] ms
        /// after being used the last save is loaded (LogicWorld::reloadMs).
        LoadSaved,
        /// The end of a part of the game (trigger_endsection): touched (unless
        /// kLogicUseOnly) or used, the game goes back to its title
        /// (LogicWorld::endSection).
        EndSection,
        /// Throws what fights into the air as it comes into a volume
        /// (trigger_monsterjump): `move` is the velocity (Q12 units a
        /// second); kLogicStartOpen: off until used, and used again, off.
        MonsterJump,
        /// A view from somewhere else (trigger_camera): from `move`, looking
        /// at what `netName` names (0: straight on, at extra[1] yaw turns)
        /// for waitMs, then fires `target`. extra[0] its flags: 1 starts at
        /// the player's eye, 2 looks at the player, 4 the player cannot move
        /// meanwhile. (LogicWorld::camera.) From level version 142, one that
        /// moves: extra[2] >> 16 is one more than the path corner it sets
        /// out for (0: it stays), `speed` its speed to begin with, extra[3]
        /// how fast it speeds up (low half) and slows down (high half),
        /// units a second each second.
        Camera,
        /// Announcements (speaker): now and then one of the sentences of its
        /// aux list (each LogicAux::target a sentence index), at `move`,
        /// extra[0] its volume (0..127). kLogicStartOpen: speaking from the
        /// start; used, it starts or stops.
        Speaker,
        /// A target that rides a path (func_guntarget): a Train (firstAux its
        /// first corner, `move` its middle, speed) that, while it rides,
        /// takes extra[0] of damage and then stops and fires `netName`.
        /// Used, it starts (whole again) or stops.
        GunTarget,
        /// A brush that a shot turns on and off (button_target): each hit
        /// toggles its texture's other frame and fires `target` on or off;
        /// kLogicUseOnly: using it does too; kLogicStartOpen: on to begin.
        ButtonTarget,
        /// Blood at a place (env_blood): used, a burst of extra[0] (0 red,
        /// 1 yellow) of size extra[1] at `move` -- or at the player's eye
        /// (extra[2] bit 2) -- sprayed along extra[3] (a yaw | pitch << 16,
        /// or anywhere: extra[2] bit 0), and a mark where it lands (bit 3).
        Blood,
        // From level version 40.
        /// A volume (mins/maxs) where the ground holds the player less
        /// (func_friction): extra[0] is its hold, in percent of the world's
        /// friction. Its brush, if it is seen, is drawn as any other.
        Friction,
        // Blue Shift's (its maps only: no Half-Life map has them).
        /// A count (game_counter): used on, or toggled, it counts up; off,
        /// down. On reaching extra[0] it fires `target` (toggle), and is
        /// done (extra[2] bit 0) or starts again from extra[1] (bit 1). It
        /// counts from extra[1]: state.phase is how far it is from there.
        /// Its master, if it has one, has to be on.
        GameCounter,
        /// Sets the counts it targets to extra[0] (game_counter_set), then
        /// is done if extra[2] bit 0.
        GameCounterSet,
        /// Takes the player's controls, or gives them back: each use the
        /// other (trigger_playerfreeze).
        PlayerFreeze,
        /// A ball of Xen's light, where something comes through
        /// (env_warpball): used, at `move` -- or at what `netName` names --
        /// its flare and glow (sprites extra[0] and extra[0] >> 16) play
        /// for kWarpBallMs, lightning strikes the world within maxs[0]
        /// units, the view shakes, its sound (LogicSound::move) is heard,
        /// and it fires `target`. What is at its middle is hurt: at once
        /// with no delay (extra[1], ms), else after it if extra[2] bit 1.
        /// extra[2] bit 0: it is done once played; bit 2: it hurts nobody
        /// (Decay's).
        WarpBall,
        /// Opposing Force's sprite on a route (env_spritetrain): its sprite
        /// as a Sprite record's (extra[0..2]), taken from path corner to
        /// corner as a train is -- firstAux its first corner, `speed` its
        /// speed -- by the opfor family (HlOpfor.hpp), which keeps where it
        /// is in its state (spriteTrainAt). Named, it waits to be used.
        SpriteTrain,
        /// Opposing Force's live wire (env_electrified_wire): a rope hung
        /// from `move` that swings, sparks at its end and shocks the player
        /// who touches it, until used (each use turns it off or on again).
        /// Its rope (env_rope) is one that never sparks. Either is one the
        /// player can take hold of, climb and swing on, unless kWireNoHold.
        /// extra[0]: its models (body, then ending, above) as ModelRef + 1,
        /// 0 none; extra[1]: kWire* below; extra[2]: how long a segment of
        /// each is (body, then ending, above), in sixteenths of a unit;
        /// extra[3]: the jolt a spark gives its end, in hundreds of the
        /// game's force on each axis (x, then y, then z, 10 bits each), and
        /// above those kWireNoHold and kWireCreaks. The
        /// opfor family moves it and keeps where its points are (HlOpforWire.hpp).
        Wire,
        /// Opposing Force's gun with no one at it (env_blowercannon): used,
        /// it fires at what `target` names (an actor, where it stands; or,
        /// with extra[2] bit 1, the place in `mins`) every extra[3] ms, till
        /// used again -- or once, if it fires as it is used. extra[0]: what
        /// it fires (kCannon* below), and how (above: kCannonOnce);
        /// extra[1]: how much higher than the target it aims, in units
        /// (signed). The opfor family's (HlOpforShock.hpp).
        BlowerCannon,
        /// Opposing Force's way back from Xen (trigger_xen_return): the
        /// player who comes into its box (`mins`..`maxs`, `pad` a shaped
        /// brush's model, as a teleport's) is taken to the place on Earth
        /// they left from, as the game has it, and the world pulls as it
        /// does again (HlOpforDisplacer.hpp).
        XenReturn,
        /// Opposing Force's steam on the pit worm (info_pitworm_steam_lock):
        /// used, the worm can no longer rise to its highest level -- and,
        /// up there, it flinches back down. The opforboss family's
        /// (HlOpforBoss.hpp).
        PitWormLock,
        /// What a player starts a life in a match with (game_player_equip):
        /// its LogicAux list, each `pad` an ItemKind (`target` 0: no name,
        /// as the reader asks) and `delayMs` how many of it, taken as if
        /// picked up. A map with any starts nobody with the crowbar and the
        /// pistol; one of extra[0] bit 0 is given only when used, and one
        /// with a master only to who it allows. extra[1]: the team it is
        /// for (1, 2: its master a game_team_master; 0: any).
        /// (Decay's: extra[2] 1, the map's players are alien slaves.)
        PlayerEquip,
        /// Opposing Force's mortar (op4mortar), at `move`: its model is the
        /// actor of its name (ActorKind::Mortar). Used by a player while it
        /// does not aim by itself, it fires a shell; used otherwise, it aims
        /// by itself or stops. extra[0]: its map's flags (kMortar*);
        /// extra[1]: how fast its shells go, units a second; extra[2]: the
        /// nearest and farthest it aims at by itself, units, low and high 16;
        /// extra[3]: how far it turns from where it faces, each way, in
        /// 65536ths of a turn (signed), low and high 16. `waitMs`: between
        /// two shots of its own. Its sounds: `move` fired, `stop` a shell
        /// coming down, `locked` the gun turned. The opfor family's
        /// (HlOpforMortar.hpp).
        Mortar,
        /// ... and the wheels that turn its gun (func_op4mortarcontroller),
        /// used while USE is held: `target` the mortar, extra[0] which
        /// way (0 up and down, 1 round).
        MortarWheel,
        /// Capture the Flag's trigger of the map's own (trigger_ctfgeneric:
        /// op4cp_park's points): a player of its team in its box, or it used,
        /// and it fires its target -- and its team scores -- then waits.
        /// extra[0]: its team (kCtfBlackMesa, kCtfOpposingForce; 0 either);
        /// extra[1]: the team's points it gives; extra[2]: how it fires
        /// (kUse*); extra[3]: 1 if it scores a player instead, which nobody
        /// sets off by walking in. `waitMs`: between two.
        CtfGeneric,
        /// Opposing Force's Black Ops who holds his place in a fight
        /// (monster_male_assassin's "standgroundrange", not 0) until his
        /// enemy comes within extra[1] (units, fx) of him: extra[0] his
        /// actor place (kRepelNobody if he was left out). Nothing to use;
        /// he reads it as he starts (HlOpforAssassin.hpp).
        StandGround,
        /// Opposing Force's picture on the screen of the map's own
        /// (ctf_hudicon: op4cp_park's points, each in the colour of the team
        /// that holds it): used, it is shown (kUseOn), hidden (kUseOff) or
        /// turned over (else), in its slot -- where any other is then
        /// hidden -- and fires its target. extra[0]: its slot (the game's
        /// "icon_index"; kHudIconSlots or more: never shown); extra[1]: its
        /// colour, RGB15; extra[2]: its picture's cell in the map's own
        /// sheet (kHudIconsTexture; kHudIconNone: none) | how wide it is
        /// drawn << 8 | how high << 16, pixels of the screen (the 640
        /// display's at 0.4, as the HUD's).
        HudIcon,
        // Decay's (its maps only; HlDecay.hpp).
        /// One of several, by chance (trigger_random): used, it fires one
        /// name of its LogicAux list (each `target` a name), with the use it
        /// was given.
        TriggerRandom,
        /// Flips a bit (trigger_bit): used, bit extra[0] (a mask) of every
        /// BitCounter its target names, each then looked at.
        TriggerBit,
        /// The bits (trigger_bit_counter): extra[0] those it begins with;
        /// when a TriggerBit leaves it at extra[1], it fires its target (on).
        BitCounter,
        /// An eye scanner on a wall (item_eyescanner): used -- by the player
        /// facing its box (mins/maxs), or by name -- it looks for a while
        /// (kEyeScan*), then fires extra[0] (a name) if whoever used it may
        /// pass, else extra[1]. extra[2]: the name of the one who may (0:
        /// anybody); extra[3] its actor, plus one (from version 157: 0).
        /// Its LogicSound: `move` each blink, `unlocked`, `locked`.
        EyeScanner,
        /// The end of a mission (trigger_enddecay): walked into (kLogicTouch,
        /// a volume) or used, the players are held, the screen goes to its
        /// colour over extra[0] ms and message extra[1] (into Messages;
        /// 0xFFFFFFFF none) is shown; then the next mission, if extra[2] bit
        /// 0 (it was a success; bit 1: it stays where it is), or this one
        /// again. Its LogicAux list, one each for the wounds, the kills and
        /// the aim: `delayMs` the least (for wounds the most) for an A, a B
        /// and a C, ten bits each from the lowest.
        MissionEnd,
        /// A model that flies along a path and back (monster_modeltrain): the
        /// actor of its own name goes from `move` to mins in waitMs, fires
        /// extra[0] (a name) there, goes back, fires extra[1], and so on
        /// until it is taken away. Used: goes, or stops where it is.
        /// extra[2]: 2^32 / waitMs, so that nothing is divided.
        ModelTrain,
        /// A laser that mirrors turn (env_mirroredlaser), from `move` the way
        /// of mins (a unit vector, Q14), extra[0] units to the first mirror
        /// at most: used, it is on, and finds its way again; told off, off.
        /// Its LogicAux list (each `target` a record): the map's mirrors,
        /// the beams it shows itself with, as many as it may need
        /// (kBeamPlaced), and what colours it (LaserColour).
        MirroredLaser,
        /// A mirror for it (env_lasermirror), at `move`: there from the start,
        /// and away, or back, each time it is used. It sends the laser on the
        /// way of mins, extra[0] units at most; extra[3] bit 0: no further.
        /// Told that the laser has come to it, it fires its target; that it
        /// has left, extra[2] (a name). With extra[1] not 0, only while its
        /// global state is extra[1] - 1 (its target), or is not (extra[2]);
        /// kLogicFireOnce: its target once only.
        LaserMirror,
        /// Used, the laser and what else has its mark (kBeamMarked,
        /// kSpriteMarked) is of the colour extra[0] (RGB15) from then on
        /// (env_render by "netname").
        LaserColour,
        /// The machine that zaps a slave's collar (item_slave_collar): while
        /// it is on, two beams (its LogicAux list: records) from where it has
        /// them -- extra[0..2], six whole coordinates, two to a word -- to
        /// the wall it faces from `move` along mins (Q14); and every five
        /// seconds sparks there, and its two sounds (LogicSound `move`,
        /// `stop`).
        SlaveCollar,
        /// Where a focus emitter's lens turns to (info_emittertarget, at
        /// `move`): at once when it is used, and it fires its target.
        EmitterTarget,
        /// A figure that counts the shots it takes and never dies of them (the
        /// PlayStation 2 version's last lesson but one, a hologram to aim
        /// at): extra[2] is it, an actor plus one; at the extra[0]th it fires
        /// its target. extra[1]: the name fired instead by a shot that does
        /// not count. Used, it starts over (the map's trigger_resetgeneric).
        HitCounter,
        Count
    };
    /// LogicKind::EyeScanner: before its first blink, between two, and how
    /// many there are (three rounds of its three lit pictures, and the first
    /// again).
    inline constexpr int kEyeScanWaitMs = 1500, kEyeScanBlinkMs = 150, kEyeScanPictures = 3, kEyeScanBlinks = 10;
    /// LogicKind::MissionEnd: from its use until what comes next, and its
    /// extra[2]. (FirstDead, SecondDead: what a player's death sets off.)
    inline constexpr int kMissionEndMs = 7000;
    inline constexpr std::uint32_t kMissionWon = 1, kMissionStays = 2, kMissionFirstDead = 4, kMissionSecondDead = 8;
    /// LogicKind::TriggerHurt's extra[2]: the gene worm's claw.
    inline constexpr std::uint32_t kGeneWormHit = 0x80000000u;
    /// LogicKind::Repel's (and StandGround's) extra[0] when it has no
    /// soldier: no actor place (as an int, below 0).
    inline constexpr std::uint32_t kRepelNobody = 0xFFFFFFFFu;
    /// LogicKind::Mortar's extra[0]: aims by itself from the start; aims
    /// only at whom it sees; a player may fire it (the map's flags).
    inline constexpr std::uint32_t kMortarActive = 1, kMortarSight = 16, kMortarControlled = 32;
    // A wire's extra[1] (LogicKind::Wire): how many segments it has (2..62),
    // and how often its end sparks, any segment sparks, and lightning runs
    // along it (each tenth of a second, a chance of one in that; 0 never).
    inline constexpr std::uint32_t kWireSegments = 0xFF;
    inline constexpr int kWireTipShift = 8, kWireBodyShift = 16, kWireLightningShift = 24;
    inline constexpr int kWireSegmentsMost = 62;
    // ... and its extra[3], above its jolts: no one may take hold of it (the
    // game's "disable" 1); it creaks as it swings with the player on it, and
    // is heard taken hold of (a rope's: a live wire is silent).
    inline constexpr std::uint32_t kWireNoHold = 1u << 31;
    inline constexpr std::uint32_t kWireCreaks = 1u << 30;
    // A blower cannon's extra[0] (LogicKind::BlowerCannon): the game's
    // numbers for what it fires (spores, a shock roach's bolt, a displacer's
    // ball), and that it fires once each use.
    inline constexpr std::uint32_t kCannonSporeRocket = 1, kCannonSporeGrenade = 2, kCannonShockBeam = 3,
                                   kCannonDisplacer = 4;
    inline constexpr std::uint32_t kCannonOnce = 1u << 8;
    // A tank's spawnflags (LogicKind::Tank, maxs[0]): the game's.
    inline constexpr int kTankActive = 0x0001;
    inline constexpr int kTankLineOfSight = 0x0010;
    inline constexpr int kTankCanControl = 0x0020;
    /// Not the game's flag but its "enemytype" (Opposing Force's
    /// func_tank_of, not 0): it goes for the player's allies as well as the
    /// player, the nearest it sees.
    inline constexpr int kTankAllies = 0x4000;
    // ... its bullet, and what it fires.
    inline constexpr int kTankBulletNone = 0, kTankBullet9mm = 1, kTankBulletMp5 = 2, kTankBullet12mm = 3;
    inline constexpr int kTankGun = 0, kTankLaser = 1, kTankRocket = 2, kTankMortar = 3;
    // What a scripted_sentence's spawnflags say (LogicKind::Sentence).
    inline constexpr std::int16_t kSentenceOnce = 1;       ///< said once, then gone
    inline constexpr std::int16_t kSentenceFollowers = 2;  ///< only by one following the player
    inline constexpr std::int16_t kSentenceInterrupt = 4;  ///< by one busy with something else, too
    inline constexpr std::int16_t kSentenceConcurrent = 8; ///< (the game's: the others are NOT silenced)

    // What a script's spawnflags say (LogicKind::Script, in its `pad`, from
    // level version 32; 0 before): as the game numbers them, and above.
    inline constexpr std::uint16_t kScriptLeaveCorpse = 8;
    inline constexpr std::uint16_t kScriptNoInterrupt = 32;
    inline constexpr std::uint16_t kScriptOverrideState = 64;
    inline constexpr std::uint16_t kScriptNoScriptMovement = 128;
    inline constexpr std::uint16_t kScriptAi = 0x100;     ///< an aiscripted_sequence
    inline constexpr std::uint16_t kScriptAmbush = 0x200; ///< ... that ends in an ambush (m_iFinishSchedule 1)

    // What a "use" asks for.
    inline constexpr std::uint8_t kUseOff = 0;
    inline constexpr std::uint8_t kUseOn = 1;
    inline constexpr std::uint8_t kUseSet = 2;
    inline constexpr std::uint8_t kUseToggle = 3;

    // LogicRecord::flags. The map's own spawnflags mean different things per
    // class; the converter turns them into these.
    inline constexpr std::uint16_t kLogicStartOpen = 1; ///< a door that begins open
    /// A door that stays where it is sent until used again; a button that
    /// stays in until pressed again.
    inline constexpr std::uint16_t kLogicToggle = 2;
    /// (The same bit on a multi_manager, Decay's: what it names it takes
    /// away, each at its time, and does not use.)
    inline constexpr std::uint16_t kLogicTakesAway = 2;
    inline constexpr std::uint16_t kLogicUseOnly = 4;   ///< a door the player opens with USE
    inline constexpr std::uint16_t kLogicTouch = 8;     ///< works by being walked into
    inline constexpr std::uint16_t kLogicFireOnce = 16; ///< a relay that removes itself
    /// (The same bit on a door: the monsters may not open it -- the game's
    /// SF_DOOR_NOMONSTERS. Their ways still go through it, as the game's
    /// routing tables do; one that comes up to it finds it shut.)
    /// (On a place that hurts: the monsters it hurts do not set off what
    /// it sets off -- the game's SF_TRIGGER_HURT_CLIENTONLYFIRE.)
    inline constexpr std::uint16_t kLogicNoMonsters = 16;
    inline constexpr std::uint16_t kLogicThread = 32;   ///< a multi_manager that can overlap itself
    /// (The same bit on a Breakable, or a Pushable that breaks: its pieces
    /// fly the way the blow that broke it went -- the game's "explosion" 1.)
    inline constexpr std::uint16_t kLogicDirected = 32;
    /// A rotating door that always opens the same way. Without it, it opens
    /// away from whoever opens it.
    inline constexpr std::uint16_t kLogicOneWay = 64;
    /// (The same bit on a trigger_once, trigger_multiple or teleport: the
    /// monsters set it off too -- the game's SF_TRIGGER_ALLOWMONSTERS.)
    inline constexpr std::uint16_t kLogicMonsters = 64;
    /// A track train nobody drives: the track's nodes set its speed.
    inline constexpr std::uint16_t kLogicSelfDriven = 128;
    // A Breakable's: nothing but its name breaks it. (A MomentaryButton's:
    // not used by hand, only turned with a wheel that moves the same thing
    // -- the game's SF_MOMENTARY_DOOR.)
    inline constexpr std::uint16_t kLogicTriggerOnly = 256;
    inline constexpr std::uint16_t kLogicPressure = 512;    ///< standing on it breaks it
    inline constexpr std::uint16_t kLogicInstant = 1024;    ///< one blow of the crowbar does
    /// (The same bit on a Button: a shot presses it, as a touch would --
    /// the game's button with "health". ofboot4's range targets are
    /// knocked down through such buttons, unseen in front of them.)
    inline constexpr std::uint16_t kLogicShotPresses = 1024;
    /// A Pushable that is breakable too.
    inline constexpr std::uint16_t kLogicBreaks = 2048;
    /// A trigger volume that a pushed box sets off as the player does...
    inline constexpr std::uint16_t kLogicPushables = 4096;
    /// ... and one that the player does not. (A place that hurts with it
    /// hurts the monsters only: the game's SF_TRIGGER_HURT_NO_CLIENTS.)
    inline constexpr std::uint16_t kLogicNoPlayer = 8192;
    /// A button that TURNS when it is pressed (a valve's wheel) instead of
    /// going in: its travel is an angle, as a door on hinges' is -- which
    /// way round in extra[0], how far in move[0], both as that door has them.
    inline constexpr std::uint16_t kLogicTurns = 16384;
    /// Decay's: whom a trigger (its extra[3]) or a teleport is for: the
    /// first player, the second, or, of a trigger, both at once in it; 0,
    /// anyone.
    inline constexpr std::uint32_t kForFirst = 1, kForSecond = 2, kForBoth = 3;
    /// A track train that is driven forwards only.
    inline constexpr std::uint16_t kLogicForwardOnly = 32768;

    /// One entity that does something, with everything it needs already worked
    /// out by the converter: names are numbers, times are milliseconds, a
    /// door's travel is a vector. Nothing here is parsed at run time.
    struct LogicRecord
    {
        std::uint8_t kind;    ///< LogicKind
        std::uint8_t useType; ///< kUse*: what a relay or trigger_auto sends
        std::uint16_t flags;  ///< kLogic*
        // Names, as ids; 0 = none. Entities with the same name share an id.
        std::uint16_t name;       ///< what it is called: how others target it
        std::uint16_t target;     ///< whom it fires
        std::uint16_t killTarget; ///< whom it removes when it fires
        std::uint16_t master;     ///< the multisource that must be on for it to work
        std::uint16_t netName;    ///< a door's second target, fired when it shuts
        std::uint16_t brush;      ///< into Brushes, or kNoBrush
        /// Into LogicAux -- except for a train, where it is the path corner
        /// the train starts at (into PathCorners) or kNoCorner.
        std::uint16_t firstAux;
        std::uint16_t auxCount;
        std::int32_t waitMs;      ///< before returning / re-arming; -1 = never
        std::uint32_t delayMs;    ///< between being triggered and firing its targets
        fx speed;                 ///< units a second
        /// A door or button's whole travel. For a train: the middle of its
        /// brush, which is the point that visits each corner. For a rotating
        /// door: move[0] is how far it turns, in turns * 65536 (signed), and
        /// `speed` is in the same unit per second.
        fx move[3];
        std::int16_t mins[3];     ///< a trigger's volume, world, whole units
        std::int16_t maxs[3];
        std::uint16_t damage;     ///< what a blocked door does to what blocks it
        /// For an Ambient: how fast its sound is played, in percent of how
        /// it was recorded (0: as it was). For a trigger volume (TriggerHurt,
        /// TriggerPush, TriggerTeleport, TriggerGravity, Friction) whose
        /// brush is not a plain box: its model, into Models, whose hull the
        /// player's origin has to be in as well (0: the box is all of it).
        /// For a PlatRot (any func_plat), Train, TrackTrain or Rotating: how loud its
        /// sounds are, of 127 (moverVolume; 0 on a map cooked before: full).
        std::uint16_t pad;
        /// For a trigger_auto or a multisource: the hash of a global state
        /// that has to be ON for it to work; 0 = none.
        std::uint32_t globalState;
        std::uint32_t extra[4];   ///< what its kind says (LogicKind)
    };
    inline constexpr std::uint16_t kNoBrush = 0xFFFF;

    /// A Mark's extra[3] (format 86): the converter laid it.
    inline constexpr std::uint32_t kMarkCooked = 1u << 8;
    /// ... and on nothing the game would put it on: it is never shown.
    inline constexpr std::uint32_t kMarkNowhere = 1u << 9;
    /// ... cut into pieces, its list.
    inline constexpr std::uint32_t kMarkPieces = 1u << 10;
    /// Its brush + 1 (0: the world), above these.
    inline constexpr int kMarkBrushShift = 16;

    /// A cut mark's pieces, as bytes in its LogicAux list: this head, then
    /// each piece -- a MarkPieceHead and its corners, MarkCorner each --
    /// one after another.
    struct MarkPiecesHead
    {
        std::uint8_t pieces;   ///< how many
        std::uint8_t flags;    ///< kMarkCoarse
        std::uint8_t polygons; ///< what they cost drawn, in all
        std::uint8_t pad;
    };
    /// Corners in whole units from the mark's place, not halves (a large
    /// one).
    inline constexpr std::uint8_t kMarkCoarse = 1;
    struct MarkPieceHead
    {
        std::uint8_t corners;  ///< 3 or more: a convex outline, wound as its face
        std::int8_t normal[3]; ///< the way its face looks, Q7
    };
    struct MarkCorner
    {
        std::int8_t at[3]; ///< from the mark's place, halves of a unit (kMarkCoarse: units)
        std::uint8_t u, v; ///< across its picture, 0..255; v down it
    };
    static_assert(sizeof(MarkPiecesHead) == 4 && sizeof(MarkPieceHead) == 4 && sizeof(MarkCorner) == 5);
    /// The polygons a piece of `corners` costs (quads, then a triangle).
    constexpr int markPiecePolygons(int corners) { return corners < 3 ? 0 : (corners - 1) / 2; }

    /// How a sign lies on its wall (a Mark's extra[3] >> 1, and its
    /// Decal's turn): the low six bits turn it about the wall's normal, in
    /// sixty-fourths of a turn, from upright (on a wall: its top the
    /// world's up; on a floor or ceiling: towards the world's X); kSignMirror
    /// shows it the other way out, as a texture flipped in the editor is.
    inline constexpr std::uint8_t kSignTurnMask = 0x3F;
    inline constexpr std::uint8_t kSignMirror = 0x40;

    /// A Breakable's or a Pushable's extra[1]: what it is made of (its low
    /// half: the game's materials, 0 to 9) ...
    constexpr std::uint32_t breakMaterial(const LogicRecord &record) { return record.extra[1] & 0xFFFFu; }
    /// ... and the model its pieces are, into ModelRefs (the high half, one
    /// more; -1: none -- a map cooked before, or none to be had: they are
    /// patches of its texture).
    constexpr int breakGibRef(const LogicRecord &record) { return static_cast<int>(record.extra[1] >> 16) - 1; }
    /// The model the game's pieces of what is made of `material` are
    /// (models/<it>.mdl, CBreakable::Precache); null for the glass that
    /// never breaks and for none.
    constexpr const char *breakGibName(std::uint32_t material)
    {
        constexpr const char *kNames[10] = {"glassgibs",   "woodgibs",     "metalplategibs", "fleshgibs", "cindergibs",
                                            "ceilinggibs", "computergibs", nullptr,          "rockgibs",  nullptr};
        return material < 10 ? kNames[material] : nullptr;
    }

    /// How loud a mover's own sounds are, of 127: what its map said (the
    /// game's "volume" keys), full for anything else.
    inline int moverVolume(const LogicRecord &record)
    {
        const auto kind = static_cast<LogicKind>(record.kind);
        const bool keyed = kind == LogicKind::PlatRot || kind == LogicKind::Train ||
                           kind == LogicKind::TrackTrain || kind == LogicKind::Rotating;
        return keyed && record.pad != 0 ? record.pad : 127;
    }
    inline constexpr std::uint16_t kBeamRandom = 1; ///< LogicKind::Beam, in maxs[1]
    /// How long a WarpBall plays: its flare's twenty frames at ten a second.
    inline constexpr int kWarpBallMs = 1900;
    inline constexpr std::uint16_t kBeamRing = 2;   ///< ... a circle between its two ends
    inline constexpr std::uint16_t kBeamSparkStart = 4; ///< ... sparks fly at its start
    inline constexpr std::uint16_t kBeamSparkEnd = 8;   ///< ... and where it ends
    /// ... its time to strike again (extra[3]'s high half) is taken off its
    /// life, not added: a StrikeTime below 0. (114; a build before adds it.)
    inline constexpr std::uint16_t kBeamStrikeBack = 16;
    /// ... the time to strike again is drawn each time, from none to all of
    /// it: the game's flag 4. (114; a build before waits all of it.)
    inline constexpr std::uint16_t kBeamStrikeRandom = 32;
    /// ... its ends are put where they are by the record that has it in its
    /// list (LogicKind::MirroredLaser, SlaveCollar), from its state's `base`
    /// to its `travel`.
    inline constexpr std::uint16_t kBeamPlaced = 64;
    /// ... a LaserColour colours it; and LogicKind::Sprite's, in extra[3].
    inline constexpr std::uint16_t kBeamMarked = 128;
    inline constexpr std::uint32_t kSpriteMarked = 16;
    /// ... its ends are on the actor its `target` names: in maxs[2], which of
    /// its model's attachments each is on, plus one (its start's in the low
    /// byte, its end's in the next; 0: at `move`).
    inline constexpr std::uint16_t kBeamCarried = 256;
    /// ... an env_beam: drawn from end to end whatever is in its way, which
    /// it only hurts; and one that stays on throws its sparks once, as it is
    /// switched on. An env_laser stops where it lands, and sparks there all
    /// the while. (A map converted before has no such mark: all stop.)
    inline constexpr std::uint16_t kBeamWhole = 512;
    /// ... how its light comes and goes: the game's render fx, 1 to 4 (it
    /// swells and fades) or 9 to 13 (it blinks), in these four bits. 0: it
    /// keeps the same. (159; a map converted before has none.)
    inline constexpr int kBeamFxShift = 10;
    inline constexpr std::uint16_t kBeamFxMask = 15 << kBeamFxShift;
    /// How long one of a beam's strikes shows (LogicKind::Beam: extra[3]'s
    /// low half, ms). 0: a beam that is simply on or off (a laser, one with
    /// no life), which burns so much a second; one that strikes deals its
    /// damage once a strike.
    inline std::int32_t beamLifeMs(const LogicRecord &record)
    {
        return static_cast<std::int32_t>(record.extra[3] & 0xFFFF);
    }

    /// An entry of a list a logic record owns. For a multi_manager: one target
    /// and how long after the manager is used it fires. For a multisource: one
    /// of its inputs, as a record index in `target`.
    struct LogicAux
    {
        std::uint16_t target;
        std::uint16_t pad;
        std::uint32_t delayMs;
    };

    /// Whether a mark's pieces (its `count` LogicAux, as bytes) are all
    /// there, each with three corners or more.
    inline bool markPiecesFit(const LogicAux *list, std::uint32_t count)
    {
        const auto *bytes = reinterpret_cast<const std::uint8_t *>(list);
        const std::uint32_t size = count * static_cast<std::uint32_t>(sizeof(LogicAux));
        if (size < sizeof(MarkPiecesHead))
            return false;
        std::uint32_t at = sizeof(MarkPiecesHead);
        for (int piece = 0; piece < bytes[0]; ++piece)
        {
            if (at + sizeof(MarkPieceHead) > size || bytes[at] < 3)
                return false;
            at += sizeof(MarkPieceHead) + bytes[at] * static_cast<std::uint32_t>(sizeof(MarkCorner));
            if (at > size)
                return false;
        }
        return true;
    }

    /// One stop on a train's route.
    struct PathCorner
    {
        fx pos[3];
        fx speed;             ///< the speed to LEAVE this corner at; 0 = as before
        std::int32_t waitMs;  ///< how long the train stops here
        std::uint16_t next;   ///< into PathCorners, or kNoCorner where the route ends
        std::uint16_t fireTarget; ///< a name fired each time a train arrives; 0 = none
        std::uint16_t flags;  ///< kCorner*
        /// On a track: a name fired when a train comes to rest here because
        /// the track goes no further; 0 = none.
        std::uint16_t netName;
        // From level version 70.
        /// On a track: the node's own name (0 none). Used, it is switched
        /// on or off -- or, if it has a branch, onto it or back.
        std::uint16_t name;
        /// On a track: where its branch goes (path_track "altpath"), or
        /// kNoCorner. Switched onto it, the track leads there instead of
        /// to `next` (kCornerAltReverse: only going backwards from it).
        std::uint16_t alt;
    };
    inline constexpr std::uint16_t kNoCorner = 0xFFFF;
    /// The train stops here until it is used again.
    inline constexpr std::uint16_t kCornerWaitForUse = 1;
    /// The train does not travel to the next corner: it is simply there.
    inline constexpr std::uint16_t kCornerTeleport = 2;
    // On a track (path_track):
    inline constexpr std::uint16_t kCornerDisabled = 4;     ///< the track ends before it
    /// Its fireTarget fires once only (a path_track's, and a path_corner's).
    inline constexpr std::uint16_t kCornerFireOnce = 8;
    inline constexpr std::uint16_t kCornerDisableTrain = 16; ///< the train stops being drivable
    /// Its branch is the way back from it, not on: path_track's "branch reverse".
    inline constexpr std::uint16_t kCornerAltReverse = 32;
    // On an alien flyer's way (alienFlyer), whose `waitMs` is which way it
    // faces there (65536 to the circle):
    inline constexpr std::uint16_t kCornerLaser = 64;   ///< its beams come on
    inline constexpr std::uint16_t kCornerAttack = 128; ///< it strikes what is under it

    /// A point that is the same place in two maps: info_landmark. The player
    /// leaves one map so far from it and arrives in the next as far from the
    /// landmark of the same name there.
    struct Landmark
    {
        std::uint32_t hash; ///< nameHash() of its name
        fx origin[3];
    };

    /// How a name is known ACROSS maps, where name ids (which are per map)
    /// mean nothing: 32-bit FNV-1a of its lower-cased text; never 0.
    constexpr std::uint32_t nameHash(const char *text)
    {
        std::uint32_t hash = 2166136261u;
        for (; *text != '\0'; ++text)
        {
            char c = *text;
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
            hash = (hash ^ static_cast<std::uint8_t>(c)) * 16777619u;
        }
        return hash == 0 ? 1 : hash;
    }

    // How a scripted actor gets to its mark (the map's "m_fMoveTo").
    inline constexpr std::uint32_t kScriptMoveNone = 0;    ///< acts where it stands
    inline constexpr std::uint32_t kScriptMoveWalk = 1;
    inline constexpr std::uint32_t kScriptMoveRun = 2;
    inline constexpr std::uint32_t kScriptMoveInstant = 4; ///< put on the mark at once
    inline constexpr std::uint32_t kScriptMoveTurn = 5;    ///< turns to face, no more

    /// A model a map uses: mdl/<map>/<name>.hmd, with the clips THIS map
    /// plays, and its skin mdl/<name>.htx.
    struct ModelRef
    {
        char name[24]; ///< lower-case, NUL padded; the last byte is kModelRefLazy or 0
    };
    /// A weapon's view model the map was not cooked with, named so that one
    /// given by a cheat is found: not in the map's archive but in the common
    /// one (wpn/<name>.hmd, its skin beside it), loaded when it is taken up.
    inline constexpr char kModelRefLazy = 1;
    inline bool modelRefLazy(const ModelRef &ref)
    {
        return ref.name[sizeof(ref.name) - 1] == kModelRefLazy;
    }
    /// A model only actors a DS leaves out wear (actorDsiOnly): a DS does
    /// not load it.
    inline constexpr char kModelRefDsiOnly = 2;
    inline bool modelRefDsiOnly(const ModelRef &ref)
    {
        return ref.name[sizeof(ref.name) - 1] == kModelRefDsiOnly;
    }

    /// What an actor is: how it behaves when nothing is directing it.
    enum class ActorKind : std::uint8_t
    {
        Scientist,
        Guard,
        Gman,
        Generic,   ///< monster_generic: any model, stands and idles
        Furniture, ///< monster_furniture: stands still until a script moves it
        Cycler,    ///< plays its first sequence over and over
        Pose,      ///< dead: one frame, held
        // What fights (HlMonsters.hpp).
        Headcrab,
        Zombie,
        Barnacle,
        /// Something to pick up, lying where it is: ActorRecord::item says
        /// what (ItemKind).
        Item,
        Slave,     ///< the alien slave: zaps from a distance, claws up close
        Bullsquid, ///< spits from a distance, bites and whips up close
        Houndeye,  ///< runs up and lets off a blast
        /// The scientist at a desk: sits where the map has him, going from
        /// one of his five ways of sitting to another.
        Sitter,
        // The guns that mind a place by themselves (HlMonsters.hpp).
        Miniturret, ///< small, on a floor or a ceiling; folds away
        Sentry,     ///< on three legs; woken by a touch, a shot or a tripwire
        Turret,     ///< the big one: has to spin up before it fires
        Grunt,      ///< a soldier (HlGrunt.hpp)
        Tripmine,   ///< a mine on a wall, with its beam
        /// Another player, in a game between consoles (HlNetGame.hpp): not
        /// in any map; put where their own console says they are.
        Player,
        // Round 3 of the monsters (HlAliens.hpp). (After all the others: a
        // kind's number is in the levels.)
        Cockroach,  ///< runs from light and feet, eats what lies about
        Leech,      ///< swims its water and bites what comes into it
        AlienGrunt, ///< the hornet gun, and big fists
        Controller, ///< flies; throws balls of energy
        Snark,      ///< a monstermaker's: hunts, bites, bursts
        // Round 4 (HlMilitary.hpp, HlAliens.hpp).
        Osprey,     ///< flies its corners; lets soldiers down on ropes
        Gargantua,  ///< flames, a stomp, and only what blows up hurts it
        BabyCrab,   ///< a monstermaker's small headcrab
        Assassin,   ///< the black-clad soldier: leaps, a silenced pistol
        Ichthyosaur, ///< swims its water, circles, charges and bites
        // Round 5 (HlAliens.hpp, HlMilitary.hpp).
        Tentacle,   ///< rises from its pit to strike at what it hears
        Apache,     ///< the helicopter: a gun and rockets
        BigMomma,   ///< the gonarch: walks her path, spits, lays crabs
        Nihilanth,  ///< the last of them
        Boid,       ///< one of a flock of flyers (monster_flyer_flock)
        /// A plant of Xen (HlXen.hpp): what kind (XenPlant) in the low 8 bits
        /// of ActorRecord::item, and for a light, its glow's colour (RGB555)
        /// in the top 16.
        Xen,
        Rat, ///< the hazard course's: stands about, looks round, dies (monster_rat)
        // Opposing Force's (their families': HlOpfor.hpp).
        Otis, ///< a guard of Black Mesa's with a Desert Eagle (monster_otis): Barney's ways
        GruntAlly, ///< a soldier of the player's side (monster_human_grunt_ally): a grunt who follows
        MedicAlly, ///< ... the squad's medic (monster_human_medic_ally): heals, and follows
        ShockTrooper, ///< Race X's soldier (monster_shocktrooper): a grunt with a shock roach and spores
        ShockRoach, ///< ... the roach off his arm (monster_shockroach): a headcrab's ways, for ten seconds
        TorchAlly, ///< a soldier of the player's side with a blowtorch (monster_human_torch_ally)
        MaleAssassin, ///< Black Ops (monster_male_assassin): a grunt who says nothing, with an MP5 or a sniper rifle
        PitDrone, ///< Race X's beast (monster_pitdrone): a bullsquid's ways, with spikes in place of spit
        Gonome, ///< a zombie grown worse (monster_gonome): throws its guts, and bites
        /// A pod of spores on a floor, wall or ceiling (ammo_spore): one to
        /// the player who touches it, and one thrown when it is shot; grows
        /// again. ActorRecord::item's low 8: how it is tipped (kSporePlantTilt).
        SporePlant,
        /// Race X's great beast (monster_alien_voltigore): an alien grunt's
        /// ways, a charged bolt for its hornets, and dying it discharges and
        /// bursts.
        Voltigore,
        /// The great worm of the pit (monster_pitworm_up): rises to the
        /// level of the player's platform, swipes at it and blasts from its
        /// eye; hurt only in the eye, and killed only by the map.
        PitWorm,
        /// A voltigore's young (monster_alien_babyvoltigore): its ways, but
        /// no bolt -- it runs at its enemy and strikes -- and dying, it
        /// falls as any alien does.
        BabyVoltigore,
        /// The boot camp's drill sergeant (monster_drillsergeant): a
        /// guard's ways with no gun, in his own voice (kVoiceDrill).
        /// ActorRecord::body: his model's accessories (the map's "body").
        DrillSergeant,
        /// The boot camp's recruits (monster_recruit): the drill sergeant's
        /// ways, in a voice of their own (kVoiceRecruit). recruit.mdl has
        /// no clip to die by: one killed stands as he is.
        Recruit,
        /// Capture the Flag's flag (item_ctfflag): a team's, taken by the
        /// other's players to their own. ActorRecord::item: the team
        /// (kCtfTeamMask), and its skin (kActorSkinShift). Its clips: at
        /// home, carried, lying where it was dropped (kCtfFlagClips).
        CtfFlag,
        /// ... and the stand it is at home on (item_ctfbase): a team's, as
        /// the flag's; holds still.
        CtfBase,
        /// Opposing Force's mortar (op4mortar): its model alone, which no
        /// one walks into or hurts. Its gun's pitch is `aimPitch`, its turn
        /// from where it faces `aimYaw`; what it does is its logic record's
        /// of the same name (LogicKind::Mortar).
        Mortar,
        /// The gene worm of Opposing Force's end (monster_geneworm): unseen
        /// until the map uses it, then it rises, claws at the platform
        /// (through the map's hit triggers, LogicKind::TriggerHurt with
        /// kGeneWormHit) and spits; blinded in both eyes by the map's two
        /// lasers it opens its middle, which shots then hurt. Killed by the
        /// fourth time that is torn, it sends the player on.
        GeneWorm,
        /// Opposing Force's nuclear bomb (item_nuclearbomb): its case, the
        /// two actors after it its timer and its button (their skins its to
        /// set). USE, or its name fired, switches it on or off, and fires
        /// its target; on, its timer counts and ticks. Its `item`:
        /// kNukeOn at the start, kNukeOnce, and the seconds between two
        /// uses from kNukeWaitShift (HlMonsters.hpp's nuclearBombTick).
        NuclearBomb,
#if HLDS_WITH(HUNGER)
        /// They Hunger's zombie bull (monster_th_zombiebull): a bullsquid's
        /// body and chase, with ways of its own -- no spit, no nose for food,
        /// no taste for headcrabs, a reach of 110 -- and its own voice
        /// (HlAiMonsters.hpp's zombiebull). Only in its program.
        ZombieBull,
#endif
#if HLDS_WITH(DECAY)
        /// Decay's focus emitter (item_focusemitter): used, it unfolds, and
        /// sets off its `item`'s name when it stands open; its lens turned
        /// to the place last asked for (LogicKind::EmitterTarget: aimYaw,
        /// aimPitch). It can be broken, and its target is what then happens
        /// (HlDecayBoss.hpp). Only in its program; its number the same in
        /// all.
        FocusEmitter = static_cast<int>(NuclearBomb) + 2,
#endif
        Count
    };
    /// ActorKind::NuclearBomb's `item`: on at the start; used once, it is
    /// used no more (the map's wait of -1); the tenths of a second it waits
    /// between two uses, in the bits above.
    inline constexpr std::uint32_t kNukeOn = 1, kNukeOnce = 2;
    inline constexpr int kNukeWaitShift = 8;
    /// A Capture the Flag team, as the maps number them: 1 Black Mesa, 2
    /// Opposing Force (0: either, of a place to come in at).
    inline constexpr std::uint32_t kCtfTeamMask = 0xFF;
    inline constexpr std::uint8_t kCtfBlackMesa = 1, kCtfOpposingForce = 2;
    /// The slots of a map's own pictures on the screen (LogicKind::HudIcon):
    /// the game's six, three down from the middle of the screen at its left,
    /// three at its right; and a HudIcon's cell when it has no picture.
    inline constexpr int kHudIconSlots = 6;
    inline constexpr std::uint8_t kHudIconNone = 0xFF;
    /// The flag's clips, at home, carried and lying (flag.mdl's).
    inline constexpr const char *kCtfFlagClips[3] = {"flag_positioned", "carried", "not_carried"};

    // Opposing Force's kinds, each a bit from the first of them: a test of
    // the core's ("one of the people", "a soldier") is then one mask for all
    // of them, however many come. Only in Opposing Force's program
    // (HlGameBuild.hpp): the others' tests of them fold away.
    inline constexpr int kFirstOpForKind = static_cast<int>(ActorKind::Otis);
    inline constexpr std::uint32_t opForBit(ActorKind kind)
    {
        return 1u << (static_cast<int>(kind) - kFirstOpForKind);
    }
    /// Whether `kind` is one of Opposing Force's in `mask` (opForBit).
    inline constexpr bool isOpForIn(std::uint8_t kind, std::uint32_t mask)
    {
#if !HLDS_WITH(OPFOR)
        (void)kind;
        (void)mask;
        return false;
#else
        const unsigned n = static_cast<unsigned>(kind) - static_cast<unsigned>(kFirstOpForKind);
        return n < 32 && ((mask >> n) & 1u) != 0;
#endif
    }
    /// One of the people (HlMonsters.hpp's isPerson): a guard's ways.
    inline constexpr std::uint32_t kOpForPeople =
        opForBit(ActorKind::Otis) | opForBit(ActorKind::DrillSergeant) | opForBit(ActorKind::Recruit);
    /// A soldier (isGrunt): bleeds, gibs and is shot at as a grunt is.
    inline constexpr std::uint32_t kOpForSoldiers =
        opForBit(ActorKind::GruntAlly) | opForBit(ActorKind::MedicAlly) | opForBit(ActorKind::TorchAlly);
    /// One who talks (talk::isTalker), and follows the player when used.
    inline constexpr std::uint32_t kOpForTalkers = kOpForPeople | kOpForSoldiers;
    /// Race X (isMonster: bleeds and gibs as an alien), whose soldier fights
    /// as a grunt does (HlGrunt.hpp, in his own voice).
    inline constexpr std::uint32_t kOpForRaceX = opForBit(ActorKind::ShockTrooper);
    /// The Black Ops: soldiers of the other side (isGrunt; the game's
    /// military class), a grunt's ways and no voice.
    inline constexpr std::uint32_t kOpForMilitary = opForBit(ActorKind::MaleAssassin);
    /// What bleeds and comes apart as an alien does (isMonster): Race X, the
    /// roach off a soldier's arm, the pit drone, the gonome and the
    /// voltigores.
    inline constexpr std::uint32_t kOpForAliens = kOpForRaceX | opForBit(ActorKind::ShockRoach) |
                                                  opForBit(ActorKind::PitDrone) | opForBit(ActorKind::Gonome) |
                                                  opForBit(ActorKind::Voltigore) | opForBit(ActorKind::BabyVoltigore);
    /// The spore plant (HlMonsters.hpp's sporePlantTick): shot as a mine is,
    /// thinks not.
    inline constexpr std::uint32_t kOpForPlants = opForBit(ActorKind::SporePlant);
    /// The great beasts (HlOpforBoss.hpp): fight as monsters do (isMonster),
    /// bleed not where they are shot (bloodOf) and never come apart.
    inline constexpr std::uint32_t kOpForBeasts = opForBit(ActorKind::PitWorm) | opForBit(ActorKind::GeneWorm);
    /// ... how it is tipped, as an ActorRecord::item's low 8 have it: nose
    /// up, in 256ths of a turn (as a tripmine's), from standing on a floor:
    /// on a wall -64, under a ceiling -128. What grows from it, and what it
    /// throws, go the way its model's up then points.
    inline constexpr std::uint32_t kSporePlantTilt = 0xFF;

    /// Which plant of Xen an ActorKind::Xen is (the low 8 bits of its
    /// ActorRecord::item).
    enum class XenPlant : std::uint8_t
    {
        Hair,        ///< sways; not in the way
        SporeSmall,  ///< the three fungi: stand, sway, in the way
        SporeMedium,
        SporeLarge,
        Tree,        ///< strikes at what comes in front of it
        Light,       ///< a glow on a stalk, that hides as the player comes near
        Count
    };

    inline bool isTurret(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Miniturret) ||
               kind == static_cast<std::uint8_t>(ActorKind::Sentry) ||
               kind == static_cast<std::uint8_t>(ActorKind::Turret);
    }

    /// The game's families: code a map has only when it needs it -- a
    /// library of its own, loaded with the map (docs/TECHNICAL.md) -- and
    /// the core, always there.
    enum GameFamily : std::uint8_t
    {
        kFamilyCore = 0,
        kFamilyBoss = 1,     ///< the nihilanth, tentacle, ichthyosaur, gargantua, big momma, baby crab
        kFamilyMilitary = 2, ///< soldiers, assassins, the osprey and the apache
        kFamilyNet = 3,      ///< the match's rules
        /// Blue Shift's own (HlShift.hpp): its armour, its warp balls, its
        /// talking props. Every Blue Shift map has it.
        kFamilyShift = 4,
        /// Half-Life's program has another in that place, which no other game
        /// can need: what the PlayStation 2 version's maps have and the PC's
        /// have not (HlPs2.hpp), with only the maps that have some of it.
        kFamilyPs2 = kFamilyShift,
        /// Opposing Force's own (HlOpfor.hpp): its people, Race X, its
        /// weapons and map rules. Every Opposing Force map has it.
        kFamilyOpfor = 5,
        /// ... and its great beasts (HlOpforBoss.hpp): the pit worm, the gene
        /// worm and the like, with only the maps that have one.
        kFamilyOpforBoss = 6,
        kFamilyCount = 7,
    };
    inline constexpr std::uint8_t familyBit(GameFamily f) { return static_cast<std::uint8_t>(1u << f); }
    /// Each family's name: its library's (dsl/<name>.dsl), and its stream's
    /// to a console sent the game (AirStream::Library).
    inline constexpr const char *kFamilyNames[kFamilyCount] = {"core",   "boss",  "military", "net",
#if HLDS_WITH(SHIFT)
                                                                "shift",
#else
                                                                "ps2",
#endif
                                                                "opfor", "opforboss"};

    /// The families each game's program has (build.py's GAMES, by GameId):
    /// what its maps may need, and the matches' for Half-Life, Opposing Force
    /// and Decay (its missions are played by two). A map that needs another
    /// is another game's, and is not loaded: what it needs of the core is not
    /// in this program either (HlGameBuild.hpp).
    inline constexpr std::uint8_t kGameFamilies[kGameCount] = {
        familyBit(kFamilyBoss) | familyBit(kFamilyMilitary) | familyBit(kFamilyNet) | familyBit(kFamilyPs2),
        familyBit(kFamilyBoss) | familyBit(kFamilyMilitary) | familyBit(kFamilyShift),
        familyBit(kFamilyBoss) | familyBit(kFamilyMilitary) | familyBit(kFamilyOpfor) | familyBit(kFamilyOpforBoss) |
            familyBit(kFamilyNet),
        familyBit(kFamilyBoss) | familyBit(kFamilyMilitary),
        familyBit(kFamilyBoss) | familyBit(kFamilyMilitary) | familyBit(kFamilyNet),
    };
    /// The family every map of a game needs, its own (none: Half-Life's
    /// maps need none of theirs alone).
    inline constexpr GameFamily kGameOwnFamily[kGameCount] = {kFamilyCore, kFamilyShift, kFamilyOpfor, kFamilyCore,
                                                               kFamilyCore};

    /// Which family a kind's code is in.
    inline GameFamily familyOfKind(std::uint8_t kind)
    {
#if HLDS_WITH(DECAY) && !HLDS_WITH(HUNGER)
        // (They Hunger's own kind, whose number is below Decay's: not in this
        // program, which refuses its maps by a family it has not.)
        if (kind == static_cast<int>(ActorKind::NuclearBomb) + 1)
            return kFamilyOpfor;
#endif
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Gargantua:
        case ActorKind::BabyCrab:
        case ActorKind::Ichthyosaur:
        case ActorKind::Tentacle:
        case ActorKind::BigMomma:
        case ActorKind::Nihilanth:
            return kFamilyBoss;
        case ActorKind::Grunt:
        case ActorKind::Osprey:
        case ActorKind::Assassin:
        case ActorKind::Apache:
#if HLDS_WITH(DECAY)
        case ActorKind::FocusEmitter: // (with what flies at it)
#endif
            return kFamilyMilitary;
        case ActorKind::Otis:
        case ActorKind::GruntAlly:
        case ActorKind::MedicAlly:
        case ActorKind::ShockTrooper:
        case ActorKind::ShockRoach:
        case ActorKind::TorchAlly:
        case ActorKind::MaleAssassin:
        case ActorKind::PitDrone:
        case ActorKind::Gonome:
        case ActorKind::SporePlant: // (its spores are the family's)
        case ActorKind::Voltigore:
        case ActorKind::BabyVoltigore:
        case ActorKind::DrillSergeant:
        case ActorKind::Recruit:
        case ActorKind::CtfFlag: // (Capture the Flag's: Opposing Force's maps alone have them)
        case ActorKind::CtfBase:
        case ActorKind::Mortar:
        case ActorKind::NuclearBomb:
            return kFamilyOpfor;
        case ActorKind::PitWorm:
        case ActorKind::GeneWorm:
            return kFamilyOpforBoss;
        default:
            return kFamilyCore;
        }
    }

    /// LevelHeader::families: set in every file that says which families it
    /// needs (none needed is then this bit alone).
    inline constexpr std::uint8_t kLevelFamiliesKnown = 0x80;

    /// The families the actors of a map need (familyBit of each), with
    /// kLevelFamiliesKnown.
    template <typename Actors> inline std::uint8_t familiesOfActors(const Actors &actors)
    {
        std::uint8_t mask = kLevelFamiliesKnown;
        for (const auto &actor : actors)
        {
            const GameFamily f = familyOfKind(actor.kind);
            if (f != kFamilyCore)
                mask |= familyBit(f);
        }
        return mask;
    }

    /// The kinds a DS without an Expansion Pak leaves out of a map, and
    /// their models: its heap has no room for them on the tightest (the
    /// rats: t0a0b).
    inline bool actorDsiOnly(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Rat);
    }

    /// The kinds that think as the game's monsters do (HlAi.hpp).
    inline bool actorThinks(std::uint8_t kind)
    {
        switch (static_cast<ActorKind>(kind))
        {
        case ActorKind::Headcrab:
        case ActorKind::Zombie:
        case ActorKind::Barnacle:
        case ActorKind::Slave:
        case ActorKind::Bullsquid:
        case ActorKind::Houndeye:
        case ActorKind::Grunt:
        case ActorKind::Scientist:
        case ActorKind::Guard:
#if HLDS_WITH(OPFOR)
        case ActorKind::Otis:
        case ActorKind::GruntAlly:
        case ActorKind::MedicAlly:
        case ActorKind::ShockTrooper:
        case ActorKind::ShockRoach:
        case ActorKind::TorchAlly:
        case ActorKind::MaleAssassin:
        case ActorKind::PitDrone:
        case ActorKind::Gonome:
        case ActorKind::Voltigore:
        case ActorKind::PitWorm:
        case ActorKind::GeneWorm:
        case ActorKind::BabyVoltigore:
        case ActorKind::DrillSergeant:
        case ActorKind::Recruit:
#endif
#if HLDS_WITH(HUNGER)
        case ActorKind::ZombieBull:
#endif
#if HLDS_WITH(DECAY)
        case ActorKind::FocusEmitter:
#endif
        case ActorKind::Sitter:
        case ActorKind::Gman:
        case ActorKind::Generic:
        case ActorKind::Cockroach:
        case ActorKind::Leech:
        case ActorKind::AlienGrunt:
        case ActorKind::Controller:
        case ActorKind::Snark:
        case ActorKind::Osprey:
        case ActorKind::Gargantua:
        case ActorKind::BabyCrab:
        case ActorKind::Assassin:
        case ActorKind::Ichthyosaur:
        case ActorKind::Tentacle:
        case ActorKind::Apache:
        case ActorKind::BigMomma:
        case ActorKind::Nihilanth:
        case ActorKind::Boid:
        case ActorKind::Rat:
            return true;
        default:
            return false;
        }
    }

    inline constexpr std::uint8_t kActorSolid = 1; ///< the player cannot walk through it
    /// Not there when the map starts: a place kept for what a monstermaker
    /// makes.
    inline constexpr std::uint8_t kActorDormant = 2;
    /// A turret: hung from a ceiling, upside down; and one that comes out
    /// by itself when it sees someone (the others wait to be switched on).
    /// A monster the map keeps as a prisoner (the game's flag): it goes
    /// for nobody. The things glimpsed during the cascade are these.
    inline constexpr std::uint8_t kActorPrisoner = 16;
    inline constexpr std::uint8_t kActorCeiling = 4;
    /// Drawn upside down, turned over about the way it faces: a turret
    /// under a ceiling; or scenery the map has turned over (a half turn of
    /// pitch: c1a4d's bubbles in their pipes), which keeps the same bit.
    inline bool actorHungOver(std::uint8_t kind, std::uint8_t flags)
    {
        return (flags & kActorCeiling) != 0 &&
               (isTurret(kind) || kind == static_cast<std::uint8_t>(ActorKind::Cycler) ||
                kind == static_cast<std::uint8_t>(ActorKind::Generic) ||
                kind == static_cast<std::uint8_t>(ActorKind::Furniture));
    }
    inline constexpr std::uint8_t kActorAuto = 8;
    /// A tripmine: armed a second after the map starts, not two and a half.
    inline constexpr std::uint8_t kActorQuick = kActorAuto;
    /// ... a weapon lying about in one of Decay's maps, there for the first
    /// of its two players alone, or for the second.
    inline constexpr std::uint8_t kItemForFirst = kActorAuto;
    inline constexpr std::uint8_t kItemForSecond = 32;
    /// A soldier: one who does nothing until a script has had him; his
    /// squad's leader; one who does nothing until the player has seen him;
    /// one who has nothing to say while all is quiet.
    inline constexpr std::uint8_t kActorWaitScript = kActorAuto;
    inline constexpr std::uint8_t kActorLeader = 32;
    inline constexpr std::uint8_t kActorWaitSeen = 64;
    /// A monster_generic whose origin is the middle of its body, not its
    /// feet: the game gives holo.mdl and player.mdl the player's box
    /// (genericmonster.cpp) -- the hazard course's hologram. (Its bit is a
    /// soldier's and a tripmine's for other things.)
    inline constexpr std::uint8_t kActorCentred = kActorAuto;
    inline constexpr std::uint8_t kActorGag = 128;
    /// A monster_generic that turns its head to whom it talks to (Blue
    /// Shift's spawnflag 8, SF_HEAD_CONTROLLER). (The bit is a squad
    /// leader's, which no monster_generic is.)
    inline constexpr std::uint8_t kActorHeadTurns = kActorLeader;

    // What a soldier carries (ActorRecord::item, the low 8 bits): the
    // game's own "weapons" bits.
    inline constexpr std::uint32_t kGruntMp5 = 1;
    inline constexpr std::uint32_t kGruntGrenades = 2;
    inline constexpr std::uint32_t kGruntLauncher = 4;
    inline constexpr std::uint32_t kGruntShotgun = 8;
    /// ... and in the four bits above them, when he sets off what his
    /// record's `target` names (the game's "TriggerCondition": 1 and 7 to
    /// 11 at the sight or sound of the player, 2 hurt, 3 down to half his
    /// health, 4 killed). Once.
    inline constexpr int kGruntTriggerShift = 4;
    /// One of the people (a scientist, a guard), in the low bits of the same
    /// word: met before the disaster (the game's SF_MONSTER_PREDISASTER):
    /// he will not follow.
    inline constexpr std::uint32_t kPersonPreDisaster = 1;
    /// ... and Blue Shift's Dr. Rosenberg (a scientist of his own,
    /// monster_rosenberg): twice the health, and not to be provoked. (His
    /// voice is the converter's: in his map, the scientists' lines are his.)
    inline constexpr std::uint32_t kPersonRosenberg = 2;
    /// ... and Decay's Dr. Keller (monster_wheelchair): a guard's health, and
    /// no needle.
    inline constexpr std::uint32_t kPersonKeller = 8;
    /// ... and They Hunger's zombie cop (a guard with the map's spawnflag
    /// 64, SF_MONSTER_ZOMBIECOP): one of the dead, on the monsters' side,
    /// his aim five times looser, with nothing to say; not one to follow
    /// the player or to be told off.
    inline constexpr std::uint32_t kGuardZombieCop = 4;
    /// Whether `actor` (an ActorRecord or an ActorState) is a zombie cop.
    template <class Actor>
    inline bool zombieCop(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return actor.kind == static_cast<std::uint8_t>(ActorKind::Guard) && (actor.item & kGuardZombieCop) != 0;
#else
        (void)actor;
        return false;
#endif
    }
    /// ... and a zombie, there: Opposing Force's soldier (monster_zombie_
    /// soldier) in his own model, a fifth more health than a zombie (his
    /// 60, 60, 120 to its 50, 50, 100) and the same claws.
    inline constexpr std::uint32_t kZombieSoldier = 2;
    /// ... and in They Hunger, which voice it has (the map's "message", the
    /// folder of its sounds: 0 its own, then the cop's, the woman's, the new
    /// one's, the nurse's -- CommonSound::ZombieCopAlert on, three a voice),
    /// in the low three bits (Opposing Force's soldier's is never one of
    /// its), and whether it walks half again as fast (spawnflag 1024,
    /// SF_ZOMBIE_FASTMODE).
    inline constexpr std::uint32_t kZombieVoice = 7;
    inline constexpr std::uint32_t kZombieFast = 8;
    /// ... and a headcrab, there, in another shape (no squad, no voice): its
    /// chicken (monster_th_chicken) or the hand (einar_hand) -- past a
    /// person's lowest bit, which the map's flag 256 sets on any monster.
    inline constexpr std::uint32_t kHeadcrabChicken = 2;
    inline constexpr std::uint32_t kHeadcrabHand = 4;
    /// Which of those `actor` (an ActorRecord or an ActorState) is: 0 a
    /// headcrab's own, or anything else.
    template <class Actor>
    inline std::uint32_t hungerCrab(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return activeGame == kGameHunger && actor.kind == static_cast<std::uint8_t>(ActorKind::Headcrab)
                   ? actor.item & (kHeadcrabChicken | kHeadcrabHand)
                   : 0u;
#else
        (void)actor;
        return 0;
#endif
    }
    /// ... and a bullsquid, there, five times its size: its megasquid
    /// (monster_th_megasquid), ten times its health, a longer spit and
    /// reach, no whip, one of the monsters (not a predator) -- past a
    /// person's lowest bit too.
    inline constexpr std::uint32_t kSquidMega = 2;
    /// Its box (the game's UTIL_SetSize): 160 each way about it, 256 high,
    /// for what touches it and what is fired at it. The world it walks in
    /// meets the game's large hull instead, 64 across, at the box's least
    /// corner (HlWalk.hpp's monsterHullShift).
    inline constexpr int kMegaSquidHalf = 160, kMegaSquidHeight = 256;
    /// Whether `actor` (an ActorRecord or an ActorState) is one.
    template <class Actor>
    inline bool megaSquid(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return activeGame == kGameHunger && actor.kind == static_cast<std::uint8_t>(ActorKind::Bullsquid) &&
               (actor.item & kSquidMega) != 0;
#else
        (void)actor;
        return false;
#endif
    }
    /// ... and an alien slave, there, in its own model and voice: its baby
    /// kelly (monster_th_babykelly) -- past a person's lowest bit too.
    inline constexpr std::uint32_t kSlaveKelly = 2;
    /// Whether `actor` (an ActorRecord or an ActorState) is one.
    template <class Actor>
    inline bool babyKelly(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return activeGame == kGameHunger && actor.kind == static_cast<std::uint8_t>(ActorKind::Slave) &&
               (actor.item & kSlaveKelly) != 0;
#else
        (void)actor;
        return false;
#endif
    }
    /// ... and an alien grunt, there, in a man's shape: its Cyber Franklin
    /// (monster_th_cyberfranklin) -- six times the health, a man's box
    /// and hull, eyes all round, a kick for its fists and a voice of its
    /// own; past a person's lowest bit too.
    inline constexpr std::uint32_t kGruntFranklin = 2;
    /// His eye (his model's), and the man's box he has (the game's
    /// UTIL_SetSize: VEC_HUMAN_HULL).
    inline constexpr int kFranklinEye = 73, kFranklinHalf = 16, kFranklinHeight = 72;
    /// Whether `actor` (an ActorRecord or an ActorState) is he.
    template <class Actor>
    inline bool cyberFranklin(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return activeGame == kGameHunger && actor.kind == static_cast<std::uint8_t>(ActorKind::AlienGrunt) &&
               (actor.item & kGruntFranklin) != 0;
#else
        (void)actor;
        return false;
#endif
    }
    /// ... and an apache, there, in its own model: its boss (monster_th_boss)
    /// -- twice the health when the map says none, and a round from its gun
    /// every third time it is on its mark, not every second. In its flags,
    /// a squad leader's, which no apache is (its item is its first corner
    /// and its health).
    inline constexpr std::uint8_t kApacheBoss = kActorLeader;
    /// Whether `actor` (an ActorRecord or an ActorState) is it.
    template <class Actor>
    inline bool hungerBoss(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return activeGame == kGameHunger && actor.kind == static_cast<std::uint8_t>(ActorKind::Apache) &&
               (actor.flags & kApacheBoss) != 0;
#else
        (void)actor;
        return false;
#endif
    }
    /// Decay's alien flyer (monster_alienflyer): an apache's flight, with
    /// neither gun nor rocket, and ways of its own (HlDecayBoss.hpp). The
    /// same bit of its flags.
    template <class Actor>
    inline bool alienFlyer(const Actor &actor)
    {
#if HLDS_WITH(DECAY)
        return activeGame == kGameDecay && actor.kind == static_cast<std::uint8_t>(ActorKind::Apache) &&
               (actor.flags & kApacheBoss) != 0;
#else
        (void)actor;
        return false;
#endif
    }
    /// Whether `actor` is one of They Hunger's with a box not its kind's
    /// (its megasquid, its Cyber Franklin: the same bit of each kind), and
    /// that box, `half` each way about its feet and `height` up.
    static_assert(kSquidMega == kGruntFranklin, "hungerOwnBox tests one bit");
    template <class Actor>
    inline bool hungerOwnBox(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return activeGame == kGameHunger && (actor.item & kSquidMega) != 0 &&
               (actor.kind == static_cast<std::uint8_t>(ActorKind::Bullsquid) ||
                actor.kind == static_cast<std::uint8_t>(ActorKind::AlienGrunt));
#else
        (void)actor;
        return false;
#endif
    }
    template <class Actor>
    inline void hungerBoxSize(const Actor &actor, int &half, int &height)
    {
        const bool mega = actor.kind == static_cast<std::uint8_t>(ActorKind::Bullsquid);
        half = mega ? kMegaSquidHalf : kFranklinHalf;
        height = mega ? kMegaSquidHeight : kFranklinHeight;
    }
    inline constexpr int kZombieVoices = 5;
    template <class Actor>
    inline int zombieVoice(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return activeGame == kGameHunger ? static_cast<int>(actor.item & kZombieVoice) : 0;
#else
        (void)actor;
        return 0;
#endif
    }
    template <class Actor>
    inline bool zombieFast(const Actor &actor)
    {
#if HLDS_WITH(HUNGER)
        return activeGame == kGameHunger && (actor.item & kZombieFast) != 0;
#else
        (void)actor;
        return false;
#endif
    }
    /// Opposing Force's torch ally carries a Desert Eagle (the map's
    /// "weapons" bit 1): past a soldier's grenade bits (kGruntGrenades,
    /// kGruntLauncher) and the people's own lowest.
    inline constexpr std::uint32_t kTorchEagle = 16;
    /// ... and a male assassin his sniper rifle (the map's "weapons" bit 8,
    /// which is a grunt's shotgun's).
    inline constexpr std::uint32_t kMassnSniper = 16;
    /// A monster_generic, in bits 1..3 of the same word (from level version
    /// 48): how it is drawn (the map's rendermode and renderamt). 0 solid;
    /// 1..6 see-through, that many sevenths of it there; kActorLookHologram
    /// the game's hologram (renderfx 16), which fades and flickers as the
    /// game's does (hologramBlend).
    inline constexpr int kActorLookShift = 1;
    inline constexpr std::uint32_t kActorLookMask = 7;
    inline constexpr std::uint32_t kActorLookHologram = 7;

    // What a soldier calls out (Section::Speech): the game's HG_ groups.
    inline constexpr int kSpeakGrenade = 0; ///< a grenade lands by him
    inline constexpr int kSpeakAlert = 1;   ///< the leader, at the sight of the player
    inline constexpr int kSpeakCover = 2;   ///< hurt, and running for cover
    inline constexpr int kSpeakThrow = 3;   ///< about to throw or launch a grenade
    inline constexpr int kSpeakTaunt = 4;   ///< staying put
    inline constexpr int kSpeakCharge = 5;  ///< going in after someone out of sight
    inline constexpr int kSpeakIdle = 6;    ///< nothing doing
    inline constexpr int kSpeakQuestion = 7; ///< ... a question, and the answer to one
    inline constexpr int kSpeakAnswer = 8;
    inline constexpr int kSpeakClear = 9;   ///< "all clear", the answer to ...
    inline constexpr int kSpeakCheck = 10;  ///< ... "check in" (HG_CLEAR, HG_CHECK)
    inline constexpr int kSpeakMonster = 11; ///< at the sight of an alien
    inline constexpr int kSpeechGroups = 12;
    /// A level before version 64 has no kSpeakMonster group: its talk table
    /// is a group earlier (talkTableAt).
    inline constexpr int kSpeechGroupsBefore64 = 11;
    inline constexpr int kSpeechLines = 6;

    // What the people of the place say (the game's talkmonster groups):
    // after the soldiers' table in Section::Speech (version 32 on), how many
    // voices it has (version 83 on; Half-Life's two before), then for each
    // voice and slot the first of its lines and how many, then the lines
    // (Sentences) themselves. A slot is the game's TLK_* (in its order), then
    // what each voice has besides. A voice's number is in the levels: new
    // ones go after the rest.
    inline constexpr int kVoiceScientist = 0;
    inline constexpr int kVoiceBarney = 1;
    inline constexpr int kVoicesHalfLife = 2; ///< a level before version 83 has these
    // Opposing Force's.
    inline constexpr int kVoiceOtis = 2;        ///< OT_: Barney's slots
    inline constexpr int kVoiceAlly = 3;        ///< FG_: the soldiers on the player's side, talking
    inline constexpr int kVoiceAllyCombat = 4;  ///< FG_ ... fighting: its slots are kSpeak*
    inline constexpr int kVoiceAllyCalls = 5;   ///< MG_, TG_: the medic's and the engineer's (kTalkMedic*, kTalkTorch*)
    inline constexpr int kVoiceTrooper = 6;     ///< ST_: the shock troopers, fighting: kSpeak*
    inline constexpr int kVoiceDrill = 7;       ///< DR_: the drill sergeant, Barney's slots
    inline constexpr int kVoiceRecruit = 8;     ///< RC_: the recruits, likewise
    // Decay's: the two doctors, who may be in a map with other scientists.
    inline constexpr int kVoiceKeller = 9;     ///< DK_
    inline constexpr int kVoiceRosenberg = 10; ///< RO_ (Blue Shift's, alone in his map, has the scientists')
    inline constexpr int kVoicesMost = 11;
    enum : int
    {
        kTalkAnswer,
        kTalkQuestion,
        kTalkIdle,
        kTalkStare,
        kTalkUse,
        kTalkUnuse,
        kTalkStop,
        kTalkNoShoot,
        kTalkHello,
        kTalkPHello,
        kTalkPIdle,
        kTalkPQuestion,
        kTalkPlHurt1,
        kTalkPlHurt2,
        kTalkPlHurt3,
        kTalkSmell,
        kTalkWound,
        kTalkMortal,
        kTalkDecline, ///< SC_POK, BA_POK: "not now" (DeclineFollowing)
        kTalkExtra1,  ///< SC_SCREAM; BA_ATTACK
        kTalkExtra2,  ///< SC_HEAL;   BA_MAD
        kTalkExtra3,  ///< SC_FEAR;   BA_SHOT
        kTalkExtra4,  ///< SC_PLFEAR; BA_KILL
        kTalkSlots
    };
    inline constexpr int kTalkScream = kTalkExtra1, kTalkHeal = kTalkExtra2, kTalkFear = kTalkExtra3,
                         kTalkPlFear = kTalkExtra4;
    inline constexpr int kTalkAttack = kTalkExtra1, kTalkMad = kTalkExtra2, kTalkShot = kTalkExtra3,
                         kTalkKill = kTalkExtra4;
    /// Decay's doctors: what they say of being hurt, in a slot they have no
    /// lines for. (Not one of kOpForVoiceSlots: nothing else is to say it.)
    inline constexpr int kTalkDoctorPain = kTalkPHello;
    /// kVoiceAllyCalls's slots.
    inline constexpr int kTalkMedicHeal = 0, kTalkMedicNotHeal = 1, kTalkTorchOpen = 2, kTalkTorchNotOpen = 3,
                         kTalkTorchCutIt = 4;
    /// Where the talk table starts in Section::Speech, and how long its
    /// heading (first, count for each group) is.
    inline constexpr int kTalkTableAt = kSpeechGroups * kSpeechLines;
    /// Where the talk table starts in a level of `version`.
    inline constexpr int talkTableAt(std::uint16_t version)
    {
        return (version >= 64 ? kSpeechGroups : kSpeechGroupsBefore64) * kSpeechLines;
    }
    /// The heading of a talk table of `voices` voices (its first and count for
    /// each group), after which its lines are.
    inline constexpr int talkHeading(int voices) { return voices * kTalkSlots * 2; }
    /// The most lines of a group a map is given (all of the game's would be
    /// several hundred, and each a sound the map must name).
    inline constexpr int kTalkLines = 8;
    /// Who says lines of their own when asked to follow and to stop (the
    /// map's UseSentence and UnUseSentence, in place of their voice's
    /// kTalkUse and kTalkUnuse): from version 111, at the end of
    /// Section::Speech, kOwnLineWords words each -- the actor, then the two
    /// lines (Sentences: a group's first stands for any of the group;
    /// kOwnLineNone, their voice's own) -- then how many there are (0: the
    /// count alone, after a map's soldiers' or talk table).
    inline constexpr int kOwnLineWords = 3;
    inline constexpr std::uint16_t kOwnLineNone = 0xFFFF;

    /// Which slots Opposing Force's voices have (a bit each), from Otis's
    /// on: the console's, which has none of their names (the converter has
    /// them, and a host test holds the two together).
    inline constexpr std::uint32_t kOpForVoiceSlots[kVoicesMost - kVoicesHalfLife] = {
        0x7BF1FFu, // Otis: all but PHELLO, PIDLE, PQUEST and DECLINE
        0x7FF1FFu, // the allies: all but PHELLO, PIDLE, PQUEST (NOSHOOT: FG_SCARED)
        0xFFFu,    // ... fighting: kSpeak*
        0x1Fu,     // the medic's and the engineer's
        0xFFFu,    // the shock troopers: kSpeak*
        0x7FF9FFu, // the drill sergeant: all but PHELLO and PIDLE
        0x7FF9FFu, // the recruits: likewise
        0x6C01FCu, // Keller: no questions, no cures, no wounds
        0x7F70F0u, // Rosenberg: nothing to say until spoken to
    };
    /// Whether `voice` has a group in `slot` (null: not one; a group of no
    /// lines in the map still is).
    inline bool talkHasGroup(int voice, int slot);

    /// The game's name of each group ("!" before one line said as it is);
    /// null for one that voice has none of. Half-Life's voices (the
    /// converter's tables have Opposing Force's).
    inline const char *talkGroupName(int voice, int slot)
    {
        static const char *const kScientist[kTalkSlots] = {
            "SC_ANSWER", "SC_QUESTION", "SC_IDLE",   "SC_STARE",  "SC_OK",     "SC_WAIT",   "SC_STOP",   "SC_SCARED",
            "SC_HELLO",  "SC_PHELLO",   "SC_PIDLE",  "SC_PQUEST", "!SC_CUREA", "!SC_CUREB", "!SC_CUREC", "SC_SMELL",
            "SC_WOUND",  "SC_MORTAL",   "SC_POK",    "SC_SCREAM", "SC_HEAL",   "SC_FEAR",   "SC_PLFEAR"};
        static const char *const kBarney[kTalkSlots] = {
            "BA_ANSWER", "BA_QUESTION", "BA_IDLE", "BA_STARE",  "BA_OK",     "BA_WAIT",   "BA_STOP",   "BA_SCARED",
            "BA_HELLO",  nullptr,       nullptr,   "BA_PQUEST", "!BA_CUREA", "!BA_CUREB", "!BA_CUREC", "BA_SMELL",
            "BA_WOUND",  "BA_MORTAL",   "BA_POK",  "BA_ATTACK", "BA_MAD",    "BA_SHOT",   "BA_KILL"};
        if (slot < 0 || slot >= kTalkSlots)
            return nullptr;
        return voice == kVoiceScientist ? kScientist[slot] : (voice == kVoiceBarney ? kBarney[slot] : nullptr);
    }
    inline bool talkHasGroup(int voice, int slot)
    {
        if (voice < kVoicesHalfLife)
            return talkGroupName(voice, slot) != nullptr;
        return voice < kVoicesMost && slot >= 0 && slot < kTalkSlots &&
               ((kOpForVoiceSlots[voice - kVoicesHalfLife] >> slot) & 1u) != 0;
    }

    enum class ItemKind : std::uint8_t
    {
        None,
        Crowbar,
        Glock,
        Shotgun,
        GlockClip,
        Buckshot,
        HealthKit,
        Battery,
        Suit, ///< the HEV suit: armour is for someone wearing it
        Grenades, ///< hand grenades: five of them
        Mp5,        ///< the MP5: comes with 25 rounds
        Python,     ///< the .357: comes loaded
        Mp5Clip,    ///< 50 of 9 mm
        AmmoBox,    ///< 200 of 9 mm
        ArGrenades, ///< two for the MP5's launcher
        Ammo357,    ///< six
        // The weapons that came after the first six (and their ammunition):
        Crossbow,   ///< comes with five bolts in it
        Bolts,      ///< five for the crossbow
        Satchel,    ///< one charge
        Tripmine,   ///< one mine
        Snark,      ///< a nest of five
        // ... and the last four, and the box of ammunition (from level
        // version 31, cooked after even those above: kItemFirstLast):
        Rpg,        ///< comes with a rocket in it and one besides
        RpgClip,    ///< two rockets
        Gauss,      ///< 20 uranium
        GaussClip,  ///< 20 uranium (the egon's too)
        Egon,       ///< 20 uranium
        Hornetgun,  ///< full of hornets
        /// A weaponbox: ammunition of several kinds at once. ActorRecord::item
        /// is this in its low 8 bits, and above them where in the level's
        /// Strings what is in it is written: "uranium=60 rockets=8".
        Weaponbox,
        // From level version 39.
        Antidote, ///< one more antidote (Arsenal::antidotes)
        Security, ///< a security card (Arsenal::securityCards)
        /// Air for the player under water (item_airtank): it stays, and
        /// gives again 30 seconds on; shot, it bursts.
        Airtank,
        // From level version 45, cooked last of all.
        LongJump, ///< the long jump module (kArsenalLongJump): for someone wearing the suit
        // Blue Shift's (its maps only: no Half-Life map has them).
        ArmorVest, ///< a guard's vest: 60 armour, for someone wearing the suit
        Helmet,    ///< ... and helmet: 40
        /// A soda can out of a machine (env_beverage's item_sodacan): one
        /// kept dormant at each machine, woken each time it gives one, a
        /// point of health to whoever takes it (HlLogic.hpp, Beverage).
        SodaCan,
        // Opposing Force's (its maps only).
        PipeWrench, ///< weapon_pipewrench (kWeaponPipeWrench)
        Knife,      ///< weapon_knife (kWeaponKnife)
        Eagle,      ///< weapon_eagle (kWeaponEagle)
        EagleClip,  ///< ammo_eagleclip: seven of the .357's rounds
        ShockRifle, ///< weapon_shockrifle (kWeaponShock): a roach that grows its own charge
        Displacer,  ///< weapon_displacer (kWeaponDisplacer): 40 uranium
        SporeLauncher, ///< weapon_sporelauncher (kWeaponSpores): five spores in it
        Ammo556,    ///< ammo_556: 50 of the M249's rounds (kOf556)
        Grapple,    ///< weapon_grapple (kWeaponGrapple): the barnacle
        M249,       ///< weapon_m249 (kWeaponM249): 50 rounds in its belt
        Sniper,     ///< weapon_sniperrifle (kWeaponSniper): five 7.62 rounds in it
        Ammo762,    ///< ammo_762: five of the sniper rifle's rounds (kOf762)
        Penguin,    ///< weapon_penguin (kWeaponPenguin): three penguins (kOfPenguins)
        // Capture the Flag's power-ups: one carried at a time, kept until
        // death.
        CtfRegeneration, ///< item_ctfregeneration: health back over time, past 100
        CtfPortableHev,  ///< item_ctfportablehev: armour back over time, past 100
        CtfLongJump,     ///< item_ctflongjump: the long jump
        CtfBackpack,     ///< item_ctfbackpack: ammunition for every gun, over and over
        CtfAccelerator,  ///< item_ctfaccelerator: more damage from every shot
#if HLDS_WITH(HUNGER)
        // They Hunger's (its maps only; from level version 131).
        Shovel,       ///< weapon_th_shovel (kWeaponShovel)
        Spanner,      ///< weapon_th_spanner (kWeaponSpanner)
        Ap9,          ///< weapon_th_ap9 (kWeaponAp9): 80 rounds, 40 of them in it
        Ap9Clip,      ///< ammo_th_ap9: 40 of its rounds
        Taurus,       ///< weapon_th_taurus (kWeaponTaurus): 20 rounds, 10 in it
        TaurusClip,   ///< ammo_th_taurus: 10
        Hkg36,        ///< weapon_th_sniper (kWeaponHkg36): five rounds in it
        Einar1,       ///< weapon_einar1 (kWeaponEinar1): the same
        RifleRounds,  ///< ammo_th_sniper, ammo_einar1: five for either (kThRifle)
        Medkit,       ///< weapon_th_medkit (kWeaponMedkit): eight charges
        Chaingun,     ///< weapon_th_chaingun, weapon_hornetgun: 100 of 9 mm in it
        Flamethrower, ///< weapon_egon there: 25 gas (the uranium's place)
        Gas,          ///< ammo_egonclip there: 25 gas
        /// weapon_9mmhandgun there with "body" 1: the pistol with its
        /// silencer on (kArsenalThSilencer), as the Glock (from version 137)
        SilencedGlock,
#endif
        Count
    };
    /// The first of those: an actor of one of these is cooked after every
    /// other actor (so that a save made before they were points at the same
    /// actors it did).
    inline constexpr ItemKind kItemFirstMore = ItemKind::Crossbow;
    /// Whether `item` is a weapon lying about (the game's CBasePlayerItem):
    /// it falls as a point, and is taken from further off than an item.
    constexpr bool itemIsWeapon(ItemKind item)
    {
        switch (item)
        {
        case ItemKind::Crowbar: case ItemKind::Glock: case ItemKind::Shotgun: case ItemKind::Grenades:
        case ItemKind::Mp5: case ItemKind::Python: case ItemKind::Crossbow: case ItemKind::Satchel:
        case ItemKind::Tripmine: case ItemKind::Snark: case ItemKind::Rpg: case ItemKind::Gauss:
        case ItemKind::Egon: case ItemKind::Hornetgun: case ItemKind::PipeWrench:
        case ItemKind::Knife: case ItemKind::Eagle: case ItemKind::ShockRifle: case ItemKind::Displacer:
        case ItemKind::SporeLauncher: case ItemKind::Grapple: case ItemKind::M249: case ItemKind::Sniper:
        case ItemKind::Penguin:
#if HLDS_WITH(HUNGER)
        case ItemKind::Shovel: case ItemKind::Spanner: case ItemKind::Ap9: case ItemKind::Taurus:
        case ItemKind::Hkg36: case ItemKind::Einar1: case ItemKind::Medkit: case ItemKind::Chaingun:
        case ItemKind::Flamethrower: case ItemKind::SilencedGlock:
#endif
            return true;
        default:
            return false;
        }
    }
    /// ... and the first of the last ones, cooked after those (so that a
    /// save of a map of version 30 points at the same actors it did).
    inline constexpr ItemKind kItemFirstLast = ItemKind::Rpg;
    inline constexpr int kItemStringShift = 8; ///< a weaponbox's Strings offset, in ActorRecord::item
    /// The suit's: the line it says as it is taken (the game's !HEV_AAx, or
    /// !HEV_A0 for one flagged to be short), as its Sentences index plus
    /// one (0: none, as in a map from before level version 56), in bits
    /// 8..23 of ActorRecord::item ...
    inline constexpr int kItemSuitLineShift = 8;
    /// ... and in bit 24, that it is the short one ...
    inline constexpr std::uint32_t kItemSuitShort = 1u << 24;
    /// ... and in bit 25, that it is They Hunger's with no HEV in it
    /// (kArsenalNoHev: flag 32), which says nothing.
    inline constexpr std::uint32_t kItemSuitNoHev = 1u << 25;
    /// A Capture the Flag power-up's, in bit 8: that it starts at one of the
    /// map's places for them, not its own (the game's flag 4).
    inline constexpr std::uint32_t kItemCtfRandomPlace = 1u << 8;
    /// The suit's line (kItemSuitLineShift): a Sentences index, or -1.
    inline int itemSuitLine(std::uint32_t item)
    {
        return static_cast<int>((item >> kItemSuitLineShift) & 0xFFFFu) - 1;
    }
    /// Whether an item actor's ActorRecord::item makes sense: a kind there is,
    /// and for a weaponbox where its contents are in the level's Strings
    /// (`stringsSize` bytes); for the suit, a line there is of the
    /// `sentenceCount`; for anything else nothing above the kind.
    inline bool itemWordOk(std::uint32_t item, std::uint32_t stringsSize, std::uint32_t sentenceCount = 0)
    {
        const std::uint32_t kind = item & 0xFFu;
        if (kind >= static_cast<std::uint32_t>(ItemKind::Count))
            return false;
        if (kind == static_cast<std::uint32_t>(ItemKind::Weaponbox))
            return (item >> kItemStringShift) < stringsSize;
        if (kind == static_cast<std::uint32_t>(ItemKind::Suit))
            return (item >> 26) == 0 && itemSuitLine(item) < static_cast<int>(sentenceCount);
#if HLDS_WITH(OPFOR)
        if (kind >= static_cast<std::uint32_t>(ItemKind::CtfRegeneration) &&
            kind <= static_cast<std::uint32_t>(ItemKind::CtfAccelerator))
            return (item & ~(0xFFu | kItemCtfRandomPlace)) == 0;
#endif
        return (item >> kItemStringShift) == 0;
    }

    /// A sound the map plays: the file it is in under snd/ on the card,
    /// without the extension ("ambience_labdrone2.11k"). Empty: the map has
    /// no use for the sound of this index.
    ///
    /// `twin`, if not 0: a DSi has a better copy of it beside that one, at
    /// that many thousand samples a second (the same name with that number
    /// in it: "weapons_hks1.22k"). A DS has not the memory for those.
    struct SoundRef
    {
        char name[47];
        std::uint8_t twin;
    };
    static_assert(sizeof(SoundRef) == 48);
    /// One of the common sounds as a map has it: `rate`, the thousands of
    /// samples a second it is cooked at (0: the map has not kept it), with
    /// kCommonSoundLoops if it loops; `twin` as SoundRef's. Its name on the
    /// card is made from those and its path (soundCardName): 2 bytes, not a
    /// SoundRef's 48 -- some 13 KB a map, of a DS's heap.
    struct CommonSoundRef
    {
        std::uint8_t rate;
        std::uint8_t twin;
    };
    static_assert(sizeof(CommonSoundRef) == 2);
    inline constexpr std::uint8_t kCommonSoundLoops = 0x80;
    /// In `twin`: a sound of a weapon the map was not cooked with
    /// (kModelRefLazy) -- not loaded with the map nor in its archive, but
    /// read out of the common one when it is first played.
    inline constexpr std::uint8_t kSoundLazy = 0x80;
    inline bool soundLazy(const SoundRef &ref)
    {
        return (ref.twin & kSoundLazy) != 0;
    }

    /// The name of a sound's better copy (SoundRef::twin): `name` with its
    /// rate changed. False if `name` is not of the usual shape.
    inline bool soundTwinName(const SoundRef &ref, char *out, std::size_t size)
    {
        const char *dot = nullptr;
        for (const char *c = ref.name; *c != '\0'; ++c)
            dot = *c == '.' ? c : dot;
        const int rate = ref.twin & ~kSoundLazy;
        if (rate == 0 || dot == nullptr)
            return false;
        const std::size_t stem = static_cast<std::size_t>(dot - ref.name) + 1;
        std::size_t end = stem;
        while (ref.name[end] >= '0' && ref.name[end] <= '9')
            ++end;
        // (stem, two digits, the letter that says whether it loops, NUL.)
        if (stem + 4 > size || ref.name[end] == '\0' || ref.name[end + 1] != '\0')
            return false;
        for (std::size_t i = 0; i < stem; ++i)
            out[i] = ref.name[i];
        out[stem] = static_cast<char>('0' + (rate / 10) % 10);
        out[stem + 1] = static_cast<char>('0' + rate % 10);
        out[stem + 2] = ref.name[end];
        out[stem + 3] = '\0';
        return true;
    }
    /// A sprite the map draws: its atlas (spr/<name>.<w>x<h>.htx on the
    /// card) and how that is cut into frames -- `columns` to a row, each
    /// `cellWidth` by `cellHeight` texels -- and how big it is in the world
    /// at scale 1 (units). No frames: the map has no use for the sprite of
    /// this index, or the game has no such file.
    struct SpriteRef
    {
        char name[24];
        std::uint16_t width;  ///< of the atlas, texels
        std::uint16_t height;
        std::uint8_t cellWidth;
        std::uint8_t cellHeight;
        std::uint8_t columns;
        std::uint8_t frames;
        std::uint16_t worldWidth;
        std::uint16_t worldHeight;
        std::uint8_t kind; ///< kSprite*: which way it faces
        /// How many frames the game's own sprite has: what its animation is
        /// timed by (the atlas may hold fewer, evenly taken).
        std::uint8_t sourceFrames;
        std::uint8_t pad[2];
    };
    static_assert(sizeof(SpriteRef) == 40);
    inline constexpr std::uint16_t kNoSprite = 0xFFFF;
    /// A tank's sprite field with no sprite in it (LogicKind::Tank).
    inline constexpr std::uint16_t kTankSpriteNone = 0x0FFF;

    /// What a logic record sounds like: indices into Sounds, 0xFFFF for
    /// none. A door's or a button's moving and stopping (a moving sound
    /// that goes round is heard for as long as the thing moves); what
    /// something that breaks sounds like breaking (in `move`); what
    /// something that turns hums like (in `move`). And what a door or a
    /// button that will not work for the player answers with: a sound, and
    /// a spoken line (into Sentences). An ambient_generic's is not sounds at
    /// all, but its AmbientRamp.
    struct LogicSound
    {
        std::uint16_t move;
        std::uint16_t stop;
        std::uint16_t locked;
        std::uint16_t lockedLine;
        /// ... and with what, each time it opens or is pressed.
        std::uint16_t unlocked;
        std::uint16_t unlockedLine;
    };
    static_assert(sizeof(LogicSound) == 12);
    /// How an ambient_generic's pitch and volume change as it plays (its
    /// "preset" worked out, or its own keys), in the place of its LogicSound
    /// (ambientRampOf). Pitch is in percent, volume 0..100; a ramp's or a
    /// fade's speed is its key's 0..100 (none 0): it moves (101 - x) / 4
    /// percent a step, a step every fifth of a second. The wobble's speed is
    /// its key's 0..1000, kept to 255 (beyond, it swings end to end each
    /// step all the same).
    struct AmbientRamp
    {
        std::uint8_t pitchRun, pitchStart;
        std::uint8_t volRun;   ///< 0..100; kAmbientNoRamp: none, it plays as its record says
        std::uint8_t volStart; ///< 0..100
        std::uint8_t spinUp, spinDown, fadeIn, fadeOut;
        /// The wobble: bits 0-1 its shape (kLfo*), 2-9 its speed, 10-16
        /// how much of the pitch and 17-23 of the volume it moves (0..100),
        /// 24-30 the steps of a spin that each use takes further (cspinup).
        std::uint32_t lfo;
    };
    static_assert(sizeof(AmbientRamp) == sizeof(LogicSound));
    inline constexpr std::uint8_t kAmbientNoRamp = 0xFF;
    inline constexpr std::uint32_t kLfoNone = 0, kLfoSquare = 1, kLfoTriangle = 2, kLfoRandom = 3;
    inline constexpr std::uint32_t lfoShape(std::uint32_t lfo) { return lfo & 3; }
    inline constexpr std::uint32_t lfoSpeed(std::uint32_t lfo) { return (lfo >> 2) & 0xFF; }
    inline constexpr std::uint32_t lfoPitch(std::uint32_t lfo) { return (lfo >> 10) & 0x7F; }
    inline constexpr std::uint32_t lfoVolume(std::uint32_t lfo) { return (lfo >> 17) & 0x7F; }
    inline constexpr std::uint32_t lfoSpinSteps(std::uint32_t lfo) { return (lfo >> 24) & 0x7F; }
    inline constexpr std::uint32_t lfoPack(std::uint32_t shape, std::uint32_t speed, std::uint32_t pitch,
                                           std::uint32_t volume, std::uint32_t spinSteps)
    {
        return (shape & 3) | (speed & 0xFF) << 2 | (pitch & 0x7F) << 10 | (volume & 0x7F) << 17 |
               (spinSteps & 0x7F) << 24;
    }
    /// Record `record`'s ramp, if it is an ambient_generic with one: its
    /// LogicSound read as an AmbientRamp.
    inline bool ambientRampOf(const LogicRecord &record, const LogicSound &sound, AmbientRamp &ramp)
    {
        if (record.kind != static_cast<std::uint8_t>(LogicKind::Ambient))
            return false;
        std::memcpy(&ramp, &sound, sizeof(ramp));
        return ramp.volRun != kAmbientNoRamp;
    }
    /// A spoken line: `wordCount` words from SentenceWords, one after
    /// another, at the line's `volume`.
    struct SentenceRecord
    {
        std::uint16_t firstWord;
        std::uint8_t wordCount;
        std::uint8_t volume; ///< 0..127
        /// How many lines of its group come straight after it, of which it
        /// is the first: a panel's "access denied" and its like, said in
        /// turn (HlLogic.hpp's lockSay). 0:
        /// it is said itself (every line of a map cooked before it, where
        /// this was an unused pitch).
        std::uint8_t kin;
        std::uint8_t pad[3];
    };
    static_assert(sizeof(SentenceRecord) == 8);
    /// One word of a line, as the game's sentences.txt has it said: which
    /// sound, how fast (percent; 0: as recorded), how loud (percent of the
    /// line's), and where it is cut off (percent of its length).
    struct SentenceWord
    {
        std::uint16_t sound; ///< into Sounds
        std::uint8_t pitch;
        std::uint8_t volume;
        std::uint8_t end;
        std::uint8_t pad[3];
    };
    static_assert(sizeof(SentenceWord) == 8);

    /// A sound one of the map's models makes in one of its clips (a
    /// footstep in a walk, a line in a scene): the hash of its name, which
    /// is what the model's event knows it by (HlModel.hpp), and where it is
    /// in Sounds. Sorted by hash.
    struct ModelSound
    {
        std::uint32_t hash;
        std::uint16_t sound;
        std::uint16_t pad;
    };

    /// A place with a sound of its own: within `radius` units of `origin`,
    /// what is heard echoes as a room of the game's type `type` does
    /// (HlRoomPresets.hpp).
    struct RoomRecord
    {
        fx origin[3];
        std::uint16_t radius;
        std::uint8_t type;
        std::uint8_t pad;
    };

    /// Where something that walks can stand, as the map's author marked it:
    /// its feet, in the world -- and the ways on from there (`linkCount` of
    /// PathLinks from `firstLink`).
    struct PathNode
    {
        fx pos[3];
        std::uint16_t firstLink;
        std::uint8_t linkCount;
        std::uint8_t flags; ///< kPathNode*
    };
    static_assert(sizeof(PathNode) == 16);
    inline constexpr std::uint8_t kPathNodeWater = 1; ///< under water
    /// In the air: for what flies only (a map with an alien controller).
    inline constexpr std::uint8_t kPathNodeAir = 2;
    inline constexpr std::uint8_t kNoPathNode = 255;
    inline constexpr int kMaxPathNodes = 254;
    /// A way from one node to another: who can take it (by size), how long
    /// it is, and the brush that stands in it -- a door, which may be shut
    /// or locked just now, or something that has to be broken first.
    ///
    /// Where the game came with its own graph of a map
    /// (maps/graphs/<map>.nod) the links are that graph's, each tried once
    /// with the walk the console really makes; otherwise they are worked
    /// out. There is no table of ways from each node to each: the console
    /// finds its way when it needs one, over the links as they are at that
    /// moment (HlWalk.hpp, pathStep).
    /// A path link's length is in sixteenths of a unit (the game's are
    /// floats: two ways only a little apart in length are told apart, as
    /// its FindShortestPath tells them). Its longest, c1a4's, is 3,544.
    inline constexpr int kPathLinkShift = 4;

    struct PathLink
    {
        std::uint8_t to;
        std::uint8_t flags;   ///< kPathLink*
        std::uint16_t length; ///< in sixteenths of a unit (kPathLinkShift)
        std::uint16_t brush;  ///< into Brushes, or kNoBrush
        std::uint16_t pad;
    };
    static_assert(sizeof(PathLink) == 8);
    inline constexpr std::uint8_t kPathLinkSmall = 1; ///< for what is 24 units across (a headcrab)
    inline constexpr std::uint8_t kPathLinkHuman = 2; ///< for a person
    inline constexpr std::uint8_t kPathLinkLarge = 4; ///< for what is 64 across (a bullsquid)
    /// One way only: off a ledge, down to the node below.
    inline constexpr std::uint8_t kPathLinkDrop = 8;
    /// For what flies (on a map that has something that does).
    inline constexpr std::uint8_t kPathLinkFly = 16;

    /// A person or a prop that is a model: where it starts and as what.
    struct ActorRecord
    {
        std::uint16_t model;  ///< into ModelRefs
        std::uint16_t name;   ///< name id; 0 = none
        fx origin[3];         ///< its feet
        std::uint16_t yaw;    ///< turns
        std::uint8_t body;
        std::uint8_t kind;    ///< ActorKind
        std::uint32_t clip;   ///< nameHash of the clip it starts in; 0 = the model's first
        std::uint8_t flags;   ///< kActor*
        std::uint8_t light;   ///< how bright it stands, or its tint: kActorLight*
        /// Name id of what an item fires when it is taken, or a turret when
        /// it comes out, folds away or is destroyed; 0 = nothing.
        std::uint16_t target;
        /// For an ActorKind::Item: its ItemKind. For an osprey or an apache: the corner
        /// it flies to first, plus one (0: none), in the low 16 bits (for big
        /// momma, her first MommaNode record, the same) -- it
        /// has one skin, and sets nothing off. For anything else: its
        /// skin in bits 8..15 (kActorSkinShift), and for a soldier which
        /// weapons he has in the low 8 (kGrunt*) and the name id of his
        /// squad in the top 16. A tripmine's low 8 are how far up it
        /// points, in 256ths of a turn.
        std::uint32_t item;
    };
    inline constexpr int kActorSkinShift = 8;
    inline constexpr int kActorSquadShift = 16;
    /// They Hunger's zombie, guard, scientist and apache, which never have
    /// a squad: in its place, the map's "health" (its Spawn takes it over
    /// the game's when it is not 0), 0 for the game's own.
    inline constexpr bool actorHealthKind(std::uint8_t kind)
    {
        return kind == static_cast<std::uint8_t>(ActorKind::Zombie) ||
               kind == static_cast<std::uint8_t>(ActorKind::Guard) ||
               kind == static_cast<std::uint8_t>(ActorKind::Scientist) ||
               kind == static_cast<std::uint8_t>(ActorKind::Apache);
    }
    template <typename Record> inline int actorOwnHealth(const Record &record)
    {
#if HLDS_WITH(HUNGER)
        if (activeGame == kGameHunger && actorHealthKind(record.kind))
            return static_cast<int>(record.item >> kActorSquadShift);
#else
        (void)record;
#endif
        return 0;
    }
    /// How many of a model's skins a map can put on an actor (its "skin",
    /// from 0), and so how many the converter cooks: four in Half-Life and
    /// its expansions; They Hunger's people have a fifth (the asylum's
    /// zombie guard, the patient).
    inline constexpr int actorSkinsOf(GameId game)
    {
        return game == kGameDecay ? 6 : (game == kGameHunger ? 5 : 4);
    }
    /// A monster_generic nothing hurts, which a shot rings off (Opposing
    /// Force's loader, monster_op4loader): in the low bit, one of the
    /// people's (kPersonPreDisaster), which a generic, who follows no one,
    /// never has (from level version 92 a map's spawnflag 256 no longer sets
    /// it on one).
    inline constexpr std::uint32_t kGenericUnhurt = 1;
    /// ... and in Decay, that bit: one in the model of either doctor, who is
    /// one of the people though its head does not turn (HlDrawPlan.hpp).
    inline constexpr std::uint32_t kGenericDoctor = 1;
    /// A Pose of Decay's, or of Half-Life's PlayStation 2 maps, in bits 4..7 of the same word (from level version
    /// 157): what of a wall unit it is, which moves (HlUnits.hpp); or
    /// only that it stays where the map has it -- on a wall, in the air --
    /// where a body, and furniture, come down to the floor.
    enum class PosePart : std::uint8_t
    {
        None,
        HealthArm,
        SuitArm,
        Tank,    ///< the health charger's
        Scanner, ///< an eye scanner
        Hangs,
        Still, ///< a wall unit's, that does not move: a pane, a broken scanner
    };
    inline constexpr int kPosePartShift = 4;
    /// The games whose maps may have them.
    inline constexpr bool gameHasUnits(GameId game) { return game == kGameDecay || game == kGameHalfLife; }
    template <class Actor>
    inline PosePart posePart(const Actor &actor)
    {
#if HLDS_WITH(UNITS) || HLDS_DS_CHILD
        if (gameHasUnits(activeGame) && actor.kind == static_cast<std::uint8_t>(ActorKind::Pose))
            return static_cast<PosePart>((actor.item >> kPosePartShift) & 15u);
#else
        (void)actor;
#endif
        return PosePart::None;
    }
    template <class Actor>
    inline bool poseMoves(const Actor &actor)
    {
        // (A console sent the game has not what moves them: HlUnits.hpp.)
        const PosePart part = posePart(actor);
        return HLDS_WITH(UNITS) && part != PosePart::None && part != PosePart::Hangs && part != PosePart::Still;
    }
    /// Whether it is (part of) a charger or an eye scanner: a thing to use.
    template <class Actor>
    inline bool poseIsUnit(const Actor &actor)
    {
        const PosePart part = posePart(actor);
        return part != PosePart::None && part != PosePart::Hangs;
    }
    /// A tentacle's in the same top 16 bits (from level version 146; a
    /// build before takes them for a squad): how far round it may turn
    /// from where it was put, in degrees ("sweeparc" halved; 0 is the
    /// game's own, 65), and what its taps sound of (0, as a map cooked
    /// before has them: of the silo's).
    inline constexpr int kTentacleArcShift = 16;
    inline constexpr int kTentacleTapShift = 24;
    inline constexpr std::uint32_t kTentacleTapSilo = 0, kTentacleTapDirt = 1, kTentacleTapWater = 2,
                                   kTentacleTapNone = 3;
    /// A roach's in the same top 16 bits (from level version 68): the
    /// light style that changes -- switched (32 on), and from version 69
    /// one that flickers by itself (1 to 12) too -- that lights its floor
    /// most, plus one (0: none).
    inline constexpr int kRoachLightShift = 16;
    /// ActorRecord::light, its top bit: the map's SF_MONSTER_FADECORPSE --
    /// dead, it fades away (the game's FadeMonster). The rest is the light.
    inline constexpr std::uint8_t kActorLightFadeCorpse = 0x80;
    /// ... and the one below it (from level version 82): drawn not at all,
    /// the map has it see-through to nothing (a render mode other than
    /// normal, with an amount of 0) until an env_render shows it -- Blue
    /// Shift's soldiers waiting behind a door, the gun on the floor. At run
    /// time ActorState::light's same bit, which env_render sets and clears.
    inline constexpr std::uint8_t kActorLightUnseen = 0x40;
    /// ... and the one below that (from level version 84): a monster the
    /// map keeps out of its monster clips (kBrushMonsterClip): its
    /// SF_MONSTER_HITMONSTERCLIP (4), or its monstermaker's
    /// SF_MONSTERMAKER_MONSTERCLIP (8). At run time ActorState::light's.
    inline constexpr std::uint8_t kActorLightMonsterClip = 0x20;
    /// How bright it stands, of the light's bits (16..31), or (from level
    /// version 155) 1 to 7: a tint, the channels its light has, red in the
    /// low bit, then green and blue.
    inline constexpr std::uint8_t kActorLightLevel = 0x1F;
    /// One channel (0 red, 1 green, 2 blue) of the light it is drawn in.
    inline constexpr int actorLightChannel(std::uint8_t light, int channel)
    {
        const int level = light & kActorLightLevel;
        if (level == 0 || level > 7)
            return level;
        return ((level >> channel) & 1) != 0 ? 24 : 4;
    }

    enum class EntityClass : std::uint16_t
    {
        Worldspawn,
        InfoPlayerStart,
        /// Where a player comes into a game between consoles (the game's
        /// info_player_deathmatch): a map that has any is a multiplayer map.
        InfoPlayerDeathmatch,
        /// Where the game shows the map between matches (its
        /// info_intermission), facing as it does: what the map's preview is
        /// taken from. Pitch as an entity's angles have it: down is more.
        InfoIntermission,
        /// Opposing Force's places the displacer takes the player to: in
        /// Xen (info_displacer_xen_target), and back on Earth
        /// (info_displacer_earth_target), facing as they do.
        DisplacerXenTarget,
        DisplacerEarthTarget,
        /// Not an entity of its own: one of the map's that has a globalname,
        /// which makes it the same thing as its namesake in another map
        /// (HlGlobalEnts.hpp). `reserved[0]` is the name's nameHash,
        /// `reserved[1]` the logic record it is -- or, with kGlobalOfActor in
        /// `flags`, the actor. Nothing else of the record is used. (From
        /// level version 116; a build before reads past it.)
        GlobalName,
        /// Capture the Flag's places a player comes in at (info_ctfspawn):
        /// `flags` the team's whose they are (kCtfBlackMesa,
        /// kCtfOpposingForce; 0: either's), facing as they do.
        CtfSpawn,
        /// ... the places its power-ups are put at, as each comes back
        /// (info_ctfspawn_powerup): `flags` the same.
        CtfPowerupSpawn,
        /// ... and the map's own rules (info_ctfdetect): `flags` the
        /// captures that win (0: the match's own limit); `reserved[0]` how
        /// long a dropped flag lies before it goes home, and, from bit 16,
        /// how long a power-up lies before it is put back, in seconds;
        /// `reserved[1]` (from level version 151) what counts for points --
        /// how near its stand a flag is defended, in units, and from bit 16
        /// how long after a carrier is shot one is defended, and from bit
        /// 24 how long after a flag is sent home its capture is helped, in
        /// seconds.
        CtfDetect,
    };
    inline constexpr std::uint16_t kGlobalOfActor = 1;

    struct EntityRecord
    {
        std::uint16_t classId; ///< EntityClass
        std::uint16_t flags;
        fx origin[3];
        std::uint16_t angles[3]; ///< pitch, yaw, roll in turns
        std::uint16_t model;     ///< into Models; 0 = none
        std::uint32_t reserved[2];
    };

    /// How many places a monstermaker's record keeps, and which actor its
    /// `n`th is: extra[1] of them from extra[0], then extra[3]'s block.
    inline int makerPlaces(const LogicRecord &r)
    {
        return static_cast<int>(r.extra[1] + (r.extra[3] >> 16));
    }
    inline int makerPlace(const LogicRecord &r, int n)
    {
        return n < static_cast<int>(r.extra[1]) ? static_cast<int>(r.extra[0]) + n
                                                : static_cast<int>(r.extra[3] & 0xFFFFu) + n - static_cast<int>(r.extra[1]);
    }

    static_assert(sizeof(SectionDir) == 12);
    static_assert(sizeof(LevelHeader) == 64);
    static_assert(sizeof(Plane) == 16);
    static_assert(sizeof(Node) == 20);
    static_assert(sizeof(Leaf) == 24);
    static_assert(sizeof(Surface) == 24);
    static_assert(sizeof(Model) == 44);
    static_assert(sizeof(ClipNode) == 8);
    static_assert(sizeof(TextureRef) == 40);
    static_assert(sizeof(EntityRecord) == 32);
    static_assert(sizeof(Brush) == 40);
    static_assert(sizeof(LogicRecord) == 80);
    static_assert(sizeof(Landmark) == 16);
    static_assert(sizeof(ModelRef) == 24);
    static_assert(sizeof(ActorRecord) == 32);
    static_assert(sizeof(LogicAux) == 8);
    static_assert(sizeof(PathCorner) == 32);

    /// Light that changes. The world's light is in its vertices' colours,
    /// in the geometry stream; where some of it comes from a light a switch
    /// turns on and off, or one that flickers (the game's light "styles":
    /// 1 to 12 are its patterns, 32 and up are switched), the colour word of
    /// each vertex it reaches has records here: first one with `style`
    /// kPatchBase and the colour with none of that light, then one for each
    /// style reaching it with what that style adds at its full. The console
    /// works the word out again whenever a style's strength changes
    /// (HlLightStyle.hpp).
    struct LightPatch
    {
        std::uint32_t word;   ///< into GxStream: a colour command's parameter
        std::uint16_t colour; ///< five bits each of red, green, blue
        std::uint8_t style;   ///< kPatchBase, or the style (under kLightStyles)
        std::uint8_t pad;
    };
    static_assert(sizeof(LightPatch) == 8);
    inline constexpr std::uint8_t kPatchBase = 0xFF;
    inline constexpr int kLightStyles = 64;

    /// Something the map writes over the picture: a chapter's name, a name
    /// of the introduction, a lesson of the hazard course (the game's
    /// titles.txt says what and how; an env_message says when).
    struct MessageRecord
    {
        std::uint32_t text;     ///< into Strings: its lines, '\n' between them
        /// Where: 0..256 of the room left over across and down the screen;
        /// -1 in the middle.
        std::int16_t x, y;
        std::uint8_t effect;    ///< kMessage*: how it comes and goes
        std::uint8_t flags;     ///< kMessageLogo, kMessageAtStart
        std::uint16_t colour;   ///< five bits each of red, green, blue
        std::uint16_t colour2;  ///< kMessageScan: what a letter is while it is new
        std::uint16_t fadeInMs; ///< (kMessageScan: for each letter)
        std::uint16_t fadeOutMs;
        std::uint16_t holdMs;
        std::uint16_t fxMs;     ///< kMessageScan: how long a letter stays new
        std::uint16_t pad;
    };
    static_assert(sizeof(MessageRecord) == 24);
    inline constexpr std::uint8_t kMessageFade = 0;
    inline constexpr std::uint8_t kMessageFlicker = 1; ///< (shown as a fade)
    inline constexpr std::uint8_t kMessageScan = 2;    ///< written out letter by letter
    /// Not text: the game's own title, as a picture (ui/title.hic).
    inline constexpr std::uint8_t kMessageLogo = 1;
    /// Shown by itself when the map is come into (the chapter's name).
    inline constexpr std::uint8_t kMessageAtStart = 2;
    /// The title of the chapter this map is part of (every map has one such
    /// message, shown or not): what a save made in the map is listed under.
    inline constexpr std::uint8_t kMessageChapter = 4;
    /// A lesson (the Hazard Course's: titles.txt's HZ...): written in the
    /// game's console letters, as every lesson is, with the game's lines.
    inline constexpr std::uint8_t kMessageLesson = 8;
    /// One of Capture the Flag's lines, said in the middle of the screen to
    /// whom it concerns (HlNetGame.hpp): the game's own, from its titles.txt,
    /// kCtfLineCount of them, in kCtfLine* order, on a map with flags.
    inline constexpr std::uint8_t kMessageCtf = 16;
    inline constexpr int kCtfLineGot = 0;        ///< to who took the other flag, theirs at home
    inline constexpr int kCtfLineMissing = 1;    ///< ... theirs not at home
    inline constexpr int kCtfLineTeamGot = 2;    ///< to their team
    inline constexpr int kCtfLineLost = 3;       ///< to the team whose flag it is
    inline constexpr int kCtfLineCaptured = 4;   ///< to who brought it home
    inline constexpr int kCtfLineTeamCaptured = 5; ///< to their team
    inline constexpr int kCtfLineOursCaptured = 6; ///< to the team whose flag it was
    inline constexpr int kCtfLineOursBack = 7;   ///< a player brought it back: to its team
    inline constexpr int kCtfLineTheirsBack = 8; ///< ... to the other
    inline constexpr int kCtfLineCount = 9;

    /// The size of one record of a section, which is how both the writer and
    /// the reader know that `size == count * recordSize`.
    constexpr std::uint32_t sectionRecordSize(Section section)
    {
        switch (section)
        {
        case Section::Planes:     return sizeof(Plane);
        case Section::PlaneTypes: return 1;
        case Section::Nodes:      return sizeof(Node);
        case Section::Leaves:     return sizeof(Leaf);
        case Section::Marks:      return 2;
        case Section::Vis:        return 1;
        case Section::Surfaces:   return sizeof(Surface);
        case Section::GxStream:   return 4;
        case Section::Models:     return sizeof(Model);
        case Section::ClipNodes:  return sizeof(ClipNode);
        case Section::Textures:   return sizeof(TextureRef);
        case Section::Entities:   return sizeof(EntityRecord);
        case Section::EntityText: return 1;
        case Section::LightPatch: return sizeof(LightPatch);
        case Section::Brushes:    return sizeof(Brush);
        case Section::BrushLeaves: return 2;
        case Section::Logic:      return sizeof(LogicRecord);
        case Section::LogicAux:   return sizeof(LogicAux);
        case Section::PathCorners: return sizeof(PathCorner);
        case Section::NameHashes: return 4;
        case Section::Landmarks:  return sizeof(Landmark);
        case Section::Strings:    return 1;
        case Section::ModelRefs:  return sizeof(ModelRef);
        case Section::Actors:     return sizeof(ActorRecord);
        case Section::PathNodes:  return sizeof(PathNode);
        case Section::PathNext:   return sizeof(PathLink);
        case Section::Sounds:     return sizeof(SoundRef);
        case Section::LogicSounds: return sizeof(LogicSound);
        case Section::Sentences:  return sizeof(SentenceRecord);
        case Section::SentenceWords: return sizeof(SentenceWord);
        case Section::Rooms:      return sizeof(RoomRecord);
        case Section::Sprites:    return sizeof(SpriteRef);
        case Section::Speech:     return 2;
        case Section::Messages:   return sizeof(MessageRecord);
        case Section::ModelSounds: return sizeof(ModelSound);
        case Section::NodeMarks:  return 2;
        case Section::NodeSpans:  return sizeof(NodeSpan);
        case Section::CommonSounds: return sizeof(CommonSoundRef);
        default:                  return 0;
        }
    }

    inline constexpr std::uint32_t kLevelDataStart =
        sizeof(LevelHeader) + kSectionCount * sizeof(SectionDir);

    // ---- On the card -------------------------------------------------------
    //
    // A map is one archive, maps/<map>.npac (Nitro Engine Advanced's NPAC,
    // mounted as a drive), holding everything the map loads in the order it
    // loads it: the level, then tex/, spr/, mdl/ and snd/. The level itself is
    // in pieces, "level.0", "level.1"...: the first is the header and the
    // section directory, which is all that has to be read to know what a map
    // is; the rest follow in pieces of kLevelPieceBytes, each compressed on
    // its own. A compressed member is inflated whole as it is opened, and a
    // DS has not the memory to do that to a whole level beside the level.
    inline constexpr std::uint32_t kLevelPieceBytes = 256 * 1024;

    /// How many pieces a level of `fileSize` bytes is in, the first included.
    constexpr std::uint32_t levelPieces(std::uint32_t fileSize)
    {
        return fileSize <= kLevelDataStart
                   ? 1
                   : 1 + (fileSize - kLevelDataStart + kLevelPieceBytes - 1) / kLevelPieceBytes;
    }
    /// Where piece `piece` begins in the level, and how long it is.
    constexpr std::uint32_t levelPieceStart(std::uint32_t piece)
    {
        return piece == 0 ? 0 : kLevelDataStart + (piece - 1) * kLevelPieceBytes;
    }
    constexpr std::uint32_t levelPieceBytes(std::uint32_t fileSize, std::uint32_t piece)
    {
        const std::uint32_t start = levelPieceStart(piece);
        const std::uint32_t end = piece == 0 ? kLevelDataStart : start + kLevelPieceBytes;
        return start >= fileSize ? 0 : (end < fileSize ? end : fileSize) - start;
    }

    /// CRC-32 (the zlib polynomial), a byte at a time through a table. The
    /// table is a kilobyte of the DS's memory; going bit by bit instead made
    /// the check of a level a large part of loading it.
    inline constexpr std::array<std::uint32_t, 256> kCrcTable = []
    {
        std::array<std::uint32_t, 256> table{};
        for (std::uint32_t i = 0; i < 256; ++i)
        {
            std::uint32_t crc = i;
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
            table[i] = crc;
        }
        return table;
    }();

    /// A CRC taken a piece at a time: start with kCrcStart, add each piece
    /// with crc32Update, and the CRC is crc32Finish of what that leaves --
    /// the same as crc32 of all of it at once.
    inline constexpr std::uint32_t kCrcStart = 0xFFFFFFFFu;
    constexpr std::uint32_t crc32Update(std::uint32_t crc, const std::uint8_t *data, std::size_t size)
    {
        for (std::size_t i = 0; i < size; ++i)
            crc = (crc >> 8) ^ kCrcTable[(crc ^ data[i]) & 0xFF];
        return crc;
    }
    constexpr std::uint32_t crc32Finish(std::uint32_t crc) { return ~crc; }

    constexpr std::uint32_t crc32(const std::uint8_t *data, std::uint32_t size)
    {
        return crc32Finish(crc32Update(kCrcStart, data, size));
    }
} // namespace hldata
