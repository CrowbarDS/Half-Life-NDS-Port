#include "global_header.hpp"
#include "HlGameBuild.hpp"

#include "render/BottomScreen.hpp"

#include "HlPlayerMove.hpp"
#include "HlPreview.hpp"
#include "audio/Sound.hpp"
#include "Settings.hpp"
#include "Global.hpp"
#include "game/Input.hpp"
#include "HlTouchLayout.hpp"
#include "HlWeaponList.hpp"
#include "HlUi.hpp"
#include "Overlay.hpp"
#include "net/NetGame.hpp"
#include "ui/TouchCanvas.hpp"

#include <cstdlib>
#include <cstring>

// (The child is short of memory (HlGuest.hpp), and nothing here is drawn but
// when it changes: made small. After what is included, which others share.)
#ifdef HLDS_CHILD
#pragma GCC optimize("Os")
#endif

// A match's own screens -- its scores, its vote, its end -- are in the
// match overlay (build.py's OVERLAYS): reached through drawScores' gate, and
// main.cpp's endScreens. The overlay keeps nothing from one frame to the
// next: each gate reads it in again if the saves' work took its place.
#if !HLDS_WITH(NET)
// (No match in this program, nor its overlay: these are never shown, and the
// link leaves them out.)
#define HL_MATCH_CODE
#define HL_MATCH_WORK() ((void)0)
#elif HL_OVL_COUNT > 0
#define HL_MATCH_CODE HL_OVL_CODE(match)
#define HL_MATCH_WORK()                                                                                                \
    do                                                                                                                 \
    {                                                                                                                  \
        ::hlrt::ovl::load(::hlrt::ovl::Id::Match);                                                                     \
        HL_OVL_GATE(Match);                                                                                            \
    } while (0)
#else
#define HL_MATCH_CODE HL_OVL_CODE(match)
#define HL_MATCH_WORK() ((void)0)
#endif

namespace hlrt
{
    BottomScreen bottomScreen;

    namespace
    {
        using namespace hldata;
        /// The bar has a match's place (SPRAY, or TALK or SWITCH in it): HlControls.hpp's
        /// matchBar, as this console's settings and match have it.
        bool barOfMatch()
        {
#ifndef HLDS_CHILD
            return matchBar(netGame.playing(), Input::sprayWay(), netGame.talkAllowed() || netGame.solo()) || Input::lockBar();
#else
            return matchBar(netGame.playing(), Input::sprayWay());
#endif
        }
        /// The play screen's layout as it is now.
        TouchLayout layoutNow(bool mirrored, bool longJump)
        {
#ifndef HLDS_CHILD
            return touchLayout(mirrored, barOfMatch(), settings.jumpWalks, longJump, Input::lockColumn());
#else
            return touchLayout(mirrored, barOfMatch(), settings.jumpWalks, longJump);
#endif
        }
        // showProgress's STOP, and whether it has been touched since.
        constexpr int kStopX = 88, kStopY = 152, kStopW = 80, kStopH = 22;
        volatile bool stopShown = false, stopHit = false;

        // The weapons' pictures (ui/weapons.hic), if the card has them.
        std::uint32_t iconWords[(sizeof(IconsHeader) + kWeaponIcons * kIconMaxHeight * iconRowWords(kIconMaxWidth) * 4) / 4];
        /// ... and where a game with more weapons than those words hold has
        /// them (Opposing Force's 24: a DSi's): from the heap, as the game is
        /// chosen, never while it is played.
        std::uint32_t *iconHeap = nullptr;
        IconsView icons;
#if HLDS_WITH(HUNGER)
        // The game's own picture for the pad (ui/emblem.hic), if the card
        // has it: drawn where Half-Life has its lambda.
        std::uint32_t emblemWords[(sizeof(IconsHeader) + kEmblemSize * iconRowWords(kEmblemSize) * 4) / 4];
        IconsView emblem;
#endif

        /// The play area -- the pad and the column beside it, all the
        /// screen's width, from the bar's foot to the pad's -- copied from
        /// `from` to `to`, both laid out as the screen's: whole tiles, but of
        /// the last row of them only the pixel rows above the slots (which
        /// are drawn on the screen itself, in between).
        void copyPlay(std::uint32_t *to, const std::uint32_t *from)
        {
            const int top = kTouchPadTop / 8, bottom = kTouchPadTop + kTouchPadHeight; // (24: a tile's edge)
            const int whole = bottom / 8;
            std::memcpy(to + top * 32 * 8, from + top * 32 * 8, static_cast<std::size_t>(whole - top) * 32 * 32);
            if (const int rows = bottom - whole * 8)
            {
                for (int tx = 0; tx < 32; ++tx)
                {
                    const int at = (whole * 32 + tx) * 8;
                    std::memcpy(to + at, from + at, static_cast<std::size_t>(rows) * 4);
                }
            }
        }

#if HLDS_WATCHES
        /// The parts of a watcher's controls (drawWatch).
        constexpr unsigned kWatchBar = 1, kWatchPad = 2, kWatchViews = 4, kWatchNames = 8;
#endif

        // What a control is drawn in: at rest a dim amber line on the
        // screen's own dark, held (or in hand) the full amber on a lit
        // plate.
        void plate(const TouchRect &r, bool lit, bool faint = false)
        {
            touchCanvas.canvas().plate(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 4, lit ? kUiPanelDown : kUiBack,
                                       lit ? kUiOrange + 2 : (faint ? kUiPanel : kUiOrange));
        }

        void label(const TouchRect &r, const char *text, bool lit)
        {
            Canvas &canvas = touchCanvas.canvas();
            const FontView &font = touchCanvas.font(kFontSmall);
            plate(r, lit);
            drawTextCentred(canvas, font, r.x + r.w / 2, r.y + (r.h - font.height()) / 2, text,
                            inkFor(font, lit ? kUiWhite : kUiOrange));
        }

        /// A chevron, its point up or down, five lines thick.
        void chevron(int cx, int cy, bool up, int colour)
        {
            Canvas &canvas = touchCanvas.canvas();
            for (int t = 0; t < 5; ++t)
            {
                const int tip = up ? cy - 7 + t : cy + 7 - t, base = up ? cy + 3 + t : cy - 3 - t;
                canvas.line(cx - 11, base, cx, tip, colour);
                canvas.line(cx + 11, base, cx, tip, colour);
            }
        }

        /// A ring, `thick` pixels of it inwards from `radius`.
        void ring(int cx, int cy, int radius, int thick, int colour)
        {
            Canvas &canvas = touchCanvas.canvas();
            const int outer = radius * radius, inner = (radius - thick) * (radius - thick);
            for (int y = -radius; y <= radius; ++y)
            {
                for (int x = -radius; x <= radius; ++x)
                {
                    const int d = x * x + y * y;
                    if (d <= outer && d > inner)
                        canvas.pixel(cx + x, cy + y, colour);
                }
            }
        }
    } // namespace

    void BottomScreen::create()
    {
        touchCanvas.create();
    }

    void BottomScreen::reset()
    {
        touchCanvas.reset();
        shown_ = Shown::Nothing;
    }

    void BottomScreen::release()
    {
        shown_ = Shown::Nothing;
    }

    void BottomScreen::loadIcons()
    {
        if (iconsTried_)
            return;
        iconsTried_ = true;
        if (!global.hasData)
            return;
        icons = IconsView();
        std::free(iconHeap);
        iconHeap = nullptr;
        std::FILE *file = std::fopen(global.commonPath(kWeaponIconsFile).c_str(), "rb");
        if (file == nullptr)
            return;
        IconsHeader head{};
        if (std::fread(&head, 1, sizeof(head), file) != sizeof(head))
        {
            std::fclose(file);
            return;
        }
        const std::size_t whole =
            sizeof(IconsHeader) + static_cast<std::size_t>(head.count) * head.height * iconRowWords(head.width) * 4;
        std::uint32_t *to = iconWords;
        if (whole > sizeof(iconWords))
        {
            iconHeap = static_cast<std::uint32_t *>(std::malloc(whole));
            to = iconHeap;
        }
        std::size_t size = 0;
        if (to != nullptr)
        {
            std::memcpy(to, &head, sizeof(head));
            size = sizeof(head) + std::fread(reinterpret_cast<std::uint8_t *>(to) + sizeof(head), 1,
                                             whole - sizeof(head), file);
        }
        std::fclose(file);
        if (to != nullptr)
            icons.open(reinterpret_cast<const std::uint8_t *>(to), size);
#if HLDS_WITH(HUNGER)
        emblem = IconsView();
        if (std::FILE *own = std::fopen(global.commonPath(kEmblemFile).c_str(), "rb"))
        {
            const std::size_t read = std::fread(emblemWords, 1, sizeof(emblemWords), own);
            std::fclose(own);
            emblem.open(reinterpret_cast<const std::uint8_t *>(emblemWords), read, kEmblemSize, kEmblemSize);
        }
#endif
    }

