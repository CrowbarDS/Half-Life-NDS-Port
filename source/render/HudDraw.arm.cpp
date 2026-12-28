#include "global_header.hpp"
#include "HlGameBuild.hpp"

#include "render/HudDraw.hpp"
#include "audio/Sound.hpp"
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <cstdio>

#include "render/FrameFreeze.hpp"
#include "render/GlowLayer.hpp"
#ifndef HLDS_CHILD
#include "render/AimMarks.hpp"
#endif

#include "Global.hpp"
#include "Overlay.hpp"
#include "HlFont.hpp"
#include "HlFullGuest.hpp"
#include "HlHudLayout.hpp"
#include "HlPickups.hpp"
#include "HlLamp.hpp"
#include "HlPlayerMove.hpp"
#include "HlUi.hpp"
#include "HlPolygonIds.hpp"
#include "data/TextureCache.hpp"
#include "data/VramWriter.hpp"
#include "render/ScreenFade.hpp"
#include "ui/TouchCanvas.hpp"
#include "game/Game.hpp"
#include "game/Player.hpp"
#include "render/Camera.hpp"
#include "render/MapCard.hpp"
#include "render/BankD.hpp"
#include "render/ProfileView.hpp"
#if HLDS_WITH(DECAY)
#include "HlMissionGrade.hpp"
#include "net/NetGame.hpp"
#endif
#if HLDS_WITH(OPFOR)
#include "net/NetGame.hpp"
#endif

namespace hlrt
{
    HudDraw hudDraw;

    namespace
    {
        /// The sprites on, in the tiles' 2D layout, added to the picture (but
        /// while a fade's quad is up the blend is its own: ScreenFade).
        [[gnu::noinline]] void spritesOn()
        {
            REG_DISPCNT = (REG_DISPCNT & ~(DISPLAY_SPR_1D | DISPLAY_SPR_1D_BMP)) | DISPLAY_SPR_ACTIVE;
            if (!screenFade.layered())
            {
                REG_BLDCNT = 0x3F00;
                REG_BLDALPHA = 16 | (16 << 8);
            }
        }

        using namespace hldata;

#if HLDS_WITH(OPFOR)
        // The sight's picture (HlUi.hpp): its file, its size, and the
        // quarter of it drawn.
        constexpr const char *kSightFile = kScopeFile;
        constexpr int kSightWidth = kScopeSize, kSightHeight = kScopeSize;
        constexpr int kSightAcross = kScopeQuarter, kSightDown = kScopeQuarter;
#elif HLDS_WITH(HUNGER)
        constexpr const char *kSightFile = kThScopeFile;
        constexpr int kSightWidth = kThScopeWidth, kSightHeight = kThScopeHeight;
        constexpr int kSightAcross = kThScopeAcross, kSightDown = kThScopeDown;
#endif

        /// Where the crosshair is put, in pixels from the middle, for the
        /// guns' aim bent by autoaim (the game's SET_CROSSHAIRANGLE): the
        /// angle as the picture shows it, at its field of view.
        void crosshairShift(int &dx, int &dy)
        {
            const AutoAim &aim = player.state.autoAim.value;
            dx = dy = 0;
            if (aim.yaw == 0 && aim.pitch == 0)
                return;
            fx s, c, hs, hc;
            fxSinCos(static_cast<std::uint16_t>(aim.yaw), s, c);
            fxSinCos(static_cast<std::uint16_t>(camera.fovDrawnAcross * 65536 / 720), hs, hc);
            if (c > 0 && hs > 0)
                dx = static_cast<int>(-(static_cast<std::int64_t>(s) * hc * 128) / (static_cast<std::int64_t>(c) * hs));
            const int high = camera.zoomed ? Camera::kZoomFovDegrees : camera.fovDegrees;
            fxSinCos(static_cast<std::uint16_t>(aim.pitch), s, c);
            fxSinCos(static_cast<std::uint16_t>(high * 65536 / 720), hs, hc);
            if (c > 0 && hs > 0)
                dy = static_cast<int>(-(static_cast<std::int64_t>(s) * hc * 96) / (static_cast<std::int64_t>(c) * hs));
        }
        /// ... and its colour: red while it is on a monster, on EASY (the
        /// game's AllowAutoTargetCrosshair: its "autoaim" crosshair).
        int crosshairBank(int plain, int red)
        {
            return player.state.autoAim.value.onTarget && skillLevelOf(game.logic) == kSkillEasy ? red : plain;
        }

        // A point of the screen as a place in front of the eye. The view is
        // 74 degrees high (Camera::kFovDegrees): at a depth of kDepth units
        // (of the sixteenths the matrix below scales by) a pixel is kPixel
        // of them, 96 * kPixel being kDepth * tan(37 degrees). The depth is
        // six of the game's units: past the near plane (four), nearer than
        // a wall can be.
        // (kPixel is the camera's hudPixel: it follows the picture. Across it
        // is hudPixelX, wider on a wide screen: the flat pictures cover the
        // same pixels as on 4:3, and are stretched with the rest of the
        // screen's 2D.)
        constexpr int kDepth = 3058;

        /// How far off the flat pictures are drawn: a sixteenth, at the
        /// display's depth; further, for the same pixels, behind PROFILE's
        /// model (ProfileView: which stands nearer than they would be).
        int flatScale = 256;
        void beginFlat()
        {
            MATRIX_CONTROL = GL_MODELVIEW;
            MATRIX_IDENTITY = 0;
            MATRIX_SCALE = flatScale; // a sixteenth: whole numbers below are exact
            MATRIX_SCALE = flatScale;
            MATRIX_SCALE = flatScale;
        }

        void corner(int sx, int sy, int s, int t)
        {
            GFX_TEX_COORD = TEXTURE_PACK(s << 4, t << 4);
            GFX_VERTEX16 = (static_cast<std::uint32_t>((96 - sy) * camera.hudPixel) << 16) |
                           (static_cast<std::uint32_t>((sx - 128) * camera.hudPixelX) & 0xFFFF);
            GFX_VERTEX16 = static_cast<std::uint32_t>(-kDepth) & 0xFFFF;
        }

        /// The texture's `from` at (x, y) of the screen, `w` by `h` there.
        void quad(int x, int y, int w, int h, UiRect from)
        {
            GFX_BEGIN = GL_QUADS;
            corner(x, y, from.x, from.y);
            corner(x, y + h, from.x, from.y + from.h);
            corner(x + w, y + h, from.x + from.w, from.y + from.h);
            corner(x + w, y, from.x + from.w, from.y);
        }

        constexpr std::uint16_t kOrange = RGB15(31, 20, 2);
        constexpr std::uint16_t kRed = RGB15(31, 3, 2);
        constexpr std::uint16_t kDim = RGB15(14, 9, 1);
#if HLDS_WITH(DECAY)
        /// Whose display this is: Gina's (0) or Colette's (1); and whose the
        /// sheet's ramps were made for.
        int hudSeat() { return netGame.playing() ? netGame.match().seat(netGame.match().me) : 0; }
        int sheetSeat = 0;
#endif
        // Another game's display (HlGame.hpp) -- Blue Shift's blue,
        // Opposing Force's green: its classic colour (0), dim half (1), 640
        // layout's (2).
        [[gnu::noinline]] std::uint16_t otherHudColour(int which)
        {
#if HLDS_WITH(DECAY)
            // (Each of the two has a colour of their own.)
            const int seat = hudSeat();
            return which == 1 ? decay::kSeatDim[seat] : decay::kSeatColour[seat];
#else
            const hldata::GameInfo &game = hldata::activeGameInfo();
            return which == 0 ? game.hud : (which == 1 ? game.hudDim : game.hud640);
#endif
        }

        // ------------------------------------------------- the display in 2D

        /// The display's pictures (ui/hud.128x128.htx): how bright each texel
        /// is, 0..7, two to a byte (the game's display is added to the
        /// picture; the card's are A3I5, the brightness their alpha).
        /// With the train's (trainPictures, below), the map's overlay's
        /// (build.py's OVERLAYS): nothing but a map's display draws them, so
        /// the front end's code has their memory while no map is mounted.
        /// Read as each map is loaded (HudDraw::loadPictures), reached
        /// through `atlas` and `trainPictures`, set by picturesRoom (a gate);
        /// forgotten as the overlay leaves (hlrt::loadGame's leave checks).
        constexpr std::size_t kAtlasBytes = kHudAtlasWidth * kHudAtlasHeight / 2;
        constexpr std::size_t kTrainBytes = kHudTrainWidth * kHudTrainHeight / 2;
        alignas(4) std::uint8_t atlasRoom[kAtlasBytes] HL_OVL_BSS(map);
        alignas(4) std::uint8_t trainRoom[kTrainBytes] HL_OVL_BSS(map);
        // (What the player takes, kHudPickupsFile: the rows its game has.)
        constexpr int kBuiltGame = HLDS_WITH(OPFOR)    ? kGameOpFor
                                   : HLDS_WITH(HUNGER) ? kGameHunger
                                   : HLDS_WITH(DECAY)  ? kGameDecay
                                                       : kGameHalfLife;
        constexpr std::size_t kPickupsBytes =
            kHudPickupsWidth / 2 * kHudPickupHeight * ((hudPickupCells(kBuiltGame) + 1) / 2);
        alignas(4) std::uint8_t pickupsRoom[kPickupsBytes] HL_OVL_BSS(map);
#if HLDS_WITH(OPFOR)
        // (Capture the Flag's, kHudCtfFile, the same way.)
        constexpr std::size_t kCtfBytes = kHudCtfWidth * kHudCtfHeight / 2;
        alignas(4) std::uint8_t ctfRoom[kCtfBytes] HL_OVL_BSS(map);
#endif
#if HL_OVL_COUNT > 0
        std::uint8_t *atlas = nullptr;
        std::uint8_t *trainPictures = nullptr;
        std::uint8_t *pickupPictures = nullptr;
#if HLDS_WITH(OPFOR)
        std::uint8_t *ctfPictures = nullptr;
#endif
        HL_OVL_GATED void picturesRoom()
        {
            HL_OVL_GATE(Map);
            atlas = atlasRoom;
            trainPictures = trainRoom;
            pickupPictures = pickupsRoom;
#if HLDS_WITH(OPFOR)
            ctfPictures = ctfRoom;
#endif
        }
#else
        // (No overlays, the child: always there, read once as it starts.)
        std::uint8_t *const atlas = atlasRoom;
        std::uint8_t *const trainPictures = trainRoom;
        std::uint8_t *const pickupPictures = pickupsRoom;
#if HLDS_WITH(OPFOR)
        std::uint8_t *const ctfPictures = ctfRoom;
#endif
#endif

        /// Texel `at` of such pictures.
        inline int levelOf(const std::uint8_t *pictures, int at)
        {
            return (pictures[at >> 1] >> ((at & 1) * 4)) & 15;
        }

        /// Its sprites' sheet: video bank F, 256 by 128 in sixteen colours,
        /// which follows TopText's (bank G) in the sprites' tiles -- tile 512
        /// on, the same 32 to a row. Laid out as:
        ///   rows  0..31, all across:   the bottom row of the screen (y 160..191)
        ///   rows 32..63, x 192..255:   the row above it on the right (y 144..175):
        ///                              a second kind of ammunition
        ///   rows 32..63, x 0..31:      the crosshair
        ///   rows 32..47, x 32..63:     the lamp
        ///   rows 64..127, x 0..63:     a solid block (colour 1): the red of
        ///                              being hurt, any size, from one place
        hldata::Canvas sheet;
        bool sheetMade = false;
        /// The sheet is drawn here, not in bank F, whose tiles the screen is
        /// being drawn from: present() puts the rows that have changed into
        /// the bank, right after the vertical blank begins -- in step with
        /// the sprites' table (onVblank) and the 3D picture. (Drawn straight
        /// into the bank, the numbers were rubbed out and drawn again while
        /// the screen showed them: a flicker each time health went up.)
        std::uint32_t sheetRam[256 * 128 / 8];
        std::uint16_t sheetDirty = 0; ///< a bit per row of tiles (eight pixels)

        void touchRows(int y, int h)
        {
            if (h <= 0)
                return;
            const int first = y < 0 ? 0 : y >> 3, last = (y + h - 1) >> 3;
            for (int row = first; row <= last && row < 16; ++row)
                sheetDirty |= static_cast<std::uint16_t>(1u << row);
        }
        void fillSheet(int x, int y, int w, int h, int colour)
        {
            sheet.fill(x, y, w, h, colour);
            touchRows(y, h);
        }
        /// The block the whole screen is washed with: colours 1..15 in a
        /// fixed scatter. All fifteen alike (being hurt) it is one colour;
        /// different, and changed each frame (night vision's green), a
        /// flickering grain, as the game's of_nv_b sprite is. (Opposing
        /// Force's child has it too: night vision in a match.)
#if !defined(HLDS_CHILD) || HLDS_WITH(OPFOR)
        HL_TWL_CODE void fillWash(int x, int y, int w, int h)
        {
            for (int dy = 0; dy < h; ++dy)
            {
                for (int dx = 0; dx < w; ++dx)
                {
                    std::uint32_t v = static_cast<std::uint32_t>(dx) * 73856093u ^ static_cast<std::uint32_t>(dy) * 19349663u;
                    v ^= v >> 13;
                    v *= 0x5BD1E995u;
                    v ^= v >> 15;
                    sheet.pixel(x + dx, y + dy, 1 + static_cast<int>(((v >> 16) * 15u) >> 16));
                }
            }
            touchRows(y, h);
        }
#endif
        /// The wash's block: one colour (Half-Life's, Blue Shift's), or
        /// Opposing Force's grain for its night vision (a DSi's).
        void makeWash()
        {
#if HLDS_WITH(OPFOR)
            if (hldata::activeGame == hldata::kGameOpFor)
            {
                fillWash(0, 64, 64, 64);
                return;
            }
#endif
            fillSheet(0, 64, 64, 64, 1);
        }
        constexpr int kSheetTile = 512;
        constexpr int tileOf(int x, int y)
        {
            return kSheetTile + (y >> 3) * 32 + (x >> 3);
        }

