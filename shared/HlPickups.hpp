#pragma once

// What the player has just taken, as the head-up display lists it: the
// game's pickup history (its cl_dll's HistoryResource) -- a line for each
// kind of ammunition with how much of it, each new weapon, each item, up the
// right of the screen over the ammunition -- and, in Decay, the picture of
// how the player stands. The rules of both, for the display (HudDraw) and
// the host's tests; what the pictures are is HlUi.hpp's (kHudPickupsFile).
// None of it changes the game: it reads the player and nothing more.

#include <cstdint>

#include "HlHudLayout.hpp"
#include "HlPlayerMove.hpp"

namespace hldata
{
    // Where the lines go, at 640 by 480: the tallest weapon's picture (45)
    // is the gap; the lowest line is 32 and two gaps up from the bottom, each
    // next one a gap and 5 higher.
    inline constexpr int kHud640WeaponWidth = 170, kHud640WeaponHeight = 45;
    inline constexpr int kHud640ItemSide = 44, kHud640ItemIn = 10;
    inline constexpr int kHud640PickupGap = kHud640WeaponHeight + 5;
    inline constexpr int kHud640PickupY = kHud640Height - 32 - 2 * kHud640WeaponHeight;
    constexpr int hud640PickupAt(int line)
    {
        return kHud640PickupY - kHud640PickupGap * line;
    }
    /// The end of the number before a kind of ammunition's picture.
    inline constexpr int kHud640PickupNumberEnd = kHud640Width - kHud640AmmoSide - 14;

    /// The kinds of ammunition a player carries besides what is in a gun:
    /// how many there are, how much there is of each, and the picture of it
    /// in the 640 set. (Not the hornets, nor a shock roach's charge: they
    /// grow back, and the game says nothing of them.)
    inline constexpr int kHudCarriedOwn = HLDS_WITH(HUNGER) ? 4 : (HLDS_WITH(OPFOR) ? 4 : 0);
    inline constexpr int kHudCarriedKinds = 11 + kHudCarriedOwn;
    inline void hudCarried(const PlayerState &player, std::int16_t (&out)[kHudCarriedKinds])
    {
        const Inventory &inv = player.inv;
        static const Arsenal kNone;
        const Arsenal &ars = player.arsenal != nullptr ? *player.arsenal : kNone;
        const std::int16_t all[11] = {inv.ammo9mm, inv.ammo357,  inv.ammoAr,   inv.ammoBuck,  ars.bolts, ars.rockets,
                                      ars.uranium, inv.grenades, ars.satchels, ars.tripmines, ars.snarks};
        for (int k = 0; k < 11; ++k)
            out[k] = all[k];
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        const bool hunger = activeGame == kGameHunger, opfor = activeGame == kGameOpFor;
        // (Their places in Arsenal::of are each game's own.)
        constexpr std::uint8_t kOf[2][4] = {{kOf556, kOf762, kOfSpores, kOfPenguins},
#if HLDS_WITH(HUNGER)
                                            {kThAp9, kThTaurus, kThRifle, kThMedkit}};
#else
                                            {}};
#endif
        for (int k = 0; k < 4; ++k)
            out[11 + k] = opfor || hunger ? ars.of[kOf[hunger ? 1 : 0][k]] : static_cast<std::int16_t>(0);
#endif
    }
    inline UiRect hudCarriedPicture(int kind)
    {
        constexpr std::uint8_t kPicture[11] = {
            kHudAmmo640_9mm,     kHudAmmo640_357,     kHudAmmo640ArGrenade, kHudAmmo640Buckshot,
            kHudAmmo640Bolt,     kHudAmmo640Rocket,   kHudAmmo640Uranium,   kHudAmmo640Grenade,
            kHudAmmo640Satchel,  kHudAmmo640Tripmine, kHudAmmo640Snark};
#if HLDS_WITH(HUNGER)
        if (kind >= 11 && activeGame == kGameHunger)
            return hud640Ammo(kind < 13 ? kHudAmmo640_9mm : (kind == 13 ? kHudAmmo640_357 : kHudAmmo640Hornet));
#endif
#if HLDS_WITH(OPFOR)
        if (kind >= 11)
            return kind < 13    ? hud640Ammo(kHudAmmo640_357)
                   : kind == 13 ? hud640AmmoMore(kHudAmmoMoreSpore)
                                : hud640Ammo(kHudAmmo640Snark);
#endif
        return hud640Ammo(kPicture[kind < 11 ? kind : 0]);
    }

    /// The cell of kHudPickupsFile weapon `which` is in, in `game`; -1: it
    /// has none there.
    constexpr int hudPickupWeaponCell(int game, int which)
    {
        const int first = 2 + (game == kGameDecay ? kHudStances / 2 : 0);
        if (which <= kWeaponNone)
            return -1;
        if (which < kWeaponFirstOpFor)
            return first + which - 1;
        if (game == kGameOpFor && which < kWeaponFirstHunger)
            return first + which - 1;
        if (game == kGameHunger && which >= kWeaponFirstHunger && which < kWeaponFirstHunger + 7)
            return first + kWeaponFirstOpFor - 1 + which - kWeaponFirstHunger;
        if (game == kGameDecay && which == kWeaponDisplacer)
            return first + kWeaponFirstOpFor - 1;
        return -1;
    }

    /// The lines: each new one goes over the last, and at the bottom again
    /// once the next would be too high, or once none is left; a line that
    /// has gone does not move the others. Each stays five seconds, the last
    /// three of them fading.
    struct HudPickups
    {
        /// (The game has as many as fit under the top at 640 by 480; the
        /// console's sprites have room for these.)
        static constexpr int kLines = 4;
        static constexpr int kLastsMs = 5000;
        enum Kind : std::uint8_t
        {
            kNone,
            kAmmo,   ///< `which`: hudCarried's
            kWeapon, ///< ... kWeapon*
            kItem,   ///< ... kHudItem*
        };
        struct Line
        {
            std::uint8_t kind = kNone, which = 0;
            std::int16_t amount = 0;
            std::int16_t leftMs = 0;
            bool operator==(const Line &o) const
            {
                return kind == o.kind && which == o.which && amount == o.amount;
            }
        };
        Line lines[kLines];
        std::uint8_t next = 0;
        /// What the player had when last looked at: what is new since is
        /// what they have taken. Not `known`: the next look only takes note
        /// (a map just come to, a save read, a player set on their feet).
        bool known = false;
        std::int16_t had[kHudCarriedKinds] = {};
        std::uint32_t weapons = 0;

        void add(Kind kind, int which, int amount)
        {
            if (!any())
                next = 0;
            lines[next] = Line{kind, static_cast<std::uint8_t>(which), static_cast<std::int16_t>(amount), kLastsMs};
            next = static_cast<std::uint8_t>(next + 1 < kLines ? next + 1 : 0);
        }
        bool any() const
        {
            for (const Line &line : lines)
            {
                if (line.kind != kNone)
                    return true;
            }
            return false;
        }
        void tick(int ms)
        {
            for (Line &line : lines)
            {
                if (line.kind == kNone)
                    continue;
                line.leftMs = static_cast<std::int16_t>(line.leftMs > ms ? line.leftMs - ms : 0);
                if (line.leftMs == 0)
                    line.kind = kNone;
            }
        }
        /// How bright a line is (0..256): 80 of 255 for each second left.
        static int strength(const Line &line)
        {
            const int s = line.leftMs * 82 >> 10; // (80 / 1000 * 256 / 255)
            return s > 256 ? 256 : s;
        }
        /// The player as they are now, and what of ActorWorld::got they
        /// took (`items`: kHudItem* bits).
        void look(const PlayerState &player, unsigned items)
        {
            std::int16_t now[kHudCarriedKinds];
            hudCarried(player, now);
            const std::uint32_t bits = weaponBits(player);
            if (player.health <= 0)
                known = false;
            else if (known)
            {
                // (What came with a new gun past its clip, then the gun's own
                // line over it: the order the game has them in.)
                for (int k = 0; k < kHudCarriedKinds; ++k)
                {
                    if (now[k] > had[k])
                        add(kAmmo, k, now[k] - had[k]);
                }
                for (std::uint32_t fresh = bits & ~weapons; fresh != 0; fresh &= fresh - 1)
                    add(kWeapon, __builtin_ctz(fresh), 0);
                for (int k = 0; k < kHudItems; ++k)
                {
                    if (items & (1u << k))
                        add(kItem, k, 0);
                }
            }
            if (player.health > 0)
                known = true;
            weapons = bits;
            for (int k = 0; k < kHudCarriedKinds; ++k)
                had[k] = now[k];
        }
        /// None of them, and what the player has not known.
        void clear() { *this = HudPickups(); }
    };

