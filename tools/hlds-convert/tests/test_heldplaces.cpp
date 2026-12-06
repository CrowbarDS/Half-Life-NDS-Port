// Held places (HeldPlaces.cpp): where the map keeps the player shut in or
// still, found in rooms built here and, with HLDS_VALVE_DIR, in the game's
// own maps.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "TestBspBuilder.hpp"
#include "hlds/EntityCook.hpp"
#include "hlds/HeldPlaces.hpp"

using namespace hlds;
using namespace hldstest;

namespace
{
    std::vector<HeldPlace> heldIn(const BoxRoom &room)
    {
        BspFile bsp;
        std::string error;
        std::vector<Entity> entities;
        if (!bsp.parse(buildBoxRoom(room), error) || !parseEntities(bsp.entities, entities, error))
        {
            check(false, error.c_str());
            return {};
        }
        return heldPlaces(bsp, entities);
    }

    /// A hall far wider than the reach.
    BoxRoom hall()
    {
        BoxRoom room;
        room.mins[0] = room.mins[1] = -1024;
        room.maxs[0] = room.maxs[1] = 1024;
        return room;
    }

    void testRooms()
    {
        // The room built here is 256 across: whoever starts in it is shut in.
        {
            const std::vector<HeldPlace> held = heldIn(BoxRoom());
            check(held.size() == 1 && held[0].why == HeldWhy::Start, "a start in a small room is held");
            check(!held.empty() && held[0].eye[2] == 40 + 1 + 28, "... with the eye where the player's is");
        }
        // In a hall, not.
        check(heldIn(hall()).empty(), "a start in a hall is not held");

        // A shaft: narrow, but the flood gets out upward.
        {
            BoxRoom room;
            room.maxs[2] = 2048;
            check(heldIn(room).empty(), "... nor at the foot of a shaft");
        }

        // A camera is held wherever it is.
        {
            BoxRoom room = hall();
            room.extraEntities = "{\n\"classname\" \"trigger_camera\"\n\"origin\" \"500 0 64\"\n\"targetname\" \"cam\"\n}\n";
            const std::vector<HeldPlace> held = heldIn(room);
            check(held.size() == 1 && held[0].why == HeldWhy::Camera && held[0].eye[0] == 500,
                  "a camera is held, its eye where it is");
        }

        // A start the map freezes as it begins, at once...
        {
            BoxRoom room = hall();
            room.extraEntities = "{\n\"classname\" \"trigger_playerfreeze\"\n\"targetname\" \"freeze\"\n}\n"
                                 "{\n\"classname\" \"trigger_auto\"\n\"target\" \"freeze\"\n}\n";
            const std::vector<HeldPlace> held = heldIn(room);
            check(held.size() == 1 && held[0].why == HeldWhy::FrozenStart, "a start frozen at once is held");
        }
        // ... or through a multi_manager,
        {
            BoxRoom room = hall();
            room.extraEntities = "{\n\"classname\" \"trigger_playerfreeze\"\n\"targetname\" \"freeze\"\n}\n"
                                 "{\n\"classname\" \"multi_manager\"\n\"targetname\" \"intro\"\n"
                                 "\"music\" \"0\"\n\"freeze#1\" \"2\"\n}\n"
                                 "{\n\"classname\" \"trigger_auto\"\n\"target\" \"intro\"\n}\n";
            const std::vector<HeldPlace> held = heldIn(room);
            check(held.size() == 1 && held[0].why == HeldWhy::FrozenStart, "... or through a multi_manager");
        }
        // ... but not by a freeze only a button fires.
        {
            BoxRoom room = hall();
            room.extraEntities = "{\n\"classname\" \"trigger_playerfreeze\"\n\"targetname\" \"freeze\"\n}\n"
                                 "{\n\"classname\" \"trigger_auto\"\n\"target\" \"lights\"\n}\n";
            check(heldIn(room).empty(), "a freeze the start does not fire holds nothing");
        }

        // A destination in a small room: the player is put with their feet
        // there.
        {
            BoxRoom room;
            room.extraEntities = "{\n\"classname\" \"info_teleport_destination\"\n\"targetname\" \"in\"\n"
                                 "\"origin\" \"64 0 0\"\n}\n";
            const std::vector<HeldPlace> held = heldIn(room);
            check(held.size() == 2 && held[1].why == HeldWhy::Destination && held[1].eye[2] == 0 + 36 + 1 + 28,
                  "a destination in a small room is held, the eye above where the feet are put");
        }
        {
            BoxRoom room = hall();
            room.extraEntities = "{\n\"classname\" \"info_teleport_destination\"\n\"targetname\" \"in\"\n"
                                 "\"origin\" \"64 0 0\"\n}\n";
            check(heldIn(room).empty(), "... and not in a hall");
        }

        // A start a little in the floor, as maps put them, is still shut in.
        {
            BoxRoom room;
            room.mins[2] = 30;
            room.maxs[2] = 158;
            check(heldIn(room).size() == 1, "a start a little in the floor is still found shut in");
        }
    }