        /// The glows' picture (GlowLayer): at x 224, y 96 of the sheet, free
        /// in both layouts, and left alone when the rest of it is made again
        /// (sheetRam keeps it).
        constexpr int kGlowX = 224, kGlowY = 96, kGlowSide = GlowLayer::kSide;
        static_assert(HudDraw::kGlowTile == tileOf(kGlowX, kGlowY));
#ifndef HLDS_CHILD
        constexpr int kAimX = 144; ///< AimMarks' two corners, on the same rows
        static_assert(HudDraw::kUseTile == tileOf(kAimX, kGlowY));
#endif
        /// The sheet cleared, but for the glows' picture.
        void clearSheet()
        {
            fillSheet(0, 0, 256, kGlowY, 0);
            fillSheet(0, kGlowY, kGlowX, 128 - kGlowY, 0);
            touchRows(kGlowY, kGlowSide);
#ifndef HLDS_CHILD
            // (AimMarks' corners: a bracket's, two pixels thick; and a wedge.)
            for (int n = 0; n < 6; ++n)
            {
                sheet.pixel(kAimX + n, kGlowY, 7);
                sheet.pixel(kAimX + n, kGlowY + 1, 5);
                sheet.pixel(kAimX, kGlowY + n, 7);
                if (n > 0)
                    sheet.pixel(kAimX + 1, kGlowY + n, 5);
                for (int k = 0; k < 6 - n; ++k)
                    sheet.pixel(kAimX + 8 + k, kGlowY + n, 7);
            }
#endif
        }

        /// Which of the sprites' palettes says what colours are: a ramp of
        /// seven steps of brightness in each (colours 1..7); the display's
        /// own also has its red in 8..14 (low health, in the same row).
        /// The marks' (one for each side) and the kinds of hurt's change as
        /// they fade: set in the vertical blank; and a line's of what the
        /// player has taken, in 8..14 of a mark's.
        constexpr int kBankHud = 1, kBankWhite = 2, kBankDim = 3, kBankRed = 4, kBankFlash = 5, kBankPain = 6,
                      kBankHurts = 10;
#ifndef HLDS_CHILD
        static_assert(HudDraw::kUseBank == kBankHud && HudDraw::kLockBank == kBankRed);
#endif

        /// The sprites: after TopText's sixteen.
        constexpr int kFirstSprite = 16;
        constexpr int kSprites = 38;
        static_assert(GlowLayer::kFirstSprite == kFirstSprite + kSprites);
        std::uint16_t shadow[kSprites][3];
        std::uint16_t flashColour = 0, painColour[4][14] = {}, hurtColour[7] = {};
        /// What each of the wash's fifteen colours is this frame (fillWash).
        std::uint16_t washRamp[15] = {};
        /// What the vertical blank puts in the sprites' table: shadow, once
        /// it is whole (a frame's sprites half made are never shown).
        std::uint16_t shown[kSprites][3];
        std::uint16_t shownWash[15] = {}, shownPain[4][14] = {}, shownHurt[7] = {};

        /// `colour` at `level` sevenths, and at `strength` (of 256).
        std::uint16_t shade(std::uint16_t colour, int level, int strength = 256)
        {
            const int r = (colour & 31) * level * strength / (7 * 256), g = ((colour >> 5) & 31) * level * strength / (7 * 256),
                      b = ((colour >> 10) & 31) * level * strength / (7 * 256);
            return static_cast<std::uint16_t>(r | g << 5 | b << 10);
        }
        void ramp(int bank, int first, std::uint16_t colour)
        {
            for (int level = 1; level <= 7; ++level)
                SPRITE_PALETTE[bank * 16 + first + level - 1] = shade(colour, level);
        }
        /// ... into one of the ramps the vertical blank writes.
        void ramp(std::uint16_t *to, std::uint16_t colour, int strength)
        {
            for (int level = 1; level <= 7; ++level)
                to[level - 1] = shade(colour, level, strength);
        }
        /// The sheet's ramps in another game's colours: over
        /// Half-Life's, once they are made. `wide`: the 640 layout's.
        [[gnu::noinline]] void otherHudRamps(bool wide)
        {
            ramp(kBankHud, 1, otherHudColour(wide ? 2 : 0));
            ramp(kBankDim, 1, otherHudColour(1));
        }
#if HLDS_WITH(HUNGER)
        /// The colours the sheet's ramps were made for: They Hunger's suit
        /// with no HEV in it (HudDraw::setNoHev) or not.
        bool sheetNoHev = false;
        /// ... its: the game's red (255, 16, 16), dim at 100 of 225.
        [[gnu::noinline]] void noHevRamps()
        {
            ramp(kBankHud, 1, RGB15(31, 2, 2));
            ramp(kBankDim, 1, RGB15(14, 1, 1));
        }
#endif

        /// A picture of the atlas onto the sheet at (x, y), brightness as its
        /// colour (+ `base`: 7 for the red of the display's own palette).
        /// `skip` columns at its left are left out, and `skipTop` rows at its
        /// top. `add`: added to what is there, as the game adds one picture
        /// over another (a suit's fill over its outline).
        void blit(int x, int y, UiRect from, int base = 0, int skip = 0, int skipTop = 0, bool add = false)
        {
            touchRows(y + skipTop, from.h - skipTop);
            for (int dy = skipTop; dy < from.h; ++dy)
            {
                for (int dx = skip; dx < from.w; ++dx)
                {
                    int level = levelOf(atlas, (from.y + dy) * kHudAtlasWidth + from.x + dx);
                    if (add && level != 0)
                    {
                        const int was = sheet.at(x + dx, y + dy);
                        level += was > base ? was - base : 0;
                        level = level > 7 ? 7 : level;
                    }
                    if (level != 0)
                        sheet.pixel(x + dx, y + dy, level + base);
                }
            }
        }
        // (The pictures of a driven train's speed, kHudTrainFile, as the
        // display's are, read, A3I5: trainPictures, above.)
        /// Picture `n` of them onto the sheet at (x, y), in its 32 square.
        void blitTrain(int x, int y, int n)
        {
            const UiRect from = hudTrain(n);
            touchRows(y, 32);
            for (int dy = 0; dy < 32; ++dy)
            {
                for (int dx = 0; dx < 32; ++dx)
                {
                    const int level = dx < from.w && dy < from.h
                                          ? levelOf(trainPictures, (from.y + dy) * kHudTrainWidth + from.x + dx)
                                          : 0;
                    sheet.pixel(x + dx, y + dy, level);
                }
            }
        }
        /// Which of them is on its sprite's cell: -1 none yet.
        int shownTrain = -1;
#if HLDS_WITH(OPFOR)
        /// A picture of Capture the Flag's (kHudCtfFile) onto the sheet at
        /// (x, y), as blit() puts the display's (+ `base`: 7 for a ramp in
        /// colours 8..14).
        void blitCtf(int x, int y, UiRect from, int base = 0)
        {
            touchRows(y, from.h);
            for (int dy = 0; dy < from.h; ++dy)
            {
                for (int dx = 0; dx < from.w; ++dx)
                {
                    const int level = levelOf(ctfPictures, (from.y + dy) * kHudCtfWidth + from.x + dx);
                    if (level != 0)
                        sheet.pixel(x + dx, y + dy, level + base);
                }
            }
        }
        /// The power-up whose picture is on its sprite's cell: -1 none yet.
        int shownPowerup = -1;
        /// Capture the Flag: which picture of team `t`'s flag says how it is.
        int ctfFlagPicture(const NetMatch &match, int t)
        {
            const NetMatch::NetFlag &flag = match.flags[t];
            return flag.state == kNetFlagCarried   ? (flag.carrier == match.me ? kHudCtfFlagMine : kHudCtfFlagTaken)
                   : flag.state == kNetFlagDropped ? kHudCtfFlagDropped
                                                   : kHudCtfFlagHome;
        }
        /// ... what the two teams' pieces show, as one number: -1 none.
        int ctfShown()
        {
            if (!netGame.playing() || !netGame.match().rules.ctf())
                return -1;
            const NetMatch &match = netGame.match();
            int key = 0;
            for (int t = 1; t <= 2; ++t)
                key = key << 11 | (match.flags[t].actor < 0 ? 1 << 10 : 0) | ctfFlagPicture(match, t) << 8 |
                      (match.captures[t] & 0xFF);
            return key;
        }
        /// Team `t`'s piece, at the lower left (kHud640CtfLine): its flag as
        /// it is, or its badge on a map with no flags, and its captures, in
        /// one 32 by 16 sprite. Where the sprite goes, and where in it the
        /// tens of the captures go.
        struct CtfPiece
        {
            UiRect picture;
            int x, y, digitX, digitY;
        };
        CtfPiece ctfPiece(const NetMatch &match, int t)
        {
            const bool badge = match.flags[t].actor < 0;
            const UiRect picture = badge ? hudCtfBadge(t) : hudCtfFlag(ctfFlagPicture(match, t));
            const Hud640Place at = hud640CtfAt(t, badge), score = hud640CtfScoreAt(t, badge);
            const int wide = hudDs(badge ? kHud640CtfBadgeSide : kHud640CtfFlagWidth),
                      high = hudDs(badge ? kHud640CtfBadgeSide : kHud640CtfFlagHeight);
            const int x = hudDs(at.x) + (wide - picture.w) / 2, y = hudDs(at.y) + (high - picture.h) / 2;
            // (After a badge the captures would end 2 past the sprite: they
            // are moved in.)
            const int digitX = hudDs(score.x) - x, digitY = hudDs(score.y) - y;
            return {picture, x, y, digitX < 32 - 2 * kHud640DigitWidth ? digitX : 32 - 2 * kHud640DigitWidth,
                    digitY < 16 - kHud640DigitHeight ? digitY : 16 - kHud640DigitHeight};
        }
        /// ... drawn in the sheet's 32 by 16 at (x, y), in colours 8..14:
        /// the captures in two places, the tens left empty below ten.
        void ctfDraw(const CtfPiece &piece, int captures, int x, int y)
        {
            fillSheet(x, y, 32, 16, 0);
            blitCtf(x, y, piece.picture, 7);
            int ones = captures < 0 ? 0 : (captures > 99 ? 99 : captures), tens = 0;
            while (ones >= 10)
            {
                ones -= 10;
                ++tens;
            }
            if (tens > 0)
                blit(x + piece.digitX, y + piece.digitY, hud640Digit(tens), 7);
            blit(x + piece.digitX + kHud640DigitWidth, y + piece.digitY, hud640Digit(ones), 7);
        }
        /// Each team's colour (kBankCtf's ramp), and each power-up's
        /// (kPowerup* order).
        constexpr std::uint16_t kCtfTeamColour[3] = {0, RGB15(31, 20, 0), RGB15(0, 20, 0)};
        constexpr std::uint16_t kPowerupColour[6] = {0,
                                                     RGB15(0, 31, 0),   // regeneration
                                                     RGB15(16, 20, 31), // the portable suit
                                                     RGB15(31, 20, 0),  // the long jump
                                                     RGB15(31, 31, 0),  // the backpack
                                                     RGB15(31, 0, 0)};  // the accelerator
        static_assert(kPowerupRegeneration == 1 && kPowerupPortableHev == 2 && kPowerupLongJump == 3 &&
                      kPowerupBackpack == 4 && kPowerupAccelerator == 5);
#endif

        /// The pictures of `file` (A3I5, `width` by `height`), as levels: the
        /// first `bytes` of them into `to`. False if the card has not got it.
        bool readLevels(const char *file, int width, int height, std::uint8_t *to, std::size_t bytes)
        {
            // (Its room only for now: not kept beside a map.)
            const std::size_t room = static_cast<std::size_t>(width) * height + 64;
            auto *body = static_cast<std::uint8_t *>(std::malloc(room));
            hldata::TextureHeader header;
            const bool ok = body != nullptr &&
                            TextureCache::readFile(global.commonPath(file).c_str(), width, height, 1, header, body, room) &&
                            header.texelBytes >= bytes * 2;
            for (std::size_t n = 0; ok && n < bytes; ++n)
                to[n] = static_cast<std::uint8_t>(body[n * 2] >> 5 | (body[n * 2 + 1] >> 5) << 4);
            std::free(body);
            return ok;
        }

        /// What the player has just taken (HlPickups.hpp), and (Decay) how
        /// they stand.
        HudPickups pickups;
#if HLDS_WITH(DECAY)
        HudStance stance;
        int pickupsSeat = 0; ///< whose things `pickups` last looked at
#endif

        /// `value` in the display's digits, its last digit ending at `right`.
        /// Returns where it starts.
        int digits(int right, int y, int value, int base)
        {
            value = value < 0 ? 0 : (value > 999 ? 999 : value);
            int x = right;
            do
            {
                x -= kHudDigitWidth;
                blit(x, y, hudDigit(value % 10), base);
                value /= 10;
            } while (value != 0);
            return x;
        }

