// The head-up display's places (shared/HlHudLayout.hpp): the game's own sums
// at 640 by 480, brought to 256 by 192, checked against the same sums done by
// hand from its cl_dll; the pictures of the kinds of hurt, stacked and timed
// as the game has them; and the kinds of hurt kept with the player without
// being any part of a save.

#include <cstdio>
#include <cstdlib>
#include <vector>

#include "HlHudLayout.hpp"
#include "HlMonsters.hpp"
#include "HlPickups.hpp"
#include "HlSaveState.hpp"
#include "TestBspBuilder.hpp"

using namespace hldata;
using namespace hldstest;

namespace
{
    void testPlaces()
    {
        // health.cpp: y = 480 - 24 - 12 = 444; the cross at x = 16; the
        // number at x = 32 + 10 = 42, y = 444 + 4; the bar at 42 + 60 + 10.
        check(hudDs(kHud640CrossX) == 6 && hudDs(kHud640RowY) == 178, "the cross is at (6, 178)");
        check(hudDs(kHud640HealthX) == 17 && hudDs(kHud640HealthX + kHud640DigitStep) == 25 &&
                  hudDs(kHud640HealthX + 2 * kHud640DigitStep) == 33 && hudDs(kHud640NumberY) == 179,
              "... health's three digits at 17, 25, 33, a row lower");
        check(hudDs(kHud640HealthBarX) == 45 && hudDs(kHud640BarWidth) == 1 && hudDs(kHud640FontHeight) == 10,
              "... and its bar at 45, one wide and a digit high");
        // battery.cpp: x = 3 * 40, y = 444 - 40 / 6; the number at 160.
        check(hudDs(kHud640SuitX) == 48 && hudDs(kHud640SuitY) == 175 && hudDs(kHud640ArmorX) == 64,
              "the suit is at (48, 175), armour's number at 64");
        // ammo.cpp: 640 - 160 - 24 = 456 for the clip; its bar at 526; what
        // is carried at 538; the icon at 598, 445. Without a clip, 536 and
        // the icon at 596; the grenades at y 448 - 30.
        check(hudDs(kHud640ClipX) == 182 && hudDs(kHud640ClipBarX) == 210 && hudDs(kHud640SpareX) == 215 &&
                  hudDs(hud640AmmoIconX(kHud640SpareX)) == 239 && hudDs(kHud640NumberY - kHud640AmmoIconUp) == 178,
              "a clip at 182, its bar at 210, the rest at 215, the icon at (239, 178)");
        check(hudDs(kHud640CountX) == 214 && hudDs(hud640AmmoIconX(kHud640CountX)) == 238 &&
                  hudDs(kHud640SecondY) == 167 && hudDs(kHud640SecondY - kHud640AmmoIconUp) == 166,
              "a count without a clip at 214 (icon 238); the second kind a row up, at 167");
        check(hud640AmmoIconX(kHud640SpareX) + kHud640AmmoSide <= kHud640Width - 16,
              "... the icon in from the right edge, as the game has it");
        // flashlight.cpp: 640 - 32 - 16 = 592, y = 32 / 2; the beam at 624.
        check(hudDs(kHud640LampX) == 237 && hudDs(kHud640LampY) == 6 && hudDs(kHud640BeamX) == 250 &&
                  hudDs(kHud640BeamX) + kHud640LampBeam.w == 256,
              "the lamp at (237, 6), its beam at 250 to the edge");
        // health.cpp's DrawPain: (256, 96), (416, 176), (256, 336), (176, 176).
        check(hudDs(kHud640PainAt[0].x) == 102 && hudDs(kHud640PainAt[0].y) == 38 &&
                  hudDs(kHud640PainAt[1].x) == 166 && hudDs(kHud640PainAt[1].y) == 70 &&
                  hudDs(kHud640PainAt[2].x) == 102 && hudDs(kHud640PainAt[2].y) == 134 &&
                  hudDs(kHud640PainAt[3].x) == 70 && hudDs(kHud640PainAt[3].y) == 70,
              "the marks of where a hurt came from, round the middle");
        // UpdateTiles: (64 / 8, 480 - 128), each older 64 up.
        check(hudDs(hud640HurtAt(0).x) == 3 && hudDs(hud640HurtAt(0).y) == 141 && hudDs(hud640HurtAt(1).y) == 115 &&
                  hudDs(hud640HurtAt(2).y) == 90,
              "the pictures of kinds of hurt at the left, stacked up from 141");
        // Capture the Flag: Black Mesa's flag at (5, 416 - 47), Opposing
        // Force's 47 above it; the captures' tens at 48, 16 down; a badge
        // 53 a step; the power-up at (5, 240 - 69).
        check(hudDs(hud640CtfAt(1, false).x) == 2 && hudDs(hud640CtfAt(1, false).y) == 148 &&
                  hudDs(hud640CtfAt(2, false).y) == 129 && hudDs(hud640CtfScoreAt(1, false).x) == 19 &&
                  hudDs(hud640CtfScoreAt(1, false).y) == 154 && hudDs(hud640CtfScoreAt(2, false).y) == 135,
              "the teams' flags at the lower left, Opposing Force's above, their captures beside them");
        check(hudDs(hud640CtfAt(1, true).y) == 145 && hudDs(hud640CtfAt(2, true).y) == 124 &&
                  hudDs(hud640CtfScoreAt(1, true).x) == 23,
              "... a badge where a map has no flags");
        check(hudDs(kHud640PowerupAt.x) == 2 && hudDs(kHud640PowerupAt.y) == 68,
              "the power-up at the left, above the middle");
        check(hudDs(kHud640CtfFlagWidth) >= hudCtfFlag(0).w && hudDs(kHud640CtfFlagHeight) >= hudCtfFlag(0).h &&
                  hudDs(kHud640CtfBadgeSide) >= hudCtfBadge(1).w && hudDs(kHud640PowerupSide) >= hudCtfPowerup(1).w,
              "... each of our pictures fits the game's place for it");
        check(hudDs(kHud640CrosshairX) == 123 && hudDs(kHud640CrosshairY) == 91 &&
                  hudDs(kHud640CrosshairX) + kHud640Crosshair.w / 2 == 128,
              "the crosshair in the middle");
        // What is drawn of a number, and of the suit and the lamp.
        check(hudFieldFirst(0) == 2 && hudFieldFirst(9) == 2 && hudFieldFirst(10) == 1 && hudFieldFirst(100) == 0,
              "a number leaves out its leading zeros, and shows 0");
        check(hudSuitEmptyRows(100) == 0 && hudSuitEmptyRows(0) == kHud640SuitFull.h && hudSuitEmptyRows(50) == 8 &&
                  hudSuitEmptyRows(200) == 0,
              "the suit fills from the bottom as far as there is armour");
        check(hudLampEmptyColumns(100) == 0 && hudLampEmptyColumns(0) == kHud640LampFull.w &&
                  hudLampEmptyColumns(50) == 6,
              "the lamp empties from its left");
        // The 640 pictures, 0.4 of their size.
        check(kHud640DigitWidth == hudDs(kHud640DigitStep) && kHud640DigitHeight == hudDs(kHud640FontHeight) &&
                  kHud640Cross.w == hudDs(kHud640CrossSide) && kHud640SuitFull.w == hudDs(kHud640SuitSide) &&
                  hud640Ammo(0).w == hudDs(kHud640AmmoSide) && hud640Hurt(0).w == hudDs(kHud640HurtSide) &&
                  kHud640Pain[0].w == hudDs(kHud640PainLong) && kHud640Pain[0].h == hudDs(kHud640PainShort) &&
                  kHud640Crosshair.w == hudDs(kHud640CrosshairSide) && kHud640LampFull.w == hudDs(kHud640LampSide),
              "the pictures are 0.4 of the game's 640 set");
    }

