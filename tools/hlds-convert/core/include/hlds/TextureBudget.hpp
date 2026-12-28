#pragma once

// How big each of a map's textures may be, so that all of them fit.
//
// Two things on the DS are finite and shared by every texture of a map:
//
//  * TEXELS. 4x4 compressed data goes in a bank pair that holds 524,288
//    texels. World textures are kept to one pair so the other is free for
//    models and weapons.
//  * PALETTE. A compressed texture's palette offset is 14 bits counting pairs
//    of colours: 32,768 colours for everything, which is also what the 64 KB
//    palette bank holds.
//
// Every texture starts at its default size (TextureSize.hpp). If the map is
// over on texels, the texture that is doing the LEAST with its memory -- the
// fewest square units of wall per texel -- is halved along its longer side,
// and that repeats until the map fits. A texture covering one small sign gives
// way before one covering every corridor.
//
// The palette is then shared out by size: more texels, more colours, scaled
// back for the whole map if the total would not fit.
//
// A3I5 textures (the '{' textures of brushes drawn with holes) have a budget
// of their own, 8 bits a texel, with the sprites'. On the console they are in
// bank D (render/BankD.hpp), as everything else that is not 4x4 is -- the
// marks' sheet, the flat stand-ins, players' skins -- so they cost the 4x4
// textures nothing: what bank D holds besides decides their budget. A map a
// console may be sent keeps the smaller budgets it had before: a guest has
// no bank D, and these are in its banks A to C.

#include <string>
#include <vector>

#include "HlGame.hpp"
#include "hlds/BrushInfo.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/TextureSize.hpp"
#include "hlds/WadFile.hpp"

namespace hlds
{
    inline constexpr int kWorldTexelBudget = 480 * 1024;
    /// What a map's 4x4 textures may take between them (the sky, the models'
    /// skins, and those that stream), the bank pairs A+B and C+B: those
    /// banks hold nothing else in play since bank D took what is not 4x4
    /// (+28 KB measured free on every map: c1a0, c2a5e, c3a1).
    inline constexpr int kSinglePassTexelBudget = 832 * 1024;
    /// ... for a console sent the map, which keeps bank D out of its texture
    /// memory: what all of them had before (guestTexturePlan).
    inline constexpr int kGuestTexelBudget = 720 * 1024;
    /// ... and for maps with a crowd of large skins (Decay's, the PlayStation 2
    /// disc's, a high definition pack's): all that banks A and C
    /// hold, less what the console was measured to keep of them itself (88 to
    /// 91K on each of its maps; fewer than half of it before a map's own).
    /// Of a map planned by it, the player's skin is not counted (it is in
    /// bank D), and the weapon in hand is twice (the console's two slots).
    inline constexpr int kDecayTexelBudget = (1024 - 96) * 1024;
    inline constexpr int kPaletteColourBudget = 30000;
    /// Of kGuestTexelBudget, what a console sent the map keeps free
    /// besides (guestTexturePlan): what is in video memory from one map
    /// to the next -- the marks, the lamp, the sprays -- and NEA's own.
    inline constexpr int kGuestVramMargin = 16 * 1024;
    /// The '{' and light textures' and the sprites' budget together, of
    /// bank D's 128 KB: the marks' sheet takes 16, the rest of what is there
    /// at most 20 (the flat stand-ins, sprays), and players' skins what is
    /// left before they take room in banks A to C.
    inline constexpr int kAlphaTexelBudget = 88 * 1024;
    /// Of that, what a map's sprites may have between them (they are A3I5
    /// too: HlSprite.hpp), and the colours kept for their palettes.
    inline constexpr int kSpriteTexelBudget = 48 * 1024;
    inline constexpr int kSpriteColourBudget = 32 * 32;
    /// The same two for a map a console may be sent (a guest has no bank D).
    inline constexpr int kSentAlphaTexelBudget = 48 * 1024;
    inline constexpr int kSentSpriteTexelBudget = 24 * 1024;

