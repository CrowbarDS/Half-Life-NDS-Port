#pragma once

#include "EngineObject.hpp"

// The cooked level in memory.
//
// A level is one heap block: load() reads its pieces out of the map's archive
// (HlLevel.hpp: "level.0", "level.1"...), one after another into their places,
// and hands the bytes to LevelView::open (shared/HlLevelReader.hpp), which
// checks them and points into them. Nothing is parsed or copied after that,
// and unload() is one free.
//
// Only one level is ever loaded; `level` is it.

#include <string>

#include "HlDsCut.hpp"
#include "HlDsiGx.hpp"
#include "HlLevelReader.hpp"
#include "HlWaterGx.hpp"

#ifndef HLDS_CHILD
#include <NEAMain.h>
#endif

namespace hlrt
{
    class Level
    {
    public:
        hldata::LevelView view;

        /// Replace the loaded level with the one in the archive that is
        /// mounted (Global::mountMap). On failure nothing is loaded and
        /// `error` holds a line fit to show the player.
        bool load(std::string &error);
        void unload();
        /// Whether the last load failed for want of memory (not the card's
        /// fault, nor the file's): a DS may try it again, lean (RoomKeeper.hpp).
        bool shortOfRoom() const { return shortOfRoom_; }

        /// Read just a level's header out of map `name`'s archive, without
        /// loading it or disturbing the map that is mounted. False if the
        /// archive is not there or is not of a level of this version; the
        /// full load is what reports why.
        static bool peekHeader(const std::string &name, hldata::LevelHeader &header);
        bool loaded() const { return block_ != nullptr; }
        /// How long the last load spent checking what it read (a build that
        /// measures only: HLDS_PROFILE).
        std::uint32_t checkMs = 0;
        std::size_t sizeBytes() const { return size_; }

        Level() = default;
        Level(const Level &) = delete;
        Level &operator=(const Level &) = delete;