    void testHurts()
    {
        check(HudHurts::pulse(0) == 0 && HudHurts::pulse(785) > 250 && HudHurts::pulse(1571) < 8,
              "the pictures pulse as |sin 2t|: dark, bright at a quarter turn, dark again");
        HudHurts hurts;
        check(!hurts.any(), "none shown at first");
        hurts.add(kHurtRadiation, 0);
        hurts.add(kHurtDrown, 100);
        check(hurts.stacked[6] == 1 && hurts.stacked[3] == 0 && hurts.any(),
              "the newest kind at the bottom, the one before moved up");
        hurts.add(kHurtRadiation, 500);
        check(hurts.stacked[6] == 1 && hurts.stacked[3] == 0, "hurt again by a kind shown: it stays where it is");
        hurts.tick(2050, 10);
        check(hurts.stacked[6] == 1 && hurts.stacked[3] == 0, "... and stays two seconds past its last");
        hurts.tick(2150, 200);
        check(hurts.stacked[3] == 0, "one whose time is up waits for a dark moment");
        hurts.tick(2150, 10);
        check(hurts.stacked[3] == -1 && hurts.stacked[6] == 0, "... then goes, and the one above moves down");
        hurts.tick(2600, 10);
        check(!hurts.any(), "... until none are left");
        hurts.add(kHurtBurn | kHurtShock, 3000);
        check(hurts.stacked[4] >= 0 && hurts.stacked[7] >= 0 && hurts.stacked[4] != hurts.stacked[7],
              "two kinds at once each have a place");
    }

