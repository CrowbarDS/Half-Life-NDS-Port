#pragma once

// The conversion as a whole: a game folder in, a card's worth of files out.
//
// This is the layer the command line and the GUI both drive. It owns the
// decisions that are about a RUN rather than about one file -- where things go
// on the card, which maps exist, what the manifest says afterwards -- and
// reports through plain callbacks, so that it knows nothing about a terminal
// or a window.

#include <utility>
#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "hlds/FarCells.hpp"
#include "hlds/LevelReport.hpp"
#include "hlds/PaletteStudy.hpp"
#include "hlds/Portals.hpp"
#include "hlds/SpriteCook.hpp"
#include "hlds/TitlesFile.hpp"
#include "HlGame.hpp"
#include "HlManifest.hpp"
#include "hlds/LightBake.hpp"

namespace hlds
{
    struct PackReport; // (Pack.hpp)

    /// `git describe` when it was built (cmake/Version.cmake).
    extern const char kConverterVersion[];
    /// How maps are cooked, by number: the installer cooks every map again
    /// when it changes, whatever the version says. 2: numbers read and
    /// written with a '.' whatever the system's locale (NumberText.hpp);
    /// before, a French or German system's installer cooked ".2" as 0.
    inline constexpr int kCookRecipe = 2;
    /// The first release whose maps are the ones this converter would make:
    /// a card's from then on are not converted again for a new version, its
    /// programs alone are put on it (CardState.hpp's mapsStand). To be set to
    /// the next release whenever a change makes maps, or what they share,
    /// come out otherwise -- and with it, players convert again.
    inline constexpr const char *kMapsSince = "v0.8.0";
    /// The map a new game of Half-Life starts in (another game's: HlGame.hpp).
    inline constexpr const char *kDefaultStartMap = "c0a0";

    struct ConvertOptions
    {
        /// The game's folder: Half-Life's "valve", or an expansion's beside
        /// it ("bshift", "gearbox").
        std::filesystem::path gameDir;
        /// A translation's folder beside it (valve_french): each file it has
        /// is taken in place of the game's -- text, voices, the credits'
        /// letters. Empty: the game as it is (English).
        std::filesystem::path languageDir;
        /// Which game gameDir is (HlGame.hpp). kGameCount: told by the
        /// folder's name (gameOfFolder).
        hldata::GameId game = hldata::kGameCount;
        /// Whose maps (HlGame.hpp's kEdition*): told by gameDir if there is
        /// one. With none (the card's archives made again), Half-Life's
        /// folder on the card is by it (hldata::cardFolder).
        std::uint8_t edition = hldata::kEditionPc;
        /// An expansion's: Half-Life's folder and its translation's, which
        /// the expansion falls back to for what it has not got of its own,
        /// as the game itself does. Empty baseDir: "valve" beside gameDir.
        std::filesystem::path baseDir;
        std::filesystem::path baseLanguageDir;
        /// An add-on's folder beside the game's (decay_addon): each file it
        /// has is taken in place of the game's, as the game itself does with
        /// "Allow custom addon content". Empty: the one there is, if `addon`.
        std::filesystem::path addonDir;
        bool addon = true;
        /// Half-Life's, Blue Shift's and Opposing Force's: the models of the
        /// high definition pack beside the game (hdFolder: valve_hd) in place
        /// of its own, as the game does with "Enable HD models". Its models
        /// only. hdDir, baseHdDir (Half-Life's, an expansion's to fall back
        /// to): the converter's to fill in.
        bool hd = false;
        std::filesystem::path hdDir, baseHdDir;
        std::filesystem::path cardRoot; ///< the root of the SD card
        /// Where the converter keeps its own files -- levels, textures,
        /// models and sounds one by one, which the card's archives are then
        /// made from, and which the next run finds again instead of making.
        /// Empty: a folder beside the card's, named after it ("<card>-stage").
        std::filesystem::path stageRoot;
        /// Where a game folder with pak archives (They Hunger's) is unpacked
        /// to be read (PakFile.hpp: unpackedGame). Empty: the user's cache
        /// (defaultGameCache).
        std::filesystem::path gameCache;
        bool compress = true; ///< LZ77 inside the archives, where it pays (NpacWriter.hpp)
        std::filesystem::path ptexconv; ///< empty: look for it
        bool textures = true;
        /// How many of the machine's threads the converter keeps busy: maps
        /// cooked at once (no more than six, three in a 32-bit program, for
        /// the memory each takes), and textures being encoded at once (one
        /// ptexconv each, which is most of the work). 0: as many as suit the
        /// computer (WorkPlan.hpp). Maps at once are held to its memory
        /// either way.
        int jobs = 0;
        bool streamTextures = true; /// stream the plain textures only worn by world
        double lightScale = LightBake::kDefaultScale;
        double lightPower = LightBake::kDefaultPower;
        bool guardedMerges = true; ///< CookOptions::guardedMerges
        bool groupByLeaf = true;   ///< CookOptions::groupByLeaf
        std::string startMap; ///< empty: keep the manifest's, or the default
        /// For a DS with an Expansion Pak too: a map a DS has a cut for gets
        /// "pak.cut" beside it (HlDsCut.hpp), reckoned with what the Pak
        /// takes off the heap. The same models and sounds: the card still
        /// plays on a DS without one.
        bool pakTier = false;
        /// Sprites whose atlas form is forced, by name (spriteName: "flare1");
        /// any other is Auto, whichever form is nearer its picture.
        std::map<std::string, SpriteFormat> spriteFormats;
        /// Told of the parts of a run that are no map's: a phrase each.
        std::function<void(const std::string &)> status;
    };

