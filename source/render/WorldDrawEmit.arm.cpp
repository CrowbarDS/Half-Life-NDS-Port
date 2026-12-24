// The world's draw list sent to the geometry engine, and the frame's world
// drawn: what WorldDraw::walk (WorldDraw.itcm.arm.cpp, in ITCM) has chosen.
// In main memory: the instruction cache profiler (tools/icache_rank.py) found
// these miss little for what ITCM they would take -- about 30 us a frame out
// of it, where the AI's and the traces' own misses cost several times that.
#include "HlFullGuest.hpp"
#include "render/HudDraw.hpp"
#include "render/WorldDraw.hpp"

#include "render/EffectDraw.hpp"
#include "render/ModelDraw.hpp"

#include "Global.hpp"

#include <cstdlib>
#include <cstring>

#include <nds.h>

#include <NEAMain.h>

#include "DebugLog.hpp"
#include "HlPlaneMath.hpp"
#include "HlPolygonIds.hpp"
#include "data/LevelFile.hpp"
#include "data/TextureCache.hpp"
#include "data/TextureStream.hpp"
#include "render/Camera.hpp"
#include "render/WaterWobble.hpp"
#include "render/WorldDrawParts.hpp"

namespace hlrt
{

    using namespace hldata;
    using namespace worldparts;

    namespace
    {
        /// Start the DSi's own DMA feeding `words` words to the geometry
        /// engine, as fast as it asks for them, and come straight back. (As
        /// NEA's NEA_DisplayListDrawNDMA_GFX_FIFO does it, which waits.)
        /// `block` words a request (emitList's choice). A list in NWRAM is
        /// not cached: only the write buffer is to be emptied into it.
        inline void feed(const std::uint32_t *from, std::uint32_t words, std::uint32_t block, bool nwram)
        {
            if (nwram)
                CP15_DrainWriteBuffer();
            else
                DC_FlushRange(from, words * 4);
            REG_NDMA_SRC(0) = reinterpret_cast<std::uint32_t>(from);
            REG_NDMA_DEST(0) = reinterpret_cast<std::uint32_t>(&GFX_FIFO);
            REG_NDMA_LENGTH(0) = words;
            REG_NDMA_BLENGTH(0) = block;
            REG_NDMA_CR(0) = NDMA_ENABLE | NDMA_START_FIFO | NDMA_SRC_INC | NDMA_DST_FIX;
        }

        /// Wait for the DMA to have given the geometry engine all it was
        /// handed. False -- the DMA stopped -- if it has not within two
        /// frames: on a DSi it has been seen never to (in melonDS, c0a0d's
        /// tram stopped by the window, now and then), and a wait for ever is
        /// the whole game stopped. A frame drawn short is the price instead.
        inline bool listDone()
        {
            const std::uint32_t from = Global::vblanks();
            while (ndmaBusy(0))
            {
                if (Global::vblanks() - from >= 2)
                {
                    REG_NDMA_CR(0) = 0;
                    return false;
                }
            }
            return true;
        }
    } // namespace

