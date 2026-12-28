#pragma once

// A cooked model: mdl/<name>.hmd, made by the converter from one of the game's
// studio models, and its skin, mdl/<name>.htx.
//
// WHAT IS IN IT
//
//   Bones      the skeleton: each bone's parent.
//   Batches    the skin, as ready-made geometry-engine command streams (the
//              same idea as a level's surfaces). A batch is one sub-model of
//              one body part -- a head, a holster -- cut so that it uses at
//              most kModelBatchBones bones, and it lists them: the DS puts
//              each bone's matrix in a slot of the hardware's matrix stack,
//              and the stream says "use slot N" before the vertices that
//              belong to that bone. Every vertex of these models belongs to
//              exactly one bone, which is what makes this possible.
//   Clips      animations: for each bone a track of keys (a rotation and a
//              place relative to its parent), at a step chosen per bone by
//              how fast it moves. A map's models carry only the clips that
//              map uses.
//   Events     moments of a clip that fire a target by name.
//
// UNITS. A vertex is in its bone's space, 16-bit, 1/kModelVertexScale of a
// unit (or coarser for a model too big for that: `vertexShift`). The DS
// builds, for each bone, the matrix that takes such a vertex straight to view
// space, on the CPU and in 64-bit, so nothing is lost on the way.
//
// Like a level, the file is checked in full when it is opened
// (ModelView::open) so that drawing and animating need no bounds checks.

#include <string>
#include <cstdint>
#include <cstring>

#include "HlLevel.hpp"
#include "HlFullGuest.hpp"

namespace hldata
{
    inline constexpr char kModelMagic[4] = {'H', 'L', 'M', 'D'};
    /// 8: a talking model's mouth (its controller 4, kControlMouth) is kept.
    /// A model of 7 is read as well: it has none, and its mouth stays shut.
    /// 9: a first-person model may say how many of its polygons each clip
    /// can show at once (kModelScreenCounts); one of 7 or 8 says nothing.
    /// 10: a model's skin may be the half of a finer one (kModelSkinHalved).
    /// 11: a model may have chrome (kModelChrome).
    /// 12: a model's skin may be laid out for its map (kModelSkinSet).
    inline constexpr std::uint16_t kModelVersion = 12;
    inline constexpr std::uint16_t kModelMinVersion = 7;
    /// A model comes at up to this many levels of detail: 0 the finest the
    /// file has, each after it of fewer triangles. A level's error is how
    /// far it is from the model as the game has it, in sixteenths of a
    /// unit (the distance all but three in a hundred of the model's own
    /// vertices are within); kModelNoLevel where the file has no such level.
    inline constexpr int kModelLevels = 4;
    inline constexpr std::uint8_t kModelNoLevel = 0xFF;

    /// Bones a batch may use: the matrix stack has 31 slots, and the world's
    /// own drawing needs the bottom one.
    inline constexpr int kModelBatchBones = 30;
    inline constexpr int kModelMaxBones = 96;

    /// The file a model's skin is in, under mdl/: by the model's name and the
    /// skin's size, since a model may be cooked with a smaller skin for a map
    /// that is short of video memory.
    /// `half`: the half of a skin in two sizes (kModelSkinHalved), which has
    /// a name of its own -- another map may have the same model with a
    /// whole skin of that size, laid out otherwise.
    /// `tag`: a skin laid out for the heads and skins of the map's own
    /// (ModelSkinSet::tag), after a dash; 0 for one laid out for them all.
    inline std::string modelSkinFile(const char *name, int width, int height, bool half = false,
                                     std::uint32_t tag = 0)
    {
        // (What follows the size made apart, and added once.)
        char tail[16];
        int at = 0;
        if (half)
            tail[at++] = 'h';
        if (tag != 0)
        {
            tail[at++] = '-';
            for (int shift = 28; shift >= 0; shift -= 4)
                tail[at++] = "0123456789abcdef"[(tag >> shift) & 15];
        }
        for (const char c : {'.', 'h', 't', 'x', '\0'})
            tail[at++] = c;
        return std::string(name) + "." + std::to_string(width) + "x" + std::to_string(height) + tail;
    }
    /// The finer of a halved skin's two (kModelSkinHalved), beside the other.
    inline std::string modelSkinFull(const char *name, int width, int height, std::uint32_t tag = 0)
    {
        return modelSkinFile(name, width * 2, height * 2, false, tag);
    }
    /// A model's spare heads (ModelSkinSet): every head it has, in a skin of
    /// their own, the same for every map.
    inline std::string modelSpareSkinFile(const char *name, int width, int height)
    {
        return std::string(name) + ".heads." + std::to_string(width) + "x" + std::to_string(height) + ".htx";
    }
    /// What a model's skin's palette takes at most: 512 colours (the
    /// converter's kModelSkinColours), two bytes each.
    inline constexpr std::uint32_t kModelSkinPaletteBytes = 512 * 2;
    /// Vertex units to the Half-Life unit, before `vertexShift`.
    inline constexpr int kModelVertexShift = 7; // 128
    /// Key rotations are quaternions in Q14; key places are units in Q6, or
    /// coarser by a track's posCoarse, up to this many bits: a place is 16
    /// bits, which in Q6 is no further than 512 units.
    inline constexpr int kModelQuatShift = 14;
    inline constexpr int kModelPosShift = 6;
    inline constexpr int kModelPosCoarsest = 6;