        /// The colour the whole screen is added this frame: the red of being
        /// hurt (`flash`, 0..256), and the light of an explosion near by
        /// (`warm`, RGB555: GlowLayer).
        std::uint16_t screenWash(int flash, std::uint16_t warm)
        {
            const int red = flash > 0 ? flash * 14 / 256 : 0;
            const int r = red + (warm & 31);
            return static_cast<std::uint16_t>((r > 31 ? 31 : r) | (warm & 0x7FE0));
        }

        /// The wash's fifteen colours: all `colour`; with night vision, each
        /// a green at a strength of its own, new each frame, added to it:
        /// kNightGreen and up to kNightGrain more. Less than the game's
        /// overlay (0, 170, 0: up to 21 of 31), as the 3D picture is a green
        /// already (WorldDraw::nightVisionToon).
        std::uint32_t washSeed = 0x2545F491u;
#if HLDS_WITH(OPFOR)
        HL_TWL_CODE void nightWash(std::uint16_t colour)
        {
            for (int i = 0; i < 15; ++i)
            {
                washSeed = washSeed * 1664525u + 1013904223u;
                constexpr int kNightGreen = 6;
                constexpr unsigned kNightGrain = 5;
                const int g = ((colour >> 5) & 31) + kNightGreen +
                              static_cast<int>(((washSeed >> 24) * (kNightGrain + 1)) >> 8);
                washRamp[i] = static_cast<std::uint16_t>((colour & ~(31 << 5)) | (g > 31 ? 31 : g) << 5);
            }
        }
        /// (Night vision's grain, its twelve sprites turned another way
        /// each frame.)
        HL_TWL_CODE void nightFlips(int first)
        {
            for (int k = 0; k < 12; ++k)
                shadow[first + k][1] = static_cast<std::uint16_t>(shadow[first + k][1] | ((washSeed >> (2 * k)) & 3) << 12);
        }
#endif
        [[gnu::noinline]] void washOf(std::uint16_t colour, bool nightVision)
        {
#if HLDS_WITH(OPFOR)
            if (nightVision)
            {
                nightWash(colour);
                return;
            }
#endif
            for (std::uint16_t &c : washRamp)
                c = colour;
        }

        /// Sprite `n` of ours: `shape` (0 square, 1 wide, 2 tall) and
        /// `size` (0..3) as the hardware has them, from the sheet's (sx, sy),
        /// in palette `bank`, added to the picture.
        void sprite(int n, int x, int y, int shape, int size, int sx, int sy, int bank)
        {
            shadow[n][0] = static_cast<std::uint16_t>((y & 0xFF) | 0x0400 | (shape << 14));
            shadow[n][1] = static_cast<std::uint16_t>((x & 0x1FF) | (size << 14));
            // (Priority 1: under a fade's colour, ScreenFade.)
            shadow[n][2] = static_cast<std::uint16_t>(tileOf(sx, sy) | (bank << 12) | ATTR2_PRIORITY(1));
        }
        void hide(int n)
        {
            shadow[n][0] = 0x0200;
        }

        /// The pictures of the kinds of hurt being shown, and how bright
        /// they are this frame (0..256).
        HudHurts hurts;
        int hurtPulse = 0;

        /// What is in hand: a gun with a clip, or a count of one kind
        /// (weaponAmmoShown).
        bool clipped(int weapon)
        {
            return weaponAmmoShown(weapon) == AmmoShown::Clip;
        }
        bool counted(int weapon)
        {
            return weaponAmmoShown(weapon) == AmmoShown::Count;
        }
        /// Its ammunition's picture in the 320 set (the game's weapon_*.txt).
        UiRect ammo320(int weapon)
        {
#if HLDS_WITH(HUNGER)
            // (They Hunger's, as its weapon_*.txt have them: its chaingun's
            // the 9 mm's, its medkit's the hornets' place in its pictures.)
            if (weapon == kWeaponHornetgun || weapon == kWeaponAp9 || weapon == kWeaponTaurus)
                return kHudAmmo9mm;
            if (weapon == kWeaponHkg36 || weapon == kWeaponEinar1)
                return kHudAmmo357;
            if (weapon == kWeaponMedkit)
                return kHudAmmoHornet;
#endif
            switch (weapon)
            {
            case kWeaponShotgun: return kHudAmmoBuck;
            case kWeaponPython:
#if HLDS_WITH(OPFOR)
            case kWeaponEagle:
            case kWeaponM249:
            case kWeaponSniper:
#endif
                return kHudAmmo357;
            case kWeaponGrenade: return kHudAmmoGrenade;
            case kWeaponCrossbow: return kHudAmmoBolt;
            case kWeaponSatchel: return kHudAmmoSatchel;
            case kWeaponTripmine: return kHudAmmoTripmine;
            case kWeaponSnark: return kHudAmmoSnark;
            case kWeaponRpg: return kHudAmmoRocket;
            case kWeaponHornetgun: return kHudAmmoHornet;
#if HLDS_WITH(OPFOR)
            case kWeaponSpores: return hudAmmoMore(kHudAmmoMoreSpore);
            case kWeaponShock: return hudAmmoMore(kHudAmmoMoreShock);
            case kWeaponPenguin: return kHudAmmoSnark; // (the game's own picture at 320)
#endif
            default: return fedUranium(weapon) ? kHudAmmoUranium : kHudAmmo9mm;
            }
        }
        /// Its ammunition's picture in the 640 set (the game's weapon_*.txt).
        UiRect ammo640(int weapon)
        {
#if HLDS_WITH(HUNGER)
            if (weapon == kWeaponHornetgun || weapon == kWeaponAp9 || weapon == kWeaponTaurus)
                return hud640Ammo(kHudAmmo640_9mm);
            if (weapon == kWeaponHkg36 || weapon == kWeaponEinar1)
                return hud640Ammo(kHudAmmo640_357);
            if (weapon == kWeaponMedkit)
                return hud640Ammo(kHudAmmo640Hornet);
#endif
            switch (weapon)
            {
            case kWeaponPython:
#if HLDS_WITH(OPFOR)
            case kWeaponEagle:
            case kWeaponM249:
            case kWeaponSniper:
#endif
                return hud640Ammo(kHudAmmo640_357);
#if HLDS_WITH(OPFOR)
            case kWeaponSpores: return hud640AmmoMore(kHudAmmoMoreSpore);
            case kWeaponShock: return hud640AmmoMore(kHudAmmoMoreShock);
            case kWeaponPenguin: return hud640Ammo(kHudAmmo640Snark);
#endif
            case kWeaponShotgun: return hud640Ammo(kHudAmmo640Buckshot);
            case kWeaponCrossbow: return hud640Ammo(kHudAmmo640Bolt);
            case kWeaponRpg: return hud640Ammo(kHudAmmo640Rocket);
            case kWeaponGauss:
            case kWeaponEgon:
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
            case kWeaponDisplacer:
#endif
                return hud640Ammo(kHudAmmo640Uranium);
            case kWeaponHornetgun: return hud640Ammo(kHudAmmo640Hornet);
            case kWeaponGrenade: return hud640Ammo(kHudAmmo640Grenade);
            case kWeaponSatchel: return hud640Ammo(kHudAmmo640Satchel);
            case kWeaponSnark: return hud640Ammo(kHudAmmo640Snark);
            case kWeaponTripmine: return hud640Ammo(kHudAmmo640Tripmine);
            default: return hud640Ammo(kHudAmmo640_9mm);
            }
        }
        /// `value` (0..999) in a field of three from `x640` (at 640 by
        /// 480), its digits each put by `put(x, digit)`.
        template <class Put>
        void field640(int x640, int value, Put &&put)
        {
            value = value < 0 ? 0 : (value > 999 ? 999 : value);
            const int digit[3] = {value / 100, value / 10 % 10, value % 10};
            for (int k = hudFieldFirst(value); k < 3; ++k)
                put(hudDs(x640 + k * kHud640DigitStep), hud640Digit(digit[k]));
        }
        /// A picture of what the player takes (kHudPickupsFile) onto the
        /// sheet at (x, y), as blit() puts the display's.
        void blitPickup(int x, int y, UiRect from, int base)
        {
            touchRows(y, from.h);
            for (int dy = 0; dy < from.h; ++dy)
            {
                for (int dx = 0; dx < from.w; ++dx)
                {
                    const int level = levelOf(pickupPictures, (from.y + dy) * kHudPickupsWidth + from.x + dx);
                    if (level != 0)
                        sheet.pixel(x + dx, y + dy, level + base);
                }
            }
        }
        /// A line of what the player has taken, in colours 8..14 of the
        /// sheet's 64 by 16 at (x, y), which shows from `left` of the screen
        /// to its right edge. `pictures`: the card has them (a kind of
        /// ammunition's is the display's own).
        void pickupLine(const HudPickups::Line &line, int x, int y, int left, bool pictures)
        {
            if (line.kind == HudPickups::kAmmo)
            {
                const UiRect icon = hudCarriedPicture(line.which);
                blit(x + hudDs(kHud640Width - kHud640AmmoSide) - left, y, icon, 7);
                // (The number in the small letters, as the game's is in its
                // own text's; in the middle of the picture's height.)
                const FontView &font = touchCanvas.font(kFontSmall);
                const Ink ink = font.ok() && font.header->outlined ? Ink{{0, 0, 14, 14}} : Ink{{0, 10, 12, 14}};
                char text[8];
                std::snprintf(text, sizeof(text), "%d", line.amount);
                drawText(sheet, font, x + hudDs(kHud640PickupNumberEnd) - left - textWidth(font, text), y, text, ink);
            }
            else if (pictures)
            {
                const int cell = line.kind == HudPickups::kWeapon ? hudPickupWeaponCell(activeGame, line.which) : -1;
                if (line.kind == HudPickups::kItem)
                    blitPickup(x + 32, y, hudItemPicture(line.which), 7);
                else if (cell >= 0)
                    blitPickup(x, y, hudPickupCell(cell), 7);
            }
        }
        /// The game's colours: its yellowish (255, 160, 0; the game's own,
        /// HlGame.hpp), the red of low health (250, 0, 0) and of an empty
        /// lamp (255, 16, 16).
        constexpr std::uint16_t kYellowish = RGB15(31, 20, 0);
        /// ... the 640 display's, as each frame asks it: the game's.
        std::uint16_t hudYellowish()
        {
            if (hldata::activeGame != hldata::kGameHalfLife)
                return otherHudColour(2);
            return kYellowish;
        }
        constexpr std::uint16_t kPainRed = RGB15(31, 0, 0);
        constexpr std::uint16_t kRedish = RGB15(31, 2, 2);
        /// A mark of where a hurt came from shows from 0.4 of its full
        /// strength (256) up, and never dimmer than half (health.cpp).
        constexpr int kPainShows = 103;

        NEA_Material *loadingShown = nullptr;
        // The title screen's pictures (showMenu), and the intro's (playIntro).
        NEA_Material *menuShown = nullptr;
        NEA_Material *logoShown = nullptr;
        NEA_Material *introShown = nullptr;

        /// A picture over the whole screen, in the top 192 rows of its
        /// 256-wide texture.
        void screenPicture(NEA_Material *material)
        {
            NEA_MaterialUse(material);
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, static_cast<NEA_OtherFormatEnum>(0));
            GFX_COLOR = 0x7FFF;
            beginFlat();
            GFX_BEGIN = GL_QUADS;
            corner(0, 0, 0, 0);
            corner(0, 192, 0, kLoadingHeight);
            corner(256, 192, kLoadingSize, kLoadingHeight);
            corner(256, 0, kLoadingSize, 0);
        }

        void drawMenuLogo()
        {
            // The animated title over it, across the top as the game has it:
            // see-through by its own alpha, and on the picture's own depth
            // (drawn where that depth is: over it).
            NEA_MaterialUse(logoShown);
            NEA_PolyFormat(31, 1, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, NEA_DEPTH_TEST_EQUAL);
            GFX_COLOR = 0x7FFF;
            beginFlat();
            constexpr int kTop = 10;
            GFX_BEGIN = GL_QUADS;
            corner(0, kTop, 0, 0);
            corner(0, kTop + kLogoHeight, 0, kLogoHeight);
            corner(256, kTop + kLogoHeight, kLogoWidth, kLogoHeight);
            corner(256, kTop, kLogoWidth, 0);
        }

        void drawMenu()
        {
            if (menuShown == nullptr)
                return;
            // (PROFILE's model, 84 units off: the picture and the title 32
            // times as far as they are, about 190.)
            flatScale = profileView.shown() ? 256 * 32 : 256;
            screenPicture(menuShown);
            if (logoShown != nullptr)
                drawMenuLogo();
            // (A multiplayer map's card, in the lobby: on the picture, as
            // the title is.)
            if (mapCard.shown() && !mapCard.hidden())
            {
                beginFlat();
                mapCard.draw(corner);
            }
            flatScale = 256;
            profileView.draw();
        }

        // Where the intro's picture is on the screen, and how big.
        int introX = 0, introY = 0, introW = 0, introH = 0;