    // (A DSi's alone: list_ is never made on a DS, nor on a DS sent the game.)
    HL_FULL_CODE void WorldDraw::emitList()
    {
#ifndef HLDS_CHILD // (a guest has no card to write perf.txt on)
        const std::uint64_t began = systemCounterGetTicks();
        std::uint32_t wrapped = 0; // words sent before a wrap
#endif
        const bool nwram = listStats_.inNwram;
        const LevelView &view = level.view;
        std::uint32_t bound = 0xFFFFFFFFu;
        const std::uint32_t solidFormat = NEA_PolyFormatGet();
        const std::uint32_t grateBits = NEA_TRANS_DEPTH_UPDATE | POLY_ID(kIdSeeThroughFirst);
        // (Of a surface with several planes, what looks away: kept, it would
        // take the room in the hardware that the walk counted as free.)
        constexpr std::uint32_t kBacksOut = static_cast<std::uint32_t>(NEA_CULL_NONE) ^ static_cast<std::uint32_t>(NEA_CULL_BACK);
        std::uint32_t grate = 0, format = solidFormat;
        // `sent` .. `at` is put together but not yet handed over. It is
        // handed over whenever the DMA has finished with the piece before:
        // the geometry engine is being fed while the rest is put together.
        std::uint32_t *at = list_;
        const std::uint32_t *sent = list_;
        const std::uint32_t *const end = list_ + kListWords;
        constexpr int kPiece = 512; // words worth starting the DMA for
        // Words a request. 112: as fast as the geometry engine takes a list
        // like this one; 16 feeds it 54% slower (tools/hwtest/ndma, on a
        // DSi). While the picture wobbles, 16: commands the engine takes at
        // once, fed 112 at a time, held the bus so long that the wobble's
        // DMA missed most lines (tools/hwtest/fxprobe); 16 kept them all.
        constexpr std::uint32_t kFastBlock = 112, kWobbleBlock = 16;
        const std::uint32_t block = waterWobble.scrolling() ? kWobbleBlock : kFastBlock;

        // The near surfaces, then the far (THE ORDER, WorldDraw.hpp).
        for (int tier = 0; tier < 2; ++tier)
        for (std::uint32_t w = 0; w < chosenWords_; ++w)
        {
            std::uint32_t bits = tier == 0 ? chosen_[w] & ~far_[w] : far_[w];
            while (bits != 0)
            {
                const int b = __builtin_ctz(bits);
                bits &= bits - 1;
                const Surface &surface = view.surfaces[(w << 5) + b];
                // (The light a DSi lays over it, if any: after it, solid, the
                // surface pushed away under it -- kUnderPush.)
                std::uint16_t overWords = 0;
                const std::uint32_t *over = level.overlayOf(static_cast<std::uint32_t>((w << 5) + b), overWords);
                // (Its water's run, rippling, instead of its own: HlRipple.hpp.)
                const WaterGxSurface *wave = nullptr;
                const WaterGxPoint *wavePoints = nullptr;
                const std::uint32_t *waveWords =
                    level.waterOf(static_cast<std::uint32_t>((w << 5) + b), wave, wavePoints);
                const std::uint32_t own = waveWords != nullptr ? wave->words : surface.gxWords;
                const std::uint32_t need = own + 8u + (over != nullptr ? overWords + 10u : 0u);
                if (at + need > end)
                {
                    // No room left (it does not happen: see kListWords): all
                    // of it goes, and the list is begun again.
                    if (!listDone())
                    {
                        listStuck_ = true;
                        return;
                    }
                    if (at != sent)
                        feed(sent, static_cast<std::uint32_t>(at - sent), block, nwram);
                    if (!listDone())
                    {
                        listStuck_ = true;
                        return;
                    }
#ifndef HLDS_CHILD
                    wrapped += static_cast<std::uint32_t>(at - list_);
                    ++listStats_.wraps;
#endif
                    at = list_;
                    sent = list_;
                    if (need > static_cast<std::uint32_t>(kListWords))
                        continue;
                }
                if (surface.texture != bound)
                {
                    // What NEA_MaterialUse writes to registers, as commands.
                    bound = surface.texture;
                    // (A grate that is part of the world -- kBrushInWorld:
                    // see-through to the hardware, so with its depth kept,
                    // as a Cutout brush's is.)
                    const bool holes = bound != kNoTexture && (view.textures[bound].flags & kTextureA3I5) != 0;
                    grate = holes ? grateBits : 0u;
                    static constexpr std::uint32_t kPlain[2] = {0, 0};
                    const std::uint32_t *bind = kPlain;
                    if (bound != kNoTexture) // (a far copy's: its corners' colours alone)
                    {
                        const unsigned picture = textureCache.shown(bound);
                        noteTextureDrawn(picture);
                        bind = textureCache.bind(picture);
                    }
                    *at++ = FIFO_COMMAND_PACK(FIFO_PAL_FORMAT, FIFO_COLOR, FIFO_TEX_FORMAT, FIFO_NOP);
                    *at++ = bind[1];
                    *at++ = 0x7FFF;
                    *at++ = bind[0];
                }
                const std::uint32_t now = (solidFormat | grate) ^ (surface.planeRef == manyPlanes_ ? kBacksOut : 0u);
                if (now != format)
                {
                    format = now;
                    *at++ = FIFO_POLY_FORMAT;
                    *at++ = now;
                }
                if (over != nullptr)
                    at = projectionPullWords(at, -kUnderPush);
                if (waveWords != nullptr)
                    at = rippleCopy(at, waveWords, *wave, wavePoints, rippleClock());
                else
                {
                    std::memcpy(at, level.gxAt(surface), surface.gxWords * 4u);
                    at += surface.gxWords;
                }
                if (over != nullptr)
                {
                    at = projectionBackWords(at);
                    std::memcpy(at, over, overWords * 4u);
                    at += overWords;
                }
                if (at - sent >= kPiece && !ndmaBusy(0))
                {
                    feed(sent, static_cast<std::uint32_t>(at - sent), block, nwram);
                    sent = at;
                }
            }
        }
        if (format != solidFormat)
        {
            *at++ = FIFO_POLY_FORMAT; // (`need` counts it)
            *at++ = solidFormat;
        }
        if (at != sent)
        {
            if (!listDone())
            {
                listStuck_ = true;
                return;
            }
            feed(sent, static_cast<std::uint32_t>(at - sent), block, nwram);
        }
        listSent_ = true;
#ifndef HLDS_CHILD
        const std::uint32_t words = wrapped + static_cast<std::uint32_t>(at - list_);
        ++listStats_.passes;
        listStats_.words += words;
        if (words > listStats_.most)
            listStats_.most = words;
        listStats_.ticks += systemCounterGetTicks() - began;
#endif
    }