    struct ModelHeader
    {
        char magic[4];
        std::uint16_t version;
        std::uint16_t boneCount;
        std::uint32_t fileSize;
        std::uint32_t crc32; ///< of every byte after this header
        std::uint16_t batchCount;
        std::uint16_t clipCount;
        std::uint16_t eventCount;
        std::uint16_t bodyPartCount;
        std::uint32_t gxWordCount;
        std::uint32_t trackCount;
        std::uint32_t keyCount;
        std::uint16_t atlasWidth; ///< of its skin, mdl/<name>.htx; 0 = no skin
        std::uint16_t atlasHeight;
        /// How much coarser than 1/128 unit its vertices are: 0 for nearly
        /// everything, more for a model too large to fit 16 bits otherwise.
        std::uint8_t vertexShift;
        std::uint8_t controllerCount;
        std::uint8_t hitboxCount;
        std::uint8_t attachmentCount;
        std::int16_t mins[3]; ///< its box at rest, whole units, model space
        std::int16_t maxs[3];
        std::uint16_t radius; ///< of a ball round its origin that holds it in any pose
        std::uint16_t polygons; ///< the most any choice of body draws (at level 0)
        std::uint8_t levelError[kModelLevels];
        /// A person's bones, by what the game calls them (-1: it has none):
        /// the right hand, what they hold is drawn at; the spine, from which
        /// up they take the pose of holding it.
        std::int8_t handBone;
        std::int8_t spineBone;
        std::uint16_t flags; ///< kModel* (0 in models cooked before there were any)
    };

    /// The model's animation keys are not in the file but beside it, in
    /// mdl/<name>.hmk (kModelKeysFile): `keyCount` of them, as they would
    /// have been. A DS too short of memory for a map's models whole reads a
    /// clip's keys from there as it is played (source/data/KeyCache.hpp).
    /// The file is otherwise the same, and its checksum is of what it holds.
    inline constexpr std::uint16_t kModelKeysApart = 1;
    /// A first-person model (v_*) has what is never on the screen left out
    /// (the converter's ViewModelTrim), and says, in one more section after
    /// the rest -- two 32-bit words for each clip -- the most polygons of it
    /// the hardware can keep at once while the clip plays, at any of its
    /// levels; and in the second, on the clip's last frame alone, where one
    /// that does not loop stays once it is done (the crowbar's draw: the
    /// game gives it no idle). Each in the low half at the usual view
    /// (kViewFovNarrow or less, on 4:3), in the high half at the widest.
    /// What the pass's budget counts for it (ModelDraw::plan), and what a
    /// profiling build holds the hardware's count to (perf.txt).
    inline constexpr std::uint16_t kModelScreenCounts = 2;
    /// Its skin comes in two sizes: atlasWidth x atlasHeight, in video memory
    /// while the map is, and one twice as wide and high (modelSkinFull),
    /// read in while the model is seen close (TextureStream). Its texture
    /// coordinates are for the finer: drawn with the other, they go through
    /// the texture matrix at a half. Both have the same layout, the finer
    /// the coarser's texels each made four.
    inline constexpr std::uint16_t kModelSkinHalved = 4;
    /// Some of its batches are chrome (kModelBatchChrome): one more section
    /// after the rest says how each is drawn (ModelChrome).
    inline constexpr std::uint16_t kModelChrome = 8;
    /// Its skin is laid out for what the map's own wear: the heads the map
    /// gave them and the skins they start in, each texture as many texels
    /// to a unit of the model as the next (a head's twice). One more section
    /// after the rest (after chrome's) says which (ModelSkinSet): the skin's
    /// file has the set's tag in its name.
    inline constexpr std::uint16_t kModelSkinSet = 16;

    /// What kModelSkinSet says: then, a word for each body part, a bit for
    /// each of its sub-models the map's skin has not (a head no one here
    /// was given). Those are drawn from the spare heads' skin
    /// (modelSpareSkinFile), where the map has it (spareWidth not 0): one
    /// who came from next door with such a head. Where it has not, they have
    /// no batches, and another of the part's choices is drawn in their place
    /// -- what is drawn alone: the body is as it was.
    struct ModelSkinSet
    {
        std::uint32_t tag;
        std::uint16_t spareWidth;
        std::uint16_t spareHeight;
    };
    inline constexpr char kModelKeysFile[] = ".hmk";

    /// One body part: how an entity's "body" number picks a sub-model of it,
    /// (body / base) % count.
    struct ModelBodyPart
    {
        std::uint16_t base;
        std::uint16_t count;
    };

