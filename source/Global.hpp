#pragma once

// Global process/init singleton. Brings up the console hardware (IRQs, DSi
// clock, FAT, Nitro Engine Advanced) and exposes the on-SD data paths the rest
// of the runtime builds on. Same shape as the Riven port's Global.
//
// SCREENS: the 3D world is on the TOP screen and the touch screen is the aim
// pad, the way DS first-person shooters do it.
//
// TWO STEPS. Init() brings up everything that does not depend on the map;
// InitVideo() brings up the 3D engine.
//
// The hardware draws 2048 polygons and 6144 vertices a frame and no more, and
// every map is drawn in ONE pass, at 60 frames a second: what a view asks for
// beyond that is left out from the far end and hidden in fog (WorldDraw).
// Video banks A, B and C are textures; D is kept back for FrameFreeze, which
// captures the last picture of a map into it while the next one loads.

#include "global_header.hpp"

#include "HlGame.hpp"
#include "HlNetMaps.hpp"

#if !defined(HLDS_CHILD) || HLDS_DS_CHILD
/// DSi-only code (a DS has none of this), and never folded into a caller
/// that is not: the compiler pays no heed to where a function it inlines
/// was to go. (In Half-Life's child, called on a DSi in DSi mode alone, as
/// the card's game does: Download Play puts it after the program, where a
/// DS guest's heap is -- HlFullGuest.hpp.)
#ifndef HL_TWL_CODE
#define HL_TWL_CODE TWL_CODE __attribute__((noinline))
#endif
#else
// (Opposing Force's child and Decay's run in DSi mode alone: their DSi
// code is in the program with the rest, as Download Play sends it.)
#define HL_TWL_CODE __attribute__((noinline))
#endif

class Global
{
public:
    const char *fatDevice = nullptr;   ///< libfat default drive, e.g. "fat:" / "sd:"
    std::string fatDeviceCPP;          ///< same as a std::string, for path building


    bool hasFat = false;               ///< FAT init succeeded and a drive is mounted
    /// The card's work is done by the ARM9 itself: a flashcart's driver
    /// (DLDI) run on it. The game stops while the card is written then --
    /// on a DSpico some 200 ms a write -- and no thread can hide it.
    bool cardOnArm9() const;
    /// There is the game's data to read: on the card, or (a console that was
    /// sent the game, HLDS_CHILD) received, on the "air:" drive
    /// (net/AirDevice.hpp). What is WRITTEN -- saves, settings -- is the
    /// card's alone, and goes by hasFat.
    bool hasData = false;
    /// Without a card: what the console was like when it looked for one (the
    /// mode it runs in, its SD switch, the DLDI driver the loader put in, the
    /// path it was started from) -- said on the screen that says so, which is
    /// how a loader that leaves the card out is told from another.
    std::string cardWhy;
    /// Booted in DSi mode: 16 MB of main RAM and the 134 MHz clock are available.
    /// False on a DS, a DS Lite, and on a DSi/3DS running the ROM in DS mode
    /// (most flashcards).
    bool isDSi = false;
    /// Sent the game, and running in DSi mode with its 16 MB: set up by the
    /// start of the program itself (tools/dlp_twl_child.py) -- not told apart
    /// by isDSi alone, which a stale header can fool.
    bool twlChild = false;
    /// Sent the game, on a DSi whose SD card answers: it is on "sd:"
    /// (platform/GuestCard.hpp). Not hasFat: the game's own files are not
    /// there, nor its saves and settings.
    bool guestCard = false;
    /// The ARM9 is running at 134 MHz. Only ever true when isDSi is.
    bool fastClock = false;
    /// SCFG_EXT as the loader left it, before Init set the mended circuits'
    /// bits (HLDS_SCFG_REV9): 0 in DS mode, or if the loader locked SCFG.
    std::uint32_t scfgBefore = 0;
    /// The DSi's mended geometry circuit is on (SCFG_EXT bit 1): a vertex
    /// made where a polygon is clipped keeps its colour. Without it (a DS, or
    /// a DSi whose loader locked SCFG) a green or blue of 31 is lost there,
    /// and what is drawn white is sent as clipWhite (31, 30, 30) instead.
    bool geometryMended = false;
    std::uint16_t clipWhite = RGB15(31, 30, 30);
    /// The console shows the top screen at 16:10: a 3DS whose TwlBg is
    /// TWPatch's wide one (stretching 256 by 192 to 384 by 240). What the
    /// screen setting's auto follows.
    bool wideTop = false;
    /// A 3DS's TwlBg answered rtcom (TWPatch's): wideTop is its word.
    bool rtcomAnswered = false;