    void testKinds()
    {
        // The game's DMG_* (cbase.h).
        check(hurtKindsOf(1u << 18) == kHurtRadiation && hurtKindsOf(1u << 17) == kHurtPoison &&
                  hurtKindsOf(1u << 20) == kHurtAcid && hurtKindsOf(1u << 22) == kHurtFreeze &&
                  hurtKindsOf(1u << 4) == kHurtFreeze && hurtKindsOf(1u << 3) == kHurtBurn &&
                  hurtKindsOf(1u << 21) == kHurtBurn && hurtKindsOf(1u << 14) == kHurtDrown &&
                  hurtKindsOf(1u << 16) == kHurtGas && hurtKindsOf(1u << 8) == kHurtShock,
              "each of the game's kinds the display shows has its picture");
        check(hurtKindsOf(0) == 0 && hurtKindsOf(1u << 1) == 0 && hurtKindsOf(1u << 2) == 0,
              "... and the rest (a blow, a bullet) none");
        PlayerState player;
        logicHurt(player, 5, kHurtShock);
        check(player.health == 95 && player.hurtKinds.value == kHurtShock, "a hurt keeps its kind for the display");
        logicHurt(player, -5, kHurtBurn);
        check(player.hurtKinds.value == kHurtShock, "... healing is no hurt");
        // ... and no save has it: a player written with it and without is
        // the same bytes.
        PlayerState plain = player;
        plain.hurtKinds.value = 0;
        std::vector<std::uint8_t> with, without;
        appendState(with, player);
        appendState(without, plain);
        check(with == without && stateBytes(player) == stateBytes(plain), "the kinds are no part of a save");
    }

    /// What the player takes, listed as the game's pickup history lists it.
    void testPickups()
    {
        // ammohistory.cpp at 640: the lowest line at 480 - (32 + 2 * 45),
        // each next one 45 + 5 up; ammunition's number 14 before its picture.
        check(hudDs(hud640PickupAt(0)) == 143 && hudDs(hud640PickupAt(1)) == 123 && hudDs(hud640PickupAt(3)) == 83 &&
                  kHud640PickupNumberEnd == 602,
              "the lines start at 143 and go up by 20");
        check(hudDs(hud640PickupAt(0)) + 1 + kHudPickupHeight <= 160, "... over the bottom row");
        // Every weapon of each game has a cell of its own in its picture.
        for (int game = 0; game < kGameCount; ++game)
        {
            std::uint32_t used = 0;
            bool apart = true;
            for (int w = 0; w < kWeaponCount; ++w)
            {
                const int cell = hudPickupWeaponCell(game, w);
                if (cell < 0)
                    continue;
                apart = apart && cell >= (game == kGameDecay ? 4 : 2) && cell < hudPickupCells(game) && !(used >> cell & 1u);
                used |= 1u << cell;
            }
            check(apart && __builtin_popcount(used) == hudPickupCells(game) - (game == kGameDecay ? 4 : 2) &&
                      (hudPickupCells(game) + 1) / 2 * kHudPickupHeight <= hudPickupsHeight(game),
                  "each weapon's picture has a cell of its own");
        }

        const GameId was = activeGame;
        activeGame = kGameHalfLife;
        PlayerState player;
        Arsenal arsenal;
        player.arsenal = &arsenal;
        std::uint32_t got = 0;
        const auto take = [&](ItemKind item)
        {
            const bool took = hldata::detail::itemTake(player, static_cast<std::uint8_t>(item), got);
            return took ? gotPicture(static_cast<std::uint8_t>(item)) >> kGotPictureShift : 0u;
        };
        HudPickups list;
        take(ItemKind::Glock);
        list.look(player, 0);
        check(!list.any(), "what the player comes with is not listed");
        list.look(player, take(ItemKind::GlockClip));
        check(list.lines[0].kind == HudPickups::kAmmo && list.lines[0].which == 0 && list.lines[0].amount == 17,
              "a clip of the pistol's: 17, at the bottom");
        // A new shotgun: the four shells past its eight, then its line.
        list.look(player, take(ItemKind::Shotgun));
        check(list.lines[1].kind == HudPickups::kAmmo && list.lines[1].which == 3 && list.lines[1].amount == 4 &&
                  list.lines[2].kind == HudPickups::kWeapon && list.lines[2].which == kWeaponShotgun,
              "what is over a new shotgun's clip, and the shotgun over it, each its own line");
        player.health = 50;
        list.look(player, take(ItemKind::HealthKit));
        check(list.lines[3].kind == HudPickups::kItem && list.lines[3].which == kHudItemHealthKit, "a medkit, over them");
        player.inv.have |= kHaveSuit;
        list.look(player, take(ItemKind::Battery));
        check(list.lines[0].kind == HudPickups::kItem && list.lines[0].which == kHudItemBattery &&
                  list.lines[2].kind == HudPickups::kWeapon,
              "the next is at the bottom again, the others where they were");
        // Not taken: a reload, a shot, a charger.
        for (HudPickups::Line &line : list.lines)
            line = HudPickups::Line();
        player.inv.clipGlock = 17;
        player.inv.ammo9mm = 0;
        player.inv.armor = 90;
        player.health = 99;
        arsenal.hornets = 8;
        list.look(player, 0);
        check(!list.any(), "a reload, a charger and the hornets that grow back are not listed");
        player.inv.ammo9mm = 245;
        list.look(player, 0);
        list.clear();
        list.look(player, 0);
        list.look(player, take(ItemKind::GlockClip));
        check(list.lines[0].amount == 5, "only as much as there was room for");
        list.look(player, take(ItemKind::GlockClip));
        check(list.next == 1, "... and nothing with none");
        // Five seconds: whole for two, then fading.
        check(HudPickups::strength(list.lines[0]) == 256, "a new line is as bright as it goes");
        list.tick(1700);
        check(HudPickups::strength(list.lines[0]) == 256, "... for a second and a half");
        list.tick(1700);
        const int half = HudPickups::strength(list.lines[0]);
        check(half > 120 && half < 136, "... then fades: 1.6 seconds left, half as bright");
        list.tick(1599);
        check(list.any(), "... to nothing at five seconds");
        list.tick(1);
        check(!list.any(), "... when it goes");
        player.inv.ammoBuck = 0;
        list.look(player, 0);
        list.look(player, take(ItemKind::Buckshot));
        check(list.lines[0].kind == HudPickups::kAmmo && list.lines[0].amount == 12,
              "with none left the next is at the bottom");
        // Dead, and set on their feet with other things.
        list.clear();
        list.look(player, 0);
        player.health = 0;
        list.look(player, 0);
        player.health = 100;
        player.inv.ammo9mm = 250;
        player.inv.ammo357 = 36;
        list.look(player, 0);
        check(!list.any(), "what a player is set on their feet with is not listed");
        activeGame = kGameBlueShift;
        check(gotPicture(static_cast<std::uint8_t>(ItemKind::Battery)) == 0 &&
                  gotPicture(static_cast<std::uint8_t>(ItemKind::ArmorVest)) != 0,
              "Blue Shift lists a vest, and has no picture for a battery");
        activeGame = was;
    }