    void BottomScreen::drawBar()
    {
        Canvas &canvas = touchCanvas.canvas();
        // (The bar has other buttons in a match: what was there before is
        // cleared, not drawn over.)
        matchBar_ = barOfMatch();
#ifndef HLDS_CHILD
        talkBar_ = netGame.talkAllowed();
#endif
        const TouchLayout at = layoutNow(mirrored_, longJump_);
        canvas.fill(0, 0, kTouchWidth, kTouchBarHeight, kUiBack);
        label(at.menu, "MENU", held_ == kTouchMenu);
        label(at.use, "USE", held_ == kTouchUse);
        if (at.walk.y == 0)
            label(at.walk, "WALK", walking_ || held_ == kTouchWalk);
        if (at.spray.w > 0)
            label(at.spray, netGame.solo() ? "SWITCH" : talkBar_ ? "TALK" : netGame.playing() ? "SPRAY" : "LOCK", held_ == kTouchSpray);
        // RELOAD is faint while there is nothing to reload: no gun in
        // hand, a full one, or nothing carried for it.
        if (canReload_ || held_ == kTouchReload)
        {
            label(at.reload, "RELOAD", held_ == kTouchReload);
        }
        else
        {
            const FontView &font = touchCanvas.font(kFontSmall);
            plate(at.reload, false, true);
            drawTextCentred(canvas, font, at.reload.x + at.reload.w / 2, at.reload.y + (at.reload.h - font.height()) / 2,
                            "RELOAD", inkFor(font, kUiGrey));
        }
    }

    void BottomScreen::drawPad()
    {
        drawPadIn(layoutNow(mirrored_, longJump_).pad);
    }

    void BottomScreen::drawPadIn(const TouchRect &r)
    {
        Canvas &canvas = touchCanvas.canvas();
        canvas.plate(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 6, kUiBack, kUiOrange);
        // The mark of the place in its middle, as faint as a line can be:
        // it is where the stylus rests, not something to read.
        const int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
#if HLDS_WITH(HUNGER)
        loadIcons();
        // (They Hunger's own picture instead, if the card has it: in its
        // red, dim, the brightest of it no more than half.)
        if (emblem.count() > 0)
        {
            constexpr int inks[4] = {0, kUiOrange, kUiOrange, kUiOrange + 1};
            const int left = cx - emblem.width() / 2, top = cy - emblem.height() / 2;
            for (int y = 0; y < emblem.height(); ++y)
            {
                for (int x = 0; x < emblem.width(); ++x)
                {
                    if (const int level = emblem.level(0, x, y))
                        canvas.pixel(left + x, top + y, inks[level]);
                }
            }
        }
        else
#endif
        {
            ring(cx, cy, 30, 4, kUiPanel);
            for (int t = 0; t < 5; ++t)
            {
                canvas.line(cx - 7 + t, cy - 17, cx + 9 + t, cy + 17, kUiPanel);
                canvas.line(cx - 1 + t, cy - 3, cx - 13 + t, cy + 17, kUiPanel);
            }
            canvas.fill(cx - 12, cy - 17, 10, 3, kUiPanel);
        }
        // ... and a tick at the middle of each side.
        canvas.fill(cx - 8, r.y + 1, 16, 2, kUiOrange);
        canvas.fill(cx - 8, r.y + r.h - 3, 16, 2, kUiOrange);
        canvas.fill(r.x + 1, cy - 8, 2, 16, kUiOrange);
        canvas.fill(r.x + r.w - 3, cy - 8, 2, 16, kUiOrange);
    }

    HL_ARM void BottomScreen::drawColumn()
    {
        Canvas &canvas = touchCanvas.canvas();
        const TouchLayout at = layoutNow(mirrored_, longJump_);
        const FontView &font = touchCanvas.font(kFontSmall);
        // (The jump button asked to walk: WALK is where JUMP was.)
        const bool walkOnTop = at.walk.y != 0;
        const struct
        {
            const TouchRect &r;
            const char *name;
            bool up, lit;
        } buttons[] = {{walkOnTop ? at.walk : at.jump, walkOnTop ? "WALK" : "JUMP", true,
                        walkOnTop ? walking_ || held_ == kTouchWalk : held_ == kTouchJump},
                       {at.duck, "DUCK", false, held_ == kTouchDuck}};
        for (const auto &b : buttons)
        {
            plate(b.r, b.lit);
            const int cx = b.r.x + b.r.w / 2;
            // (Halved for LONG JUMP, it has room for its name and no more.)
            // (With LOCK there too, a little less than all it had.)
            if (b.r.h > 30)
                chevron(cx, b.r.y + (b.up ? (b.r.h < 40 ? 11 : 15) : b.r.h - (b.r.h < 40 ? 11 : 15)), b.up, b.lit ? kUiWhite + 2 : kUiOrange + 1);
            drawTextCentred(canvas, font, cx, b.r.h <= 30 ? b.r.y + (b.r.h - font.height()) / 2 : (b.up ? b.r.y + b.r.h - font.height() - 3 : b.r.y + 3), b.name,
                            inkFor(font, b.lit ? kUiWhite : kUiOrange));
        }
        if (at.longJump.w > 0)
        {
            const bool lit = held_ == kTouchLongJump;
            plate(at.longJump, lit);
            drawTextCentred(canvas, font, at.longJump.x + at.longJump.w / 2,
                            at.longJump.y + (at.longJump.h - font.height()) / 2, "LONG", inkFor(font, lit ? kUiWhite : kUiOrange));
        }
#ifndef HLDS_CHILD
        if (at.lock.w > 0)
        {
            const bool lit = held_ == kTouchLock;
            plate(at.lock, lit);
            drawTextCentred(canvas, font, at.lock.x + at.lock.w / 2, at.lock.y + (at.lock.h - font.height()) / 2, "LOCK",
                            inkFor(font, lit ? kUiWhite : kUiOrange));
        }
#endif
        // Between them the lamp: a bulb with its rays, lit while it is
        // alight, and under it what is left in it. Faint with no suit to
        // have one.
        {
            const TouchRect &r = at.lamp;
            const bool lit = lampOn_ || held_ == kTouchLamp;
            plate(r, lit, !lampSuit_);
            const int colour = !lampSuit_ ? kUiGrey : (lit ? kUiWhite + 2 : kUiOrange + 1);
            const int cx = r.x + 13, cy = r.y + 12;
            ring(cx, cy, 5, lampOn_ ? 5 : 2, colour);
            for (int k = 0; k < 3; ++k)
            {
                // (Three rays, out to the side the gauge's numbers are.)
                const int dy = (k - 1) * 5;
                canvas.line(cx + 8, cy + dy, cx + 13, cy + dy + (k - 1) * 2, lampOn_ ? colour : (lampSuit_ ? kUiOrange : kUiGrey));
            }
            if (lampSuit_)
            {
                char text[8];
                std::snprintf(text, sizeof(text), "%d", lampBar_ < 0 ? 0 : lampBar_ * 100 / (r.w - 10));
                drawText(canvas, font, r.x + r.w - 5 - textWidth(font, text), r.y + 12 - font.height() / 2, text,
                         inkFor(font, lit ? kUiWhite : kUiOrange));
                // The gauge.
                const int wide = r.w - 10, left = r.x + 5, top = r.y + r.h - 9;
                canvas.fill(left, top, wide, 4, lit ? kUiBack : kUiTrack);
                canvas.fill(left, top, lampBar_ < 0 ? 0 : lampBar_, 4, lampBar_ * 5 < wide ? kUiRed : kUiOrange + 2);
            }
        }
    }

    void BottomScreen::setLamp(bool suit, bool on, int percent)
    {
        const int bar = suit ? percent * (touchLayout(false).lamp.w - 10) / 100 : -1;
        if (suit == lampSuit_ && on == lampOn_ && bar == lampBar_)
            return;
        lampSuit_ = suit;
        lampOn_ = on;
        lampBar_ = bar;
        if (shown_ == Shown::Pad)
            columnChanged();
    }

#if HLDS_WITH(HUNGER)
    /// They Hunger's names for the weapons in Half-Life's places: its TNT,
    /// flamethrower and chaingun (null: Half-Life's own).
    static const char *hungerName(int weapon, bool full)
    {
        switch (weapon)
        {
        case kWeaponGrenade: return "TNT";
        case kWeaponEgon: return full ? "FLAMETHROWER" : "FLAME";
        case kWeaponHornetgun: return full ? "CHAINGUN" : "CHAIN";
        default: return nullptr;
        }
    }
#endif

