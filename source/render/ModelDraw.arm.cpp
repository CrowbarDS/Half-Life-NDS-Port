#include "Hot.hpp"
#include "HlGameBuild.hpp"
#include "HlDrawPlan.hpp"
#include "HlDsp.hpp"
#include "render/ModelDraw.hpp"

#include <nds.h>

#include <NEAMain.h>

#include "DebugLog.hpp"
#include "Global.hpp"
#include "HlChrome.hpp"
#include "HlFullGuest.hpp"
#include "HlFog.hpp"
#include "HlLamp.hpp"
#include "HlPolygonIds.hpp"
#include "Settings.hpp"
#include "audio/Sound.hpp"
#include "data/ModelCache.hpp"
#include "data/SpriteCache.hpp"
#include "HlSprite.hpp"
#include "net/NetGame.hpp"
#include "game/Game.hpp"
#include "game/Player.hpp"
#include "render/Camera.hpp"
#include "render/ClipLog.hpp"
#include "render/EffectDraw.hpp"
#include "render/WorldDraw.hpp"
#include "data/TextureStream.hpp"

namespace hlrt
{
    ModelDraw modelDraw;

    namespace
    {
        using namespace hldata;

        /// Where the light on an actor comes from, in the world: from above
        /// and a little to one side, as most of the game's rooms are lit. Q12,
        /// unit length, the way the light TRAVELS.
        constexpr fx kLightDir[3] = {1024, 683, -3908};

        /// The colour of that light on an actor, by his light's level (or
        /// tint): a table, for the ITCM's sake.
        struct ActorLightColours
        {
            std::uint16_t of[kActorLightLevel + 1];
            constexpr ActorLightColours() : of()
            {
                for (int n = 0; n <= kActorLightLevel; ++n)
                {
                    const auto light = static_cast<std::uint8_t>(n);
                    of[n] = static_cast<std::uint16_t>(RGB15(actorLightChannel(light, 0), actorLightChannel(light, 1),
                                                             actorLightChannel(light, 2)));
                }
            }
        };
        constexpr ActorLightColours kActorLightColours;

        /// Both sides of a model's triangles are drawn. Its front faces are
        /// what the hardware calls back faces (the game winds them the other
        /// way from the level), so NEA_CULL_FRONT would be the saving -- but
        /// the hardware judges a triangle by its first three corners after
        /// projection, gets thin ones wrong, and what it gets wrong it throws
        /// away: bits of people went missing. Drawn both ways, the depth
        /// buffer does the hiding.
        constexpr NEA_CullingEnum kCull = NEA_CULL_NONE;

        /// The actor's turn and the view together, as drawActor draws it
        /// (`turn`, `id`, `shrink` as it has them): `turned` row m is where
        /// the MODEL's axis m goes in view space (times 8, Q12, as the
        /// view's rows are); `base` where the actor's own origin goes. One
        /// place for both, since a glow shell (drawShell) must put each
        /// vertex where the model did, to the bit.
        ///
        /// As camera.apply does for the level: a Q12 unit is 1024 of the
        /// level's vertex units.
        ///
        /// (Every turn drawn is a Q12 rotation, and the view's rows are Q12
        /// times 8: without the 8, both are 16-bit, and (sum of turn * view)
        /// >> 12 is (sum of turn * axis) >> 9, three 16-bit products.)
        [[gnu::always_inline]] inline void actorInView(const ActorState &actor, const fx *turn, int id, int shrink,
                                                       int *turned, int *base)
        {
            const int *view = camera.view.m; // row k: where world axis k goes, times 8; row 3: translation
            std::int32_t axes[9];
            for (int k = 0; k < 9; ++k)
                axes[k] = view[k] >> 3;
            for (int j = 0; j < 3; ++j)
            {
                for (int m = 0; m < 3; ++m)
                    turned[m * 3 + j] = dotShort(turn + m, 3, axes + j, 3) >> 9;
                if (id == -1)
                {
                    // What is held (drawHeld): where it is from the eye, whole --
                    // not its place in the world rounded to a quarter unit and the
                    // eye's taken off again, which moved it against the view by
                    // as much as that rounding as the player walked and turned
                    // (the weapon shook).
                    const std::int64_t sum = static_cast<std::int64_t>(actor.pos[0] - camera.pos[0]) * view[0 + j] +
                                             static_cast<std::int64_t>(actor.pos[1] - camera.pos[1]) * view[3 + j] +
                                             static_cast<std::int64_t>(actor.pos[2] - camera.pos[2]) * view[6 + j];
                    base[j] = static_cast<int>(sum >> 22) >> shrink;
                    continue;
                }
                const std::int64_t sum = static_cast<std::int64_t>(actor.pos[0] >> 10) * view[0 + j] +
                                         static_cast<std::int64_t>(actor.pos[1] >> 10) * view[3 + j] +
                                         static_cast<std::int64_t>(actor.pos[2] >> 10) * view[6 + j];
                base[j] = (static_cast<int>(sum >> 12) + view[9 + j]) >> shrink;
            }
        }

        /// A bone's two matrices as drawActor sends them (see there): where
        /// its vertices go in view space, and its normals. One place for
        /// both, since a glow shell (drawShell) must put each vertex where
        /// the model did, to the bit.
        [[gnu::always_inline]] inline void boneMatrices(const BoneMatrix &bone, const int *turned, const int *base,
                                                        int shift, int shrink, m4x3 &position, m4x3 &direction)
        {
            for (int i = 0; i < 3; ++i)
            {
                for (int j = 0; j < 3; ++j)
                {
                    const int sum = bone.r[i] * turned[j] + bone.r[3 + i] * turned[3 + j] +
                                    bone.r[6 + i] * turned[6 + j]; // Q14 * (Q12 * 8)
                    position.m[i * 3 + j] = sum >> (kBoneRotShift + shift + shrink);
                    direction.m[i * 3 + j] = sum >> (kBoneRotShift + 3);
                }
            }
            for (int j = 0; j < 3; ++j)
            {
                // The bone's origin: Q12 units against rows that are for
                // 1/1024ths of one.
                const std::int64_t sum = static_cast<std::int64_t>(bone.t[0]) * turned[j] +
                                         static_cast<std::int64_t>(bone.t[1]) * turned[3 + j] +
                                         static_cast<std::int64_t>(bone.t[2]) * turned[6 + j];
                position.m[9 + j] = base[j] + static_cast<int>(sum >> (22 + shrink));
                direction.m[9 + j] = 0;
            }
        }

        /// A chrome batch (kModelBatchChrome), its bones in their slots: its
        /// texture coordinates made by the hardware from each NORMAL, through
        /// a texture matrix for each bone, loaded before the bone's run
        /// (HlChrome.hpp). The bones' matrices as drawActor makes them, from
        /// the same `turned`, `base` and `shrink`. Out of ITCM: few batches
        /// are chrome. A model with no skin in video memory sends it as it
        /// is, bare as the rest of it. (A DS sent the game reads no chrome
        /// section, fullGuest(), and draws the batch as any other: the
        /// picture's middle colour.)
        HL_FULL_CODE void drawChrome(const ModelView &model, const ModelBatch &batch,
                                                  const BoneMatrix *pose, const int *turned, const int *base,
                                                  int shrink, unsigned modelIndex)
        {
            const std::uint32_t *words = model.gx + batch.gxOfs;
            const NEA_Material *skin = modelCache.skin(modelIndex);
            const std::uint32_t param = skin != nullptr ? NEA_MaterialGetTexParam(skin) : 0;
            if (param == 0 || model.chrome == nullptr)
            {
                for (int n = 0; n < batch.gxWords; ++n)
                    GFX_FIFO = words[n];
                return;
            }
            const ModelChrome &record = model.chromeOf(batch);
            const ModelChromeRun *runs = ModelView::chromeRuns(record);
            // (The half of a skin in two sizes, its coordinates through the
            // texture matrix at a half: the picture's place and size halved.)
            const int half = (param >> 30) == 1 ? 1 : 0;
            GFX_TEX_FORMAT = (param & ~(3u << 30)) | (2u << 30);
            GFX_TEX_COORD = static_cast<std::uint16_t>(record.middleS >> half) |
                            (static_cast<std::uint32_t>(static_cast<std::uint16_t>(record.middleT >> half)) << 16);
            MATRIX_CONTROL = GL_TEXTURE;
            MATRIX_PUSH = 0;
            for (int r = 0; r < record.runCount; ++r)
            {
                const BoneMatrix &bone = pose[batch.bones[runs[r].slot]];
                // The bone's axes and origin in view space (drawActor's
                // `direction` and `position`).
                std::int32_t axes[9], at[3];
                for (int i = 0; i < 3; ++i)
                {
                    for (int j = 0; j < 3; ++j)
                        axes[i * 3 + j] = (bone.r[i] * turned[j] + bone.r[3 + i] * turned[3 + j] +
                                           bone.r[6 + i] * turned[6 + j]) >> (kBoneRotShift + 3);
                }
                for (int j = 0; j < 3; ++j)
                {
                    const std::int64_t sum = static_cast<std::int64_t>(bone.t[0]) * turned[j] +
                                             static_cast<std::int64_t>(bone.t[1]) * turned[3 + j] +
                                             static_cast<std::int64_t>(bone.t[2]) * turned[6 + j];
                    at[j] = base[j] + static_cast<int>(sum >> (22 + shrink));
                }
                std::int32_t m[12];
                chromeMatrix(axes, at, record.halfS >> half, record.halfT >> half,
                             (record.flags & kChromeOnItsSide) != 0, m);
                MATRIX_CONTROL = GL_TEXTURE;
                for (int k = 0; k < 12; ++k)
                    MATRIX_LOAD4x3 = m[k];
                MATRIX_CONTROL = GL_MODELVIEW;
                const int end = r + 1 < record.runCount ? runs[r + 1].word : batch.gxWords;
                for (int n = runs[r].word; n < end; ++n)
                    GFX_FIFO = words[n];
            }
            GFX_TEX_FORMAT = param;
            MATRIX_CONTROL = GL_TEXTURE;
            MATRIX_POP = 1;
            MATRIX_CONTROL = GL_MODELVIEW;
        }

        /// An actor's place in the per-actor caches (ModelDraw::kActorSlots:
        /// one each; a level with more actors is not read).
        inline int slotOf(int actor)
        {
            return actor >= 0 && actor < ModelDraw::kActorSlots ? actor : ModelDraw::kActorSlots - 1;
        }

        /// A model fading away (a body, a piece of one): see-through, `alpha`
        /// of 31, under a polygon ID of its own -- the hardware does not blend
        /// a see-through pixel over one of the same ID, so its own faces one
        /// behind another do not darken each other, and the next fading model
        /// takes the next of the IDs set aside (HlPolygonIds.hpp), so that two
        /// that overlap show through each other -- with its back faces left
        /// out (a little of a thin triangle may go missing: it is going), and
        /// its depth kept, so that what is behind it stays behind it. 31: as
        /// every model is drawn.
        int nextFadeId = 0;
        void modelAlpha(int alpha)
        {
            const int kFadeId = kIdFadeFirst + (alpha >= 31 ? 0 : nextFadeId++ % kIdFadeCount);
            if (alpha >= 31)
            {
                NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(NEA_LIGHT_0 | NEA_LIGHT_1), kCull,
                               worldDraw.polygonMode());
                return;
            }
            NEA_PolyFormat(alpha < 1 ? 1 : alpha, kFadeId, static_cast<NEA_LightEnum>(NEA_LIGHT_0 | NEA_LIGHT_1),
                           NEA_CULL_FRONT,
                           static_cast<NEA_OtherFormatEnum>(static_cast<int>(worldDraw.polygonMode()) | NEA_TRANS_DEPTH_UPDATE));
        }

        /// A monster drawn see-through as the map has it (a hologram): `alpha`
        /// of 31, under IDs of its own, round and round, its back faces left
        /// out and its depth kept, as a fading body is. `pale`: with the toon
        /// table's grey added to its picture (highlight shading, lightOn) --
        /// the game adds a hologram to what is behind it, which a blend
        /// cannot: this is as near as it comes.
        int nextGlassId = 0;
        void glassAlpha(int alpha, bool pale)
        {
            NEA_PolyFormat(alpha < 1 ? 1 : alpha, kIdGlassFirst + nextGlassId++ % kIdGlassCount,
                           static_cast<NEA_LightEnum>(NEA_LIGHT_0 | NEA_LIGHT_1), NEA_CULL_FRONT,
                           static_cast<NEA_OtherFormatEnum>(static_cast<int>(worldDraw.polygonMode()) |
                                                            NEA_TRANS_DEPTH_UPDATE |
                                                            (pale ? NEA_TOON_HIGHLIGHT_SHADING : 0)));
        }

