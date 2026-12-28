#include "render/WorldDraw.hpp"
#include "HlGameBuild.hpp"
#include "HlFullGuest.hpp"
#include "Hot.hpp"
#include "HlBrushPlan.hpp"
#include "HlDsp.hpp"
#include "HlPolygonIds.hpp"
#include "HlDrawPlan.hpp"

#include <cstdlib>
#include <malloc.h>
#include <cstring>

#include <nds.h>

#include <NEAMain.h>

#include "DebugLog.hpp"
#include "render/EffectDraw.hpp"
#include "render/HudDraw.hpp"
#include "Global.hpp"
#include "HlGxBounds.hpp"
#include "HlLamp.hpp"
#include "HlLampGrid.hpp"
#include "HlMarkPlan.hpp"
#include "HlLampCheck.hpp"
#include "HlLampPatch.hpp"
#include "HlNightVision.hpp"
#include "HlTexture.hpp"
#include "HlPlaneMath.hpp"
#include "HlSky.hpp"
#include "game/Game.hpp"
#include "data/LevelFile.hpp"
#include "data/TextureCache.hpp"
#include "data/TextureStream.hpp"
#include "render/Camera.hpp"
#include "render/ClipLog.hpp"
#include "render/ModelDraw.hpp"
#include "render/WorldDrawParts.hpp"
#include "platform/NwSlots.hpp"

// The parts of the world renderer that do NOT run from fast memory. ARM code
// still (the file name), for the 64-bit multiplies; but what is here runs a
// few times a frame, or once a map, and the instruction cache is enough for
// it. The fast memory is 32 KB and is kept for the two loops that run
// thousands of times a frame: the walk and the emit (WorldDraw.itcm.arm.cpp).

namespace hlrt
{
    // (Here and not in WorldDraw.itcm.arm.cpp: the code that sets it up
    // runs once, and that file's code is all in fast memory.)
    WorldDraw worldDraw;

    using namespace hldata;
    using namespace worldparts;

    namespace
    {
        void lampForget();
    } // namespace


#ifdef HLDS_BOX_TEST
    // (The box test's parts, out of the walk's ITCM: the test waits for the
    // geometry engine anyway, and the walk's 32 KB are full.)
    bool WorldDraw::boxInView(const std::int16_t *box)
    {
        auto pair = [](int lo, int hi) -> std::int32_t
        { return static_cast<std::int32_t>((lo & 0xFFFF) | (static_cast<std::uint32_t>(hi) << 16)); };
        GFX_BOX_TEST = pair(box[0], box[1]);
        GFX_BOX_TEST = pair(box[2], box[3] - box[0]);
        GFX_BOX_TEST = pair(box[4] - box[1], box[5] - box[2]);
        while (GFX_STATUS & GFX_STATUS_TEST_BUSY)
        {
        }
        return (GFX_STATUS & BIT(1)) != 0;
    }

    void WorldDraw::boxTestFormat(bool on)
    {
        if (!on)
        {
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), kCull, polygonMode());
            return;
        }
        // What the test needs of the polygon format (GBATEK): far-plane
        // crossing and one-dot polygons kept, set by a begin and end with
        // nothing in them. The world's own is put back after.
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), kCull,
                       static_cast<NEA_OtherFormatEnum>(polygonMode() | NEA_RENDER_FAR_CLIPPED |
                                                        NEA_RENDER_ONEA_DOT_POLYS));
        GFX_BEGIN = 0;
        GFX_END = 0;
    }
