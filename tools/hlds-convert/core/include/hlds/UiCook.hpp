#pragma once

// What is cooked once for the card, not for a map (shared/HlUi.hpp): the
// game's fonts, the pictures of its head-up display, its loading picture.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "HlUi.hpp"
#include "hlds/HudScript.hpp"
#include "hlds/LevelWriter.hpp"
#include "hlds/SpriteCook.hpp"
#include "hlds/TextureImage.hpp"
#include "hlds/WadFile.hpp"

namespace hlds
{
    /// One lump of a WAD by its name (any case), whatever it is.
    bool readWadLump(const std::filesystem::path &wad, const std::string &name, std::vector<std::uint8_t> &out,
                     std::string &error);

    /// A font as the game keeps one: a picture 256 wide, and for each of 256
    /// characters where in it its glyph starts and how wide it is.
    struct QFont
    {
        int rowHeight = 0;
        int imageHeight = 0;
        struct Glyph
        {
            std::uint16_t start = 0; ///< y * 256 + x
            std::uint16_t width = 0;
        } glyphs[256];
        std::vector<std::uint8_t> pixels;  ///< 256 * imageHeight indices
        std::vector<std::uint8_t> palette; ///< 256 RGB triples
    };
    bool parseQFont(const std::vector<std::uint8_t> &lump, QFont &out, std::string &error);

    /// The file the console reads (HlUi.hpp: FontHeader and what follows),
    /// for characters 32 to 127. `outlined`: the game's menu fonts, which are
    /// a light letter with a dark edge; otherwise how bright a pixel is is
    /// how solid.
    std::vector<std::uint8_t> cookFont(const QFont &font, bool outlined, bool accented = true);

    /// Whether `bytes` are a font the console takes whole: it opens as the
    /// console opens one (HlUi.hpp, FontView), and is exactly as long as
    /// its header says -- nothing cut off, nothing after.
    bool fontWhole(const std::vector<std::uint8_t> &bytes);

    /// A plain picture lump (the game's "qpic").
    bool parseQPic(const std::vector<std::uint8_t> &lump, IndexedImage &out, std::string &error);

    /// Where a weapon's script (its "ammo" row) says a picture of its
    /// ammunition is: in `sprite`, the square at (x, y), `side` wide. No
    /// sprite: none.
    struct HudAmmoPiece
    {
        const SprFile *sprite = nullptr;
        int x = 0, y = 0, side = 0;
    };

    /// The head-up display's texture, laid out as HlUi.hpp says, from the
    /// game's 320-wide set (sprites/320hud2.spr and crosshairs.spr); `more`,
    /// Opposing Force's own kinds of ammunition in kHudAmmoMore* order.
    RgbaImage hudAtlas(const SprFile &hud, const SprFile &crosshairs, const std::vector<HudAmmoPiece> &more = {});

    /// ... and the one of the 640-wide set (HlUi.hpp: kHud640File), each
    /// piece averaged down to 0.4 of its size: `hud7` .. `hud9` are
    /// sprites/640hud7..9.spr, `pain` 640_pain.spr.
    RgbaImage hudAtlas640(const SprFile &hud7, const SprFile &hud8, const SprFile &hud9, const SprFile &pain,
                          const SprFile &crosshairs, const std::vector<HudAmmoPiece> &more = {});

    /// The pictures of how a train the player drives is going (HlUi.hpp:
    /// kHudTrainFile), from sprites/640_train.spr.
    RgbaImage hudTrainPictures(const SprFile &train);

    /// Capture the Flag's pictures (HlUi.hpp: kHudCtfFile): the 640 pieces
    /// the game's hud.txt (`pieces`) has for them, each averaged down to its
    /// place, from the sprites `sheetOf` gives by name (null: not there).
    /// False, and nothing made, if any is missing.
    bool hudCtfPictures(const std::vector<HudPiece> &pieces,
                        const std::function<const SprFile *(const std::string &)> &sheetOf, RgbaImage &out);

