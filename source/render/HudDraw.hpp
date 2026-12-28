#pragma once

#include "EngineObject.hpp"

// The head-up display, over the 3D picture as the game has it: health and
// armour at the bottom left, what is in the gun and what is carried for it
// at the bottom right, a crosshair in the middle. And the picture shown
// while a map loads.
//
// Both are the game's own pictures, cooked to the card (shared/HlUi.hpp); a
// card without them has neither. The display is not 3D at all: it is put on
// sprites of the top screen (the main engine's, in video bank F, after
// TopText's in G), added to the picture as the game adds its display -- so
// it costs the 3D engine nothing, and is always in front. A pane redrawn when
// what it shows changes: the bottom row (health, armour, ammunition), the
// lamp, the crosshair; and the red of being hurt, a sheet of sprites over all
// of it, as bright as the hurt is. The loading picture is still a quad.
//
// A card that has the game's 640 set (HlUi.hpp, kHud640File) has it drawn as
// the game draws it at 640 by 480 (HlHudLayout.hpp): its sizes, its places,
// its marks of where a hurt came from and its pictures of the kinds of hurt.
// One cooked before that has the 320 set, in the places this first had.

#include <cstdint>
#include "HlUi.hpp"

namespace hlrt
{
    class HudDraw
    {
    public:
        /// What the lamp's light may cost a frame, while it is alight: the
        /// walls it lights, drawn again on a grid of their plane (WorldDraw::
        /// lampPass) -- every 16 units on a DSi, 32 on a DS: about 70 and
        /// 20 polygons for one wall's light.
        static constexpr int kLampPolygonsDsi = 200;
        static constexpr int kLampVerticesDsi = 600;
        static constexpr int kLampPolygonsDs = 80;
        static constexpr int kLampVerticesDs = 240;
        /// Its beam is out: lit, and not Opposing Force's night vision,
        /// whose lamp has no beam (the world keeps the room for it then).
        bool lampAlight() const
        {
#if HLDS_WITH(OPFOR)
            return lampOn_ && !nightVision_;
#else
            return lampOn_;
#endif
        }

        /// Load what the display keeps. After the 3D engine is brought up
        /// (and again each time it is: forget() first).
        void load();
        /// The display's pictures (the digits, the suit, the train's): read
        /// as each map is loaded, its archive mounted -- they are the map's
        /// overlay's (HudDraw.arm.cpp). Nothing if they are there already.
        void loadPictures();
        /// ... let go of: the map's overlay leaving (GameDll.arm.cpp).
        void forgetPictures();
        /// The map's marks' sheet (HlUi.hpp: kDecalSheetTexture) and its
        /// cells, the last map's let go: as a map loads, in Bank D with the
        /// map's textures that are not 4x4 (BankD).
        void loadDecals();
        /// The map's marks' sheet (and the sight's) let go, with the map
        /// (main.cpp's dropMap): kept until the next map's were read, each
        /// sat where it was made, mid-heap, and parted the room the next
        /// level's block needs whole (c2a5e into c2a5f on a DS).
        void dropDecals();
        void forget();

        /// What to show. `suit`: the player has one (without it, nothing).
        /// `weapon` is a kWeapon*; `extra` what it has besides, or -1.
        void setStatus(bool suit, int health, int armor, int weapon, int clip, int spare, int extra);
        /// The lamp: alight or not, and how much is in it (0..100).
        void setLamp(bool on, int percent, bool suit = true)
        {
            lampOn_ = on;
            lampPercent_ = percent;
            lampSuit_ = suit;
        }
        /// Being hurt: how red the screen is (0..256) and how strongly each
        /// of the four marks round its middle shows where from (front,
        /// right, back, left).
        void setHurt(int flash, const int *pain)
        {
            flash_ = flash;
            for (int i = 0; i < 4; ++i)
                pain_[i] = pain[i];
        }
        /// The light of an explosion the player is in (RGB555, added to the
        /// whole screen this frame; 0: none). GlowLayer's.
        void setWarm(std::uint16_t colour) { warm_ = colour; }
        /// Opposing Force's night vision, its lamp (a DSi's: the game is
        /// one's only): the screen washed in a green that flickers, and the
        /// world lifted out of the dark (WorldDraw, ModelDraw).
        void setNightVision(bool on) { nightVision_ = on; }
#if HLDS_WITH(HUNGER)
        /// They Hunger's suit with no HEV in it (kArsenalNoHev): the display
        /// in red, its lamp alight only while it has a fifth left, no bar
        /// after health and no armour while there is none.
        void setNoHev(bool on) { noHev_ = on; }
#endif
        bool nightVision() const
        {
#if HLDS_WITH(OPFOR)
            return nightVision_;
#else
            return false;
#endif
        }
        /// Hurt by these kinds (HlPlayerMove.hpp's kHurt* bits): each one's
        /// picture shown at the left for a while, as the game shows them.
        void addHurt(unsigned kinds) { hurtKinds_ |= kinds; }
        /// Things taken this frame that have a picture (kHudItem* bits):
        /// listed at the right, as the game lists them. (Ammunition and
        /// weapons are seen by draw() for itself.)
        void setTaken(unsigned items) { taken_ |= items; }
        /// Once a frame, after the pass: what the sprites are to show.
        void draw();
        /// Nothing of the display shown (no game: the title).
        void clear();
        /// What the last game said is forgotten (no suit, nothing in hand,
        /// no lamp): a new game's first frames show nothing of it.
        void forgetStatus()
        {
            suit_ = false;
            health_ = 100;
            armor_ = weapon_ = clip_ = spare_ = 0;
            extra_ = -1;
            lampOn_ = lampSuit_ = nightVision_ = false;
            lampPercent_ = 100;
#if HLDS_WITH(HUNGER)
            noHev_ = false;
#endif
        }
        /// From the vertical blank interrupt: what draw() said, to the
        /// sprites' table.
        void onVblank();
        /// Right after the wait for the vertical blank, before anything is
        /// drawn: the sprites' pictures draw() changed, into video memory.
        void present();

