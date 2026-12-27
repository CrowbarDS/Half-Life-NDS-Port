#include "data/LevelFile.hpp"
#include "data/RoomKeeper.hpp"
#include "data/CardRead.hpp"
#include "HlDsiGx.hpp"
#include "HlFullGuest.hpp"

#include "DebugLog.hpp"
#include "Guard.hpp"
#include "Global.hpp"
#include "Settings.hpp"
#include "global_header.hpp"
#include "net/GuestLoad.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <utility>

#include "platform/Slot2.hpp"
#include "HlDsCut.hpp"

namespace hlrt
{
    Level level;

    void Level::unload()
    {
        view = hldata::LevelView();
        std::free(block_);
        block_ = nullptr;
        size_ = 0;
#ifndef HLDS_CHILD
        // (What is in the Pak is let go with the map: slot2::reset.)
        for (const std::uint8_t *&at : inPak_)
            at = nullptr;
        gxInPak_ = nullptr;
        pakBytes_ = 0;
        freeDsCut();
        freeDsiFine();
#endif
        // (A DS sent the game never has them.)
        if (hldata::fullGuest())
            freeWaterGx();
    }

#ifndef HLDS_CHILD
    void Level::freeDsCut()
    {
        std::free(visRow_);
        visRow_ = nullptr;
        visRowLeaf_ = -1;
        visRowBytes_ = visRowCap_ = 0;
        for (void *block : {static_cast<void *>(pageStart_), static_cast<void *>(pageSlot_),
                            static_cast<void *>(slotPage_), static_cast<void *>(slotUsed_),
                            static_cast<void *>(slotWords_)})
            std::free(block);
        pageStart_ = slotUsed_ = slotWords_ = nullptr;
        pageSlot_ = slotPage_ = nullptr;
        pageCount_ = slotCount_ = slotSize_ = gxUse_ = pagesRead_ = 0;
        cutFlags_ = 0;
    }

    const std::uint32_t *Level::pagedGx(std::uint32_t ofs)
    {
        // The page: the last that starts at or before `ofs` (no surface
        // runs over the end of its page).
        std::uint32_t lo = 0, hi = pageCount_;
        while (hi - lo > 1)
        {
            const std::uint32_t mid = (lo + hi) / 2;
            (pageStart_[mid] <= ofs ? lo : hi) = mid;
        }
        const std::uint32_t page = lo;
        ++gxUse_;
        std::uint16_t slot = pageSlot_[page];
        if (slot == kNoSlot)
        {
            // Read now, into the slot drawn from longest ago. (The frame
            // waits for the card: what a DS gives for the room.)
            slot = 0;
            for (std::uint16_t k = 1; k < slotCount_; ++k)
            {
                if (slotUsed_[k] < slotUsed_[slot])
                    slot = k;
            }
            if (slotPage_[slot] != kNoSlot)
                pageSlot_[slotPage_[slot]] = kNoSlot;
            const std::uint32_t words = pageStart_[page + 1] - pageStart_[page];
            std::uint32_t *to = slotWords_ + static_cast<std::size_t>(slot) * slotSize_;
            // (From the Expansion Pak, if it has them: no wait for the card.)
            if (gxInPak_ != nullptr)
                std::memcpy(to, gxInPak_ + pageStart_[page] * 4u, words * 4u);
            else if (!cardReadMember(gxMember_, pageStart_[page] * 4u, to, words * 4u))
            {
                // (Not given: drawn as nothing, a no-op, and asked for again.)
                std::memset(to, 0, words * 4u);
                slotPage_[slot] = kNoSlot;
                slotUsed_[slot] = 0;
                return to + (ofs - pageStart_[page]);
            }
            pageSlot_[page] = slot;
            slotPage_[slot] = static_cast<std::uint16_t>(page);
            ++pagesRead_;
        }
        slotUsed_[slot] = gxUse_;
        return slotWords_ + static_cast<std::size_t>(slot) * slotSize_ + (ofs - pageStart_[page]);
    }
#endif

#ifndef HLDS_CHILD
    std::size_t Level::keepInPak(std::uint16_t cutFlags)
    {
        using hldata::Section;
        if (slot2::pakBytes() == 0 || block_ == nullptr)
            return 0;
        // Read least (HlDsCut.hpp's kPakSections, as the converter reckons
        // them). (The geometry stream is drawn from every frame, and written
        // to: it stays -- unless it is paged: applyDsCut.)
        auto *dir = reinterpret_cast<hldata::SectionDir *>(block_ + sizeof(hldata::LevelHeader));
        std::size_t moved = 0;
        for (Section s : hldata::kPakSections)
        {
            const hldata::SectionDir &d = dir[static_cast<int>(s)];
            if (!hldata::pakKeeps(s, d, cutFlags))
                continue;
            std::uint8_t *at = slot2::take(d.size);
            if (at == nullptr)
                break;
            slot2::write(at, block_ + d.offset, d.size);
            inPak_[static_cast<int>(s)] = at;
            moved += d.size;
        }
        if (moved == 0)
            return 0;
        packTogether();
        return moved;
    }