    /// What the plan for a map's textures was made from (--texture-report):
    /// in texels and colours, so that two games' maps can be compared.
    struct TextureReport
    {
        /// The most one place lists of the streamed textures: seen all round
        /// (what they are sized by), and by its PVS.
        struct View
        {
            int leaf = 0, textures = 0;
            int at[3] = {0, 0, 0}; ///< the middle of that leaf
            long whole = 0;        ///< the most any place asks for before any is halved
            long planned = 0;      ///< ... and as they are cooked
            long colours = 0;      ///< the most their palettes come to
        };
        bool made = false; ///< false: the map streams none
        View round, pvs;
        long pool = 0; ///< video memory for all of it
        long sky = 0, skins = 0, heldSkin = 0, spareSkins = 0, finerSkins = 0, resident = 0;
        long region = 0; ///< what is left for the streamed ones of one view
        int halved[4] = {0, 0, 0, 0}; ///< streamed textures not halved, once, twice, more
        long wholeTexels = 0, keptTexels = 0; ///< all of them, before and after
        std::vector<std::string> finer, finerRefused;
        int colourBudget = 0, coloursUsed = 0, residentColours = 0;
        int skinColours = 0, skinPalettes = 0;
        double coloursEach = 0; ///< a 4x4 texture's palette, on average
        /// The round view's textures and the skins, largest first.
        struct Item
        {
            std::string name;
            int width = 0, height = 0, halvings = 0, colours = 0;
            long texels = 0;
        };
        std::vector<Item> viewed, models;
    };