    struct ModelBatch
    {
        std::uint32_t gxOfs; ///< first word in the stream
        std::uint16_t gxWords;
        std::uint16_t polygons;
        std::uint16_t vertices;
        std::uint8_t bodyPart;
        std::uint8_t subModel;
        std::uint8_t boneCount;
        /// Which of the model's skins it is for: 0 for every one of them
        /// (nearly always), n for the n-th alone (1 is the usual skin).
        /// Where a second skin puts another picture on some part of the
        /// model, that part is here once for each.
        std::uint8_t skin;
        std::uint8_t level; ///< which level of detail it is of
        std::uint8_t flags; ///< kModelBatch* (0 in a model cooked before there were any)
        /// The bones it uses. The stream's "use slot N" is N-th of these.
        std::uint8_t bones[kModelBatchBones];
        /// A chrome batch's (kModelBatchChrome): where its ModelChrome is,
        /// in words of the chrome section. 0 in any other.
        std::uint16_t chrome;
    };

    /// The batch is drawn with its back faces left out, as the game draws
    /// every model: its triangles each have a twin on the same corners
    /// facing the other way (a sheet of paper, a page, a leaf, a wing).
    /// Drawn both ways, as the rest of a model is, the two would fight for
    /// the same depth.
    inline constexpr std::uint8_t kModelBatchFrontOnly = 1;
    /// The batch is chrome, as the game draws it: a picture of what is
    /// round the model, which slides over it as the bone turns against the
    /// eye. Its stream has one texture coordinate, the picture's middle,
    /// before its runs: the hardware makes the rest from each NORMAL,
    /// through a texture matrix made for each bone (HlChrome.hpp). (Drawn
    /// as any other batch, the picture's middle colour is all of it.) Its
    /// ModelChrome says where in the skin the picture is and where in the
    /// stream each bone's run of vertices starts.
    inline constexpr std::uint8_t kModelBatchChrome = 2;
    /// The rest of the flags: the size of the game's skin most of the
    /// batch's triangles were on, before it went in the atlas, its width
    /// at bit 2 and its height at bit 5, each three bits, n for 2^(4+n)
    /// texels (the nearest), 0 in a model cooked before. A glow shell
    /// (Opposing Force's) spreads its picture by it: the game makes a
    /// shell's coordinates as chrome's, then takes them in the mesh's own
    /// skin, so on a wide skin a little of the picture covers the body.
    inline constexpr int kModelBatchSkinWidth = 2;
    inline constexpr int kModelBatchSkinHeight = 5;

    /// The nearest power of two to `texels`, as kModelBatchSkinWidth says
    /// it: n for 2^(4+n), 1 to 7.
    constexpr int modelSkinSizeClass(int texels)
    {
        // (The nearest: 2^(k-1/2) <= texels < 2^(k+1/2), squared.)
        const std::int64_t square = static_cast<std::int64_t>(texels) * texels;
        int k = 5;
        while (k < 11 && square >= (std::int64_t{1} << (2 * k + 1)))
            ++k;
        return k - 4;
    }
    static_assert(modelSkinSizeClass(16) == 1 && modelSkinSizeClass(100) == 3 && modelSkinSizeClass(188) == 4 &&
                  modelSkinSizeClass(256) == 4 && modelSkinSizeClass(512) == 5 && modelSkinSizeClass(4096) == 7);

    /// How a chrome batch is drawn: its picture's middle in the skin and
    /// half its size, in 16ths of a texel (of the finer skin, where it comes
    /// in two sizes), and its runs, each a ModelChromeRun.
    struct ModelChrome
    {
        std::int16_t middleS, middleT;
        std::uint16_t halfS, halfT;
        std::uint16_t runCount;
        /// kChromeOnItsSide: the picture lies on its side in the skin (its
        /// across goes down the skin), as AtlasRect::rotated.
        std::uint16_t flags;
    };
    inline constexpr std::uint16_t kChromeOnItsSide = 1;
    /// A run of the batch's stream under one bone: from `word` (of the
    /// batch's own) to the next run's, or the end. Each starts a command
    /// word, so a texture matrix can be loaded before it.
    struct ModelChromeRun
    {
        std::uint16_t word;
        std::uint16_t slot; ///< which of the batch's bones (its "use slot N")
    };

    inline constexpr std::uint16_t kClipLoops = 1;
    /// The clip has the game's "dead" event (1000): whoever plays it to its
    /// end in a script is a body, held on its last frame where it lies.
    inline constexpr std::uint16_t kClipDies = 2;
    /// What the clip is for (the game's activity: idle, run, a melee
    /// attack...) in bits 8..15, and how often it is the one chosen among
    /// those for it (its weight) in bits 2..7. 0: a model cooked before
    /// these were kept, or a clip that is for nothing in particular.
    inline constexpr int kClipActivityShift = 8;
    inline constexpr int kClipWeightShift = 2;