    HL_ARM void BottomScreen::drawSlots()
    {
        // (What a slot says with no picture to show: by weapon.)
        static const char *const kNames[kWeaponRows] = {"",     "BAR",  "9MM",   "SHOT", "GREN", "MP5",
                                                         ".357", "XBOW", "SATCH", "MINE", "SNARK",
                                                         "RPG",  "TAU",  "EGON",  "HIVE",
#if HLDS_WITH(OPFOR)
                                                         // Opposing Force's.
                                                         "KNIFE", "WRNCH", "BARN", "EAGLE", "M249",
                                                         "DISP", "M40A1", "SPORE", "SHOCK", "PENG",
#elif HLDS_WITH(HUNGER)
                                                         "", "", "", "", "", "", "", "", "", "",
#elif HLDS_WITH(DECAY)
                                                         "", "", "", "", "CLAWS", "DISP",
#endif
#if HLDS_WITH(HUNGER)
                                                         // They Hunger's.
                                                         "SHOVL", "SPANR", "AP9", "TAUR", "G36", "SNIPE", "MEDKT",
#endif
        };
        Canvas &canvas = touchCanvas.canvas();
        const TouchLayout at = layoutNow(mirrored_, longJump_);
        const FontView &font = touchCanvas.font(kFontSmall);
        loadIcons();
        // (Lit, besides the one in hand: the slot touched, and the one whose
        // list is up.)
        const int touched = touchSlotOf(held_), listed = list_.open() && !list_.closing ? list_.category - 1 : -1;
        for (int n = 0; n < at.slots; ++n)
        {
            // The game's slot n + 1, a kind of weapon: shown as the one of
            // them in hand, or else the first of them carried.
            const TouchRect &r = at.slot[n];
            int count = 0;
            const std::uint8_t *list = weaponsOfCategory(n + 1, count);
            int weapon = kWeaponNone;
            for (int k = 0; k < count && weapon == kWeaponNone; ++k)
            {
                if (list[k] == weapon_ && (have_ & (1u << list[k])))
                    weapon = list[k];
            }
            for (int k = 0; k < count && weapon == kWeaponNone; ++k)
            {
                if (have_ & (1u << list[k]))
                    weapon = list[k];
            }
            const bool carried = weapon != kWeaponNone, inHand = carried && weapon == weapon_;
            // (Under it, in hand, its ammunition: none for what is swung.)
            const AmmoShown shown = weaponAmmoShown(weapon);
            const bool counts = inHand && shown != AmmoShown::None;
            // Lit in hand; and while it is touched, or its list is up.
            const bool lit = inHand || (carried && (n == touched || n == listed));
            plate(r, lit, !carried);
            if (!carried)
                continue;
            const int cx = r.x + r.w / 2;
            const int top = r.y + (counts ? 3 : (r.h - icons.height()) / 2);
            const int icon = weapon - 1;
            if (icon < icons.count())
            {
                // The game's picture: dim while it waits, bright in hand.
                const int inks[4] = {0, lit ? kUiOrange + 1 : kUiOrange, lit ? kUiOrange + 2 : kUiOrange + 1,
                                     lit ? kUiWhite + 2 : kUiOrange + 1};
                const int left = cx - icons.width() / 2;
#if HLDS_WITH(OPFOR)
                // (Kept inside the slot's edge: a card cooked before its
                // pictures were made to fit seven slots has them wider.)
                const int from = r.x + 2 - left > 0 ? r.x + 2 - left : 0;
                const int to = r.x + r.w - 2 - left < icons.width() ? r.x + r.w - 2 - left : icons.width();
#else
                const int from = 0, to = icons.width();
#endif
                for (int y = 0; y < icons.height(); ++y)
                {
                    for (int x = from; x < to; ++x)
                    {
                        if (const int level = icons.level(icon, x, y))
                            canvas.pixel(left + x, top + y, inks[level]);
                    }
                }
            }
            else
            {
#if HLDS_WITH(HUNGER)
                const char *name = kNames[weapon];
                if (const char *own = hungerName(weapon, false))
                    name = own;
                drawTextCentred(canvas, font, cx, r.y + (counts ? 3 : (r.h - font.height()) / 2), name,
                                inkFor(font, lit ? kUiWhite : kUiOrange));
#else
                drawTextCentred(canvas, font, cx, r.y + (counts ? 3 : (r.h - font.height()) / 2),
                                kNames[weapon], inkFor(font, lit ? kUiWhite : kUiOrange));
#endif
            }
            if (!counts)
                continue;
            // Under it, what is in it and what is carried for it -- or as
            // much of that as the slot is wide. (What is thrown or put down
            // is a count of itself.)
            char text[16];
            std::snprintf(text, sizeof(text), "%d/%d", clip_, spare_);
            if (shown == AmmoShown::Count || textWidth(font, text) > r.w - 6)
                std::snprintf(text, sizeof(text), "%d", clip_);
            drawTextCentred(canvas, font, cx, r.y + r.h - font.height() - 1, text, inkFor(font, kUiWhite));
        }
    }

    void BottomScreen::setWeaponList(const WeaponList &list)
    {
        const int hover = list.owned ? list.hover : -1;
        if (list.category == list_.category && list.slide == list_.slide && hover == listHover_ &&
            list.count == list_.count)
            return;
        const bool slot = list.category != list_.category || list.closing != list_.closing;
        list_ = list;
        listHover_ = hover;
        if (shown_ != Shown::Pad)
            return;
        drawPlayArea();
        // (Its slot is lit while it is up.)
        if (slot)
            drawSlots();
    }

    void BottomScreen::drawPlayArea()
    {
        // What was under it, then it where it is now -- off the screen, from
        // the screen as it is: put on it whole, in the next vertical blank
        // (present). (It covers the column too, for a slot at the side.)
        copyPlay(touchCanvas.copyTiles(), touchCanvas.screenTiles());
        touchCanvas.offScreen(touchCanvas.copyTiles());
        touchCanvas.canvas().fill(0, kTouchPadTop, kTouchWidth, kTouchPadHeight, kUiBack);
        drawPad();
        drawColumn();
        if (list_.open())
            drawWeaponList();
        touchCanvas.onScreen();
        padPending_ = true;
    }

    [[gnu::noinline]] void BottomScreen::columnChanged()
    {
        if (list_.open() || padPending_)
            drawPlayArea();
        else
            drawColumn();
    }

    void BottomScreen::present()
    {
        if (!padPending_)
            return;
        padPending_ = false;
        if (shown_ == Shown::Pad)
            copyPlay(touchCanvas.screenTiles(), touchCanvas.copyTiles());
    }

    /// The list of a slot's weapons: each its picture and its name, the one
    /// in hand lit, the one under the stylus pressed, one with nothing to
    /// fire grey; risen out of the pad's bottom edge as far as it has slid.
    HL_ARM void BottomScreen::drawWeaponList()
    {
        static const char *const kFull[kWeaponRows] = {"",         "CROWBAR",  "9MM PISTOL", "SHOTGUN",  "GRENADES",
                                                        "MP5",      ".357",     "CROSSBOW",   "SATCHELS", "TRIPMINES",
                                                        "SNARKS",   "RPG",      "TAU CANNON", "GLUON GUN", "HIVEHAND",
#if HLDS_WITH(OPFOR)
                                                        // Opposing Force's.
                                                        "KNIFE",    "PIPE WRENCH", "BARNACLE", "DESERT EAGLE", "M249",
                                                        "DISPLACER", "SNIPER RIFLE", "SPORE LAUNCHER", "SHOCK ROACH",
                                                        "PENGUINS",
#elif HLDS_WITH(HUNGER)
                                                        "", "", "", "", "", "", "", "", "", "",
#elif HLDS_WITH(DECAY)
                                                        "", "", "", "", "CLAWS", "DISPLACER",
#endif
#if HLDS_WITH(HUNGER)
                                                        // They Hunger's.
                                                        "SHOVEL", "SPANNER", "AP9", "TAURUS", "HK G36", "SNIPER RIFLE",
                                                        "MEDKIT",
#endif
        };
        const TouchLayout at = layoutNow(mirrored_, longJump_);
        const TouchRect r = weaponListRect(list_, at);
        const int drop = (256 - list_.slide) * (r.h + 4) / 256;
        // (Drawn into the screen's rows down to the pad's bottom edge, and no
        // further -- what is still below it is not seen, and the slots are
        // never touched: the play area drawn again puts all of it right.)
        Canvas band = touchCanvas.canvas();
        band.height = weaponListFloor(at) / 8 * 8;
        const FontView &font = touchCanvas.font(kFontSmall);
        loadIcons();
        const int top = r.y + drop;
        band.plate(r.x, top, r.w, r.h, 4, kUiBack, kUiOrange + 2);
        for (int n = 0; n < list_.count; ++n)
        {
            const int weapon = list_.weapons[n];
            const int y = top + 2 + n * kWeaponListRow;
            const bool inHand = weapon == weapon_, under = n == listHover_;
            const bool dry = (list_.empty & (1u << weapon)) != 0;
            band.button(r.x + 3, y + 1, r.w - 6, kWeaponListRow - 2, under);
            if (inHand)
                band.frame(r.x + 3, y + 1, r.w - 6, kWeaponListRow - 2, kUiOrange + 2);
            const int icon = weapon - 1;
            if (icon < icons.count())
            {
                const int base = dry ? kUiGrey : kUiOrange;
                const int inks[4] = {0, base, base + 1, dry ? kUiGrey + 2 : kUiWhite + 2};
                const int left = r.x + 6, iconTop = y + (kWeaponListRow - icons.height()) / 2;
                for (int py = 0; py < icons.height(); ++py)
                {
                    for (int px = 0; px < icons.width(); ++px)
                    {
                        if (const int level = icons.level(icon, px, py))
                            band.pixel(left + px, iconTop + py, inks[level]);
                    }
                }
            }
#if HLDS_WITH(HUNGER)
            const char *name = kFull[weapon];
            if (const char *own = hungerName(weapon, true))
                name = own;
            drawText(band, font, r.x + 50, y + (kWeaponListRow - font.height()) / 2, name,
                     inkFor(font, dry ? kUiGrey : (inHand || under ? kUiWhite : kUiOrange)));
#else
            drawText(band, font, r.x + 50, y + (kWeaponListRow - font.height()) / 2, kFull[weapon],
                     inkFor(font, dry ? kUiGrey : (inHand || under ? kUiWhite : kUiOrange)));
#endif
        }
    }

