#pragma once

// A card's archive (HlNpacIndex.hpp) read as a bank (HlAirBank.hpp): the
// bank's table, made from the archive's own index, so that a console sent the
// game finds an archive's files by the way it already finds a bank's.
//
//  - A map's archive, whole in memory behind its table, is a bank: npacBank()
//    with `base` where the archive begins.
//  - One left on the card has its table alone in memory: `base` 0, and an
//    entry's offset is where the member is in the file.
//
// The table is put in order by the paths' hash. A member packed some way not
// known here is left out. Nothing in the archive is trusted.
//
// std-only, no heap: the host tests run it.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "HlAirBank.hpp"
#include "HlNpacIndex.hpp"

namespace hldata
{
    /// The table of an archive of `files` members (as many as it has at most:
    /// npacFiles()).
    constexpr std::uint32_t npacBankBytes(std::uint32_t files)
    {
        return static_cast<std::uint32_t>(sizeof(AirBankHeader) + files * sizeof(AirBankEntry));
    }

    /// How many members the archive beginning with `head` has; 0: not one, or
    /// `size` does not reach its members' data (npacHeadBytes).
    HL_NPAC_CODE inline std::uint32_t npacFiles(const std::uint8_t *head, std::size_t size)
    {
        std::uint32_t files = 0;
        return npacHeadBytes(head, size) != 0 && npacMembers(head, size, files, [](auto...) {}) ? files : 0;
    }

    /// The table made at `table` (4-aligned, npacBankBytes(npacFiles) long),
    /// of the archive `whole` bytes long whose first `size` are at `head`.
    /// False: no archive, or one that says its members are past its end.
    HL_NPAC_CODE inline bool npacBank(std::uint8_t *table, const std::uint8_t *head, std::size_t size, std::uint32_t whole,
                                      std::uint32_t base)
    {
        auto *entries = reinterpret_cast<AirBankEntry *>(table + sizeof(AirBankHeader));
        std::uint32_t files = 0, count = 0;
        bool good = true;
        const bool read = npacMembers(
            head, size, files,
            [&](std::uint32_t, std::uint32_t path, std::uint32_t at, std::uint32_t stored, std::uint32_t packing)
            {
                // (A tree that names more files than there are is no archive.)
                if (at > whole || stored > whole - at || count >= files || count >= 0xFFFF)
                {
                    good = false;
                    return;
                }
                // (CMPT's word: how, and what it comes to undone. The archive
                // packs only what that makes smaller.)
                const std::uint32_t method = packing & 0xFF, raw = method != 0 ? packing >> 8 : stored;
                if (method != 0 && (method != 0x10 || raw <= stored))
                    return;
                // (nameHash's: the converter's paths are in small letters.)
                entries[count++] = AirBankEntry{path != 0 ? path : 1, base + at, stored, raw, 0};
            });
        if (!read || !good)
            return false;
        std::sort(entries, entries + count,
                  [](const AirBankEntry &a, const AirBankEntry &b) { return a.name < b.name; });
        AirBankHeader header;
        std::memcpy(header.magic, kAirBankMagic, 4);
        header.version = kAirBankVersion;
        header.count = static_cast<std::uint16_t>(count);
        std::memcpy(table, &header, sizeof(header));
        return true;
    }
} // namespace hldata