    struct ModelClip
    {
        std::uint32_t name;       ///< nameHash of the sequence's label
        std::uint16_t frameCount; ///< frames of the original; the clip runs 0..frameCount-1
        std::uint16_t fps;        ///< frames a second, Q8
        std::uint16_t flags;      ///< kClip*
        std::uint16_t firstEvent;
        std::uint16_t eventCount;
        /// Where the root is, up from the model's origin, on the clip's last
        /// frame (whole units): with endOffset, where a scripted actor is
        /// when its clip is done. (0 in models converted before it was kept:
        /// read as before.)
        std::int16_t endUp;
        std::uint32_t firstTrack; ///< boneCount tracks from here, a bone each (of each blend)
        /// How far one run of the clip carries the model along its own
        /// forward, left and up (Q12 units): a walk's stride. The animation
        /// itself stays where it is.
        fx travel[3];
        /// Where the root is on the clip's last frame, forward and left of
        /// the model's own origin (Q12 units): where the game puts a scripted
        /// actor when its clip is done (GoldSrc's CineCleanup). (Models
        /// converted before held how far it went from the first frame: near
        /// enough the same.)
        fx endOffset[2];
        /// Two for a clip that blends between two poses by the aim's pitch
        /// (a guard's or a soldier's shooting): the second's tracks follow
        /// the first's. One for every other. `blendLow` and `blendHigh` are
        /// the pitch of each, in degrees (the game's SetBlending).
        std::uint8_t blends;
        std::uint8_t pad;
        std::int8_t blendLow;
        std::int8_t blendHigh;
    };
    inline std::uint8_t clipActivity(const ModelClip &clip)
    {
        return static_cast<std::uint8_t>(clip.flags >> kClipActivityShift);
    }
    inline int clipWeight(const ModelClip &clip)
    {
        return (clip.flags >> kClipWeightShift) & 63;
    }

    /// One bone's part of a clip: its turning and its place, each as keys at
    /// frames 0, step, 2 * step, ... and a last one at the clip's last frame.
    /// One key: it does not change. (Nearly every bone only turns: its place
    /// against its parent is one key for the whole clip.)
    struct ModelTrack
    {
        std::uint32_t firstRot; ///< into Keys
        std::uint32_t firstPos;
        std::uint16_t rotCount;
        std::uint16_t rotStep;
        std::uint16_t posCount;
        std::uint8_t posStep;
        /// How many bits coarser than Q6 its places are: 0 for nearly every
        /// track, more for one that goes further than 512 units (a body
        /// thrown down ba_canal2's shaft falls 1,725).
        std::uint8_t posCoarse;
    };

    /// Three numbers: a place in Q6 units (coarser by its track's
    /// posCoarse), or the x y z of a unit quaternion in Q14 whose w is not
    /// negative (and so need not be stored).
    struct ModelKey
    {
        std::int16_t v[3];
    };

    /// Something that happens as a clip passes a frame of it.
    struct ModelEvent
    {
        std::uint16_t frame;
        std::uint16_t kind;   ///< kEvent*
        /// kEventFire: nameHash of a name to fire. The other two: nameHash
        /// of a sound's name as the game has it ("common/npc_step1.wav"),
        /// which the level says how to find (Section::ModelSounds).
        std::uint32_t target;
    };
    inline constexpr std::uint16_t kEventFire = 0;  ///< the game's 1003: only in a scripted scene
    inline constexpr std::uint16_t kEventSound = 1; ///< 1004, 5004: a sound from where the actor is
    inline constexpr std::uint16_t kEventVoice = 2; ///< 1008: ... from its mouth
    /// One for the monster's own code (its HandleAnimEvent, HlAi.hpp): the
    /// game's event number (below 1000) is in `target` -- a claw landing, a
    /// zap let go. A model cooked before has none.
    inline constexpr std::uint16_t kEventMonster = 3;
    /// The game's 1001 (`target` 0: the scene playing may no longer be
    /// interrupted) and 1002 (1: it may again). A model cooked before has
    /// none: a build before skips it (no sound has its "name").
    inline constexpr std::uint16_t kEventInterrupt = 4;
    /// The game's 2001 (`target` 0: a light body) and 2002 (1: a heavy one)
    /// hitting the floor: bodydrop3 or 4, the heavy one lower. A build
    /// before skips it (no sound has its "name").
    inline constexpr std::uint16_t kEventBodyDrop = 5;
    /// Opposing Force's 1011 and 1013 (a sound from where the actor is) and
    /// 1012 (... from its mouth): heard further than the three above (the
    /// game's ATTN_NORM, not ATTN_IDLE) -- a gonome's steps and swings, the
    /// gene worm's cries. A build before plays them as a 1004's.
    inline constexpr std::uint16_t kEventSoundFar = 6;
    inline constexpr std::uint16_t kEventVoiceFar = 7;