    void BottomScreen::showPad()
    {
        stopShown = false;
        create();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        touchCanvas.untintAll(); // (a menu's colours of its own go)
        padPending_ = false; // (drawn on the screen now, all of it)
        mirrored_ = settings.leftHanded;
#if HLDS_WATCHES
        if (netGame.steppedOut())
        {
            shown_ = Shown::Watch;
            watchNow(watchSaid_);
            drawWatch(kWatchBar | kWatchPad | kWatchViews | kWatchNames);
            return;
        }
#endif
        shown_ = Shown::Pad;
        drawBar();
        drawPad();
        drawColumn();
        drawSlots();
        if (list_.open())
            drawWeaponList();
    }

#if HLDS_WATCHES
    void BottomScreen::watchNow(WatchSaid &said) const
    {
        // (All of it, its padding too: it is compared as bytes.)
        std::memset(&said, 0, sizeof(said));
        const NetMatch &match = netGame.match();
        std::int8_t who[kNetPlayers];
        said.names = static_cast<std::uint8_t>(netWatchList(match, who));
        said.followed = -1;
        for (int n = 0; n < said.names; ++n)
        {
            const int p = who[n];
            WatchSaid::Name &name = said.name[n];
            std::strncpy(name.text, match.names[p][0] != 0 ? match.names[p] : "...", sizeof(name.text) - 1);
            name.frags = static_cast<std::int16_t>(netShownFrags(match, p));
            name.dead = (netPlayer(match, p).flags & kNetAlive) == 0;
            if (p == match.watched)
                said.followed = static_cast<std::int8_t>(n);
        }
        said.held = static_cast<std::int16_t>(held_);
        said.view = static_cast<std::uint8_t>(match.watchMode);
        said.talk = netGame.talkAllowed();
        said.place = netGame.placeLeft();
        said.mirrored = settings.leftHanded;
    }

    void BottomScreen::watchFrame()
    {
        if (shown_ != Shown::Pad && shown_ != Shown::Watch)
            return;
        if (netGame.steppedOut() != (shown_ == Shown::Watch))
        {
            showPad();
            return;
        }
        if (shown_ != Shown::Watch)
            return;
        WatchSaid now;
        watchNow(now);
        if (std::memcmp(&now, &watchSaid_, sizeof(now)) == 0)
            return;
        const WatchSaid was = watchSaid_;
        watchSaid_ = now;
        // (A second row of names, or the other hand: everything moves.)
        if ((now.names > kWatchNamesRow) != (was.names > kWatchNamesRow) || now.mirrored != was.mirrored)
        {
            showPad();
            return;
        }
        auto on = [&](int first, int last)
        { return now.held != was.held && ((now.held >= first && now.held <= last) || (was.held >= first && was.held <= last)); };
        unsigned parts = 0;
        if (now.talk != was.talk || now.place != was.place || on(kTouchMenu, kTouchMenu) || on(kTouchSpray, kTouchSpray) ||
            on(kTouchPlay, kTouchPlay))
            parts |= kWatchBar;
        if (now.view != was.view || on(kTouchView, kTouchFlyDown))
            parts |= kWatchViews;
        if (now.names != was.names || now.followed != was.followed || std::memcmp(now.name, was.name, sizeof(now.name)) != 0 ||
            on(kTouchName, kTouchName + kWatchNamesMost - 1))
            parts |= kWatchNames;
        if (parts != 0)
            drawWatch(parts);
    }

    HL_OVL_GATED void BottomScreen::drawWatch(unsigned parts)
    {
        HL_MATCH_WORK();
        drawWatchBody(parts);
    }

    HL_MATCH_CODE void BottomScreen::drawWatchBody(unsigned parts)
    {
        Canvas &canvas = touchCanvas.canvas();
        const FontView &font = touchCanvas.font(kFontSmall);
        const WatchSaid &said = watchSaid_;
        const bool flying = said.view == static_cast<std::uint8_t>(NetWatchMode::Free);
        const WatchLayout at = watchLayout(said.mirrored, said.names, flying, said.talk);
        if (parts & kWatchBar)
        {
            canvas.fill(0, 0, kTouchWidth, kTouchBarHeight, kUiBack);
            label(at.menu, "MENU", said.held == kTouchMenu);
            if (said.talk)
                label(at.talk, "TALK", said.held == kTouchSpray);
            else
                drawTextCentred(canvas, font, at.title.x + at.title.w / 2, at.title.y + (at.title.h - font.height()) / 2,
                                "WATCHING", inkFor(font, kUiGrey));
            // (PLAY is faint while every place to play is taken.)
            plate(at.play, said.place && said.held == kTouchPlay, !said.place);
            drawTextCentred(canvas, font, at.play.x + at.play.w / 2, at.play.y + (at.play.h - font.height()) / 2, "PLAY",
                            inkFor(font, !said.place ? kUiGrey : said.held == kTouchPlay ? kUiWhite : kUiOrange));
        }
        if (parts & kWatchPad)
            drawPadIn(at.pad);
        if (parts & kWatchViews)
        {
            static const char *const kViews[3] = {"BEHIND", "EYES", "FLY"};
            canvas.fill(at.view[0].x, kTouchPadTop, at.view[0].w, at.pad.h, kUiBack);
            for (int n = 0; n < 3; ++n)
                label(at.view[n], kViews[n], said.view == n || said.held == kTouchView + n);
            if (flying)
            {
                for (const bool up : {true, false})
                {
                    const TouchRect &r = up ? at.up : at.down;
                    const bool lit = said.held == (up ? kTouchFlyUp : kTouchFlyDown);
                    plate(r, lit);
                    chevron(r.x + r.w / 2, r.y + r.h / 2, up, lit ? kUiWhite + 2 : kUiOrange + 2);
                }
            }
        }
        if (parts & kWatchNames)
        {
            const int top = at.pad.y + at.pad.h;
            canvas.fill(0, top, kTouchWidth, 192 - top, kUiBack);
            for (int n = 0; n < said.names; ++n)
            {
                const TouchRect &r = at.name[n];
                const WatchSaid::Name &name = said.name[n];
                const bool lit = n == said.followed || said.held == kTouchName + n;
                plate(r, lit);
                const Ink ink = inkFor(font, name.dead ? kUiGrey : lit ? kUiWhite : kUiOrange);
                char frags[8], text[sizeof(name.text)];
                std::snprintf(frags, sizeof(frags), "%d", name.frags);
                // One row: the frags under the name. Two: beside it.
                const bool under = said.names <= kWatchNamesRow;
                const int wide = textWidth(font, frags), room = under ? r.w - 8 : r.w - 12 - wide;
                std::snprintf(text, sizeof(text), "%.*s", textFit(font, name.text, room), name.text);
                if (under)
                {
                    drawTextCentred(canvas, font, r.x + r.w / 2, r.y + 3, text, ink);
                    drawTextCentred(canvas, font, r.x + r.w / 2, r.y + r.h - font.height() - 3, frags, ink);
                }
                else
                {
                    const int y = r.y + (r.h - font.height()) / 2;
                    drawText(canvas, font, r.x + 4, y, text, ink);
                    drawText(canvas, font, r.x + r.w - 5 - wide, y, frags, ink);
                }
            }
        }
    }
#endif

    void BottomScreen::setStatus(int weapon, int clip, int spare, unsigned have, unsigned empty, bool canReload)
    {
#ifndef HLDS_CHILD
        const bool bar = canReload != canReload_ || barOfMatch() != matchBar_ || netGame.talkAllowed() != talkBar_;
#else
        const bool bar = canReload != canReload_ || barOfMatch() != matchBar_;
#endif
        const bool slots = weapon != weapon_ || clip != clip_ || spare != spare_ || have != have_;
        empty_ = empty;
        canReload_ = canReload;
        weapon_ = weapon;
        clip_ = clip;
        spare_ = spare;
        have_ = have;
        if (shown_ != Shown::Pad)
            return;
        if (bar)
            drawBar();
        if (slots)
            drawSlots();
    }

    void BottomScreen::setWalking(bool walking)
    {
        if (walking == walking_)
            return;
        walking_ = walking;
        if (shown_ != Shown::Pad)
            return;
        if (layoutNow(mirrored_, longJump_).walk.y == 0)
            drawBar();
        else
            columnChanged();
    }

    void BottomScreen::setLongJump(bool has)
    {
        if (has == longJump_)
            return;
        longJump_ = has;
        if (shown_ != Shown::Pad)
            return;
        // (The column is cut differently, down to DUCK with LOCK in it: what
        // was there before is cleared, not drawn over.)
        const TouchRect duck = layoutNow(mirrored_, longJump_).duck;
        touchCanvas.canvas().fill(duck.x, kTouchBarHeight, duck.w, duck.y + duck.h - kTouchBarHeight, kUiBack);
        columnChanged();
    }