        /// The glows' picture (GlowLayer): 32 by 32 levels of 0..15, in a
        /// corner of the sheet neither layout uses (x 224, y 96); null: none.
        void setGlowShape(const std::uint8_t *levels);
        static constexpr int kGlowTile = 512 + (96 / 8) * 32 + 224 / 8;
#ifndef HLDS_CHILD
        /// A corner of the brackets round what USE would take, and of what
        /// is round whom Lock-On holds (AimMarks): the top left one, 8 by 8,
        /// at (144, 96) of the sheet and beside it, which is free but in
        /// Opposing Force's Capture the Flag.
        static constexpr int kUseTile = 512 + (96 / 8) * 32 + 144 / 8;
        static constexpr int kLockTile = kUseTile + 1;
        static constexpr int kUseBank = 1, kLockBank = 4;
#endif
        /// The sprites were shown, added to the picture, the last frame
        /// (not under a fade's own blend, nor a view from a trigger_camera).
        bool spritesLive() const { return spritesLive_; }

    private:
        void compose(); ///< draw()'s work, into the sprites' copy
        // ... with the 640 set, where the game has each piece (HlHudLayout.hpp).
        void compose640();

    public:
        /// The marks' sheet (an NEA_Material: HlUi.hpp, kDecalSheetTexture),
        /// or null for a map that has not got one.
        void *decalMaterial() const { return decalMaterial_; }
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        /// The sniper rifle's sight, while it is up (HlUi.hpp: kScopeFile;
        /// They Hunger's rifles', kThScopeFile):
        /// over the picture, in its middle, in place of the crosshair. In the
        /// 3D pass, after the world.
        void drawScope();
#endif
#if HLDS_WITH(DECAY)
        /// An alien slave's display (Decay's last mission; HlUi.hpp,
        /// kSlaveSightTexture): its sight, by how far its charge has come
        /// (setCharge: 0 none, 1 begun, 2 to be let go), its health. In the
        /// 3D pass, after the world.
        void drawSlave();
        void setCharge(int charge) { charge_ = static_cast<std::uint8_t>(charge); }
#endif
#if HLDS_WITH(OPFOR)
        /// In a match on a map with its own pictures on the screen
        /// (ctf_hudicon: op4cp_park's points), those the host shows, where
        /// the game puts them, each in its colour -- with the 640 display.
        /// In the 3D pass, after the world.
        void drawIcons();
#endif
        /// Where picture `picture` is in it, and its colour; null if it has
        /// not got that one.
        const hldata::DecalCell *decalCell(std::uint8_t picture) const
        {
            const int at = picture < hldata::kDecalCount ? picture
                           : picture >= hldata::kDecalMapFirst && picture < hldata::kDecalMapFirst + hldata::kDecalMapMost
                               ? hldata::kDecalCount + (picture - hldata::kDecalMapFirst)
                               : -1;
            return at < 0 || decalCellOf_[at] == 0xFF ? nullptr : &decalCells_[decalCellOf_[at]];
        }

        /// Put the loading picture on the top screen and leave it there:
        /// returns once it is what the screen shows. False if the card has
        /// not got it (nothing is changed). hideLoading() when the map is in.
        bool showLoading();
        void hideLoading();

        /// The Valve intro (HlUi.hpp, kIntroFile) on the top screen, with its
        /// sound, until it is over or a button or the stylus ends it. False
        /// (and nothing shown) if the card has not got it.
        bool playIntro();
        /// The title screen's top: the game's menu background with its
        /// animated title over it, drawn by menuFrame() -- once a frame,
        /// straight after the wait for the screen: the title's picture due
        /// is put in place in the blank, and the next one read from the
        /// card after the frame is handed over -- until hideMenu(), which
        /// leaves what is on the screen as a picture. False if the card has
        /// not got the background.
        bool showMenu();
        void menuFrame();
        void hideMenu();
        /// The animated title drawn with the picture, or not (a lobby's
        /// top screen has other things to say).
        void setMenuLogo(bool on) { menuLogoOn_ = on; }
        /// Whether the title screen's top is up (showMenu, not yet hideMenu).
        bool menuShowing() const { return menuMaterial_ != nullptr; }

