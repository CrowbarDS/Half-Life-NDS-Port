// (Games between consoles: only in a program that has them, HlGameBuild.hpp.)
#include "HlGameBuild.hpp"
#if HLDS_WITH(NET)
// PROFILE's picture's work: in the front end's overlay (build.py's
// OVERLAYS), so that none of it takes a map's memory. The program calls it
// only through ProfileView.cpp's gates.

#include "render/ProfileView.hpp"

#include <nds.h>

#include <NEAMain.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Global.hpp"
#include "Guard.hpp"
#include "HlAnim.hpp"
#include "HlFullGuest.hpp"
#include "HlModel.hpp"
#include "HlRemap.hpp"
#include "HlUi.hpp"
#include "data/CardRead.hpp"
#include "render/LobbyVram.hpp"
#include "data/TextureCache.hpp"

#include "HlCharacters.hpp"

namespace hlrt
{
    namespace
    {
        using namespace hldata;

        /// A model is tens of kilobytes; one that claims to be megabytes is
        /// not one (ModelCache's bound).
        constexpr long kMostBytes = 1024 * 1024;
        /// Room left after it, for whatever the title does next.
        constexpr std::size_t kSpare = 256 * 1024;

        /// Where it stands, in view space (whole units: 128 of them a unit
        /// of the view, as the near plane has it): a little below the middle
        /// of the screen, as far off as shows all of it.
        constexpr int kAtY = -6, kAtZ = -84;
        /// How fast it turns: a whole turn in about seven seconds.
        constexpr int kTurnPerBlank = 156;

        /// The poses it is drawn in -- and, with the game, the pose with the
        /// pistol in hand -- taken from the heap only while it is open: the
        /// menus' share of the heap's margin, not the program's own memory
        /// (9 KB a DS would otherwise lose during every map).
        BoneMatrix *pose = nullptr;
        BoneMatrix *aimPose = nullptr;

        /// What they hold, the pistol (kLobbyGun): its file, its view and its
        /// skin, all or none; false without it. (A console with the game
        /// reads the game's, one sent it -- a DSi -- the one sent with the
        /// lobby: HlUi.hpp.)
        HL_FULL_CODE bool readGun(std::uint8_t *&data, ModelView *&view, NEA_Material *&skin, NEA_Palette *&colours)
        {
#ifdef HLDS_CHILD
            const std::string modelFile = global.commonPath(kProfileGunModelFile);
#else
            const std::string modelFile = global.commonPath(std::string("wpn/") + kLobbyGun + ".hmd");
#endif
            std::FILE *gun = std::fopen(modelFile.c_str(), "rb");
            if (gun == nullptr)
                return false;
            std::fseek(gun, 0, SEEK_END);
            const long bytes = std::ftell(gun);
            std::fseek(gun, 0, SEEK_SET);
            auto *block = bytes > 0 && bytes <= kMostBytes ? static_cast<std::uint8_t *>(std::malloc(static_cast<std::size_t>(bytes))) : nullptr;
            const bool whole = block != nullptr && cardRead(block, static_cast<std::size_t>(bytes), gun) == static_cast<std::size_t>(bytes);
            std::fclose(gun);
            auto *gunView = new ModelView();
            skin = nullptr;
            colours = nullptr;
            if (whole && gunView->open(block, static_cast<std::uint32_t>(bytes)) && gunView->header->atlasWidth != 0)
            {
#ifdef HLDS_CHILD
                const std::string skinFile = global.commonPath(kProfileGunSkinFile);
#else
                const std::string skinFile = global.commonPath(
                    "wpn/" + modelSkinFile(kLobbyGun, gunView->header->atlasWidth, gunView->header->atlasHeight));
#endif
                if (TextureCache::loadFile(skinFile.c_str(), false, gunView->header->atlasWidth,
                                           gunView->header->atlasHeight, 0, skin, colours))
                {
                    data = block;
                    view = gunView;
                    return true;
                }
            }
            std::free(block);
            delete gunView;
            return false;
        }
    } // namespace