    /// Which form each texture is wanted in, by texture lump index. Both can be
    /// set: a '{' texture on a plain wall here and on a grate there.
    struct TextureNeeds
    {
        std::vector<char> opaque; ///< 4x4 compressed
        std::vector<char> alpha;  ///< A3I5
        std::vector<char> light;  ///< A3I5 cooked as light (kTextureLight)
        /// Square units of drawn face wearing each form: what the budget pass
        /// weighs a texture's memory against.
        std::vector<double> opaqueArea;
        std::vector<double> alphaArea;
        std::vector<double> lightArea;
    };

    /// Plain opaque textures are sized for what one view of the map lists,
    /// everything else is allocated as before, within a share of the budget.
    struct StreamOptions
    {
        bool enabled = false;
        int residentPercent = 40; //how much of the budget resident textures get
        bool families = true;
        /// For each leaf (from 1), the textures seen from it all round
        /// (Portals.hpp's seenAllRound): the streamed ones are sized so that
        /// the most any leaf lists fits, less the margin below. Null or
        /// empty: what its PVS lists, as before.
        const std::vector<std::vector<int>> *seenRound = nullptr;
        /// What of the room the textures seen all round leave over, in
        /// percent: for what the points across a leaf did not see, a brush
        /// that moves, and the gaps between what is in video memory.
        int roundMarginPercent = 12;
        /// Their colours counted by what is seen all round too, less the
        /// same margin, and not by what the worst PVS lists.
        bool coloursByRound = false;
        /// The textures a DSi has finer, by name (sharpTextures): halved
        /// last on a DS too, or (dsiSharp) sized there as any other. Null:
        /// none.
        const std::vector<std::string> *sharp = nullptr;
        const std::vector<std::string> *dsiSharp = nullptr;
    };

    /// `hidden` (findHiddenTextures) may be empty.
    TextureNeeds textureNeeds(const BspFile &bsp, const std::vector<BrushInfo> &brushes,
                              const std::vector<char> &hidden);

    struct TexturePlan
    {
        /// By texture lump index. Width 0 for a texture not wanted in that
        /// form.
        std::vector<TextureSize> sizes;      ///< 4x4 compressed
        std::vector<TextureSize> alphaSizes; ///< A3I5
        /// A3I5 cooked as light (kTextureLight), out of the A3I5 budget too.
        /// May be empty (a plan made by hand): none.
        std::vector<TextureSize> lightSizes;
        std::vector<int> paletteColours;     ///< of the 4x4 form; A3I5 is always 32
        int usedTextures = 0;  ///< forms, not names: a texture wanted both ways is two
        int texels = 0;
        int alphaTexels = 0;
        int colours = 0;
        int shrunk = 0;  ///< textures made smaller than their default
        bool fits = true; ///< false if even the smallest sizes are too much
        std::vector<char> streamed; ///< empty when not using streaming
        int streamedTextures = 0;
        int residentTexels = 0;   ///< of the 4x4 textures that are not streamed
        int regionTexels = 0;     ///< what the streamed ones may take of one view
        int worstViewTexels = 0;  ///< what the worst view lists of them (as they were sized by)
        int pvsWorstViewTexels = 0; ///< ... what the worst PVS lists of them
        /// What `colours` was checked against, and its parts beside the 4x4
        /// palettes (the A3I5 ones); for each view (by leaf, from 1), the
        /// streamed textures it lists: what rebalanceColours checks again.
        int colourBudget = 0;
        int alphaColours = 0;
        int texelsPerColour = 0; ///< what the 4x4 palettes were given: 16 is the most
        std::vector<std::vector<int>> streamedViews;
        /// By texture lump index: the size a DSi has it at as well, twice
        /// `sizes` on each side its picture has that much on, one at least
        /// (kTextureDsiFiner), or width 0. Only a streamed one there is to
        /// read (kSharpTextures), and only where the worst view still fits
        /// with it.
        std::vector<TextureSize> finerSizes;
        /// For the texture report: what the streamed ones were sized by, and
        /// what each PVS lists (as streamedViews), each one's size before any
        /// was halved and how many times it was, and those a DSi had no room
        /// to have finer.
        std::vector<std::vector<int>> sizedViews, pvsViews;
        std::vector<TextureSize> wholeSizes;
        std::vector<int> halvings;
        std::vector<int> finerRefused;
    };