        // (The intro's: in its overlay, and drawn only while it plays.)
        HL_OVL_CODE(intro) void drawIntro()
        {
            if (introShown == nullptr)
                return;
            NEA_MaterialUse(introShown);
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, static_cast<NEA_OtherFormatEnum>(0));
            GFX_COLOR = 0x7FFF;
            beginFlat();
            GFX_BEGIN = GL_QUADS;
            corner(introX, introY, 0, 0);
            corner(introX, introY + introH, 0, introH);
            corner(introX + introW, introY + introH, introW, introH);
            corner(introX + introW, introY, introW, 0);
        }

        HL_FULL_CODE void drawLoading()
        {
            if (loadingShown == nullptr)
                return;
            NEA_MaterialUse(loadingShown);
            NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, static_cast<NEA_OtherFormatEnum>(0));
            GFX_COLOR = 0x7FFF;
            beginFlat();
            // (The picture is in the top 192 rows of its texture.)
            GFX_BEGIN = GL_QUADS;
            corner(0, 0, 0, 0);
            corner(0, 192, 0, kLoadingHeight);
            corner(256, 192, kLoadingSize, kLoadingHeight);
            corner(256, 0, kLoadingSize, 0);
        }
    } // namespace

    void HudDraw::dropDecals()
    {
        if (decalMaterial_ != nullptr)
            NEA_MaterialDelete(static_cast<NEA_Material *>(decalMaterial_));
        if (decalPalette_ != nullptr)
            NEA_PaletteDelete(static_cast<NEA_Palette *>(decalPalette_));
        decalMaterial_ = decalPalette_ = nullptr;
        std::memset(decalCellOf_, 0xFF, sizeof(decalCellOf_));
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        // (The sniper rifle's sight, with them in Bank D: read again with
        // each map, as they are.)
        if (scopeMaterial_ != nullptr)
            NEA_MaterialDelete(static_cast<NEA_Material *>(scopeMaterial_));
        if (scopePalette_ != nullptr)
            NEA_PaletteDelete(static_cast<NEA_Palette *>(scopePalette_));
        scopeMaterial_ = scopePalette_ = nullptr;
#endif
#if HLDS_WITH(DECAY)
        if (slaveMaterial_ != nullptr)
            NEA_MaterialDelete(static_cast<NEA_Material *>(slaveMaterial_));
        if (slavePalette_ != nullptr)
            NEA_PaletteDelete(static_cast<NEA_Palette *>(slavePalette_));
        slaveMaterial_ = slavePalette_ = nullptr;
#endif
#if HLDS_WITH(OPFOR)
        if (iconMaterial_ != nullptr)
            NEA_MaterialDelete(static_cast<NEA_Material *>(iconMaterial_));
        if (iconPalette_ != nullptr)
            NEA_PaletteDelete(static_cast<NEA_Palette *>(iconPalette_));
        iconMaterial_ = iconPalette_ = nullptr;
#endif
    }

    void HudDraw::loadDecals()
    {
        // (The last map's let go, if they are not already: each map has its
        // own -- its pictures, and its size.)
        dropDecals();
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        // (The sniper rifle's sight, with them in Bank D: read again with
        // each map, as they are.)
        if (global.hasData)
        {
            NEA_Material *material = nullptr;
            NEA_Palette *palette = nullptr;
            if (TextureCache::loadFile(global.commonPath(kSightFile).c_str(), false, kSightWidth, kSightHeight, 0,
                                       material, palette))
            {
                scopeMaterial_ = material;
                scopePalette_ = palette;
            }
        }
#endif
#if HLDS_WITH(OPFOR)
        // (Its own pictures on the screen, if it has any.)
        if (global.hasData)
        {
            NEA_Material *material = nullptr;
            NEA_Palette *palette = nullptr;
            if (TextureCache::loadFile(global.mapPath(kHudIconsTexture).c_str(), false, kHudIconsWidth, kHudIconsHeight, 1,
                                       material, palette))
            {
                iconMaterial_ = material;
                iconPalette_ = palette;
            }
        }
#endif
#if HLDS_WITH(DECAY)
        // (An alien slave's display, on the one map that has it.)
        if (global.hasData)
        {
            NEA_Material *material = nullptr;
            NEA_Palette *palette = nullptr;
            if (TextureCache::loadFile(global.mapPath(kSlaveSightTexture).c_str(), false, kSlaveSightWidth, kSlaveSightHeight, 1,
                                       material, palette))
            {
                slaveMaterial_ = material;
                slavePalette_ = palette;
            }
        }
#endif
        if (!global.hasData)
            return;
        // Its cells first: which pictures, where, how high the sheet is.
        std::uint8_t bytes[sizeof(DecalSheetHeader) + kDecalCellsMost * sizeof(DecalCell)];
        std::size_t got = 0;
        if (std::FILE *file = std::fopen(global.mapPath(kDecalSheetCells).c_str(), "rb"))
        {
            got = std::fread(bytes, 1, sizeof(bytes), file);
            std::fclose(file);
        }
        if (!decalSheetValid(bytes, got))
            return;
        DecalSheetHeader header;
        std::memcpy(&header, bytes, sizeof(header));
        std::memcpy(decalCells_, bytes + sizeof(header), header.count * sizeof(DecalCell));
        for (int n = 0; n < header.count; ++n)
        {
            const std::uint8_t picture = decalCells_[n].picture;
            const int at = picture < kDecalCount ? picture
                           : picture >= kDecalMapFirst && picture < kDecalMapFirst + kDecalMapMost
                               ? kDecalCount + (picture - kDecalMapFirst)
                               : -1;
            if (at >= 0)
                decalCellOf_[at] = static_cast<std::uint8_t>(n);
        }
        // (In play: in Bank D -- BankD.)
        NEA_Material *material = nullptr;
        NEA_Palette *palette = nullptr;
        if (TextureCache::loadFile(global.mapPath(kDecalSheetTexture).c_str(), false, kDecalAtlasWidth, header.height, 1,
                                   material, palette))
        {
            decalMaterial_ = material;
            decalPalette_ = palette;
        }
        else
            std::memset(decalCellOf_, 0xFF, sizeof(decalCellOf_));
    }

    void HudDraw::load()
    {
#if HL_OVL_COUNT == 0
        loadPictures();
#endif
    }

    void HudDraw::loadPictures()
    {
#if HL_OVL_COUNT > 0
        picturesRoom();
#endif
        // The display's pictures: read, not uploaded (its sprites are made
        // from them: draw()). The 640 set's if the card has it, else the
        // 320 set's.
        if (!atlas_ && global.hasData)
        {
            for (const char *file : {kHud640File, kHudAtlasFile})
            {
                if (!readLevels(file, kHudAtlasWidth, kHudAtlasHeight, atlas, kAtlasBytes))
                    continue;
                atlas_ = true;
                atlas640_ = file == kHud640File;
                sheetMade = false;
                break;
            }
        }
        // The train's, and those of what the player takes, the same way (a
        // card cooked before them has none, and shows none).
        if (!train_ && global.hasData && readLevels(kHudTrainFile, kHudTrainWidth, kHudTrainHeight, trainPictures, kTrainBytes))
        {
            train_ = true;
            shownTrain = -1;
        }
        if (!pickups_ && global.hasData)
            pickups_ = readLevels(kHudPickupsFile, kHudPickupsWidth, hudPickupsHeight(kBuiltGame), pickupPictures,
                                  kPickupsBytes);
        pickups.clear();
#if HLDS_WITH(OPFOR)
        // ... and Capture the Flag's (only Opposing Force's cook has them).
        if (!ctf_ && global.hasData && readLevels(kHudCtfFile, kHudCtfWidth, kHudCtfHeight, ctfPictures, kCtfBytes))
        {
            ctf_ = true;
            shownPowerup = -1;
        }
#endif
    }

    void HudDraw::forgetPictures()
    {
        atlas_ = false;
        train_ = false;
        pickups_ = false;
        sheetMade = false;
#if HLDS_WITH(OPFOR)
        ctf_ = false;
#endif
#if HL_OVL_COUNT > 0
        atlas = nullptr;
        trainPictures = nullptr;
        pickupPictures = nullptr;
#if HLDS_WITH(OPFOR)
        ctfPictures = nullptr;
#endif
#endif
    }

    void HudDraw::forget()
    {
        // (NEA has let go of them itself, with everything else.)
        decalMaterial_ = decalPalette_ = nullptr;
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        scopeMaterial_ = scopePalette_ = nullptr;
#endif
#if HLDS_WITH(OPFOR)
        iconMaterial_ = iconPalette_ = nullptr;
#endif
        loadingMaterial_ = loadingPalette_ = nullptr;
        loadingShown = nullptr;
        hurts = HudHurts();
    }

#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
    bool HudDraw::scopeShown() const
    {
#if HLDS_WITH(OPFOR)
        return scopeMaterial_ != nullptr && camera.zoomed && player.state.inv.current == kWeaponSniper &&
               game.crosshair && game.logic.camera < 0;
#else
        // (They Hunger's two rifles.)
        return scopeMaterial_ != nullptr && camera.zoomed &&
               (player.state.inv.current == kWeaponHkg36 || player.state.inv.current == kWeaponEinar1) &&
               game.crosshair && game.logic.camera < 0;
#endif
    }

    void HudDraw::drawScope()
    {
        if (!scopeShown())
            return;
        // The quarter four times about the middle, each turned over the
        // ways it is from there: its outer corner is the texture's top
        // left, the middle its kSightAcross and kSightDown.
        // Through a projection of its own, pixels straight to the screen:
        // through the camera's, at a sight's narrow angle, a pixel this near
        // is a twentieth of a unit, and its corners land pixels off.
        // Its depth is kW: nearer than the near plane (128, four units), so
        // in front of any wall; further than a fade's quad (ScreenFade), so
        // under that. A vertex's unit is a 256th of a pixel, as 15 and 20
        // make it 120 / 128 and 120 / 96 of one in the clip's.
        constexpr int kW = 120;
        m4x4 flat = {};
        flat.m[0] = 15;
        flat.m[5] = 20;
        flat.m[15] = kW;
        glMatrixMode(GL_PROJECTION);
        glPushMatrix();
        glLoadMatrix4x4(&flat);
        MATRIX_CONTROL = GL_MODELVIEW;
        MATRIX_IDENTITY = 0;
        NEA_MaterialUse(static_cast<NEA_Material *>(scopeMaterial_));
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, static_cast<NEA_OtherFormatEnum>(0));
        GFX_COLOR = 0x7FFF;
        auto at = [](int dx, int dy, int s, int t)
        {
            GFX_TEX_COORD = TEXTURE_PACK(s << 4, t << 4);
            GFX_VERTEX16 = (static_cast<std::uint32_t>(-dy * 256) << 16) | (static_cast<std::uint32_t>(dx * 256) & 0xFFFF);
            GFX_VERTEX16 = 0;
        };
        constexpr int qx = kSightAcross, qy = kSightDown;
        static_assert(qx * 256 <= 32767 && qy * 256 <= 32767, "a vertex's 16 bits");
        GFX_BEGIN = GL_QUADS;
        for (int hy = -1; hy <= 1; hy += 2)
        {
            for (int hx = -1; hx <= 1; hx += 2)
            {
                // (A pixel takes the texel at its left and top edge, not its
                // middle: right of the middle and below it, the first pixel
                // would take the one past the middle. Those end a texel short
                // there, and the two sides show the same.)
                const int ms = hx > 0 ? qx - 1 : qx, mt = hy > 0 ? qy - 1 : qy;
                at(hx * qx, hy * qy, 0, 0);
                at(hx * qx, 0, 0, mt);
                at(0, 0, ms, mt);
                at(0, hy * qy, ms, 0);
            }
        }
        glMatrixMode(GL_PROJECTION);
        glPopMatrix(1);
        glMatrixMode(GL_MODELVIEW);
    }
#endif

#if HLDS_WITH(OPFOR)
    void HudDraw::drawIcons()
    {
        if (iconMaterial_ == nullptr || !atlas640_ || !netGame.playing())
            return;
        const NetMatch &match = netGame.match();
        if (match.over || !match.icons)
            return;
        // (status_icons.cpp: the first three down from the middle of the
        // screen, 100 of the 640 display's pixels in from its left, the rest
        // the same from its right -- 5 between each -- at 0.4. Through a
        // projection of its own, as the sight's: drawScope.)
        constexpr int kW = 120;
        m4x4 flat = {};
        flat.m[0] = 15;
        flat.m[5] = 20;
        flat.m[15] = kW;
        bool begun = false;
        int y[2] = {96, 96};
        for (int s = 0; s < kHudIconSlots; ++s)
        {
            const int r = match.iconShown[s] - 1;
            if (r < 0 || r >= game.logic.recordCount)
                continue;
            const LogicRecord &record = game.logic.records[r];
            const int cell = static_cast<int>(record.extra[2] & 0xFF), wide = static_cast<int>((record.extra[2] >> 8) & 0xFF),
                      high = static_cast<int>((record.extra[2] >> 16) & 0xFF);
            const int side = s < kHudIconSlots / 2 ? 0 : 1;
            const int top = y[side];
            y[side] += high + 2;
            if (cell >= kHudIconCells || wide == 0 || high == 0)
                continue;
            if (!begun)
            {
                begun = true;
                glMatrixMode(GL_PROJECTION);
                glPushMatrix();
                glLoadMatrix4x4(&flat);
                MATRIX_CONTROL = GL_MODELVIEW;
                MATRIX_IDENTITY = 0;
                NEA_MaterialUse(static_cast<NEA_Material *>(iconMaterial_));
                NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, static_cast<NEA_OtherFormatEnum>(0));
                GFX_BEGIN = GL_QUADS;
            }
            GFX_COLOR = static_cast<std::uint16_t>(record.extra[1] & 0x7FFF);
            const int left = side == 0 ? 40 : 256 - 40, t0 = cell * kHudIconCellHeight;
            auto at = [](int px, int py, int u, int v)
            {
                GFX_TEX_COORD = TEXTURE_PACK(u << 4, v << 4);
                GFX_VERTEX16 = (static_cast<std::uint32_t>(-(py - 96) * 256) << 16) |
                               (static_cast<std::uint32_t>((px - 128) * 256) & 0xFFFF);
                GFX_VERTEX16 = 0;
            };
            at(left, top, 0, t0);
            at(left, top + high, 0, t0 + high);
            at(left + wide, top + high, wide, t0 + high);
            at(left + wide, top, wide, t0);
        }
        if (!begun)
            return;
        glMatrixMode(GL_PROJECTION);
        glPopMatrix(1);
        glMatrixMode(GL_MODELVIEW);
    }