#endif

    bool WorldDraw::create()
    {
        destroy();
        lampForget();
        const LevelView &view = level.view;
        chosenWords_ = (view.surfaceCount + 31) / 32;
        // calloc: a zero stamp never matches visFrame_, which starts at 1.
        nodeFrame_ = static_cast<std::uint16_t *>(std::calloc(view.nodeCount + 1, 2));
        leafFrame_ = static_cast<std::uint16_t *>(std::calloc(view.leafCount + 1, 2));
        chosen_ = static_cast<std::uint32_t *>(std::calloc(chosenWords_ + 1, 4));
        skipped_ = static_cast<std::uint32_t *>(std::calloc(chosenWords_ + 1, 4));
        far_ = static_cast<std::uint32_t *>(std::calloc(chosenWords_ + 1, 4));
#ifdef HLDS_BOX_TEST
        out_ = static_cast<std::uint32_t *>(std::calloc(chosenWords_ + 1, 4));
        boxes_ = static_cast<std::int16_t(*)[6]>(std::malloc(view.surfaceCount * sizeof(*boxes_) + 1));
        // (No room for them: the map is played by balls alone -- an
        // experiment does not stop a map loading.)
        boxTest_ = out_ != nullptr && boxes_ != nullptr;
        for (std::uint32_t s = 0; boxTest_ && s < view.surfaceCount; ++s)
        {
            const Surface &surface = view.surfaces[s];
            std::int16_t *box = boxes_[s];
            if (!gxStreamBounds(level.gxAt(surface), surface.gxWords, box, box + 3) ||
                !gxBoxFits(box, box + 3))
            {
                box[0] = 1; // (none: judged by the ball)
                box[3] = 0;
            }
        }
#endif
        detailKept_ = static_cast<std::uint32_t *>(std::malloc((chosenWords_ + 1) * 4));
        // (A DSi's: no map that has them fits a DS.)
        int copies = static_cast<int>(view.leafCount);
        while (isDSiMode() && copies > 0 && (view.leaves[copies - 1].flags & kLeafFar) != 0)
            --copies;
        const int copyCount = static_cast<int>(view.leafCount) - copies;
        // (No room: the map as it is near.)
        if (copyCount != 0)
            farParts_ = static_cast<FarPart *>(std::malloc(copyCount * sizeof(FarPart)));
        for (int i = copies; farParts_ != nullptr && i < static_cast<int>(view.leafCount); ++i)
        {
            const Leaf &leaf = view.leaves[i];
            const bool back = (leaf.flags & kLeafFarBack) != 0;
            if (farCount_ != 0 && farParts_[farCount_ - 1].parent == leaf.parent &&
                (farParts_[farCount_ - 1].back != 0) == back)
            {
                ++farParts_[farCount_ - 1].copies;
                continue;
            }
            FarPart &part = farParts_[farCount_++];
            part.parent = leaf.parent;
            part.branch = view.nodes[leaf.parent].children[back ? 1 : 0];
            part.copy = static_cast<std::uint16_t>(i);
            part.copies = 1;
            part.back = back ? 1 : 0;
            part.in = 0;
            part.step = 0;
        }
        if (farCount_ != 0)
            leavesKept_ = static_cast<LeafKept *>(std::malloc(kLeavesKept * sizeof(LeafKept)));
        for (int i = 0; leavesKept_ != nullptr && i < kLeavesKept; ++i)
            leavesKept_[i].leaf = -1;
#ifndef HLDS_CHILD
        // (No room, or a map cooked before its patches were in order: all of
        // them as the light changes, Game::frame.)
        if (isDSiMode() && view.lightPatchCount != 0)
        {
            const auto surfaces = static_cast<int>(view.surfaceCount);
            const std::uint32_t bytes = lights_.make(view.lightPatches, view.lightPatchCount, view.surfaces, surfaces, nullptr);
            if (bytes != 0)
                lightsBlock_ = std::malloc(bytes);
            if (lightsBlock_ != nullptr)
                lights_.make(view.lightPatches, view.lightPatchCount, view.surfaces, surfaces, lightsBlock_);
        }
#endif
        manyPlanes_ = 0xFFFF;
        for (std::uint32_t i = 0; isDSiMode() && i < view.planeCount; ++i)
            if (view.planes[i].dist == kPlaneBelowAll)
                manyPlanes_ = static_cast<std::uint16_t>(i);
        farNext_ = 0;
        farEye_[0] = farEye_[1] = farEye_[2] = 1 << 20; // (nowhere: all are looked at first)
        if (nodeFrame_ == nullptr || leafFrame_ == nullptr || chosen_ == nullptr || skipped_ == nullptr || far_ == nullptr ||
            detailKept_ == nullptr)
        {
            destroy();
            return false;
        }
        std::memset(detailKept_, 0xFF, (chosenWords_ + 1) * 4); // (all kept, to begin with)
        detailWasOn_ = false;
        camera.mapFarUnits = static_cast<int>(view.header->farUnits);
        // (Draw distance auto starts each map as far as it is seen.)
        autoFar_ = hldata::AutoDistanceState{};
        autoFar_.far = hldata::autoDistanceTop(camera.mapFarUnits);
        // (Nothing is learnt from the map's first frames, while the models
        // count whoever is behind a wall as seen: ModelDraw::forgetPoses.)
        settle_ = hldata::kHiddenLooks + 1;
        riseShare_ = 0;
        camera.drawFarUnits = settings.graphics.drawDistance == hldata::kDistanceAuto
                                  ? autoFar_.far
                                  : hldata::drawDistanceFor(settings.graphics.drawDistance, camera.mapFarUnits);
        // (Not having it is not an error: the surfaces are then written one
        // word at a time, as on a DS.) In NWRAM where the ARM9 has it
        // (NwSlots.hpp): built there faster, through the write buffer, and
        // with nothing to flush before the DMA (tools/hwtest/nwram: 449 us
        // against 1074 + 124 for a 47 KB list). Otherwise in main memory, on
        // cache lines of its own: it is flushed in pieces.
        static_assert(kListWords * 4 == 3 * 32 * 1024, "the list is NWRAM C1-C3");
        listStats_ = ListStats{};
        // (emitList is DSi code: HlFullGuest.hpp.)
        if (isDSiMode() && hldata::fullGuest())
        {
#ifndef HLDS_LIST_IN_MAIN // (an A/B build's: the list in main memory again)
            list_ = nw::useC(1, 3);
#endif
            listStats_.inNwram = list_ != nullptr;
            if (list_ == nullptr)
                list_ = static_cast<std::uint32_t *>(memalign(32, kListWords * 4));
            listStats_.on = list_ != nullptr;
        }
        // (The game's node rule costs surfaces a DS has no room for.)
        nodeSurfaces_ = isDSiMode();
        listStuck_ = false; // (each map tries the DMA afresh)
        visFrame_ = 0;
        visLeaf_ = -1;
        return true;
    }

    // Liquids sway: their textures' coordinates go through the texture
    // matrix (TextureCache asks for that), and the matrix slides them round
    // a small circle, a couple of texels across, every four seconds. In the
    // matrix a texel is 16: the hardware feeds it a sixteenth where a vertex
    // has a one. (Once a frame: not in ITCM with the rest of the drawing,
    // which runs for every node and surface.)
    HL_FULL_CODE void worldparts::sendWater(const std::uint32_t *words, const WaterGxSurface &entry, const WaterGxPoint *points)
    {
        rippleSend(words, entry, points, rippleClock(), [](std::uint32_t word) { GFX_FIFO = word; });
    }

    void WorldDraw::sway()
    {
        const auto phase = static_cast<std::uint16_t>(Global::drawClock() * 273u);
        fx sine, cosine;
        fxSinCos(phase, sine, cosine);
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        // (Water that ripples moves its corners itself, as the game's: no
        // sway over it. One way through, not two: a test at the head is
        // copied into every caller.)
        if (!level.waterRipples())
            glTranslatef32(sine << 5, cosine << 5, 0);
        glMatrixMode(GL_MODELVIEW);
    }

    void WorldDraw::destroy()
    {
        std::free(nodeFrame_);
        std::free(leafFrame_);
        std::free(chosen_);
        std::free(skipped_);
        skipped_ = nullptr;
        std::free(far_);
        far_ = nullptr;
#ifdef HLDS_BOX_TEST
        std::free(out_);
        out_ = nullptr;
        std::free(boxes_);
        boxes_ = nullptr;
#endif
        std::free(detailKept_);
        detailKept_ = nullptr;
        std::free(leavesKept_);
        leavesKept_ = nullptr;
#ifndef HLDS_CHILD
        lights_.runCount = 0;
        lights_.waiting = false;
        std::free(lightsBlock_);
        lightsBlock_ = nullptr;
#endif
        std::free(farParts_);
        farParts_ = nullptr;
        farCount_ = 0;
        if (!listStats_.inNwram)
            std::free(list_);
        list_ = nullptr; // (listStats_ kept for perf.txt: create resets it)
        brushState_ = nullptr;
        nodeFrame_ = nullptr;
        leafFrame_ = nullptr;
        chosen_ = nullptr;
        chosenWords_ = 0;
        pressure_ = 0;
        cutPasses_ = easyPasses_ = sinceRelax_ = 0;
        relaxWait_ = kRelaxWait;
        yield_ = hldata::YieldState{};
        lampHeld_ = LampHeld{};
        fogEnd_ = kNoFog;
        fogOn_ = false;
        // (Out of any liquid: what is behind everything as it was.)
        if (liquidShown_ != 0)
            NEA_ClearColorSet(behind_, 31, 63);
        liquidFog_ = liquidShown_ = 0;
    }

    void WorldDraw::markVisible(int leaf)
    {
        const LevelView &view = level.view;
        visLeaf_ = leaf;
        if (++visFrame_ == 0)
        {
            // The stamp wrapped: old stamps could now match by accident.
            std::memset(nodeFrame_, 0, view.nodeCount * 2);
            std::memset(leafFrame_, 0, view.leafCount * 2);
            visFrame_ = 1;
        }
        const std::uint16_t frame = visFrame_;

        auto stamp = [&](int visible)
        {
            leafFrame_[visible] = frame;
            // Up the tree until a node some earlier leaf already stamped.
            std::uint16_t node = view.leaves[visible].parent;
            while (node != kNoParent && nodeFrame_[node] != frame)
            {
                nodeFrame_[node] = frame;
                node = view.nodes[node].parent;
            }
        };

        const int count = view.header->visLeafCount;
        const std::int32_t ofs = view.leaves[leaf].visOfs;
        // (On a DS that reads them from the card, the row is read now.)
        const std::uint8_t *end = nullptr;
        const std::uint8_t *in = ofs < 0 ? nullptr : level.visRow(leaf, end);
        if (in == nullptr)
        {
            // No row: outside the world (or an unvised map, or a card that
            // would not give it). Everything shows, and the budget does the rest.
            for (int i = 1; i <= count; ++i)
                stamp(i);
            return;
        }

        // The BSP's own run-length rows: a non-zero byte is eight leaves, a
        // zero byte is followed by how many zero bytes it stands for.
        int index = 1; // bit 0 of the first byte is leaf 1
        while (index <= count && in < end)
        {
            const std::uint8_t bits = *in++;
            if (bits == 0)
            {
                if (in >= end)
                    break;
                index += 8 * *in++;
                continue;
            }
            for (int b = 0; b < 8 && index + b <= count; ++b)
            {
                if (bits & (1 << b))
                    stamp(index + b);
            }
            index += 8;
        }
    }

    HL_FULL_CODE void WorldDraw::farCopiesIn()
    {
        // How far off the parts are: an eighth of them a pass, for nobody
        // walks far in eight -- or all of them, where the eye was put
        // somewhere else.
        const std::int32_t eye[3] = {fxToInt(camera.pos[0]), fxToInt(camera.pos[1]), fxToInt(camera.pos[2])};
        int look = (farCount_ + 7) >> 3;
        for (int a = 0; a < 3; ++a)
        {
            const std::int32_t gone = eye[a] - farEye_[a];
            if (gone > kFarEyeJump || gone < -kFarEyeJump)
                look = farCount_;
            farEye_[a] = eye[a];
        }
        for (; look > 0; --look)
        {
            FarPart &part = farParts_[farNext_];
            farNext_ = farNext_ + 1 < farCount_ ? farNext_ + 1 : 0;
            const Leaf *const copies = level.view.leaves + part.copy;
            std::int32_t off = 0; // squared: a map is 8192 units across at the most, each way
            for (int a = 0; a < 3; ++a)
            {
                const std::int32_t d = eye[a] < copies->mins[a]   ? copies->mins[a] - eye[a]
                                       : eye[a] > copies->maxs[a] ? eye[a] - copies->maxs[a]
                                                                  : 0;
                off += d * d;
            }
            int step = 0;
            for (; step < part.copies; ++step)
            {
                const std::int32_t from = copies[step].visOfs - (part.step > step ? kFarCellMargin : 0);
                if (off <= from * from)
                    break;
            }
            part.step = static_cast<std::uint8_t>(step);
        }

        // (The tree is in main memory, and the walk alone reads it between
        // here and farCopiesOut.)
        Node *const nodes = const_cast<Node *>(level.view.nodes);
        for (int i = 0; i < farCount_; ++i)
        {
            FarPart &part = farParts_[i];
            if (part.step == 0 ||
                (part.branch >= 0 ? nodeFrame_[part.branch] : leafFrame_[-1 - part.branch]) != visFrame_)
                continue; // (near, or nothing of it can be seen)
            const int copy = part.copy + part.step - 1;
            leafFrame_[copy] = visFrame_;
            nodes[part.parent].children[part.back] = static_cast<std::int16_t>(-1 - copy);
            part.in = 1;
        }
    }

    HL_FULL_CODE void WorldDraw::farCopiesOut()
    {
        Node *const nodes = const_cast<Node *>(level.view.nodes);
        for (int i = 0; i < farCount_; ++i)
        {
            FarPart &part = farParts_[i];
            if (part.in == 0)
                continue;
            nodes[part.parent].children[part.back] = part.branch;
            part.in = 0;
        }
    }

    bool WorldDraw::brushEye(std::uint32_t index, fx *eye, std::int32_t *axes) const
    {
        const Brush &brush = level.view.brushes[index];
        const fx *pos = brushState_ != nullptr ? brushState_[index].pos : brush.origin;
        // The eye in the brush's own space: its surfaces and their planes
        // never move, the brush does.
        static const std::uint16_t kNotTurned[3] = {0, 0, 0};
        const std::uint16_t *angles = brushState_ != nullptr ? brushState_[index].angles : kNotTurned;
        const bool turned = angles[0] != 0 || angles[1] != 0 || angles[2] != 0;
        for (int a = 0; a < 3; ++a)
            eye[a] = camera.pos[a] - pos[a];
        if (turned)
        {
            // ... and turned back the way the brush is turned: by the
            // transpose of its matrix.
            anglesToAxes(angles, axes);
            const fx d[3] = {eye[0], eye[1], eye[2]};
            for (int j = 0; j < 3; ++j)
            {
                eye[j] = static_cast<fx>((static_cast<std::int64_t>(d[0]) * axes[j] +
                                          static_cast<std::int64_t>(d[1]) * axes[3 + j] +
                                          static_cast<std::int64_t>(d[2]) * axes[6 + j]) >>
                                         kNormalShift);
            }
        }
        return turned;
    }

    HL_ITCM bool WorldDraw::brushPlanes(std::uint32_t index, bool turned, const std::int32_t *axes, CullPlane *out) const
    {
        const Brush &brush = level.view.brushes[index];
        const fx *pos = brushState_ != nullptr ? brushState_[index].pos : brush.origin;
        // A point c of the brush is at pos + R c in the world: a plane
        // n.x >= d is (R^T n).c >= d - n.pos there. (n.pos: Q12 by Q12.)
        for (int p = 0; p < Camera::kPlaneCount; ++p)
        {
            const CullPlane &plane = camera.planes[p];
            const std::int64_t along = static_cast<std::int64_t>(plane.normal[0]) * pos[0] +
                                       static_cast<std::int64_t>(plane.normal[1]) * pos[1] +
                                       static_cast<std::int64_t>(plane.normal[2]) * pos[2];
            out[p].dist = plane.dist - static_cast<std::int32_t>(along >> kFxShift);
            for (int j = 0; j < 3; ++j)
            {
                std::int32_t n = plane.normal[j];
                if (turned)
                {
                    n = static_cast<std::int32_t>((static_cast<std::int64_t>(plane.normal[0]) * axes[j] +
                                                   static_cast<std::int64_t>(plane.normal[1]) * axes[3 + j] +
                                                   static_cast<std::int64_t>(plane.normal[2]) * axes[6 + j]) >>
                                                  kNormalShift);
                    if (n > kCullNormalMost || n < -kCullNormalMost)
                        return false;
                }
                out[p].normal[j] = n;
            }
        }
        return true;
    }

    void WorldDraw::brushCost(std::uint32_t index, int &polygons, int &vertices) const
    {
        const LevelView &view = level.view;
        const Model &model = view.models[view.brushes[index].model];
        fx eye[3];
        std::int32_t axes[9];
        const bool turned = brushEye(index, eye, axes);
        // (Its surfaces out of view are neither counted nor sent: drawBrush.)
        CullPlane planes[Camera::kPlaneCount];
        const bool cull = brushPlanes(index, turned, axes, planes);
        polygons = vertices = 0;
        const Surface *surface = view.surfaces + model.firstSurface;
        for (int n = model.surfaceCount; n > 0; --n, ++surface)
        {
            const std::uint32_t planeIndex = surface->planeRef & kSurfacePlaneMask;
            const fx side = planeDistance(view.planes[planeIndex], view.planeTypes[planeIndex], eye);
            if ((surface->planeRef & kSurfacePlaneBack) ? side >= 0 : side <= 0)
                continue;
            if (cull && cullSphereOutside(planes, Camera::kPlaneCount, surface->center, surface->radius))
                continue;
            polygons += surface->polygons;
            vertices += surface->vertices;
        }
    }

    namespace
    {
        /// A conveyor's belt: its picture goes the way the belt goes, so its
        /// coordinates go the other. (In the texture as it was cooked: that
        /// may be smaller than the game's.)
        void slideBelt(const TextureRef &ref, fx slid)
        {
            const fx texels =
                ref.sourceWidth != 0 ? static_cast<fx>((static_cast<std::int64_t>(slid) * ref.width) / ref.sourceWidth) : slid;
            glMatrixMode(GL_TEXTURE);
            glLoadIdentity();
            glTranslatef32(-(texels << 4), 0, 0);
            glMatrixMode(GL_MODELVIEW);
        }

        /// The lamp's light on a grate (a Cutout brush: holes, or see-through
        /// texels, in its texture), as the game lights one: made with the
        /// rest (lampPass) and kept, then sent just before the grate
        /// (drawBrush), pulled as a brush's and setting the depth where its
        /// texels are. The grate, see-through to the hardware and so drawn
        /// in the order sent, is then not drawn under it: each texel in the
        /// light is blended once, lit, over what is behind -- what is
        /// behind, farther, drawn before it. (Laid over the grate by "same
        /// depth" it was blended twice: a window see-through all over went
        /// darker in the light. tools/hwtest/lamppatch P9.) A DSi's: the
        /// light is kept in its LampReuse.
        struct LampLater
        {
            const std::uint32_t *from, *end;
            std::int32_t pull;
            std::uint16_t brush, texture;
        };
        constexpr int kLampLaterMost = 32;
        TWL_BSS LampLater lampLater[kLampLaterMost];
        int lampLaterCount = 0;

        /// Kept light sent (its room already counted): each primitive's
        /// word, then four for each corner.
        HL_TWL_CODE void lampSend(const std::uint32_t *w, const std::uint32_t *end)
        {
            while (w < end)
            {
                const std::uint32_t head = *w++;
                const int n = static_cast<int>((head >> 8) & 0xFF);
                GFX_BEGIN = head & 0xFF;
                for (int i = 0; i < n; ++i, w += 4)
                {
                    GFX_COLOR = w[0];
                    GFX_TEX_COORD = w[1];
                    GFX_VERTEX16 = w[2];
                    GFX_VERTEX16 = w[3];
                }
            }
        }
    } // namespace

#ifndef HLDS_CHILD
    bool WorldDraw::lightsChanged(std::uint64_t changed, const std::uint16_t *values)
    {
        if (lights_.runCount == 0)
            return false;
        lightValues_ = values;
        lights_.change(changed);
        return true;
    }

    void WorldDraw::lightsSettle(int word, std::uint32_t drawn)
    {
        lights_.settleWord(word, drawn, level.view.lightPatches, lightValues_, const_cast<std::uint32_t *>(level.view.gxStream));
    }