        /// A batch of twins (kModelBatchFrontOnly) with the model's own back
        /// faces left out, `on`; then as the model was set to be drawn again.
        /// (Out of the ITCM: few models have one.)
        [[gnu::noinline]] void frontOnly(bool on)
        {
            const u32 format = NEA_PolyFormatGet();
            GFX_POLY_FORMAT = on ? (format & ~static_cast<u32>(NEA_CULL_NONE)) | NEA_CULL_FRONT : format;
        }

        /// The hologram's flicker: new each time it is asked.
        std::uint32_t flicker = 1;
        int flickerNoise()
        {
            flicker = flicker * 1664525u + 1013904223u;
            return static_cast<int>((flicker >> 16) & 63) - 32;
        }

        /// Sets how see-through `actor` (the map's `id`) is drawn: 0 not at
        /// all, 1 see-through (modelAlpha(31) after it), -1 not drawn (a
        /// hologram faded to nothing). `glow`: set for a hologram. (Out of the
        /// ITCM: draw's loop is there, and this is most often 0.)
        [[gnu::noinline]] int seeThroughLook(const ActorWorld &actors, const ActorState &actor, int id, bool &glow)
        {
            // (Unseen, as the map or an env_render has it: not drawn.)
            if (actor.light & kActorLightUnseen)
                return -1;
            // (A body the game fades: as much of it as is left. An
            // assassin cloaked: its renderamt, of 255.)
            const int fading = corpseFadeLeft(actor);
            if (fading >= 0)
            {
                modelAlpha(1 + (fading * 30) / kCorpseFadeMs);
                return 1;
            }
            if (actor.cloak.value != 0)
            {
                modelAlpha((255 - actor.cloak.value) * 31 / 255);
                return 1;
            }
            // (A monster_generic the map has see-through, or a hologram:
            // fading with distance and flickering, as the game's does.)
            // (The wall units' glass is a Pose: HlUnits.hpp.)
            const bool looks = actor.kind == static_cast<std::uint8_t>(ActorKind::Generic) ||
                               ((HLDS_WITH(UNITS) || HLDS_DS_CHILD) && actor.kind == static_cast<std::uint8_t>(ActorKind::Pose));
            const std::uint32_t look = looks && id < actors.recordCount
                                           ? (actors.records[id].item >> kActorLookShift) & kActorLookMask
                                           : 0;
            if (look == 0)
                return 0;
            if (look != kActorLookHologram)
            {
                glassAlpha(static_cast<int>(look) * 31 / 7, false);
                return 1;
            }
            const int d[3] = {fxToInt(actor.pos[0] - camera.pos[0]), fxToInt(actor.pos[1] - camera.pos[1]),
                              fxToInt(actor.pos[2] - camera.pos[2])};
            const int along = (d[0] * camera.forward[0] + d[1] * camera.forward[1] + d[2] * camera.forward[2]) >> 12;
            const int glass = hologramBlend(along, flickerNoise()) >> 3;
            if (glass < 1)
                return -1;
            glow = true;
            glassAlpha(glass, true);
            return 1;
        }

        /// How many steps to pose an actor; lower is better.
        /// 256: full frame, 128: half frame, 64: quarter frame.
        constexpr std::uint32_t kPoseStep = 64;
    } // namespace

    namespace
    {
        struct Posed
        {
            int id = -2; ///< the actor's place in the map's list; -1: what is held
            unsigned model = 0;
            int clip = 0;
            std::uint32_t frame = 0;
            std::int32_t controls[3] = {0, 0, 0}; ///< what its bone controllers are set to (the third: its mouth)
#if HLDS_WITH(UNITS)
            std::int32_t arm = 0; ///< ... and the fourth (a suit charger's)
#endif
            int blend = 0;                     ///< where between a blending clip's poses
            int aim = -1;                      ///< (a player) the pose of holding what they hold; and how far up
            std::uint32_t aimFrame = 0;        ///< ... and where in it
            std::uint32_t used = 0;
            BoneMatrix bones[kModelMaxBones];
        };
        Posed posedSlots[ModelDraw::kMaxDrawn + 1];
        std::uint32_t posedClock = 0;

        /// How a player holds what they hold, or shoots it: which clip, and
        /// its blend by how far up they look (clip * 256 + blend), and in
        /// `frame` where in it. -1: not one, or their whole body does
        /// something else.
        HL_COLD_CODE [[gnu::noinline]] int playerAim(const ActorState &actor, const ModelView &model, int id, std::uint32_t &frame)
        {
            // (Another player is a match's: none in a program without them.)
            if (!HLDS_WITH(NET))
                return -1;
            const NetMatch &match = netGame.match();
            const int p = id - match.firstActor;
            if (actor.kind != static_cast<std::uint8_t>(ActorKind::Player) || p < 0 || p >= kNetPlayers ||
                model.header->spineBone < 0)
                return -1;
            const NetPlayer &player = netPlayer(match, p);
            if ((player.flags & kNetAlive) == 0 || player.weapon >= kWeaponRows)
                return -1;
            const int how = (player.flags & kNetCrouched) != 0 ? kHoldCrouches : 0;
            const std::uint32_t since = match.body[p].shotMs;
            int clip = -1, lift = 0;
            // (No shot lasts so long: not looked for.)
            if (since < 2000)
            {
                clip = holdClip(model, player.weapon, how | kHoldShoots);
                if (clip >= 0)
                {
                    const ModelClip &shot = model.clips[clip];
                    frame = (since * shot.fps / 1000u + kPoseStep / 2) & ~(kPoseStep - 1);
                    if (frame > static_cast<std::uint32_t>(shot.frameCount - 1) << 8)
                        clip = -1;
                }
                // (A DS's model without it: the arms thrown up a little, for
                // a moment.)
                else if (since < 160)
                {
                    lift = static_cast<int>(160 - since) * 5 / 16;
                }
            }
            if (clip < 0)
            {
                frame = 0;
                if (!netHolds(match.pose[p]))
                    return -1;
                clip = holdClip(model, player.weapon, how);
                if (clip < 0)
                    return -1;
            }
            const int blend = clipBlend(model.clips[clip], player.pitch * 256) + lift;
            return clip * 256 + (blend > 255 ? 255 : blend);
        }

        void overlayAim(const ModelView &model, BoneMatrix *bones, int aim, std::uint32_t frame, const std::int32_t *controls)
        {
            static BoneMatrix held[kModelMaxBones];
            overlayAimPose(model, bones, aim / 256, aim & 255, held, frame, controls);
        }
    } // namespace

    void ModelDraw::forgetPoses()
    {
        for (Posed &slot : posedSlots)
            slot.id = -2;
        // Whoever is about on a new map has not been looked at yet: its
        // lines of sight are all looked along at once, for the frames it
        // takes to call one hidden (kHiddenLooks), or the first frames count
        // everyone behind a wall as seen, and the governor (WorldDraw's
        // govern) learns from that what is not so.
        settleFrames_ = hldata::kHiddenLooks + 1;
        for (int i = 0; i < kActorSlots; ++i)
        {
            hiddenRun_[i] = 0;
            hiddenLook_[i] = static_cast<std::uint16_t>(planFrame_ - 8);
        }
    }

    const BoneMatrix *ModelDraw::posed(const ActorState &actor, const ModelView &model,
                                       unsigned modelIndex, int id)
    {
        // Needed for proper 60fps blending between animations
        constexpr std::uint32_t kStep = kPoseStep;
        const std::uint32_t frame = (actor.frame + kStep / 2) & ~(kStep - 1);

        // What the game sets by hand on top of the clip: a barnacle's tongue
        // let out, a turret's gun turned (HlActors.hpp).
        std::int32_t controls[kModelControls];
        bool controlled = actorControls(actor, controls);
        // Its mouth, as loud as what it is saying (HlMouth.hpp): in sixteen
        // steps, so that a jaw that moves is posed again only as often as
        // it moves by one. (Only a model that has a mouth.)
        if (id >= 0 && model.header->controllerCount != 0)
        {
            const int open = sound.mouthOf(id);
            controls[kControlMouth] = (open > 64 ? 64 : open) & ~3;
            controlled = controlled || controls[kControlMouth] != 0;
        }
        std::uint32_t aimFrame = 0;
        const int aim = playerAim(actor, model, id, aimFrame);
        Posed *oldest = &posedSlots[0];
        for (Posed &slot : posedSlots)
        {
            if (slot.id == id && slot.model == modelIndex && slot.clip == actor.clip &&
                slot.frame == frame && slot.controls[0] == controls[0] &&
                slot.controls[1] == controls[1] && slot.controls[2] == controls[kControlMouth] &&
                slot.blend == actor.blend.value && slot.aim == aim && slot.aimFrame == aimFrame
#if HLDS_WITH(UNITS)
                && slot.arm == controls[3]
#endif
            )
            {
                slot.used = ++posedClock;
                return slot.bones;
            }
            if (slot.used < oldest->used)
                oldest = &slot;
        }
        const DebugLog::Perf::Scope scope(DebugLog::Section::Pose);
        Posed &slot = *oldest;
        slot.id = id;
        slot.model = modelIndex;
        slot.clip = actor.clip;
        slot.frame = frame;
        slot.controls[0] = controls[0];
        slot.controls[1] = controls[1];
        slot.controls[2] = controls[kControlMouth];
#if HLDS_WITH(UNITS)
        slot.arm = controls[3];
#endif
        slot.blend = actor.blend.value;
        slot.aim = aim;
        slot.aimFrame = aimFrame;
        slot.used = ++posedClock;
        const int bones = model.header->boneCount;
        if (actor.clip >= 0)
        {
            poseModel(model, actor.clip, frame, slot.bones, controlled ? controls : nullptr, actor.blend.value);
            if (aim >= 0)
                overlayAim(model, slot.bones, aim, aimFrame, controlled ? controls : nullptr);
        }
        else
        {
            // No clip at all: every bone at the origin, unturned. (Only a
            // model cooked with no sequences gets here.)
            for (int b = 0; b < bones; ++b)
            {
                for (int i = 0; i < 9; ++i)
                    slot.bones[b].r[i] = (i % 4 == 0) ? (1 << kBoneRotShift) : 0;
                slot.bones[b].t[0] = slot.bones[b].t[1] = slot.bones[b].t[2] = 0;
            }
        }
        return slot.bones;
    }

    void ModelDraw::levelsText(char *out, int size) const
    {
        int n = 0;
        for (; n < found_ && n + 1 < size; ++n)
            out[n] = static_cast<char>('0' + level_[n]);
        if (size > 0)
            out[n] = '\0';
    }

    void ModelDraw::drawGun(const ActorState &actor, const ModelView &model, const fx *turn, int id)
    {
        if (!HLDS_WITH(NET))
            return;
        const NetMatch &match = netGame.match();
        const int p = id - match.firstActor;
        if (actor.kind != static_cast<std::uint8_t>(ActorKind::Player) || p < 0 || p >= kNetPlayers ||
            worldDraw.pressure() >= 2 || handsCut_)
            return;
        const NetPlayer &player = netPlayer(match, p);
        const int m = modelCache.heldModel(player.weapon);
        if ((player.flags & kNetAlive) == 0 || m < 0 || m >= game.actors.modelCount ||
            game.actors.models[m].header == nullptr)
            return;
        // What it is held by (a pack on the back: the spine). (Copied: the
        // next pose asked for may take this one's place.)
        const int by = game.actors.models[m].header->spineBone == 0 ? model.header->spineBone : model.header->handBone;
        if (by < 0)
            return;
        const BoneMatrix hand = posed(actor, model, actor.model, id)[by];
        ActorState gun;
        gun.active = true;
        gun.kind = static_cast<std::uint8_t>(ActorKind::Generic);
        gun.model = static_cast<std::uint16_t>(m);
        gun.light = actor.light;
        gun.clip = -1;
        fx gunTurn[9];
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 3; ++c)
                gunTurn[r * 3 + c] = dotShort(turn + r * 3, 1, hand.r + c, 3) >> kBoneRotShift; // (Q12 and Q14 turns)
            gun.pos[r] = actor.pos[r] + fxMul(turn[r * 3], hand.t[0]) + fxMul(turn[r * 3 + 1], hand.t[1]) +
                         fxMul(turn[r * 3 + 2], hand.t[2]);
        }
        drawActor(gun, game.actors.models[m], static_cast<unsigned>(m), gunTurn, -3 - m,
                  game.actors.models[m].levelCount() - 1);
    }

    HL_ITCM void ModelDraw::drawActor(const ActorState &actor, const ModelView &model, unsigned modelIndex,
                              const fx *turn, int id, int level, int shrink)
    {
        // Weapons whose skins are not in video memory yet are not shown.
        if (!modelCache.drawable(modelIndex))
            return;
        // The pose is kept: one that is holding still (a body, someone
        // waiting on a frame) is the same from frame to frame.
        const BoneMatrix *pose = posed(actor, model, modelIndex, id);
        const DebugLog::Perf::Scope scope(DebugLog::Section::Models);

        const int shift = 5 - model.header->vertexShift; // see below

        // The actor's turn and the view together, once, and where its own
        // origin goes (actorInView).
        int turned[9];
        int base[3];
        actorInView(actor, turn, id, shrink, turned, base);

        const NEA_Material *skin = modelCache.skin(modelIndex);
        std::uint32_t skinPalette = 0;
        if (skin != nullptr)
        {
            NEA_MaterialUse(skin);
            // (Another player in a game between consoles: in their colours.)
            if (HLDS_WITH(NET))
                if (const std::uint32_t palette = modelCache.playerPalette(modelIndex, id - netGame.match().firstActor))
                    GFX_PAL_FORMAT = skinPalette = palette;
        }
        else
        {
            GFX_TEX_FORMAT = 0;
        }
        // A head the map's skin has not (one who came from next door): from
        // the spare heads' skin, its own coordinates, none halved; or, with
        // none in, another of the model's heads (shownBody).
        const int body = modelCache.shownBody(modelIndex, actor.body);
#ifndef HLDS_CHILD
        ModelCache::SpareBind binds;
        const bool spare = model.skinLacks != nullptr && modelCache.spareBind(modelIndex, skinPalette, binds);
#else
        (void)skinPalette;
#endif
        // The lamp's light, if it falls near (lampShade): the second light,
        // its way set in view space -- with the direction matrix at identity
        // the hardware takes the vector as it is given (every bone's own is
        // loaded after) -- and a colour on every vertex.
        const LampShade lamp = game.lampLit ? lampShade(actor) : otherShade(actor);
        if (lamp.colour != 0)
        {
            MATRIX_CONTROL = GL_MODELVIEW;
            MATRIX_IDENTITY = 0;
            GFX_LIGHT_VECTOR = lamp.vector;
        }
        // Light 0, in how bright the actor stands, or the tint of his floor.
        GFX_LIGHT_COLOR = kActorLightColours.of[actor.light & kActorLightLevel];
        GFX_LIGHT_COLOR = lamp.colour | (1u << 30);       // light 1
        GFX_DIFFUSE_AMBIENT = RGB15(20, 20, 20) | (RGB15(13, 13, 13) << 16);
        GFX_SPECULAR_EMISSION = lamp.emission << 16;
        // A hologram is its own light, whatever is round it (the game draws
        // it added to the picture, unlit): its picture as it is, pale.
        if (glow_)
        {
            GFX_LIGHT_COLOR = RGB15(31, 31, 31);
            GFX_LIGHT_COLOR = RGB15(31, 31, 31) | (1u << 30);
            GFX_DIFFUSE_AMBIENT = RGB15(31, 31, 31) << 16;
            GFX_SPECULAR_EMISSION = RGB15(31, 31, 31);
        }

        for (int n = 0; n < model.header->batchCount; ++n)
        {
            const ModelBatch &batch = model.batches[n];
            if (!model.batchInBody(batch, body, actor.skin, level))
                continue;
#ifndef HLDS_CHILD
            const bool fromSpare = spare && model.fromSpare(batch.bodyPart, batch.subModel);
            if (fromSpare)
            {
                GFX_TEX_FORMAT = binds.spareParam;
                GFX_PAL_FORMAT = binds.sparePalette;
            }
#endif
            for (int k = 0; k < batch.boneCount; ++k)
            {
                const BoneMatrix &bone = pose[batch.bones[k]];
                // The matrix the hardware multiplies a ROW vector by: row i is
                // where the bone's axis i goes in view space.
                //
                // A vertex is 1/128 unit (coarser by vertexShift); the view
                // matrix's rows take a level vertex (1/4 unit) to view space.
                // So a model vertex needs the same rows, 32 times smaller:
                // that is the ">> 5", less the vertexShift.
                //
                // The same rotation at full length (the view's rows are 8
                // long; ">> 3") is the matrix for NORMALS, which must not
                // shrink with the vertices or the model goes dark.
                //
                // The sums fit 32 bits: a bone's column is a unit vector in
                // Q14 and a row of `turned` one of length 8 in Q12, so their
                // product is at most 2^29.
                m4x3 position, direction;
                boneMatrices(bone, turned, base, shift, shrink, position, direction);
                // Both matrices at once takes the directions; then the
                // positions alone are replaced; the slot keeps the pair.
                MATRIX_CONTROL = GL_MODELVIEW;
                glLoadMatrix4x3(&direction);
                MATRIX_CONTROL = GL_POSITION;
                glLoadMatrix4x3(&position);
                MATRIX_STORE = static_cast<std::uint32_t>(kModelFirstSlot + k);
            }
            MATRIX_CONTROL = GL_MODELVIEW;
            if (batch.flags & kModelBatchFrontOnly)
                frontOnly(true);
            if ((batch.flags & kModelBatchChrome) && fullGuest())
                drawChrome(model, batch, pose, turned, base, shrink, modelIndex);
            else
            {
                const std::uint32_t *word = model.gx + batch.gxOfs;
                for (int count = batch.gxWords; count > 0; --count)
                    GFX_FIFO = *word++;
            }
            if (batch.flags & kModelBatchFrontOnly)
                frontOnly(false);
#ifndef HLDS_CHILD
            if (fromSpare)
            {
                GFX_TEX_FORMAT = binds.skinParam;
                GFX_PAL_FORMAT = binds.skinPalette;
            }
#endif
        }

        // The big turret's eye: a red glow where the model has it (its
        // second attachment, which turns with the gun), as bright as the
        // turret says. Drawn with the effects.
        fx eye[3];
        if (actor.kind == static_cast<std::uint8_t>(ActorKind::Turret) && actor.reach > 0 &&
            attachmentPoint(model, pose, 1, eye))
        {
            fx at[3];
            for (int k = 0; k < 3; ++k)
                at[k] = actor.pos[k] + fxMul(turn[k * 3], eye[0]) + fxMul(turn[k * 3 + 1], eye[1]) +
                        fxMul(turn[k * 3 + 2], eye[2]);
            effectDraw.glow(at, static_cast<int>(actor.reach) * 31 / 255, RGB15(31, 2, 2), 12);
        }
        // A light of Xen's glow, while it shines: at its second attachment
        // (the top of its stalk), in the colour the map gave it.
        else if (actor.kind == static_cast<std::uint8_t>(ActorKind::Xen) &&
                 actor.item == static_cast<std::uint8_t>(XenPlant::Light) && actor.reach > 0 && id >= 0 &&
                 id < game.actors.recordCount && attachmentPoint(model, pose, 1, eye))
        {
            fx at[3];
            for (int k = 0; k < 3; ++k)
                at[k] = actor.pos[k] + fxMul(turn[k * 3], eye[0]) + fxMul(turn[k * 3 + 1], eye[1]) +
                        fxMul(turn[k * 3 + 2], eye[2]);
            const auto colour = static_cast<std::uint16_t>(game.actors.records[id].item >> 16);
            effectDraw.glow(at, static_cast<int>(actor.reach) * 31 / 255, colour, 16);
        }
    }