    struct MapResult
    {
        std::string name;
        bool ok = false;
        std::string error;
        std::vector<std::string> warnings;
        std::size_t levelBytes = 0;
        int surfaces = 0;
        int faces = 0;        ///< drawn faces before grouping
        int faceVertices = 0; ///< vertices one face at a time would cost
        int vertices = 0;     ///< vertices actually cooked
        int streamKb = 0;
        int worstPolygons = 0;
        int worstVertices = 0;
        int pvsWorstPolygons = 0; ///< CookReport::pvsWorstPolygons
        /// A DSi's finer runs (CookReport::dsiFine*): how many surfaces, the
        /// polygons they add, their words, and the worst view with them.
        int dsiFineSurfaces = 0, dsiFinePolygons = 0, dsiFineKb = 0, dsiWorstPolygons = 0, dsiWorstVertices = 0;
        double dsiErrorBefore = 0, dsiErrorAfter = 0;
        /// Its sky's sides round the horizon twice as fine on a DSi, and
        /// what of the room for streamed textures that would have left.
        bool skyFiner = false;
        int skyRoomKb = 0;
        /// Liquids cut for water that ripples (CookReport::water*): how
        /// many, how many could not be, what they add, their size, and the
        /// worst view with them (on a DSi, with its finer runs too).
        int waterSurfaces = 0, waterRefused = 0, waterPolygons = 0, waterVertices = 0, waterKb = 0;
        int waterWorstPolygons = 0, waterWorstVertices = 0, dsiWaterWorstPolygons = 0, dsiWaterWorstVertices = 0;
        /// Models with chrome, their chrome batches, and the texels of
        /// their skins its pictures take (ModelCookReport::chrome*).
        int chromeModels = 0, chromeBatches = 0, chromeTexels = 0;
        int pvsWorstVertices = 0;
        int farUnits = 0;
        /// Of a heavy map (HeavyMaps.hpp): the pairs of leaves that see each
        /// other, as the map has them and as they are kept (StrictVis.hpp);
        /// and what its cook joined, merged and copied.
        long long seenBefore = 0, seenAfter = 0;
        int mergedBrushes = 0, mergedFaces = 0, joinedGlows = 0;
        FarCellReport farCells;
        int portals = 0;
        int surfacesSpanningLeaves = 0;
        std::vector<SeenWorst::Hotspot> hotspots;
        int texturesUsed = 0;
        int texturesEncoded = 0;
        /// The colour curves (TextureCook.hpp's measureColourCurves): the
        /// textures measured, their points encoded and found in the stage,
        /// the points' stage files and those beyond the plan's own colours
        /// (KB), and the time they took beside the textures' own cook.
        int curveTextures = 0, curveEncoded = 0, curveReused = 0, curveStageKb = 0, curveExtraKb = 0;
        int curveMs = 0, textureMs = 0;
        /// The colours shared out again (rebalanceColours): whether they
        /// were, how many textures have more and fewer, the most one lost
        /// and gained (dB), all of them before and after (dB over every
        /// texel), and their palettes' bytes before and after.
        bool colourPlanApplied = false;
        int coloursUp = 0, coloursDown = 0;
        double colourWorstLossDb = 0, colourBestGainDb = 0, colourPsnrBefore = 0, colourPsnrAfter = 0;
        int colourPaletteBefore = 0, colourPaletteAfter = 0;
        int texelKb = 0;
        int streamedTextures = 0;   ///< (0 when the map's textures are not streamed)
        int streamWorstViewKb = 0;  ///< texels the worst view lists of them (seen all round)
        int streamPvsViewKb = 0;    ///< ... the worst PVS lists of them
        int streamRegionKb = 0;     ///< what they may take of one view
        int streamResidentKb = 0;   ///< and what the rest of its 4x4 textures take for good
        int streamTotalKb = 0;      ///< all the streamed textures together
        TextureReport textures;
        int alphaTexelKb = 0; ///< A3I5 texels, a byte each
        int brushes = 0;
        int logicRecords = 0;
        /// The map's own decals laid as the game lays them (CookReport).
        int marksLaid = 0, marksNowhere = 0, marksCut = 0, markPieces = 0, markPolygons = 0, markBytes = 0;
        int unsupportedEntities = 0; ///< entities whose class the port does not handle yet
        int heldPlaces = 0; ///< places the map keeps the player shut in or still (HeldPlaces)
        int heldSkins = 0;  ///< models seen close from them, whose skins are made smaller last
        /// Skins laid out for the map's heads (kModelSkinSet); of them, those
        /// with room kept for spare heads (one who may come from next door
        /// with a head the map's skin has not), and the texels that room is;
        /// and those whose heads the cook's prediction missed (made again).
        int laidSkins = 0, spareSkins = 0, spareTexels = 0, headGuessesOff = 0;
        int unsupportedClasses = 0;
        /// ... which, and how many of each ("monster_flyer" 3, ...).
        std::vector<std::pair<std::string, int>> unsupported;
        int models = 0;      ///< models cooked for the map's actors
        int actors = 0;
        int modelKb = 0;     ///< their files, skins apart
        int modelKbDsi = 0;  ///< ... as a DSi loads them (with the game's own meshes on top)
        /// Their triangles, one of each, added up: at the finest level a DS
        /// has, at the coarsest, and as the game has them (a DSi's finest).
        int modelTriangles = 0;
        int modelTrianglesFar = 0;
        int modelTrianglesFull = 0;
        int modelTexelKb = 0; ///< their skins, in texels
        /// The marks' sheet (UiCook's MarkSheet): its height, the cells it
        /// fills, and the map's own pictures named and given a cell.
        int markSheetHeight = 0, markCells = 0, markOwnWanted = 0, markOwnKept = 0;
        /// A map a console may be sent: its textures as that console has
        /// them, all at once (K texels), and how many are smaller there.
        int guestTexelKb = 0;
        int guestShrunk = 0;
        int sounds = 0;       ///< sounds the map plays
        int soundKb = 0;      ///< what they take in memory on the console
        int soundsHalved = 0; ///< of them, cooked at half the rate to fit
        /// A DS's heap (HlDsRoom.hpp): what the map needs of it before its
        /// sounds (0: not reckoned); what that leaves for them (negative:
        /// short without any); how far its models were made lighter (0: not).
        std::size_t dsNeedBeforeSounds = 0;
        long dsSpareKb = 0;
        int dsLeanStep = 0;
        /// What a DS leaves out of the level (HlDsCut.hpp's flags; 0: nothing).
        int dsCut = 0;
        /// ... and one with an Expansion Pak (ConvertOptions::pakTier; -1:
        /// none made), and what that leaves for its sounds, in KB.
        int pakCut = -1;
        long pakSpareKb = 0;
        bool dsWeaponSkins = false; ///< ... the weapons' skins smaller on a DS
        /// How many models of what breaks a DS loads, having the room (else
        /// they are a DSi's only, and a DS throws patches of the texture).
        int dsBreakGibs = 0;
        /// Of the models only a monster from next door wears, how many a DS
        /// loads, having the room, and how many it leaves (a DSi's only:
        /// that monster stays behind on a DS).
        int dsVisitorModels = 0, dsVisitorLeft = 0;
        /// ... the models' animation keys read from the card (kDsCutKeys):
        /// the cache a DS keeps of them, in KB.
        int dsKeyCacheKb = 0;
        /// ... and what a DS holds of it, in KB: its level, its models, the
        /// weapons' skins kept in main memory.
        int dsLevelKb = 0, dsModelKb = 0, dsSkinKb = 0;
        int soundKbDsi = 0;   ///< what they take on a DSi, which has the better copies
        int soundsTwinned = 0; ///< how many have a better copy for a DSi
        int soundsMissing = 0; ///< named by the map, not in the game folder
        int sprites = 0;       ///< sprites the map draws
        int spriteTexelKb = 0; ///< what their atlases take of texture memory
        int spritesMissing = 0;
        int spritesA5i3 = 0; ///< of them, encoded in A5I3 (the rest A3I5)
        int musicTracks = 0;  ///< tracks of music the map starts
        int pathNodes = 0;     ///< where what walks may stand
        int pathLinks = 0;     ///< ... and the ways between
        int pathDoorLinks = 0; ///< of them, through a door or something that breaks
        int pathRefused = 0;   ///< links of the game's graph the console's walk could not make
        int pathDrops = 0;     ///< ways down added
        int pathTooLong = 0;   ///< links longer than the format holds, left out
        int pathLongest = 0;   ///< the longest link kept, units
        bool pathFromGraph = false; ///< from the game's own graph (maps/graphs)
        int archiveKb = 0;    ///< the map's archive on the card
        int archiveRawKb = 0; ///< what is in it, inflated
        int archiveMembers = 0;
        std::uint32_t archiveIndexBytes = 0; ///< PackReport::indexBytes
        int keptSoundKb = 0; ///< PackReport::keptSoundBytes
        PaletteStudy palettes; ///< PackReport::palettes
        /// The cooked level's sections, and what paging its geometry would save.
        LevelReport level;
    };