    /// Whose skins are made smaller last: who is seen close from a held
    /// place, where they stand or where a script of theirs sends them.
    void testSeenClose()
    {
        std::vector<Entity> entities;
        std::string error;
        const bool parsed = parseEntities(
            "{\n\"classname\" \"monster_scientist\"\n\"origin\" \"100 0 0\"\n}\n"
            "{\n\"classname\" \"monster_barney\"\n\"origin\" \"900 0 0\"\n}\n"
            "{\n\"classname\" \"monster_zombie\"\n\"origin\" \"900 0 0\"\n\"targetname\" \"zed\"\n}\n"
            "{\n\"classname\" \"scripted_sequence\"\n\"origin\" \"0 150 0\"\n\"m_iszEntity\" \"zed\"\n}\n"
            "{\n\"classname\" \"monster_headcrab\"\n\"origin\" \"900 0 0\"\n\"targetname\" \"crab\"\n}\n"
            "{\n\"classname\" \"scripted_sequence\"\n\"origin\" \"900 150 0\"\n\"m_iszEntity\" \"crab\"\n}\n",
            entities, error);
        check(parsed, error.c_str());
        HeldPlace place;
        place.eye[2] = 64;
        const std::vector<std::string> close = modelsNearHeld(entities, {place});
        auto has = [&](const char *file) { return std::find(close.begin(), close.end(), file) != close.end(); };
        check(has("models/scientist.mdl"), "someone standing a room across from a held eye is seen close");
        check(!has("models/barney.mdl"), "... someone far off is not");
        check(has("models/zombie.mdl"), "... someone far off a script sends close is");
        check(!has("models/headcrab.mdl"), "... and one a script keeps far off is not");
        check(close.size() == 2, "... and nobody else");
        check(modelsNearHeld(entities, {}).empty(), "a map with no held place has nobody seen close");
    }

    /// The game's own maps, by name: how many held places, and of what kind.
    void testMaps(const std::filesystem::path &game, const char *map, std::vector<HeldWhy> expected)
    {
        const std::filesystem::path path = game / "maps" / (std::string(map) + ".bsp");
        if (!std::filesystem::exists(path))
        {
            std::printf("test_heldplaces: no %s, skipped\n", path.string().c_str());
            return;
        }
        BspFile bsp;
        std::string error;
        std::vector<Entity> entities;
        if (!bsp.load(path, error) || !parseEntities(bsp.entities, entities, error))
        {
            check(false, error.c_str());
            return;
        }
        const std::vector<HeldPlace> held = heldPlaces(bsp, entities);
        bool same = held.size() == expected.size();
        for (std::size_t i = 0; same && i < held.size(); ++i)
            same = held[i].why == expected[i];
        std::printf("test_heldplaces: %s: %zu held\n", map, held.size());
        if (std::string(map) == "of0a0")
        {
            // The five in the cabin with the player, and the medic the last
            // scene's camera looks at.
            std::vector<std::string> close = modelsNearHeld(entities, held);
            std::sort(close.begin(), close.end());
            const std::vector<std::string> expected = {"models/hgrunt_medic.mdl", "models/intro_commander.mdl",
                                                       "models/intro_medic.mdl",   "models/intro_regular.mdl",
                                                       "models/intro_saw.mdl",     "models/intro_torch.mdl"};
            check(close == expected, "of0a0: the cabin's soldiers and the last scene's medic are seen close");
        }
        const std::string what = std::string(map) + ": the held places are the expected ones";
        check(same, what.c_str());
    }
} // namespace

int main()
{
    testRooms();
    testSeenClose();
    if (const char *valve = std::getenv("HLDS_VALVE_DIR"))
    {
        const std::filesystem::path hl(valve);
        // Ordinary maps: none.
        testMaps(hl, "c1a0", {});
        testMaps(hl, "c2a5", {});
        // The Osprey: the cabin, frozen; the three rooms the player waits in;
        // the camera of the last scene.
        testMaps(hl / ".." / "gearbox", "of0a0",
                 {HeldWhy::FrozenStart, HeldWhy::Destination, HeldWhy::Destination, HeldWhy::Camera,
                  HeldWhy::Destination});
        // Boot camp wakes the player up in bed.
        testMaps(hl / ".." / "gearbox", "ofboot0", {HeldWhy::FrozenStart});
        testMaps(hl / ".." / "gearbox", "of1a1", {});
    }
    else
        std::printf("test_heldplaces: HLDS_VALVE_DIR not set, the game's maps were not looked at\n");
    if (g_failures == 0)
        std::printf("test_heldplaces: ok\n");
    return g_failures == 0 ? 0 : 1;
}