#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
    namespace
    {
        /// A glow shell's colour, as Opposing Force adds it (63, 152, 208),
        /// brought up to a full blue, and how solid it is. The game adds
        /// it to the body; blended at half, the body still shows through,
        /// and the brighter colour keeps the lines as bright.
        constexpr std::uint16_t kShellColour = RGB15(10, 23, 31);
        constexpr int kShellAlpha = 16;
        /// Each bone's texture matrix for the batch drawShell is sending, by
        /// its slot.
        std::int32_t shellMatrices[kModelBatchBones][12];
    } // namespace

    /// A glow shell over `actor`, just drawn by drawActor as the draw loop
    /// has it (`turn`, `id`, `level`): Opposing Force's, on whoever a shock
    /// bolt struck (ActorState::shellMs).
    ///
    /// The game draws the model again, every mesh as chrome in
    /// shellchrome.spr, unlit, in the shell's colour, added to the picture,
    /// each vertex pushed out along its normal by a fraction of a unit. The
    /// "eye" its chrome is made from is a point going round the world's
    /// origin, 4000 units off: (cos 2.2t, sin 2.2t, cos 0.73t), t in
    /// seconds, so the picture slides over the body however it stands.
    ///
    /// Here the push, under a pixel, is left out: the same vertices go
    /// through the same matrices again, and the shell is drawn only where
    /// its depth is the model's (the depth test's "equal"), on the faces
    /// that look at the eye. Its coordinates are the chrome's (HlChrome.hpp)
    /// from that point, through each bone's texture matrix. Its picture is
    /// cooked as light, as the sprites are: how bright it is, how solid.
    /// A batch's commands are sent one at a time to the hardware's ports,
    /// but its own texture coordinates, which would be added to the chrome's:
    /// so a normal is said again after each bone changes, when the batch did
    /// not need to (the coordinates are made at each NORMAL).
    ///
    /// Out of the ITCM, and called from the draw loop, not drawActor, which
    /// is in it: few are ever drawn, and none on a DS. (The gun a player in
    /// a match holds has none.)
    [[gnu::noinline]] void ModelDraw::drawShell(const ActorState &actor, const ModelView &model, const fx *turn, int id,
                                                int level)
    {
        constexpr auto kShell = static_cast<unsigned>(CommonSprite::ShellChrome);
        const SpriteRef *ref = spriteCache.ref(kShell);
        const NEA_Material *picture = spriteCache.material(kShell);
        const std::uint32_t param = picture != nullptr ? NEA_MaterialGetTexParam(picture) : 0;
        if (ref == nullptr || param == 0 || !modelCache.drawable(actor.model))
            return;
        // (Its pose as drawActor had it: the one kept for this frame.)
        const BoneMatrix *pose = posed(actor, model, actor.model, id);
        const DebugLog::Perf::Scope scope(DebugLog::Section::Models);
        constexpr int shrink = 0; // (an actor in its place: never what is in hand)
        int turned[9];
        int base[3];
        actorInView(actor, turn, id, shrink, turned, base);
        NEA_MaterialUse(picture); // (its palette; the colours are set below)
        GFX_TEX_FORMAT = (param & ~(3u << 30)) | (2u << 30);
        GFX_POLY_FORMAT = POLY_ALPHA(kShellAlpha) | POLY_ID(kIdShell) | NEA_CULL_FRONT | NEA_DEPTH_TEST_EQUAL |
                          static_cast<std::uint32_t>(worldDraw.polygonMode());
        // (Lit by nothing: a NORMAL gives a vertex the emission's colour.)
        GFX_DIFFUSE_AMBIENT = 0;
        GFX_SPECULAR_EMISSION = static_cast<std::uint32_t>(kShellColour) << 16;
        GFX_COLOR = kShellColour;
        const int cellS = ref->cellWidth, cellT = ref->cellHeight;

        // The point going round, in view space as `base` is. (2.2 and 0.73
        // radians a second at 60 frames a second, in 16ths of the sine
        // table's steps, 32768 of which make a turn.)
        const std::uint32_t clock = Global::drawClock();
        const auto fast = static_cast<s16>(((clock * 3059u) >> 4) & 0x7FFF);
        const auto slow = static_cast<s16>(((clock * 1015u) >> 4) & 0x7FFF);
        const std::int32_t round[3] = {4000 * cosLerp(fast), 4000 * sinLerp(fast), 4000 * cosLerp(slow)}; // Q12
        const int *view = camera.view.m;
        std::int32_t from[3];
        for (int j = 0; j < 3; ++j)
        {
            const std::int64_t sum = static_cast<std::int64_t>(round[0] >> 10) * view[0 + j] +
                                     static_cast<std::int64_t>(round[1] >> 10) * view[3 + j] +
                                     static_cast<std::int64_t>(round[2] >> 10) * view[6 + j];
            from[j] = (static_cast<int>(sum >> 12) + view[9 + j]) >> shrink;
        }

        MATRIX_CONTROL = GL_TEXTURE;
        MATRIX_PUSH = 0;
        const int shift = 5 - model.header->vertexShift;
        const int body = modelCache.shownBody(actor.model, actor.body);
        for (int n = 0; n < model.header->batchCount; ++n)
        {
            const ModelBatch &batch = model.batches[n];
            if (!model.batchInBody(batch, body, actor.skin, level))
                continue;
            // How much of the picture: the game's coordinates, 0 to 1 of
            // the skin's width across a 64-texel picture, run from its
            // corner over 64 * 64 / width of its texels, a corner of it on
            // any wider skin. A middle that far in, and as much each way
            // (16ths of a texel, of a cell of `cellS`; half a texel in where
            // that is the whole picture, to stay on it). A model cooked
            // before says no size: as the game's usual 256.
            int classS = (batch.flags >> kModelBatchSkinWidth) & 7, classT = (batch.flags >> kModelBatchSkinHeight) & 7;
            if (classS == 0)
                classS = classT = modelSkinSizeClass(256);
            const int middleS = (cellS << 5) >> classS, middleT = (cellT << 5) >> classT;
            const int halfS = middleS >= cellS * 8 ? cellS * 8 - 8 : middleS;
            const int halfT = middleT >= cellT * 8 ? cellT * 8 - 8 : middleT;
            GFX_TEX_COORD = static_cast<std::uint32_t>(middleS) | (static_cast<std::uint32_t>(middleT) << 16);
            MATRIX_CONTROL = GL_POSITION;
            for (int k = 0; k < batch.boneCount; ++k)
            {
                m4x3 position, direction;
                boneMatrices(pose[batch.bones[k]], turned, base, shift, shrink, position, direction);
                glLoadMatrix4x3(&position);
                MATRIX_STORE = static_cast<std::uint32_t>(kModelFirstSlot + k);
                std::int32_t axes[9];
                for (int i = 0; i < 9; ++i)
                    axes[i] = direction.m[i];
                const std::int32_t at[3] = {position.m[9] - from[0], position.m[10] - from[1],
                                            position.m[11] - from[2]};
                chromeMatrix(axes, at, halfS, halfT, false, shellMatrices[k]);
            }
            MATRIX_CONTROL = GL_MODELVIEW;
            const std::uint32_t *word = model.gx + batch.gxOfs;
            const std::uint32_t *const end = word + batch.gxWords;
            std::uint32_t normal = 0;
            bool said = true; // (the normal said under this bone's matrix)
            while (word < end)
            {
                std::uint32_t head = *word++;
                for (int c = 0; c < 4; ++c, head >>= 8)
                {
                    switch (head & 0xFF)
                    {
                    case 0:
                        break;
                    case kGxBegin:
                        GFX_BEGIN = *word++;
                        break;
                    case kGxMtxRestore:
                    {
                        const std::uint32_t slot = *word++;
                        const std::uint32_t k = slot - kModelFirstSlot;
                        if (k >= static_cast<std::uint32_t>(batch.boneCount))
                            goto done;
                        MATRIX_RESTORE = slot;
                        MATRIX_CONTROL = GL_TEXTURE;
                        for (int i = 0; i < 12; ++i)
                            MATRIX_LOAD4x3 = shellMatrices[k][i];
                        MATRIX_CONTROL = GL_MODELVIEW;
                        said = false;
                        break;
                    }
                    case kGxNormal:
                        normal = *word++;
                        GFX_NORMAL = normal;
                        said = true;
                        break;
                    case kGxTexCoord:
                        ++word;
                        break;
                    case kGxVtx16:
                        if (!said)
                        {
                            GFX_NORMAL = normal;
                            said = true;
                        }
                        GFX_VERTEX16 = word[0];
                        GFX_VERTEX16 = word[1];
                        word += 2;
                        break;
                    default: // (nothing a batch has: the rest of it would be read wrong)
                        goto done;
                    }
                }
            }
        }
    done:
        MATRIX_CONTROL = GL_TEXTURE;
        MATRIX_POP = 1;
        MATRIX_CONTROL = GL_MODELVIEW;
        GFX_POLY_FORMAT = NEA_PolyFormatGet();
        GFX_TEX_FORMAT = 0;
    }