    bool ProfileView::openBody(int top, int bottom, int character)
    {
        closeBody();
        // (Its skins and colours written in the blanks: nothing drawn from
        // the banks they are in comes out wrong meanwhile.)
        const lobbyVram::InBlank inBlank;
        character_ = character;
        hidden_ = false;
        const bool other = character > 0 && character < kCharacterCount;
        const std::string own = std::string("chr/") + characterFile(other ? character : 0);
        // (At its finest on a DSi, where it is there.)
        std::string modelFile = other ? own + ".hmd" : std::string(kProfileModelFile);
        std::string skinFile = other ? own + ".htx" : std::string(kProfileSkinFile);
        if (global.isDSi)
        {
            const std::string fineModel = other ? own + ".dsi.hmd" : std::string(kProfileFineModelFile);
            if (std::FILE *fine = std::fopen(global.commonPath(fineModel).c_str(), "rb"))
            {
                std::fclose(fine);
                modelFile = fineModel;
                skinFile = other ? own + ".dsi.htx" : std::string(kProfileFineSkinFile);
            }
        }
        std::FILE *file = std::fopen(global.commonPath(modelFile).c_str(), "rb");
        if (file == nullptr)
            return false;
        std::fseek(file, 0, SEEK_END);
        const long length = std::ftell(file);
        std::fseek(file, 0, SEEK_SET);
        std::uint8_t *block = nullptr;
        // (All the heap's room: its holes too. After a map the title's
        // picture, a megabyte in one piece, may have taken its top, with
        // room enough below it -- the top alone then said there was none.)
        const guard::HeapRoom room = guard::heapRoom();
        if (length > 0 && length <= kMostBytes &&
            static_cast<std::size_t>(room.top) + room.inHoles >= static_cast<std::size_t>(length) + kSpare)
            block = static_cast<std::uint8_t *>(std::malloc(static_cast<std::size_t>(length)));
        const bool got =
            block != nullptr && cardRead(block, static_cast<std::size_t>(length), file) == static_cast<std::size_t>(length);
        std::fclose(file);
        auto *view = new ModelView();
        if (!got || !view->open(block, static_cast<std::uint32_t>(length)) || view->header->atlasWidth == 0 ||
            view->header->clipCount == 0)
        {
            std::free(block);
            delete view;
            return false;
        }
        // Its skin, and the colours it came with (a 256-colour one has them
        // to lay a player's over).
        NEA_Material *material = nullptr;
        NEA_Palette *palette = nullptr;
        if (!TextureCache::loadFile(global.commonPath(skinFile).c_str(), false, view->header->atlasWidth,
                                    view->header->atlasHeight, 0, material, palette) ||
            !TextureCache::takeRemapBase(base_))
        {
            lobbyVram::settle();
            if (material != nullptr)
                NEA_MaterialDelete(material);
            lobbyVram::paletteDelete(palette);
            std::free(block);
            delete view;
            return false;
        }
        // (... the second, holding the pistol: not a DS sent the game's.)
        const int poses = fullGuest() ? 2 : 1;
        pose = static_cast<BoneMatrix *>(std::malloc(sizeof(BoneMatrix) * kModelMaxBones * poses));
        if (pose == nullptr)
        {
            lobbyVram::settle();
            NEA_MaterialDelete(material);
            lobbyVram::paletteDelete(palette);
            std::free(block);
            delete view;
            return false;
        }
        aimPose = fullGuest() ? pose + kModelMaxBones : nullptr;
        data_ = block;
        view_ = view;
        material_ = material;
        palette_ = palette;
        // Standing about, as a player does in a match with nothing to do.
        clip_ = view->findClip(nameHash("look_idle"));
        clip_ = clip_ >= 0 ? clip_ : 0;
        frame_ = 0;
        yaw_ = 0;
        since_ = Global::vblanks();
        setColoursBody(top, bottom);
        // In their hand, if there is one to have.
        aim_ = -1;
        if (fullGuest() && view->header->handBone >= 0)
            [&]() HL_FULL_CODE {
                std::uint8_t *gunData = nullptr;
                ModelView *gunView = nullptr;
                NEA_Material *gunSkin = nullptr;
                NEA_Palette *gunColours = nullptr;
                if (!readGun(gunData, gunView, gunSkin, gunColours))
                    return;
                aim_ = view->findClip(nameHash("ref_aim_onehanded"));
                gunData_ = gunData;
                gunView_ = gunView;
                gunMaterial_ = gunSkin;
                gunPalette_ = gunColours;
            }();
        ticket_ = lobbyVram::last();
        return true;
    }