    /// IRQs, clock and FAT: everything but the picture. Call once at startup.
    /// `launchedFrom`: argv[0], if the loader gave one.
    void Init(const char *launchedFrom = nullptr);

    /// The 3D engine. Call after Init().
    void InitVideo();
    bool videoReady() const { return videoReady_; }

    /// One picture of `draw` (NEA_Process).
    void process(void (*draw)());

    /// The moment what is drawn is drawn at: the vertical blanks when the
    /// frame began (latchDrawClock, once a frame), so that everything that
    /// moves with time (an animated texture, a sprite's frame) is at the same
    /// moment in one picture.
    static std::uint32_t drawClock();
    static void latchDrawClock();

    /// Vertical blanks since boot: the game's clock. Sixty to the second.
    static std::uint32_t vblanks();
    /// The memory for what a DS has not the room for: a DSi, or a DS with an
    /// Expansion Pak (whose RAM takes what main RAM would hold, and gives
    /// that room back). Not the clock nor the polygons: isDSi says those.
    static bool hasRoom();
    /// For the next VBlank, the program's other threads given the CPU
    /// meanwhile -- the wireless library's, the think worker -- where
    /// swiWaitForVBlank halts it in place: dswifi's thread, above the
    /// frame's, never ran, and a host waited for it for ever. (Before the
    /// VBlank's handler counts, as swiWaitForVBlank.)
    static void waitVBlank();
    /// (Profile builds) how deep the thread that takes the VBlanks has been
    /// into its stack, in bytes; 0 otherwise.
    static std::uint32_t vblankWaiterPeak();

    /// Bytes the heap can still grow by. Not the same as "free memory" -- blocks
    /// already released back to the allocator are not counted -- but it is the
    /// number that says whether a level of a given size can still be loaded.
    std::size_t heapHeadroom() const;

    // SD data paths (only meaningful when hasFat). Mirrors the layout the asset
    // converter writes: <drive>/_nds/hl_nds/data/.
    //
    // What the game reads is in archives (Nitro Engine Advanced's NPAC, each
    // mounted as a drive of its own): one a map, holding all the map loads
    // in the order it loads it, and one for what belongs to no map. Opening a
    // file on a card is slow; a map used to be two hundred of them. Loose
    // beside the archives: what the game writes (saves, settings) and the
    // music, which is played off the card as it goes.
    //
    // Half-Life's files are in that folder itself, as they always were; an
    // expansion's in a folder of its own under it (HlGame.hpp: cardDir):
    // gameDir. What is the console's or Half-Life's alone -- the settings,
    // perf.txt, the relay's server.ini, a match's maps -- is in dataDir, as
    // it always was. The achievements are each game's: gameDir.
#ifdef HLDS_CHILD
    // (Sent the game: what it was sent is laid out as on a card.)
    std::string dataDir() const { return "air:/"; }
    std::string gameDir() const { return "air:/"; }
#else
    std::string dataDir() const { return fatDeviceCPP + "_nds/hl_nds/data/"; }
    /// The folder of the game being played (hldata::activeGame): dataDir
    /// for Half-Life, or an expansion's under it.
    std::string gameDir() const
    {
        return hldata::activeGame == hldata::kGameHalfLife ? halfLifeDir() : otherGameDir();
    }
#if HLDS_WITH(HALFLIFE)
    /// Half-Life's PlayStation 2 version is the one played, from its own
    /// folder (game/Version.hpp).
    bool ps2Folder = false;
    std::string halfLifeDir() const { return ps2Folder ? dataDir() + hldata::kPs2CardDir : dataDir(); }
#else
    std::string halfLifeDir() const { return dataDir(); }
#endif
    /// The game played has changed (gameDir): its common archive in place
    /// of the last one's.
    void remountCommon();
    std::string otherGameDir() const;
#endif
    /// A map's archive: maps/<name>.npac -- or, a map a host sent for a
    /// match (net/MapShare.hpp), the file it was put in.
    std::string mapArchive(const std::string &name) const
    {
#ifndef HLDS_CHILD
        if (!mapFileName_.empty() && name == mapFileName_)
            return mapFile_;
#endif
        return gameDir() + "maps/" + name + ".npac";
    }
#ifndef HLDS_CHILD
    /// The map `name` is to be read from `path`; clearMapFile: none is.
    void setMapFile(const char *name, const char *path)
    {
        mapFileName_ = name;
        mapFile_ = path;
    }
    void clearMapFile()
    {
        mapFileName_.clear();
        mapFile_.clear();
    }
#endif
    /// Inside the archive of the map being played: "level.0", "tex/...",
    /// "spr/...", "mdl/...", "snd/...".
#ifdef HLDS_CHILD
    // (Sent the game, there are no archives: the map's files, and the
    // common ones, are on the "air:" drive as they come -- net/AirDevice.hpp.
    // What the group's base has, the loaders borrow: net/GuestLoad.hpp.)
    std::string mapPath(const std::string &rel) const { return "air:/" + rel; }
    std::string commonPath(const std::string &rel) const { return "air:/" + rel; }
#else
    std::string mapPath(const std::string &rel) const { return "map:/" + rel; }
    /// Inside the card's common archive: "ui/...", "snd/...".
    std::string commonPath(const std::string &rel) const { return "common:/" + rel; }
#endif
    std::string texDir() const { return mapPath("tex/"); }
    /// Written by the game, never by the converter.
    std::string savesDir() const
    {
#if HLDS_WITH(HALFLIFE)
        return gameDir() + "saves/";
#else
        return dataDir() + "saves/";
#endif
    }
    /// The saves of the game being played (gameDir's): the saves' own code
    /// (game/SaveGame.cpp). (A match's maps' pictures are Half-Life's:
    /// savesDir.)
    std::string gameSavesDir() const
    {
#ifndef HLDS_CHILD
        if (hldata::activeGame != hldata::kGameHalfLife)
            return otherSavesDir();
#elif HLDS_WITH(DECAY)
        // (On the SD card of the console sent the game, beside the hosts'
        // files: HlDlSaves.hpp.)
        return "sd:/_nds/dl_hl_nds/saves/decay/";
#endif
        return savesDir();
    }
    /// Makes that folder, and those it is in: on the card of a console sent
    /// the game there may be none of them. Called as something is written.
    void makeGameSaves() const;
#ifndef HLDS_CHILD
    std::string otherSavesDir() const; ///< (an expansion's)
#endif
    std::string dataPath(const std::string &rel) const { return dataDir() + rel; }
    /// A file of the game being played (gameDir): its manifest, its music.
    std::string gamePath(const std::string &rel) const { return gameDir() + rel; }