    /// What was cooked for the card as a whole (UiCook.hpp).
    struct CommonResult
    {
        int fonts = 0;     ///< of hldata::kFontCount
        bool hud = false;  ///< the head-up display's pictures
        bool loading = false;
        bool menu = false;  ///< the menu's background
        bool logo = false;  ///< the animated title
        bool intro = false; ///< the Valve intro (its pictures, and its sound)
        bool titleMusic = false; ///< the title's music (media/gamestartup.mp3)
        bool icons = false; ///< the weapons' pictures for the touch screen
        bool title = false; ///< the game's title
        int sounds = 0;    ///< the menu's
        std::vector<std::string> warnings;
        /// What each map sent to a console with no card takes of its memory
        /// (HlGuest.hpp): a line each, for the report.
        std::vector<std::string> guest;
        /// ... and the same, by map, for the manifest.
        struct Guest
        {
            std::uint32_t peak = 0;
            bool fits = false;
        };
        std::map<std::string, Guest> guestByMap;
    };

    class Converter
    {
    public:
        explicit Converter(ConvertOptions options);

        /// <card>/_nds/hl_nds/data -- the DS builds the same path
        /// (Global::rootDir). Half-Life's files are there; an expansion's in
        /// a folder of its own under it, and those of Half-Life's
        /// PlayStation 2 version (gameDataDir).
        static std::filesystem::path dataDir(const std::filesystem::path &cardRoot);
        /// The data folder of `game` on the card: dataDir's, or under it.
        static std::filesystem::path gameDataDir(const std::filesystem::path &cardRoot, hldata::GameId game,
                                                 std::uint8_t edition = hldata::kEditionPc);
        /// The game this converter cooks (told by its folder when not said).
        hldata::GameId game() const { return options_.game; }
        /// This game's data folder on the card.
        std::filesystem::path cardDir() const { return gameDataDir(options_.cardRoot, options_.game, options_.edition); }