    /// The most texels a weapon's skin has that is loaded when it is taken
    /// up (HlLevel.hpp's kModelRefLazy): one size, whichever map it is
    /// loaded in, so that every map's slots for weapons' skins fit it.
    inline constexpr int kLazySkinTexels = 128 * 128;

    /// A bone controller: something about a bone that the game sets, on top
    /// of what the clip being played has -- which way a turret's gun points,
    /// how far a barnacle's tongue is let out. `index` is the number the game
    /// sets it by (0..3).
    ///
    /// A turn is about an axis: of the bone's parent (`kControlTurn`, made
    /// after the clip's own turning) or of the bone itself (`kControlTwist`,
    /// made before it). The game adds to one of the bone's three angles; the
    /// cooker works out which axis that comes to, for each clip (a clip may
    /// hold the bone by quite different angles from another: ModelControlAxis,
    /// one for each clip and controller, clip by clip). A slide is along an
    /// axis of the parent.
    struct ModelController
    {
        std::uint8_t bone;
        std::uint8_t kind;  ///< kControl*
        std::uint8_t index;
        std::uint8_t flags; ///< kControlLoops
        /// The ends of its travel: for a turn, 65536 to the whole circle; for
        /// a slide, units in Q12. What it is set to is kept between them (a
        /// turn that goes all the way round is wrapped, not stopped).
        std::int32_t start;
        std::int32_t end;
    };
    struct ModelControlAxis
    {
        std::int16_t v[3]; ///< Q14, unit
        std::int16_t pad;
    };
    inline constexpr std::uint8_t kControlSlide = 0;
    inline constexpr std::uint8_t kControlTurn = 1;
    inline constexpr std::uint8_t kControlTwist = 2;
    inline constexpr std::uint8_t kControlLoops = 1;
    inline constexpr int kModelControls = 5; ///< how many the game sets by number
    /// The game's controller 4: the mouth, set not to an angle but to how far
    /// open it is, 0 shut .. 64 as far as it goes (the game's mouthopen / 64,
    /// between the controller's start and end: poseModel).
    inline constexpr int kControlMouth = 4;

    /// A box round part of a bone, in the bone's own space, that a shot is
    /// tried against; `group` is the part of the body it stands for.
    struct ModelHitbox
    {
        std::uint8_t bone;
        std::uint8_t group; ///< kHit*
        std::int16_t mins[3]; ///< sixteenths of a unit
        std::int16_t maxs[3];
        std::int16_t pad;
    };
    inline constexpr std::uint8_t kHitBody = 0;
    inline constexpr std::uint8_t kHitHead = 1;
    inline constexpr std::uint8_t kHitArmour = 10; ///< a turret's plating
    inline constexpr int kHitboxShift = 4;

    /// A place on a bone that something is fixed to or comes out of (a
    /// muzzle, a turret's eye): by number, as the game knows them.
    struct ModelAttachment
    {
        std::uint8_t bone;
        std::uint8_t pad;
        std::int16_t at[3]; ///< in the bone's space, sixteenths of a unit
    };
    static_assert(sizeof(ModelAttachment) == 8);
    static_assert(sizeof(ModelController) == 12);
    static_assert(sizeof(ModelControlAxis) == 8);
    static_assert(sizeof(ModelHitbox) == 16);
    static_assert(sizeof(ModelHeader) == 68);
    static_assert(sizeof(ModelSkinSet) == 8);
    static_assert(sizeof(ModelBatch) == 48);
    static_assert(sizeof(ModelClip) == 44);
    static_assert(sizeof(ModelTrack) == 16);
    static_assert(sizeof(ModelKey) == 6);
    static_assert(sizeof(ModelEvent) == 8);

    // The geometry-engine commands a model's stream is made of.
    inline constexpr std::uint8_t kGxMtxRestore = 0x14;
    inline constexpr std::uint8_t kGxNormal = 0x21;
    inline constexpr std::uint8_t kGxTexCoord = 0x22;
    inline constexpr std::uint8_t kGxVtx16 = 0x23;
    inline constexpr std::uint8_t kGxVtx10 = 0x24;
    inline constexpr std::uint8_t kGxBegin = 0x40;
    /// The first matrix-stack slot bones go in: slot 0 is the world's.
    inline constexpr int kModelFirstSlot = 1;

    /// A model file, opened: pointers into the block it was read into.
    struct ModelView
    {
        const ModelHeader *header = nullptr;
        const std::int16_t *parents = nullptr; ///< per bone; -1 for a root
        const ModelBodyPart *bodyParts = nullptr;
        const ModelBatch *batches = nullptr;
        const std::uint32_t *gx = nullptr;
        const ModelClip *clips = nullptr;
        const ModelTrack *tracks = nullptr;
        const ModelKey *keys = nullptr;
        const ModelEvent *events = nullptr;
        const ModelController *controllers = nullptr;
        const ModelControlAxis *controlAxes = nullptr; ///< [clip * controllerCount + controller]
        const ModelHitbox *hitboxes = nullptr;
        const ModelAttachment *attachments = nullptr;
        const std::uint32_t *screenCounts = nullptr; ///< two per clip (kModelScreenCounts); none: not said
        /// The chrome section (kModelChrome): ModelChrome records, each
        /// followed by its runs. Null in a model with none.
        const std::uint32_t *chrome = nullptr;
        /// The skin's set (kModelSkinSet), and a word per body part: the
        /// sub-models the skin has not. Null in a model laid out for all.
        const ModelSkinSet *skinSet = nullptr;
        const std::uint32_t *skinLacks = nullptr;