    void Level::packTogether()
    {
        auto *dir = reinterpret_cast<hldata::SectionDir *>(block_ + sizeof(hldata::LevelHeader));
        // The rest packed together, in the order it was (each section after
        // the last one kept, on a word): only ever moved down.
        int order[hldata::kSectionCount];
        for (int i = 0; i < hldata::kSectionCount; ++i)
            order[i] = i;
        for (int i = 1; i < hldata::kSectionCount; ++i)
        {
            for (int k = i; k > 0 && dir[order[k]].offset < dir[order[k - 1]].offset; --k)
                std::swap(order[k], order[k - 1]);
        }
        std::uint32_t end = hldata::kLevelDataStart;
        for (int i : order)
        {
            if (inPak_[i] != nullptr)
                continue;
            hldata::SectionDir &d = dir[i];
            if (d.offset != end)
                std::memmove(block_ + end, block_ + d.offset, d.size);
            d.offset = end;
            end += (d.size + 3) & ~3u;
        }
        // (Shrunk where it is: it is the last thing on the heap, and what it
        // gives back goes back to the top.)
        if (auto *smaller = static_cast<std::uint8_t *>(std::realloc(block_, end)))
            block_ = smaller;
        malloc_trim(0);
        size_ = end;
    }

    /// (Where a section a DS reads from the card is said to be: anywhere but
    /// in the block. Nothing reads through it: the view's pointer is put
    /// back to null.)
    static const std::uint8_t kOnCard[4] = {};

    void Level::readDsiFine()
    {
        // (Of a level as it was packed with it, whole: else the surfaces are
        // drawn as the level has them.)
        constexpr std::uint32_t kMostFine = 512 * 1024;
        NEA_NpacMember member;
        if (!global.isDSi || view.header == nullptr || view.gxStream == nullptr ||
            NEA_NpacMemberFind(global.mapPath(hldata::kDsiGxMember).c_str(), &member) != 0 || !cardMemberReadable(member) ||
            member.size < sizeof(hldata::DsiGxHeader) || member.size > kMostFine)
            return;
        auto *bytes = static_cast<std::uint8_t *>(std::malloc(member.size));
        auto *over = static_cast<std::uint16_t *>(std::malloc(view.surfaceCount * sizeof(std::uint16_t)));
        if (bytes == nullptr || over == nullptr || !cardReadMember(member, 0, bytes, member.size) ||
            !hldata::dsiGxValid(bytes, member.size, view.surfaceCount, view.header->crc32))
        {
            std::free(bytes);
            std::free(over);
            return;
        }
        hldata::DsiGxHeader header;
        std::memcpy(&header, bytes, sizeof(header));
        const auto *table = reinterpret_cast<const hldata::DsiGxSurface *>(bytes + sizeof(header));
        fineBlock_ = bytes;
        fineTable_ = table;
        fine_ = reinterpret_cast<const std::uint32_t *>(bytes + sizeof(header) + header.count * sizeof(hldata::DsiGxSurface));
        fineCount_ = header.count;
        overOf_ = over;
        std::memset(over, 0xFF, view.surfaceCount * sizeof(std::uint16_t));
        // (The level's block is the console's own: the surfaces' counts are
        // written in place, as LightPatch writes its stream. Their words stay
        // the level's: the light over them is sent after them.)
        for (std::uint32_t i = 0; i < header.count; ++i)
            over[table[i].surface] = static_cast<std::uint16_t>(i);
        fineHeld_ = false;
        countDsiFine(true);
    }

