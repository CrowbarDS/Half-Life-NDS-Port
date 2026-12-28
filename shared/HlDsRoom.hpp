#pragma once
// What a map takes of a DS's heap, as the converter can tell beforehand.
//
// A DS (not a DSi) has one heap for everything, and a map gets what the
// engine, the game library and the common archive leave: kDsMapHeap,
// measured in melonDS's DS mode as each map's load begins (perf.txt's room
// line, "before the map"). Into it go the level file, whole; the models as a
// DS loads them, whole; the weapons' skins, kept in main memory until one is
// taken up; the game's arrays; the sounds kept with the map; and a little of
// everything else (kDsMapTables, measured on maps that fit). Play then needs
// kDsPlayRoom on top (the engine's kPlayReserve), or what is loaded on first
// sight, and the sounds read on first play, have nowhere to go.
//
// The converter makes a map fit this by cooking a DS lighter models and
// fewer, lower sounds; a DSi has the full ones beside them. The game's
// families the map needs come out of the same heap, loaded first
// (source/game/Families.hpp).

#include <cstddef>
#include <cstdint>

#include "HlLevel.hpp"

namespace hldata
{
    /// The heap free as a DS begins to load a map, before its families, less
    /// a margin for arriving by a level change rather than at a start.
    /// Measured 2,189,356 bytes on 2026-12-28 (c1a0, c1a0e alike; a
    /// development build's 2,183,584 and the 5,772 bytes its program is
    /// longer): 21,148 fewer than on 2026-12-24, the program 18,976 bytes
    /// longer (the USE brackets and Lock-On, the PlayStation 2 version's
    /// maps, Decay's wall units).
    /// Before: 2,210,504 bytes on 2026-12-24 (c1a0, t0a0b, c1a0e alike; a
    /// development build's 2,205,512 and the 4,992 bytes its program is
    /// longer): 22,540 fewer than on 2026-12-19, the program 22,644 bytes
    /// longer (saves that carry more, files kept on a guest's card, players
    /// silent, joining and watching a match).
    /// Before: 2,233,044 bytes on 2026-12-19 (c1a0, t0a0b, c1a0e alike; a
    /// development build's 2,228,340 and the 4,704 bytes its program is
    /// longer): 17,068 fewer than on 2026-12-17, the program as many bytes
    /// longer (a DS giving up sounds, lights and debris rather than stop:
    /// source/data/RoomKeeper.hpp; the demo's saves, the card modes).
    /// Before: 2,250,112 bytes on 2026-12-17 (c1a0, t0a0b alike; a
    /// development build's 2,245,824 and the 4,288 bytes its program is
    /// longer): 19,232 fewer than on 2026-12-16, the program as many bytes
    /// longer (the near brush entities' budget, the monsters' floors on
    /// brush entities, the expansions' achievements, the ambient sounds'
    /// ramps).
    /// Before: 2,269,344 bytes on 2026-12-16 (c1a0, t0a0b alike; a
    /// development build's 2,265,088 and the 4,256 bytes its program is
    /// longer): 24,456 fewer than on 2026-12-08, the program 24,468 bytes
    /// longer (the game's Enhanced rooms, the lamp's grates and conveyors,
    /// Opposing Force's work).
    /// Before: 2,293,800 bytes on 2026-12-08 with BlocksDS v2.0.2 (c1a0,
    /// t0a0b alike; a development build's 2,289,704 and the 4,096 bytes its
    /// program is longer): 21,572 fewer than on 2026-11-29, the program
    /// 24,608 bytes longer (nine days of the game's work: map decals,
    /// monsters crossing a level change, the NPCs' finer skins).
    /// Before: 2,315,372 bytes on 2026-11-29 (c1a0, t0a0b alike; a
    /// development build's 2,311,724 and the 3,648 bytes its program is
    /// longer): 8,700 fewer than on 2026-11-25 -- the program grew by 36 KB
    /// in four days, and the intro, the manifest's reading, Download Play,
    /// the lobby's map card (overlays) and a match's exchanges (the heap,
    /// with a match) gave 27 KB of it back. Before: 2,324,072 bytes on
    /// 2026-11-25 (c1a0; a development
    /// build's 2,320,328 and the 3,744 bytes its program is longer): 16,444
    /// fewer than on 2026-11-19, the program 19,068 bytes longer (a week of
    /// the game's work: the soft divide, the weapon's on-screen counts, the
    /// lamp's grid, Blue Shift's fixes). Before: 2,340,516 bytes on
    /// 2026-11-19 (c1a0, t0a0b alike; a development build's 2,336,772 and
    /// the 3,744 bytes its program is longer): 996 more, with PROFILE's picture's code in an overlay
    /// (source/Overlay.hpp) -- 12,192 bytes -- and what the program grew
    /// by since. Before: 2,339,520 bytes on 2026-11-18 (c1a0, t0a0b
    /// alike): 12,160 fewer than the day before, for what was hit sounding
    /// of what it is and what breaks breaking as the game's (18,252 more
    /// of program, less the common sounds' names now read from the card:
    /// 6,092). Before:
    /// 2,351,680 on 2026-11-17 (c1a0, c3a1, c1a3a, c2a3a
    /// alike), with NEA's unused modules left out and the program's own trim
    /// (integer printf, no exception handling, the old settings' sizes as a
    /// table, the profile model's poses on the heap): 56,368 more than
    /// earlier that day (2,295,312, with the animation keys' cache in the
    /// program), 2,301,440 on 2026-11-16 (the game's core linked into the
    /// program and its families apart; 2,175,824 with them linked in,
    /// 2,110,768 with the whole game a library). Measure again
    /// (tools/emu/room.sh ds) whenever the program grows.
    inline constexpr std::size_t kDsMapHeap = 2189356 - 32 * 1024;
    /// Where the program ended (its __end__, where the heap begins) when
    /// kDsMapHeap was measured. Each byte the program has grown since is a
    /// byte less of that heap: tools/arm9-report.sh --check fails when what
    /// is left of the margin above (32 KB, less that growth) is under 16 KB.
    /// That sees only code and static data, not what is taken of the heap
    /// at start-up (NEA's node reserve, the HUD's atlas, the families): the
    /// heap measured is the reference -- tools/emu/room.sh ds, before every
    /// release and in every full DS sweep, says the real margin, and which
    /// maps are within 4 KB of the 128 KB floor for their sounds.
    inline constexpr std::uint32_t kDsMapHeapProgramEnd = 0x021b6b88;
    /// What each family takes of the heap loaded (GameFamily's order):
    /// measured in melonDS's DS mode on 2026-11-16, 70,764 and 60,724 bytes
    /// for the bosses and the soldiers (perf.txt's room line), the rules
    /// reckoned from their file (35,544) and the loader's own the same;
    /// rounded up. tools/dsl_family.py prints each as it is built: raise
    /// these when a family grows past them.
    /// (The rules' with a match's exchanges, NetLinks: 8.8 KB taken from the
    /// heap while there is a match -- the maps they are loaded with.)
    /// Blue Shift's, its file (3,912 bytes; 4,048 loaded), rounded up.
    /// (Half-Life's own in that place, kFamilyPs2: less.)
    /// Opposing Force's: none on a DS, which never plays it (HlGame.hpp).
    inline constexpr std::size_t kDsFamilyBytes[kFamilyCount] = {0, 72 * 1024, 62 * 1024, (37 + 9) * 1024, 5 * 1024,
                                                                 0, 0};
    /// ... and the disc's wall units, which have Blue Shift's number
    /// (kFamilyPs2): 8.1 KB (tools/dsl_family.py).
    inline constexpr std::size_t kDsPs2FamilyBytes = 9 * 1024;
    /// What the families in `mask` (familyBit) take of the heap.
    inline std::size_t dsFamilyBytes(std::uint8_t mask)
    {
        std::size_t bytes = 0;
        for (int f = 0; f < kFamilyCount; ++f)
            if (mask & familyBit(static_cast<GameFamily>(f)))
                bytes += f == kFamilyPs2 && activeEdition == kEditionPs2 ? kDsPs2FamilyBytes : kDsFamilyBytes[f];
        return bytes;
    }
    /// What a map's load takes besides the files counted here: its sound
    /// table, sprite and model lists, the texture stream's tables, the
    /// archive's members open. Measured 71-75 KB (c1a0, c1a1, c1a4f).
    inline constexpr std::size_t kDsMapTables = 80 * 1024;
    /// Kept free for play: source/main.cpp's kPlayReserve.
    inline constexpr std::size_t kDsPlayRoom = 160 * 1024;
    /// The game's arrays (dll/hl/Game.arm.cpp): for each actor and logic record.
    inline constexpr std::size_t kDsActorBytes = 264;
    /// ... and for each mind kept (a monster's, or room for one who may come
    /// along: AiMonster; Game.arm.cpp checks both).
    inline constexpr std::size_t kDsMindBytes = 368;
    inline constexpr std::size_t kDsLogicBytes = 56;
    /// ... and for each size of box there is: its box hulls' planes
    /// (LogicWorld::boxPlanes: kBoxPlanes of them).
    inline constexpr std::size_t kDsBoxSizeBytes = 128;