        /// The tag in its skin's file name (modelSkinFile): 0, laid out for all.
        std::uint32_t skinTag() const { return skinSet != nullptr ? skinSet->tag : 0; }
        /// Whether its batches of sub-model `sub` of body part `part` are
        /// drawn from the spare heads' skin (or are not there at all).
        bool fromSpare(int part, int sub) const
        {
            return skinLacks != nullptr && sub < 32 && ((skinLacks[part] >> sub) & 1u) != 0;
        }
        /// The "body" number drawn for `body` with no spare heads' skin:
        /// each part's choice the skin lacks put back to the first it has.
        /// Only what is drawn: the body itself is never changed. (Parts'
        /// bases as the game makes them, each the product of the counts
        /// before: a choice moved by its base moves that part alone.)
        [[gnu::noinline]] int bodyWithoutSpare(int body) const
        {
            if (skinLacks == nullptr)
                return body;
            for (int p = 0; p < header->bodyPartCount; ++p)
            {
                const std::uint32_t lacks = skinLacks[p];
                if (lacks == 0)
                    continue;
                const int choice = bodyChoice(bodyParts[p], body);
                if (choice >= 32 || ((lacks >> choice) & 1u) == 0)
                    continue;
                // (open: each part keeps one choice at least.)
                const int kept = __builtin_ctz(~lacks);
                body = (body < 0 ? 0 : body) + (kept - choice) * static_cast<int>(bodyParts[p].base);
            }
            return body;
        }

        /// A chrome batch's record, its runs after it. (Checked by open.)
        const ModelChrome &chromeOf(const ModelBatch &batch) const
        {
            return *reinterpret_cast<const ModelChrome *>(chrome + batch.chrome);
        }
        static const ModelChromeRun *chromeRuns(const ModelChrome &record)
        {
            return reinterpret_cast<const ModelChromeRun *>(&record + 1);
        }

        /// What of the model clip `clip` can show at once, at the usual view
        /// or the widest -- on its last frame alone, `ended`; 0 when the
        /// model does not say.
        int screenPolygons(int clip, bool wide, bool ended = false) const
        {
            if (screenCounts == nullptr || clip < 0 || clip >= header->clipCount)
                return 0;
            const std::uint32_t counts = screenCounts[clip * 2 + (ended ? 1 : 0)];
            return static_cast<int>(wide ? counts >> 16 : counts & 0xFFFF);
        }

        /// False for anything that is not a whole, consistent model of this
        /// version.
        /// A chrome batch's record and runs are in the section (`words`
        /// long), its runs going on up its stream, each under one of its
        /// bones.
        HL_FULL_INLINE static bool chromeFits(const ModelBatch &batch, const std::uint32_t *section, std::uint32_t words)
        {
            constexpr std::uint32_t head = sizeof(ModelChrome) / 4;
            if (section == nullptr || std::uint64_t{batch.chrome} + head > words)
                return false;
            const auto &record = *reinterpret_cast<const ModelChrome *>(section + batch.chrome);
            if (record.runCount == 0 || std::uint64_t{batch.chrome} + head + record.runCount > words)
                return false;
            const auto *runs = reinterpret_cast<const ModelChromeRun *>(&record + 1);
            for (int r = 0; r < record.runCount; ++r)
            {
                if (runs[r].slot >= batch.boneCount || runs[r].word >= batch.gxWords ||
                    (r > 0 && runs[r].word <= runs[r - 1].word))
                    return false;
            }
            return true;
        }

