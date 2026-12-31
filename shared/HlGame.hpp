#pragma once

// The games a card can hold: Half-Life, its two expansions, They Hunger (a
// mod on Half-Life, in three episodes) and Decay (the PlayStation 2 game's
// missions for two, as the mod of 2008 brought them to the PC).
//
// Each has its own folder of the player's game (steamDir, beside valve/),
// its own folder on the card (cardDir, under _nds/hl_nds/data/) and its own
// look: the colour its HUD and menus are drawn in. Half-Life's card folder
// is data/ itself, as it always was, so a card made before the expansions
// reads as Half-Life's.
//
// A DS plays Blue Shift and They Hunger as a DSi does; Opposing Force and
// Decay are a DSi's only (dsiOnly). Each game is a ROM of its own (build.py), so a console's
// program plays one, fixed when it is built (HLDS_GAME: HlGameBuild.hpp);
// the converter and the host suites play whichever they are given.

#include <cstdint>

#include "HlGameBuild.hpp"

namespace hldata
{
    enum GameId : std::uint8_t
    {
        kGameHalfLife = 0,
        kGameBlueShift = 1,
        kGameOpFor = 2,
        kGameHunger = 3,
        kGameDecay = 4,
        kGameCount = 5,
    };

    /// A DS colour: five bits of red, green and blue (r | g << 5 | b << 10).
    inline constexpr std::uint16_t gameRgb15(int r, int g, int b)
    {
        return static_cast<std::uint16_t>(r | g << 5 | b << 10);
    }

    /// (Its names are in it, not pointed at: the expansions' are then all
    /// in the DSi's memory with the rest of their part of the table.)
    struct GameInfo
    {
        char steamDir[8];   ///< the player's game folder, in small letters: valve, bshift, gearbox, hunger, decay
        char cardDir[9];    ///< under data/: "" (Half-Life), "bshift/", "gearbox/", "hunger/", "decay/"
        char heading[16];   ///< the title page's heading
        char startMap[13];  ///< where NEW GAME starts (liblist.gam's startmap)
        char trainMap[12];  ///< the training course (liblist.gam's trainmap); empty: none
        char trainName[16]; ///< ... as the title's row names it
        char uplinkMap[8];  ///< the demo; empty: none
        std::uint8_t weaponSlots;
        bool dsiOnly;
        bool achievements; ///< it has a set of them (HlAchievements.hpp: achSet)
        bool multiplayer;  ///< matches between consoles, Download Play; Decay's missions, played by two
        /// The title's animated logo is the game's own media/logo.avi or
        /// none: Half-Life's over another game's menu would name the wrong one.
        bool ownLogoOnly;
        /// The menu's background names the game itself: no animated logo
        /// is laid over it (They Hunger's, whose logo.avi banner would
        /// hide the title the background has).
        bool menuHasTitle;
        /// It opens on Valve's intro film (media/valve.avi, its own or
        /// Half-Life's). They Hunger starts straight on its title.
        bool valveIntro;
        /// The HUD's colours: the classic layout's and its dim half, and the
        /// 640 layout's (255, 160, 0 in Half-Life).
        std::uint16_t hud;
        std::uint16_t hudDim;
        std::uint16_t hud640;
        /// The menus' and touch screen's accent, faint, half and full
        /// (HlFont.hpp: kUiOrange), and a button being pressed (kUiPanelDown).
        std::uint16_t accent[3];
        std::uint16_t pressed;
    };

    inline constexpr GameInfo kHalfLifeInfo = {
        "valve", "", "HALF-LIFE", "c0a0", "t0a0", "HAZARD COURSE", "hldemo1", 5, false, true, true, false, false, true,
        gameRgb15(31, 20, 2), gameRgb15(14, 9, 1), gameRgb15(31, 20, 0),
        {gameRgb15(10, 5, 0), gameRgb15(20, 11, 0), gameRgb15(31, 20, 2)}, gameRgb15(12, 8, 2)};

    // (Each game's part on its own, not a table: a console's program, which
    // plays one game, keeps only its own.)
    // Blue Shift's HUD is (95, 95, 255).
    inline constexpr GameInfo kBlueShiftInfo =
        {"bshift", "bshift/", "BLUE SHIFT", "ba_tram1", "ba_hazard1", "HAZARD COURSE", "", 5, false, true, false, true, false, true,
         gameRgb15(11, 11, 31), gameRgb15(5, 5, 14), gameRgb15(11, 11, 31),
         {gameRgb15(4, 4, 10), gameRgb15(7, 7, 20), gameRgb15(11, 11, 31)}, gameRgb15(4, 4, 12)};
    // Opposing Force's is (0, 160, 0), and it has seven slots of weapons.
    inline constexpr GameInfo kOpForInfo =
        {"gearbox", "gearbox/", "OPPOSING FORCE", "of0a0", "ofboot0", "BOOT CAMP", "", 7, true, true, true, true, false, true,
         gameRgb15(0, 20, 0), gameRgb15(0, 9, 0), gameRgb15(0, 20, 0),
         {gameRgb15(0, 7, 0), gameRgb15(0, 13, 0), gameRgb15(0, 20, 0)}, gameRgb15(2, 9, 2)};
    // They Hunger's HUD is Half-Life's; its menus are in its titles' red
    // (200, 0, 0). It has no training course: NEW GAME offers its three
    // episodes instead (gameEpisodes). (liblist.gam's trainmap is the third
    // episode's first map, Steam's way of starting it.)
    inline constexpr GameInfo kHungerInfo =
        {"hunger", "hunger/", "THEY HUNGER", "thintro", "", "", "", 5, false, false, false, true, true, false,
         gameRgb15(31, 20, 2), gameRgb15(14, 9, 1), gameRgb15(31, 20, 0),
         {gameRgb15(9, 0, 0), gameRgb15(17, 1, 1), gameRgb15(25, 2, 2)}, gameRgb15(11, 2, 2)};