    void BottomScreen::setPressed(int held)
    {
        if (held == held_)
            return;
        const int was = held_;
        held_ = held;
        if (shown_ != Shown::Pad)
            return;
        auto onBar = [](int on)
        { return on == kTouchMenu || on == kTouchUse || on == kTouchReload || on == kTouchSpray || on == kTouchWalk; };
        if (onBar(was) || onBar(held))
            drawBar();
        auto onColumn = [](int on) { return on == kTouchJump || on == kTouchDuck || on == kTouchLamp || on == kTouchWalk || on == kTouchLongJump || on == kTouchLock; };
        if (onColumn(was) || onColumn(held))
            columnChanged();
        // (A slot is lit while the stylus is on it, as well as in hand.)
        auto onSlot = [](int on) { return touchSlotOf(on) >= 0; };
        if (onSlot(was) || onSlot(held))
            drawSlots();
    }

    void BottomScreen::showMessage(const char *line1, const char *line2)
    {
        stopShown = false;
        create();
        touchCanvas.pageOff();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        shown_ = Shown::Message;
        padPending_ = false;
        const FontView &title = touchCanvas.font(kFontTitle), &font = touchCanvas.font(kFontMedium);
        drawTextCentred(canvas, title, 128, 84, line1, inkFor(title, kUiOrange));
        // (As much of the second line as the screen is wide.)
        char cut[64];
        std::snprintf(cut, sizeof(cut), "%.*s", textFit(font, line2, 248), line2);
        drawTextCentred(canvas, font, 128, 112, cut, inkFor(font, kUiWhite));
        touchCanvas.pageOn();
    }

    HL_OVL_GATED void BottomScreen::drawScores(int top)
    {
        HL_MATCH_WORK();
        drawScoresBody(top);
    }

    HL_MATCH_CODE void BottomScreen::drawScoresBody(int top)
    {
        Canvas &canvas = touchCanvas.canvas();
        const NetMatch &match = netGame.match();
#if HLDS_WITH(DECAY)
        // A mission's two: who plays whom.
        const FontView &small = touchCanvas.font(kFontSmall);
        const int first = (top + 7) / 8 + 1;
        canvas.fill(0, top, 256, 192 - top, kUiBack);
        for (int p = 0; p < 2; ++p)
        {
            const int cell = first + p * 2, y = cell * 8, textY = y + (16 - small.height()) / 2;
            if (p == match.me)
                canvas.fill(24, y, 232, 16, kUiPanel);
            canvas.fill(8, y, 16, 8, 1);
            const std::uint16_t colour = decay::kSeatColour[match.seat(p)], own[3] = {colour, colour, uiColour(kUiEdge)};
            touchCanvas.tint(1, cell, 2, 1, own, 2 + p);
            const char *name = netHere(match, p) && match.names[p][0] != 0 ? match.names[p] : "...";
            char shown[24];
            std::snprintf(shown, sizeof(shown), "%.*s", textFit(small, name, 130), name);
            const Ink ink = inkFor(small, p == match.me ? kUiWhite : kUiOrange);
            drawText(canvas, small, 30, textY, shown, ink);
            if (!netGame.solo()) // (played by one, their names are who they are)
                drawText(canvas, small, 180, textY, playerRole(match.seat(p)), ink);
        }
#else
        // Who is here, the most frags first (then the fewest deaths) -- in
        // Capture the Flag, with their points (netShownFrags).
        int order[kNetPlayers], count = 0;
        for (int p = 0; p < kNetPlayers; ++p)
        {
            if (!netHere(match, p))
                continue;
            int at = count++;
            for (; at > 0; --at)
            {
                const int q = order[at - 1];
                // (Who only watches, after everyone who plays.)
                const bool late = netWatching(match, q);
                if (late != netWatching(match, p) ? !late
                                                  : netShownFrags(match, q) > netShownFrags(match, p) ||
                    (netShownFrags(match, q) == netShownFrags(match, p) && match.deaths[q] <= match.deaths[p]))
                    break;
                order[at] = q;
            }
            order[at] = p;
        }
        // Whole rows of cells (each player's colours have cells of their
        // own): two to a player while they fit, one, in the plain letters,
        // when they do not.
        const int firstCell = (top + 7) / 8 + 1;
        const bool roomy = firstCell + count * 2 <= 24;
        const int rowCells = roomy ? 2 : 1;
        const FontView &font = roomy ? touchCanvas.font(kFontSmall) : touchCanvas.plain();
        canvas.fill(0, top, 256, 192 - top, kUiBack);
        const int headY = firstCell * 8 - font.height() - 1;
        constexpr int kNameX = 28, kFragsX = 196, kDeathsX = 236;
        char text[24];
        if (match.rules.teams())
        {
            std::snprintf(text, sizeof(text), "TEAMS  %d : %d", match.teamFrags[1], match.teamFrags[2]);
#if HLDS_WITH(OPFOR)
            // (Capture the Flag: the teams' captures.)
            if (match.rules.ctf())
                std::snprintf(text, sizeof(text), "FLAGS  %d : %d", match.captures[1], match.captures[2]);
#endif
            drawText(canvas, font, kNameX, headY, text, inkFor(font, kUiOrange));
        }
        else
            drawText(canvas, font, kNameX, headY, "PLAYER", inkFor(font, kUiGrey));
        // (Capture the Flag: frags and points together, as the game's.)
        drawTextCentred(canvas, font, kFragsX, headY, match.rules.ctf() ? "SCORE" : "FRAGS", inkFor(font, kUiGrey));
        drawTextCentred(canvas, font, kDeathsX, headY, "DIED", inkFor(font, kUiGrey));
        for (int row = 0; row < count; ++row)
        {
            const int p = order[row], cell = firstCell + row * rowCells, y = cell * 8;
            if (cell + rowCells > 24)
                break;
            const int textY = y + (rowCells * 8 - font.height()) / 2;
            if (p == match.me)
                canvas.fill(24, y, 232, rowCells * 8, kUiPanel);
            // The player's own colours (TouchCanvas::tint: its 1 and 2).
            canvas.fill(8, y, 8, 8, 1);
            canvas.fill(16, y, 8, 8, 2);
            const NetProfile &profile = match.profiles[p];
            const std::uint16_t three[3] = {hueColour(profile.known ? profile.top : 30),
                                            hueColour(profile.known ? profile.bottom : 6), uiColour(kUiEdge)};
            touchCanvas.tint(1, cell, 2, 1, three, 2 + row);
            const int ink = p == match.me ? kUiWhite : kUiOrange;
            std::snprintf(text, sizeof(text), "%.*s", textFit(font, match.names[p][0] != 0 ? match.names[p] : "...", 140),
                          match.names[p][0] != 0 ? match.names[p] : "...");
            drawText(canvas, font, kNameX + 2, textY, text, inkFor(font, ink));
            if (netWatching(match, p))
            {
                drawTextCentred(canvas, font, (kFragsX + kDeathsX) / 2, textY, "WATCHING", inkFor(font, kUiGrey));
                continue;
            }
            std::snprintf(text, sizeof(text), "%d", netShownFrags(match, p));
            drawTextCentred(canvas, font, kFragsX, textY, text, inkFor(font, ink));
            std::snprintf(text, sizeof(text), "%d", match.deaths[p]);
            drawTextCentred(canvas, font, kDeathsX, textY, text, inkFor(font, ink));
        }
#endif
    }

