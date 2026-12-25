// The shared code as each game's console program compiles it (HLDS_GAME:
// shared/HlGameBuild.hpp): this file is built once a game -- and once for all
// of them, as the converter is -- with no converter linked in, so that no
// function is had two ways in one program.
//
// Each build checks what its game has and has not, and writes a made-up save
// and settings file, byte for byte, to the file it is given: CTest then holds
// each game's against the one of all games (CMakeLists.txt), since a save
// and the settings are the same files whichever game's program reads them.
//
//   test_gameflags_<game> <out file>

#include "HlGameBuild.hpp"

#include "HlCommands.hpp"
#include "HlLogic.hpp"
#include "HlMonsters.hpp"
#include "HlNetGame.hpp"
#include "HlRelation.hpp"
#include "HlSave.hpp"
#include "HlSettings.hpp"
#include "HlSound.hpp"
#include "HlView.hpp"
#include "HlWeaponBundle.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

using namespace hldata;

namespace
{
    int failures = 0;

    void check(bool ok, const char *what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok)
            ++failures;
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        std::fprintf(stderr, "usage: test_gameflags_<game> <out file>\n");
        return 2;
    }
#ifdef HLDS_GAME
    check(HLDS_WITH(HALFLIFE) + HLDS_WITH(SHIFT) + HLDS_WITH(OPFOR) + HLDS_WITH(HUNGER) + HLDS_WITH(DECAY) == 1,
          "a console's program is one game's");
    check(HLDS_WITH(NET) == (HLDS_WITH(HALFLIFE) || HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)) &&
              HLDS_WITH(ACHIEVEMENTS) == !(HLDS_WITH(HUNGER) || HLDS_WITH(DECAY)),
          "matches are Half-Life's, Opposing Force's and Decay's, achievements every game's but They Hunger's and Decay's");
#else
    check(HLDS_WITH(HALFLIFE) && HLDS_WITH(SHIFT) && HLDS_WITH(OPFOR) && HLDS_WITH(HUNGER) && HLDS_WITH(DECAY) &&
              HLDS_WITH(NET) && HLDS_WITH(ACHIEVEMENTS),
          "the converter's build has every game");