    void ProfileView::setColoursBody(int top, int bottom)
    {
        if (data_ == nullptr)
            return;
        std::uint8_t base[256][3];
        for (int i = 0; i < 256; ++i)
        {
            base[i][0] = static_cast<std::uint8_t>((base_[i] & 31) << 3);
            base[i][1] = static_cast<std::uint8_t>(((base_[i] >> 5) & 31) << 3);
            base[i][2] = static_cast<std::uint8_t>(((base_[i] >> 10) & 31) << 3);
        }
        std::uint16_t colours[256];
        playerPalette(base, remapRunsOf("DM_Base"), top, bottom, colours);
        // (Written in the blanks, as its skin is: the first time into memory
        // of its own, then over it.)
        auto *palette = static_cast<NEA_Palette *>(colours_);
        if (palette != nullptr)
        {
            lobbyVram::recolour(palette, colours, 256, NEA_PAL256);
            return;
        }
        palette = NEA_PaletteCreate();
        if (palette != nullptr && !lobbyVram::palette(palette, colours, 256, NEA_PAL256))
        {
            lobbyVram::paletteDelete(palette);
            palette = nullptr;
        }
        colours_ = palette;
    }

    void ProfileView::closeBody()
    {
        // (Nothing still to be written to what is let go.)
        lobbyVram::settle();
        // (Only with one: a DS sent the game never has it.)
        if (gunView_ != nullptr)
            [&]() HL_FULL_CODE {
                NEA_MaterialDelete(static_cast<NEA_Material *>(gunMaterial_));
                lobbyVram::paletteDelete(static_cast<NEA_Palette *>(gunPalette_));
                delete static_cast<ModelView *>(gunView_);
                std::free(gunData_);
                gunData_ = nullptr;
                gunView_ = gunMaterial_ = gunPalette_ = nullptr;
            }();
        aim_ = -1;
        lobbyVram::paletteDelete(static_cast<NEA_Palette *>(colours_));
        if (material_ != nullptr)
            NEA_MaterialDelete(static_cast<NEA_Material *>(material_));
        lobbyVram::paletteDelete(static_cast<NEA_Palette *>(palette_));
        delete static_cast<ModelView *>(view_);
        std::free(data_);
        data_ = nullptr;
        view_ = material_ = palette_ = colours_ = nullptr;
        std::free(pose);
        pose = nullptr;
        aimPose = nullptr;
    }