    void Level::countDsiFine(bool with)
    {
        auto *surfaces = const_cast<hldata::Surface *>(view.surfaces);
        for (std::uint32_t i = 0; i < fineCount_; ++i)
        {
            hldata::Surface &s = surfaces[fineTable_[i].surface];
            const int sign = with ? 1 : -1;
            s.polygons = static_cast<std::uint16_t>(s.polygons + sign * fineTable_[i].polygons);
            s.vertices = static_cast<std::uint16_t>(s.vertices + sign * fineTable_[i].vertices);
        }
    }

    void Level::holdDsiLight(bool held)
    {
        if (fineBlock_ == nullptr || held == fineHeld_)
            return;
        fineHeld_ = held;
        countDsiFine(!held);
    }

    void Level::freeDsiFine()
    {
        std::free(fineBlock_);
        fineBlock_ = nullptr;
        std::free(overOf_);
        overOf_ = nullptr;
        fineTable_ = nullptr;
        fine_ = nullptr;
        fineCount_ = 0;
        fineHeld_ = false;
    }

    void Level::setDsiLight(bool on)
    {
        // (Without a map, it is read with the next.)
        if (!loaded())
            return;
        if (on && fineBlock_ == nullptr)
        {
            readDsiFine();
            return;
        }
        if (on || fineBlock_ == nullptr)
            return;
        // Off: the surfaces' counts as the level has them again (they are
        // already, while it is held), and the light over them let go.
        if (!fineHeld_)
            countDsiFine(false);
        freeDsiFine();
    }

    bool Level::dsCutHeader(NEA_NpacMember &member, hldata::DsCutHeader &cut) const
    {
        if (global.isDSi || block_ == nullptr || view.header == nullptr)
            return false;
        auto read = [&](const char *name)
        {
            return NEA_NpacMemberFind(global.mapPath(name).c_str(), &member) == 0 && member.method == NEA_NPAC_STORED &&
                   member.size >= sizeof(cut) && member.size <= sizeof(cut) + (hldata::kDsGxMostPages + 1) * 4u &&
                   cardReadMember(member, 0, &cut, sizeof(cut)) && member.size == hldata::dsCutBytes(cut) &&
                   cut.levelCrc == view.header->crc32;
        };
        // (An Expansion Pak: its own cut, if the converter made one -- one
        // reckoned with what the Pak takes. Else the DS's.)
        return (slot2::pakBytes() != 0 && read(hldata::kPakCutMember)) || read(hldata::kDsCutMember);
    }

