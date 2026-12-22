// The saved game's file format (shared/HlSave.hpp): what is written is read
// back the same, and nothing that is not a whole save of this version is
// taken for one.

#include <cstdio>
#include <cstring>

#include "HlSave.hpp"
#include "TestBspBuilder.hpp"

using namespace hldata;
using namespace hldstest;

int main()
{
    SaveData save;
    save.map = "c1a0";
    save.origin[0] = fxFromInt(44), save.origin[1] = fxFromInt(174), save.origin[2] = fxFromInt(-176);
    save.velocity[1] = -1234;
    save.yaw = 49152;
    save.pitch = -2000;
    save.ducked = 1;
    save.health = 63;
    save.clipMp5 = 31;
    save.clipPython = 4;
    save.ammo357 = 12;
    save.ammoAr = 3;
    save.globalHash = {nameHash("power"), nameHash("gate")};
    save.globalState = {1, 2};
    save.train = nameHash("intro_train");
    save.trainPos[2] = fxFromInt(-254);
    save.trainYaw = 16384;
    save.trainSpeed = fxFromInt(300);
    save.trainSelfDriven = 1;
    SaveMapState visited;
    visited.map = nameHash("c1a0");
    visited.broken = {0x05, 0x00, 0x80};
    save.maps.push_back(visited);

    // The weapons that came later go after all the rest, and come back.
    {
        SaveData withLater = save;
        withLater.arsenal.have = 0x5;
        withLater.arsenal.boltsClip = 4;
        withLater.arsenal.bolts = 31;
        withLater.arsenal.snarks = 7;
        withLater.weapon = kWeaponCrossbow;
        const std::vector<std::uint8_t> later = writeSave(withLater);
        SaveData read;
        check(readSave(later.data(), later.size(), read) && read.arsenal.have == 0x5 && read.arsenal.boltsClip == 4 &&
                  read.arsenal.bolts == 31 && read.arsenal.snarks == 7 && read.weapon == kWeaponCrossbow,
              "the later weapons are saved, after the rest, and read back");
    }
    // ... the last four too, and the RPG's state, in the same fields: a save
    // of the version before, which a build of then reads as it always did.
    {
        SaveData withLast = save;
        withLast.arsenal.have = static_cast<std::uint16_t>((1u << (kWeaponRpg - kWeaponFirstMore)) |
                                                           (1u << (kWeaponHornetgun - kWeaponFirstMore)) |
                                                           kArsenalRpgLoaded | kArsenalLaserOff);
        withLast.arsenal.rockets = 3;
        withLast.arsenal.uranium = 77;
        withLast.arsenal.hornets = 5;
        withLast.weapon = kWeaponGauss;
        const std::vector<std::uint8_t> last = writeSave(withLast);
        SaveData read;
        check(readSave(last.data(), last.size(), read) && read.arsenal.have == withLast.arsenal.have &&
                  read.arsenal.rockets == 3 && read.arsenal.uranium == 77 && read.arsenal.hornets == 5 &&
                  read.weapon == kWeaponGauss,
              "the last four weapons, their ammunition and the RPG's state are saved and read back");
        check((withLast.arsenal.have & 0xF) == 0, "(and a build of the round before keeps none of them: its bits are the four below)");
    }
    // Opposing Force's weapons, after the antidotes and cards: saved and read
    // back; and a save of version 9, without them, reads as it was written.
    {
        SaveData withOpFor = save;
        withOpFor.arsenal.antidotes = 2;
        withOpFor.arsenal.securityCards = 1;
        withOpFor.arsenal.haveOf = static_cast<std::uint16_t>((1u << (kWeaponEagle - kWeaponFirstOpFor)) |
                                                              (1u << (kWeaponPenguin - kWeaponFirstOpFor)) |
                                                              kArsenalOfEagleLaser);
        withOpFor.arsenal.of[kOfEagleClip] = 6;
        withOpFor.arsenal.of[kOf556] = 123;
        withOpFor.arsenal.of[kOfSpores] = 9;
        withOpFor.arsenal.of[kOfPenguins] = 3;
        withOpFor.weapon = kWeaponEagle;
        const std::vector<std::uint8_t> bytes10 = writeSave(withOpFor);
        SaveData read;
        check(readSave(bytes10.data(), bytes10.size(), read) && read.arsenal.haveOf == withOpFor.arsenal.haveOf &&
                  read.arsenal.of[kOfEagleClip] == 6 && read.arsenal.of[kOf556] == 123 &&
                  read.arsenal.of[kOfSpores] == 9 && read.arsenal.of[kOfPenguins] == 3 && read.arsenal.antidotes == 2 && read.arsenal.securityCards == 1 &&
                  read.weapon == kWeaponEagle,
              "Opposing Force's weapons and their ammunition are saved, after the rest, and read back");

        // (Version 9: the same, up to the cards.)
        constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
        yas::mem_ostream os;
        yas::binary_oarchive<yas::mem_ostream, flags> oa(os);
        SaveData old = withOpFor;
        oa &old;
        Arsenal arsenal = old.arsenal;
        oa &arsenal;
        std::int16_t antidotes = 2, cards = 1;
        oa &antidotes &cards;
        const auto buf = os.get_intrusive_buffer();
        SaveHeader header{};
        std::memcpy(header.magic, kSaveMagic, sizeof(header.magic));
        header.version = 9;
        header.levelVersion = kLevelVersion;
        header.minReader = 9;
        header.payloadBytes = static_cast<std::uint32_t>(buf.size);
        header.crc32 = crc32(reinterpret_cast<const std::uint8_t *>(buf.data), static_cast<std::uint32_t>(buf.size));
        const SaveHeading heading;
        header.headingCrc = crc32(reinterpret_cast<const std::uint8_t *>(&heading), sizeof(heading));
        std::vector<std::uint8_t> v9(kSaveHeadBytes + buf.size);
        std::memcpy(v9.data(), &header, sizeof(header));
        std::memcpy(v9.data() + sizeof(header), &heading, sizeof(heading));
        std::memcpy(v9.data() + kSaveHeadBytes, buf.data, buf.size);
        SaveData nine;
        check(readSave(v9.data(), v9.size(), nine) && nine.arsenal.antidotes == 2 && nine.arsenal.securityCards == 1 &&
                  nine.arsenal.haveOf == 0 && nine.arsenal.of[kOf556] == 0,
              "a version 9 save still reads, with none of Opposing Force's weapons");
        check(saveVersionOk(kSaveVersion, kSaveMinReader, kLevelVersion) && kSaveMinReader == 13,
              "(and only a build of version 13 on may read what this one writes: the player's drowning, armour, suit)");

        // What the maps share, after Opposing Force's: saved and read back;
        // and a save of version 10, without it, reads with none.
        SaveData withShared = withOpFor;
        withShared.entName = {nameHash("c1a2_hall_box6"), nameHash("c1a2_hall_box8")};
        withShared.entMap = {nameHash("c1a2d"), nameHash("c1a2")};
        withShared.entState = {1, 2}; // (kGlobalOn, kGlobalDead)
        const std::vector<std::uint8_t> bytes11 = writeSave(withShared);
        SaveData eleven;
        check(readSave(bytes11.data(), bytes11.size(), eleven) && eleven.entName == withShared.entName &&
                  eleven.entMap == withShared.entMap && eleven.entState == withShared.entState &&
                  eleven.arsenal.of[kOf556] == 123,
              "what the maps share is saved, after the rest, and read back");
        SaveData ten;
        check(readSave(bytes10.data(), bytes10.size(), ten) && ten.entName.empty() && ten.entMap.empty() &&
                  ten.entState.empty() && ten.arsenal.of[kOf556] == 123,
              "a save without it reads, with none");
        withShared.entState.pop_back();
        const std::vector<std::uint8_t> uneven = writeSave(withShared);
        SaveData refused;
        check(!readSave(uneven.data(), uneven.size(), refused), "one whose lists of it do not agree is refused");
    }
    // A save of version 7 -- before there was anything after the rest --
    // is read as it was written, with none of the later weapons.
    {
        constexpr std::size_t flags = yas::mem | yas::binary | yas::no_header;
        yas::mem_ostream os;
        yas::binary_oarchive<yas::mem_ostream, flags> oa(os);
        SaveData old = save;
        oa &old;
        const auto buf = os.get_intrusive_buffer();
        SaveHeader header{};
        std::memcpy(header.magic, kSaveMagic, sizeof(header.magic));
        header.version = 7;
        header.levelVersion = 29;
        header.minReader = 7;
        header.payloadBytes = static_cast<std::uint32_t>(buf.size);
        header.crc32 = crc32(reinterpret_cast<const std::uint8_t *>(buf.data), static_cast<std::uint32_t>(buf.size));
        const SaveHeading heading;
        header.headingCrc = crc32(reinterpret_cast<const std::uint8_t *>(&heading), sizeof(heading));
        std::vector<std::uint8_t> v7(kSaveHeadBytes + buf.size);
        std::memcpy(v7.data(), &header, sizeof(header));
        std::memcpy(v7.data() + sizeof(header), &heading, sizeof(heading));
        std::memcpy(v7.data() + kSaveHeadBytes, buf.data, buf.size);
        SaveData read;
        check(readSave(v7.data(), v7.size(), read) && read.map == "c1a0" && read.health == 63 &&
                  read.ammo357 == 12 && read.arsenal.have == 0 && read.arsenal.bolts == 0,
              "a version 7 save still reads, with none of the later weapons");
    }

    const std::vector<std::uint8_t> bytes = writeSave(save);
    SaveData back;
    check(readSave(bytes.data(), bytes.size(), back), "a save reads back");
    check(back.map == "c1a0" && back.origin[2] == fxFromInt(-176) && back.velocity[1] == -1234 &&
              back.yaw == 49152 && back.pitch == -2000 && back.ducked == 1 && back.health == 63,
          "the player as they were");
    check(back.clipMp5 == 31 && back.clipPython == 4 && back.ammo357 == 12 && back.ammoAr == 3,
          "what is in the newer guns, and carried for them");
    check(back.globalHash == save.globalHash && back.globalState == save.globalState,
          "the switches");
    check(back.train == save.train && back.trainPos[2] == fxFromInt(-254) &&
              back.trainYaw == 16384 && back.trainSpeed == fxFromInt(300) &&
              back.trainSelfDriven == 1,
          "the train they rode");
    check(back.maps.size() == 1 && back.maps[0].map == nameHash("c1a0") &&
              back.maps[0].broken == visited.broken,
          "and what was broken");

    // Anything else is refused, and leaves what it was read into alone.
    SaveData untouched;
    untouched.map = "sentinel";
    std::vector<std::uint8_t> bad = bytes;
    bad[bad.size() - 3] ^= 0x10;
    check(!readSave(bad.data(), bad.size(), untouched) && untouched.map == "sentinel",
          "a damaged save is not read");
    bad = bytes;
    bad.pop_back();
    check(!readSave(bad.data(), bad.size(), untouched), "nor a truncated one");

    // Min and target. SaveHeader: version at 4, levelVersion at 6, minReader at 20.
    bad = bytes;
    bad[4] = static_cast<std::uint8_t>(kSaveMinVersion - 1);
    bad[5] = 0;
    check(!readSave(bad.data(), bad.size(), untouched), "nor one older than this build reads");
    bad = bytes;
    bad[20] = static_cast<std::uint8_t>(kSaveVersion + 1);
    bad[21] = 0;
    check(!readSave(bad.data(), bad.size(), untouched), "nor one that needs a newer build");
    bad = bytes;
    bad[4] = static_cast<std::uint8_t>(kSaveVersion + 1);
    bad[5] = 0;
    {
        SaveData newer;
        check(readSave(bad.data(), bad.size(), newer), "but a newer one an old build can read is read");
    }
    bad = bytes;
    bad[6] = static_cast<std::uint8_t>(kLevelSaveSince - 1); // made against maps older than the saves still follow
    bad[7] = 0;
    check(!readSave(bad.data(), bad.size(), untouched), "nor one of maps whose layout it no longer follows");
    bad = bytes;
    bad[6] = static_cast<std::uint8_t>(kLevelSaveSince); // the oldest maps they still follow
    bad[7] = 0;
    {
        SaveData older;
        check(readSave(bad.data(), bad.size(), older), "but one of the oldest maps it still follows is read");
    }
    bad = bytes;
    bad[6] = static_cast<std::uint8_t>(kLevelVersion + 1);
    bad[7] = 0;
    check(!readSave(bad.data(), bad.size(), untouched), "nor one of maps newer than this build");
    check(!readSave(bytes.data(), 8, untouched), "nor a file too short to be one");

    // A save whose map name is not a plain name is a save that would open
    // some other file.
    SaveData sly = save;
    sly.map = "../../boot";
    const std::vector<std::uint8_t> slyBytes = writeSave(sly);
    check(!readSave(slyBytes.data(), slyBytes.size(), untouched) && untouched.map == "sentinel",
          "nor one that names something other than a map");

    // Dying: back to the latest save -- unless that is itself the trouble.
    {
        DeathLoop loop;
        check(deathChoice(loop, 300000) == kBackLatest && deathChoice(loop, 5000) == kBackLatest &&
                  deathChoice(loop, 5000) == kBackLatest,
              "a death goes back to the latest save, and so does dying soon after, twice");
        check(deathChoice(loop, 5000) == kBackArrival && deathChoice(loop, 3000) == kBackArrival,
              "a third death on end, each soon after going back, goes back to coming into the map instead");
        check(deathChoice(loop, 3000) == kBackArrival && deathChoice(loop, 3000) == kBackStart,
              "... and if that is no better, to the map's own start");
        check(deathChoice(loop, 3000) == kBackLatest, "after which it is counted afresh");
        DeathLoop calm;
        deathChoice(calm, 4000);
        deathChoice(calm, 4000);
        check(deathChoice(calm, 60000) == kBackLatest && deathChoice(calm, 4000) == kBackLatest,
              "a death after a good while alive is not one of a run");
    }

    if (g_failures == 0)
        std::printf("test_save: ok\n");
    return g_failures == 0 ? 0 : 1;
}