    /// Put a map's archive in the place of whichever is mounted. False if
    /// it is not on the card (and then none is).
    bool mountMap(const std::string &name);
    void unmountMap();
    /// The common archive, if it is not mounted already. (The 3D engine
    /// lets go of every archive when it is brought up again: InitVideo.)
    void mountCommon();
#ifndef HLDS_CHILD
    /// How the map's and the common archive's files seek, as each was last
    /// mounted (NEA_NpacSeekInfo): one in more pieces on the card than the
    /// fast-seek table may hold seeks the slow way. Said in perf.txt
    /// (`mount:`) and, in a debug build, on the screen.
    NEA_NpacSeek mapSeek{}, commonSeek{};
#endif

    /// Why the game cannot start. Everything below Ok means the card does not
    /// carry a usable conversion, which would otherwise show up as a black
    /// screen rather than as anything the player could act on.
    enum class DataStatus
    {
        Ok,
        NoCard,       ///< no FAT device at all (no SD, or the flashcard's DLDI failed)
        NoData,       ///< the card is readable but holds no manifest: never converted
        OtherVersion, ///< converted by a converter this build does not match
        Damaged,      ///< a manifest that does not check out, or lists no maps
    };

    /// The version of the converter that made the card's data ("": not known).
    std::string dataVersion;

    /// Read the converter's manifest and with it the map to start in. Cheap --
    /// one small file -- and done before the 3D engine is up.
    /// (`multiplayer`, if given: the card's maps that a game between consoles
    /// can be played on -- each with its places to come in at, and whether
    /// it can be sent to a console without the game.)
    /// (`why`, if given: for OtherVersion, the two numbers that did not match.)
    /// (`madeBy`, if given: the version of the converter that made the data.)
    DataStatus ReadManifest(std::string &startMap, std::vector<hldata::NetMapInfo> *multiplayer = nullptr,
                            std::string *why = nullptr, std::string *madeBy = nullptr) const;
    /// ReadManifest's work, in the intro overlay (ManifestBody.cpp): read only
    /// through ReadManifest, its gate.
    DataStatus ReadManifestBody(std::string &startMap, std::vector<hldata::NetMapInfo> *multiplayer,
                                std::string *why, std::string *madeBy) const;

    /// Two lines of player-facing explanation for a status: what is wrong and
    /// what to do about it. Never null.
    static const char *DataStatusTitle(DataStatus s);
    static const char *DataStatusHint(DataStatus s);

private:
    bool videoReady_ = false;
    std::string mapMounted_; ///< the map whose archive is the "map" drive, if any
#ifndef HLDS_CHILD
    std::string mapFileName_, mapFile_; ///< (setMapFile)
#endif
};

extern Global global;