#endif

    namespace
    {
        /// The way a brush that is a sheet (kSheetThick) is thin: 0 to 2, x
        /// to z; -1 for any other brush, or one turned from how it was built.
        /// (None in a program sent to a guest: it has no room for this.)
#ifdef HLDS_CHILD
        constexpr int sheetAxis(const Brush &, bool) { return -1; }
        constexpr int sheetSurfacePull(const Brush &, int, const Surface &, std::uint8_t, const fx *, fx) { return 0; }
#else
        int sheetAxis(const Brush &brush, bool turned)
        {
            if (turned || (brush.flags & (kBrushSolid | kBrushHasPivot)) != 0)
                return -1;
            for (int a = 0; a < 3; ++a)
            {
                if (brush.maxs[a] - brush.mins[a] <= kSheetThick)
                    return a;
            }
            return -1;
        }

        /// How much nearer the eye `surface` of such a brush is drawn
        /// (sheetPull); 0 for its sides. `eye`: in the brush's own space,
        /// `side` off the surface's plane. Under the lamp two pixels: the
        /// light on the floor below is drawn nearer by one (lampPull).
        int sheetSurfacePull(const Brush &brush, int axis, const Surface &surface, std::uint8_t type, const fx *eye,
                             fx side)
        {
            if (type != axis)
                return 0;
            std::int32_t most = 0, sum = 0;
            for (int a = 0; a < 3; ++a)
            {
                std::int32_t d = surface.center[a] - fxToInt(eye[a]);
                d = d < 0 ? -d : d;
                most = d > most ? d : most;
                sum += d;
            }
            return sheetPull(side < 0 ? -side : side, most + ((sum - most) >> 1) + surface.radius,
                             brush.maxs[axis] - brush.mins[axis], game.lampLit ? 2 : 1);
        }
#endif
    } // namespace

    bool WorldDraw::drawBrush(std::uint32_t index, int polygonId)
    {
        const std::uint8_t look =
            brushState_ != nullptr && brushState_[index].look < kBrushUnseen ? brushState_[index].look : 0;
        const LevelView &view = level.view;
        const Brush &brush = view.brushes[index];
        const Model &model = view.models[brush.model];
        const fx *pos = brushState_ != nullptr ? brushState_[index].pos : brush.origin;
        fx eye[3];
        std::int32_t axes[9]; // Q30
        const bool turned = brushEye(index, eye, axes);
        // A surface out of view is not sent, as the world's is not: the
        // view's planes in the brush's own space, where its surfaces' balls
        // are (brushPlanes).
        CullPlane planes[Camera::kPlaneCount];
        const bool cull = brushPlanes(index, turned, axes, planes);

        switch (static_cast<RenderClass>(brush.renderClass))
        {
        case RenderClass::Cutout:
            // Full alpha, but the A3I5 texture makes the hardware treat the
            // polygon as see-through: without the depth-update bit the solid
            // parts of a grate would not hide what is drawn behind it later.
            NEA_PolyFormat(31, polygonId, static_cast<NEA_LightEnum>(0), kCull,
                           static_cast<NEA_OtherFormatEnum>(polygonMode() |
                                                            NEA_TRANS_DEPTH_UPDATE));
            break;
        case RenderClass::Blend:
        case RenderClass::Colour:
            NEA_PolyFormat(look != 0 ? look : brush.alpha, polygonId, static_cast<NEA_LightEnum>(0), kCull,
                           polygonMode());
            break;
        default:
            // (Solid as made; see-through if something has since said so.)
            NEA_PolyFormat(look != 0 ? look : 31, look != 0 ? polygonId : 0, static_cast<NEA_LightEnum>(0),
                           kCull, polygonMode());
            break;
        }

        // (Drawn solid as the world is: then the light a DSi lays over its
        // surfaces goes over them, as over the world's.)
        const bool solid = look == 0 && static_cast<RenderClass>(brush.renderClass) == RenderClass::Opaque;
#ifdef HLDS_LAMPCHECK_ON
        // (The check: every brush solid, in flat colours. LampCheck.hpp.)
        if (check_ >= 0)
        {
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), kCull, polygonMode());
            if (check_ == lampcheck::kPassFull && index < kCheckBrushes)
                checkBrushes_[index >> 5] |= 1u << (index & 31);
        }
