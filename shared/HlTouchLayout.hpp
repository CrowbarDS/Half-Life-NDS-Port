#pragma once

// Where things are on the touch screen while the game is played: one table,
// used by the code that tests a touch (Input) and by the code that draws
// (BottomScreen), so the two cannot disagree.
//
//    0 +--------------------------------+
//      |[ MENU ] [     USE     ] [RELOAD]|   the bar
//   24 |+------------------------+ +---+|
//      ||                        | | ^ ||   JUMP
//      ||        the aim pad     | +---+|
//      ||                        | | * ||   the lamp, and what is in it
//      ||                        | +---+|
//      ||                        | | v ||   DUCK
//  156 |+------------------------+ +---+|
//  158 |[crow][9mm ][shot][gren][mp5 ][357]|   a slot for each weapon
//  192 +--------------------------------+
//
// The bar has WALK too, beside a narrower USE; or, if the player has asked for
// the jump button to walk (two taps on the aim pad then jump), WALK is where JUMP was
// and the bar is as drawn. In a match between consoles the bar has SPRAY too,
// and everything on it is narrower. Once the player has the long jump module,
// the top of the column has LONG JUMP under JUMP (or WALK). Who plays with
// Lock-On may have its LOCK in the column too, over the lamp: the rest of it
// is lower then.
//
// That is for a stylus in the right hand. Mirrored, for the left, the column
// and the bar's ends change sides; the weapons stay in their order.
//
// (What the suit says -- health, its charge -- is on the top screen, and
// not said again here.)
//
// Whatever is not a control is the aim pad: a touch anywhere else turns the
// view, as one inside the frame does.
//
// std-only and inline: the host tests run it.

#include <cstdint>
#include <initializer_list>

#include "HlGame.hpp"
#include "HlGameBuild.hpp"

/// Whether this program's player may watch a match (HlNetWatch.hpp): not a
/// console sent the game's.
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
#define HLDS_WATCHES 1
#else
#define HLDS_WATCHES 0
#endif

namespace hldata
{
    struct TouchRect
    {
        std::int16_t x, y, w, h;
        constexpr bool has(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    };

    inline constexpr int kTouchSlots = 5; ///< slot n is the game's slot n + 1: a kind of weapon (weaponsOfCategory)
    /// ... Opposing Force's seven (GameInfo::weaponSlots).
    inline constexpr int kTouchSlotsMost = 7;

    // What a touch is on.
    inline constexpr int kTouchAim = 0;
    inline constexpr int kTouchMenu = 1;
    inline constexpr int kTouchUse = 2;
    inline constexpr int kTouchJump = 3;
    inline constexpr int kTouchDuck = 4;
    inline constexpr int kTouchReload = 5;
    inline constexpr int kTouchLamp = 6;
    inline constexpr int kTouchSlot = 7; ///< ... and the four after it
    inline constexpr int kTouchSpray = kTouchSlot + kTouchSlots; ///< (in a match)
    inline constexpr int kTouchWalk = kTouchSpray + 1;
    inline constexpr int kTouchLongJump = kTouchWalk + 1;
    /// Opposing Force's slots 6 and 7: after all the rest, so that the ones
    /// before keep their numbers.
    inline constexpr int kTouchSlot6 = kTouchLongJump + 1;
    inline constexpr int kTouchSlot7 = kTouchSlot6 + 1;
    inline constexpr int kTouchLock = kTouchSlot7 + 1; ///< (LOCK, in the column)
    /// The touch on slot n (0..6), and the slot a touch is on (-1: none).
    inline constexpr int touchSlotId(int n) { return n < kTouchSlots ? kTouchSlot + n : kTouchSlot6 + (n - kTouchSlots); }
    inline constexpr int touchSlotOf(int id)
    {
        return id >= kTouchSlot && id < kTouchSlot + kTouchSlots ? id - kTouchSlot
               : id >= kTouchSlot6 && id <= kTouchSlot7          ? kTouchSlots + (id - kTouchSlot6)
                                                                 : -1;
    }

    struct TouchLayout
    {
        TouchRect menu, use, reload, pad, jump, lamp, duck;
        TouchRect spray; ///< none (no width) but in a match
        TouchRect walk;
        TouchRect longJump; ///< none (no width) without the module
#ifndef HLDS_CHILD
        TouchRect lock; ///< none (no width) but with Lock-On, its LOCK in the column
#endif
        TouchRect slot[kTouchSlotsMost];
        int slots;          ///< how many of them there are: the game's
    };

    inline constexpr int kTouchWidth = 256;
    inline constexpr int kTouchBarHeight = 22;
    inline constexpr int kTouchSlotTop = 158;
    /// The aim pad's top and height: the same in every layout.
    inline constexpr int kTouchPadTop = 24;
    inline constexpr int kTouchPadHeight = 132;