    /// How the player stands, as Decay's display shows it.
    void testStance()
    {
        // mode.cpp: x = 640 - 32 * 1.5, y = 64: under the lamp, over the lines.
        check(hudDs(kHud640StanceX) == 237 && hudDs(kHud640StanceY) == 26 &&
                  hudDs(kHud640LampY) + kHud640LampFull.h <= kHudStanceTop && kHudStanceLeft + kHudStanceSide <= 256 &&
                  kHudStanceTop + kHudStanceSide <= hudDs(hud640PickupAt(HudPickups::kLines - 1)),
              "the stance is between the lamp and the highest line");
        PlayerState player;
        HudStance stance;
        player.onGround = true;
        stance.look(player);
        check(stance.mode == HudStance::kStand, "still: standing");
        player.velocity[0] = fxFromInt(200);
        stance.look(player);
        check(stance.mode == HudStance::kStand, "walking: standing");
        player.velocity[1] = fxFromInt(200);
        stance.look(player);
        check(stance.mode == HudStance::kRun, "over 220 along the ground: running");
        player.ducked = true;
        stance.look(player);
        check(stance.mode == HudStance::kCrouch, "crouched, whatever the speed");
        player.ducked = false;
        stance.look(player);
        player.onGround = false;
        player.velocity[2] = -fxFromInt(20);
        stance.look(player);
        check(stance.mode == HudStance::kRun, "off a ledge with no jump: as before");
        player.jumpHeld = true;
        stance.look(player);
        check(stance.mode == HudStance::kRun, "... and a jump asked for in the air is none");
        player.onGround = true;
        stance.look(player);
        player.onGround = false;
        player.velocity[2] = fxFromInt(260);
        stance.look(player);
        check(stance.mode == HudStance::kJump, "a jump");
        player.jumpHeld = false;
        player.ducked = true;
        player.velocity[2] = -fxFromInt(100);
        stance.look(player);
        check(stance.mode == HudStance::kJump, "... until the ground, crouched in it or not");
        player.onGround = true;
        stance.look(player);
        check(stance.mode == HudStance::kCrouch, "... where it is over");
    }
} // namespace

int main()
{
    testPickups();
    testStance();
    testPlaces();
    testHurts();
    testKinds();
    if (g_failures == 0)
        std::printf("test_hud: ok\n");
    return g_failures == 0 ? 0 : 1;
}