#endif
    constexpr bool opfor = HLDS_WITH(OPFOR);
    constexpr bool hunger = HLDS_WITH(HUNGER);
    constexpr bool decay = HLDS_WITH(DECAY);
    check(kWeaponRows == (opfor || hunger ? kWeaponCount : decay ? kWeaponDisplacer + 1 : kWeaponFirstOpFor) &&
              kWeaponCount == (hunger ? kWeaponFirstHunger + 7 : kWeaponFirstHunger),
          "weapon rows: Opposing Force's and They Hunger's only in their own, Decay's to its displacer");
    check(isOpForIn(static_cast<std::uint8_t>(ActorKind::Otis), kOpForPeople) == opfor &&
              isOpForIn(static_cast<std::uint8_t>(ActorKind::ShockTrooper), kOpForRaceX) == opfor &&
              !isOpForIn(static_cast<std::uint8_t>(ActorKind::Guard), kOpForPeople),
          "Opposing Force's kinds are told apart in its own program alone");
    check(commonSoundPath(CommonSound::Ricochet1)[0] != '\0' &&
              (commonSoundPath(CommonSound::SniperFire)[0] != '\0') == opfor,
          "common sounds: Half-Life's always named, Opposing Force's in its own program");
    // The kinds each game's program leaves out are those of the families it
    // has not: a map with one is refused as another game's (main.cpp's
    // takeFamilies) before any of it is met. And a game's own family, which
    // the converter gives each of its maps, is one its program has.
    for (int g = 0; g < kGameCount; ++g)
    {
#ifdef HLDS_GAME
        if (g != HLDS_GAME)
            continue;
#endif
        const std::uint8_t has = kGameFamilies[g];
        const GameFamily own = kGameOwnFamily[g];
        check(own == kFamilyCore || (has & familyBit(own)) != 0, "a game's own family is in its program");
        bool kindsMatch = true;
        for (int k = 0; k < static_cast<int>(ActorKind::Count); ++k)
        {
            const GameFamily f = familyOfKind(static_cast<std::uint8_t>(k));
            const bool refused = f != kFamilyCore && (has & familyBit(f)) == 0;
            // (What this program has of a kind: Opposing Force's, and They
            // Hunger's and Decay's one each after them, are the only ones a
            // program leaves out -- the last two's from its enum's end, so
            // the maps with them are refused as bad.)
#if HLDS_WITH(HUNGER)
            const bool hungerKind = k == static_cast<int>(ActorKind::ZombieBull);
#else
            const bool hungerKind = false;
#endif
#if HLDS_WITH(DECAY)
            const bool decayKind = k == static_cast<int>(ActorKind::FocusEmitter);
#else
            const bool decayKind = false;
#endif
            const bool lastKind = hungerKind || decayKind;
            const bool built = k < kFirstOpForKind || lastKind || opfor;
#ifdef HLDS_GAME
            kindsMatch = kindsMatch && built != refused;
#else
            // (Every kind is built here: those another game's maps have are
            // refused by this game's program alone.)
            kindsMatch = kindsMatch && (built && (refused == (k >= kFirstOpForKind && !lastKind && g != kGameOpFor)));
#endif
        }
        check(kindsMatch, "a kind is refused exactly where its game's program leaves it out");
    }
    check((kGameFamilies[kGameBlueShift] & familyBit(kFamilyNet)) == 0 &&
              (kGameFamilies[kGameOpFor] & familyBit(kFamilyNet)) != 0 &&
              (kGameFamilies[kGameHunger] & familyBit(kFamilyNet)) == 0 &&
              (kGameFamilies[kGameDecay] & familyBit(kFamilyNet)) != 0,
          "Blue Shift and They Hunger have no match's rules, Opposing Force and Decay have them");

    // Half-Life's people and monsters: the same sides in every program.
    check(classRelationship(kindClass(static_cast<std::uint8_t>(ActorKind::Grunt)),
                            kindClass(static_cast<std::uint8_t>(ActorKind::Guard))) == kRelHate &&
              classRelationship(kindClass(static_cast<std::uint8_t>(ActorKind::Guard)),
                                kindClass(static_cast<std::uint8_t>(ActorKind::Scientist))) == kRelAlly,
          "Half-Life's sides the same in every program");

    // A save with something in every part (Opposing Force's arsenal too,
    // which every program carries), and settings: read back, and written out.
    SaveData save;
    save.map = "c1a0";
    save.origin[0] = 123;
    save.health = 77;
    save.weapons = 5;
    save.ammo357 = 12;
    save.arsenal.bolts = 3;
    save.arsenal.haveOf = 0x0009;
    save.arsenal.of[0] = 4;
    const std::vector<std::uint8_t> saveBytes = writeSave(save);
    SaveData back;
    check(readSave(saveBytes.data(), saveBytes.size(), back) && back.map == "c1a0" && back.health == 77 &&
              back.arsenal.haveOf == 0x0009 && back.arsenal.of[0] == 4,
          "a save read back as written, Opposing Force's arsenal with it");
    SettingsData settings;
    settings.lastGame = 1;
    const std::vector<std::uint8_t> settingsBytes = writeSettings(settings);
    SettingsData settingsBack;
    check(readSettings(settingsBytes.data(), settingsBytes.size(), settingsBack) && settingsBack.lastGame == 1,
          "settings read back as written, the game last played kept");

    std::ofstream out(argv[1], std::ios::binary);
    out.write(reinterpret_cast<const char *>(saveBytes.data()), static_cast<std::streamsize>(saveBytes.size()));
    out.write(reinterpret_cast<const char *>(settingsBytes.data()), static_cast<std::streamsize>(settingsBytes.size()));
    check(static_cast<bool>(out), "written out");
    return failures == 0 ? 0 : 1;
}