#endif

        // Vertices are quarter units and positions are Q12 units: >> 10.
        const bool moved = pos[0] != 0 || pos[1] != 0 || pos[2] != 0 || turned;
        if (moved)
        {
            glPushMatrix();
            glTranslatef32(pos[0] >> 10, pos[1] >> 10, pos[2] >> 10);
            if (turned)
            {
                // The same matrix the collision uses, so that what is seen is
                // what is walked into. The hardware multiplies a ROW vector
                // by its matrices, which makes the one to load the transpose.
                // In Half-Life's axes: the swap to the hardware's is in the
                // view matrix, above this.
                m3x3 turn;
                for (int row = 0; row < 3; ++row)
                {
                    for (int column = 0; column < 3; ++column)
                        turn.m[row * 3 + column] = axes[column * 3 + row] >> (kNormalShift - 12);
                }
                glMultMatrix3x3(&turn);
            }
        }

        // Which face its '+' textures show, and -- a conveyor -- how far its
        // belt has slid.
        const bool switched = brushState_ != nullptr && brushState_[index].frame != 0;
        // (A grate's light, made by lampPass: just before the grate. A
        // DSi's, in its memory.)
        if (lampLaterCount > 0 && look == 0 && static_cast<RenderClass>(brush.renderClass) == RenderClass::Cutout)
        {
            [&]() HL_TWL_CODE
            {
                bool sent = false;
                for (int n = 0; n < lampLaterCount; ++n)
                {
                    const LampLater &l = lampLater[n];
                    if (l.brush != index)
                        continue;
                    if (!sent)
                        NEA_PolyFormat(31, kIdLamp, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE,
                                       static_cast<NEA_OtherFormatEnum>(polygonMode() | NEA_TRANS_DEPTH_UPDATE));
                    sent = true;
                    textureCache.use(textureCache.shown(l.texture, switched));
                    projectionPull(l.pull);
                    lampSend(l.from, l.end);
                    projectionBack();
                }
                if (sent)
                    NEA_PolyFormat(31, polygonId, static_cast<NEA_LightEnum>(0), kCull,
                                   static_cast<NEA_OtherFormatEnum>(polygonMode() | NEA_TRANS_DEPTH_UPDATE));
            }();
        }
        const fx slid = brushState_ != nullptr ? brushState_[index].scroll : 0;
        bool sliding = false;
        bool cutShort = false;
        const int thin = sheetAxis(brush, turned);
        std::uint32_t bound = 0xFFFFFFFEu;
        const Surface *surface = view.surfaces + model.firstSurface;
        for (int n = model.surfaceCount; n > 0; --n, ++surface)
        {
            const std::uint32_t planeIndex = surface->planeRef & kSurfacePlaneMask;
            const fx side = planeDistance(view.planes[planeIndex], view.planeTypes[planeIndex], eye);
            if ((surface->planeRef & kSurfacePlaneBack) ? side >= 0 : side <= 0)
                continue;
            if (cull && cullSphereOutside(planes, Camera::kPlaneCount, surface->center, surface->radius))
                continue;
            if (stats_.polygons + surface->polygons > nearPolygonBudget() ||
                stats_.vertices + surface->vertices > nearVertexBudget())
            {
                stats_.brushCut = true;
                cutShort = true;
                break;
            }
#ifdef HLDS_LAMPCHECK_ON
            if (check_ >= 0)
            {
                checkSurface(static_cast<std::uint32_t>(surface - view.surfaces), solid);
                stats_.polygons += surface->polygons;
                stats_.vertices += surface->vertices;
                ++stats_.surfaces;
                continue;
            }
#endif
            if (surface->texture != bound)
            {
                bound = surface->texture;
                if (bound == kNoTexture)
                    GFX_TEX_FORMAT = 0;
                else
                {
                    const unsigned picture = textureCache.shown(bound, switched);
                    noteTextureDrawn(picture);
                    textureCache.use(picture);
                }
                if (bound != kNoTexture && (view.textures[bound].flags & kTextureScroll))
                {
                    slideBelt(view.textures[bound], slid);
                    sliding = true;
                }
                else if (sliding)
                {
                    sway();
                    sliding = false;
                }
            }
            // (The light a DSi lays over it: on a brush drawn solid alone,
            // solid too, the surface pushed away under it, as the world's.)
            std::uint16_t overWords = 0;
            const std::uint32_t *over =
                solid ? level.overlayOf(static_cast<std::uint32_t>(surface - view.surfaces), overWords) : nullptr;
            // (A sheet: nearer than what it lies on. sheetPull.)
            const int nearer =
                thin >= 0 ? sheetSurfacePull(brush, thin, *surface, view.planeTypes[planeIndex], eye, side) : 0;
            if (over != nullptr || nearer != 0)
                projectionPull(over != nullptr ? nearer - kUnderPush : nearer);
            // (Its water's run, rippling, instead of its own: HlRipple.hpp.)
            const WaterGxSurface *wave = nullptr;
            const WaterGxPoint *wavePoints = nullptr;
            if (const std::uint32_t *waveWords =
                    level.waterOf(static_cast<std::uint32_t>(surface - view.surfaces), wave, wavePoints))
                sendWater(waveWords, *wave, wavePoints);
            else
            {
#ifndef HLDS_CHILD
                if (lights_.waiting)
                {
                    const auto s = static_cast<std::uint32_t>(surface - view.surfaces);
                    lightsSettle(static_cast<int>(s >> 5), 1u << (s & 31));
                }
#endif
                const std::uint32_t *word = level.gxAt(*surface);
                for (int k = surface->gxWords; k > 0; --k)
                    GFX_FIFO = *word++;
            }
            if (over != nullptr || nearer != 0)
                projectionBack();
            if (over != nullptr)
            {
                if (nearer != 0)
                    projectionPull(nearer);
                for (int k = overWords; k > 0; --k)
                    GFX_FIFO = *over++;
                if (nearer != 0)
                    projectionBack();
            }
            stats_.polygons += surface->polygons;
            stats_.vertices += surface->vertices;
            ++stats_.surfaces;
        }

        if (sliding)
            sway();
        if (moved)
            glPopMatrix(1);
        return cutShort;
    }

    namespace
    {
        // This pass's brushes, as planBrushes chose them (HlBrushPlan.hpp):
        // the solid ones near to far, the see-through ones far to near; a
        // room with more of either in view than a list holds leaves out the
        // farthest. Each with what it costs (polygons, vertices).
        constexpr int kMaxSolid = 128;
        constexpr int kMaxLater = 64;
        BrushList<kMaxSolid, true> solid;  ///< nearest first: drawn so, each that fits
        BrushList<kMaxLater, false> later; ///< farthest first: drawn so, among the effects
    } // namespace

    void WorldDraw::planBrushes()
    {
        const LevelView &view = level.view;
        const std::uint16_t frame = visFrame_;
        solid.clear();
        later.clear();
        // (What those in the close zone cost.)
        int closePolygons = 0, closeVertices = 0;

        for (std::uint32_t i = 0; i < view.brushCount; ++i)
        {
            const Brush &brush = view.brushes[i];
            const bool active = brushState_ != nullptr ? brushState_[i].active
                                                       : (brush.flags & kBrushStartsOff) == 0;
            const fx *pos = brushState_ != nullptr ? brushState_[i].pos : brush.origin;
            if (!active || brush.renderClass == static_cast<std::uint8_t>(RenderClass::Hidden) ||
                (brush.flags & kBrushInWorld) != 0)
                continue;

            // In a leaf the eye can see? A brush that roams is not asked: it
            // is wherever its track has taken it, and the view test below is
            // the only one it gets.
            const std::uint16_t *leaf = view.brushLeaves + brush.firstLeaf;
            bool visible = (brush.flags & kBrushRoams) != 0;
            for (int n = brush.leafCount; n > 0 && !visible; --n, ++leaf)
                visible = leafFrame_[*leaf] == frame;
            if (!visible)
                continue;

            // Its box, moved by however far the brush is from where it was
            // built, against the view. A brush that turns is given the box of
            // the whole circle it sweeps.
            std::int16_t mins[3], maxs[3];
            std::int32_t centre[3];
            std::int32_t reach = 0;
            const bool pivots = (brush.flags & kBrushHasPivot) != 0;
            const bool tumbles = pivots && (brush.flags & kBrushTumbles) != 0;
            if (pivots)
            {
                for (int corner = 0; corner < 8; ++corner)
                {
                    const std::int32_t x =
                        ((corner & 1) ? brush.maxs[0] : brush.mins[0]) - fxToInt(brush.origin[0]);
                    const std::int32_t y =
                        ((corner & 2) ? brush.maxs[1] : brush.mins[1]) - fxToInt(brush.origin[1]);
                    const std::int32_t z =
                        tumbles ? ((corner & 4) ? brush.maxs[2] : brush.mins[2]) -
                                      fxToInt(brush.origin[2])
                                : 0;
                    // An over-estimate, and no square root.
                    const std::int32_t far =
                        (x < 0 ? -x : x) + (y < 0 ? -y : y) + (z < 0 ? -z : z);
                    if (far > reach)
                        reach = far;
                }
            }
            for (int a = 0; a < 3; ++a)
            {
                const std::int32_t shift = fxToInt(pos[a] - brush.origin[a]);
                mins[a] = static_cast<std::int16_t>(brush.mins[a] + shift);
                maxs[a] = static_cast<std::int16_t>(brush.maxs[a] + shift);
                if (pivots && (a < 2 || tumbles))
                {
                    mins[a] = static_cast<std::int16_t>(fxToInt(pos[a]) - reach);
                    maxs[a] = static_cast<std::int16_t>(fxToInt(pos[a]) + reach);
                }
                centre[a] = (mins[a] + maxs[a]) / 2 - fxToInt(camera.pos[a]);
            }
            if (boxOutside(camera.planes, mins, maxs))
                continue;
            // (An env_render may have made it unseen, or see-through.)
            const std::uint8_t look = brushState_ != nullptr ? brushState_[i].look : 0;
            if (look == kBrushUnseen)
                continue;
            const bool opaque = brush.renderClass == static_cast<std::uint8_t>(RenderClass::Opaque) && look == 0;
            // Under pressure, the small and far are left out, as with the
            // world's surfaces (WorldDraw.hpp) -- of what is see-through only:
            // what is solid (a door, a lift) goes by its distance and the
            // room there is, and nothing else.
            if (const int detail = opaque ? 0 : detailRatio())
            {
                // (As the world's surfaces: by how far, the same however the
                // eye is turned, and never what is near.)
                std::int32_t size = 0, most = 0, sum = 0;
                for (int a = 0; a < 3; ++a)
                {
                    size = size > maxs[a] - mins[a] ? size : maxs[a] - mins[a];
                    const std::int32_t d = centre[a] < 0 ? -centre[a] : centre[a];
                    most = d > most ? d : most;
                    sum += d;
                }
                if (!detailKeeps(most + ((sum - most) >> 1), size >> 1, detail, true))
                {
                    ++stats_.dropped;
                    continue;
                }
            }

            int costPolygons = 0, costVertices = 0;
            brushCost(i, costPolygons, costVertices);
            if (costPolygons == 0)
                continue; // (nothing of it faces the eye)
            // Halved coordinates keep the squares inside 32 bits across the
            // whole map.
            const std::int32_t distance = (centre[0] >> 1) * (centre[0] >> 1) +
                                          (centre[1] >> 1) * (centre[1] >> 1) +
                                          (centre[2] >> 1) * (centre[2] >> 1);
            // (In the close zone, if its box's nearest point along the view
            // is: how far its middle is, less how far the box reaches that
            // way. Q12 by whole units.)
            std::int32_t ahead = 0, half = 0;
            for (int a = 0; a < 3; ++a)
            {
                const std::int32_t f = camera.forward[a];
                ahead += centre[a] * f;
                half += (f < 0 ? -f : f) * ((maxs[a] - mins[a]) >> 1);
            }
            const bool close = (ahead - half) >> 12 < kCloseZone;
            closePolygons += close ? costPolygons : 0;
            closeVertices += close ? costVertices : 0;
            // In its list, by distance. When the list is full, the farthest
            // is what is left out (and counted).
            const auto out = opaque ? solid.add(static_cast<std::uint16_t>(i), distance, costPolygons, costVertices)
                                    : later.add(static_cast<std::uint16_t>(i), distance, costPolygons, costVertices);
            if (out.index != 0xFFFF)
            {
                cliplog::brush(out.index, true);
                ++stats_.brushesOverflow;
                ++stats_.brushesDropped;
            }
        }

        // Set aside for them, out of what the world would have: what those
        // in the close zone cost, up to a third of the pass -- the world is
        // never left with nothing. The rest have what the world leaves:
        // scenery far off gives way before the room the eye is in. (What
        // does not fit of them is left out, nearest first kept:
        // drawBrushes.)
        brushPolygons_ = closePolygons < polygonBudget() / 3 ? closePolygons : polygonBudget() / 3;
        brushVertices_ = closeVertices < vertexBudget() / 3 ? closeVertices : vertexBudget() / 3;
        brushNear_ = brushPolygons_;
    }

    bool WorldDraw::brushSeeThrough(int i) const
    {
        if (!level.loaded() || i < 0 || static_cast<std::uint32_t>(i) >= level.view.brushCount)
            return false;
        const std::uint8_t look = brushState_ != nullptr ? brushState_[i].look : 0;
        return level.view.brushes[i].renderClass != static_cast<std::uint8_t>(RenderClass::Opaque) || look != 0;
    }

    bool WorldDraw::sightClear(const fx *from, const fx *to) const
    {
        return hldata::sightClear(game.world, from, to, [this](int brush) { return brushSeeThrough(brush); });
    }

    void WorldDraw::drawBrushes()
    {
#ifdef HLDS_LAMPCHECK_ON
        checkStats_ = stats_; // (what the check's brushes are sent against: LampCheck.hpp)
#endif
        int drawn = 0;
        lampBrushCount_ = 0;
        // Whole, or (when even their share has run out) not at all.
        // (Where the nearest left out is: the fog hides from there on, the
        // next pass -- govern. Squares of half the way, as the lists have it.)
        std::int32_t nearestCut = 0x7FFFFFFF;
        auto fits = [&](const std::int16_t *cost, std::int32_t distance)
        {
            if (stats_.polygons + cost[0] <= nearPolygonBudget() && stats_.vertices + cost[1] <= nearVertexBudget())
                return true;
            stats_.brushCut = true;
            ++stats_.brushesDropped;
            nearestCut = distance < nearestCut ? distance : nearestCut;
            return false;
        };
        // The solid ones nearest first, each that fits (HlBrushPlan.hpp).
        bool take[kMaxSolid];
        brushesThatFit(solid, nearPolygonBudget() - stats_.polygons, nearVertexBudget() - stats_.vertices, take);
        for (int n = 0; n < solid.count; ++n)
        {
            if (!take[n])
            {
                cliplog::brush(solid.index[n], true);
                stats_.brushCut = true;
                ++stats_.brushesDropped;
                nearestCut = solid.distance[n] < nearestCut ? solid.distance[n] : nearestCut;
                continue;
            }
            // (Cut short itself: the fog from where it is, as for one left
            // out -- not from the eye.)
            const bool solidShort = drawBrush(solid.index[n], 0);
            cliplog::brush(solid.index[n], solidShort);
            if (solidShort)
                nearestCut = solid.distance[n] < nearestCut ? solid.distance[n] : nearestCut;
            if (lampBrushCount_ < kMaxLampBrushes)
                lampBrushes_[lampBrushCount_++] = solid.index[n];
            ++drawn;
        }
        const int laterCount = later.count;

        // The see-through ones and the effects (EffectDraw) together, far
        // to near: both lists are in that order already. Each thing gets a
        // polygon ID of its own (HlPolygonIds.hpp: round and round; marks on
        // walls, fading models, the lamp's light and the head-up display have
        // theirs apart): the hardware will
        // not blend two polygons of the same ID over each other, which is
        // what keeps the back of a glass box from showing through its front
        // as a darker patch -- and lets a glow show through a pane.
        // (Their room was set aside before the walk -- EffectDraw::reserve
        // -- and is counted in already.)
        // (The lamp's light first: the marks and sprays lie on the wall as
        // it is lit.)
        lampPass();
        effectDraw.drawDecals();
        effectDraw.drawSprays();
        effectDraw.drawSolid();
        const int effects = effectDraw.begin();
        int k = 0, e = 0, id = 0;
        while (k < laterCount || e < effects)
        {
            id = id % kIdSeeThroughCount + kIdSeeThroughFirst;
            if (e >= effects || (k < laterCount && later.distance[k] >= effectDraw.distance(e)))
            {
                if (fits(later.cost[k], later.distance[k]))
                {
                    const bool laterShort = drawBrush(later.index[k], id);
                    cliplog::brush(later.index[k], laterShort);
                    if (laterShort)
                        nearestCut = later.distance[k] < nearestCut ? later.distance[k] : nearestCut;
                    ++drawn;
                }
                else
                    cliplog::brush(later.index[k], true);
                ++k;
            }
            else
            {
                // (Smoke may take the next number too: skipped.)
                for (int extra = effectDraw.drawItem(e++, id); extra > 0; --extra)
                    id = id % kIdSeeThroughCount + kIdSeeThroughFirst;
            }
        }
        effectDraw.end();
        stats_.brushes = drawn;
        stats_.brushCutDistance =
            nearestCut != 0x7FFFFFFF ? static_cast<int>(isqrt64(static_cast<std::uint64_t>(nearestCut))) * 2 : 0;
    }

    namespace
    {
        /// The lamp's light being built (HlLampGrid.hpp): one surface's at a
        /// time.
        LampGrid lampGrid;

        /// The surfaces the light was on the pass before (play's, not a
        /// check's): each keeps its place against newcomers and its light a
        /// little nearer edge-on, so that what the room or the angle leaves
        /// out does not go on and off from pass to pass.
        constexpr int kLampKeptMost = 32;
        std::uint32_t lampKept[kLampKeptMost];
        int lampKeptCount = 0;

        bool lampWasLit(std::uint32_t surface)
        {
            for (int k = 0; k < lampKeptCount; ++k)
            {
                if (lampKept[k] == surface)
                    return true;
            }
            return false;
        }

        /// A DSi's lamp light of the pass before, surface by surface, as it
        /// was sent: a surface whose light has not moved (the same light on
        /// the same place, as strong, on the same grid, over the same colours
        /// of its own) is sent again from there, not made again -- the making
        /// is most of the pass. Two sides, the pass before's (read, by
        /// surface: one that differs leaves the rest as they were) and this
        /// pass's (written, what was sent again copied into it), which the
        /// next pass reads. In the DSi's own memory: a DS makes its light
        /// every pass.
        struct LampReuse
        {
            static constexpr int kRecords = 64;
            /// Each primitive: a word of what it is, four for each corner
            /// (colour, texture place, two of position) -- room for the
            /// most a pass sends (HudDraw::kLampVerticesDsi, a primitive at
            /// most for each polygon).
            static constexpr int kWords = 4 * HudDraw::kLampVerticesDsi + HudDraw::kLampPolygonsDsi;
            struct Record
            {
                const Surface *surface;
                fx at[3];
                std::int32_t strength, step;
                /// What its light was made from, summed (streamSum): the
                /// surface's own colours change as its lights flicker or are
                /// switched (LightPatch writes them in place), and the light
                /// made over the old ones is not sent again.
                std::uint32_t sum;
                std::uint32_t begin, end; ///< its words
            };
            struct Side
            {
                Record record[kRecords];
                int records; ///< kept, made whole (none cut short for room)
                std::uint32_t used; ///< words
                std::uint32_t word[kWords];
            };
            Side side[2];
            int now; ///< the side this pass writes

            /// A new pass: what the last wrote is read, and the other side
            /// written afresh.
            HL_TWL_CODE void turn()
            {
                now ^= 1;
                side[now].records = 0;
                side[now].used = 0;
            }
            HL_TWL_CODE void forget()
            {
                side[0].records = side[1].records = 0;
                side[0].used = side[1].used = 0;
            }
            /// The pass before's light of `surface`, if it is as it would be
            /// made now: its record, or null.
            const Record *find(const Surface *surface, const fx *at, int strength, int step,
                               const std::uint32_t *stream, int words) const
            {
                const Side &before = side[now ^ 1];
                for (int i = 0; i < before.records; ++i)
                {
                    const Record &r = before.record[i];
                    if (r.surface != surface)
                        continue;
                    if (r.at[0] == at[0] && r.at[1] == at[1] && r.at[2] == at[2] && r.strength == strength &&
                        r.step == step && r.sum == streamSum(stream, words))
                        return &r;
                    return nullptr;
                }
                return nullptr;
            }
            /// A surface's stream (its places and colours), summed: one word
            /// changed, the sum changes.
            static std::uint32_t streamSum(const std::uint32_t *w, int words)
            {
                std::uint32_t sum = static_cast<std::uint32_t>(words);
                for (int i = 0; i < words; ++i)
                    sum = ((sum << 5) | (sum >> 27)) + w[i];
                return sum;
            }
        };
        TWL_BSS LampReuse lampReuse;

#ifdef HLDS_PROFILE
        /// What became of each surface the light was offered, a pass's
        /// (perf.txt's flips: what goes on and off while the light stays).
        enum : std::uint8_t
        {
            kChurnLit = 1,
            kChurnEdgeOn, ///< lampEdgeOn
            kChurnNear,   ///< past the nearest the pass takes
            kChurnRoom,   ///< the pass out of room before it
            kChurnOther,  ///< facing away, the light off its plane, its texture
        };
        struct Churn
        {
            std::uint16_t surface;
            std::uint8_t why;
        };
        constexpr int kChurnMost = 128;
        Churn churnNow[kChurnMost], churnLast[kChurnMost];
        int churnNowCount = 0, churnLastCount = -1; ///< -1: no pass before to hold it against
        fx churnLastAt[3];
        int churnLastStep = 0;

        void churnMark(std::uint32_t surface, std::uint8_t why)
        {
            for (int c = 0; c < churnNowCount; ++c)
            {
                if (churnNow[c].surface == surface)
                {
                    churnNow[c].why = why;
                    return;
                }
            }
            if (churnNowCount < kChurnMost)
                churnNow[churnNowCount++] = {static_cast<std::uint16_t>(surface), why};
        }

        /// This pass's held against the one before, if the light has not
        /// moved 4 units; then kept for the next.
        void churnCount(const fx *at, int step, DebugLog::Perf::LampCounts &counts)
        {
            const fx still = 4 << 12;
            if (churnLastCount >= 0 && at[0] - churnLastAt[0] < still && churnLastAt[0] - at[0] < still &&
                at[1] - churnLastAt[1] < still && churnLastAt[1] - at[1] < still && at[2] - churnLastAt[2] < still &&
                churnLastAt[2] - at[2] < still)
            {
                counts.stepChanged = step != churnLastStep ? 1 : 0;
                for (int c = 0; c < churnNowCount; ++c)
                {
                    for (int l = 0; l < churnLastCount; ++l)
                    {
                        if (churnLast[l].surface != churnNow[c].surface)
                            continue;
                        const bool now = churnNow[c].why == kChurnLit, before = churnLast[l].why == kChurnLit;
                        if (now != before)
                        {
                            const std::uint8_t dark = now ? churnLast[l].why : churnNow[c].why;
                            ++(dark == kChurnEdgeOn ? counts.flipEdgeOn
                               : dark == kChurnNear ? counts.flipNear
                               : dark == kChurnRoom ? counts.flipRoom
                                                    : counts.flipOther);
                        }
                        break;
                    }
                }
            }
            for (int c = 0; c < churnNowCount; ++c)
                churnLast[c] = churnNow[c];
            churnLastCount = churnNowCount;
            churnNowCount = 0;
            for (int k = 0; k < 3; ++k)
                churnLastAt[k] = at[k];
            churnLastStep = step;
        }
#endif

        /// Forget the light kept: a new level, or the lamp put out.
        void lampForget()
        {
            lampKeptCount = 0;
            if (isDSiMode())
                lampReuse.forget();
#ifdef HLDS_PROFILE
            churnLastCount = -1;
#endif
        }
    } // namespace

    HL_COLD_CODE void WorldDraw::lampHold() // (once a pass: Thumb, smaller)
    {
        LampHeld &h = lampHeld_;
        // (Its grid and room change at kYieldLampCoarse and kYieldLampCoarsest.)
        const auto tier = [](int level)
        { return int{level >= hldata::kYieldLampCoarse} + int{level >= hldata::kYieldLampCoarsest}; };
        if (tier(yield_.level) >= tier(h.yield) || ++h.finerFor >= kLampFinerAfter)
        {
            h.yield = yield_.level;
            h.finerFor = 0;
        }
        if (!modelDraw.strained())
        {
            h.strainFor = 0;
            h.halvedFor -= h.halvedFor != 0;
        }
        else
        {
            h.strainFor += h.strainFor < kLampStrainAfter;
            if (h.strainFor >= kLampStrainAfter || h.halvedFor != 0)
                h.halvedFor = kLampEaseAfter;
        }
    }

    void WorldDraw::lampPass()
    {
        lampLaterCount = 0;
        if (!game.lampLit)
        {
            if (lampLastPolygons_ >= 0)
                lampForget();
            lampLastPolygons_ = -1;
            return;
        }
        const DebugLog::Perf::Scope scope(DebugLog::Section::Lamp);
        DebugLog::Perf::LampCounts counts;
        // (A DSi's light of the pass before is read; this pass's written.)
        if (isDSiMode())
            lampReuse.turn();
        const std::uint32_t dividesBefore = DebugLog::Perf::dividesSoFar();
        const LevelView &view = level.view;
        // The game ADDS its lamp's light to a wall's light (R_AddDynamicLights):
        // here the lit part of each wall in the light is drawn again, in its
        // own texture, on a grid of its plane -- every 16 units (32 on a
        // DS), the same lines for every surface on it, so that two side by
        // side meet with no gap -- each point of it as bright as the game
        // makes it there (shared/HlLampGrid.hpp). Solid, by the ordinary depth test,
        // pulled toward the eye by a pixel's depth (lampPull, by the
        // projection: projectionPull): its wall is under it whichever the
        // hardware draws first, and nothing that stands in front of the wall
        // is lit with the wall's texture -- the "same depth" test passes 8
        // units either side of it, by W (tools/hwtest/lamppatch P4, P5, P8).
        // Over a DSi's own light on a surface the same: that light is solid
        // where its surface is (kUnderPush), and the lamp's is built from it.
        const bool dsi = isDSiMode();
        // (Coarser, and less of it, while the pass has no room: HlYield.hpp.)
        const int step = hldata::yieldLampStep(dsi, lampHeld_.yield);
        const int strength = lampFalloff(game.lampDistance);

        // (What a surface new to the light leaves of its room: Sender::fresh.)
        constexpr int kFreshPolygons = 16, kFreshVertices = 48;
        // What is sent: a strip of the grid's squares, or a piece of one.
        struct Sender
        {
            WorldDraw *self;
            int most, mostVertices;
            int polygons, vertices;
            /// Where what is sent is kept as well (a DSi's: LampReuse), and
            /// whether it ran out of room there.
            std::uint32_t *keep = nullptr, *keepEnd = nullptr;
            bool spilt = false;
            /// Kept only, not sent: sent whole once all of it fits (send).
            bool hold = false;
            /// What the last replay refused had (all or nothing).
            int refusedPolygons = 0, refusedVertices = 0;
            /// A replay only counted, not sent: a grate's (LampLater).
            bool defer = false;
#ifdef HLDS_PROFILE
            int outBy = 0; ///< what ran out: 1 the light's polygons, 2 its vertices, 3 the frame's
#endif

            /// A surface the light was not on the pass before: it must leave
            /// some of the light's room (kFresh*), which one already lit may
            /// use -- so that the light's cost, which moves a little with
            /// it, does not take the last surface on and off.
            bool fresh = false;

            bool fits(int p, int v)
            {
                const int spare = fresh ? kFreshPolygons : 0, spareVertices = fresh ? kFreshVertices : 0;
                if (polygons + p > most - spare || vertices + v > mostVertices - spareVertices ||
                    self->stats_.polygons + p > self->polygonBudget() || self->stats_.vertices + v > self->vertexBudget())
                {
#ifdef HLDS_PROFILE
                    outBy = polygons + p > most - spare ? 1 : vertices + v > mostVertices - spareVertices ? 2 : 3;
#endif
                    return false;
                }
                polygons += p;
                vertices += v;
                self->stats_.polygons += p;
                self->stats_.vertices += v;
                return true;
            }
            void vertex(const LampVertex &c, std::int32_t ds, std::int32_t dt)
            {
                const fx *p = c.pos;
                const std::uint32_t place =
                    (static_cast<std::uint32_t>(c.s + ds) & 0xFFFF) | (static_cast<std::uint32_t>(c.t + dt) << 16);
                // (Rounded to the nearest quarter unit, not down: a wall's
                // own points are whole quarters, and on a slanted one a point
                // rounded down is off it.)
                const std::uint32_t xy = ((static_cast<std::uint32_t>((p[1] + 512) >> 10) & 0xFFFF) << 16) |
                                         (static_cast<std::uint32_t>((p[0] + 512) >> 10) & 0xFFFF);
                const std::uint32_t z = static_cast<std::uint32_t>((p[2] + 512) >> 10) & 0xFFFF;
#ifdef HLDS_LAMPCHECK_ON
                const std::uint32_t colour = self->check_ >= 0 ? self->lampCheckColour_ : c.colour;
#else
                const std::uint32_t colour = c.colour;
#endif
                if (!hold)
                {
                    GFX_COLOR = colour;
                    GFX_TEX_COORD = place;
                    GFX_VERTEX16 = xy;
                    GFX_VERTEX16 = z;
                }
                if (keep != nullptr)
                {
                    keep[0] = colour;
                    keep[1] = place;
                    keep[2] = xy;
                    keep[3] = z;
                    keep += 4;
                }
            }
            /// A primitive of `n` corners begun, `cost` polygons.
            void open(int kind, int n, int cost)
            {
                if (!hold)
                    GFX_BEGIN = kind;
                if (keep != nullptr)
                {
                    if (keepEnd - keep < 1 + 4 * n)
                    {
                        keep = nullptr;
                        spilt = true;
                    }
                    else
                        *keep++ = static_cast<std::uint32_t>(kind | n << 8 | cost << 16);
                }
            }
            // (Neither inlined: the grid sends from many places, and a
            // copy each is a DS's memory for a DSi's keeping.)
            [[gnu::noinline]] bool strip(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
            {
                if (!fits(n / 2 - 1, n))
                    return false;
                open(GL_QUAD_STRIP, n, n / 2 - 1);
                for (int i = 0; i < n; ++i)
                    vertex(*v[i], ds, dt);
                return true;
            }
            [[gnu::noinline]] bool polygon(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
            {
                if (!fits(1, n))
                    return false;
                open(n == 4 ? GL_QUADS : GL_TRIANGLES, n, 1);
                for (int i = 0; i < n; ++i)
                    vertex(*v[i], ds, dt);
                return true;
            }
            /// What was kept, sent again if all of it fits (counted as
            /// strip and polygon count).
            HL_TWL_CODE bool replay(const std::uint32_t *w, const std::uint32_t *end)
            {
                int p = 0, v = 0;
                for (const std::uint32_t *h = w; h < end; h += 1 + 4 * ((*h >> 8) & 0xFF))
                {
                    p += static_cast<int>(*h >> 16);
                    v += static_cast<int>((*h >> 8) & 0xFF);
                }
                if (!fits(p, v))
                {
                    refusedPolygons = p;
                    refusedVertices = v;
                    return false;
                }
                if (!defer)
                    send(w, end);
                return true;
            }
            /// What was kept, sent (its room already counted).
            static void send(const std::uint32_t *w, const std::uint32_t *end) { lampSend(w, end); }
        };
        const int lampMost = (dsi ? HudDraw::kLampPolygonsDsi : HudDraw::kLampPolygonsDs) >> (lampHeld_.halvedFor != 0 ? 1 : 0);
        Sender sender{this, hldata::yieldLampRoom(lampMost, lampHeld_.yield),
                      hldata::yieldLampRoom(dsi ? HudDraw::kLampVerticesDsi : HudDraw::kLampVerticesDs, lampHeld_.yield),
                      0, 0};
        bool room = true;
        // (What a surface refused whole had made when it ran out: asked for
        // on top of what was sent, the next pass, so the room the frame
        // keeps for the light can grow to it.)
        int shortPolygons = 0, shortVertices = 0;
        unsigned bound = ~0u;
#ifdef HLDS_PROFILE
        bool edgeOnHit = false; ///< (set by lightSurface: left dark by lampEdgeOn)
        churnNowCount = 0;
        // (What became of a surface: lit if lightSurface counted it.)
        auto churnAfter = [&](std::uint32_t index, int before)
        {
            churnMark(index, counts.surfaces > before ? kChurnLit
                             : !room                  ? kChurnRoom
                             : edgeOnHit              ? kChurnEdgeOn
                                                      : kChurnOther);
            edgeOnHit = false;
        };
#endif

        // One surface, in a space where the light is at `at` and the eye at
        // `eye` (Q12 units); `was`: the light was on it the pass before;
        // `brush`: a brush's (kLampBrushPull); `grate`: a grate's brush, its
        // light kept for after it (LampLater), or -1; `sheet`: the sheet it
        // is a surface of, or null, drawn nearer itself by sheetSurfacePull.
        auto lightSurface = [&](const Surface &surface, const fx *at, const fx *eye, bool switched, bool was,
                                bool brush, int grate, const Brush *sheet)
        {
            const std::uint32_t dark = kTextureSky | kTextureLiquid | (grate >= 0 ? kTextureScroll : 0);
            if (surface.texture == kNoTexture || (view.textures[surface.texture].flags & dark))
                return;
            const std::uint32_t planeIndex = surface.planeRef & kSurfacePlaneMask;
            const Plane &plane = view.planes[planeIndex];
            const std::uint8_t type = view.planeTypes[planeIndex];
            const bool back = (surface.planeRef & kSurfacePlaneBack) != 0;
            const fx side = planeDistance(plane, type, eye);
            if (back ? side >= 0 : side <= 0)
                return; // it faces away
            const fx off = planeDistance(plane, type, at);
            if (off >= fxFromInt(kLampPatchRadius) || off <= -fxFromInt(kLampPatchRadius))
                return; // the light is too far off its plane
            // (Its normal toward the eye, Q12.)
            fx normal[3];
            for (int k = 0; k < 3; ++k)
                normal[k] = back ? -(plane.normal[k] >> 18) : (plane.normal[k] >> 18);
            const fx front = back ? -side : side;
            // Seen nearly edge-on even at its nearest (its ball's), it is
            // left dark (lampEdgeOn).
            {
                std::int64_t middle2 = 0;
                for (int k = 0; k < 3; ++k)
                {
                    const std::int64_t flat = static_cast<std::int64_t>(eye[k] - fxFromInt(surface.center[k])) -
                                              ((static_cast<std::int64_t>(normal[k]) * front) >> 12);
                    middle2 += (flat * flat) >> 12;
                }
                const std::int64_t middle = static_cast<std::int64_t>(isqrt64(static_cast<std::uint64_t>(middle2) << 12));
                if (lampEdgeOn(front, middle - fxFromInt(surface.radius), was ? kLampEdgeOnKept : kLampEdgeOn))
                {
#ifdef HLDS_PROFILE
                    edgeOnHit = true;
#endif
                    return;
                }
            }
            // How squarely the eye meets the far side of the light: from the
            // eye's height over the plane and how far along it that is -- to
            // where the light falls, and the light's reach beyond.
            fx toEye[3];
            for (int k = 0; k < 3; ++k)
                toEye[k] = eye[k] - (at[k] - static_cast<fx>((static_cast<std::int64_t>(plane.normal[k] >> 18) * off) >> 12));
            std::int64_t along2 = 0;
            for (int k = 0; k < 3; ++k)
            {
                const std::int64_t flat = toEye[k] - ((static_cast<std::int64_t>(normal[k]) * front) >> 12);
                along2 += (flat * flat) >> 12;
            }
            const std::int64_t along = static_cast<std::int64_t>(isqrt64(static_cast<std::uint64_t>(along2 < 0 ? 0 : along2) << 12)) +
                                       fxFromInt(kLampPatchRadius) - (off < 0 ? -off : off);
            const std::uint64_t whole2 = static_cast<std::uint64_t>(((static_cast<std::int64_t>(front) * front) >> 12) + ((along * along) >> 12));
            const std::int64_t whole = static_cast<std::int64_t>(isqrt64(whole2 << 12));
            const int cosine = whole > 0 ? static_cast<int>((static_cast<std::int64_t>(front) << 12) / whole) : 4096;
            // (Over the light a DSi lays over the surface, where it has one:
            // the lamp adds to that.)
            std::uint16_t overWords = 0;
            const std::uint32_t *over =
                level.overlayOf(static_cast<std::uint32_t>(&surface - view.surfaces), overWords);
            const unsigned picture = textureCache.shown(surface.texture, switched);
#ifdef HLDS_LAMPCHECK_ON
            if (check_ >= 0)
            {
                GFX_TEX_FORMAT = 0;
                lampCheckColour_ = lampcheck::surfaceColour(static_cast<std::uint32_t>(&surface - view.surfaces));
            }
            else
#endif
            if (picture != bound)
            {
                bound = picture;
                textureCache.use(picture);
            }
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, polygonMode());
            const TextureRef &ref = view.textures[surface.texture];
            const LampGridTexture texture{ref.width, ref.height, ref.sourceWidth, ref.sourceHeight};
            const LampLight light{{at[0], at[1], at[2]}, strength};
            const LampPlane lampPlane{{plane.normal[0], plane.normal[1], plane.normal[2]}, plane.dist};
            LampGridCounts made;
            ++counts.surfaces;
            const std::int32_t pull = lampcheck::pull(
                lampPull(cosine) + (brush ? kLampBrushPull : 0) +
                (sheet != nullptr ? sheetSurfacePull(*sheet, sheetAxis(*sheet, false), surface, type, eye, side) : 0));
            projectionPull(pull);
            const std::uint32_t *stream = over != nullptr ? over : level.gxAt(surface);
            const int streamWords = over != nullptr ? overWords : surface.gxWords;
            sender.fresh = dsi && !was;
            // A DSi's light is kept, and sent again from there while it has
            // not moved (LampReuse), or made into it: true. In the DSi's
            // memory.
            const auto kept = [&]() HL_TWL_CODE -> bool
            {
                LampReuse &reuse = lampReuse;
#ifdef HLDS_LAMPCHECK_ON
                const bool reusing = dsi && check_ < 0; // (a check's colours are not play's)
#else
                const bool reusing = dsi;
#endif
                LampReuse::Side &now = reuse.side[reuse.now];
                const LampReuse::Record *was =
                    reusing ? reuse.find(&surface, at, strength, step, stream, streamWords) : nullptr;
                if (was != nullptr)
                {
                    // As the pass before made it.
                    const std::uint32_t *const words = reuse.side[reuse.now ^ 1].word;
                    const std::uint32_t *const from = words + was->begin, *const end = words + was->end;
#ifdef HLDS_LAMPREUSE_CHECK
                    const int replayPolygons = sender.polygons, replayVertices = sender.vertices;
                    const int replayFramePolygons = stats_.polygons, replayFrameVertices = stats_.vertices;
#endif
                    sender.defer = grate >= 0;
                    room = sender.replay(from, end);
                    sender.defer = false;
#ifdef HLDS_LAMPREUSE_CHECK
                    // (A check build's: made again as if nothing were kept,
                    // only kept aside, and held against what was sent.)
                    if (room)
                    {
                        static TWL_BSS std::uint32_t fresh[LampReuse::kWords];
                        const int afterPolygons = sender.polygons, afterVertices = sender.vertices;
                        const int afterFramePolygons = stats_.polygons, afterFrameVertices = stats_.vertices;
                        sender.polygons = replayPolygons;
                        sender.vertices = replayVertices;
                        stats_.polygons = replayFramePolygons;
                        stats_.vertices = replayFrameVertices;
                        sender.keep = fresh;
                        sender.keepEnd = fresh + LampReuse::kWords;
                        sender.spilt = false;
                        sender.hold = true;
                        LampGridCounts again;
                        const bool whole = lampGrid.build(stream, streamWords, normal, lampPlane, light, texture,
                                                          step, sender, &again) &&
                                           !sender.spilt;
                        const auto made = static_cast<std::uint32_t>(sender.keep - fresh);
                        if (whole && (made != static_cast<std::uint32_t>(end - from) ||
                                      std::memcmp(fresh, from, made * 4) != 0))
                            ++counts.reuseWrong;
                        sender.hold = false;
                        sender.keep = nullptr;
                        sender.polygons = afterPolygons;
                        sender.vertices = afterVertices;
                        stats_.polygons = afterFramePolygons;
                        stats_.vertices = afterFrameVertices;
                    }
#endif
                    if (room && grate >= 0 && lampLaterCount < kLampLaterMost)
                        lampLater[lampLaterCount++] = {from, end, pull, static_cast<std::uint16_t>(grate),
                                                       surface.texture};
                    if (room)
                    {
                        ++counts.reused;
                        // (Kept for the next pass: into this pass's side.)
                        const auto length = static_cast<std::uint32_t>(end - from);
                        if (now.records < LampReuse::kRecords && now.used + length <= LampReuse::kWords)
                        {
                            std::memcpy(now.word + now.used, from, length * 4);
                            LampReuse::Record &r = now.record[now.records++];
                            r = *was;
                            r.begin = now.used;
                            r.end = now.used + length;
                            now.used += length;
                        }
                    }
                    else
                    {
                        shortPolygons = sender.refusedPolygons;
                        shortVertices = sender.refusedVertices;
                        --counts.surfaces;
                    }
                    return true;
                }
                if (dsi && now.records < LampReuse::kRecords)
                {
                    // A DSi's is made into what is kept, and sent only if
                    // all of it fits: a surface is lit whole or not at all,
                    // so the one at the end of the room is not cut somewhere
                    // new each pass. (A DS, with no room to keep it, sends it
                    // as it is made.)
                    std::uint32_t *const from = now.word + now.used;
                    sender.keep = from;
                    sender.keepEnd = now.word + LampReuse::kWords;
                    sender.spilt = false;
                    sender.hold = true;
                    const int polygonsBefore = sender.polygons, verticesBefore = sender.vertices;
                    const int framePolygons = stats_.polygons, frameVertices = stats_.vertices;
                    room = lampGrid.build(stream, streamWords, normal, lampPlane, light, texture, step, sender, &made);
                    room = room && !sender.spilt;
                    sender.hold = false;
                    if (room)
                    {
                        if (grate < 0)
                            Sender::send(from, sender.keep);
                        else if (lampLaterCount < kLampLaterMost)
                            lampLater[lampLaterCount++] = {from, sender.keep, pull,
                                                           static_cast<std::uint16_t>(grate), surface.texture};
                        LampReuse::Record &r = now.record[now.records++];
                        // (A check's is not play's to send again.)
                        r.surface = reusing ? &surface : nullptr;
                        r.at[0] = at[0];
                        r.at[1] = at[1];
                        r.at[2] = at[2];
                        r.strength = strength;
                        r.step = step;
                        r.sum = LampReuse::streamSum(stream, streamWords);
                        r.begin = now.used;
                        r.end = static_cast<std::uint32_t>(sender.keep - now.word);
                        now.used = r.end;
                    }
                    else
                    {
                        shortPolygons = sender.polygons - polygonsBefore;
                        shortVertices = sender.vertices - verticesBefore;
                        sender.polygons = polygonsBefore;
                        sender.vertices = verticesBefore;
                        stats_.polygons = framePolygons;
                        stats_.vertices = frameVertices;
                        --counts.surfaces;
                        made = LampGridCounts{};
                    }
                    sender.keep = nullptr;
                    return true;
                }
                return false;
            };
            // (Else made and sent as it is made, as a DS's. One call of the
            // builder each way: it is long, and each call is a copy of it.)
            if (!dsi || !kept())
                room = lampGrid.build(stream, streamWords, normal, lampPlane, light, texture, step, sender, &made);
            (void)grate;
            projectionBack();
            counts.triangles += made.polygons;
            counts.pieces += made.cells + made.pieces;
        };
        // Whether a ball (whole units) is within the light's reach.
        auto near = [&](const std::int32_t *centre, std::int32_t radius, const fx *at)
        {
            std::int64_t square = 0;
            for (int k = 0; k < 3; ++k)
            {
                const std::int64_t d = centre[k] - fxToInt(at[k]);
                square += d * d;
            }
            const std::int64_t reach = radius + kLampPatchRadius;
            return square < reach * reach;
        };

        // The light and the eye brought into solid brush `n`'s own space,
        // as drawBrush brings the eye; false if it is out of the light's
        // reach. `axes` (Q30) is set when it is turned.
        static const std::uint16_t kNotTurned[3] = {0, 0, 0};
        auto brushSpace = [&](int n, fx *at, fx *eye, std::int32_t *axes, bool &turned)
        {
            const std::uint32_t index = lampBrushes_[n];
            const Brush &brush = view.brushes[index];
            const fx *pos = brushState_ != nullptr ? brushState_[index].pos : brush.origin;
            std::int32_t centre[3];
            std::int32_t reach = 0;
            for (int a = 0; a < 3; ++a)
            {
                centre[a] = (brush.mins[a] + brush.maxs[a]) / 2 + fxToInt(pos[a] - brush.origin[a]);
                reach += (brush.maxs[a] - brush.mins[a]) / 2;
            }
            if (!near(centre, reach, game.lampAt))
                return false;
            const std::uint16_t *angles = brushState_ != nullptr ? brushState_[index].angles : kNotTurned;
            turned = angles[0] != 0 || angles[1] != 0 || angles[2] != 0;
            for (int k = 0; k < 3; ++k)
            {
                at[k] = game.lampAt[k] - pos[k];
                eye[k] = camera.pos[k] - pos[k];
            }
            if (turned)
            {
                anglesToAxes(angles, axes);
                for (fx *vector : {at, eye})
                {
                    const fx d[3] = {vector[0], vector[1], vector[2]};
                    for (int j = 0; j < 3; ++j)
                    {
                        vector[j] = static_cast<fx>((static_cast<std::int64_t>(d[0]) * axes[j] +
                                                     static_cast<std::int64_t>(d[1]) * axes[3 + j] +
                                                     static_cast<std::int64_t>(d[2]) * axes[6 + j]) >>
                                                    kNormalShift);
                    }
                }
            }
            return true;
        };

        // The surfaces drawn this pass near the light, the world's and the
        // solid brushes' together: the nearest to it first (the one it
        // falls on before the walls beside), so that a light out of room
        // loses the edges of the corner it is in, not its middle -- and
        // what lies on a lit surface (a sheet of paper on a table) is lit
        // straight after it: the light of the one under it, pulled toward
        // the eye, would cover it otherwise. (A brush's surface in the
        // brush's own space: inside the tram, the whole of it is near.) One
        // the light was on the pass before counts as 16 units nearer: a
        // newcomer must be well nearer to take its room, so the room's end
        // does not move from one to another and back as the light sways.
        camera.apply();
        constexpr int kNearMost = kLampKeptMost;
        constexpr fx kKeptAhead = 16 << 12;
        std::uint32_t nearIndex[kNearMost];
        fx nearOff[kNearMost];
        std::int8_t nearBrush[kNearMost]; ///< into lampBrushes_; -1: the world's
        bool nearWas[kNearMost];
        int nearCount = 0;
        auto offer = [&](std::uint32_t index, const fx *at, int brushAt)
        {
            const Surface &surface = view.surfaces[index];
            const std::int32_t centre[3] = {surface.center[0], surface.center[1], surface.center[2]};
            if (!near(centre, surface.radius, at))
                return;
#ifdef HLDS_PROFILE
            churnMark(index, kChurnNear); // (until it is taken)
#endif
            const std::uint32_t planeIndex = surface.planeRef & kSurfacePlaneMask;
            fx off = planeDistance(view.planes[planeIndex], view.planeTypes[planeIndex], at);
            off = off < 0 ? -off : off;
            const bool was = lampWasLit(index);
            if (was)
                off -= kKeptAhead;
            // (A brush's goes before the world's as far off: one lying on
            // the floor is lit with it, and its light, pulled more, is the
            // one seen -- not left out when the room ends between them.)
            int place = nearCount < kNearMost ? nearCount++ : kNearMost;
            while (place > 0 && (nearOff[place - 1] > off || (brushAt >= 0 && nearBrush[place - 1] < 0 &&
                                                               nearOff[place - 1] == off)))
            {
                if (place < kNearMost)
                {
                    nearIndex[place] = nearIndex[place - 1];
                    nearOff[place] = nearOff[place - 1];
                    nearBrush[place] = nearBrush[place - 1];
                    nearWas[place] = nearWas[place - 1];
                }
                --place;
            }
            if (place < kNearMost)
            {
                nearIndex[place] = index;
                nearOff[place] = off;
                nearBrush[place] = static_cast<std::int8_t>(brushAt);
                nearWas[place] = was;
            }
        };
        for (std::uint32_t w = 0; w < chosenWords_; ++w)
        {
            std::uint32_t bits = chosen_[w];
            while (bits != 0)
            {
                const int b = __builtin_ctz(bits);
                bits &= bits - 1;
                // (Not the grates that are part of the world: their light
                // would show in their holes.)
                const std::uint16_t texture = view.surfaces[(w << 5) + b].texture;
                // (Nor what has several planes: small things joined, far copies.)
                const std::uint16_t plane = view.surfaces[(w << 5) + b].planeRef & kSurfacePlaneMask;
                if (texture != kNoTexture && (view.textures[texture].flags & kTextureA3I5) == 0 &&
                    view.planes[plane].dist != kPlaneBelowAll)
                    offer((w << 5) + b, game.lampAt, -1);
            }
        }
        // A DSi's grates (the see-through list's Cutout brushes, as the game
        // lights its "solid" ones): after the solid brushes, their light
        // kept for after each (LampLater). (Not a check's: its brushes are
        // flat colours.)
#ifdef HLDS_LAMPCHECK_ON
        const bool grates = dsi && check_ < 0;
#else
        const bool grates = dsi;
#endif
        for (int k = 0; grates && k < later.count && lampBrushCount_ < kMaxLampBrushes; ++k)
        {
            const std::uint32_t index = later.index[k];
            if (view.brushes[index].renderClass == static_cast<std::uint8_t>(RenderClass::Cutout) &&
                (brushState_ == nullptr || brushState_[index].look == 0))
                lampBrushes_[lampBrushCount_++] = static_cast<std::uint16_t>(index);
        }
        static_assert(kMaxLampBrushes <= 127, "nearBrush holds a brush's place");
        for (int n = 0; n < lampBrushCount_; ++n)
        {
            fx at[3], eye[3];
            std::int32_t axes[9];
            bool turned = false;
            if (!brushSpace(n, at, eye, axes, turned))
                continue;
            const Model &model = view.models[view.brushes[lampBrushes_[n]].model];
            for (int k = 0; k < model.surfaceCount; ++k)
                offer(model.firstSurface + k, at, n);
        }

        int brushLit = 0; ///< (for the lamp check's log)
        std::uint32_t litNow[kNearMost];
        int litNowCount = 0;
        int i = 0;
        // (Once one is refused, a DSi still tries those the light was on
        // the pass before -- each lit whole or not at all -- so that one
        // newcomer refused does not put out those after it; a DS, which
        // sends as it makes, stops.)
        bool full = false;
        for (; i < nearCount; ++i)
        {
            full = full || !room;
            if (full && !dsi)
                break;
            if (full && !nearWas[i])
            {
#ifdef HLDS_PROFILE
                churnMark(nearIndex[i], kChurnRoom);
#endif
                continue;
            }
            room = true;
            const Surface &surface = view.surfaces[nearIndex[i]];
            const int surfacesBefore = counts.surfaces;
            if (nearBrush[i] < 0)
            {
                lightSurface(surface, game.lampAt, camera.pos, false, nearWas[i], false, -1, nullptr);
#ifdef HLDS_PROFILE
                churnAfter(nearIndex[i], surfacesBefore);
#endif
                if (counts.surfaces > surfacesBefore)
                    litNow[litNowCount++] = nearIndex[i];
                continue;
            }
            const std::uint32_t index = lampBrushes_[nearBrush[i]];
            fx at[3], eye[3];
            std::int32_t axes[9];
            bool turned = false;
            brushSpace(nearBrush[i], at, eye, axes, turned);
            const fx *pos = brushState_ != nullptr ? brushState_[index].pos : view.brushes[index].origin;
            const bool moved = pos[0] != 0 || pos[1] != 0 || pos[2] != 0 || turned;
            if (moved)
            {
                glPushMatrix();
                glTranslatef32(pos[0] >> 10, pos[1] >> 10, pos[2] >> 10);
                if (turned)
                {
                    m3x3 turn;
                    for (int row = 0; row < 3; ++row)
                    {
                        for (int column = 0; column < 3; ++column)
                            turn.m[row * 3 + column] = axes[column * 3 + row] >> (kNormalShift - 12);
                    }
                    glMultMatrix3x3(&turn);
                }
            }
            // (A grate's is made only: sent after it. A conveyor's slides
            // with its belt.)
            const bool grate = view.brushes[index].renderClass == static_cast<std::uint8_t>(RenderClass::Cutout);
            const bool belt = !grate && brushState_ != nullptr && surface.texture != kNoTexture &&
                              (view.textures[surface.texture].flags & kTextureScroll);
            if (belt)
                slideBelt(view.textures[surface.texture], brushState_[index].scroll);
            lightSurface(surface, at, eye, brushState_ != nullptr && brushState_[index].frame != 0, nearWas[i], true,
                         grate ? static_cast<int>(index) : -1,
                         sheetAxis(view.brushes[index], turned) >= 0 ? &view.brushes[index] : nullptr);
            if (belt)
                sway();
            brushLit += counts.surfaces - surfacesBefore;
#ifdef HLDS_PROFILE
            churnAfter(nearIndex[i], surfacesBefore);
#endif
            if (counts.surfaces > surfacesBefore)
                litNow[litNowCount++] = nearIndex[i];
            if (moved)
                glPopMatrix(1);
        }
        room = room && !full;
#ifdef HLDS_PROFILE
        for (; i < nearCount; ++i)
            churnMark(nearIndex[i], kChurnRoom);
        churnCount(game.lampAt, step, counts);
#else
        (void)i;
#endif
#ifdef HLDS_LAMPCHECK_ON
        if (check_ < 0)
#endif
        {
            for (int k = 0; k < litNowCount; ++k)
                lampKept[k] = litNow[k];
            lampKeptCount = litNowCount;
        }

#ifdef HLDS_LAMPCHECK_ON
        if (check_ == lampcheck::kPassLampOver)
        {
            checkLampNote_.surfaces = counts.surfaces;
            checkLampNote_.brushSurfaces = brushLit;
            checkLampNote_.brushes = lampBrushCount_;
            checkLampNote_.polygons = sender.polygons;
            checkLampNote_.most = hldata::yieldLampRoom(lampMost, lampHeld_.yield);
            checkLampNote_.full = !room;
        }
#else
        (void)brushLit;
#endif
        lampLastPolygons_ = sender.polygons + shortPolygons;
        lampLastVertices_ = sender.vertices + shortVertices;
        // (On a coarser grid: what the finer one would have cost more -- a
        // step finer is about four times the squares -- no more than its
        // room. What coming down a step needs: HlYield.hpp.)
        if (yield_.level == hldata::kYieldLampCoarse || yield_.level == hldata::kYieldLampCoarsest)
        {
            const int finer = sender.polygons * 3;
            const int room = lampMost - sender.polygons;
            yieldGave(finer < room ? finer : (room > 0 ? room : 0));
        }
        counts.polygons = sender.polygons;
        counts.vertices = sender.vertices;
        counts.divides = DebugLog::Perf::dividesSoFar() - dividesBefore;
#ifdef HLDS_PROFILE
        if (!room)
            ++(sender.outBy == 1 ? counts.outPolygons : sender.outBy == 2 ? counts.outVertices : counts.outFrame);
        counts.halved = lampHeld_.halvedFor != 0 ? 1 : 0;
#endif
#ifdef HLDS_LAMPCHECK_ON
        if (check_ < 0)
#endif
        DebugLog::Perf::noteLamp(counts);
        GFX_TEX_FORMAT = 0;
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), kCull, polygonMode());
    }