    bool Level::applyDsCut()
    {
        // A DS: a map the converter found too big for its heap says what it
        // may leave out (HlDsCut.hpp). With a Pak as well: the converter
        // reckoned without one, and what the Pak takes besides is room over.
        NEA_NpacMember member;
        alignas(4) hldata::DsCutHeader cut;
        if (!dsCutHeader(member, cut))
            return false;
        auto *dir = reinterpret_cast<hldata::SectionDir *>(block_ + sizeof(hldata::LevelHeader));
        const hldata::SectionDir &vis = dir[static_cast<int>(hldata::Section::Vis)];
        const hldata::SectionDir &gx = dir[static_cast<int>(hldata::Section::GxStream)];
        // (The visibility the Pak has: read from there, not the card.)
        const bool wantVis = (cut.flags & hldata::kDsCutVis) != 0 && vis.size == cut.visBytes &&
                             inPak_[static_cast<int>(hldata::Section::Vis)] == nullptr &&
                             NEA_NpacMemberFind(global.mapPath(hldata::kDsVisMember).c_str(), &visMember_) == 0 &&
                             visMember_.method == NEA_NPAC_STORED && visMember_.size == vis.size;
        const bool wantGx = (cut.flags & hldata::kDsCutGx) != 0 && gx.count == cut.gxWords &&
                            NEA_NpacMemberFind(global.mapPath(hldata::kDsGxMember).c_str(), &gxMember_) == 0 &&
                            gxMember_.method == NEA_NPAC_STORED && gxMember_.size == gx.size;
        // (The page table, checked whole, read before the block shrinks: it
        // is let go after, and the hole it leaves joins the room given back.)
        static constexpr std::uint32_t kMostCut = sizeof(hldata::DsCutHeader) + (hldata::kDsGxMostPages + 1) * 4u;
        std::uint8_t *table = nullptr;
        if (wantGx)
        {
            table = static_cast<std::uint8_t *>(std::malloc(member.size));
            if (table != nullptr && (!cardReadMember(member, 0, table, member.size) ||
                                     !hldata::dsCutValid(table, member.size) || member.size > kMostCut))
            {
                std::free(table);
                table = nullptr;
            }
        }
        const bool gxOut = table != nullptr;

        // (An Expansion Pak: the stream copied there whole, the pages read
        // from it -- before it leaves the block. None if the Pak is full:
        // from the card, then.)
        if (gxOut && slot2::pakBytes() != 0)
        {
            if (std::uint8_t *at = slot2::take(gx.size))
            {
                slot2::write(at, block_ + gx.offset, gx.size);
                gxInPak_ = at;
                pakBytes_ += gx.size;
            }
        }
        // Out of the block: what is read from the card, and the lights that
        // change (as they were lit, for good: a page read again would not
        // have its patches made).
        if (wantVis)
            inPak_[static_cast<int>(hldata::Section::Vis)] = kOnCard;
        if (gxOut)
            inPak_[static_cast<int>(hldata::Section::GxStream)] = kOnCard;
        // (Those the Pak has are kept, unless the geometry is paged.)
        const int patchesAt = static_cast<int>(hldata::Section::LightPatch);
        if (((cut.flags & hldata::kDsCutLightPatch) != 0 && inPak_[patchesAt] == nullptr) || gxOut)
            cutLightPatch();
        if (!wantVis && !gxOut && cutFlags_ == 0)
            return false;
        packTogether();

        // Then what reads them, in the room given back.
        if (wantVis)
        {
            visRowCap_ = (view.header->visLeafCount + 7) / 8 + 16;
            visRow_ = static_cast<std::uint8_t *>(std::malloc(visRowCap_));
            cutFlags_ |= hldata::kDsCutVis;
        }
        if (gxOut)
        {
            std::memcpy(&cut, table, sizeof(cut));
            pageCount_ = cut.pageCount;
            slotCount_ = cut.slotCount;
            slotSize_ = cut.slotWords;
            pageStart_ = static_cast<std::uint32_t *>(std::malloc((pageCount_ + 1) * 4u));
            pageSlot_ = static_cast<std::uint16_t *>(std::malloc(pageCount_ * 2u));
            slotPage_ = static_cast<std::uint16_t *>(std::malloc(slotCount_ * 2u));
            slotUsed_ = static_cast<std::uint32_t *>(std::calloc(slotCount_, 4u));
            slotWords_ = static_cast<std::uint32_t *>(std::malloc(static_cast<std::size_t>(slotCount_) * slotSize_ * 4u));
            if (pageStart_ != nullptr)
                std::memcpy(pageStart_, table + sizeof(cut), (pageCount_ + 1) * 4u);
            if (pageSlot_ != nullptr)
                std::memset(pageSlot_, 0xFF, pageCount_ * 2u);
            if (slotPage_ != nullptr)
                std::memset(slotPage_, 0xFF, slotCount_ * 2u);
            cutFlags_ |= hldata::kDsCutGx;
            std::free(table);
        }
        // (No room even for those: the map cannot be played on this DS.)
        return true;
    }

    void Level::cutLightPatch()
    {
        auto *dir = reinterpret_cast<hldata::SectionDir *>(block_ + sizeof(hldata::LevelHeader));
        const int at = static_cast<int>(hldata::Section::LightPatch);
        dir[at].count = dir[at].size = 0;
        inPak_[at] = nullptr;
        cutFlags_ |= hldata::kDsCutLightPatch;
    }

    bool Level::dsCutReady() const
    {
        return ((cutFlags_ & hldata::kDsCutVis) == 0 || visRow_ != nullptr) &&
               ((cutFlags_ & hldata::kDsCutGx) == 0 ||
                (pageStart_ != nullptr && pageSlot_ != nullptr && slotPage_ != nullptr && slotUsed_ != nullptr &&
                 slotWords_ != nullptr));
    }