    // (The pose worked out in here, not called: a copy of poseModel of its
    // own, so that ModelDraw's stays where it is, in its caller.)
    __attribute__((flatten)) void ProfileView::drawBody()
    {
        // (Not before its skins are all there.)
        if (data_ == nullptr || hidden_ || !lobbyVram::done(ticket_))
            return;
        const ModelView &model = *static_cast<const ModelView *>(view_);
        // On by the blanks gone by, however many frames that was.
        const std::uint32_t now = Global::vblanks();
        const int blanks = static_cast<int>(now - since_);
        since_ = now;
        bool finished = false;
        frame_ = advanceClip(model.clips[clip_], frame_, blanks * 1000 / 60, finished);
        if (finished)
            frame_ = 0;
        yaw_ = static_cast<std::uint16_t>(yaw_ + blanks * kTurnPerBlank);
        poseModel(model, clip_, frame_, pose);
        // (Only with the pistol in hand: a DSi's, sent the game.)
        if (aim_ >= 0)
            [&]() HL_FULL_CODE HL_FULL_FLAT { overlayAimPose(model, pose, aim_, 128, aimPose); }();

        // Where each of the model's axes goes in view space (Q12): its
        // forward (x) turned about its up out of the screen at first, its
        // left to the screen's right, its up the screen's up.
        fx sine, cosine;
        fxSinCos(yaw_, sine, cosine);
        const int turned[9] = {sine, 0, cosine, cosine, 0, -sine, 0, kFxOne, 0};

        NEA_MaterialUse(static_cast<const NEA_Material *>(material_));
        if (colours_ != nullptr)
            GFX_PAL_FORMAT = NEA_PaletteGetBase(static_cast<NEA_Palette *>(colours_));
        NEA_PolyFormat(31, 0, NEA_LIGHT_0, NEA_CULL_NONE, static_cast<NEA_OtherFormatEnum>(0));
        // Lit from above and in front, a little to one side, as most of the
        // game's rooms are.
        MATRIX_CONTROL = GL_MODELVIEW;
        MATRIX_IDENTITY = 0;
        GFX_LIGHT_VECTOR = static_cast<std::uint32_t>(floattov10(-0.3f) & 0x3FF) |
                           (static_cast<std::uint32_t>(floattov10(-0.75f) & 0x3FF) << 10) |
                           (static_cast<std::uint32_t>(floattov10(-0.55f) & 0x3FF) << 20);
        GFX_LIGHT_COLOR = RGB15(26, 26, 26);
        GFX_DIFFUSE_AMBIENT = RGB15(20, 20, 20) | (RGB15(13, 13, 13) << 16);
        GFX_SPECULAR_EMISSION = 0;

        auto batches = [&](const ModelView &what, const BoneMatrix *poses)
        {
        const ModelView &model = what;
        const int coarser = model.header->vertexShift;
        for (int n = 0; n < model.header->batchCount; ++n)
        {
            const ModelBatch &batch = model.batches[n];
            if (!model.batchInBody(batch, 0))
                continue;
            for (int k = 0; k < batch.boneCount; ++k)
            {
                const BoneMatrix &bone = poses[batch.bones[k]];
                // As ModelDraw does, row i where the bone's axis i goes in
                // view space. A vertex is 1/128 unit (coarser by vertexShift)
                // and the hardware reads it as Q12; a unit of the view is 128
                // units: so a vertex of 128 must come to 32 of the view's
                // Q12 -- a quarter. The bone's turn (Q14) by the model's
                // (Q12) is Q26: 16 down, less vertexShift. Normals keep
                // their length.
                m4x3 position, direction;
                for (int i = 0; i < 3; ++i)
                {
                    for (int j = 0; j < 3; ++j)
                    {
                        const int sum = bone.r[i] * turned[j] + bone.r[3 + i] * turned[3 + j] +
                                        bone.r[6 + i] * turned[6 + j]; // Q14 * Q12
                        position.m[i * 3 + j] =
                            static_cast<int>((static_cast<std::int64_t>(sum) << coarser) >> (kBoneRotShift + 2));
                        direction.m[i * 3 + j] = sum >> kBoneRotShift;
                    }
                }
                // The bone's origin (Q12 units, by Q12): to the view's Q12,
                // a 128th.
                const int at[3] = {atX_ << 5, kAtY << 5, kAtZ << 5};
                for (int j = 0; j < 3; ++j)
                {
                    const std::int64_t sum = static_cast<std::int64_t>(bone.t[0]) * turned[j] +
                                             static_cast<std::int64_t>(bone.t[1]) * turned[3 + j] +
                                             static_cast<std::int64_t>(bone.t[2]) * turned[6 + j];
                    position.m[9 + j] = at[j] + static_cast<int>(sum >> 19);
                    direction.m[9 + j] = 0;
                }
                MATRIX_CONTROL = GL_MODELVIEW;
                glLoadMatrix4x3(&direction);
                MATRIX_CONTROL = GL_POSITION;
                glLoadMatrix4x3(&position);
                MATRIX_STORE = static_cast<std::uint32_t>(kModelFirstSlot + k);
            }
            MATRIX_CONTROL = GL_MODELVIEW;
            // (Twins on one sheet: their back faces left out, as ModelDraw.)
            const bool frontOnly = (batch.flags & hldata::kModelBatchFrontOnly) != 0;
            if (frontOnly)
                NEA_PolyFormat(31, 0, NEA_LIGHT_0, NEA_CULL_FRONT, static_cast<NEA_OtherFormatEnum>(0));
            const std::uint32_t *word = model.gx + batch.gxOfs;
            for (int count = batch.gxWords; count > 0; --count)
                GFX_FIFO = *word++;
            if (frontOnly)
                NEA_PolyFormat(31, 0, NEA_LIGHT_0, NEA_CULL_NONE, static_cast<NEA_OtherFormatEnum>(0));
        }
        };
        batches(model, pose);
        // (A DSi's, sent the game: the batches' work a copy of its own.)
        if (gunView_ != nullptr)
            [&]() HL_FULL_CODE HL_FULL_FLAT {
                NEA_MaterialUse(static_cast<const NEA_Material *>(gunMaterial_));
                BoneMatrix hand = pose[model.header->handBone];
                batches(*static_cast<const ModelView *>(gunView_), &hand);
            }();
    }
} // namespace hlrt
#endif // HLDS_WITH(NET)