    HL_MATCH_CODE void BottomScreen::drawFinal(int top)
    {
        Canvas &canvas = touchCanvas.canvas();
        const NetMatch &match = netGame.match();
        const NetFinal &final = match.final;
        const bool totals = match.rules.totals;
        const FontView &small = touchCanvas.font(kFontSmall);
        // Whole rows of cells, as drawScores'; the last row is the facts'.
        const int firstCell = (top + 7) / 8 + 1;
        const bool roomy = firstCell + final.count * 2 <= 21;
        const int rowCells = roomy ? 2 : 1;
        const FontView &font = roomy ? small : touchCanvas.plain();
        const int headY = firstCell * 8 - font.height() - 1;
        const int nameX = 28, fragsX = totals ? 166 : 196, deathsX = totals ? 202 : 236, allX = 238;
        char text[48];
        if (match.rules.teams())
        {
            std::snprintf(text, sizeof(text), "TEAMS  %d : %d", final.teamFrags[1], final.teamFrags[2]);
#if HLDS_WITH(OPFOR)
            if (match.rules.ctf())
                std::snprintf(text, sizeof(text), "FLAGS  %d : %d", final.teamFrags[1], final.teamFrags[2]);
#endif
            drawText(canvas, font, nameX, headY, text, inkFor(font, kUiOrange));
        }
        else
            drawText(canvas, font, nameX, headY, "PLAYER", inkFor(font, kUiGrey));
        drawTextCentred(canvas, font, fragsX, headY, match.rules.ctf() ? "SCORE" : "FRAGS", inkFor(font, kUiGrey));
        drawTextCentred(canvas, font, deathsX, headY, "DIED", inkFor(font, kUiGrey));
        if (totals)
            drawTextCentred(canvas, font, allX, headY, "ALL", inkFor(font, kUiGrey));
        const NetFinal::Row *first = final.count > 0 ? &final.rows[final.order[0]] : nullptr;
        for (int row = 0; row < final.count; ++row)
        {
            const int p = final.order[row], cell = firstCell + row * rowCells, y = cell * 8;
            const NetFinal::Row &line = final.rows[p];
            const int textY = y + (rowCells * 8 - font.height()) / 2;
            // The winner, or the winning team, stands out; who has gone is grey.
            const bool won = match.rules.teams() ? final.winnerTeam != 0 && line.team == final.winnerTeam
                                                 : line.frags == first->frags && line.deaths == first->deaths;
            if (won && !line.gone)
                canvas.fill(24, y, 232, rowCells * 8, kUiPanel);
            canvas.fill(8, y, 8, 8, 1);
            canvas.fill(16, y, 8, 8, 2);
            const std::uint16_t three[3] = {line.gone ? uiColour(kUiGrey) : hueColour(line.top),
                                            line.gone ? uiColour(kUiGrey) : hueColour(line.bottom), uiColour(kUiEdge)};
            touchCanvas.tint(1, cell, 2, 1, three, 2 + row);
            const int ink = line.gone ? kUiGrey : (won || p == match.me ? kUiWhite : kUiOrange);
            const char *name = line.name[0] != 0 ? line.name : "...";
            std::snprintf(text, sizeof(text), "%.*s", textFit(font, name, fragsX - nameX - 18), name);
            drawText(canvas, font, nameX + 2, textY, text, inkFor(font, ink));
            std::snprintf(text, sizeof(text), "%d", line.frags);
            drawTextCentred(canvas, font, fragsX, textY, text, inkFor(font, ink));
            std::snprintf(text, sizeof(text), "%d", line.deaths);
            drawTextCentred(canvas, font, deathsX, textY, text, inkFor(font, ink));
            if (totals)
            {
                std::snprintf(text, sizeof(text), "%d", match.sessionFrags[p]);
                drawTextCentred(canvas, font, allX, textY, text, inkFor(font, ink));
            }
        }
        // What comes next, and what was remarkable about it, along the bottom.
        if (match.nextName[0] != 0)
        {
            std::snprintf(text, sizeof(text), "NEXT: %s", match.nextName);
            drawTextCentred(canvas, small, 128, 192 - 2 * small.height() - 4, text, inkFor(small, kUiOrange));
        }
        char facts[64];
        netFinalFacts(final, facts, sizeof(facts));
        if (facts[0] != 0)
        {
            std::snprintf(text, sizeof(text), "%.*s", textFit(small, facts, 248), facts);
            drawTextCentred(canvas, small, 128, 192 - small.height() - 2, text, inkFor(small, kUiGrey));
        }
    }

    namespace
    {
        // The vote's big buttons, three to the screen: its picture on whole
        // cells, its name and its votes beside it.
        constexpr int kVoteTop = 3, kVoteCellsDown = 7, kVoteX = 3, kVoteW = 240;
        int voteRowY(int row) { return (kVoteTop + row * kVoteCellsDown) * 8; }
        constexpr int kLobbyX = 204, kLobbyY = 1, kLobbyW = 50, kLobbyH = 15;

        void drawLobbyButton(Canvas &canvas)
        {
#ifndef HLDS_CHILD
            if (!netGame.isHost())
                return;
            const FontView &small = touchCanvas.font(kFontSmall);
            canvas.button(kLobbyX, kLobbyY, kLobbyW, kLobbyH, false);
            drawTextCentred(canvas, small, kLobbyX + kLobbyW / 2, kLobbyY + (kLobbyH - small.height()) / 2, "LOBBY",
                            inkFor(small, kUiOrange));
#else
            (void)canvas;
#endif
        }
    } // namespace

    bool BottomScreen::lobbyButtonAt(int x, int y) const
    {
        return x >= kLobbyX && x < kLobbyX + kLobbyW && y >= kLobbyY && y < kLobbyY + kLobbyH;
    }

    int BottomScreen::voteRowMap(int row) const
    {
        if (row < 0 || row >= kNetVoteRows)
            return -1;
        switch (votePage_)
        {
        case VotePage::Confirm: return row == 1 ? voteAsked_ : -1;
        case VotePage::Result: return row == 0 ? netGame.match().vote.decided : -1;
        default: return voteSlotMap_[row];
        }
    }

    int BottomScreen::voteTop() const { return netVoteFirstShown(voteScroll_); }

    HL_MATCH_CODE void BottomScreen::voteRowAt(int map, int y)
    {
        Canvas &canvas = touchCanvas.canvas();
        const NetMatch &match = netGame.match();
        const NetVote &vote = match.vote;
        const FontView &medium = touchCanvas.font(kFontMedium), &small = touchCanvas.font(kFontSmall);
        // (Not over its picture, which stays as it is: only what is beside it.)
        canvas.fill(kVoteX + 72, y - 3, kVoteW - 72, 54, kUiBack);
        if (map < 0)
            return;
        const bool mine = vote.choice[match.me] == map;
        const bool won = vote.decided == map;
        const int edge = mine || won ? kUiOrange + 2 : kUiEdge;
        canvas.fill(kVoteX, y - 3, kVoteW, 1, edge);
        canvas.fill(kVoteX, y + 50, kVoteW, 1, edge);
        canvas.fill(kVoteX, y - 3, 1, 54, edge);
        canvas.fill(kVoteX + kVoteW - 1, y - 3, 1, 54, edge);
        drawText(canvas, medium, kVoteX + 72, y + 8, vote.names[map], inkFor(medium, mine || won ? kUiWhite : kUiOrange));
        char text[24];
        std::snprintf(text, sizeof(text), "%d vote%s%s", vote.tally[map], vote.tally[map] == 1 ? "" : "s", mine ? " - YOURS" : "");
        drawText(canvas, small, kVoteX + 72, y + 28, text, inkFor(small, mine ? kUiOrange : kUiGrey));
    }

    HL_MATCH_CODE void BottomScreen::voteRow(int row)
    {
        voteRowAt(voteRowMap(row), voteRowY(row));
    }

    /// A button's place on the list's layer: four slots, the layer's height.
    namespace
    {
        int voteSlotY(int slot) { return slot * kNetVoteRowPixels + 8; }
    }

    HL_MATCH_CODE void BottomScreen::voteSlots()
    {
        // What is in sight, each in its slot: drawn as it comes in, where it
        // cannot be seen, and nothing else touched.
        const NetVote &vote = netGame.match().vote;
        const int first = netVoteFirstShown(voteScroll_);
        voteOrder_.grow(vote.count);
        for (int m = first; m < first + kNetVoteRows; ++m)
        {
            const int slot = m % kNetVoteRows;
            const int map = m < vote.count ? voteOrder_.at(m) : -1;
            if (voteSlotMap_[slot] == map)
                continue;
            voteSlotMap_[slot] = map;
            Canvas &canvas = touchCanvas.canvas();
            const int y = voteSlotY(slot);
            canvas.fill(kVoteX, y - 8, kVoteW, kNetVoteRowPixels, kUiBack);
            touchCanvas.listPicture(1, y / 8, 8, 6, nullptr, 12 + slot);
            if (map >= 0)
                canvas.fill(8, y, 64, 48, kUiPanel);
            voteRowAt(map, y);
            netGame.voteSlotChanged(slot);
        }
    }

    HL_MATCH_CODE void BottomScreen::voteMarker()
    {
        const NetVote &vote = netGame.match().vote;
        Canvas &marker = touchCanvas.marker();
        marker.clear();
        const int last = netVoteLastScroll(vote.count);
        if (last == 0)
            return;
        const int height = marker.height * kNetVoteViewPixels / (vote.count * kNetVoteRowPixels);
        marker.fill(1, 0, 3, marker.height, kUiPanel);
        marker.fill(1, (marker.height - height) * voteScroll_ / last, 3, height, kUiOrange + 2);
    }

    HL_MATCH_CODE void BottomScreen::voteList()
    {
        votePage_ = VotePage::List;
        stopShown = false;
        touchCanvas.untintAll();
        touchCanvas.listOn();
        shown_ = Shown::Message;
        padPending_ = false;
        // (A bar the list slides under: colour 0 would let it show through.)
        Canvas &heading = touchCanvas.heading();
        heading.fill(0, 0, heading.width, heading.height, kUiPanel);
        const FontView &medium = touchCanvas.font(kFontMedium);
        // (Everyone, or one who chooses alone while the others look on.)
        const NetMatch &match = netGame.match();
        char title[32] = "VOTE: THE NEXT MAP";
        if (match.vote.chooser == match.me)
            std::snprintf(title, sizeof(title), "CHOOSE THE NEXT MAP");
        else if (match.vote.chooser >= 0)
            std::snprintf(title, sizeof(title), "%s CHOOSES", match.final.rows[match.vote.chooser].name);
        drawText(heading, medium, 6, 4, title, inkFor(medium, kUiOrange));
        drawLobbyButton(heading);
        voteClock_ = -1;
        for (int &map : voteSlotMap_)
            map = -2;
        voteSlots();
        touchCanvas.listScroll(voteScroll_ - kVoteTop * 8);
        voteMarker();
    }