    const std::uint8_t *Level::visRow(int leaf, const std::uint8_t *&end)
    {
        const std::int32_t ofs = view.leaves[leaf].visOfs;
        if (view.vis != nullptr)
        {
            end = view.vis + view.visSize;
            return view.vis + ofs;
        }
        // A DS reading them from the card: this leaf's, unless it is the one
        // already read. (Rows are packed: what follows the row is read too,
        // and never looked at.)
        if (visRow_ == nullptr || ofs < 0 || static_cast<std::uint32_t>(ofs) >= visMember_.size)
            return nullptr;
        if (leaf != visRowLeaf_)
        {
            const std::uint32_t left = visMember_.size - static_cast<std::uint32_t>(ofs);
            visRowBytes_ = left < visRowCap_ ? left : visRowCap_;
            visRowLeaf_ = cardReadMember(visMember_, static_cast<std::uint32_t>(ofs), visRow_, visRowBytes_) ? leaf : -1;
            if (visRowLeaf_ < 0)
                return nullptr;
        }
        end = visRow_ + visRowBytes_;
        return visRow_;
    }
#endif

    HL_FULL_CODE void Level::readWaterGx()
    {
        // (Of a level as it was packed with it, whole: else its water is
        // drawn still.)
        constexpr std::uint32_t kMostWater = 512 * 1024;
        if (view.header == nullptr)
            return;
#ifdef HLDS_CHILD
        // (Sent the game: next in the stream, or not there -- a guest that
        // does not ask for them goes past them, as for a level's piece.)
        std::FILE *file = std::fopen(global.mapPath(hldata::kWaterGxMember).c_str(), "rb");
        if (file == nullptr)
            return;
        hldata::WaterGxHeader first;
        const std::size_t size = std::fread(&first, sizeof(first), 1, file) == 1 ? hldata::waterGxBytes(first) : 0;
        auto *bytes = size >= sizeof(first) && size <= kMostWater ? static_cast<std::uint8_t *>(std::malloc(size))
                                                                  : nullptr;
        auto *of = bytes != nullptr ? static_cast<std::uint16_t *>(std::malloc(view.surfaceCount * sizeof(std::uint16_t)))
                                    : nullptr;
        bool read = of != nullptr;
        if (read)
        {
            std::memcpy(bytes, &first, sizeof(first));
            read = std::fread(bytes + sizeof(first), 1, size - sizeof(first), file) == size - sizeof(first);
        }
        std::fclose(file);
        if (!read || !hldata::waterGxValid(bytes, size, view.surfaceCount, view.header->crc32))
        {
            std::free(bytes);
            std::free(of);
            return;
        }
        guest::count(hldata::GuestKind::Level, static_cast<std::uint32_t>(size));
#else
        NEA_NpacMember member;
        if (NEA_NpacMemberFind(global.mapPath(hldata::kWaterGxMember).c_str(), &member) != 0 ||
            !cardMemberReadable(member) || member.size < sizeof(hldata::WaterGxHeader) || member.size > kMostWater)
            return;
        // (A DS's heap is the map's: the runs only if what the game will
        // still ask of it stays free after them.)
        constexpr std::uint32_t kDsKeepFree = 96 * 1024;
        const std::uint32_t needs = member.size + view.surfaceCount * sizeof(std::uint16_t);
        if (!global.isDSi)
        {
            const guard::HeapRoom room = guard::heapRoom();
            const std::uint32_t largest = room.top > room.largestHole ? room.top : room.largestHole;
            if (largest < needs + 4096 || room.top + room.inHoles < needs + kDsKeepFree)
                return;
        }
        auto *bytes = static_cast<std::uint8_t *>(std::malloc(member.size));
        auto *of = static_cast<std::uint16_t *>(std::malloc(view.surfaceCount * sizeof(std::uint16_t)));
        if (bytes == nullptr || of == nullptr || !cardReadMember(member, 0, bytes, member.size) ||
            !hldata::waterGxValid(bytes, member.size, view.surfaceCount, view.header->crc32))
        {
            std::free(bytes);
            std::free(of);
            return;
        }
#endif
        hldata::WaterGxHeader header;
        std::memcpy(&header, bytes, sizeof(header));
        std::uint8_t *at = bytes + sizeof(header);
        waterTable_ = reinterpret_cast<hldata::WaterGxSurface *>(at);
        at += header.count * sizeof(hldata::WaterGxSurface);
        waterWords_ = reinterpret_cast<const std::uint32_t *>(at);
        at += header.words * 4u;
        waterPoints_ = reinterpret_cast<const hldata::WaterGxPoint *>(at);
        waterBlock_ = bytes;
        waterCount_ = header.count;
        waterOf_ = of;
        std::memset(of, 0xFF, view.surfaceCount * sizeof(std::uint16_t));
        for (std::uint32_t i = 0; i < header.count; ++i)
            of[waterTable_[i].surface] = static_cast<std::uint16_t>(i);
        waterHeld_ = false;
        swapWaterCounts();
    }