#ifdef HLDS_LAMPCHECK_ON
    void WorldDraw::checkSurface(std::uint32_t index, bool overlay)
    {
        if (check_ == lampcheck::kPassLamp)
            return; // (the lamp's light alone)
        const Surface &surface = level.view.surfaces[index];
        const std::uint16_t colour = check_ == lampcheck::kPassLampOver
                                         ? hldata::lampcheck::colourOf(hldata::lampcheck::kIdWorldFlat)
                                         : lampcheck::surfaceColour(index);
        // (The light a DSi lays over it, and the surface pushed under that,
        // as play sends them: the lamp meets that depth.)
        std::uint16_t overWords = 0;
        const std::uint32_t *over = overlay ? level.overlayOf(index, overWords) : nullptr;
        if (over != nullptr)
            projectionPull(-kUnderPush);
        lampcheck::send(level.gxAt(surface), surface.gxWords, colour);
        if (over != nullptr)
        {
            projectionBack();
            lampcheck::send(over, overWords, colour);
        }
    }

    void WorldDraw::checkDraw(int pass)
    {
        if (!level.loaded() || chosen_ == nullptr)
            return;
        const WorldStats saved = stats_;
        const int lastPolygons = lampLastPolygons_, lastVertices = lampLastVertices_;
        check_ = pass;
        GFX_TEX_FORMAT = 0;
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), kCull, polygonMode());
        const LevelView &view = level.view;

        // The sky and the world's surfaces this pass drew (emit's).
        const int leaf = stats_.leaf;
        if (pass != lampcheck::kPassLamp && view.header->skyTexture != 0 && leaf >= 0 &&
            (view.leaves[leaf].flags & kLeafSeesSky))
            drawSky();
        if (pass != lampcheck::kPassLamp)
        {
            for (std::uint32_t w = 0; w < chosenWords_; ++w)
            {
                std::uint32_t bits = chosen_[w];
                while (bits != 0)
                {
                    const int b = __builtin_ctz(bits);
                    bits &= bits - 1;
                    checkSurface((w << 5) + b, true);
                }
            }
        }
        if (pass == lampcheck::kPassFull)
            std::memset(checkBrushes_, 0, sizeof(checkBrushes_));

        // The solid brushes as drawBrushes took them: against what it had
        // left, which the lamp then has too.
        stats_ = checkStats_;
        bool take[kMaxSolid];
        brushesThatFit(solid, nearPolygonBudget() - stats_.polygons, nearVertexBudget() - stats_.vertices, take);
        lampBrushCount_ = 0;
        for (int n = 0; n < solid.count; ++n)
        {
            if (!take[n])
                continue;
            drawBrush(solid.index[n], 0);
            if (lampBrushCount_ < kMaxLampBrushes)
                lampBrushes_[lampBrushCount_++] = solid.index[n];
        }
        if (pass == lampcheck::kPassLamp || pass == lampcheck::kPassLampOver)
            lampPass();
        // ... and the see-through ones, solid, all of them: the liquids'
        // tops among them.
        if (pass == lampcheck::kPassFull)
        {
            for (int k = 0; k < later.count; ++k)
            {
                stats_.polygons = stats_.vertices = 0;
                drawBrush(later.index[k], 0);
            }
        }

        stats_ = saved;
        lampLastPolygons_ = lastPolygons;
        lampLastVertices_ = lastVertices;
        check_ = -1;
        GFX_TEX_FORMAT = 0;
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), kCull, polygonMode());
    }