#endif

    void ModelDraw::plan(int &polygons, int &vertices)
    {
        found_ = 0;
        cut_ = 0;
        heldDrawn_ = false;
        polygons = 0;
        vertices = 0;
        int &found = found_;
        int &cut = cut_;
        // How many at once: the player's say, or what the machine is good
        // for.
        const int limit = settings.graphics.modelLimit != 0
                              ? (settings.graphics.modelLimit > kMaxDrawn ? kMaxDrawn : settings.graphics.modelLimit)
                              : limit_;
        int *order = order_;
        const ActorWorld &actors = game.actors;

        // Who can be seen, in the order they are to be had: enemies, then
        // the people, then what there is to pick up, then the rest; each
        // kind nearest first (shared/HlDrawPlan.hpp). More are looked at
        // than can be drawn, so that it is the right ones that are.
        constexpr int kLooked = kDrawMost * 2;
        int seen[kLooked];
        std::uint8_t seenClass[kLooked];
        std::int32_t reach[kLooked];
        std::int32_t rank[kLooked]; ///< what they are sorted by: drawn last pass, as if an eighth nearer
        int looked = 0;
        for (int c = 0; c < kDrawClasses; ++c)
            cutClass_[c] = 0;
        // (The lines of sight this frame may cost: HlWalk.hpp's lineClear.)
        ++planFrame_;
        hidden_ = 0;
        int linesLeft = settleFrames_ > 0 ? kLooked : (isDSiMode() ? 10 : 6);
        if (settleFrames_ > 0)
            --settleFrames_;
        // (Watching a match through a player's eyes: their body is not seen.)
        int unseen = -1;
#ifndef HLDS_CHILD
        if (HLDS_WITH(NET) && netGame.steppedOut() && netGame.match().watchMode == hldata::NetWatchMode::Eyes &&
            netGame.match().watched >= 0)
            unseen = netGame.match().firstActor + netGame.match().watched;
#endif
        for (int i = 0; actors.states != nullptr && i < actors.count; ++i)
        {
            const ActorState &actor = actors.states[i];
            const ModelView *model = actor.active && i != unseen ? actorModel(actors, actor) : nullptr;
            if (model == nullptr)
                continue;
            // In view if any part of it is: a ball round its middle and one
            // round its head, for something standing; all the way down its
            // tongue, for a barnacle.
            // (A clip that carries it far down -- a fall -- counts all the way.)
            const int clipDown = actor.clip >= 0 && actor.clip < static_cast<int>(model->header->clipCount) &&
                                         model->clips[actor.clip].endUp < 0
                                     ? model->clips[actor.clip].endUp
                                     : 0;
            DrawPoints points =
                actorViewPoints(actor, model->header->maxs[2], model->header->radius, clipDown);
            // An enemy is seen however far off it is (the fog has it); and if
            // its middle and head are in places the eye cannot see, its sides
            // may be in one that it can (a wide one at a doorway).
            const bool enemy = drawClass(actor) == kDrawEnemy;
            const int ownPoints = points.count; // (its own: middle, head, down its tongue)
            if (enemy && points.count + 4 <= DrawPoints::kMost)
            {
                const int half = model->header->radius / 2;
                const std::int16_t mid = points.at[0][2];
                for (int k = 0; k < 4; ++k)
                {
                    std::int16_t *p = points.at[points.count++];
                    p[0] = static_cast<std::int16_t>(points.at[0][0] + ((k & 1) ? half : -half));
                    p[1] = static_cast<std::int16_t>(points.at[0][1] + ((k & 2) ? half : -half));
                    p[2] = mid;
                }
            }
            bool visible = false;
            for (int k = 0; k < points.count && !visible; ++k)
                visible = worldDraw.ballVisible(points.at[k], model->header->radius, enemy);
            if (!visible)
                continue;
            // (How far off: the longest of the three ways and half the
            // rest, which is near enough the true distance, and is what a
            // level of detail is chosen from. To the nearest of its points:
            // a barnacle is as near as its tongue is.)
            std::int32_t far = 0x7FFFFFFF;
            for (int k = 0; k < points.count; ++k)
            {
                const std::int32_t dx = points.at[k][0] - fxToInt(camera.pos[0]);
                const std::int32_t dy = points.at[k][1] - fxToInt(camera.pos[1]);
                const std::int32_t dz = points.at[k][2] - fxToInt(camera.pos[2]);
                const std::int32_t ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, az = dz < 0 ? -dz : dz;
                const std::int32_t most = ax > ay ? (ax > az ? ax : az) : (ay > az ? ay : az);
                const std::int32_t one = most + (ax + ay + az - most) / 2;
                far = one < far ? one : far;
            }
            // Behind a wall, though in a place the eye's can see: not drawn.
            // A line from the eye to its middle, its top and its bottom (a
            // barnacle's tongue end) -- seen if any is clear. A few lines a
            // frame, kept per actor: one hidden is looked at again every
            // frame (it shows the frame it comes into sight), the rest every
            // eighth; and hidden only after two looks in a row. Never what is
            // close to the eye, nor what a script has.
            if (far > static_cast<std::int32_t>(model->header->radius) * kDrawClose &&
                !(actor.script >= 0 && actor.scriptPhase != kActorFree))
            {
                // (Its middle, top and bottom, and its two sides as seen
                // from the eye -- one peeking round a corner is seen; and
                // glass and grates are not in the way of the eye.)
                auto clear = [&]()
                {
                    const int ends[3] = {0, ownPoints > 1 ? 1 : 0, ownPoints - 1};
                    for (int k = 0; k < 3; ++k)
                    {
                        if (k > 0 && ends[k] == ends[k - 1])
                            continue;
                        const std::int16_t *p = points.at[ends[k]];
                        const fx to[3] = {fxFromInt(p[0]), fxFromInt(p[1]), fxFromInt(p[2])};
                        if (worldDraw.sightClear(camera.pos, to))
                            return true;
                    }
                    const std::int16_t *middle = points.at[0];
                    // (Three quarters of its radius either way, across the
                    // view: camera.right is a Q12 unit, so times whole units
                    // it is Q12 units.)
                    const std::int32_t side = static_cast<std::int32_t>(model->header->radius) * 3 / 4;
                    for (const std::int32_t way : {side, -side})
                    {
                        const fx to[3] = {fxFromInt(middle[0]) + camera.right[0] * way,
                                          fxFromInt(middle[1]) + camera.right[1] * way,
                                          fxFromInt(middle[2]) + camera.right[2] * way};
                        if (worldDraw.sightClear(camera.pos, to))
                            return true;
                    }
                    // (Decay's doctors, whom a mission turns on: their face too,
                    // under the top of them -- seen past a door's edge.)
                    if (drawnDoctor(actor))
                    {
                        const fx to[3] = {fxFromInt(middle[0]), fxFromInt(middle[1]),
                                          fxFromInt(points.at[ownPoints > 1 ? 1 : 0][2] - 10)};
                        return worldDraw.sightClear(camera.pos, to);
                    }
                    return false;
                };
                if (drawHidden(hiddenRun_[slotOf(i)], hiddenLook_[slotOf(i)], planFrame_, linesLeft, clear))
                {
                    ++hidden_;
                    cliplog::model(i, cliplog::kBehindWall, 0, drawClass(actor), 0, false);
                    continue;
                }
            }
            else
            {
                hiddenRun_[slotOf(i)] = 0;
            }
            const int kind = drawClass(actor);
            // (One drawn the pass before is sorted as if an eighth nearer:
            // two about as far off do not trade places across the limit.)
            const std::int32_t ranked =
                drawnAt_[slotOf(i)] == static_cast<std::uint16_t>(planFrame_ - 1) ? far - far / 8 : far;
            int at = looked < kLooked ? looked : kLooked - 1;
            if (looked >= kLooked && !drawBefore(kind, ranked, seenClass[at], rank[at]))
            {
                ++cutClass_[kind];
                continue;
            }
            if (looked >= kLooked)
                ++cutClass_[seenClass[at]]; // the last so far gives up its place
            while (at > 0 && drawBefore(kind, ranked, seenClass[at - 1], rank[at - 1]))
            {
                seen[at] = seen[at - 1];
                seenClass[at] = seenClass[at - 1];
                reach[at] = reach[at - 1];
                rank[at] = rank[at - 1];
                --at;
            }
            seen[at] = i;
            seenClass[at] = static_cast<std::uint8_t>(kind);
            reach[at] = far;
            rank[at] = ranked;
            if (looked < kLooked)
                ++looked;
        }

        // What the player holds is always in view.
        // (Not while a gun's controls are in hand: the game's holstered weapon.)
        const ModelView *held = game.held.active && !player.noclip && tankManned(game.logic) < 0
                                    ? actorModel(actors, game.held)
                                    : nullptr;
        // (The player's say: with model detail high, a step of pressure is
        // borne before any model is made coarser for it; full, none is --
        // and none is made coarser for its distance either.)
        const bool finest = settings.graphics.modelDetail == kDetailFull;
        const int weight = modelDetailWeight(settings.graphics.modelDetail);
        const int pressure = finest ? 0
                             : settings.graphics.modelDetail == kDetailHigh
                                 ? (worldDraw.pressure() > 0 ? worldDraw.pressure() - 1 : 0)
                                 : worldDraw.pressure();
        DrawHeld inHand;
        if (held != nullptr)
        {
            inHand.active = true;
            const int levels = held->levelCount();
            inHand.levels = static_cast<std::uint8_t>(levels > kDrawLevels ? kDrawLevels : levels);
            for (int b = 0; b < held->header->batchCount; ++b)
            {
                const int level = held->batches[b].level;
                if (level >= kDrawLevels)
                    continue;
                inHand.polygons[level] += held->batches[b].polygons;
                inHand.vertices[level] += held->batches[b].vertices;
            }
            // What of it the hardware can keep (kModelScreenCounts): the arm
            // a swing brings up is below the picture at rest -- the most
            // its clip shows at this view, at any level (one done and held
            // on its last frame: that frame's); the vertices in the same
            // share. (Not said: all of it.)
            const int heldClip = game.held.clip;
            const bool ended = heldClip >= 0 && heldClip < held->header->clipCount &&
                               !(held->clips[heldClip].flags & kClipLoops) &&
                               game.held.frame >= (held->clips[heldClip].frameCount - 1u) << 8;
            const int shows = held->screenPolygons(heldClip, !camera.usualView(), ended);
            for (int l = 0; shows > 0 && l < kDrawLevels; ++l)
            {
                if (inHand.polygons[l] <= shows)
                    continue;
                inHand.vertices[l] = static_cast<std::uint16_t>(inHand.vertices[l] * shows / inHand.polygons[l]);
                inHand.polygons[l] = static_cast<std::uint16_t>(shows);
            }
            // (At its finest, unless that is the game's own mesh and the
            // frame is already too full: then the level under it.)
            heldPressed_ = pressure > 0 ? (heldPressed_ < 0 ? 1 : heldPressed_ + 1) : (heldPressed_ > 0 ? -1 : heldPressed_ - 1);
            if (heldPressed_ >= static_cast<int>(kRememberLevel))
                heldCoarse_ = true;
            else if (heldPressed_ <= -static_cast<int>(kRememberLevel))
                heldCoarse_ = false;
            heldPressed_ = heldPressed_ > 1000 ? 1000 : (heldPressed_ < -1000 ? -1000 : heldPressed_);
            // (The player favouring the weapon: at its finest always.)
            inHand.want = !finest && settings.graphics.favour != kFavourWeapon && heldCoarse_ && levels > 1 &&
                                  held->header->polygons > kWholeModel
                              ? 1
                              : 0;
        }

        // Each actor at a level of detail: the coarsest whose error is
        // under a pixel and a half at the model's distance (a unit is 127
        // pixels over the distance in units, so a sixteenth of a unit of
        // error is good from five and a third times as many units away).
        // What is then made of them -- who is drawn, who coarser, what
        // gives way -- is HlDrawPlan's.
        DrawCandidate candidates[kLooked];
        for (int n = 0; n < looked; ++n)
        {
            const ActorState &actor = actors.states[seen[n]];
            const ModelView &model = *actorModel(actors, actor);
            const int levels = model.levelCount() > kDrawLevels ? kDrawLevels : model.levelCount();
            int level = 0;
            for (int l = finest ? 0 : levels - 1; l > 0; --l)
            {
                if (model.header->levelError[l] * weight <= reach[n] * 3)
                {
                    level = l;
                    break;
                }
            }
            // (A model that was at a coarser level a moment ago stays at
            // it until it is a tenth nearer than where it would take it up:
            // otherwise one standing at the line flickers between two.)
            const int last = lastLevel_[slotOf(seen[n])] - 1;
            if (!finest && last > level && last < levels &&
                model.header->levelError[last] * weight * 9 <= reach[n] * 3 * 10)
                level = last;
            DrawCandidate &one = candidates[n];
            one.kind = seenClass[n];
            one.levels = static_cast<std::uint8_t>(levels);
            one.want = static_cast<std::uint8_t>(level);
            // (Close to the eye: within five times its own size, where it
            // fills much of the picture and a coarse mesh shows.)
            one.far = reach[n];
            one.close = reach[n] <= static_cast<std::int32_t>(model.header->radius) * kDrawClose;
            // (Talking, with a mouth that moves: kept as fine as if close.)
            if (one.kind <= kDrawPerson && model.header->controllerCount != 0 && sound.speaking(seen[n]))
            {
                for (int c = 0; c < model.header->controllerCount && !one.speaking; ++c)
                    one.speaking = model.controllers[c].index == kControlMouth;
            }
            // (Once not seen, not yet twice: the first to give way if room
            // is short.)
            one.hidden = !one.close && hiddenRun_[slotOf(seen[n])] != 0;
            {
                // (A body: drawn lately, not only the pass before.)
                const auto since = static_cast<std::uint16_t>(planFrame_ - drawnAt_[slotOf(seen[n])]);
                one.shown = since == 1 || (one.kind == kDrawBody && since != 0 && since <= kDrawBodyHeld &&
                                           lastLevel_[slotOf(seen[n])] != 0);
            }
            one.wasNearest = slotOf(seen[n]) == nearestSlot_;
            // (Each batch once, to its own level's count.)
            {
                int p[kModelLevels] = {}, v[kModelLevels] = {};
                const int body = modelCache.shownBody(actor.model, actor.body);
                for (int b = 0; b < model.header->batchCount; ++b)
                {
                    const ModelBatch &batch = model.batches[b];
                    if (batch.level >= levels || !model.batchInBody(batch, body, actor.skin, batch.level))
                        continue;
                    p[batch.level] += batch.polygons;
                    v[batch.level] += batch.vertices;
                }
                // (Counted as much of it as is on the screen, and an eighth
                // more: the hardware keeps no polygon wholly off it, and of
                // someone close to the eye most can be -- boxShownEighths.)
                const int clipDown = actor.clip >= 0 && actor.clip < static_cast<int>(model.header->clipCount) &&
                                             model.clips[actor.clip].endUp < 0
                                         ? model.clips[actor.clip].endUp
                                         : 0;
                const std::int32_t eye[3] = {fxToInt(camera.pos[0]), fxToInt(camera.pos[1]), fxToInt(camera.pos[2])};
                int shown = actorShownEighths(actor, model.header->mins, model.header->maxs, model.header->radius,
                                              clipDown, camera.planes, eye, camera.forward) +
                            1;
                shown = shown > 8 ? 8 : shown;
                for (int l = 0; l < levels; ++l)
                {
                    one.polygons[l] = static_cast<std::uint16_t>((p[l] * shown + 7) >> 3);
                    one.vertices[l] = static_cast<std::uint16_t>(v[l]);
                }
            }
            // (A player's: and the gun in their hand, drawn at its coarsest.)
            if (HLDS_WITH(NET))
            {
                const NetMatch &match = netGame.match();
                const int player = seen[n] - match.firstActor;
                if (actor.kind == static_cast<std::uint8_t>(ActorKind::Player) && player >= 0 && player < kNetPlayers)
                {
                    const int m = modelCache.heldModel(netPlayer(match, player).weapon);
                    if (m >= 0 && m < actors.modelCount && actors.models[m].header != nullptr)
                    {
                        const ModelView &gun = actors.models[m];
                        const int coarse = gun.levelCount() - 1;
                        int p = 0, v = 0;
                        for (int b = 0; b < gun.header->batchCount; ++b)
                        {
                            if (!gun.batchInBody(gun.batches[b], 0, 0, coarse))
                                continue;
                            p += gun.batches[b].polygons;
                            v += gun.batches[b].vertices;
                        }
                        for (int l = 0; l < levels; ++l)
                        {
                            one.polygons[l] = static_cast<std::uint16_t>(one.polygons[l] + p);
                            one.vertices[l] = static_cast<std::uint16_t>(one.vertices[l] + v);
                        }
                    }
                }
            }
        }
        // The models' share of this pass: as much of it as it always was,
        // but no more than seven tenths of what the pass now has (when the
        // hardware has had to be held back, the world must keep some); and
        // what it may grow by for the enemies, up to nine tenths in all.
        const int passPolygons = worldDraw.polygonBudget(), passVertices = worldDraw.vertexBudget();
        const int sharePolygons = kMaxPolygons < passPolygons * 7 / 10 ? kMaxPolygons : passPolygons * 7 / 10;
        const int shareVertices = kMaxVertices < passVertices * 13 / 20 ? kMaxVertices : passVertices * 13 / 20;
        // (... and never into what the close zone needed last pass: the room
        // the eye is in is drawn before anyone is grown for. Short of it,
        // whoever is close goes a level coarser: HlDrawPlan's step 4.)
        // (At their finest, as far as the close zone lets them: the world's
        // far end gives way first. The world first, to nine tenths still --
        // but only once all of them are as coarse as they go.)
        const int growMost = finest ? passPolygons - sharePolygons : passPolygons * 9 / 10 - sharePolygons;
        // (What there is to pick up has room of its own over the share: that
        // is no more the models' to grow into. It came out of the close
        // zone's: a few guns on the floor, and the walls were not there.)
        const int pickupMost = isDSiMode() ? kPickupPolygonsDsi : kPickupPolygonsDs;
        int pickupNeed = 0;
        for (int n = 0; n < looked; ++n)
        {
            if (candidates[n].kind == kDrawPickup)
                pickupNeed += candidates[n].polygons[candidates[n].levels - 1];
        }
        pickupNeed = pickupNeed < pickupMost ? pickupNeed : pickupMost;
        const int growRoom = passPolygons - sharePolygons - worldDraw.nearNeed() - pickupNeed;
        const int growPolygons = growRoom < growMost ? growRoom : growMost;
        const int growVertices = (finest ? passVertices : passVertices * 9 / 10) - shareVertices;
        const int mode = finest ? kPlanFinest
                                : (settings.graphics.worldDetail == kDetailFull ? kPlanWorldFirst : kPlanUsual);
        const DrawPlan chosen = planModels(candidates, looked, limit, inHand, pressure, sharePolygons, shareVertices,
                                           kWholeModel, isDSiMode() ? kDrawMost : 12, growPolygons > 0 ? growPolygons : 0,
                                           growVertices > 0 ? growVertices : 0,
                                           pickupMost,
                                           settings.graphics.favour, mode);
        heldLevel_ = chosen.heldLevel;
        heldDrawn_ = held != nullptr;
        heldCounted_ = held != nullptr && heldLevel_ < kDrawLevels ? inHand.polygons[heldLevel_] : 0;
        nearestSlot_ = chosen.nearest >= 0 && chosen.nearest < looked ? slotOf(seen[chosen.nearest]) : -1;
        polygons = chosen.polygons;
        vertices = chosen.vertices;
        grown_ = chosen.grown;
        strained_ = chosen.strained;
        // (What is in someone's hand goes only when people have gone too.)
        handsCut_ = chosen.cut[kDrawPerson] > 0 || chosen.cut[kDrawEnemy] > 0;
        int kept = 0;
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
        std::uint8_t shelled[kMaxDrawn]; ///< one more than its candidate, for one whose glow shell is on
#endif
        for (int n = 0; n < looked; ++n)
        {
            if (!chosen.drawn[n] || kept >= kMaxDrawn)
            {
                // (Its level remembered a little while: back in a moment, it
                // comes back as it was, not from the finest.)
                if (static_cast<std::uint16_t>(planFrame_ - drawnAt_[slotOf(seen[n])]) > kRememberLevel)
                    lastLevel_[slotOf(seen[n])] = 0;
                cliplog::model(seen[n], -1, 0, candidates[n].kind, candidates[n].levels, candidates[n].close);
                continue;
            }
            drawnAt_[slotOf(seen[n])] = planFrame_;
            // A step at a time: one drawn a frame ago goes no more than a
            // level finer or coarser in a frame -- what the frame's pressure
            // asks of it is seen as a softening, not as a jump from the
            // finest mesh to the coarsest. (What that costs over the plan
            // is counted below.)
            int level = chosen.level[n];
            const int last = lastLevel_[slotOf(seen[n])] - 1;
            if (last >= 0 && level > last + 1)
                level = last + 1;
            else if (last >= 0 && level < last - 1)
                level = last - 1;
            if (level != chosen.level[n])
            {
                polygons += candidates[n].polygons[level] - candidates[n].polygons[chosen.level[n]];
                vertices += candidates[n].vertices[level] - candidates[n].vertices[chosen.level[n]];
            }
            lastLevel_[slotOf(seen[n])] = static_cast<std::uint8_t>(level + 1);
            cliplog::model(seen[n], level, candidates[n].polygons[level], candidates[n].kind, candidates[n].levels,
                           candidates[n].close);
            level_[kept] = static_cast<std::uint8_t>(level);
            order[kept++] = seen[n];
            // As tall on the screen as the half of its skin is wide (127
            // pixels a unit at a unit away): its finer skin is wanted.
            const ActorState &actor = actors.states[seen[n]];
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
            shelled[kept - 1] = static_cast<std::uint8_t>(actor.shellMs.value != 0 ? n + 1 : 0);
#endif
            if (modelCache.halved(actor.model))
            {
                const ModelHeader &h = *actorModel(actors, actor)->header;
                const std::uint32_t side = h.atlasWidth > h.atlasHeight ? h.atlasWidth : h.atlasHeight;
                // (Decay's doctors, whose faces are looked at: from twice as far.)
                const std::uint32_t looks = static_cast<std::uint32_t>(h.radius) * (drawnDoctor(actor) ? 508u : 254u);
                const std::uint32_t skin = side * static_cast<std::uint32_t>(reach[n] < 1 ? 1 : reach[n]);
                if (looks >= skin)
                    textureStream.wantSkin(actor.model, looks, skin);
            }
        }
        // (What was left out while they were looked over is not known to be
        // hidden: counted as seen.)
        seenCut_ = cutClass_[kDrawEnemy] + chosen.cutSeen;
        for (int c = 0; c < kDrawClasses; ++c)
        {
            cutClass_[c] += chosen.cut[c];
            cut += cutClass_[c];
        }
        found = kept;
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
        // Glow shells (drawShell): each its model again, at its level --
        // counted whole, though the faces turned away are left out -- in
        // what room the models may have, after all of them have theirs: the
        // first to go when a pass is full.
        shellOn_ = 0;
        if (spriteCache.ref(static_cast<unsigned>(CommonSprite::ShellChrome)) != nullptr)
        {
            const int mostPolygons = sharePolygons + (growPolygons > 0 ? growPolygons : 0);
            const int mostVertices = shareVertices + (growVertices > 0 ? growVertices : 0);
            for (int k = 0; k < kept; ++k)
            {
                if (shelled[k] == 0)
                    continue;
                const DrawCandidate &one = candidates[shelled[k] - 1];
                const int p = one.polygons[level_[k]], v = one.vertices[level_[k]];
                if (polygons + p > mostPolygons || vertices + v > mostVertices)
                    continue;
                polygons += p;
                vertices += v;
                shellOn_ |= 1u << k;
            }
        }
#endif

        // The pieces of what has come apart, each its model at its coarsest,
        // and the spent casings (the game's model of each at its coarsest: a
        // few triangles, ModelLean::coarse): in allowances of their own over
        // the share (counted apart and added at the end, so that the thrown
        // things keep theirs) -- a crate broken must always be seen to
        // break. The nearest first; the far ones give way before the world's
        // far end does (a half, then a quarter of the allowance: HlYield.hpp).
        // (One the allowance has no room for, or whose model is not in, is
        // not drawn: never a triangle in its place. EffectDraw draws no
        // casing.)
        const int yield = worldDraw.yieldLevel();
        int gaveBack = 0;
        // How far a point is from the eye, the same however it is turned
        // (the largest of the three and half the others: within a tenth),
        // over its slot: fitNearest's key.
        auto keyOf = [&](const fx *pos, int slot) -> std::uint32_t
        {
            std::int32_t d[3];
            for (int k = 0; k < 3; ++k)
            {
                const std::int32_t v = fxToInt(pos[k] - camera.pos[k]);
                d[k] = v < 0 ? -v : v;
            }
            const std::int32_t most = d[0] > d[1] ? (d[0] > d[2] ? d[0] : d[2]) : (d[1] > d[2] ? d[1] : d[2]);
            const std::uint32_t away = static_cast<std::uint32_t>(most + ((d[0] + d[1] + d[2] - most) >> 1));
            return (away > 0xFFFFFFu ? 0xFFFFFFu : away) << 8 | static_cast<std::uint32_t>(slot);
        };
        gibFound_ = 0;
        int gibPolygons = 0, gibVertices = 0;
        {
            std::uint32_t keys[kMaxGibs];
            std::int16_t cost[kMaxGibs][2];
            int count = 0;
            for (int i = 0; i < kMaxGibs; ++i)
            {
                const Gib &gib = actors.gibs[i];
                if (!gib.active || gib.model >= actors.modelCount || actors.models[gib.model].header == nullptr)
                    continue;
                const ModelView &model = actors.models[gib.model];
                const std::int16_t centre[3] = {static_cast<std::int16_t>(fxToInt(gib.pos[0])),
                                                static_cast<std::int16_t>(fxToInt(gib.pos[1])),
                                                static_cast<std::int16_t>(fxToInt(gib.pos[2]))};
                if (!worldDraw.ballVisible(centre, 12))
                    continue;
                int p = 0, v = 0;
                for (int b = 0; b < model.header->batchCount; ++b)
                {
                    // (A piece is small and soon gone: the coarsest there is.)
                    if (!model.batchInBody(model.batches[b], gib.body, 0, model.levelCount() - 1))
                        continue;
                    p += model.batches[b].polygons;
                    v += model.batches[b].vertices;
                }
                keys[count++] = keyOf(gib.pos, i);
                cost[i][0] = static_cast<std::int16_t>(p > 0x7FFF ? 0x7FFF : p);
                cost[i][1] = static_cast<std::int16_t>(v > 0x7FFF ? 0x7FFF : v);
            }
            gaveBack += fitNearest(keys, count, cost,
                                   debrisRoom(isDSiMode() ? kGibPolygonsDsi : kGibPolygonsDs, settings.graphics.debris,
                                              isDSiMode()),
                                   yield, gibOrder_,
                                   gibFound_, gibPolygons, gibVertices);
        }
        pieceFound_ = 0;
        pieceModelled_ = 0;
        int casingPolygons = 0, casingVertices = 0;
        {
            constexpr int kMost = kMaxPieces < 64 ? kMaxPieces : 64;
            std::uint32_t keys[kMost];
            std::int16_t cost[kMost][2];
            int count = 0;
            for (int i = 0; i < kMost; ++i)
            {
                const Piece &piece = actors.pieces[i];
                const int m = piece.kind != 0 ? game.shellModel(piece.kind) : -1;
                if (m < 0 || m >= actors.modelCount || actors.models[m].header == nullptr)
                    continue;
                const ModelView &model = actors.models[m];
                const std::int16_t centre[3] = {static_cast<std::int16_t>(fxToInt(piece.pos[0])),
                                                static_cast<std::int16_t>(fxToInt(piece.pos[1])),
                                                static_cast<std::int16_t>(fxToInt(piece.pos[2]))};
                if (!worldDraw.ballVisible(centre, 4))
                    continue;
                int p = 0, v = 0;
                for (int b = 0; b < model.header->batchCount; ++b)
                {
                    if (!model.batchInBody(model.batches[b], 0, 0, model.levelCount() - 1))
                        continue;
                    p += model.batches[b].polygons;
                    v += model.batches[b].vertices;
                }
                keys[count++] = keyOf(piece.pos, i);
                cost[i][0] = static_cast<std::int16_t>(p > 0x7FFF ? 0x7FFF : p);
                cost[i][1] = static_cast<std::int16_t>(v > 0x7FFF ? 0x7FFF : v);
            }
            gaveBack += fitNearest(keys, count, cost,
                                   debrisRoom(isDSiMode() ? kCasingPolygonsDsi : kCasingPolygonsDs,
                                              settings.graphics.debris, isDSiMode()),
                                   yield,
                                   pieceOrder_, pieceFound_, casingPolygons, casingVertices);
            for (int n = 0; n < pieceFound_; ++n)
                pieceModelled_ |= std::uint64_t{1} << pieceOrder_[n];
        }
        if (yield >= kYieldMarksHalf)
            worldDraw.yieldGave(gaveBack);
        // The RPG's laser, where it falls (while it is in hand and on), and
        // a lit rocket's flame.
        if (player.state.inv.current == kWeaponRpg && (player.arsenal.have & kArsenalLaserOff) == 0 &&
            player.state.health > 0 && !player.noclip)
        {
            fx dot[3];
            laserDot(game.world, camera.pos, camera.forward, dot);
            const fx at[3] = {dot[0] - camera.forward[0] * 2, dot[1] - camera.forward[1] * 2,
                              dot[2] - camera.forward[2] * 2};
            effectDraw.glow(at, 31, RGB15(31, 3, 3), 3);
        }
#if HLDS_WITH(OPFOR)
        // ... and the Desert Eagle's, while its tick shows it (on, and not
        // hidden by a reload or the shot just fired): the game's spot at
        // half scale, 4 units either way of its middle.
        else if (player.state.inv.current == kWeaponEagle && game.logic.laser.value.on && player.state.health > 0 &&
                 !player.noclip)
        {
            fx dot[3];
            laserDot(game.world, camera.pos, camera.forward, dot);
            const fx at[3] = {dot[0] - camera.forward[0] * 2, dot[1] - camera.forward[1] * 2,
                              dot[2] - camera.forward[2] * 2};
            effectDraw.glow(at, 31, RGB15(31, 3, 3), 4);
        }
#endif
        for (int i = 0; i < kMaxProjectiles; ++i)
        {
            const Projectile &shot = actors.shots[i];
            if (shot.active && (shot.kind == kShotRocket || shot.kind == kShotRocketFoe) && shot.sprite == 1)
                effectDraw.glow(shot.pos, 26, RGB15(31, 20, 6), 8);
            // The nihilanth's balls: its zap, the one that takes the player
            // away, and what it throws off dying.
            else if (shot.active && shot.kind == kShotNihilZap)
                effectDraw.glow(shot.pos, 31, RGB15(24, 28, 31), 16);
            else if (shot.active && (shot.kind == kShotNihilPortal || shot.kind == kShotNihilGreen))
                effectDraw.glow(shot.pos, 28, RGB15(8, 31, 8), shot.kind == kShotNihilPortal ? 24 : 10);
        }
        // ... and its spheres, going round it (`reach` of them), and, open,
        // the light at its head (`mood`: HlAliens.hpp's nihilanth).
        for (int i = 0; i < actors.count; ++i)
        {
            const ActorState &boss = actors.states[i];
            if (!boss.active || boss.kind != static_cast<std::uint8_t>(ActorKind::Nihilanth))
                continue;
            const int spheres = boss.reach < 0 ? 0 : (boss.reach > 20 ? 20 : static_cast<int>(boss.reach));
            for (int n = 0; n < spheres; ++n)
            {
                fx sine, cosine;
                fxSinCos(static_cast<std::uint16_t>(Global::drawClock() * 400 + n * 65536 / 20), sine, cosine);
                const fx at[3] = {boss.pos[0] + cosine * 360, boss.pos[1] + sine * 360,
                                  boss.pos[2] + fxFromInt(240 + ((n & 3) - 2) * 40)};
                effectDraw.glow(at, 28, RGB15(31, 28, 24), 12);
            }
            if (boss.mood >= 2)
            {
                const fx head[3] = {boss.pos[0], boss.pos[1], boss.pos[2] + fxFromInt(400)};
                effectDraw.glow(head, 31, RGB15(31, 31, 31), 40);
            }
        }
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
        // Opposing Force's gene worm's middle, opened (`mood`, `foeAt`:
        // HlOpforBoss.hpp): its glow (boss_glow, white).
        for (int i = 0; i < actors.count; ++i)
        {
            const ActorState &worm = actors.states[i];
            if (worm.active && worm.kind == static_cast<std::uint8_t>(ActorKind::GeneWorm) &&
                worm.mood == opforboss::geneworm::kGlowOn && !(worm.light & kActorLightUnseen))
                effectDraw.glow(worm.foeAt, 31, RGB15(31, 31, 31), 32);
        }
#endif
        // What the player has thrown or put down: few, small, and wanted
        // (a tripmine is a thing to see) -- in what room there is.
        shotFound_ = 0;
        for (int i = 0; i < kMaxProjectiles; ++i)
        {
            const Projectile &shot = actors.shots[i];
            const int m = shot.active ? game.thrownModel(shot) : -1;
            if (m < 0 || m >= actors.modelCount || actors.models[m].header == nullptr)
                continue;
            const ModelView &model = actors.models[m];
            const std::int16_t centre[3] = {static_cast<std::int16_t>(fxToInt(shot.pos[0])),
                                            static_cast<std::int16_t>(fxToInt(shot.pos[1])),
                                            static_cast<std::int16_t>(fxToInt(
                                                shot.pos[2] - (shotMovesAsBox(shot.kind) ? kCrouchedFeet : 0)))};
            if (!worldDraw.ballVisible(centre, 24))
                continue;
            const int body = shot.kind == kShotMine ? 3 : 0;
            int p = 0, v = 0;
            for (int b = 0; b < model.header->batchCount; ++b)
            {
                if (!model.batchInBody(model.batches[b], body, 0, model.levelCount() - 1))
                    continue;
                p += model.batches[b].polygons;
                v += model.batches[b].vertices;
            }
            // (A room of their own over the share, taken from the world's:
            // they are few and small, and a big monster in view must not
            // hide the satchel on the floor in front of it.)
            if (polygons + p > kMaxPolygons + kThrownPolygons || vertices + v > kMaxVertices + kThrownPolygons * 3)
                continue;
            polygons += p;
            vertices += v;
            shotOrder_[shotFound_++] = static_cast<std::uint8_t>(i);
        }
        // (The pieces' and the casings' own allowances, last: see above.)
        polygons += gibPolygons + casingPolygons;
        vertices += gibVertices + casingVertices;
    }

    void ModelDraw::prepare()
    {
        const ActorWorld &actors = game.actors;
        for (int n = 0; n < found_; ++n)
        {
            const ActorState &actor = actors.states[order_[n]];
            posed(actor, *actorModel(actors, actor), actor.model, order_[n]);
        }
        const ActorState &held = game.held;
        const ModelView *model = held.active ? actorModel(game.actors, held) : nullptr;
        if (model != nullptr && heldDrawn_)
            posed(held, *model, held.model, -1);
        // (A gib model has one pose, shared by all its pieces: nothing to
        // work out worth doing ahead.)
    }

    namespace
    {
        /// How solid a piece is drawn (of 31): fading its last two seconds
        /// (SUB_StartFadeOut), and a breakable's glass see-through, as its
        /// shards are. (Out of the fast memory: once a piece.)
        [[gnu::noinline]] int gibAlpha(const ActorWorld &actors, const Gib &gib)
        {
            const int material = breakGibMaterial(actors, gib.model);
            const int solid = material >= 0 ? breakStyle(material).alpha : 31;
            const int fade = gib.leftMs < 2000 ? 1 + (gib.leftMs * 30) / 2000 : 31;
            return fade < solid ? fade : solid;
        }
    } // namespace

    // (Out of ITCM since round three, 2026-11-26: the least missed of its
    // size by the clean counts, and the owner's DS and DSi frame times were
    // better with it out -- its 4.5 KB serve the code that misses more.)
    void ModelDraw::draw(int &drawn, int &cut)
    {
        const ActorWorld &actors = game.actors;
        cut += cut_;
        if (found_ == 0 && gibFound_ == 0 && shotFound_ == 0 && pieceFound_ == 0)
            return;
        const int found = found_;
        const int *order = order_;

        lightOn();
        // The halves of the skins in two sizes take their coordinates, made
        // for the finer, at a half (kModelSkinHalved): through the texture
        // matrix, which no other skin here goes through. The liquids' sway
        // is put back after.
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        glScalef32(inttof32(1) / 2, inttof32(1) / 2, inttof32(1));
        glMatrixMode(GL_MODELVIEW);

        for (int n = 0; n < found; ++n)
        {
            const ActorState &actor = actors.states[order[n]];
            const ModelView &model = *actorModel(actors, actor);
            // Turned as it faces -- tipped as it flies or swims, or turned
            // over under a ceiling (actorOrientation: the same that says
            // where on it a shot comes from).
            fx turn[9];
            actorOrientation(actor, turn);
            const int seeThrough = seeThroughLook(actors, actor, order[n], glow_);
            if (seeThrough < 0)
                continue;
            drawActor(actor, model, actor.model, turn, order[n], level_[n]);
#if HLDS_WITH(OPFOR) && !defined(HLDS_CHILD)
            if ((shellOn_ >> n) & 1)
                drawShell(actor, model, turn, order[n], level_[n]);
#endif
            drawGun(actor, model, turn, order[n]);
            glow_ = false;
            if (seeThrough > 0)
                modelAlpha(31);
            ++drawn;
        }
        // The pieces: each a model of its own for the moment, turned as it
        // has tumbled. (One pose serves all the pieces of a model: they are
        // asked for under one number.)
        for (int n = 0; n < gibFound_; ++n)
        {
            const Gib &gib = actors.gibs[gibOrder_[n]];
            if (!gib.active || gib.model >= actors.modelCount || actors.models[gib.model].header == nullptr)
                continue;
            ActorState piece;
            piece.active = true;
            piece.kind = static_cast<std::uint8_t>(ActorKind::Generic);
            piece.model = gib.model;
            piece.body = gib.body;
            piece.light = 22;
            piece.clip = actors.models[gib.model].header->clipCount != 0 ? 0 : -1;
            for (int k = 0; k < 3; ++k)
                piece.pos[k] = gib.pos[k];
            fx sy, cy, sp, cp;
            fxSinCos(gib.yaw, sy, cy);
            fxSinCos(gib.pitch, sp, cp);
            const fx turn[9] = {fxMulShort(cy, cp), -sy, fxMulShort(cy, sp), fxMulShort(sy, cp), cy, fxMulShort(sy, sp), -sp, 0, cp};
            const int alpha = gibAlpha(actors, gib);
            if (alpha < 31)
                modelAlpha(alpha);
            drawActor(piece, actors.models[gib.model], gib.model, turn, -3 - static_cast<int>(gib.model),
                      actors.models[gib.model].levelCount() - 1);
            if (alpha < 31)
                modelAlpha(31);
        }
        // The casings: each the game's model of it, turned about as it
        // tumbles in the air, and lying flat once it has come to rest.
        for (int n = 0; n < pieceFound_; ++n)
        {
            const Piece &piece = actors.pieces[pieceOrder_[n]];
            const int m = piece.kind != 0 ? game.shellModel(piece.kind) : -1;
            if (m < 0 || m >= actors.modelCount || actors.models[m].header == nullptr)
                continue;
            ActorState casing;
            casing.active = true;
            casing.kind = static_cast<std::uint8_t>(ActorKind::Generic);
            casing.model = static_cast<std::uint16_t>(m);
            casing.light = 22;
            casing.clip = actors.models[m].header->clipCount != 0 ? 0 : -1;
            for (int k = 0; k < 3; ++k)
                casing.pos[k] = piece.pos[k];
            fx sy, cy, sp, cp;
            fxSinCos(piece.spin, sy, cy);
            fxSinCos(pieceLanded(piece) >= 2 ? 0 : static_cast<std::uint16_t>(piece.spin * 3), sp, cp);
            const fx turn[9] = {fxMulShort(cy, cp), -sy, fxMulShort(cy, sp), fxMulShort(sy, cp), cy, fxMulShort(sy, sp), -sp, 0, cp};
            drawActor(casing, actors.models[m], static_cast<unsigned>(m), turn, -3 - m, actors.models[m].levelCount() - 1);
        }
        // The later weapons' things, each turned the way it faces: a bolt
        // along its flight, a tripmine out of its wall, a satchel and a
        // snark the way they go (on the floor: what moves as a crouched
        // hull's middle is drawn 18 units under it).
        for (int n = 0; n < shotFound_; ++n)
        {
            const Projectile &shot = actors.shots[shotOrder_[n]];
            const int m = shot.active ? game.thrownModel(shot) : -1;
            if (m < 0 || m >= actors.modelCount || actors.models[m].header == nullptr)
                continue;
            const ModelView &model = actors.models[m];
            ActorState thing;
            thing.active = true;
            thing.kind = static_cast<std::uint8_t>(ActorKind::Generic);
            thing.model = static_cast<std::uint16_t>(m);
            thing.body = shot.kind == kShotMine ? 3 : 0;
            thing.light = 22;
            thing.clip = model.header->clipCount != 0 ? 0 : -1;
#if HLDS_WITH(OPFOR)
            // (A penguin runs as a snark does: its "run", cooked alone.)
            const bool snark = shot.kind == kShotSnark || shot.kind == kShotSnarkFoe || shot.kind == kShotPenguin;
#else
            const bool snark = shot.kind == kShotSnark || shot.kind == kShotSnarkFoe;
#endif
            if (snark && thing.clip == 0 && model.clips[0].frameCount > 1)
            {
                // (Its legs going, at the clip's own rate.)
                const std::uint32_t whole = static_cast<std::uint32_t>(model.clips[0].frameCount - 1) << 8;
                thing.frame = static_cast<std::uint32_t>(Global::drawClock() * model.clips[0].fps / 60) % whole;
            }
            fx dir[3] = {shot.velocity[0], shot.velocity[1], shot.velocity[2]};
            // (Each its own way through its spin, by where it is in the list.)
            const std::uint32_t own = static_cast<std::uint32_t>(shotOrder_[n]) * 37u;
            if (shot.kind == kShotGrenade)
            {
                // A hand grenade (ShootTimed, TumbleThink): spinning through
                // its "toss" in the air; once it has all but stopped
                // (HlMonsters.hpp marks it so), its "roll1", as fast as it
                // rolls (its speed / 200, none below half of that).
#if HLDS_WITH(HUNGER)
                const bool rolling = (shot.sprite | 0x8000u) == 0xFFFEu; // (... or the TNT's 0x7FFE)
#else
                const bool rolling = shot.sprite == 0xFFFE;
#endif
                const int clip = model.findClip(nameHash(rolling ? "roll1" : "toss"));
                if (clip >= 0 && model.clips[clip].frameCount > 1)
                {
                    thing.clip = static_cast<std::int16_t>(clip);
                    const fx speed = fxLength(shot.velocity);
                    int rate = 256;
                    if (rolling)
                    {
                        rate = speed / (fxFromInt(200) / 256); // (speed * 256 / 200 units, in 32 bits)
                        rate = rate > 256 ? 256 : (rate < 128 ? 0 : rate);
                    }
                    const std::uint32_t whole = static_cast<std::uint32_t>(model.clips[clip].frameCount - 1) << 8;
                    thing.frame = static_cast<std::uint32_t>(
                                      ((static_cast<std::uint64_t>(Global::drawClock()) + own) * model.clips[clip].fps * rate) /
                                      (60 * 256)) %
                                  whole;
                }
                // (Facing the way it goes, flat: the clip does the turning.)
                dir[2] = 0;
            }
            for (int k = 0; k < 3; ++k)
                thing.pos[k] = shot.pos[k];
            // (Where it lies, not the middle of the box it moves as; a
            // monstermaker's snark is where its feet are: HlMonsters.hpp.)
            if (shotMovesAsBox(shot.kind))
                thing.pos[2] -= kCrouchedFeet;
            else if (shot.kind == kShotSnarkFoe)
                thing.pos[2] -= fxFromInt(4);
            if (shot.kind == kShotSatchel || snark)
                dir[2] = 0;
            else if (shot.kind == kShotMine)
            {
                for (int k = 0; k < 3; ++k)
                    thing.pos[k] -= dir[k] * 8; // (back onto the wall)
            }
            // Its forward along `dir`: yaw and pitch as the pieces have them.
            fx forward[3] = {kFxOne, 0, 0};
            const fx length = fxLength(dir);
            if (length > fxFromInt(1) / 16)
            {
                for (int k = 0; k < 3; ++k)
                    forward[k] = static_cast<fx>((static_cast<std::int64_t>(dir[k]) << kFxShift) / length);
            }
            const fx level[3] = {forward[0], forward[1], 0};
            const fx cp = fxLength(level);
            fx cy = kFxOne, sy = 0;
            if (cp > kFxOne / 64)
            {
                cy = static_cast<fx>((static_cast<std::int64_t>(forward[0]) << kFxShift) / cp);
                sy = static_cast<fx>((static_cast<std::int64_t>(forward[1]) << kFxShift) / cp);
            }
            fx sp = -forward[2];
            fx cpp = cp;
            if (shot.kind == kShotContact)
            {
                // The launcher's grenade: pointed along its flight, and
                // tumbling end over end (ShootContact: 100 to 500 degrees a
                // second; here 300).
                const std::uint16_t pitch = static_cast<std::uint16_t>(
                    fxAtan2Turns(-forward[2], cp) +
                    static_cast<std::uint16_t>((static_cast<std::uint32_t>(Global::drawClock()) + own) * 910u));
                fxSinCos(pitch, sp, cpp);
            }
#if HLDS_WITH(OPFOR)
            if (shot.kind == kShotMortar)
            {
                // A mortar's shell is built nose up: its up along its flight.
                sp = cp;
                cpp = forward[2];
            }
#endif
            // (A unit direction's parts, sines and cosines: 16-bit.)
            const fx turn[9] = {fxMulShort(cy, cpp), -sy, fxMulShort(cy, sp), fxMulShort(sy, cpp), cy, fxMulShort(sy, sp), -sp, 0, cpp};
            drawActor(thing, model, static_cast<unsigned>(m), turn, -3 - m, model.levelCount() - 1);
        }
        worldDraw.sway();
        lightOff();
    }

    void ModelDraw::lightOn()
    {
        // One light, set in view space: with the direction matrix at identity
        // the hardware takes the vector as it is given.
        MATRIX_CONTROL = GL_MODELVIEW;
        MATRIX_IDENTITY = 0;
        {
            const int *view = camera.view.m;
            int v[3];
            for (int j = 0; j < 3; ++j)
            {
                // The view's rows are 8 long: >> 15 leaves Q12; a light
                // vector is 10 bits, 1.0 = 512 (and may not quite be 1).
                const std::int64_t sum = static_cast<std::int64_t>(kLightDir[0]) * view[0 + j] +
                                         static_cast<std::int64_t>(kLightDir[1]) * view[3 + j] +
                                         static_cast<std::int64_t>(kLightDir[2]) * view[6 + j];
                v[j] = static_cast<int>(sum >> (15 + 3));
                v[j] = v[j] > 511 ? 511 : (v[j] < -511 ? -511 : v[j]);
            }
            GFX_LIGHT_VECTOR = (v[0] & 0x3FF) | ((v[1] & 0x3FF) << 10) | ((v[2] & 0x3FF) << 20);
        }
        // What a hologram's picture has added to it (glassAlpha): a pale grey,
        // the same however it is lit. (Nothing else is drawn highlighted --
        // but with night vision on, when everything is, with its table.)
        if (!worldDraw.nightVision())
        {
            NEA_ToonHighlightEnable(true);
            NEA_ToonTableFill(RGB15(5, 5, 5));
        }
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(NEA_LIGHT_0 | NEA_LIGHT_1), kCull, worldDraw.polygonMode());
    }

    // The lamp on whoever is near where its light is, as the game lights a
    // model with it (R_EntityDynamicLight): by 80 units less how far its
    // origin is from the light -- the one the light fell on, whose origin
    // it is at, the most -- and whatever the light's own strength. Most of
    // that comes from the light's way (from it to the model; the game's
    // v_direct, 0.9), the rest is everywhere; on the one the light is on,
    // there is no way, and it is all everywhere. White, and no shine.
    // In the hardware's light: kLampModelScale 256ths of the game's units
    // (its 255 a full light; ModelDraw's own a full light at 31) -- as
    // much as makes a scientist in it as much brighter as the game does
    // (tools/ref/measure.py --delta, c1a0b: the game adds 22.8 a patch of
    // picture, the port 23.4).
    ModelDraw::LampShade ModelDraw::lampShade(const ActorState &actor) const
    {
        LampShade shade;
        constexpr int kLampModelScale = 26;
        const fx d[3] = {actor.pos[0] - game.lampAt[0], actor.pos[1] - game.lampAt[1], actor.pos[2] - game.lampAt[2]};
        // (Whole units first: past 80 there is nothing to work out.)
        for (const fx c : d)
        {
            if (c >= fxFromInt(kLampRadius) || c <= -fxFromInt(kLampRadius))
                return shade;
        }
        const fx length = fxLength(d);
        const int add = kLampRadius - fxToInt(length);
        if (add <= 0)
            return shade;
        int direct = 0;
        if (length > kFxOne)
        {
            direct = add * 9 / 10;
            // Its way in view space (as lightOn sets the other's).
            const int *view = camera.view.m;
            // (Made unit once, not again for each of the three axes.)
            std::int64_t unit[3];
            for (int i = 0; i < 3; ++i)
                unit[i] = (static_cast<std::int64_t>(d[i]) << 12) / length;
            int v[3];
            for (int j = 0; j < 3; ++j)
            {
                std::int64_t sum = 0;
                for (int i = 0; i < 3; ++i)
                    sum += unit[i] * view[i * 3 + j];
                v[j] = static_cast<int>(sum >> (15 + 3));
                v[j] = v[j] > 511 ? 511 : (v[j] < -511 ? -511 : v[j]);
            }
            shade.vector = (v[0] & 0x3FF) | ((v[1] & 0x3FF) << 10) | ((v[2] & 0x3FF) << 20) | (1u << 30);
        }
        const int lit = direct * kLampModelScale / 256, all = (add - direct) * kLampModelScale / 256;
        const int c = lit > 31 ? 31 : lit, e = all > 31 ? 31 : all;
        shade.colour = c > 0 ? RGB15(c, c, c) : 0;
        shade.emission = RGB15(e, e, e);
        return shade;
    }