    /// (`slots`: the game's slots of weapons, 5 or 7.) Not inlined: with the
    /// game fixed in a console's program (HlGame.hpp), its slots are known,
    /// and copied into each of its eight callers it costs 2.6 KB.
    [[gnu::noinline]] inline constexpr TouchLayout touchLayout(bool mirrored, bool match = false, bool jumpWalks = false,
                                              bool longJump = false, [[maybe_unused]] bool lock = false,
                                              int slots = activeGameInfo().weaponSlots)
    {
        TouchLayout at{};
        at.menu = {0, 0, 64, kTouchBarHeight};
        at.use = {68, 0, 120, kTouchBarHeight};
        at.spray = {0, 0, 0, 0};
        if (match)
        {
            at.use = {68, 0, 62, kTouchBarHeight};
            at.spray = {134, 0, 54, kTouchBarHeight};
            if (!jumpWalks)
            {
                at.menu = {0, 0, 44, kTouchBarHeight};
                at.walk = {46, 0, 44, kTouchBarHeight};
                // (SWITCH is the widest word there: 47 in the PlayStation 2's letters.)
                at.use = {92, 0, 42, kTouchBarHeight};
                at.spray = {136, 0, 54, kTouchBarHeight};
            }
        }
        else if (!jumpWalks)
        {
            at.use = {68, 0, 62, kTouchBarHeight};
            at.walk = {134, 0, 54, kTouchBarHeight};
        }
        at.reload = {192, 0, 64, kTouchBarHeight};
        at.pad = {0, kTouchPadTop, 208, kTouchPadHeight};
        at.jump = {212, 24, 44, 48};
        at.lamp = {212, 74, 44, 32};
        at.duck = {212, 108, 44, 48};
        if (longJump)
        {
            at.jump = {212, 24, 44, 23};
            at.longJump = {212, 49, 44, 23};
        }
#ifndef HLDS_CHILD
        if (lock)
        {
            at.jump = {212, 24, 44, 34};
            at.lock = {212, 60, 44, 24};
            at.lamp = {212, 86, 44, 32};
            at.duck = {212, 120, 44, 36};
            if (longJump)
            {
                at.jump = {212, 24, 44, 22};
                at.longJump = {212, 48, 44, 22};
                at.lock = {212, 72, 44, 22};
                at.lamp = {212, 96, 44, 32};
                at.duck = {212, 130, 44, 26};
            }
        }
#endif
        if (jumpWalks)
        {
            at.walk = at.jump;
            at.jump = {0, 0, 0, 0};
        }
        if (mirrored)
        {
            // (Not unrolled: ten of it, for nothing, 400 bytes.)
#pragma GCC unroll 1
            for (TouchRect *r : {&at.menu, &at.use, &at.reload, &at.pad, &at.jump, &at.lamp, &at.duck, &at.spray, &at.walk, &at.longJump})
                r->x = static_cast<std::int16_t>(kTouchWidth - r->x - r->w);
#ifndef HLDS_CHILD
            if (lock)
                at.lock.x = at.lamp.x;
#endif
        }
        // (Seven are narrower: 36 each, from the same edge.)
        at.slots = slots > kTouchSlots ? kTouchSlotsMost : kTouchSlots;
        const int wide = at.slots == kTouchSlotsMost ? 36 : 50;
        for (int n = 0; n < at.slots; ++n)
            at.slot[n] = {static_cast<std::int16_t>(3 + wide * n), kTouchSlotTop, static_cast<std::int16_t>(wide), 34};
        return at;
    }

    /// What the point (x, y) is on: a kTouch*.
    inline constexpr int touchHit(const TouchLayout &at, int x, int y)
    {
        if (at.menu.has(x, y))
            return kTouchMenu;
        if (at.use.has(x, y))
            return kTouchUse;
        if (at.spray.has(x, y))
            return kTouchSpray;
        if (at.reload.has(x, y))
            return kTouchReload;
        if (at.walk.has(x, y))
            return kTouchWalk;
        if (at.longJump.has(x, y))
            return kTouchLongJump;
        if (at.jump.has(x, y))
            return kTouchJump;
        if (at.lamp.has(x, y))
            return kTouchLamp;
        if (at.duck.has(x, y))
            return kTouchDuck;
#ifndef HLDS_CHILD
        if (at.lock.has(x, y))
            return kTouchLock;
#endif
        for (int n = 0; n < at.slots; ++n)
        {
            if (at.slot[n].has(x, y))
                return touchSlotId(n);
        }
        return kTouchAim;
    }

#if HLDS_WATCHES
    // Watching a match, the screen has other controls (watchLayout):
    //
    //    0 +--------------------------------+
    //      |[ MENU ]     WATCHING    [ PLAY ]|   (TALK between, where one may)
    //   24 |+----------------------+ +------+|
    //      ||                      | |BEHIND||
    //      ||     the aim pad      | | EYES ||
    //      ||                      | | FLY  ||
    //      ||                      | |UP|DWN||   (flying only)
    //  156 |+----------------------+ +------+|
    //  158 |[ Anna ][ Bob  ][ Carl ][ Dave  ]|   who there is to follow
    //  192 +--------------------------------+
    //
    // Past four to follow, the names are in two rows of four, and what is
    // over them is ten pixels shorter. Mirrored, all but the names change
    // sides.