    private:
        bool atlas_ = false; ///< the display's pictures are read (HudDraw.arm.cpp)
        bool spritesLive_ = false;
        bool atlas640_ = false; ///< ... and they are the 640 set's (kHud640File)
        bool pickups_ = false; ///< the pictures of what the player takes are read (kHudPickupsFile)
        unsigned taken_ = 0;
        bool train_ = false; ///< the pictures of a driven train's speed are read (kHudTrainFile)
#if HLDS_WITH(OPFOR)
        bool ctf_ = false; ///< ... and Capture the Flag's (kHudCtfFile)
#endif
        void *decalMaterial_ = nullptr;
        void *decalPalette_ = nullptr;
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        void *scopeMaterial_ = nullptr; ///< its sight's picture (kScopeFile), in Bank D with the marks
        void *scopePalette_ = nullptr;
        /// The sight is shown this frame: the crosshair is not.
        bool scopeShown() const;
#endif
#if HLDS_WITH(DECAY)
        void *slaveMaterial_ = nullptr; ///< an alien slave's display (kSlaveSightTexture), in Bank D
        void *slavePalette_ = nullptr;
        std::uint8_t charge_ = 0;
#endif
#if HLDS_WITH(OPFOR)
        void *iconMaterial_ = nullptr; ///< the map's own pictures on the screen (kHudIconsTexture), in Bank D
        void *iconPalette_ = nullptr;
#endif
        /// The sheet's cells, and by picture which (0xFF: none).
        static constexpr int kDecalCellsMost = hldata::kDecalSheetMostCells;
        hldata::DecalCell decalCells_[kDecalCellsMost] = {};
        std::uint8_t decalCellOf_[hldata::kDecalCount + hldata::kDecalMapMost] = {};
        void *loadingMaterial_ = nullptr;
        void *loadingPalette_ = nullptr;
        bool menuLogoOn_ = true;
        // The title screen's (showMenu): its background, its animated title
        // (a texture rewritten as it moves, the file it moves through), and
        // which of its pictures is shown and which is due.
        void *menuMaterial_ = nullptr;
        void *menuPalette_ = nullptr;
        void *logoMaterial_ = nullptr;
        void *logoPalette_ = nullptr;
        void *logoFile_ = nullptr;
        int logoFrames_ = 0;
        int logoFrame_ = -1; ///< shown (-1: none yet)
        int logoDue_ = 0;    ///< due, by the clock
        // Its clock, in sixtieths of a microsecond (a blank adds a million):
        // the time since the picture due began, and how long each lasts.
        std::uint32_t logoClock_ = 0;
        std::uint32_t logoStep_ = 0;
        std::uint32_t logoLast_ = 0; ///< the blank the clock last saw
#if !defined(HLDS_CHILD)
        // The pictures unpacked ahead of the clock, a few frames' worth, so a
        // slow frame (the music's reading, the menu's drawing) costs none:
        // where each is in the file (none: one after the other, as they are),
        // a packed one as read, and the unpacked ones with which each is.
        static constexpr int kLogoAhead = 3;
        static constexpr int kLogoBytes = hldata::kLogoWidth * hldata::kLogoHeight;
        std::uint32_t *logoAt_ = nullptr;
        std::uint32_t *logoPacked_ = nullptr;
        std::uint8_t *logoRing_ = nullptr;
        std::int16_t logoHeld_[kLogoAhead] = {-1, -1, -1};
        /// The slot being written into place in the blanks (VramWriter), and
        /// its ticket: -1 none. (Not filled again until it is written.)
        int logoWriting_ = -1;
        std::uint32_t logoTicket_ = 0;
        void openLogo();
        void fillLogo();
        bool readLogo(int picture, std::uint8_t *into);
        void closeLogo();
#endif
        bool playIntroBody(); ///< playIntro's work, in the intro overlay
        bool suit_ = false;
        bool lampOn_ = false;
        bool nightVision_ = false;
        bool lampSuit_ = false; ///< the suit is worn: its lamp is shown, alight or not
#if HLDS_WITH(HUNGER)
        bool noHev_ = false; ///< setNoHev
#endif
        int flash_ = 0;
        std::uint16_t warm_ = 0;
        int pain_[4] = {0, 0, 0, 0};
        unsigned hurtKinds_ = 0;
        int lampPercent_ = 100;
        int health_ = 100, armor_ = 0, weapon_ = 0, clip_ = 0, spare_ = 0, extra_ = -1;
    };

    HL_ENGINE_OBJECT(HudDraw, hudDraw);
} // namespace hlrt