    private:
        bool shortOfRoom_ = false;
#ifndef HLDS_CHILD
        bool loadOnce(std::string &error);
        bool misread_ = false; ///< the last load's bytes were not the ones written
#endif
        /// The level read as files (load's way when it is not in an
        /// archive): false, with `error`, if it was found but could not be
        /// had; `got`, whether it was found.
        bool readFiles(hldata::LevelHeader &header, bool &got, std::string &error);
#ifndef HLDS_CHILD
        /// With an Expansion Pak: the sections read least -- a few times a
        /// second at most -- copied into it and the rest of the block packed
        /// together and shrunk, its tail given back to the heap; not the
        /// light patches when the cut (`cutFlags`: dsCutHeader's) pages the
        /// geometry, which lets them go. How many bytes went (0 with no Pak).
        std::size_t keepInPak(std::uint16_t cutFlags);
        /// Where each section went in the Pak, or null.
        const std::uint8_t *inPak_[hldata::kSectionCount] = {};
        /// The sections marked away in inPak_ gone, the rest packed together
        /// and the block shrunk.
        void packTogether();
        /// A DS's cut of this level (ds.cut; with an Expansion Pak, pak.cut
        /// where the converter made one): its header and member, false if
        /// there is none (a map that fits) or it is not of this level.
        bool dsCutHeader(NEA_NpacMember &member, hldata::DsCutHeader &cut) const;
        /// A DS, on a map too big for its heap (HlDsCut.hpp): what the
        /// converter said it may leave out, out -- with a Pak too, which
        /// keeps instead what it took (the visibility, the light patches
        /// while the geometry stays whole). False if nothing is (a DSi, a
        /// map that fits, or a cut not of this level).
        bool applyDsCut();
        /// Whether what applyDsCut set out to read from the card has its room.
        bool dsCutReady() const;
        /// The lights that change let go: the map's lights stay as it was
        /// lit (kDsCutLightPatch). The block is packed after, by the caller.
        void cutLightPatch();
        NEA_NpacMember visMember_{};
        std::uint8_t *visRow_ = nullptr;
        std::uint32_t visRowCap_ = 0;
        std::uint32_t visRowBytes_ = 0;
        int visRowLeaf_ = -1;
        std::uint16_t cutFlags_ = 0;
        // The geometry read a page at a time (kDsCutGx): where each page
        // starts, which slot holds it (kNoSlot: none), and each slot's page,
        // its words and when it was last drawn from.
        static constexpr std::uint16_t kNoSlot = 0xFFFF;
        NEA_NpacMember gxMember_{};
        /// (With an Expansion Pak: the whole stream copied there, the pages
        /// read from it rather than the card. Let go with the map.)
        const std::uint8_t *gxInPak_ = nullptr;
        std::uint32_t *pageStart_ = nullptr;
        std::uint16_t *pageSlot_ = nullptr;
        std::uint16_t *slotPage_ = nullptr;
        std::uint32_t *slotUsed_ = nullptr;
        std::uint32_t *slotWords_ = nullptr;
        std::uint32_t pageCount_ = 0, slotCount_ = 0, slotSize_ = 0, gxUse_ = 0;
        std::uint32_t pagesRead_ = 0;
        /// The words from `ofs` on, their page read in if it was not.
        const std::uint32_t *pagedGx(std::uint32_t ofs);
        void freeDsCut();
        /// A DSi's light laid over some surfaces (HlDsiGx.hpp): read with the
        /// level, and those surfaces' counts made to take it in (it is drawn
        /// with them, and the pass's budget counts it).
        void readDsiFine();
        void freeDsiFine();
        std::uint8_t *fineBlock_ = nullptr;
        const hldata::DsiGxSurface *fineTable_ = nullptr;
        const std::uint32_t *fine_ = nullptr;
        std::uint16_t *overOf_ = nullptr; ///< by surface: its place in the table, 0xFFFF for none
        std::uint16_t fineCount_ = 0;
        /// The light over the walls kept but not drawn (holdDsiLight).
        bool fineHeld_ = false;
        /// The surfaces' counts without (false) or with it (true).
        void countDsiFine(bool with);
    public:
        /// A surface's geometry words: in the level, or (a DS reading them
        /// from the card) in the slot its page was read into -- valid until
        /// the next call.
        const std::uint32_t *gxAt(const hldata::Surface &surface)
        {
            return view.gxStream != nullptr ? view.gxStream + surface.gxOfs : pagedGx(surface.gxOfs);
        }
        /// The light a DSi lays over the surface `index` (HlDsiGx.hpp): its
        /// geometry words, and in `words` how many; null if it has none.
        const std::uint32_t *overlayOf(std::uint32_t index, std::uint16_t &words) const
        {
            if (overOf_ == nullptr || fineHeld_ || overOf_[index] == 0xFFFF)
                return nullptr;
            const hldata::DsiGxSurface &entry = fineTable_[overOf_[index]];
            words = entry.words;
            return fine_ + entry.ofs;
        }
        /// How many surfaces a DSi lays light over on this map.
        std::uint16_t fineSurfaces() const { return fineCount_; }
        /// What the light over surface `index` costs (polygons), drawn or
        /// held; 0 for none.
        int overlayPolygons(std::uint32_t index) const
        {
            return overOf_ == nullptr || overOf_[index] == 0xFFFF ? 0 : fineTable_[overOf_[index]].polygons;
        }
        /// The light over the walls kept, but not drawn nor counted while
        /// `held` (a pass with no room for it: HlYield.hpp); its counts are
        /// the surfaces' again when let go.
        void holdDsiLight(bool held);
        bool dsiLightHeld() const { return fineHeld_; }
        /// The DSi light (the setting) switched on or off: the light over the
        /// walls read now, or let go and the surfaces' counts as they were.
        void setDsiLight(bool on);
        /// Pages of geometry read from the card since the map began.
        std::uint32_t gxPagesRead() const { return pagesRead_; }
        /// Bytes of the level kept in the Expansion Pak, not in main memory.
        std::size_t pakBytes() const { return pakBytes_; }
        /// What of the level a DS left out (HlDsCut.hpp's flags).
        std::uint16_t dsCut() const { return cutFlags_; }
        /// The visibility row of `leaf` (its leaves seen, run-length as the
        /// BSP has them), and in `end` where it may be read to: in the level,
        /// or read from the card on a DS that left them there (the last
        /// leaf's kept). Null if there is none to be had.
        const std::uint8_t *visRow(int leaf, const std::uint8_t *&end);
    private:
        std::size_t pakBytes_ = 0;
#else
    public:
        std::size_t pakBytes() const { return 0; }
        std::uint16_t dsCut() const { return 0; }
        const std::uint32_t *gxAt(const hldata::Surface &surface) { return view.gxStream + surface.gxOfs; }
        const std::uint32_t *overlayOf(std::uint32_t, std::uint16_t &) const { return nullptr; }
        std::uint16_t fineSurfaces() const { return 0; }
        int overlayPolygons(std::uint32_t) const { return 0; }
        void holdDsiLight(bool) {}
        bool dsiLightHeld() const { return false; }
        void setDsiLight(bool) {}
        std::uint32_t gxPagesRead() const { return 0; }
        const std::uint8_t *visRow(int leaf, const std::uint8_t *&end)
        {
            end = view.vis + view.visSize;
            return view.vis + view.leaves[leaf].visOfs;
        }
    private:
#endif
    public:
        // (Sent the game, a DSi reads the water's runs where they come in
        // its stream, after the marks' sheet: setWater after
        // HudDraw::loadDecals, not load.)
        /// Surface `index`'s run of rippling water (HlWaterGx.hpp), drawn
        /// instead of its own, with `entry` and `points` for HlRipple.hpp;
        /// null if it has none, or the water is still.
        const std::uint32_t *waterOf(std::uint32_t index, const hldata::WaterGxSurface *&entry,
                                     const hldata::WaterGxPoint *&points) const
        {
            if (waterOf_ == nullptr || waterHeld_ || waterOf_[index] == 0xFFFF)
                return nullptr;
            entry = &waterTable_[waterOf_[index]];
            points = waterPoints_ + entry->first;
            return waterWords_ + entry->ofs;
        }
        /// The Water setting: Ripple (true) or Still. Ripple reads the runs
        /// now, or with the next map; Still lets them go.
        void setWater(bool ripple);
        /// Whether this map's water ripples (it has runs, read, not held).
        bool waterRipples() const { return waterBlock_ != nullptr && !waterHeld_; }
        /// Whether it has runs read, rippling or held.
        bool waterRead() const { return waterBlock_ != nullptr; }
        /// The ripples kept, but not drawn nor counted while `held` (a pass
        /// with no room for them: HlYield.hpp), the water still.
        void holdWater(bool held)
        {
            if (waterBlock_ == nullptr || held == waterHeld_)
                return;
            waterHeld_ = held;
            swapWaterCounts();
        }
        bool waterHeld() const { return waterHeld_; }
        /// What surface `index`'s ripples cost over its still run
        /// (polygons), drawn or held; 0 for none.
        int waterExtra(std::uint32_t index) const
        {
            if (waterOf_ == nullptr || waterOf_[index] == 0xFFFF)
                return 0;
            // (The surface has the counts of the run drawn, the table the
            // other's: swapWaterCounts.)
            const int drawn = view.surfaces[index].polygons, other = waterTable_[waterOf_[index]].polygons;
            const int extra = waterHeld_ ? other - drawn : drawn - other;
            return extra > 0 ? extra : 0;
        }
    private:
        /// Liquids cut for water that ripples (HlWaterGx.hpp): read with the
        /// level while it is wanted (setWater), those surfaces drawn as their
        /// runs there instead, and their counts made the runs' (the table
        /// keeps the level's own meanwhile: swapWaterCounts).
        void readWaterGx();
        void freeWaterGx();
        void swapWaterCounts();
        std::uint8_t *waterBlock_ = nullptr;
        hldata::WaterGxSurface *waterTable_ = nullptr;
        const std::uint32_t *waterWords_ = nullptr;
        const hldata::WaterGxPoint *waterPoints_ = nullptr;
        std::uint16_t *waterOf_ = nullptr; ///< by surface: its place in the table, 0xFFFF for none
        std::uint16_t waterCount_ = 0;
        bool waterWanted_ = false;
        /// The ripples kept but not drawn, the water still (holdWater).
        bool waterHeld_ = false;

        std::uint8_t *block_ = nullptr;
        std::size_t size_ = 0;
    };

    HL_ENGINE_OBJECT(Level, level);
} // namespace hlrt