    /// The most there is to follow: everyone else.
    inline constexpr int kWatchNamesMost = 7;
    /// ... and how many a row holds.
    inline constexpr int kWatchNamesRow = 4;
    // What a touch is on there (kTouchAim, kTouchMenu and kTouchSpray -- TALK
    // -- are as they are for a player).
    inline constexpr int kTouchPlay = kTouchLock + 1;
    inline constexpr int kTouchView = kTouchPlay + 1; ///< ... and the two after it: NetWatchMode's order
    inline constexpr int kTouchFlyUp = kTouchView + 3;
    inline constexpr int kTouchFlyDown = kTouchFlyUp + 1;
    inline constexpr int kTouchName = kTouchFlyDown + 1; ///< ... and the six after it

    struct WatchLayout
    {
        TouchRect menu, title, play, pad;
        TouchRect talk;    ///< in the title's place; none (no width) where nobody may talk
        TouchRect view[3]; ///< BEHIND, EYES, FLY
        TouchRect up, down; ///< none (no width) but flying
        TouchRect name[kWatchNamesMost];
        int names; ///< how many of them there are
    };

    inline constexpr WatchLayout watchLayout(bool mirrored, int names, bool flying, bool talk)
    {
        WatchLayout at{};
        at.names = names < 0 ? 0 : names > kWatchNamesMost ? kWatchNamesMost : names;
        const bool two = at.names > kWatchNamesRow;
        const int foot = two ? 146 : kTouchPadTop + kTouchPadHeight;
        at.menu = {0, 0, 64, kTouchBarHeight};
        at.title = {68, 0, 120, kTouchBarHeight};
        at.play = {192, 0, 64, kTouchBarHeight};
        if (talk)
            at.talk = at.title;
        at.pad = {0, kTouchPadTop, 180, static_cast<std::int16_t>(foot - kTouchPadTop)};
        const int step = two ? 31 : 34;
        for (int n = 0; n < 3; ++n)
            at.view[n] = {184, static_cast<std::int16_t>(kTouchPadTop + n * step), 72, static_cast<std::int16_t>(step - 2)};
        if (flying)
        {
            const int top = kTouchPadTop + 3 * step;
            at.up = {184, static_cast<std::int16_t>(top), 35, static_cast<std::int16_t>(foot - top)};
            at.down = {221, static_cast<std::int16_t>(top), 35, static_cast<std::int16_t>(foot - top)};
        }
        if (mirrored)
        {
            for (TouchRect *r : {&at.menu, &at.title, &at.play, &at.talk, &at.pad, &at.view[0], &at.view[1], &at.view[2]})
                r->x = static_cast<std::int16_t>(kTouchWidth - r->x - r->w);
            // (UP stays on the left of DOWN.)
            at.up.x = 0;
            at.down.x = 37;
        }
        for (int n = 0; n < at.names; ++n)
            at.name[n] = {static_cast<std::int16_t>(n % kWatchNamesRow * 64),
                          static_cast<std::int16_t>(two ? 148 + n / kWatchNamesRow * 22 : kTouchSlotTop), 64,
                          static_cast<std::int16_t>(two ? 22 : 34)};
        return at;
    }

    /// What the point (x, y) is on, watching: a kTouch*.
    inline constexpr int watchHit(const WatchLayout &at, int x, int y)
    {
        if (at.menu.has(x, y))
            return kTouchMenu;
        if (at.play.has(x, y))
            return kTouchPlay;
        if (at.talk.has(x, y))
            return kTouchSpray;
        for (int n = 0; n < 3; ++n)
        {
            if (at.view[n].has(x, y))
                return kTouchView + n;
        }
        if (at.up.has(x, y))
            return kTouchFlyUp;
        if (at.down.has(x, y))
            return kTouchFlyDown;
        for (int n = 0; n < at.names; ++n)
        {
            if (at.name[n].has(x, y))
                return kTouchName + n;
        }
        return kTouchAim;
    }
#endif
} // namespace hldata