    HL_FULL_CODE void Level::swapWaterCounts()
    {
        // (The level's block is the console's own: the counts are written in
        // place, as countDsiFine's.)
        auto *surfaces = const_cast<hldata::Surface *>(view.surfaces);
        for (std::uint32_t i = 0; i < waterCount_; ++i)
        {
            hldata::Surface &s = surfaces[waterTable_[i].surface];
            std::swap(s.polygons, waterTable_[i].polygons);
            std::swap(s.vertices, waterTable_[i].vertices);
        }
    }

    HL_FULL_CODE void Level::freeWaterGx()
    {
        std::free(waterBlock_);
        waterBlock_ = nullptr;
        std::free(waterOf_);
        waterOf_ = nullptr;
        waterTable_ = nullptr;
        waterWords_ = nullptr;
        waterPoints_ = nullptr;
        waterCount_ = 0;
        waterHeld_ = false;
    }

    HL_FULL_CODE void Level::setWater(bool ripple)
    {
        waterWanted_ = ripple;
        // (Without a map, it is read with the next.)
        if (!loaded() || ripple == (waterBlock_ != nullptr))
            return;
        if (ripple)
        {
            readWaterGx();
            return;
        }
        // (Held, the counts are the level's again already.)
        if (!waterHeld_)
            swapWaterCounts();
        freeWaterGx();
    }

    bool Level::peekHeader(const std::string &name, hldata::LevelHeader &header)
    {
#ifdef HLDS_CHILD
        // (Sent the game, the level is read once, as it comes: there is no
        // looking at it first. Whether it was sent at all is what is known.)
        header = hldata::LevelHeader();
        std::memcpy(header.magic, hldata::kLevelMagic, sizeof(hldata::kLevelMagic));
        header.version = hldata::kLevelVersion;
        header.minReader = hldata::kLevelMinReader;
        return guest::offered(name);
#endif
        // (Read from its archive without mounting it: the name looked up a
        // little at a time, nothing of the index kept. The map being played
        // stays mounted, and may be this very one.)
        const bool got = global.hasData && NEA_NpacPeek(global.mapArchive(name).c_str(), "level.0", 0, &header,
                                                        sizeof(header)) == 0;
        return got &&
               std::memcmp(header.magic, hldata::kLevelMagic, sizeof(hldata::kLevelMagic)) == 0 &&
               hldata::levelVersionOk(header.version, header.minReader);
    }

#ifndef HLDS_CHILD
    /// Said when the card would not give a piece of the level (after the
    /// archive's own tries): which piece, and the card's error, for a report.
    static void cardReadFailed(std::uint32_t piece, std::string &error)
    {
        // (The archive's words: EIO, the card refused a read; EILSEQ, it
        // gave bytes that were not the ones written.)
        const int code = errno;
        const char *why = code == EIO ? "the card refused a read" : code == EILSEQ ? "the card gave wrong data" : "error";
        char text[112];
        std::snprintf(text, sizeof(text), "Map could not be read from the card (piece %u: %s, %d).",
                      static_cast<unsigned>(piece), why, code);
        error = text;
    }
#endif