    void WorldDraw::finishList()
    {
        if (!listSent_)
            return;
        // Nothing else may be written to the geometry engine until the last
        // of the list has gone in.
        if (!listDone())
            listStuck_ = true;
        listSent_ = false;
    }

    void WorldDraw::emit()
    {
        // On a DSi, by display list -- with its DSP in use too: what jams a
        // DMA to the geometry engine is the DSP fetching through its own bus
        // (NEA's notes on its display lists), and the game's DSP is only
        // ever given words through the ARM9's port, which does not
        // (tools/hwtest/dsp_bus: none in thousands of frames, even during
        // the DMA).)
        if (list_ != nullptr && !listStuck_)
        {
            emitList();
            return;
        }
        const LevelView &view = level.view;
        // Surfaces are stored sorted by texture, so walking the bits in order
        // changes texture as seldom as it can: the near ones, then the far
        // (THE ORDER, WorldDraw.hpp).
        std::uint32_t bound = 0xFFFFFFFFu;

        for (int tier = 0; tier < 2; ++tier)
        for (std::uint32_t w = 0; w < chosenWords_; ++w)
        {
            std::uint32_t bits = tier == 0 ? chosen_[w] & ~far_[w] : far_[w];
            while (bits != 0)
            {
                const int b = __builtin_ctz(bits);
                bits &= bits - 1;
                const Surface &surface = view.surfaces[(w << 5) + b];
                if (surface.texture != bound)
                {
                    bound = surface.texture;
                    // Textures not on the card are baked light alone,
                    // textures streamed and not in memory yet are flattened.
                    if (bound != kNoTexture)
                    {
                        const unsigned picture = textureCache.shown(bound);
                        noteTextureDrawn(picture);
                        textureCache.use(picture);
                    }
                    else
                        GFX_TEX_FORMAT = 0; // (a far copy's: its corners' colours alone)
                }
                // (The light a DSi lays over it, as emitList sends it.)
                std::uint16_t overWords = 0;
                const std::uint32_t *over = level.overlayOf(static_cast<std::uint32_t>((w << 5) + b), overWords);
                if (over != nullptr)
                    projectionPull(-kUnderPush);
                const WaterGxSurface *wave = nullptr;
                const WaterGxPoint *wavePoints = nullptr;
                if (const std::uint32_t *waveWords =
                        level.waterOf(static_cast<std::uint32_t>((w << 5) + b), wave, wavePoints))
                    sendWater(waveWords, *wave, wavePoints);
                else
                {
                    const std::uint32_t *word = level.gxAt(surface);
                    // The FIFO takes packed command words as they are; a
                    // write simply waits while it is full.
                    for (int n = surface.gxWords; n > 0; --n)
                        GFX_FIFO = *word++;
                }
                if (over != nullptr)
                {
                    projectionBack();
                    for (int n = overWords; n > 0; --n)
                        GFX_FIFO = *over++;
                }
            }
        }
    }