        /// What can be checked before any work is done: the folders exist, the
        /// game folder holds maps, the encoder can be found. Empty when all is
        /// well, else a sentence for the user.
        std::string preflight() const;

        /// The game's maps, lower-case, without extension, sorted.
        std::vector<std::string> listMaps() const;

        /// Cook what belongs to the card, not to a map: the fonts, the
        /// head-up display, the loading picture, the menu's sounds. Whatever
        /// the game folder has not got is said and gone without.
        CommonResult cookCommon();
        /// What the last cookMaps made of that.
        const CommonResult &common() const { return common_; }

        /// The stage's data folder, laid out as the card's used to be.
        std::filesystem::path stageDir() const;

        /// Cook one map and its textures into the stage. Does not make its
        /// archive, nor touch the manifest: cookMaps does both.
        MapResult cookMap(const std::string &name);
        /// cookMap and the map's archive, with what either throws caught:
        /// a map that fails that way has failed, and nothing else. `cancel`,
        /// if given, stops it part way (between its stages and its
        /// textures): it has then failed, with the error "stopped".
        MapResult cookOneSafely(const std::string &name, const std::atomic<bool> *cancel = nullptr);

        /// Make the card's archives again from what is in the stage, cooking
        /// nothing, and write the manifest. Returns the number that failed.
        int packAll(const std::function<void(const MapResult &)> &done, std::string &error);

        /// Cook several maps and then write the manifest, which lists every
        /// map cooked now or by an earlier run that is still on the card
        /// (the others are kept: cardMode Add). `progress` is called before
        /// each map with its index; `cancel`, if given, is checked between
        /// maps and between a map's textures (a map stopped that way has
        /// failed), and a run cancelled leaves its archives as they are, with
        /// no new manifest. `cookOne`, if given, cooks a map and makes its
        /// archive in place of cookOneSafely (the installer's, in a program
        /// of its own: a map that brings that down takes nothing else with
        /// it). `drop`: maps taken off the card once these are cooked (the
        /// rest of the game's, to have these alone: Replace). Returns the
        /// number that failed.
        int cookMaps(const std::vector<std::string> &names,
                     const std::function<void(std::size_t, const std::string &)> &progress,
                     const std::function<void(const MapResult &)> &done,
                     const std::atomic<bool> *cancel, std::string &error,
                     const std::function<MapResult(const std::string &)> &cookOne = {},
                     const std::vector<std::string> &drop = {});

        /// The maps on the card, by their archives: lower-case, sorted.
        std::vector<std::string> cardMaps() const;
        /// Take `names` off the card -- each map's archive, its streams for
        /// a console with no card, its level in the stage -- and make what
        /// the card's maps share again from those left: the common archive,
        /// Download Play's, the music they start, the manifest. Cooks
        /// nothing, and needs no game folder. Returns how many were there,
        /// or -1 if the manifest was not written (`error`).
        int removeMaps(const std::vector<std::string> &names, std::string &error);

    private:
        bool findMap(const std::string &name, std::filesystem::path &out) const;
        void packInto(MapResult &result) const;
        bool writeManifest(std::string &error) const;
        /// What a run ends with, of the card's maps (cardMaps), whichever
        /// run cooked them: the common archive, Download Play's, the music
        /// none of them starts gone, the icon, the manifest.
        bool finishCard(std::string &error);
        /// Each map of `names` off the card and out of the stage's levels;
        /// how many archives went.
        int forgetMaps(const std::vector<std::string> &names);
        void dropUnusedMusic();
        /// The stage was made with another choice of add-on (Decay's) or of
        /// high definition models, or with others: it starts again empty, as what all the maps share
        /// is made of all it holds, and some of that is made only if it is
        /// not there.
        void startStageOfAddon();
        /// ... and the common archive's old members, which stand in for what
        /// the stage has not got, are let go once the stage has every map.
        void dropCommonOfOldAddon(const std::vector<std::string> &maps);
        /// A warning, if the common archive lacks a shared weapon's picture.
        void sayMissingSkins(const PackReport &report);
        /// The game's own icon on the card (GameIcon.hpp's gameIcon); none if
        /// it has none to use.
        void writeIcon();
        /// The air archives (Pack.hpp, packAir) of the staged maps, by group.
        void packAirGroups();