#endif

#if HLDS_WITH(DECAY)
    void HudDraw::drawSlave()
    {
        if (slaveMaterial_ == nullptr || !slavePlayers || game.logic.camera >= 0 || player.state.health <= 0)
            return;
        // (Through a projection of its own, pixels straight to the screen:
        // as a sight's, drawScope.)
        constexpr int kW = 120;
        m4x4 flat = {};
        flat.m[0] = 15;
        flat.m[5] = 20;
        flat.m[15] = kW;
        glMatrixMode(GL_PROJECTION);
        glPushMatrix();
        glLoadMatrix4x4(&flat);
        MATRIX_CONTROL = GL_MODELVIEW;
        MATRIX_IDENTITY = 0;
        NEA_MaterialUse(static_cast<NEA_Material *>(slaveMaterial_));
        // (Two of one polygon ID do not show through each other: each layer
        // has another.)
        int id = 0;
        const auto layer = [&](int alpha, std::uint16_t colour)
        {
            NEA_PolyFormat(alpha, 48 + id++, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, static_cast<NEA_OtherFormatEnum>(0));
            GFX_COLOR = colour;
            GFX_BEGIN = GL_QUADS;
        };
        const auto at = [](int px, int py, int s, int t)
        {
            GFX_TEX_COORD = TEXTURE_PACK(s << 4, t << 4);
            GFX_VERTEX16 = (static_cast<std::uint32_t>(-(py - 96) * 256) << 16) |
                           (static_cast<std::uint32_t>((px - 128) * 256) & 0xFFFF);
            GFX_VERTEX16 = 0;
        };
        const auto piece = [&](int x, int y, const UiRect &from)
        {
            at(x, y, from.x, from.y);
            at(x, y + from.h, from.x, from.y + from.h);
            at(x + from.w, y + from.h, from.x + from.w, from.y + from.h);
            at(x + from.w, y, from.x + from.w, from.y);
        };
        constexpr std::uint16_t kGreen = RGB15(22, 31, 12), kRed = RGB15(31, 0, 0);
        if (game.crosshair)
        {
            // The outer ring always; the inner while it charges; and the red
            // one once it may be let go.
            const int layers[3] = {0, 1, 3};
            for (int n = 0; n < 3 && n <= charge_; ++n)
            {
                const UiRect &from = kSlaveSight[layers[n]];
                layer(31, layers[n] == 3 ? kRed : kGreen);
                piece(128 - from.w / 2, 96 - from.h / 2, from);
            }
        }
        // Its health: a bar in the middle at the bottom, all of it faintly,
        // brighter over what is left, which shrinks from both its ends; and
        // the number, at the left.
        constexpr int kBarX = 75, kBarY = 178, kNumberX = 13;
        const int health = player.state.health > 999 ? 999 : player.state.health;
        const int gone = (kSlaveHealth.w * (100 - (health > 100 ? 100 : health)) * 82) >> 14; // (a two-hundredth of it a point)
        layer(12, kGreen);
        piece(kBarX, kBarY, kSlaveHealth);
        for (int n = 0, unit = 100; n < 3; ++n, unit = n == 1 ? 10 : 1)
        {
            int digit = 0, left = n == 0 ? health : n == 1 ? health % 100 : health % 10;
            for (; left >= unit; left -= unit)
                ++digit;
            piece(kNumberX + n * 8, kBarY, slaveDigit(digit));
        }
        if (2 * gone < kSlaveHealth.w)
        {
            layer(12, kGreen);
            piece(kBarX + gone, kBarY,
                  UiRect{static_cast<std::uint8_t>(kSlaveHealth.x + gone), kSlaveHealth.y,
                         static_cast<std::uint8_t>(kSlaveHealth.w - 2 * gone), kSlaveHealth.h});
        }
        glMatrixMode(GL_PROJECTION);
        glPopMatrix(1);
        glMatrixMode(GL_MODELVIEW);
    }