        bool open(const std::uint8_t *data, std::uint32_t size)
        {
            *this = ModelView();
            if (size < sizeof(ModelHeader) || (reinterpret_cast<std::uintptr_t>(data) & 3) != 0)
                return false;
            const auto *h = reinterpret_cast<const ModelHeader *>(data);
            if (std::memcmp(h->magic, kModelMagic, 4) != 0 || h->version > kModelVersion ||
                h->version < kModelMinVersion ||
                h->fileSize != size || h->boneCount == 0 || h->boneCount > kModelMaxBones ||
                crc32(data + sizeof(ModelHeader), size - sizeof(ModelHeader)) != h->crc32)
                return false;
            // The sections follow the header in this order, each padded to
            // four bytes.
            std::uint64_t at = sizeof(ModelHeader);
            auto take = [&](std::uint64_t bytes) -> const std::uint8_t *
            {
                const std::uint8_t *p = data + at;
                at += (bytes + 3) & ~std::uint64_t(3);
                return p;
            };
            const auto *p = reinterpret_cast<const std::int16_t *>(take(h->boneCount * 2ull));
            const auto *bp = reinterpret_cast<const ModelBodyPart *>(
                take(h->bodyPartCount * sizeof(ModelBodyPart)));
            const auto *b = reinterpret_cast<const ModelBatch *>(take(h->batchCount * sizeof(ModelBatch)));
            const auto *g = reinterpret_cast<const std::uint32_t *>(take(h->gxWordCount * 4ull));
            const auto *c = reinterpret_cast<const ModelClip *>(take(h->clipCount * sizeof(ModelClip)));
            const auto *t = reinterpret_cast<const ModelTrack *>(take(h->trackCount * sizeof(ModelTrack)));
            // (Keys apart: none here, and no pointer to them -- poseModel
            // asks for a clip's.)
            const bool keysApart = (h->flags & kModelKeysApart) != 0;
            const auto *k = keysApart ? nullptr
                                      : reinterpret_cast<const ModelKey *>(take(h->keyCount * sizeof(ModelKey)));
            const auto *e = reinterpret_cast<const ModelEvent *>(take(h->eventCount * sizeof(ModelEvent)));
            const auto *cs = reinterpret_cast<const ModelController *>(
                take(h->controllerCount * sizeof(ModelController)));
            const auto *ca = reinterpret_cast<const ModelControlAxis *>(take(
                static_cast<std::uint64_t>(h->controllerCount) * h->clipCount * sizeof(ModelControlAxis)));
            const auto *hb = reinterpret_cast<const ModelHitbox *>(
                take(h->hitboxCount * sizeof(ModelHitbox)));
            const auto *att = reinterpret_cast<const ModelAttachment *>(
                take(h->attachmentCount * sizeof(ModelAttachment)));
            const auto *screen = (h->flags & kModelScreenCounts) != 0
                                     ? reinterpret_cast<const std::uint32_t *>(take(h->clipCount * 8ull))
                                     : nullptr;
            // (The chrome section: its length in words, then them.)
            std::uint32_t chromeWords = 0;
            const std::uint32_t *chromeAt = nullptr;
            if ((h->flags & kModelChrome) != 0)
            {
                if (at + 4 > size)
                    return false;
                chromeWords = *reinterpret_cast<const std::uint32_t *>(take(4));
                if (chromeWords > (size - at) / 4)
                    return false;
                chromeAt = reinterpret_cast<const std::uint32_t *>(take(chromeWords * 4ull));
            }
            // (The skin's set: its record, then a word for each body part.)
            const ModelSkinSet *set = nullptr;
            const std::uint32_t *lacks = nullptr;
            if ((h->flags & kModelSkinSet) != 0)
            {
                if (at + sizeof(ModelSkinSet) + h->bodyPartCount * 4ull > size)
                    return false;
                set = reinterpret_cast<const ModelSkinSet *>(take(sizeof(ModelSkinSet)));
                lacks = reinterpret_cast<const std::uint32_t *>(take(h->bodyPartCount * 4ull));
                if (set->tag == 0 || (set->spareWidth == 0) != (set->spareHeight == 0))
                    return false;
            }
            if (at != size ||
                (h->flags & ~(kModelKeysApart | kModelScreenCounts | kModelSkinHalved | kModelChrome | kModelSkinSet)) !=
                    0 ||
                ((h->flags & kModelSkinHalved) != 0 && h->atlasWidth == 0))
                return false;
            for (int i = 0; i < h->attachmentCount; ++i)
            {
                if (att[i].bone >= h->boneCount)
                    return false;
            }
            for (int i = 0; i < h->controllerCount; ++i)
            {
                if (cs[i].bone >= h->boneCount || cs[i].index >= kModelControls ||
                    cs[i].kind > kControlTwist)
                    return false;
            }
            for (int i = 0; i < h->hitboxCount; ++i)
            {
                if (hb[i].bone >= h->boneCount)
                    return false;
            }

            for (int i = 0; i < h->boneCount; ++i)
            {
                if (p[i] >= i || p[i] < -1) // parents first
                    return false;
            }
            for (int i = 0; i < h->bodyPartCount; ++i)
            {
                if (bp[i].base == 0 || bp[i].count == 0)
                    return false;
                // (One of a part's choices at least is in the skin: the one
                // drawn for those it has not.)
                // (Under all of them is that, and no bit past them.)
                if (lacks != nullptr && lacks[i] != 0 &&
                    (bp[i].count > 31 || lacks[i] >= (1u << bp[i].count) - 1))
                    return false;
            }
            for (int i = 0; i < h->batchCount; ++i)
            {
                if (static_cast<std::uint64_t>(b[i].gxOfs) + b[i].gxWords > h->gxWordCount ||
                    b[i].boneCount > kModelBatchBones || b[i].bodyPart >= h->bodyPartCount ||
                    b[i].subModel >= bp[b[i].bodyPart].count || b[i].level >= kModelLevels ||
                    h->levelError[b[i].level] == kModelNoLevel)
                    return false;
                for (int n = 0; n < b[i].boneCount; ++n)
                {
                    if (b[i].bones[n] >= h->boneCount)
                        return false;
                }
                // (A DS sent the game draws chrome as any other batch: its
                // section unread, fullGuest().)
                if ((b[i].flags & kModelBatchChrome) != 0 && fullGuest() && !chromeFits(b[i], chromeAt, chromeWords))
                    return false;
            }
            for (int i = 0; i < h->clipCount; ++i)
            {
                if (c[i].frameCount == 0 || c[i].fps == 0 || c[i].blends == 0 || c[i].blends > 2 ||
                    static_cast<std::uint64_t>(c[i].firstTrack) + std::uint64_t{h->boneCount} * c[i].blends >
                        h->trackCount ||
                    static_cast<std::uint32_t>(c[i].firstEvent) + c[i].eventCount > h->eventCount)
                    return false;
            }
            for (std::uint32_t i = 0; i < h->trackCount; ++i)
            {
                if (t[i].rotCount == 0 || t[i].rotStep == 0 || t[i].posCount == 0 ||
                    t[i].posStep == 0 || t[i].posCoarse > kModelPosCoarsest ||
                    static_cast<std::uint64_t>(t[i].firstRot) + t[i].rotCount > h->keyCount ||
                    static_cast<std::uint64_t>(t[i].firstPos) + t[i].posCount > h->keyCount)
                    return false;
            }
            header = h;
            parents = p;
            bodyParts = bp;
            batches = b;
            gx = g;
            clips = c;
            tracks = t;
            keys = k;
            events = e;
            controllers = cs;
            controlAxes = ca;
            hitboxes = hb;
            attachments = att;
            screenCounts = screen;
            chrome = fullGuest() ? chromeAt : nullptr;
            skinSet = set;
            skinLacks = lacks;
            return true;
        }