    /// A texture a DSi has twice as fine as a DS (TexturePlan's
    /// finerSizes), by name, and the games whose maps have it so (a bit by
    /// hldata::GameId): what there is to read on it, and that a DS halves.
    /// Halved last on a DS too, unless `dsiOnly`: then a DS sizes it as any
    /// other, and a DSi has it finer on whatever side a DS halved -- the
    /// room a DS kept it whole in would be other textures'.
    struct SharpTexture
    {
        const char *name;
        std::uint8_t games;
        bool dsiOnly = false;
    };
    inline constexpr std::uint8_t kSharpHalfLife = 1u << hldata::kGameHalfLife;
    inline constexpr std::uint8_t kSharpBlueShift = 1u << hldata::kGameBlueShift;
    inline constexpr std::uint8_t kSharpOpFor = 1u << hldata::kGameOpFor;
    inline constexpr std::uint8_t kSharpHunger = 1u << hldata::kGameHunger;
    inline constexpr std::uint8_t kSharpDecay = 1u << hldata::kGameDecay;
    /// Half-Life: c2a5g's paper screen of the place the mortars fall on,
    /// c1a4b's silo D; c1a0's and the others' lab walls. Blue Shift: the
    /// tram's map of routes, ba_hazard2's dome (c1a4f's too); ba_security2's
    /// map of the facility and the seal on its floor (not its posters: what
    /// they were given was taken from those two); the teleport's and the
    /// power plant's gauges, ba_maint's lab wall. Opposing Force: op4ctf_power's direction boards; of3a4's and
    /// the others' lab walls, of3a6's warning. They Hunger: its posters,
    /// pictures and signs. Decay: dy_dorms' map of the tram, the signs of
    /// dy_dampen, dy_uplink and dy_alien. (Not its posters: on a screen 256
    /// wide they look the same at 128. Nor dy_dorms' signs: with theirs too,
    /// what is near them no longer fits, and walls go flat.)
    inline constexpr SharpTexture kSharpTextures[] = {
        {"c2a5g_map", kSharpHalfLife},
        {"c1a4_silo4c", kSharpHalfLife},
        {"c1a4_dome", kSharpHalfLife | kSharpBlueShift},
        {"tram_map_01", kSharpBlueShift},
        {"tram_map_01", kSharpDecay, true},
        {"signc1a1_1", kSharpBlueShift, true},
        {"lab1_flr4d", kSharpBlueShift, true},
        {"ba_pguage", kSharpBlueShift, true},
        {"ba_power_03", kSharpBlueShift, true},
        {"c1a0_labw8", kSharpHalfLife | kSharpBlueShift, true},
        {"bm_sign_dir_01", kSharpOpFor},
        {"op4_sign_dir_01", kSharpOpFor},
        {"c1a0_labw2", kSharpHalfLife | kSharpOpFor, true},
        {"c1a0_labw3", kSharpHalfLife | kSharpOpFor, true},
        {"c2a3icky", kSharpOpFor, true},
        {"nm_movie02", kSharpHunger},
        {"nm_pic5", kSharpHunger},
        {"nm_pic6", kSharpHunger},
        {"nm_pic8", kSharpHunger},
        {"nm_sign6", kSharpHunger},
        {"nm_bb_16", kSharpHunger},
        {"nm_cop2", kSharpHunger, true},
        {"ba_sign_16", kSharpDecay, true},
        {"ba_telesign2", kSharpDecay, true},
        {"c1a1sign2a", kSharpDecay, true},
        {"c1a1sign2b", kSharpDecay, true},
        {"trrm_sign5", kSharpDecay, true},
        {"sign87", kSharpDecay, true},
        {"sign1b", kSharpDecay, true}};
    /// kSharpTextures' names for `game`: those halved last on a DS too, or
    /// (`dsiOnly`) the others.
    std::vector<std::string> sharpTextures(hldata::GameId game, bool dsiOnly = false);
    /// The most a finer texture has on a side.
    inline constexpr int kMaxFinerSide = 256;