    // Decay's HUD is (212, 212, 212) for its first player, Gina Cross. Its
    // missions are one map each, all but the first and the last.
    inline constexpr GameInfo kDecayInfo =
        {"decay", "decay/", "DECAY", "dy_accident1", "", "", "", 5, true, false, true, true, false, false,
         gameRgb15(26, 26, 26), gameRgb15(12, 12, 12), gameRgb15(26, 26, 26),
         {gameRgb15(7, 7, 8), gameRgb15(15, 15, 16), gameRgb15(26, 26, 26)}, gameRgb15(9, 9, 10)};

    /// A game made of episodes that came out one after another: where each
    /// starts. Their maps are one chain, the end of one leading on into the
    /// next; NEW GAME asks which to start at.
    struct GameEpisodes
    {
        std::uint8_t count; ///< 0: the game is one story, started at its startMap
        char startMap[3][8];
        char label[3][28]; ///< NEW GAME's row for each (as trainName is the training's)
    };
    /// They Hunger's: Episode 1 opens on thintro (its startMap), Episode 2,
    /// "Rest in Pieces", on they16, Episode 3, "Rude Awakening", on they30.
    /// Each first map takes the player's things and gives its own.
    inline constexpr GameEpisodes kHungerEpisodes = {
        3,
        {"thintro", "they16", "they30"},
        {"EPISODE 1", "EPISODE 2: REST IN PIECES", "EPISODE 3: RUDE AWAKENING"}};
    inline constexpr GameEpisodes kNoEpisodes = {0, {}, {}};

    inline constexpr const GameEpisodes &gameEpisodes(GameId game)
    {
        return game == kGameHunger ? kHungerEpisodes : kNoEpisodes;
    }

    /// A game's part of the table.
    inline constexpr const GameInfo &gameInfo(GameId game)
    {
        switch (game)
        {
        case kGameBlueShift:
            return kBlueShiftInfo;
        case kGameOpFor:
            return kOpForInfo;
        case kGameHunger:
            return kHungerInfo;
        case kGameDecay:
            return kDecayInfo;
        default:
            return kHalfLifeInfo;
        }
    }

    /// Whose maps a card's are: the PC's, or those of the game's PlayStation 2
    /// version, which are not the same maps (activeEdition).
    inline constexpr std::uint8_t kEditionPc = 0, kEditionPs2 = 1;

    /// Half-Life's PlayStation 2 version's folder, under data/: a card may
    /// have it beside the PC's, each with its own maps, music and saves.
    inline constexpr char kPs2CardDir[] = "ps2/";
    /// A game's folder under data/, by whose maps are in it. (Decay's two
    /// versions have one folder between them: a card has one or the other.)
    inline constexpr const char *cardFolder(GameId game, std::uint8_t edition)
    {
        return game == kGameHalfLife && edition == kEditionPs2 ? kPs2CardDir : gameInfo(game).cardDir;
    }

    /// The game a folder of the player's is (its name, any case), or
    /// kGameCount for none of these.
    inline GameId gameFromFolder(const char *name)
    {
        for (int g = 0; g < kGameCount; ++g)
        {
            const char *a = gameInfo(static_cast<GameId>(g)).steamDir;
            const char *b = name;
            while (*a != '\0' && *b != '\0' && (*a == *b || (*b >= 'A' && *b <= 'Z' && *a == *b + 32)))
            {
                ++a;
                ++b;
            }
            if (*a == '\0' && *b == '\0')
                return static_cast<GameId>(g);
        }
        return kGameCount;
    }

    /// The game being played: a console's program's own, the converter's
    /// the one it cooks (Half-Life until it is told).
#ifdef HLDS_GAME
    inline constexpr GameId activeGame = static_cast<GameId>(HLDS_GAME);
#else
    inline GameId activeGame = kGameHalfLife;
#endif

    /// Whose maps the card has of the game: the PC's, or those of its
    /// PlayStation 2 version, which are not the same maps. The manifest says
    /// so, and a save is of one or of the other. (A console sent the game
    /// saves nothing to a card, and is not told.)
#ifdef HLDS_CHILD
    inline constexpr std::uint8_t activeEdition = kEditionPc;
#else
    inline std::uint8_t activeEdition = kEditionPc;
#endif

    /// Whether the title may have music: the PC's Half-Life is silent there.
    /// Its PlayStation 2 version's is not, and converters up to v0.8.0 left
    /// that one's track in the PC's folder.
    inline bool titleHasMusic() { return activeGame != kGameHalfLife || activeEdition != kEditionPc; }

#if HLDS_WITH(DECAY)
    /// The two players are alien slaves (Decay's last mission, dy_alien):
    /// their own hands and nothing else, no suit, yellow blood. The map says
    /// so (LogicKind::PlayerEquip's extra[2]), as a mission starts on it.
    inline bool slavePlayers = false;
    inline const char *playerRole(int seat)
    {
        return slavePlayers ? (seat == 0 ? "X-8973" : "R-4913") : (seat == 0 ? "Gina" : "Colette");
    }
#endif

    inline const GameInfo &activeGameInfo()
    {
        return gameInfo(activeGame);
    }
} // namespace hldata