    bool Level::readFiles(hldata::LevelHeader &header, bool &got, std::string &error)
    {
        // (Not in an archive -- sent over the air, or packed in a way that
        // can't be undone as it is read: as files, a piece at a time.)
        std::FILE *file = std::fopen(global.mapPath("level.0").c_str(), "rb");
        got = file != nullptr && std::fread(&header, sizeof(header), 1, file) == 1;
        const std::uint32_t size = header.fileSize;
        if (got && (size < hldata::kLevelDataStart || size > 8 * 1024 * 1024))
        {
            std::fclose(file);
            error = "Map file is damaged. Convert again.";
            return false;
        }
        if (got)
        {
            block_ = static_cast<std::uint8_t *>(std::malloc(size));
            if (block_ == nullptr)
            {
                std::fclose(file);
                error = "Not enough memory for this map.";
                shortOfRoom_ = true;
                return false;
            }
            std::memcpy(block_, &header, sizeof(header));
            const std::uint32_t rest = hldata::levelPieceBytes(size, 0) - sizeof(header);
            got = cardRead(block_ + sizeof(header), rest, file) == rest;
        }
        if (file != nullptr)
            std::fclose(file);
        if (!got)
            return true;
        // Piece by piece, each to its place. (A compressed piece is inflated
        // by the archive as it is opened, beside this block, and let go
        // when it is closed: that is why a level is in pieces.)
        for (std::uint32_t piece = 1; piece < hldata::levelPieces(size); ++piece)
        {
            char name[16];
            std::snprintf(name, sizeof(name), "level.%u", static_cast<unsigned>(piece));
            const std::uint32_t bytes = hldata::levelPieceBytes(size, piece);
            file = std::fopen(global.mapPath(name).c_str(), "rb");
            const bool read = file != nullptr &&
                              cardRead(block_ + hldata::levelPieceStart(piece), bytes, file) == bytes;
            if (file != nullptr)
                std::fclose(file);
            if (!read)
            {
                unload();
                error = "Map could not be read from the card.";
                return false;
            }
        }
        return true;
    }

#ifndef HLDS_CHILD
    bool Level::load(std::string &error)
    {
        // (Read again if its checksum is wrong: a card gets a read wrong now
        // and then, with nothing said, and the file is as good as it was.)
        misread_ = false;
        return loadOnce(error) || (misread_ && loadOnce(error));
    }