    HL_MATCH_CODE void BottomScreen::showVote()
    {
        // (In an order of this console's own: no map first on every screen.
        // The same vote shown again -- after a pause -- keeps its order.)
        const NetMatch &match = netGame.match();
        voteOrder_.showFor(match.vote, match.endDraw,
                           Global::vblanks() * 2654435761u ^ static_cast<std::uint32_t>(match.me + 1) * 40503u);
        voteScroll_ = 0;
        voteSpeed_ = 0;
        voteHeld_ = false;
        voteList();
        netGame.setVoteShown(true);
    }

    HL_MATCH_CODE void BottomScreen::voteConfirm(int map)
    {
        votePage_ = VotePage::Confirm;
        voteAsked_ = map;
        touchCanvas.listOff();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        touchCanvas.untintAll();
        const FontView &medium = touchCanvas.font(kFontMedium);
        drawTextCentred(canvas, medium, 128, 28, "VOTE FOR THIS MAP?", inkFor(medium, kUiOrange));
        canvas.fill(8, voteRowY(1), 64, 48, kUiPanel);
        voteRow(1);
        canvas.button(8, 140, 116, 46, false);
        drawTextCentred(canvas, medium, 66, 140 + (46 - medium.height()) / 2, "YES", inkFor(medium, kUiOrange));
        canvas.button(132, 140, 116, 46, false);
        drawTextCentred(canvas, medium, 190, 140 + (46 - medium.height()) / 2, "NO", inkFor(medium, kUiOrange));
        netGame.voteRedrawn();
    }

    HL_MATCH_CODE void BottomScreen::showVoteResult()
    {
        votePage_ = VotePage::Result;
        touchCanvas.listOff();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        touchCanvas.untintAll();
        const NetVote &vote = netGame.match().vote;
        const FontView &medium = touchCanvas.font(kFontMedium), &small = touchCanvas.font(kFontSmall);
        drawTextCentred(canvas, medium, 128, 4, "NEXT MAP", inkFor(medium, kUiOrange));
        canvas.fill(8, voteRowY(0), 64, 48, kUiPanel);
        voteRow(0);
        int top[3];
        const int found = vote.top(top, 3);
        char text[40];
        int y = 92;
        for (int n = 0; n < found; ++n, y += 26)
        {
            std::snprintf(text, sizeof(text), "%d. %s", n + 1, vote.names[top[n]]);
            drawText(canvas, medium, 12, y, text, inkFor(medium, n == 0 ? kUiWhite : kUiOrange));
            std::snprintf(text, sizeof(text), "%d", vote.tally[top[n]]);
            drawTextCentred(canvas, medium, 232, y, text, inkFor(medium, n == 0 ? kUiWhite : kUiOrange));
        }
        if (vote.tally[vote.decided] == 0)
            drawTextCentred(canvas, small, 128, 170, "No votes: drawn at random", inkFor(small, kUiGrey));
        netGame.voteRedrawn();
    }

    HL_MATCH_CODE void BottomScreen::voteUpdate()
    {
        if (votePage_ != VotePage::List)
            return;
        for (int slot = 0; slot < kNetVoteRows; ++slot)
        {
            if (voteSlotMap_[slot] >= 0)
                voteRowAt(voteSlotMap_[slot], voteSlotY(slot));
        }
    }

    HL_MATCH_CODE void BottomScreen::voteClock(int seconds)
    {
        if (votePage_ != VotePage::List || seconds == voteClock_)
            return;
        voteClock_ = seconds;
        Canvas &canvas = touchCanvas.heading();
        const FontView &small = touchCanvas.font(kFontSmall);
        char text[8];
        std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
        canvas.fill(166, 3, 36, small.height() + 2, kUiPanel);
        drawTextCentred(canvas, small, 184, 5, text, inkFor(small, kUiGrey));
    }

    HL_MATCH_CODE void BottomScreen::voteSlideTo(int scroll)
    {
        const NetVote &vote = netGame.match().vote;
        scroll = netVoteClampScroll(scroll, vote.count);
        if (scroll == voteScroll_)
            return;
        voteScroll_ = scroll;
        voteSlots();
        touchCanvas.listScroll(voteScroll_ - kVoteTop * 8);
        voteMarker();
    }

    HL_MATCH_CODE void BottomScreen::voteTouch(bool down, int x, int y)
    {
        const NetMatch &match = netGame.match();
        const NetVote &vote = match.vote;
        if (votePage_ == VotePage::Result)
            return;
        if (down && !voteHeld_)
        {
            voteHeld_ = true;
            voteMoved_ = false;
            voteFromY_ = voteDownY_ = y;
            voteDownX_ = x;
            voteSpeed_ = 0;
            return;
        }
        if (down)
        {
            if (votePage_ != VotePage::List)
                return;
            // The list follows the stylus.
            if (!voteMoved_ && (y - voteDownY_ >= 6 || voteDownY_ - y >= 6))
                voteMoved_ = true;
            if (voteMoved_)
            {
                voteSpeed_ = voteFromY_ - y;
                voteSlideTo(voteScroll_ + voteSpeed_);
            }
            voteFromY_ = y;
            return;
        }
        if (voteHeld_)
        {
            voteHeld_ = false;
            if (voteMoved_)
                return;
            if (votePage_ == VotePage::Confirm)
            {
                if (voteDownY_ >= 140 && voteDownY_ < 186)
                {
                    const bool yes = voteDownX_ >= 8 && voteDownX_ < 124;
                    sound.ui(yes ? kUiSoundPress : kUiSoundTick);
                    if (yes)
                        netGame.vote(voteAsked_);
                    voteList();
                }
                return;
            }
            const int map = voteOrder_.at(netVoteMapAt(voteScroll_, voteDownY_ - kVoteTop * 8, vote.count));
            if (map < 0)
                return;
            // (A vote made is made; and another's choice is theirs: the list
            // is there to look at.)
            if (vote.choice[match.me] >= 0 || (vote.chooser >= 0 && vote.chooser != match.me))
            {
                sound.ui(kUiSoundDeny);
                return;
            }
            sound.ui(kUiSoundPress);
            voteConfirm(map);
            return;
        }
        // Let go: on by what it was moving at, then to rest on a button.
        if (votePage_ != VotePage::List)
            return;
        if (voteSpeed_ > 1 || voteSpeed_ < -1)
        {
            voteSlideTo(voteScroll_ + voteSpeed_);
            voteSpeed_ = voteSpeed_ * 7 / 8;
            return;
        }
        voteSpeed_ = 0;
        const int rest = netVoteRestScroll(voteScroll_, vote.count);
        const int gap = rest - voteScroll_;
        if (gap != 0)
            voteSlideTo(voteScroll_ + (gap > 0 ? (gap + 3) / 4 : (gap - 3) / 4));
    }

    HL_MATCH_CODE void BottomScreen::voteCard(int row, const std::uint8_t *file, std::size_t size)
    {
        if (row < 0 || row >= kNetVoteRows || previewWidthOf(file, size) != kPreviewSmallWidth)
            return;
        const auto *pixels = reinterpret_cast<const std::uint16_t *>(file + sizeof(PreviewHeader));
        std::uint16_t palette[16];
        previewPalette(pixels, kPreviewSmallWidth * kPreviewSmallHeight, palette);
        Canvas &canvas = touchCanvas.canvas();
        const bool list = votePage_ == VotePage::List;
        const int x = 8, y = list ? voteSlotY(row) : voteRowY(row);
        for (int py = 0; py < kPreviewSmallHeight; ++py)
        {
            for (int px = 0; px < kPreviewSmallWidth; ++px)
                canvas.fill(x + px, y + py, 1, 1, previewNearest(palette, pixels[py * kPreviewSmallWidth + px]));
        }
        if (list)
            touchCanvas.listPicture(1, y / 8, kPreviewSmallWidth / 8, kPreviewSmallHeight / 8, palette, 12 + row);
        else
            touchCanvas.tintWhole(1, y / 8, kPreviewSmallWidth / 8, kPreviewSmallHeight / 8, palette, 12 + row);
    }

    HL_MATCH_CODE void BottomScreen::showScores()
    {
        stopShown = false;
        touchCanvas.listOff();
        touchCanvas.pageOff();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        touchCanvas.untintAll();
        shown_ = Shown::Message;
        padPending_ = false;
        const FontView &title = touchCanvas.font(kFontTitle);
        char said[32];
        netFinalTitle(netGame.match(), said, sizeof(said));
        drawTextCentred(canvas, title, 128, 6, said, inkFor(title, kUiOrange));
        drawFinal(6 + title.height() + 2);
        drawLobbyButton(canvas);
        touchCanvas.pageOn();
    }

#if HLDS_WITH(DECAY)
    namespace
    {
        constexpr int kGoOnX = 68, kGoOnY = 166, kGoOnW = 120, kGoOnH = 22;
    }