    /// One point of a texture's colour curve: what its palette costs and how
    /// far it is from the picture when the encoder is allowed `cap` colours.
    struct ColourPoint
    {
        int cap = 0;
        int colours = 0;           ///< what the encoder used
        std::uint32_t bytes = 0;   ///< its palette, as the console gives it (rounded to 4)
        double error = 0;          ///< squared error over red, green and blue, all texels
        std::size_t fileBytes = 0; ///< its stage file
    };
    struct ColourCurve
    {
        int texels = 0;
        int today = 0; ///< the plan's colours: the cook's own rule
        std::vector<ColourPoint> points; ///< by cap, today's among them; empty: not a 4x4 texture
    };

    /// How far rebalanceColours may take a texture from the cook's own rule.
    struct ColourGuards
    {
        int least = 16;          ///< no fewer colours (or the rule's, if fewer)
        double mostLossDb = 1.0; ///< nor more than this much worse than with the rule's
    };
    struct ColourPlanReport
    {
        bool applied = false; ///< false: the plan did not fit, or had no curves; the rule's colours kept
        int textures = 0, up = 0, down = 0;
        double worstLossDb = 0, bestGainDb = 0;
        std::size_t residentBefore = 0, residentAfter = 0; ///< palette bytes
        std::size_t streamedBefore = 0, streamedAfter = 0;
        double psnrBefore = 0, psnrAfter = 0; ///< over every texel of the textures measured
    };

    /// The map's 4x4 palette memory shared out again: each texture's colours
    /// from its curve's points, where they cut the error most for the bytes
    /// they cost, every texel counting alike. Neither its resident palettes
    /// nor its streamed ones take more bytes than with the cook's own rule,
    /// and the plan's colour budget (resident and the worst view) holds. By
    /// texture lump index: the colours to cook each 4x4 texture with (the
    /// plan's own where it has no curve).
    std::vector<int> rebalanceColours(const TexturePlan &plan, const std::vector<ColourCurve> &curves,
                                      ColourPlanReport &report, const ColourGuards &guards = ColourGuards());

    /// Textures that are nothing but holes: a colour-keyed ('{') texture whose
    /// every pixel is the key. Mappers use them for surfaces that must exist
    /// but not be seen -- the faces of a ladder brush, for one. A face wearing
    /// one can never show anything, so it is not drawn, which costs no
    /// polygons; and such a texture must never reach the encoder, which has
    /// nothing to encode. By texture lump index, kHiddenEverywhere.
    ///
    /// And textures dark all over, kHiddenAsLight: on a brush the game adds
    /// to what is behind it (BrushInfo::additive) they add nothing, so faces
    /// wearing them there are not drawn either.
    inline constexpr char kHiddenEverywhere = 1;
    inline constexpr char kHiddenAsLight = 2;
    std::vector<char> findHiddenTextures(const BspFile &bsp, const WadSet &wads);

    TexturePlan planTextures(const BspFile &bsp, const TextureNeeds &needs,
                             int texelBudget = kWorldTexelBudget,
                             int colourBudget = kPaletteColourBudget,
                             int alphaBudget = kAlphaTexelBudget,
                             const StreamOptions &stream = StreamOptions());

    /// The sizes a console sent the map has its textures at, from the host's
    /// `plan`: every one of them in video memory at once (nothing is
    /// streamed on it), in `texelBudget`. The largest are made smaller --
    /// a side halved at a time, never below kMinTextureSide, never one
    /// wider than the host's -- until they fit; the pictures of one cycle
    /// ('+' and '-' textures) all alike, as one surface shows each in
    /// turn; liquid left as it is. A3I5 textures are as the host has them.
    /// `fits` false: even that is not enough.
    TexturePlan guestTexturePlan(const BspFile &bsp, const TexturePlan &plan, int texelBudget);

    /// For a map taken as plain geometry -- every model opaque, no entities
    /// consulted. `hidden` marks textures to leave out (findHiddenTextures).
    TexturePlan planTextures(const BspFile &bsp, int texelBudget = kWorldTexelBudget,
                             int colourBudget = kPaletteColourBudget,
                             const std::vector<char> &hidden = {});
} // namespace hlds