    bool Level::loadOnce(std::string &error)
#else
    bool Level::load(std::string &error)
#endif
    {
        unload();
        shortOfRoom_ = false;

        // The first piece says how long the level is: the card's word, so
        // it is checked before it is trusted with an allocation. No cooked
        // map is anywhere near 8 MB. (The piece is read once, header first:
        // a map sent over the air comes once, and is not read again.)
        hldata::LevelHeader header{};
        bool got = false;
#ifndef HLDS_CHILD
        // In the map's archive: each piece read straight to its place in the
        // level's block (undone as it is read, if packed), with no file
        // opened and no copy of it beside the block. (A packed piece opened
        // as a file is undone whole into a block of its own first: as big as
        // a piece, it left a hole behind it every map.)
        NEA_NpacMember member;
        if (NEA_NpacMemberFind(global.mapPath("level.0").c_str(), &member) == 0 && cardMemberReadable(member))
        {
            // (Only the first piece's size is known before its header is
            // read: the whole of it, here. Small: the header and the
            // sections' list.)
            alignas(4) static std::uint8_t first[hldata::kLevelDataStart];
            if (member.size != sizeof(first))
            {
                error = "Map file is damaged. Convert again.";
                return false;
            }
            if (!cardReadMember(member, 0, first, sizeof(first)))
            {
                cardReadFailed(0, error);
                return false;
            }
            got = true;
            std::memcpy(&header, first, sizeof(header));
            const std::uint32_t size = header.fileSize;
            if (size < hldata::kLevelDataStart || size > 8 * 1024 * 1024)
            {
                error = "Map file is damaged. Convert again.";
                return false;
            }
            block_ = static_cast<std::uint8_t *>(std::malloc(size));
            if (block_ == nullptr)
            {
                error = "Not enough memory for this map.";
                shortOfRoom_ = true;
                return false;
            }
            std::memcpy(block_, first, sizeof(first));
            for (std::uint32_t piece = 1; piece < hldata::levelPieces(size); ++piece)
            {
                char name[16];
                std::snprintf(name, sizeof(name), "level.%u", static_cast<unsigned>(piece));
                const std::uint32_t bytes = hldata::levelPieceBytes(size, piece);
                // (A piece missing from the archive, or not the length the
                // header says, is the file's fault; one there that the card
                // will not give is the card's.)
                if (NEA_NpacMemberFind(global.mapPath(name).c_str(), &member) != 0 ||
                    !cardMemberReadable(member) || member.size != bytes)
                {
                    unload();
                    error = "Map file is damaged. Convert again.";
                    return false;
                }
                if (!cardReadMember(member, 0, block_ + hldata::levelPieceStart(piece), bytes))
                {
                    unload();
                    cardReadFailed(piece, error);
                    return false;
                }
            }
        }
        else
#endif
        if (!readFiles(header, got, error))
            return false;
        if (!got)
        {
            unload();
            error = "Map not found on the card.";
            return false;
        }
        const std::uint32_t size = header.fileSize;

#ifdef HLDS_PROFILE
        const std::uint32_t before = DebugLog::Perf::now();
#endif
        const hldata::LevelError result = view.open(block_, size);
#ifdef HLDS_PROFILE
        checkMs = static_cast<std::uint32_t>((std::uint64_t(DebugLog::Perf::now() - before) * 2u) / 67000u);
#endif
        if (result != hldata::LevelError::Ok)
        {
            unload();
#ifndef HLDS_CHILD
            misread_ = result == hldata::LevelError::BadChecksum;
#endif
            if (result == hldata::LevelError::BadVersion)
            {
                char text[96];
                std::snprintf(text, sizeof(text), "Map is format %u (needs %u to %u). Convert again.",
                              static_cast<unsigned>(header.version), static_cast<unsigned>(hldata::kLevelMinVersion),
                              static_cast<unsigned>(hldata::kLevelVersion));
                error = text;
            }
            else
            {
                error = "Map file is damaged. Convert again.";
            }
            return false;
        }
        size_ = size;
#ifdef HLDS_CHILD
        guest::count(hldata::GuestKind::Level, size);
#else
        // An Expansion Pak: what is read least, there, and the room it took
        // here given back. (Looked at again where it now is: the checksum
        // was of the file as read.)
        NEA_NpacMember cutMember;
        alignas(4) hldata::DsCutHeader cut{};
        const std::uint16_t cutFlags =
            slot2::pakBytes() != 0 && dsCutHeader(cutMember, cut) ? cut.flags : std::uint16_t(0);
        if ((pakBytes_ = keepInPak(cutFlags)) != 0 &&
            view.open(block_, size, false, inPak_) != hldata::LevelError::Ok)
        {
            unload();
            error = "Map file is damaged. Convert again.";
            return false;
        }
        // A DS short of room, Pak or not: what it reads from the card
        // instead, or goes without, out of the block. (The size the header
        // says is the file's: the view is told it, not the block's.)
        if (applyDsCut())
        {
            if (!dsCutReady())
            {
                unload();
                error = "Not enough memory for this map.";
                shortOfRoom_ = true;
                return false;
            }
            const std::uint32_t whole = size;
            // (Looked at as the file was, the sections now where they are.)
            if (view.open(block_, whole, false, inPak_) != hldata::LevelError::Ok)
            {
                unload();
                error = "Map file is damaged. Convert again.";
                return false;
            }
            if ((cutFlags_ & hldata::kDsCutVis) != 0)
                view.vis = nullptr;
            if ((cutFlags_ & hldata::kDsCutGx) != 0)
                view.gxStream = nullptr;
        }
        // A DS's second try at a map it had not the room for (RoomKeeper.hpp):
        // its lights that change let go as well, if the cut kept them.
        if (room::lean() && (cutFlags_ & hldata::kDsCutLightPatch) == 0 &&
            reinterpret_cast<const hldata::SectionDir *>(block_ + sizeof(hldata::LevelHeader))
                    [static_cast<int>(hldata::Section::LightPatch)].size != 0)
        {
            cutLightPatch();
            packTogether();
            if (view.open(block_, size, false, inPak_) != hldata::LevelError::Ok)
            {
                unload();
                error = "Map file is damaged. Convert again.";
                return false;
            }
            if ((cutFlags_ & hldata::kDsCutVis) != 0)
                view.vis = nullptr;
            if ((cutFlags_ & hldata::kDsCutGx) != 0)
                view.gxStream = nullptr;
        }
        // (A DSi's finer light on the walls, if the player has it on.)
        if (settings.graphics.dsiLight != 0)
            readDsiFine();
        // (Its water's ripples, if the player has them.)
        if (waterWanted_)
            readWaterGx();
        // (A DSi's finer copy of a texture there is to read, where the card
        // has one: a map's paper screen.)
        if (isDSiMode())
            hldata::useFinerTextures(view, const_cast<hldata::TextureRef *>(view.textures),
                                     const_cast<std::uint32_t *>(view.gxStream));
#endif
        // (What lies under a liquid's top, which is not drawn from out of
        // it: kSurfaceUnderLiquid. The block is the level's own.)
        hldata::markUnderLiquid(view, const_cast<hldata::Surface *>(view.surfaces));
        return true;
    }
} // namespace hlrt