    /// The pictures of what the player takes, and of how one stands in
    /// Decay (HlUi.hpp: kHudPickupsFile), for `game`: the items' and the
    /// stances' 640 pieces of its hud.txt (`pieces`; a stance it does not
    /// name is looked for where Decay's sprite has it), and each weapon's
    /// (`weapons`, by kWeapon*: its script's 640 "weapon" piece; no sprite,
    /// none), from the sprites `sheetOf` gives by name (null: not there).
    /// Each at 0.4, or as much smaller as fits its cell, as far from the
    /// cell's right edge as the game has it from the screen's; one that is
    /// missing is left empty. How many were made goes to `made`.
    RgbaImage hudPickupPictures(int game, const std::vector<HudPiece> &pieces, const std::vector<HudPiece> &weapons,
                                const std::function<const SprFile *(const std::string &)> &sheetOf, int &made);

    /// An alien slave's display (HlUi.hpp: kSlaveSightTexture): the 640
    /// pieces Decay's hud.txt (`pieces`) has for it and the digits, the same
    /// way. False, and nothing made, if any is missing.
    bool slaveSightPictures(const std::vector<HudPiece> &pieces,
                            const std::function<const SprFile *(const std::string &)> &sheetOf, RgbaImage &out);

    /// A map's own pictures on the screen (HlUi.hpp: kHudIconsTexture):
    /// each of `pieces` (its ctf_hudicons', by cell) averaged down to 0.4,
    /// at the left of its cell, from the sprites `sheetOf` gives by name
    /// (null: not there, and its cell left empty), what of it is past the
    /// sprite's edge left out. How many could not be drawn goes to
    /// `missing`.
    RgbaImage hudIconPictures(const std::vector<HudIconPiece> &pieces,
                              const std::function<const SprFile *(const std::string &)> &sheetOf, int &missing);

    /// The sniper rifle's sight (HlUi.hpp: kScopeFile): the top left quarter
    /// of the `side` square at (x, y) of `sheet` -- the "zoom" crosshair's --
    /// made kScopeQuarter square, a texel there set where any of the lines
    /// under it is, so that no thin line is lost; in a kScopeSize square of
    /// two bits a texel (colour 1 the lines', in their colour; 0 nothing).
    /// False if the square is not in the sheet or has no lines.
    bool scopeQuarter(const RgbaImage &sheet, int x, int y, int side, std::vector<std::uint8_t> &texels,
                      std::vector<std::uint8_t> &palette);
    /// ... of the `wide` by `high` piece at (x, y), its quarter made
    /// `across` by `down`, in a `width` by `height` texture (They Hunger's
    /// rifles' sight: kThScopeFile).
    bool scopeQuarter(const RgbaImage &sheet, int x, int y, int wide, int high, int across, int down, int width,
                      int height, std::vector<std::uint8_t> &texels, std::vector<std::uint8_t> &palette);

    /// The weapons' pictures for the touch screen's slots (HlUi.hpp:
    /// IconsHeader and what follows), from the game's 320-wide set
    /// (sprites/320hud1.spr): what each picture fills of its box, fitted
    /// into `width` by `height` by averaging (never enlarged), how bright
    /// it was becoming how solid it is, in four steps.
    std::vector<std::uint8_t> weaponIcons(const SprFile &hud, int width = hldata::kWeaponIconWidth,
                                          int height = hldata::kWeaponIconHeight);
    /// ... or each from a sheet of its own (icon n, weapon n + 1, from
    /// sources[n]: its 80 by 20 box at x, y; none, a blank icon), as a
    /// weapon's script says (HudScript.hpp).
    struct IconSource
    {
        const RgbaImage *sheet = nullptr;
        int x = 0, y = 0;
    };
    std::vector<std::uint8_t> weaponIcons(const std::vector<IconSource> &sources, int width = hldata::kWeaponIconWidth,
                                          int height = hldata::kWeaponIconHeight);

    /// A picture and what it is called.
    struct NamedPicture
    {
        std::string name;
        RgbaImage picture;
    };
    /// The spray logos (HlUi.hpp: kLogosFile, LogosView), of `pictures` in
    /// their order (no more than kLogosMost; names cut to fit): each made
    /// kLogoSize square by averaging, how bright it is becoming how solid.
    std::vector<std::uint8_t> logoAtlas(const std::vector<NamedPicture> &pictures);