        ConvertOptions options_;
        /// Why a game folder's pak archives could not be unpacked (preflight
        /// says it); empty if they were, or it has none.
        std::string unpackError_;
        CommonResult common_;
        const std::atomic<bool> *cancel_ = nullptr; ///< only during cookMaps, or cookOneSafely given one
    };
    /// Which chapter `map` is part of: the name, in the game's titles.txt,
    /// of that chapter's title. A map that opens a chapter says so itself
    /// (its worldspawn's "chaptertitle"); the others are of the chapter
    /// opened by the map whose name is most like theirs -- of those that
    /// share their first four letters, the last one at or before them (or
    /// the first, if they all come after: c3a2 is of the chapter c3a2e
    /// opens); failing that, the last one before them of any name. A title
    /// that says nothing (titles.txt has some) opens no chapter. `titled`:
    /// each map that names a title, and the title -- by map name, sorted.
    std::string chapterOf(const std::string &map, const std::vector<std::pair<std::string, std::string>> &titled);
    /// Every map in the game's folder that names a chapter's title, and the
    /// title: read out of each map's own entities.
    /// The game a folder of the player's is: by its name (valve, bshift,
    /// gearbox); any other (a mod) is taken for Half-Life.
    hldata::GameId gameOfFolder(const std::filesystem::path &gameDir);
    /// The game's name as its folder gives it (liblist.gam's `game`: "Blue
    /// Shift"); empty if it does not.
    std::string gameTitle(const std::filesystem::path &gameDir);
    /// Half-Life's folder ("valve", any case) beside `gameDir`; empty if none.
    std::filesystem::path baseFolder(const std::filesystem::path &gameDir);
    /// The add-on's folder beside `gameDir` that is used unasked; empty if
    /// none. Decay's alone (decay_addon, where its classic pack goes: the
    /// game's own models are made for a PC): another game's may well be
    /// there for a finer picture than a DS has room for.
    std::filesystem::path addonFolder(const std::filesystem::path &gameDir);
    /// The high definition pack's folder beside `gameDir` (valve_hd,
    /// bshift_hd, gearbox_hd); empty if there is none, or for another game.
    std::filesystem::path hdFolder(const std::filesystem::path &gameDir);
    /// What tells the packs a game would be converted with (`addon`, `hd`)
    /// from others: addonStamp of each. Empty for none.
    std::string packsStamp(const std::filesystem::path &gameDir, bool addon, bool hd);
    /// What tells an add-on from another, or from itself changed: how many
    /// files it has, their bytes and the newest's date. Empty for no folder.
    std::string addonStamp(const std::filesystem::path &addonDir);
    /// The folders a game's files are looked for in, the first to have one
    /// giving it: the add-on's, the translation's, the game's own, then (an expansion's)
    /// Half-Life's translation's and Half-Life's.
    std::vector<std::filesystem::path> gameFolders(const ConvertOptions &options);
    /// The translations installed beside `gameDir` (Steam's valve_french:
    /// "french"), in order: folders named after it plus "_<language>" with a
    /// titles.txt or a resource/<folder>.txt (valve_hd has neither).
    std::vector<std::string> gameLanguages(const std::filesystem::path &gameDir);
    /// Translation `language`'s folder beside `gameDir`; empty if there is none.
    std::filesystem::path languageFolder(const std::filesystem::path &gameDir, const std::string &language);
    /// Sets `options`' translation folders for `language` ("english" or
    /// empty: none): the game's (valve_french) and, for an expansion,
    /// Half-Life's as well (gearbox_french has nothing of its own; the
    /// voices it shares with Half-Life are in valve_french). False if
    /// neither folder has that translation.
    bool chooseLanguage(ConvertOptions &options, const std::string &language);

    std::vector<std::pair<std::string, std::string>> chapterTitles(const std::filesystem::path &gameDir,
                                                                   const TitlesBook *titles);

    /// The file in the game's media folder that the game's CD track `track`
    /// is (2..28; null for any other): not in their order -- the Steam game
    /// has them by its own names, each tagged with the track it was
    /// ("AudioTrack NN"; Half-Life16, untagged, is the one left, 15).
    const char *cdTrackFile(int track);
} // namespace hlds