#if HLDS_WITH(DECAY)
    // The stance: under the lamp, one and a half of its widths in.
    inline constexpr int kHud640StanceSide = 32;
    inline constexpr int kHud640StanceX = kHud640Width - kHud640StanceSide - kHud640StanceSide / 2;
    inline constexpr int kHud640StanceY = 64;
    /// Its corner on the console's screen: our picture, a little larger than
    /// the game's place for it (HlUi.hpp), in the middle of that.
    inline constexpr int kHudStanceLeft = hudDs(kHud640StanceX) - (kHudStanceSide - hudDs(kHud640StanceSide)) / 2;
    inline constexpr int kHudStanceTop = hudDs(kHud640StanceY) - (kHudStanceSide - hudDs(kHud640StanceSide)) / 2;

    /// How the player stands (Decay's display): 0 standing or walking, 1
    /// running, 2 crouched, 3 in a jump of their own, which stays until they
    /// are on the ground. A fall that was no jump keeps the last while they
    /// move along; so does deep water.
    struct HudStance
    {
        static constexpr int kStand = 0, kRun = 1, kCrouch = 2, kJump = 3;
        static constexpr fx kRunSpeed = fxFromInt(220);
        std::uint8_t mode = kStand;
        bool wasOnGround = false, jumping = false;

        void look(const PlayerState &player)
        {
            const bool left = wasOnGround && !player.onGround;
            wasOnGround = player.onGround;
            if (player.onGround || player.health <= 0)
                jumping = false;
            else if (left && player.jumpHeld && player.velocity[2] > 0)
                jumping = true;
            if (jumping)
            {
                mode = kJump;
                return;
            }
            const std::int64_t x = player.velocity[0], y = player.velocity[1];
            const bool still = x == 0 && y == 0;
            if (player.health <= 0 || player.waterLevel > 1 || (!player.onGround && !still))
                return;
            const std::int64_t run = kRunSpeed;
            mode = static_cast<std::uint8_t>(player.ducked ? kCrouch : (x * x + y * y > run * run ? kRun : kStand));
        }
    };
#endif
} // namespace hldata