    /// The game's title for the top screen (HlUi.hpp: kTitleFile): the two
    /// halves of it in the 320-wide set (sprites/320hud3.spr), side by
    /// side, as one picture of the icons' form.
    std::vector<std::uint8_t> titlePicture(const SprFile &hud);
    /// A piece of the title: where it is in its sheet (sprites/hud.txt's
    /// rect).
    struct TitlePiece
    {
        const RgbaImage *sheet = nullptr;
        int x = 0, y = 0, w = 0, h = 0;
        /// It starts a row of its own, under the ones before (Opposing
        /// Force's OPPOSING FORCE, under its HALF-LIFE).
        bool below = false;
    };
    /// ... the same of `pieces`, side by side from the left, each made
    /// `shrink` times smaller (a 640 set's, 2: each pixel the mean of four);
    /// kTitleHeight a row.
    std::vector<std::uint8_t> titlePicture(const std::vector<TitlePiece> &pieces, int shrink);

    /// The game's emblem for the touch screen's pad (HlUi.hpp: kEmblemFile):
    /// `picture` made no bigger than kEmblemSize square by averaging, how
    /// bright and solid a pixel is becoming how solid it is drawn.
    std::vector<std::uint8_t> emblemPicture(const RgbaImage &picture);

    /// A map's marks' sheet (HlUi.hpp: kDecalSheetTexture): which pictures,
    /// where. The game's a fight leaves (its holes, its blood, an alien's,
    /// its scorches; glass's cracks if it has glass that breaks), the
    /// game's its infodecals name, then its own (`own`, by number from
    /// kDecalMapFirst: their names and sizes) while there is room -- 256 by
    /// 64 or 128 (a texture's sides are powers of two). A picture 16
    /// across takes a quarter of a cell.
    struct MarkSheet
    {
        int height = hldata::kDecalAtlasSize;
        std::vector<hldata::DecalCell> cells;
        std::vector<std::string> names; ///< by cell: its name in decals.wad
        int ownWanted = 0, ownKept = 0; ///< the map's own: named, given a cell
        int cellsUsed = 0;              ///< whole cells taken (four quarters each)
    };
    MarkSheet planMarkSheet(bool glass, const std::vector<std::uint8_t> &gameUsed, const std::vector<std::string> &own,
                            const std::vector<int> &ownSizes);
    /// ... its picture, from the game's decals.wad: each the size of its
    /// cell (or quarter), how dark the game has a pixel becoming how solid
    /// it is, in the picture's own colour (its palette's last), which goes
    /// in the plan too. `missing` is how many the WAD has not got.
    RgbaImage markSheetImage(const WadFile &decals, MarkSheet &sheet, int &missing);
    /// ... and its table of cells, as the console reads it.
    std::vector<std::uint8_t> markSheetCells(const MarkSheet &sheet);

    /// The loading picture as a texture: scaled to the screen, in the top
    /// rows of a square.
    RgbaImage loadingTexture(const IndexedImage &picture);

    /// A TGA picture (uncompressed or run-length, 24 or 32 bits; or of 8-bit
    /// indices into a colour map of those, as They Hunger's game.tga is).
    /// False -- with `error` -- for anything else.
    bool readTga(const std::vector<std::uint8_t> &bytes, RgbaImage &out, std::string &error);

    /// The game's menu background as a texture like the loading picture's:
    /// the HD layout (resource/HD_BackgroundLayout.txt) put together from
    /// its tiles, a 4:3 piece of it around the lambda, scaled to the screen;
    /// failing that, the 800x600 layout's, whole. False if neither is there.
    /// (`find`: a path of the game folder's, found whatever its case; empty
    /// if it is not there.)
    bool menuBackground(const std::function<std::filesystem::path(const std::string &)> &find, RgbaImage &out,
                        std::string &error);

    /// The animated title as the console has it (HlUi.hpp, kLogoFile):
    /// `frames` scaled to kLogoWidth x kLogoHeight, how bright each texel is
    /// as its alpha and its grey, each picture packed on its own.
    std::vector<std::uint8_t> logoFile(const std::vector<RgbaImage> &frames, std::uint32_t frameMicros);
} // namespace hlds