#endif

    void HudDraw::setStatus(bool suit, int health, int armor, int weapon, int clip, int spare, int extra)
    {
        suit_ = suit;
        health_ = health;
        armor_ = armor;
        weapon_ = weapon;
        clip_ = clip;
        spare_ = spare;
        extra_ = extra;
    }

    void HudDraw::draw()
    {
        // The kinds of hurt: those new this frame, those whose time is up.
        const auto now = static_cast<std::uint32_t>(static_cast<std::uint64_t>(Global::vblanks()) * 1000u / 60u);
        hurts.add(static_cast<std::uint8_t>(hurtKinds_), now);
        hurtKinds_ = 0;
        hurtPulse = HudHurts::pulse(now);
        hurts.tick(now, hurtPulse);
        // What the player has taken since the last frame. (The time a menu
        // is over the game is none of theirs.)
        static std::uint32_t last = 0;
        const std::uint32_t gone = now - last;
        last = now;
        pickups.tick(gone < 100 ? static_cast<int>(gone) : 100);
#if HLDS_WITH(DECAY)
        if (hudSeat() != pickupsSeat)
        {
            // (The other woman's things, played by one: not taken.)
            pickupsSeat = hudSeat();
            pickups.clear();
        }
        stance.look(player.state);
#endif
        pickups.look(player.state, taken_);
        taken_ = 0;
        if (game.logic.camera >= 0)
        {
            // (Nothing of it over a view from a trigger_camera.)
            spritesLive_ = false;
            for (int n = 0; n < kSprites; ++n)
                hide(n);
            flashColour = 0;
            std::memset(painColour, 0, sizeof(painColour));
            std::memset(hurtColour, 0, sizeof(hurtColour));
        }
        else if (atlas640_)
        {
            compose640();
        }
        else
        {
            compose();
        }
        const int state = enterCriticalSection();
        std::memcpy(shown, shadow, sizeof(shown));
        std::memcpy(shownWash, washRamp, sizeof(shownWash));
        std::memcpy(shownPain, painColour, sizeof(shownPain));
        std::memcpy(shownHurt, hurtColour, sizeof(shownHurt));
        leaveCriticalSection(state);
        glowLayer.publish(spritesLive_);
#ifndef HLDS_CHILD
        aimMarks.publish(spritesLive_);
#endif
    }

    void HudDraw::setGlowShape(const std::uint8_t *levels)
    {
        // (Straight onto the sheet, which may not be made yet.)
        sheet.tiles = sheetRam;
        sheet.width = 256;
        sheet.height = 128;
        for (int y = 0; y < kGlowSide; ++y)
        {
            for (int x = 0; x < kGlowSide; ++x)
                sheet.pixel(kGlowX + x, kGlowY + y, levels != nullptr ? levels[y * kGlowSide + x] : 0);
        }
        touchRows(kGlowY, kGlowSide);
    }

    void HudDraw::clear()
    {
        spritesLive_ = false;
        pickups.clear();
        for (int n = 0; n < kSprites; ++n)
            hide(n);
        flashColour = 0;
        std::memset(painColour, 0, sizeof(painColour));
        std::memset(hurtColour, 0, sizeof(hurtColour));
        const int state = enterCriticalSection();
        std::memcpy(shown, shadow, sizeof(shown));
        std::memcpy(shownWash, washRamp, sizeof(shownWash));
        std::memcpy(shownPain, painColour, sizeof(shownPain));
        std::memcpy(shownHurt, hurtColour, sizeof(shownHurt));
        leaveCriticalSection(state);
        glowLayer.publish(false);
#ifndef HLDS_CHILD
        aimMarks.publish(false);
#endif
    }

    void HudDraw::compose()
    {
        static int shownHealth = -1, shownArmor = -1, shownWeapon = -1, shownClip = -1, shownSpare = -1,
                   shownExtra = -2, shownLamp = -1;
        for (int n = 0; n < kSprites; ++n)
            hide(n);
        flashColour = 0;
        std::memset(painColour, 0, sizeof(painColour));
        spritesLive_ = false;
        if (screenFade.curtained() || frameFreeze.frozen() || !atlas_)
            return;

        // The sprites on, in the tiles' 2D layout (TopText's), added to the
        // picture; bank F theirs. (Whoever sets the video mode up -- the 3D
        // engine brought up again -- takes all that away: done again.)
        if (VRAM_F_CR != (VRAM_ENABLE | VRAM_F_MAIN_SPRITE_0x06404000))
        {
            vramSetBankF(VRAM_F_MAIN_SPRITE_0x06404000);
            sheetMade = false;
        }
        spritesOn();
        // (Under a fade's quad too: the blend cuts what they add -- ScreenFade.)
        spritesLive_ = true;
#if HLDS_WITH(HUNGER)
        const bool noHev = noHev_;
        if (noHev != sheetNoHev)
            sheetMade = false;
#else
        constexpr bool noHev = false;
#endif
#if HLDS_WITH(DECAY)
        if (hudSeat() != sheetSeat)
            sheetMade = false;
#endif
        if (!sheetMade)
        {
            sheet.tiles = sheetRam;
            sheet.width = 256;
            sheet.height = 128;
            clearSheet();
            makeWash();
            blit((32 - kHudCrosshair.w) / 2, 32 + (32 - kHudCrosshair.h) / 2, kHudCrosshair);
            ramp(kBankHud, 1, kOrange);
            ramp(kBankHud, 8, kRed);
            ramp(kBankWhite, 1, 0x7FFF);
            ramp(kBankDim, 1, kDim);
            ramp(kBankRed, 1, kRed);
            shownHealth = shownArmor = shownWeapon = shownClip = shownSpare = shownLamp = -1;
            shownExtra = -2;
            shownTrain = -1;
            if (hldata::activeGame != hldata::kGameHalfLife)
                otherHudRamps(false);
#if HLDS_WITH(DECAY)
            sheetSeat = hudSeat();
#endif
#if HLDS_WITH(HUNGER)
            sheetNoHev = noHev;
            if (noHev)
                noHevRamps();
#endif
            sheetMade = true;
        }

        // Being hurt, which wants no suit: the screen reddened all over (a
        // sheet of twelve sprites, as bright as the hurt) and a red bar on
        // each side of its middle the hurt came from.
        flashColour = screenWash(flash_, warm_);
        washOf(flashColour, nightVision_);
        if (flashColour != 0 || nightVision_)
        {
            for (int k = 0; k < 12; ++k)
            {
                sprite(8 + k, (k % 4) * 64, (k / 4) * 64, 0, 3, 0, 64, kBankFlash);
            }
#if HLDS_WITH(OPFOR)
            if (nightVision_)
                nightFlips(8);
#endif
        }
        static constexpr std::int16_t kMarks[4][4] = {{104, 52, 48, 5}, {166, 72, 5, 48}, {104, 135, 48, 5}, {85, 72, 5, 48}};
        for (int n = 0; n < 4; ++n)
        {
            if (pain_[n] <= 0)
                continue;
            const int level = pain_[n] * 24 / 256;
            painColour[n][0] = static_cast<std::uint16_t>((31 * level / 24) | ((3 * level / 24) << 5) | ((2 * level / 24) << 10));
            const int x = kMarks[n][0], y = kMarks[n][1];
            if (kMarks[n][2] > kMarks[n][3])
            {
                sprite(20 + n * 2, x, y - 1, 1, 1, 0, 64, kBankPain + n);      // 32 by 8
                sprite(21 + n * 2, x + 32, y - 1, 1, 0, 0, 64, kBankPain + n); // 16 by 8
            }
            else
            {
                sprite(20 + n * 2, x - 1, y, 2, 1, 0, 64, kBankPain + n);      // 8 by 32
                sprite(21 + n * 2, x - 1, y + 32, 2, 0, 0, 64, kBankPain + n); // 8 by 16
            }
        }
        if (!suit_)
            return;

        const bool gun = clipped(weapon_);
        // (What is thrown or put down, and what is fed from one store: a
        // count of itself.)
        const bool count = counted(weapon_);
        // The bottom row, drawn again when what it says has changed.
        const int healthShown = health_ < 25 ? -1000 - health_ : health_;
        if (healthShown != shownHealth || armor_ != shownArmor || weapon_ != shownWeapon || clip_ != shownClip ||
            spare_ != shownSpare || extra_ != shownExtra)
        {
            shownHealth = healthShown;
            shownArmor = armor_;
            shownWeapon = weapon_;
            shownClip = clip_;
            shownSpare = spare_;
            shownExtra = extra_;
            fillSheet(0, 0, 256, 32, 0);
            fillSheet(192, 32, 64, 32, 0);
            // (Screen y 160 is the sheet's row 0.)
            const int red = health_ < 25 ? 7 : 0;
            blit(6, 170 - 160, kHudCross, red);
            digits(62, 170 - 160, health_, red);
            // (No armour shown while there is none, in a suit with no HEV.)
            if (!noHev || armor_ > 0)
            {
                blit(70, 168 - 160, armor_ > 0 ? kHudSuitFull : kHudSuitEmpty);
                digits(128, 170 - 160, armor_, 0);
            }
            if (gun || count)
            {
                blit(236, 169 - 160, ammo320(weapon_));
                if (gun)
                {
                    const int at = digits(232, 170 - 160, spare_, 0);
                    digits(at - 10, 170 - 160, clip_, 0);
                }
                else
                {
                    digits(232, 170 - 160, clip_, 0);
                }
                if (extra_ >= 0)
                {
                    // (Screen y 144 is the sheet's row 32, there.)
                    blit(236, 148 - 144 + 32, kHudAmmoAr);
                    digits(232, 149 - 144 + 32, extra_, 0);
                }
            }
        }
        for (int k = 0; k < 4; ++k)
            sprite(k, k * 64, 160, 1, 3, k * 64, 0, kBankHud);
        if ((gun || count) && extra_ >= 0)
            sprite(4, 192, 144, 1, 3, 192, 32, kBankHud);

        // The lamp, at the top right as the game has it: its outline, as
        // much of it filled as there is in it, and its beam while alight.
        // Dim while it is out, red when it is nearly empty.
        if (lampSuit_)
        {
            const int lampShown = lampPercent_ * 2 + (lampOn_ ? 1 : 0);
            if (lampShown != shownLamp)
            {
                shownLamp = lampShown;
                fillSheet(32, 32, 32, 16, 0);
                blit(32, 32, kHudLampEmpty);
                const int full = kHudLampFull.w * lampPercent_ / 100;
                if (full > 0)
                    blit(32, 32, kHudLampFull, 0, kHudLampFull.w - full);
                if (lampOn_)
                    blit(32 + kHudLampFull.w, 32, kHudLampBeam);
            }
            // (In a suit with no HEV, red and alight only with a fifth left.)
            const int bank = noHev ? (lampOn_ && lampPercent_ >= 20 ? kBankHud : kBankDim)
                                   : (lampPercent_ < 20 ? kBankRed : (lampOn_ ? kBankHud : kBankDim));
            sprite(5, 256 - 8 - kHudLampBeam.w - kHudLampFull.w, 6, 1, 2, 32, 32, bank); // 32 by 16
        }
        // The crosshair, for what is aimed (unless the COMMAND line's
        // crosshair 0 took it away).
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        if ((gun || tankManned(game.logic) >= 0) && game.crosshair && !scopeShown())
#else
        if ((gun || tankManned(game.logic) >= 0) && game.crosshair)
#endif
        {
            int dx, dy;
            crosshairShift(dx, dy);
            sprite(6, 128 - 16 + dx, 96 - 16 + dy, 0, 2, 0, 32, crosshairBank(noHev ? kBankRed : kBankWhite, kBankRed));
        }
        // At a train's controls: how it is going, where the game shows it
        // (train.cpp: a third of the way across, over the numbers).
        const int train = train_ && suit_ ? trainSpeedStep(game.logic) : -1;
        if (train >= 0)
        {
            if (train != shownTrain)
            {
                shownTrain = train;
                blitTrain(64, 32, train);
            }
            sprite(30, 94, 140, 0, 2, 64, 32, kBankHud);
        }
    }

    /// compose() with the 640 set, where the game puts each piece. The sheet
    /// (bank F, as compose's) is laid out as:
    ///   rows  0..31, all across:   the bottom row of the screen (y 160..191),
    ///                              but x 96..159, where it has nothing:
    ///                              (Decay) how the player stands, at x 96
    ///   rows 32..63, x 0..127:     the marks of a hurt from the front, the back
    ///   rows 32..63, x 128..255:   the pictures of up to four kinds of hurt
    ///   rows 64..127, x 0..63:     the solid block (colour 1) of being hurt
    ///   rows 64..127, x 64..127:   the marks from the right, the left
    ///   rows 64..95, x 128..255:   the four lines of what the player has taken
    ///   rows 96..111, x 128..143:  the crosshair; x 160..191: the lamp
    ///   rows 96..111, x 144..159:  (Capture the Flag) the power-up carried
    ///   rows 112..127, x 128..191: (Capture the Flag) each team's piece
    ///   rows 96..127, x 192..223:  how a driven train is going
    /// The sprites: 0..3 the bottom row, 4 the lamp, 5 the crosshair, 6..9
    /// the kinds of hurt, 10..13 and 34..37 the left and the right halves of
    /// the lines, 14..17 the marks, 18..29 the red of being hurt, 30 the
    /// train, 31 the power-up, or (Decay) how the player stands, 32 and 33 the
    /// teams' pieces.
    void HudDraw::compose640()
    {
        static int shownHealth = -1, shownArmor = -1, shownWeapon = -1, shownClip = -1, shownSpare = -1,
                   shownExtra = -2, shownLamp = -1;
#if HLDS_WITH(OPFOR)
        static int shownCtf = -2;
        constexpr int kPowerupCell[2] = {144, 96}, kCtfCell[3] = {0, 128, 160}, kCtfCellY = 112;
        // (Black Mesa's piece in white's bank, Opposing Force's in the dim
        // one's, the power-up in red's: colours 8..14 of each.)
        constexpr int kBankCtf[3] = {0, kBankWhite, kBankDim}, kBankPowerup = kBankRed;
#endif
        constexpr int kMarkCell[4][2] = {{0, 32}, {64, 64}, {64, 32}, {96, 64}};
        constexpr int kLampCell[2] = {160, 96}, kCrosshairCell[2] = {128, 96}, kTrainCell[2] = {192, 96};
        constexpr int kHurtsMost = 4, kHurtX = 128, kHurtY = 32, kPickupX = 128, kPickupY = 64;
        // (What is in the hurts' four places, and in the four lines'.)
        static std::int8_t shownHurts[kHurtsMost];
        static HudPickups::Line shownLines[HudPickups::kLines];
#if HLDS_WITH(DECAY)
        constexpr int kStanceCell[2] = {96, 0};
        static int shownStance = -1;
#endif
        for (int n = 0; n < kSprites; ++n)
            hide(n);
        flashColour = 0;
        std::memset(painColour, 0, sizeof(painColour));
        std::memset(hurtColour, 0, sizeof(hurtColour));
        spritesLive_ = false;
        if (screenFade.curtained() || frameFreeze.frozen() || !atlas_)
            return;

        // (As compose(): the sprites on, bank F theirs, added to the picture.)
        if (VRAM_F_CR != (VRAM_ENABLE | VRAM_F_MAIN_SPRITE_0x06404000))
        {
            vramSetBankF(VRAM_F_MAIN_SPRITE_0x06404000);
            sheetMade = false;
        }
        spritesOn();
        // (Under a fade's quad too: the blend cuts what they add -- ScreenFade.)
        spritesLive_ = true;
#if HLDS_WITH(HUNGER)
        const bool noHev = noHev_;
        if (noHev != sheetNoHev)
            sheetMade = false;
#else
        constexpr bool noHev = false;
#endif
#if HLDS_WITH(DECAY)
        if (hudSeat() != sheetSeat)
            sheetMade = false;
#endif
        if (!sheetMade)
        {
            sheet.tiles = sheetRam;
            sheet.width = 256;
            sheet.height = 128;
            clearSheet();
            makeWash();
            for (int n = 0; n < 4; ++n)
                blit(kMarkCell[n][0], kMarkCell[n][1], kHud640Pain[n]);
            blit(kCrosshairCell[0] + 3, kCrosshairCell[1] + 3, kHud640Crosshair);
            ramp(kBankHud, 1, kYellowish);
            ramp(kBankHud, 8, kPainRed);
            ramp(kBankWhite, 1, 0x7FFF);
            ramp(kBankDim, 1, kDim);
            ramp(kBankRed, 1, kRedish);
            shownHealth = shownArmor = shownWeapon = shownClip = shownSpare = shownLamp = -1;
            shownExtra = -2;
            shownTrain = -1;
            std::memset(shownHurts, -1, sizeof(shownHurts));
            for (HudPickups::Line &line : shownLines)
                line = HudPickups::Line();
#if HLDS_WITH(DECAY)
            shownStance = -1;
#endif
#if HLDS_WITH(OPFOR)
            shownCtf = -2;
            shownPowerup = -1;
            for (int t = 1; t <= 2; ++t)
                ramp(kBankCtf[t], 8, kCtfTeamColour[t]);
#endif
            if (hldata::activeGame != hldata::kGameHalfLife)
                otherHudRamps(true);
#if HLDS_WITH(DECAY)
            sheetSeat = hudSeat();
#endif
#if HLDS_WITH(HUNGER)
            sheetNoHev = noHev;
            if (noHev)
                noHevRamps();
#endif
            sheetMade = true;
        }

        // Being hurt, which wants no suit: the screen reddened all over, as
        // compose() has it; the game's mark on each side the hurt came from,
        // in the display's colour (red when health is low), fading.
        flashColour = screenWash(flash_, warm_);
        washOf(flashColour, nightVision_);
        if (flashColour != 0 || nightVision_)
        {
            for (int k = 0; k < 12; ++k)
            {
                sprite(18 + k, (k % 4) * 64, (k / 4) * 64, 0, 3, 0, 64, kBankFlash);
            }
#if HLDS_WITH(OPFOR)
            if (nightVision_)
                nightFlips(18);
#endif
        }
        const std::uint16_t painIn = health_ > 25 ? (noHev ? kRedish : hudYellowish()) : kPainRed;
        for (int n = 0; n < 4; ++n)
        {
            if (pain_[n] < kPainShows)
                continue;
            ramp(painColour[n], painIn, pain_[n] > 256 ? 256 : (pain_[n] < 128 ? 128 : pain_[n]));
            const bool wide = (n & 1) == 0;
            sprite(14 + n, hudDs(kHud640PainAt[n].x), hudDs(kHud640PainAt[n].y), wide ? 1 : 2, 3, kMarkCell[n][0],
                   kMarkCell[n][1], kBankPain + n);
        }
        // The kinds of hurt, pulsing (which also wants no suit).
        if (hurts.any())
        {
            ramp(hurtColour, noHev ? kRedish : hudYellowish(), hurtPulse);
            for (int k = 0; k < HudHurts::kKinds; ++k)
            {
                // (The four newest: more at once is next to never.)
                const int at = hurts.stacked[k], x = kHurtX + at * 32;
                if (at < 0 || at >= kHurtsMost)
                    continue;
                if (shownHurts[at] != k)
                {
                    shownHurts[at] = static_cast<std::int8_t>(k);
                    fillSheet(x, kHurtY, 32, 32, 0);
                    blit(x, kHurtY, hud640Hurt(k));
                }
                sprite(6 + at, hudDs(hud640HurtAt(at).x), hudDs(hud640HurtAt(at).y), 0, 2, x, kHurtY, kBankHurts);
            }
        }
        if (!suit_)
            return;

        const bool gun = clipped(weapon_), count = counted(weapon_);
        // The bottom row, drawn again when what it says has changed. (Screen
        // y 160 is the sheet's row 0.)
        const int healthShown = health_ <= 25 ? -1000 - health_ : health_;
        if (healthShown != shownHealth || armor_ != shownArmor || weapon_ != shownWeapon || clip_ != shownClip ||
            spare_ != shownSpare || extra_ != shownExtra)
        {
            shownHealth = healthShown;
            shownArmor = armor_;
            shownWeapon = weapon_;
            shownClip = clip_;
            shownSpare = spare_;
            shownExtra = extra_;
            fillSheet(0, 0, 96, 32, 0);
            fillSheet(160, 0, 96, 32, 0);
            constexpr int kTop = 160;
            const int row = hudDs(kHud640NumberY) - kTop;
            auto bar = [&](int x640) { fillSheet(hudDs(x640), row, 1, kHud640DigitHeight, 6); };
            // Health, red when it is low; and its bar.
            const int red = health_ <= 25 ? 7 : 0;
            blit(hudDs(kHud640CrossX), hudDs(kHud640RowY) - kTop, kHud640Cross, red);
            field640(kHud640HealthX, health_, [&](int x, UiRect digit) { blit(x, row, digit, red); });
            // (In a suit with no HEV, no bar; and no armour while there is
            // none.)
            if (!noHev)
                bar(kHud640HealthBarX);
            // Armour: the suit, filled from the bottom as far as there is.
            if (!noHev || armor_ > 0)
            {
                const int suitX = hudDs(kHud640SuitX), suitY = hudDs(kHud640SuitY) - kTop;
                blit(suitX, suitY, kHud640SuitEmpty);
                const int empty = hudSuitEmptyRows(armor_);
                if (empty < kHud640SuitFull.h)
                    blit(suitX, suitY, kHud640SuitFull, 0, 0, empty, true);
                field640(kHud640ArmorX, armor_, [&](int x, UiRect digit) { blit(x, row, digit); });
            }
            // What is in hand: clip | the rest, or a count; then its icon.
            if (gun || count)
            {
                int x640 = kHud640CountX;
                if (gun)
                {
                    field640(kHud640ClipX, clip_, [&](int x, UiRect digit) { blit(x, row, digit); });
                    bar(kHud640ClipBarX);
                    x640 = kHud640SpareX;
                }
                field640(x640, gun ? spare_ : clip_, [&](int x, UiRect digit) { blit(x, row, digit); });
                blit(hudDs(hud640AmmoIconX(x640)), hudDs(kHud640NumberY - kHud640AmmoIconUp) - kTop, ammo640(weapon_));
                // The MP5's grenades, a row up, while it has any.
                if (extra_ > 0)
                {
                    const int up = hudDs(kHud640SecondY) - kTop;
                    field640(kHud640CountX, extra_, [&](int x, UiRect digit) { blit(x, up, digit); });
                    blit(hudDs(hud640AmmoIconX(kHud640CountX)), hudDs(kHud640SecondY - kHud640AmmoIconUp) - kTop,
                         hud640Ammo(kHudAmmo640ArGrenade));
                }
            }
        }
        sprite(0, 0, 160, 1, 3, 0, 0, kBankHud);
        sprite(1, 64, 160, 0, 2, 64, 0, kBankHud); // (32 square: nothing is between the two halves)
        sprite(2, 160, 160, 0, 2, 160, 0, kBankHud);
        sprite(3, 192, 160, 1, 3, 192, 0, kBankHud);
        // What the player has just taken, up the right over the ammunition:
        // its picture against the edge, how much before it.
        for (int k = 0; k < HudPickups::kLines; ++k)
        {
            const HudPickups::Line &line = pickups.lines[k];
            if (line.kind == HudPickups::kNone)
                continue;
            const int x = kPickupX + (k & 1) * 64, y = kPickupY + (k >> 1) * 16;
            constexpr int kLeft = 256 - kHudPickupWidth;
            if (!(line == shownLines[k]))
            {
                shownLines[k] = line;
                fillSheet(x, y, kHudPickupWidth, kHudPickupHeight, 0);
                pickupLine(line, x, y, kLeft, pickups_);
            }
            const bool dry = line.kind == HudPickups::kWeapon && weaponDry(player.state, line.which);
            ramp(painColour[k] + 7, dry || noHev ? kRedish : hudYellowish(), HudPickups::strength(line));
            const int top = hudDs(hud640PickupAt(k)) + 1;
            if (line.kind == HudPickups::kWeapon) // (the others are all in the right half)
                sprite(10 + k, kLeft, top, 1, 2, x, y, kBankPain + k);
            sprite(34 + k, kLeft + 32, top, 1, 2, x + 32, y, kBankPain + k); // 32 by 16
        }
#if HLDS_WITH(DECAY)
        // How the player stands, under the lamp.
        if (pickups_)
        {
            if (stance.mode != shownStance)
            {
                shownStance = stance.mode;
                fillSheet(kStanceCell[0], kStanceCell[1], 16, 16, 0);
                blitPickup(kStanceCell[0], kStanceCell[1], hudStancePicture(stance.mode), 0);
            }
            sprite(31, kHudStanceLeft, kHudStanceTop, 0, 1, kStanceCell[0], kStanceCell[1], kBankHud);
        }
#endif
#if HLDS_WITH(OPFOR)
        // Capture the Flag: each team's piece at the lower left, in its
        // colour (ctfPiece); the power-up carried at the left, half way up,
        // in its own, in the middle of the game's place for it.
        const int ctfNow = ctf_ ? ctfShown() : -1;
        if (ctfNow >= 0)
        {
            const NetMatch &match = netGame.match();
            for (int t = 1; t <= 2; ++t)
            {
                const CtfPiece piece = ctfPiece(match, t);
                if (ctfNow != shownCtf)
                    ctfDraw(piece, match.captures[t], kCtfCell[t], kCtfCellY);
                sprite(31 + t, piece.x, piece.y, 1, 2, kCtfCell[t], kCtfCellY, kBankCtf[t]); // 32 by 16
            }
            shownCtf = ctfNow;
        }
        const int carried = ctf_ ? powerupCarried(player.state) : 0;
        if (carried != 0)
        {
            if (carried != shownPowerup)
            {
                shownPowerup = carried;
                fillSheet(kPowerupCell[0], kPowerupCell[1], 16, 16, 0);
                blitCtf(kPowerupCell[0], kPowerupCell[1], hudCtfPowerup(carried), 7);
                ramp(kBankPowerup, 8, kPowerupColour[carried]);
            }
            constexpr int kSide = hudCtfPowerup(1).w, kRoom = hudDs(kHud640PowerupSide);
            sprite(31, hudDs(kHud640PowerupAt.x) + (kRoom - kSide) / 2, hudDs(kHud640PowerupAt.y) + (kRoom - kSide) / 2,
                   0, 1, kPowerupCell[0], kPowerupCell[1], kBankPowerup); // 16 by 16
        }
#endif

        // The lamp, at the top right: its outline, as much of it filled as
        // there is in it (emptying from the left), its beam while alight.
        // Dim while it is out, red when it is nearly empty.
        if (lampSuit_)
        {
            const int lampShown = lampPercent_ * 2 + (lampOn_ ? 1 : 0);
            if (lampShown != shownLamp)
            {
                shownLamp = lampShown;
                fillSheet(kLampCell[0], kLampCell[1], 32, 16, 0);
                blit(kLampCell[0], kLampCell[1], kHud640LampEmpty);
                const int empty = hudLampEmptyColumns(lampPercent_);
                if (empty < kHud640LampFull.w)
                    blit(kLampCell[0], kLampCell[1], kHud640LampFull, 0, empty, 0, true);
                if (lampOn_)
                    blit(kLampCell[0] + hudDs(kHud640BeamX) - hudDs(kHud640LampX), kLampCell[1], kHud640LampBeam);
            }
            // (In a suit with no HEV, red and alight only with a fifth left.)
            const int bank = noHev ? (lampOn_ && lampPercent_ >= 20 ? kBankHud : kBankDim)
                                   : (lampPercent_ < 20 ? kBankRed : (lampOn_ ? kBankHud : kBankDim));
            sprite(4, hudDs(kHud640LampX), hudDs(kHud640LampY), 1, 2, kLampCell[0], kLampCell[1], bank); // 32 by 16
        }
        // The crosshair, for what is aimed (unless the COMMAND line's
        // crosshair 0 took it away).
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        if ((gun || tankManned(game.logic) >= 0) && game.crosshair && !scopeShown())
#else
        if ((gun || tankManned(game.logic) >= 0) && game.crosshair)
#endif
        {
            int dx, dy;
            crosshairShift(dx, dy);
            sprite(5, hudDs(kHud640CrosshairX) - 3 + dx, hudDs(kHud640CrosshairY) - 3 + dy, 0, 1, kCrosshairCell[0],
                   kCrosshairCell[1], crosshairBank(noHev ? kBankRed : kBankWhite, kBankRed));
        }
        // At a train's controls: how it is going, where the game shows it.
        const int train = train_ && suit_ ? trainSpeedStep(game.logic) : -1;
        if (train >= 0)
        {
            if (train != shownTrain)
            {
                shownTrain = train;
                blitTrain(kTrainCell[0], kTrainCell[1], train);
            }
            sprite(30, hudDs(kHud640TrainX), hudDs(kHud640TrainY), 0, 2, kTrainCell[0], kTrainCell[1], kBankHud);
        }
    }

    void HudDraw::present()
    {
        if (sheetDirty == 0 || VRAM_F_CR != (VRAM_ENABLE | VRAM_F_MAIN_SPRITE_0x06404000))
            return;
        // (Words: video memory takes no single bytes.)
        auto *bank = reinterpret_cast<volatile std::uint32_t *>(0x06404000);
        for (int row = 0; row < 16; ++row)
        {
            if (!(sheetDirty & (1u << row)))
                continue;
            for (int w = row * 256; w < (row + 1) * 256; ++w)
                bank[w] = sheetRam[w];
        }
        sheetDirty = 0;
    }

    HL_ITCM void HudDraw::onVblank()
    {
        auto *oam = reinterpret_cast<volatile std::uint16_t *>(0x07000000) + kFirstSprite * 4;
        for (int n = 0; n < kSprites; ++n)
        {
            oam[n * 4] = shown[n][0];
            oam[n * 4 + 1] = shown[n][1];
            oam[n * 4 + 2] = shown[n][2];
        }
        for (int i = 0; i < 15; ++i)
            SPRITE_PALETTE[kBankFlash * 16 + 1 + i] = shownWash[i];
        for (int n = 0; n < 4; ++n)
        {
            for (int level = 0; level < 14; ++level)
                SPRITE_PALETTE[(kBankPain + n) * 16 + 1 + level] = shownPain[n][level];
        }
        for (int level = 0; level < 7; ++level)
            SPRITE_PALETTE[kBankHurts * 16 + 1 + level] = shownHurt[level];
    }

    bool HudDraw::showLoading()
    {
        // (Sent the game, a DS's load goes dark: its memory is short of
        // what FrameFreeze's picture takes, and the loading picture is not
        // kept. A DSi's has both: AirDevice's keptCommon.)
        if (!fullGuest())
            return false;
        // (The DSi's code: HlFullGuest.hpp.)
        return [&]() HL_FULL_CODE -> bool {
            if (loadingMaterial_ == nullptr)
            {
                NEA_Material *material = nullptr;
                NEA_Palette *palette = nullptr;
                if (!global.hasData || !TextureCache::loadFile(global.commonPath(kLoadingFile).c_str(), false, kLoadingSize,
                                                              kLoadingSize, 0, material, palette))
                    return false;
                loadingMaterial_ = material;
                loadingPalette_ = palette;
            }
            loadingShown = static_cast<NEA_Material *>(loadingMaterial_);
            // Enough pictures of it that it is what the screen shows.
            for (int n = 0; n < 2; ++n)
            {
                NEA_WaitForVBL(static_cast<NEA_UpdateFlags>(0));
                global.process(drawLoading);
            }
            NEA_WaitForVBL(static_cast<NEA_UpdateFlags>(0));
            // What is on the screen now is kept as a picture (FrameFreeze), as
            // the last frame of a map is when one map gives way to another, and
            // the texture goes: nothing drawn out of texture memory is on the
            // screen while a map's textures are written into it, and the map
            // has all of video memory to itself.
            frameFreeze.freeze();
            hideLoading();
            return true;
        }();
    }

    HL_OVL_GATED bool HudDraw::playIntro()
    {
        // (In the intro overlay: played at start-up and when the game
        // changes, never with a map.)
        HL_OVL_BRING(Intro);
        return playIntroBody();
    }

    HL_OVL_CODE(intro) bool HudDraw::playIntroBody()
    {
        if (!global.hasFat)
            return false;
        std::FILE *file = std::fopen(global.gamePath(kIntroFile).c_str(), "rb");
        if (file == nullptr)
            return false;
        IntroHeader header;
        if (std::fread(&header, sizeof(header), 1, file) != 1 || std::memcmp(header.magic, kIntroMagic, 4) != 0 ||
            header.version != kIntroVersion || header.frames == 0 || header.frameBytes != kIntroFrameBytes ||
            header.textureSize != kIntroTextureSize || header.frameMicros == 0 ||
            header.pictureWidth > kIntroTextureSize || header.pictureHeight > kIntroTextureSize)
        {
            std::fclose(file);
            return false;
        }
        // (A picture still held on the screen would hide the intro: black,
        // then the live picture, raised again with the intro's first.)
        if (frameFreeze.frozen())
        {
            screenFade.curtainDown();
            frameFreeze.thaw();
        }
        introX = header.pictureX;
        introY = header.pictureY;
        introW = header.pictureWidth;
        introH = header.pictureHeight;
        // One place in video memory for its picture, and one for its colours:
        // each picture written there in turn, in the blank before it is shown.
        NEA_TextureRegion region{};
        NEA_PaletteRegion colours{};
        NEA_Material *material = NEA_MaterialCreate();
        NEA_Palette *palette = NEA_PaletteCreate();
        auto *frame = static_cast<std::uint8_t *>(std::malloc(kIntroFrameBytes));
        bool ok = material != nullptr && palette != nullptr && frame != nullptr &&
                  NEA_TextureRegionReserve4x4(kIntroTexelBytes, &region) >= kIntroTexelBytes &&
                  NEA_PaletteRegionReserve(kIntroPaletteColours * 2, &colours) >= kIntroPaletteColours * 2;
        ok = ok &&
             NEA_MaterialTexBindFixed(material, NEA_TEX4X4, kIntroTextureSize, kIntroTextureSize,
                                      static_cast<NEA_TextureFlags>(0), region.texels) == 1 &&
             NEA_PaletteBindFixed(palette, colours.base, kIntroPaletteColours, NEA_TEX4X4) == 1;
        // The pictures are read in order, one ahead of the one shown (a few
        // kilobytes from the card each fifteenth of a second): never a wait
        // for the card in the blank, nor so long a frame that the sound runs
        // dry. One fallen behind is skipped to.
        int filePicture = 0; // where the file is
        int pending = -1;    // the picture read and waiting to be shown
        auto readPicture = [&](int n)
        {
            if (n != filePicture &&
                std::fseek(file, static_cast<long>(sizeof(header) + static_cast<std::size_t>(n) * kIntroFrameBytes),
                           SEEK_SET) != 0)
                return false;
            if (std::fread(frame, kIntroFrameBytes, 1, file) != 1)
                return false;
            filePicture = n + 1;
            pending = n;
            return true;
        };
        int shown = -1;
        if (ok && readPicture(0))
        {
            NEA_MaterialSetPalette(material, palette);
            sound.setMusic(kIntroTrack, 0);
            const std::uint32_t start = Global::vblanks();
            // (Not a press that was down when it began.)
            scanKeys();
            std::uint32_t was = keysHeld();
            while (true)
            {
                NEA_WaitForVBL(static_cast<NEA_UpdateFlags>(0));
                const std::uint64_t micros = static_cast<std::uint64_t>(Global::vblanks() - start) * 1000000u / 60u;
                const int due = static_cast<int>(micros / header.frameMicros);
                if (pending >= 0 && pending <= due)
                {
                    NEA_VramWrite(region.texels, frame, kIntroTexelBytes);
                    NEA_VramWrite(NEA_Texture4x4IndexAddress(region.texels), frame + kIntroTexelBytes, kIntroIndexBytes);
                    NEA_VramWrite(colours.base, frame + kIntroTexelBytes + kIntroIndexBytes, kIntroPaletteColours * 2);
                    shown = pending;
                    pending = -1;
                    introShown = material;
                }
                NEA_Process(drawIntro);
                // (The screen is dark from start-up: let up once there is
                // a picture to see.)
                if (shown >= 0 && screenFade.curtained())
                    screenFade.curtainUp();
                sound.frame();
                scanKeys();
                const std::uint32_t held = keysHeld();
                if (held & ~was)
                    break; // (a button, or the stylus: enough)
                was = held;
                if (due >= header.frames)
                    break;
                // The next picture, now, while this one is shown.
                if (pending < 0)
                {
                    const int next = shown + 1 > due ? shown + 1 : due;
                    if (next < header.frames && !readPicture(next))
                        break;
                }
            }
            sound.setMusic(-1, 0);
        }
        // Black again, before its memory goes.
        introShown = nullptr;
        NEA_WaitForVBL(static_cast<NEA_UpdateFlags>(0));
        NEA_Process(drawIntro);
        NEA_WaitForVBL(static_cast<NEA_UpdateFlags>(0));
        if (material != nullptr)
            NEA_MaterialDelete(material);
        if (palette != nullptr)
            NEA_PaletteDelete(palette);
        if (region.texels != nullptr)
            NEA_TextureRegionRelease(&region);
        if (colours.base != nullptr)
            NEA_PaletteRegionRelease(&colours);
        std::free(frame);
        std::fclose(file);
        return shown >= 0;
    }

    bool HudDraw::showMenu()
    {
        // (The menus' textures in banks A to C, Bank D no texture slot: BankD.)
        bankD.enterMenus();
        // (The game's, on a card or sent by a host: a console that was sent
        // it has the background, and no animated name.)
        if (!global.hasData)
            return false;
        if (menuMaterial_ == nullptr)
        {
            NEA_Material *material = nullptr;
            NEA_Palette *palette = nullptr;
            if (!TextureCache::loadFile(global.commonPath(kMenuFile).c_str(), false, kLoadingSize, kLoadingSize, 0,
                                        material, palette))
                return false;
            menuMaterial_ = material;
            menuPalette_ = palette;
        }
#if !defined(HLDS_CHILD)
        // The animated title: its pictures read from the card as they come.
        if (logoMaterial_ == nullptr)
            openLogo();
        // The title from its first picture: the first frame has only to put
        // it in place.
        logoLast_ = Global::vblanks();
        logoClock_ = 0;
        logoDue_ = 0;
        logoFrame_ = -1;
        for (std::int16_t &held : logoHeld_)
            held = -1;
        if (logoFile_ != nullptr)
            fillLogo();
#endif
        menuShown = static_cast<NEA_Material *>(menuMaterial_);
        logoShown = nullptr;
        // (The picture hideMenu left on the screen gives way to it: a map
        // load thaws it as it ends, but one that failed -- or none at all,
        // SEND GAME's -- does not.)
        frameFreeze.thaw();
        return true;
    }

    void HudDraw::menuFrame()
    {
        if (menuShown == nullptr)
            return;
#if !defined(HLDS_CHILD)
        // The title's clock: the blanks since it last looked, a second of
        // them at most (after a longer wait -- a load, the lid -- it goes on
        // from where it was), each picture due in turn, round and round.
        if (logoMaterial_ != nullptr)
        {
            const std::uint32_t now = Global::vblanks();
            std::uint32_t gap = now - logoLast_;
            logoLast_ = now;
            if (gap > 60)
                gap = 60;
            logoClock_ += gap * 1000000u;
            while (logoClock_ >= logoStep_)
            {
                logoClock_ -= logoStep_;
                if (++logoDue_ == logoFrames_)
                    logoDue_ = 0;
            }
        }
        if (!menuLogoOn_)
        {
            logoShown = nullptr;
            logoFrame_ = -1;
        }
        else if (logoMaterial_ != nullptr && logoFrame_ != logoDue_ &&
                 (logoWriting_ < 0 || vramWriter.done(logoTicket_)))
        {
            // The due picture, unpacked before it, into place in the next
            // blank (VramWriter: never while the 3D engine draws from its
            // bank), its slot kept until it is; none ready, or the last not
            // written yet: the one shown stays a frame more.
            logoWriting_ = -1;
            for (int slot = 0; slot < kLogoAhead; ++slot)
            {
                if (logoHeld_[slot] != logoDue_)
                    continue;
                auto *material = static_cast<NEA_Material *>(logoMaterial_);
                const std::uint32_t param = NEA_MaterialGetTexParam(material);
                const std::uint32_t ticket =
                    param != 0 ? vramWriter.write(reinterpret_cast<void *>(0x06800000u + ((param & 0xFFFFu) << 3)),
                                                  logoRing_ + slot * kLogoBytes, kLogoBytes)
                               : 0;
                if (ticket == 0)
                    break;
                logoWriting_ = slot;
                logoTicket_ = ticket;
                logoFrame_ = logoDue_;
                logoHeld_[slot] = -1;
                logoShown = material;
                break;
            }
        }
#endif
        NEA_Process(drawMenu);
#if !defined(HLDS_CHILD)
        // The next pictures from the card, now the frame is handed over.
        if (menuLogoOn_ && logoFile_ != nullptr)
            fillLogo();
#endif
    }