    void WorldDraw::draw()
    {
        if (!level.loaded() || chosen_ == nullptr)
            return;
        stats_.budgetHit = false;
        stats_.brushCut = false;
        stats_.brushCutDistance = 0;
        stats_.surfacesCut = 0;
        stats_.cutPolygons = 0;
        stats_.brushesDropped = 0;
        stats_.brushesOverflow = 0;
        stats_.yieldLevel = yield_.level;
        stats_.yieldFreed = 0;
        stats_.overlaySkipped = 0;
        const int leaf = findLeaf(level.view, camera.pos);
        stats_.leaf = leaf;
        if (leaf != visLeaf_)
            markVisible(leaf);
        {
            const int contents = leaf >= 0 ? level.view.leaves[leaf].contents : kContentsEmpty;
            hideFlags_ = contents <= kContentsWater && contents >= kContentsLava ? 0 : kSurfaceUnderLiquid;
        }

        // The sky, behind everything, where any of it can be seen from here.
        const bool sky = level.view.header->skyTexture != 0 && leaf >= 0 &&
                         (level.view.leaves[leaf].flags & kLeafSeesSky);
        const int skyTiles = sky ? drawSky() : 0;

        textureCache.frame();
        sway();
        {
            const DebugLog::Perf::Scope scope(DebugLog::Section::Walk);
            modelDraw.plan(modelPolygons_, modelVertices_);
            const int planned = modelPolygons_;
            // (The sky's tiles count too, with what cutting them to the
            // screen adds: the hardware keeps every one.)
            modelPolygons_ += skyTiles;
            modelVertices_ += skyTiles * kSkyTileVertices;
            // (What is only seen -- sprites, beams, bursts -- is costed
            // with the models: the world has what both leave.)
            effectDraw.gather(modelPolygons_, modelVertices_);
            // (... and room for the lamp's light: as much as it lit the pass
            // before and a little more -- all it may have, the pass it comes on.)
            lampPolygons_ = lampVertices_ = 0;
            if (hudDraw.lampAlight())
            {
                const bool dsi = isDSiMode();
                lampHold();
                const int mostPolygons = hldata::yieldLampRoom(
                    (dsi ? HudDraw::kLampPolygonsDsi : HudDraw::kLampPolygonsDs) >> (lampHeld_.halvedFor != 0 ? 1 : 0),
                    lampHeld_.yield);
                const int mostVertices =
                    hldata::yieldLampRoom(dsi ? HudDraw::kLampVerticesDsi : HudDraw::kLampVerticesDs, lampHeld_.yield);
                lampPolygons_ = lampLastPolygons_ < 0 ? mostPolygons : lampLastPolygons_ + 24;
                lampVertices_ = lampLastPolygons_ < 0 ? mostVertices : lampLastVertices_ + 64;
                lampPolygons_ = lampPolygons_ > mostPolygons ? mostPolygons : lampPolygons_;
                lampVertices_ = lampVertices_ > mostVertices ? mostVertices : lampVertices_;
            }
            // (... and the marks and small things there are: nothing, with
            // none.)
            effectDraw.reserve(modelPolygons_, modelVertices_);
            // (What of the models' share is the models' and what the
            // effects': a profiling build's split of what was counted.)
            stats_.modelsCounted = planned - modelDraw.heldCounted();
            stats_.restCounted = modelPolygons_ - planned;
            planBrushes();
            {
                // (The tree alone, without the planning above: what
                // culling changes.)
                const DebugLog::Perf::Scope tree(DebugLog::Section::Tree);
                // (Asked here: theirs is a DSi's code.)
                if (farCount_ != 0)
                    farCopiesIn();
                walk();
                if (farCount_ != 0)
                    farCopiesOut();
            }
#ifndef HLDS_CHILD
            // (The changing lights, on what is about to be sent.)
            for (std::uint32_t w = 0; lights_.waiting && w < chosenWords_; ++w)
            {
                if (chosen_[w] != 0)
                    lightsSettle(static_cast<int>(w), chosen_[w]);
            }
#endif
            stats_.worldPolygons = stats_.polygons;
            // (Cut: the fog over it this very pass, not the next -- what is
            // drawn from here on is sent with it.)
            if (stats_.budgetHit)
                fogTake(true);
            // (What the DSi's light over the walls held back would have cost
            // on what was drawn: what its step gives back.)
            if (level.dsiLightHeld())
            {
                int skipped = 0;
                for (std::uint32_t w = 0; w < chosenWords_; ++w)
                {
                    for (std::uint32_t bits = chosen_[w]; bits != 0; bits &= bits - 1)
                        skipped += level.overlayPolygons((w << 5) + static_cast<std::uint32_t>(__builtin_ctz(bits)));
                }
                stats_.overlaySkipped = skipped;
                if (yield_.level == hldata::kYieldOverlay)
                    yieldGave(skipped);
            }
            // (... and the water's ripples held back.)
            // (A DSi's alone, sent the game.)
            if (level.waterHeld() && yield_.level == hldata::kYieldWater)
                [&]() HL_FULL_CODE {
                    int skipped = 0;
                    for (std::uint32_t w = 0; w < chosenWords_; ++w)
                    {
                        for (std::uint32_t bits = chosen_[w]; bits != 0; bits &= bits - 1)
                            skipped += level.waterExtra((w << 5) + static_cast<std::uint32_t>(__builtin_ctz(bits)));
                    }
                    yieldGave(skipped);
                }();
            // ... and the models' share is counted with the world's from here
            // on, so that the brushes are held to what is really left.
            stats_.polygons += modelPolygons_;
            stats_.vertices += modelVertices_;
        }
#ifdef HLDS_PROFILE
        int hwBeforeHeld = 0;
#endif
        {
            const DebugLog::Perf::Scope scope(DebugLog::Section::Emit);
#ifdef HLDS_PROFILE
            // (What the hardware held of the world alone: its count after
            // the world, less what was there before -- the sky's.)
            while (GFX_STATUS & BIT(27))
            {
            }
            const int hwBefore = GFX_POLYGON_RAM_USAGE;
#endif
            emit();
            // While a display list is on its way, what does not need the
            // geometry engine: where the models' bones are.
            modelDraw.prepare();
            finishList();
#ifdef HLDS_PROFILE
            while (GFX_STATUS & BIT(27))
            {
            }
            stats_.hwWorldPolygons = GFX_POLYGON_RAM_USAGE - hwBefore;
            const int hwAfterWorld = hwBefore + stats_.hwWorldPolygons;
#endif
            // The actors, between the world and its see-through brushes: they
            // are opaque, and glass is drawn over them.
            stats_.models = 0;
            stats_.modelsCut = 0;
            modelDraw.draw(stats_.models, stats_.modelsCut);
#ifdef HLDS_PROFILE
            while (GFX_STATUS & BIT(27))
            {
            }
            const int hwAfterModels = GFX_POLYGON_RAM_USAGE;
            stats_.hwModelsPolygons = hwAfterModels - hwAfterWorld;
            const int countedBefore = stats_.polygons;
#endif
            drawBrushes(); // (and the effects, in among the glass)
#ifdef HLDS_PROFILE
            // (... the brushes, the lamp's light and the effects: what
            // drawBrushes counted beside the effects' share set aside.)
            stats_.restCounted += stats_.polygons - countedBefore;
            // (What the hardware keeps of what is in hand: its count after
            // it, less before.)
            while (GFX_STATUS & BIT(27))
            {
            }
            hwBeforeHeld = GFX_POLYGON_RAM_USAGE;
            stats_.hwRestPolygons = hwBeforeHeld - hwAfterModels;
#endif
            modelDraw.drawHeld();
        }

        // The usage registers are only meaningful once the geometry engine has
        // worked through everything sent. It keeps pace with the loop above, so
        // this wait is a few cycles.
        while (GFX_STATUS & BIT(27))
        {
        }
        stats_.hwPolygons = GFX_POLYGON_RAM_USAGE;
        stats_.hwVertices = GFX_VERTEX_RAM_USAGE;
#ifdef HLDS_PROFILE
        stats_.hwHeldPolygons = stats_.hwPolygons - hwBeforeHeld;
        stats_.heldCounted = modelDraw.heldCounted();
#endif
    }
} // namespace hlrt