#if HLDS_WITH(OPFOR)
    // Night vision on a model within 400 units of the player (the game's
    // EF_BRIGHTLIGHT, a light of radius 400 at the player): light everywhere
    // on it, more the nearer -- 31 at the player, none at 400 (a 1024th
    // of 31: 400 * 31 >> 10 is 12).
    HL_TWL_CODE ModelDraw::LampShade ModelDraw::nightShade(const ActorState &actor) const
    {
        LampShade shade;
        constexpr int kNightRadius = 400;
        const fx d[3] = {actor.pos[0] - camera.pos[0], actor.pos[1] - camera.pos[1], actor.pos[2] - camera.pos[2]};
        for (const fx c : d)
        {
            if (c >= fxFromInt(kNightRadius) || c <= -fxFromInt(kNightRadius))
                return shade;
        }
        const int add = kNightRadius - fxToInt(fxLength(d));
        if (add <= 0)
            return shade;
        const int e = (add * 31) >> 10;
        shade.emission = RGB15(e, e, e);
        return shade;
    }

    // Capture the Flag's lights (the game's TE_ELIGHT, radius 128: on
    // models only): a team's colour about its stand, and about whoever
    // carries its flag -- Black Mesa's red, Opposing Force's green -- on a
    // model within 128 units, more the nearer. As night vision's, everywhere
    // on it (the picture's own light, with no way to it).
    HL_TWL_CODE ModelDraw::LampShade ModelDraw::ctfShade(const ActorState &actor) const
    {
        LampShade shade;
#if HLDS_WITH(NET)
        const NetMatch &match = netGame.match();
        constexpr int kCtfRadius = 128;
        int r = 0, g = 0, b = 0;
        for (int n = 0; n < match.ctfLightCount; ++n)
        {
            const fx *at = match.ctfLightAt[n];
            const fx d[3] = {actor.pos[0] - at[0], actor.pos[1] - at[1], actor.pos[2] - at[2]};
            bool far = false;
            for (const fx c : d)
                far = far || c >= fxFromInt(kCtfRadius) || c <= -fxFromInt(kCtfRadius);
            if (far)
                continue;
            const int add = kCtfRadius - fxToInt(fxLength(d));
            if (add <= 0)
                continue;
            // (255 and 128 of the game's: 24 and 12 of 31 at the light,
            // none at its edge -- a 128th each unit nearer.)
            const int full = (add * 24) >> 7, half = (add * 12) >> 7;
            const bool blackMesa = match.ctfLightTeam[n] == kCtfBlackMesa;
            r += blackMesa ? full : half;
            g += blackMesa ? half : full;
            b += half;
        }
        if (r + g + b != 0)
            shade.emission = RGB15(r > 31 ? 31 : r, g > 31 ? 31 : g, b > 31 ? 31 : b);
#else
        (void)actor;
#endif
        return shade;
    }

    HL_TWL_CODE ModelDraw::LampShade ModelDraw::otherShade(const ActorState &actor) const
    {
        return worldDraw.nightVision() ? nightShade(actor) : ctfShade(actor);
    }