#if !defined(HLDS_CHILD)
    void HudDraw::openLogo()
    {
        // (A background that names the game has nothing laid over it.)
        if (hldata::gameInfo(hldata::activeGame).menuHasTitle)
            return;
        std::FILE *file = std::fopen(global.commonPath(kLogoFile).c_str(), "rb");
        LogoHeader header;
        NEA_Material *material = NEA_MaterialCreate();
        NEA_Palette *palette = NEA_PaletteCreate();
        // (A grey ramp: what the texels say of their brightness.)
        static std::uint16_t greys[32];
        for (int n = 0; n < 32; ++n)
            greys[n] = static_cast<std::uint16_t>(n | n << 5 | n << 10);
        bool ok = file != nullptr && std::fread(&header, sizeof(header), 1, file) == 1 &&
                  std::memcmp(header.magic, kLogoMagic, 4) == 0 &&
                  (header.version == kLogoVersion || header.version == kLogoVersionRaw) &&
                  header.width == kLogoWidth && header.height == kLogoHeight && header.frames > 0 &&
                  header.frameMicros > 0 && header.frameMicros <= 1000000u && material != nullptr &&
                  palette != nullptr;
        // Where each picture is (packed: the table; as they are: one after
        // the other), and room for the largest packed and those unpacked
        // ahead -- a menu's, given back by hideMenu.
        std::uint32_t largest = 0;
        if (ok && header.version == kLogoVersion)
        {
            logoAt_ = static_cast<std::uint32_t *>(std::malloc((header.frames + 1u) * 4u));
            ok = logoAt_ != nullptr && std::fread(logoAt_, 4, header.frames + 1u, file) == header.frames + 1u;
            for (int n = 0; ok && n < header.frames; ++n)
            {
                const std::uint32_t from = logoAt_[n], to = logoAt_[n + 1];
                ok = to > from && (from & 3) == 0 && to - from <= 2u * kLogoBytes;
                if (ok && to - from > largest)
                    largest = to - from;
            }
            ok = ok && (logoPacked_ = static_cast<std::uint32_t *>(std::malloc(largest))) != nullptr;
        }
        ok = ok && (logoRing_ = static_cast<std::uint8_t *>(std::malloc(kLogoAhead * kLogoBytes))) != nullptr &&
             NEA_MaterialTexBlank(material, NEA_A3PAL32, kLogoWidth, kLogoTextureHeight,
                                  static_cast<NEA_TextureFlags>(0)) == 1 &&
             NEA_MaterialTexGetData(material) != nullptr && NEA_PaletteLoad(palette, greys, 32, NEA_A3PAL32) == 1;
        if (ok)
        {
            NEA_MaterialSetPalette(material, palette);
            logoMaterial_ = material;
            logoPalette_ = palette;
            logoFile_ = file;
            logoFrames_ = header.frames;
            // (No picture shorter than a blank: one a blank at most, and
            // the clock's catching up below a few steps at most.)
            logoStep_ = (header.frameMicros < 16667u ? 16667u : header.frameMicros) * 60u;
            return;
        }
        if (file != nullptr)
            std::fclose(file);
        if (material != nullptr)
            NEA_MaterialDelete(material);
        if (palette != nullptr)
            NEA_PaletteDelete(palette);
        closeLogo();
    }

    void HudDraw::fillLogo()
    {
        // The pictures from the due one on (the one shown not again), as
        // many as there is room for: one a frame, so no frame waits long on
        // the card -- the clock, at most a picture every other blank, never
        // runs past them but after a wait.
        const int first = logoFrame_ == logoDue_ ? logoDue_ + 1 : logoDue_;
        auto ahead = [&](int picture)
        {
            int after = picture - first;
            if (after < 0)
                after += logoFrames_;
            return after;
        };
        int free = -1, want = -1;
        for (int slot = 0; slot < kLogoAhead; ++slot)
        {
            // (Not the one still being written into place.)
            if (slot == logoWriting_ && !vramWriter.done(logoTicket_))
                continue;
            // (One gone by, or too far ahead after a jump, makes room.)
            if (logoHeld_[slot] >= 0 && ahead(logoHeld_[slot]) >= kLogoAhead)
                logoHeld_[slot] = -1;
            if (logoHeld_[slot] < 0)
                free = slot;
        }
        if (free < 0)
            return;
        for (int after = 0; after < kLogoAhead && want < 0; ++after)
        {
            const int picture = (first + after) % logoFrames_;
            bool held = false;
            for (const std::int16_t had : logoHeld_)
                held = held || had == picture;
            if (!held)
                want = picture;
        }
        if (want >= 0 && readLogo(want, logoRing_ + free * kLogoBytes))
            logoHeld_[free] = static_cast<std::int16_t>(want);
    }

    bool HudDraw::readLogo(int picture, std::uint8_t *into)
    {
        auto *file = static_cast<std::FILE *>(logoFile_);
        if (logoAt_ == nullptr)
        {
            if (std::fseek(file, static_cast<long>(sizeof(LogoHeader) + static_cast<std::size_t>(picture) * kLogoBytes),
                           SEEK_SET) == 0 &&
                std::fread(into, kLogoBytes, 1, file) == 1)
                return true;
        }
        else
        {
            const std::uint32_t from = logoAt_[picture], size = logoAt_[picture + 1] - from;
            // (The BIOS unpacks what it is told is there: a picture's size it
            // must say, or it is not handed over.)
            if (std::fseek(file, static_cast<long>(from), SEEK_SET) == 0 && std::fread(logoPacked_, size, 1, file) == 1 &&
                logoPacked_[0] == (0x10u | static_cast<std::uint32_t>(kLogoBytes) << 8))
            {
                swiDecompressLZSSWram(logoPacked_, into);
                return true;
            }
        }
        // (The card would not give it: the title stays as it is, still, not
        // asked again every frame.)
        std::fclose(file);
        logoFile_ = nullptr;
        return false;
    }

    void HudDraw::closeLogo()
    {
        // (Nothing still to be written from what is let go.)
        for (int n = 0; n < 8 && logoWriting_ >= 0 && !vramWriter.done(logoTicket_); ++n)
            Global::waitVBlank();
        logoWriting_ = -1;
        std::free(logoAt_);
        std::free(logoPacked_);
        std::free(logoRing_);
        logoAt_ = logoPacked_ = nullptr;
        logoRing_ = nullptr;
        for (std::int16_t &held : logoHeld_)
            held = -1;
    }