#endif

    HL_ITCM bool WorldDraw::ballVisible(const std::int16_t *centre, int radius, bool anyDistance) const
    {
        if (!level.loaded() || leafFrame_ == nullptr)
            return false;
        // (The view first: most of what is asked about is behind the eye or
        // beside it, and the way down the tree to a leaf is long and all of
        // it in main memory. `anyDistance`: past the far end of the view too
        // -- an enemy is drawn there, and the fog has it.)
        if (sphereOutside(camera.planes, centre, radius, anyDistance ? Camera::kPlaneCount - 1 : Camera::kPlaneCount))
            return false;
        const int leaf = leavesKept_ != nullptr ? keptLeaf(centre) : leafAt(centre);
        // In solid (leaf 0) it cannot be judged by leaf: an actor standing
        // half in a wall is still drawn if the view test lets it be.
        return leaf == 0 || leafFrame_[leaf] == visFrame_;
    }

    HL_FULL_CODE int WorldDraw::keptLeaf(const std::int16_t *at) const
    {
        LeafKept &kept = leavesKept_[static_cast<unsigned>(at[0] * 7 + at[1] * 61 + at[2] * 241) % kLeavesKept];
        if (kept.leaf < 0 || kept.at[0] != at[0] || kept.at[1] != at[1] || kept.at[2] != at[2])
        {
            for (int a = 0; a < 3; ++a)
                kept.at[a] = at[a];
            kept.leaf = static_cast<std::int16_t>(leafAt(at));
        }
        return kept.leaf;
    }

    int WorldDraw::leafAt(const std::int16_t *at) const
    {
        if (!level.loaded())
            return -1;
        const fx p[3] = {fxFromInt(at[0]), fxFromInt(at[1]), fxFromInt(at[2])};
        return findLeaf(level.view, p);
    }

    bool WorldDraw::ballVisibleIn(int leaf, const std::int16_t *centre, int radius) const
    {
        if (leaf < 0 || !level.loaded() || leafFrame_ == nullptr)
            return false;
        if (leaf != 0 && leafFrame_[leaf] != visFrame_)
            return false;
        return !sphereOutside(camera.planes, centre, radius, Camera::kPlaneCount);
    }

    bool WorldDraw::spend(int polygons, int vertices)
    {
        if (stats_.polygons + polygons > polygonBudget() || stats_.vertices + vertices > vertexBudget())
            return false;
        stats_.polygons += polygons;
        stats_.vertices += vertices;
        return true;
    }

    // (Thumb: once a pass, and the Download Play child is short of room.)
    HL_COLD_CODE int WorldDraw::drawSky()
    {
        // A box round the eye, one picture a side, that has to come out
        // BEHIND the whole world. Depth here is distance (W-buffering), so
        // the box is simply made big: its sides are further away than
        // anything the walk lets through (Camera::kFarUnits). That puts it
        // beyond the hardware's far plane too, which would clip it away; so
        // it is drawn through a projection whose z is the same everywhere,
        // less than nothing by a 32nd of the way to its sides: no point is
        // past the far plane, and what is nearer than that, or behind the
        // eye, is cut there, while its depth stays its distance. (Nothing on
        // the screen is so near: a side's nearest is its middle, and the
        // screen's corner makes that no less than half.) The sides go as
        // tiles, those on the screen only (HlSky.hpp says why): no tile the
        // usual view meets comes to that plane. The projection is read back
        // because it is NEA's.
        const LevelView &view = level.view;
        const unsigned first = view.header->skyTexture - 1u;

        int projection[16];
        glGetFixed(GL_GET_MATRIX_PROJECTION, projection);
        m4x4 flat;
        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
                flat.m[row * 4 + column] = projection[row * 4 + column];
            flat.m[row * 4 + 2] = 0;
        }
        // (32 to a unit: the vertices' four, times the view matrix's eight.)
        constexpr int kSkyUnits = Camera::kFarUnits * 3 / 2;
        flat.m[3 * 4 + 2] = -(kSkyUnits / 32) * 32;
        glMatrixMode(GL_PROJECTION);
        glPushMatrix();
        glLoadMatrix4x4(&flat);
        glMatrixMode(GL_MODELVIEW);
        glPushMatrix();
        glTranslatef32(camera.pos[0] >> 10, camera.pos[1] >> 10, camera.pos[2] >> 10);
        // The box is built 64 units to a side from the eye (what fits a
        // vertex) and scaled to half as far again as the cull distance.
        constexpr int kSkyScale = (kSkyUnits / 64) << 12;
        glScalef32(kSkyScale, kSkyScale, kSkyScale);
        // (Not in the player's fog, nor in a cut's: cuts come and go from
        // one frame to the next, and the whole sky went with them.)
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE,
                       liquidFog_ != 0 ? polygonMode()