    bool BottomScreen::continueAt(int x, int y)
    {
        return x >= kGoOnX && x < kGoOnX + kGoOnW && y >= kGoOnY && y < kGoOnY + kGoOnH;
    }

    HL_OVL_GATED void BottomScreen::showMission()
    {
        HL_MATCH_WORK();
        showMissionBody();
    }

    HL_MATCH_CODE void BottomScreen::showMissionBody()
    {
        const CoopResult *result = netGame.missionResult();
        if (result == nullptr)
            return;
        stopShown = false;
        touchCanvas.listOff();
        touchCanvas.pageOff();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        touchCanvas.untintAll();
        shown_ = Shown::Message;
        padPending_ = false;
        const FontView &title = touchCanvas.font(kFontTitle), &medium = touchCanvas.font(kFontMedium),
                       &small = touchCanvas.font(kFontSmall);
        const NetMatch &match = netGame.match();
        const int mission = netGame.missionNow(), news = netGame.missionNews();
        char text[40];
        drawTextCentred(canvas, title, 128, 4, "MISSION COMPLETE", inkFor(title, kUiOrange));
        drawTextCentred(canvas, small, 128, 6 + title.height(), mission >= 0 ? decay::kMissionNames[mission] : "",
                        inkFor(small, kUiGrey));
        // A column for each of the two, this console's on a panel.
        constexpr int kColumn[2] = {136, 212}, kColumnW = 74, kTop = 36, kRow = 17, kLabelX = 8;
        constexpr int kRows = kTop + 34, kGradeY = kRows + 3 * kRow + 2;
        canvas.fill(kColumn[match.seat(match.me)] - kColumnW / 2, kTop, kColumnW, kGradeY + title.height() + small.height() + 3 - kTop, kUiPanel);
        const auto label = [&](int row, const char *what) {
            drawText(canvas, small, kLabelX, kRows + row * kRow, what, inkFor(small, kUiGrey));
        };
        label(0, "Damage taken");
        label(1, "Kills");
        label(2, "Accuracy");
        drawText(canvas, medium, kLabelX, kGradeY + (title.height() - medium.height()) / 2, "GRADE", inkFor(medium, kUiWhite));
        for (int w = 0; w < 2; ++w)
        {
            const int x = kColumn[w], p = match.seat(w);
            const MissionTally &did = result->did[p];
            const MissionGrades &grades = result->grades[p];
            drawTextCentred(canvas, medium, x, kTop + 2, w == 0 ? "GINA" : "COLETTE", inkFor(medium, kUiWhite));
            std::snprintf(text, sizeof(text), "%.*s", textFit(small, match.names[p], kColumnW - 6), match.names[p]);
            if (!netGame.solo()) // (alone, the two have no names but their own)
                drawTextCentred(canvas, small, x, kTop + 4 + medium.height(), text, inkFor(small, kUiGrey));
            const auto value = [&](int row, const char *what, int grade) {
                const int y = kRows + row * kRow;
                drawText(canvas, small, x - 30, y, what, inkFor(small, kUiWhite));
                const char letter[2] = {gradeLetter(grade), 0};
                drawText(canvas, small, x + 20, y, letter, inkFor(small, kUiOrange));
            };
            std::snprintf(text, sizeof(text), "%d", did.damage);
            value(0, text, grades.damage);
            std::snprintf(text, sizeof(text), "%d", result->kills[p]);
            value(1, text, grades.kills);
            std::snprintf(text, sizeof(text), "%d%%", did.shots > 0 ? did.hits * 100 / did.shots : 0);
            value(2, text, grades.aim);
            const char whole[2] = {gradeLetter(grades.whole), 0};
            drawTextCentred(canvas, title, x, kGradeY, whole, inkFor(title, kUiOrange));
            if (news >> w & 1)
                drawTextCentred(canvas, small, x, kGradeY + title.height() + 1, "new best", inkFor(small, kUiGrey));
        }
        if (news & 4)
            drawTextCentred(canvas, small, 128, kGoOnY - small.height() - 1, "All A's: the bonus mission is open", inkFor(small, kUiWhite));
        if (netGame.isHost())
        {
            canvas.button(kGoOnX, kGoOnY, kGoOnW, kGoOnH, false);
            drawTextCentred(canvas, medium, 128, kGoOnY + (kGoOnH - medium.height()) / 2, "CONTINUE", inkFor(medium, kUiOrange));
        }
        else
        {
            drawTextCentred(canvas, small, 128, kGoOnY + 4, "Waiting for the host", inkFor(small, kUiGrey));
        }
        touchCanvas.pageOn();
    }
#endif

    void BottomScreen::showProgress(const char *title, const char *step, const char *note, int done, int total,
                                    bool stop, bool percent)
    {
        create();
        touchCanvas.pageOff();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        shown_ = Shown::Message;
        padPending_ = false;
        const FontView &big = touchCanvas.font(kFontTitle), &medium = touchCanvas.font(kFontMedium),
                       &small = touchCanvas.font(kFontSmall);
#if HLDS_WITH(OPFOR)
        // (Opposing Force's full name is wider than the screen in the big
        // letters: the medium's, then.)
        if (textWidth(big, title) > 248)
            drawTextCentred(canvas, medium, 128, 22 + (big.height() - medium.height()) / 2, title,
                            inkFor(medium, kUiOrange));
        else
#endif
            drawTextCentred(canvas, big, 128, 22, title, inkFor(big, kUiOrange));
        char cut[64];
        std::snprintf(cut, sizeof(cut), "%.*s", textFit(medium, step, 240), step);
        drawTextCentred(canvas, medium, 128, 70, cut, inkFor(medium, kUiWhite));
        if (note != nullptr && note[0] != '\0')
        {
            std::snprintf(cut, sizeof(cut), "%.*s", textFit(small, note, 240), note);
            drawTextCentred(canvas, small, 128, 70 + medium.height() + 4, cut, inkFor(small, kUiGrey));
        }
        // How far: a bar, and in words under it.
        constexpr int kBarX = 28, kBarY = 108, kBarW = 200, kBarH = 10;
        if (total > 0)
        {
            canvas.fill(kBarX, kBarY, kBarW, kBarH, kUiTrack);
            canvas.frame(kBarX - 1, kBarY - 1, kBarW + 2, kBarH + 2, kUiEdge);
            const int filled = kBarW * (done < total ? done : total) / total;
            canvas.fill(kBarX, kBarY, filled, kBarH, kUiOrange + 1);
            if (percent)
                std::snprintf(cut, sizeof(cut), "%d%%", done * 100 / total);
            else
                std::snprintf(cut, sizeof(cut), "%d of %d", done, total);
            drawTextCentred(canvas, small, 128, kBarY + kBarH + 6, cut, inkFor(small, kUiGrey));
        }
        if (stop)
        {
            canvas.button(kStopX, kStopY, kStopW, kStopH, stopHit);
            drawTextCentred(canvas, medium, kStopX + kStopW / 2, kStopY + (kStopH - medium.height()) / 2,
                            stopHit ? "STOPPING" : "STOP", inkFor(medium, stopHit ? kUiWhite : kUiOrange));
        }
        stopShown = stop;
        touchCanvas.pageOn();
    }

    bool BottomScreen::stopTouched()
    {
        const bool hit = stopHit;
        if (hit)
            stopShown = stopHit = false;
        return hit;
    }

    void BottomScreen::stopDone() { stopShown = stopHit = false; }

    void BottomScreen::onVblank()
    {
        if (!stopShown || stopHit || !(keysCurrent() & KEY_TOUCH))
            return;
        touchPosition touch;
        touchRead(&touch);
        stopHit = touch.px >= kStopX && touch.px < kStopX + kStopW && touch.py >= kStopY && touch.py < kStopY + kStopH;
    }

    void BottomScreen::showFatal(const char *line1, const char *line2, const char *line3)
    {
        stopShown = false;
        create();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        shown_ = Shown::Nothing;
        padPending_ = false;
        const FontView &title = touchCanvas.font(kFontTitle), &font = touchCanvas.font(kFontSmall);
        drawTextCentred(canvas, title, 128, 20, "Half-Life DS", inkFor(title, kUiOrange));
        int y = 64;
        for (const char *line : {line1, line2, line3})
        {
            // Each on as many rows as it takes.
            while (line != nullptr && *line != '\0' && y < 180)
            {
                const int fits = textFit(font, line, 244);
                drawText(canvas, font, 6, y, line, inkFor(font, kUiWhite), fits);
                line += fits;
                while (*line == ' ')
                    ++line;
                y += font.height();
            }
            y += 6;
        }
    }

    void BottomScreen::readout(int row, const char *text)
    {
        if (!settings.debugReadout || shown_ == Shown::Nothing || row < 0 || row > 8)
            return;
        Canvas &canvas = touchCanvas.canvas();
        canvas.fill(0, row * 8, 256, 8, kUiBack);
        drawText(canvas, touchCanvas.plain(), 0, row * 8, text, inkPlain(kUiWhite + 2), 32);
    }
} // namespace hlrt