#else
    ModelDraw::LampShade ModelDraw::nightShade(const ActorState &) const { return LampShade{}; }
    ModelDraw::LampShade ModelDraw::ctfShade(const ActorState &) const { return LampShade{}; }
    ModelDraw::LampShade ModelDraw::otherShade(const ActorState &actor) const
    {
        return worldDraw.nightVision() ? nightShade(actor) : LampShade{};
    }
#endif

    void ModelDraw::lightOff()
    {
        // As it was: the camera's matrix, no lights, the level's polygons.
        camera.apply();
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), WorldDraw::kCull, worldDraw.polygonMode());
        GFX_COLOR = 0x7FFF;
    }

    bool ModelDraw::heldMuzzle(int which, fx *out) const
    {
        const ActorState &held = game.held;
        const ModelView *model = held.active ? actorModel(game.actors, held) : nullptr;
        fx at[3];
        if (model == nullptr || !heldDrawn_ || player.state.health <= 0 || game.logic.camera >= 0 ||
            !attachmentPosed(*model, held, which, at))
            return false;
        // (Turned and placed as drawHeld has it: the model's forward, left
        // and up are the camera's, at the eye with the walk's bob. Drawn a
        // quarter the size a quarter as far, it is seen where this is.)
        for (int a = 0; a < 3; ++a)
            out[a] = camera.pos[a] +
                     static_cast<fx>((static_cast<std::int64_t>(camera.forward[a]) * player.view.bob * 2 / 5) >> 12) +
                     static_cast<fx>((static_cast<std::int64_t>(camera.forward[a]) * at[0] -
                                      static_cast<std::int64_t>(camera.right[a]) * at[1] +
                                      static_cast<std::int64_t>(camera.up[a]) * at[2]) >> 12);
        return true;
    }

    void ModelDraw::drawHeld()
    {
        const ActorState &held = game.held;
        const ModelView *model = held.active ? actorModel(game.actors, held) : nullptr;
        // (Not in a dead hand: the camera has fallen from it; nor while the
        // view is from a trigger_camera.)
        if (model == nullptr || !heldDrawn_ || player.state.health <= 0 || game.logic.camera >= 0)
            return;
        // At the eye, turned as the view is: the model's forward, left and up
        // are the camera's.
        // (... and with the walk's bob, pushed a little forward by it, as
        // the game's is.)
        ActorState at = held;
        for (int a = 0; a < 3; ++a)
            at.pos[a] = camera.pos[a] + static_cast<fx>((static_cast<std::int64_t>(camera.forward[a]) * player.view.bob * 2 / 5) >> 12);
        const fx turn[9] = {camera.forward[0], -camera.right[0], camera.up[0],
                            camera.forward[1], -camera.right[1], camera.up[1],
                            camera.forward[2], -camera.right[2], camera.up[2]};
        // In the game it has a depth range of its own, and no wall comes in
        // front of it. Here the depth is the world's: so it is drawn a
        // quarter of its size about the eye -- exactly the same picture, a
        // quarter as far away: in front of any wall the player can stand
        // against (16 units) -- through a projection whose near plane is a
        // quarter as far too, or its nearest parts would be cut by that
        // instead. (In this projection the near plane goes with the
        // translation row's z: a quarter of it is a quarter as near. Depth
        // is distance -- W-buffering -- and does not change with it.)
        constexpr int kShrink = 2;
        int projection[16];
        glGetFixed(GL_GET_MATRIX_PROJECTION, projection);
        m4x4 nearer;
        for (int k = 0; k < 16; ++k)
            nearer.m[k] = projection[k];
        nearer.m[14] = projection[14] >> kShrink;
        glMatrixMode(GL_PROJECTION);
        glPushMatrix();
        glLoadMatrix4x4(&nearer);
        glMatrixMode(GL_MODELVIEW);
        lightOn();
        drawActor(at, *model, held.model, turn, -1, heldLevel_, kShrink);
        lightOff();
        glMatrixMode(GL_PROJECTION);
        glPopMatrix(1);
        glMatrixMode(GL_MODELVIEW);
    }

    bool ModelDraw::heldBox(int *box) const
    {
        const ActorState &held = game.held;
        const ModelView *model = held.active ? actorModel(game.actors, held) : nullptr;
        if (model == nullptr || !heldDrawn_ || player.state.health <= 0 || game.logic.camera >= 0)
            return false;
        // Its box's corners: its forward is the view's, its left the view's
        // left, its up the view's up (drawHeld). What is nearer than a unit
        // is not drawn (its near plane): a corner nearer is taken there.
        const ModelHeader &header = *model->header;
        box[0] = 256;
        box[1] = 192;
        box[2] = box[3] = 0;
        for (int corner = 0; corner < 8; ++corner)
        {
            int forward = (corner & 1) ? header.maxs[0] : header.mins[0];
            forward = forward < 1 ? 1 : forward;
            const int left = (corner & 2) ? header.maxs[1] : header.mins[1];
            const int up = (corner & 4) ? header.maxs[2] : header.mins[2];
            const int x = 128 - left * 3058 / (camera.hudPixelX * forward);
            const int y = 96 - up * 3058 / (camera.hudPixel * forward);
            box[0] = x < box[0] ? x : box[0];
            box[1] = y < box[1] ? y : box[1];
            box[2] = x > box[2] ? x : box[2];
            box[3] = y > box[3] ? y : box[3];
        }
        return true;
    }
} // namespace hlrt