    /// Animation keys apart (HlModel.hpp's kModelKeysApart): a DS keeps
    /// what it reads of them in one block, of this size -- the same here and
    /// on the console (source/data/KeyCache.cpp), from the map's largest
    /// clip's keys and all its keys, in bytes. At least three of the largest
    /// clip and kDsKeyCacheLeast; never more than all of them.
    inline constexpr std::size_t kDsKeyCacheLeast = 96 * 1024;
    inline std::size_t dsKeyCacheBytes(std::size_t largestClip, std::size_t allKeys)
    {
        std::size_t want = 3 * largestClip > kDsKeyCacheLeast ? 3 * largestClip : kDsKeyCacheLeast;
        want = want < allKeys ? want : allKeys;
        want = want > largestClip ? want : largestClip;
        return (want + 3) & ~std::size_t(3);
    }
    /// ... and what it keeps of each clip and each model to find them: the
    /// cache's own tables (KeyCache's Clip and Model).
    inline constexpr std::size_t kDsKeyClipBytes = 12;
    inline constexpr std::size_t kDsKeyModelBytes = 64;

    struct DsMapCost
    {
        std::size_t level = 0;      ///< the level file
        /// The model files a DS loads (not lazy, not DSi-only); with their
        /// keys apart, the files without them, and the keys' cache and tables.
        std::size_t models = 0;
        std::size_t heldSkins = 0;  ///< weapons' skins kept in main memory
        std::size_t sounds = 0;     ///< the sounds kept with the map, as a DS has them
        std::uint32_t actors = 0;     ///< its own and the spare places (spareActorsOf)
        std::uint32_t spareMinds = 0; ///< room for the minds of those who come along (spareMindsOf)
        std::uint32_t logicRecords = 0;
        std::uint32_t boxSizes = 0; ///< how many sizes of func_pushable (logicBoxSizes)
        std::uint8_t families = 0;  ///< the game's families it needs (familyBit)
    };

    /// All but the sounds: what the map needs before any is loaded, play's
    /// room included.
    inline std::size_t dsMapNeedBeforeSounds(const DsMapCost &cost)
    {
        return cost.level + cost.models + cost.heldSkins + kDsMapTables + kDsPlayRoom +
               cost.actors * kDsActorBytes + cost.spareMinds * kDsMindBytes + cost.logicRecords * kDsLogicBytes +
               cost.boxSizes * kDsBoxSizeBytes +
               dsFamilyBytes(cost.families);
    }

    /// What is left for its sounds (0 if nothing is).
    inline std::size_t dsSoundRoom(const DsMapCost &cost)
    {
        const std::size_t need = dsMapNeedBeforeSounds(cost);
        return need < kDsMapHeap ? kDsMapHeap - need : 0;
    }

    /// Positive: bytes to spare with every kept sound loaded; negative: how
    /// far short the map is.
    inline long dsMapSpare(const DsMapCost &cost)
    {
        return static_cast<long>(kDsMapHeap) - static_cast<long>(dsMapNeedBeforeSounds(cost) + cost.sounds);
    }
} // namespace hldata