        /// The clip called `name` (a nameHash), or -1.
        int findClip(std::uint32_t name) const
        {
            for (int i = 0; i < header->clipCount; ++i)
            {
                if (clips[i].name == name)
                    return i;
            }
            return -1;
        }

        /// Which of a body part's choices this "body" number takes: body /
        /// base % count (0 for a body under 0). The divides only where they
        /// change the answer: most parts have one choice, most bodies are
        /// under the part's base or within its count of it. (One copy: it is
        /// called from many places. Not cloned either: a file's own clone
        /// would be another copy in ITCM.)
        [[gnu::noinline, gnu::noclone]] HL_HOT static int bodyChoice(const ModelBodyPart &part, int body)
        {
            if (part.count <= 1 || body < static_cast<int>(part.base))
                return 0;
            const int quotient = part.base == 1 ? body : body / part.base;
            return quotient < part.count ? quotient : quotient % part.count;
        }

        /// Whether `batch` is part of the model for this "body" number, in
        /// this skin (0: the usual one), at this level. (The level and the
        /// skin first: they rule out most batches, without the body's sum.)
        bool batchInBody(const ModelBatch &batch, int body, int skin = 0, int level = 0) const
        {
            return batch.level == level && (batch.skin == 0 || batch.skin == skin + 1) &&
                   bodyChoice(bodyParts[batch.bodyPart], body) == batch.subModel;
        }
        /// How many levels of detail the file has (at least one).
        int levelCount() const
        {
            int count = 1;
            while (count < kModelLevels && header->levelError[count] != kModelNoLevel)
                ++count;
            return count;
        }

        /// The keys clip `clip` reads, of every blend: from `first`,
        /// `count` of them. (The converter writes a clip's keys together,
        /// clip after clip; this holds for any layout, as the run that
        /// covers them all.)
        void clipKeys(int clip, std::uint32_t &first, std::uint32_t &count) const
        {
            const ModelClip &c = clips[clip];
            const ModelTrack *t = tracks + c.firstTrack;
            const std::uint32_t n = std::uint32_t{header->boneCount} * c.blends;
            std::uint32_t low = 0xFFFFFFFFu, high = 0;
            for (std::uint32_t i = 0; i < n; ++i)
            {
                const std::uint32_t r = t[i].firstRot, p = t[i].firstPos;
                low = r < low ? r : low;
                low = p < low ? p : low;
                high = r + t[i].rotCount > high ? r + t[i].rotCount : high;
                high = p + t[i].posCount > high ? p + t[i].posCount : high;
            }
            first = n != 0 ? low : 0;
            count = n != 0 ? high - low : 0;
        }
    };

    /// mdl/<name>.hmd and mdl/<name>.htx: the names a model's files go by.
    inline constexpr int kModelNameMax = 24;
} // namespace hldata