#endif

    void HudDraw::hideMenu()
    {
        profileView.close();
        // (The lobby's map card goes with the title: its textures are not
        // to be beside a map's.)
        mapCard.hide();
        if (menuShown == nullptr)
            return;
        // What is on the screen stays there as a picture (as the loading
        // picture does), and its textures go.
        for (int n = 0; n < 2; ++n)
        {
            NEA_WaitForVBL(static_cast<NEA_UpdateFlags>(0));
            NEA_Process(drawMenu);
        }
        NEA_WaitForVBL(static_cast<NEA_UpdateFlags>(0));
        frameFreeze.freeze();
        menuShown = logoShown = nullptr;
        if (menuMaterial_ != nullptr)
            NEA_MaterialDelete(static_cast<NEA_Material *>(menuMaterial_));
        if (menuPalette_ != nullptr)
            NEA_PaletteDelete(static_cast<NEA_Palette *>(menuPalette_));
        if (logoMaterial_ != nullptr)
            NEA_MaterialDelete(static_cast<NEA_Material *>(logoMaterial_));
        if (logoPalette_ != nullptr)
            NEA_PaletteDelete(static_cast<NEA_Palette *>(logoPalette_));
        if (logoFile_ != nullptr)
            std::fclose(static_cast<std::FILE *>(logoFile_));
        menuMaterial_ = menuPalette_ = logoMaterial_ = logoPalette_ = logoFile_ = nullptr;
        logoFrame_ = -1;
#if !defined(HLDS_CHILD)
        closeLogo();
#endif
    }

    void HudDraw::hideLoading()
    {
        loadingShown = nullptr;
        if (loadingMaterial_ != nullptr)
            NEA_MaterialDelete(static_cast<NEA_Material *>(loadingMaterial_));
        if (loadingPalette_ != nullptr)
            NEA_PaletteDelete(static_cast<NEA_Palette *>(loadingPalette_));
        loadingMaterial_ = loadingPalette_ = nullptr;
    }
} // namespace hlrt