#if HLDS_WITH(OPFOR)
                                         : static_cast<NEA_OtherFormatEnum>(kPolygonMode | nightMode_));
#else
                                         : kPolygonMode);
#endif

        constexpr int kHalf = 64 << 2; // 64 units, in vertex units
        constexpr int kTile = 2 * kHalf / hldata::kSkyTiles;
        int sent = 0;
        for (int side = 0; side < 6; ++side)
        {
            // The game's own table of which picture goes on which side: the
            // second and third are the other way round from their names.
            static const std::uint8_t kPicture[6] = {0, 2, 1, 3, 4, 5};
            const std::uint32_t seen = hldata::skyTilesSeen(side, camera.planes);
            if (seen == 0)
                continue;
            // (A tile's part of the picture, 12.4: a DSi may have those round
            // the horizon twice as fine, useFinerTextures.)
            const int texels = view.textures[first + kPicture[side]].width * (16 / hldata::kSkyTiles);
            const NEA_Material *material = textureCache.material(first + kPicture[side]);
#ifdef HLDS_LAMPCHECK_ON
            if (check_ >= 0)
            {
                // (The check: flat, the sky's own colour.)
                GFX_TEX_FORMAT = 0;
                GFX_COLOR = hldata::lampcheck::colourOf(check_ == lampcheck::kPassLampOver ? hldata::lampcheck::kIdWorldFlat
                                                                                         : hldata::lampcheck::kIdSky);
            }
            else
            {
#endif
            if (material == nullptr)
                continue;
            NEA_MaterialUse(material);
            // (Cut by every side of the screen: white as a clip keeps it.)
            GFX_COLOR = global.clipWhite;
#ifdef HLDS_LAMPCHECK_ON
            }
#endif
            glBegin(GL_QUADS);
            for (int tile = 0; tile < hldata::kSkyTiles * hldata::kSkyTiles; ++tile)
            {
                const int row = tile / hldata::kSkyTiles, column = tile % hldata::kSkyTiles;
                if ((seen & hldata::skyTileBit(row, column)) == 0)
                    continue;
                ++sent;
                static const std::uint8_t kCorner[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
                for (const std::uint8_t (&corner)[2] : kCorner)
                {
                    const int across = column + corner[0];
                    const int up = row + corner[1];
                    int v[3];
                    hldata::skyPoint(side, across * kTile - kHalf, up * kTile - kHalf, kHalf, v);
                    // s runs across the picture, t up it: the picture's own
                    // rows run down.
                    const int s = across * texels;
                    const int t = (hldata::kSkyTiles - up) * texels;
                    GFX_TEX_COORD = TEXTURE_PACK(s, t);
                    glVertex3v16(static_cast<v16>(v[0]), static_cast<v16>(v[1]), static_cast<v16>(v[2]));
                }
            }
            glEnd();
        }

        glPopMatrix(1);
        glMatrixMode(GL_PROJECTION);
        glPopMatrix(1);
        glMatrixMode(GL_MODELVIEW);
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), kCull, polygonMode());
        return sent;
    }


#if HLDS_WITH(OPFOR)
    // Night vision's light (the game's EF_BRIGHTLIGHT round the player, which
    // the console has no light for on its walls): a green light amplifier
    // (shared/HlNightVision.hpp). In toon shading a texel is drawn times the
    // table's entry at its vertex's red: entries of green only keep the
    // texel's green, brighter where it is dark. One table for the frame: a
    // hologram's pale grey (ModelDraw::lightOn) waits until it is off, and
    // is drawn green through this one meanwhile.
    HL_TWL_CODE void WorldDraw::nightVisionToon()
    {
        static constinit TWL_DATA const hldata::NightGainTable kGain;
        NEA_ToonHighlightEnable(false);
        NEA_ToonTableSet(kGain.entry);
    }

    // ... and its fog: the light the game adds near the player, a pale
    // green most at the eye and none from 400 units on (a band of 512 units
    // from the eye: applyFog's narrowest).
    HL_TWL_CODE void WorldDraw::nightFog()
    {
        constexpr int kBand = 512, kShift = 10;
        GFX_CONTROL = (GFX_CONTROL & ~(15 << 8)) | GL_FOG | (kShift << 8);
        GFX_FOG_COLOR = hldata::kNightLiftColour | (31 << 16);
        GFX_FOG_OFFSET = 0;
        std::uint8_t table[32];
        hldata::nightFogTable(kBand, table);
        for (int i = 0; i < 32; ++i)
            GFX_FOG_TABLE[i] = table[i];
    }
#endif

    // The eye in a liquid: its fog, as the game's GL renderer lays it --
    // the liquid's colour from the eye on, as thick as its texture says
    // (HlFog.hpp liquidFogTable), over the sky too; and what is behind
    // everything in that colour. Out of it, what is behind everything is
    // as it was (fogTake's).
    void WorldDraw::liquidFog()
    {
        if (liquidFog_ != liquidShown_)
        {
            if (liquidFog_ != 0)
            {
                liquidShift_ = static_cast<std::uint8_t>(hldata::liquidFogTable(hldata::liquidFogDensity(liquidFog_),
                                                                               liquidTable_));
                NEA_ClearColorSet(hldata::liquidFogColour(liquidFog_), 31, 63);
            }
            else
            {
                NEA_ClearColorSet(behind_, 31, 63);
            }
            liquidShown_ = liquidFog_;
        }
        if (liquidFog_ == 0)
            return;
        GFX_CONTROL = (GFX_CONTROL & ~(15 << 8)) | GL_FOG | (liquidShift_ << 8);
        GFX_FOG_COLOR = hldata::liquidFogColour(liquidFog_) | (31 << 16);
        GFX_FOG_OFFSET = 0;
        for (int i = 0; i < 32; ++i)
            GFX_FOG_TABLE[i] = liquidTable_[i];
    }

    void WorldDraw::applyFog()
    {
        liquidFog_ = level.loaded() ? hldata::liquidFogAt(game.world, level.view.header, camera.pos) : 0;
        liquidFog();
#if HLDS_WITH(OPFOR)
        nightMode_ = hudDraw.nightVision() ? NEA_TOON_HIGHLIGHT_SHADING : 0;
        // (Night vision's light near by is the hardware's fog: none of it
        // while the player has a fog, or the liquid's.)
        nightFog_ = nightMode_ != 0 && !fogOn_ && liquidFog_ == 0;
        if (nightMode_ != 0)
            nightVisionToon();
        if (nightFog_)
        {
            nightFog();
            return;
        }
#endif
        if (liquidFog_ != 0)
            return;
        if (!fogOn_)
        {
            NEA_FogDisable();
            return;
        }
        // In the player's colour (which what is behind everything is too:
        // govern()).
        const std::uint16_t colour = kFogColour[settings.graphics.fogColour < kFogColours ? settings.graphics.fogColour : 0];
        // The hardware's fog goes by depth, in steps: with the depth buffer
        // holding distance (W), one of its units is kFogUnit of the map's.
        // Its table of 32 densities covers a band of 512 of those units, or
        // 1024, 2048, 4096; before the band there is none, past it the
        // last of the table. A straight ramp over the widest band that is
        // not more than the far half of what can be seen, ending where the
        // fog is to be whole.
        constexpr int kFogUnit = 16;
        int shift = 10;
        int band = 512;
        while (shift > 7 && band * 2 <= fogEnd_ / 2)
        {
            band *= 2;
            --shift;
        }
        int offset = (fogEnd_ - band) / kFogUnit;
        offset = offset < 0 ? 0 : (offset > 0x7FFF ? 0x7FFF : offset);
        GFX_CONTROL = (GFX_CONTROL & ~(15 << 8)) | GL_FOG | (shift << 8);
        GFX_FOG_COLOR = colour | (31 << 16);
        GFX_FOG_OFFSET = offset;
        // (The first entry has to be none: the hardware's rule.)
        // As solid at its far end as the player has it, coming on slowly
        // (shared/HlFog.hpp).
        std::uint8_t table[32];
        fogTable(fogStrength_, table, fogSolid_);
        for (int i = 0; i < 32; ++i)
            GFX_FOG_TABLE[i] = table[i];
    }

    void WorldDraw::govern(bool overflow, bool underflow, int lines, bool slow)
    {
        sparePaceStep(pace_, slow);

        // Pressure: up after a few passes on end that ran out of room, down
        // after a couple of seconds of passes that had room for everything.
        // (If it has to go straight back up, it is let down less readily
        // the next time: a view on the edge is not to flicker.)
        ++sinceRelax_;
        // (... and, a long while with none going back up, readily again: a
        // view that was on the edge once does not hold the pressure up for
        // the rest of the map.)
        if (++sinceRise_ >= 1800)
        {
            sinceRise_ = 0;
            if (relaxWait_ > kRelaxWait)
                relaxWait_ /= 2;
        }
        // What is only there to look better gives way first, a step for each
        // pass cut (HlYield.hpp); World detail's pressure only once all of it
        // has.
        // (Not in the frames just after a load, which say what is not so.)
        const bool settling = settle_ > 0;
        if (settling)
            --settle_;
        const bool yielded = !settling && stepYield(overflow, underflow || lines < hldata::kBudgetLowLines);
        if (!settling)
            stepAutoDistance(overflow, yielded);
        const int share = modelPolygons_ + brushPolygons_ + lampPolygons_;
        if (settling)
        {
            cutPasses_ = easyPasses_ = 0;
        }
        else if (stats_.budgetHit || stats_.brushCut)
        {
            easyPasses_ = 0;
            if (yielded)
                cutPasses_ = 0;
            else if (++cutPasses_ >= 3)
            {
                cutPasses_ = 0;
                if (pressure_ < hldata::kPressureMost)
                {
                    ++pressure_;
                    riseShare_ = share;
                    sinceRise_ = 0;
                    if (sinceRelax_ < 600 && relaxWait_ < kRelaxWaitMost)
                        relaxWait_ *= 2;
                }
            }
        }
        else
        {
            cutPasses_ = 0;
            // (Room for what is being left out as well: otherwise letting
            // it back in would only cut the view again.)
            const bool room =
                stats_.polygons + stats_.droppedPolygons < polygonBudget() * 15 / 16 &&
                stats_.vertices + stats_.droppedVertices < vertexBudget() * 15 / 16;
            if (pressure_ > 0 && room)
            {
                const bool fast = riseShare_ > 0 && share + hldata::kAutoShareDrop <= riseShare_ &&
                                  yieldSpare_ >= hldata::kAutoFastSpare;
                if (++easyPasses_ >= (fast ? kFastRelax : relaxWait_))
                {
                    easyPasses_ = 0;
                    sinceRelax_ = 0;
                    if (--pressure_ == 0)
                        riseShare_ = 0;
                }
            }
            else
            {
                easyPasses_ = 0;
            }
        }
        // The fog: whole a little short of where the view is cut off. In at
        // once -- the same pass a cut is made (draw) -- out slowly; with
        // nothing cut off it goes out until it is no fog at all.
        fogTake(false);

        // The budget the hardware's word leaves the next pass (budgetStep).
        BudgetReport report;
        report.overflow = overflow;
        report.underflow = underflow;
        report.lines = lines;
        report.hwPolygons = stats_.hwPolygons;
        report.hwVertices = stats_.hwVertices;
        report.polygons = stats_.polygons;
        report.vertices = stats_.vertices;
        report.spareQuarters = pace_.quarters;
        budgetStep(budget_, report);
    }
} // namespace hlrt
