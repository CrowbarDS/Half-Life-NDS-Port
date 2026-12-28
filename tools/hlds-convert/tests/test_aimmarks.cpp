// The two aids the PlayStation 2 version has on screen (shared/HlAimMarks.hpp),
// each in a made-up room: the brackets, round what USE would take and nothing
// else; and Lock-On, which turns the view to an enemy while it is held, lets
// go of who is dead or hidden, and is what that version's shooting lesson
// asks for.

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "HlAimMarks.hpp"
#include "TestBspBuilder.hpp"
#include "TestGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    constexpr std::uint16_t kQuarter = 16384;

    std::string make(std::initializer_list<const char *> list)
    {
        std::string text = "{\n";
        for (auto it = list.begin(); it != list.end(); it += 2)
            text += std::string("\"") + it[0] + "\" \"" + it[1] + "\"\n";
        return text + "}\n";
    }

    BrushBox box(const char *className, const char *keys, float x, float y, float z, float w, float d, float h)
    {
        BrushBox b;
        b.className = className;
        b.keys = keys;
        b.mins[0] = x, b.mins[1] = y, b.mins[2] = z;
        b.maxs[0] = x + w, b.maxs[1] = y + d, b.maxs[2] = z + h;
        return b;
    }

    std::unique_ptr<Game> cook(BoxRoom room, std::vector<std::string> models)
    {
        room.maxs[0] = 320; // (room for someone to be a way off)
        auto g = std::make_unique<Game>();
        g->pretendModels = std::move(models);
        std::string error;
        g->ok = g->bsp.parse(buildBoxRoom(room), error);
        if (g->ok)
            finish(*g, nullptr);
        check(g->ok, "the room cooks");
        g->player.origin[0] = g->player.origin[1] = 0;
        g->player.origin[2] = fxFromInt(37);
        return g;
    }

    int kindOf(const Game &g, ActorKind kind)
    {
        for (int i = 0; i < g.actors.count; ++i)
            if (g.actors.states[i].kind == static_cast<std::uint8_t>(kind))
                return i;
        return -1;
    }

    void way(std::uint16_t yaw, fx *forward, fx *right)
    {
        fx s, c;
        fxSinCos(yaw, s, c);
        forward[0] = c, forward[1] = s, forward[2] = 0;
        right[0] = s, right[1] = -c, right[2] = 0;
    }

    UseMark looking(Game &g, std::uint16_t yaw)
    {
        fx forward[3], right[3];
        way(yaw, forward, right);
        return useMark(g.logic, g.player, forward);
    }

    // ------------------------------------------------------------ brackets

    void testMark()
    {
        BoxRoom room;
        // A button ahead, a crate to the left with someone before it, and
        // nothing behind.
        room.brushes.push_back(box("func_button", "\"target\" \"x\"\n", 44, -8, 40, 8, 16, 16));
        room.brushes.push_back(box("func_pushable", "\"friction\" \"0\"\n", -16, 40, 0, 32, 32, 32));
        room.extraEntities = make({"classname", "monster_scientist", "origin", "0 -56 1", "angles", "0 90 0"});
        auto g = cook(room, {"scientist"});
        int button = -1, crate = -1;
        for (std::uint32_t i = 0; i < g->view.logicCount; ++i)
        {
            button = g->view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Button) ? static_cast<int>(i) : button;
            crate = g->view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::Pushable) ? static_cast<int>(i) : crate;
        }
        const int person = kindOf(*g, ActorKind::Scientist);
        check(button >= 0 && crate >= 0 && person >= 0, "brackets: the room has a button, a crate and a scientist");
        if (button < 0 || crate < 0 || person < 0)
            return;
        fx mins[3], maxs[3];
        UseMark mark = looking(*g, 0);
        check(mark.record == button && mark.person < 0, "brackets: round a button that is faced");
        check(useMarkBox(g->logic, mark, mins, maxs) && mins[0] >= fxFromInt(40) && maxs[0] <= fxFromInt(56) && mins[2] >= fxFromInt(36) &&
                  maxs[2] <= fxFromInt(60),
              "brackets: ... as large as it is");
        check(looking(*g, kQuarter).record == crate, "brackets: round a crate");
        check(!looking(*g, 2 * kQuarter).any(), "brackets: round nothing where there is nothing");
        mark = looking(*g, 3 * kQuarter);
        check(mark.person == person && mark.record < 0, "brackets: round someone who can be spoken to");
        check(useMarkBox(g->logic, mark, mins, maxs) && maxs[1] < 0, "brackets: ... where they stand");
        g->actors.states[person].ai = kAiDying;
        check(!useMarkBox(g->logic, mark, mins, maxs), "brackets: ... gone with them");
        // (Asking changes nothing: the button has not been pressed.)
        check(g->states[static_cast<std::size_t>(button)].move == MoveState::AtBottom, "brackets: looking is not using");
        g->player.health = 0;
        check(!looking(*g, 0).any(), "brackets: none for the dead");
    }

    // ------------------------------------------------------------- Lock-On

    struct Held
    {
        LockOn lock;
        std::uint16_t yaw = 0;
        std::int16_t pitch = 0;
        void run(Game &g, int frames, bool may, bool held)
        {
            for (int i = 0; i < frames; ++i)
            {
                fx forward[3], right[3];
                way(yaw, forward, right);
                const fx up[3] = {0, 0, kFxOne};
                const fx eye[3] = {g.player.origin[0], g.player.origin[1], g.player.origin[2] + fxFromInt(28)};
                lockTick(g.logic, g.player, lock, may, held, eye, forward, right, up, yaw, pitch, 33);
            }
        }
    };
    int off(std::uint16_t yaw, int degrees) { return std::abs(static_cast<int>(static_cast<std::int16_t>(yaw - degrees * 65536 / 360))); }

    void testLock()
    {
        BoxRoom room;
        room.extraEntities = make({"classname", "monster_alien_slave", "origin", "150 40 1", "angles", "0 180 0"}) +
                             make({"classname", "monster_scientist", "origin", "150 0 1", "angles", "0 180 0"});
        auto g = cook(room, {"islave", "scientist"});
        const int slave = kindOf(*g, ActorKind::Slave);
        check(slave >= 0, "lock: the room has an alien slave");
        if (slave < 0)
            return;
        // (15 degrees to the left; the scientist straight ahead.)
        Held h;
        h.run(*g, 30, false, true);
        check(h.yaw == 0 && g->logic.lockedOn.value == kLockOff, "lock: nothing with the setting off");
        h.run(*g, 30, true, false);
        check(h.yaw == 0 && g->logic.lockedOn.value == kLockNone, "lock: nothing until its button is held");
        h.run(*g, 1, true, true);
        check(h.lock.target == slave && g->logic.lockedOn.value == slave + kLockFirst, "lock: takes the enemy, not the friend who is nearer the middle");
        const int first = off(h.yaw, 15);
        check(first > 0 && first < 15 * 65536 / 360, "lock: turns to them, not at once");
        h.run(*g, 40, true, true);
        check(off(h.yaw, 15) < 65536 / 360 && h.pitch < 0, "lock: ... and comes to them, down to their middle");
        // They walk: it goes with them.
        g->actors.states[slave].pos[1] = fxFromInt(100);
        h.run(*g, 40, true, true);
        check(off(h.yaw, 34) < 65536 / 180, "lock: goes with them as they move");
        // Dead: it lets go, and takes nobody else until it is pressed again.
        const std::uint16_t was = h.yaw;
        g->actors.states[slave].ai = kAiDying;
        h.run(*g, 5, true, true);
        check(h.lock.target < 0 && h.lock.over && g->logic.lockedOn.value == kLockNone && h.yaw == was, "lock: lets go of the dead");
        g->actors.states[slave].ai = 0;
        h.run(*g, 20, true, true);
        check(h.lock.target < 0, "lock: ... and takes nobody else as it is held");
        h.run(*g, 1, true, false);
        h.run(*g, 1, true, true);
        check(h.lock.target == slave, "lock: ... until it is pressed again");
        // Near the edge of the picture (34 degrees off) they are taken too;
        // out of it (54), not.
        Held edge;
        edge.run(*g, 40, true, true);
        check(edge.lock.target == slave && off(edge.yaw, 34) < 65536 / 180, "lock: takes who is near the edge of the picture");
        Held out;
        out.yaw = static_cast<std::uint16_t>(-20 * 65536 / 360);
        const std::uint16_t before = out.yaw;
        out.run(*g, 40, true, true);
        check(out.lock.target < 0 && out.yaw == before, "lock: ... and not who is out of it");
        // Behind them, nobody is taken.
        Held back;
        back.yaw = 2 * kQuarter;
        back.run(*g, 30, true, true);
        check(back.lock.target < 0 && back.yaw == 2 * kQuarter, "lock: nobody who is not in front");
    }

    void testHidden()
    {
        BoxRoom room;
        room.brushes.push_back(box("func_wall", "", 80, -60, 0, 8, 30, 100));
        room.extraEntities = make({"classname", "monster_alien_slave", "origin", "150 0 1", "angles", "0 180 0"});
        auto g = cook(room, {"islave"});
        const int slave = kindOf(*g, ActorKind::Slave);
        if (slave < 0)
        {
            check(false, "hidden: the room has an alien slave");
            return;
        }
        Held h;
        h.run(*g, 5, true, true);
        check(h.lock.target == slave, "hidden: taken in sight");
        g->actors.states[slave].pos[1] = -fxFromInt(90); // (behind the wall)
        h.run(*g, 8, true, true);
        check(h.lock.target == slave, "hidden: kept for a moment behind a wall");
        h.run(*g, 20, true, true);
        check(h.lock.target < 0 && h.lock.over, "hidden: then let go of");
    }

    /// The shooting lesson: a shot counts only while locked on, for who
    /// plays with Lock-On; for who does not, each does.
    void testLesson()
    {
        activeEdition = kEditionPs2;
        BoxRoom room;
        room.extraEntities = make({"classname", "monster_generic", "origin", "150 0 40", "targetname", "holo", "model", "models/holo.mdl", "health",
                                   "10000", "trigger_hits", "2", "target_trigger", "done", "no_target_trigger", "missed"}) +
                             make({"classname", "trigger_resetgeneric", "targetname", "again", "target", "holo"}) +
                             make({"classname", "trigger_counter", "targetname", "done", "count", "1000"}) +
                             make({"classname", "trigger_counter", "targetname", "missed", "count", "1000"});
        auto g = cook(room, {"holo"});
        const auto counted = [&](const char *name)
        {
            for (std::uint32_t i = 0; i < g->view.logicCount; ++i)
            {
                const LogicRecord &r = g->view.logic[i];
                if (r.kind == static_cast<std::uint8_t>(LogicKind::Counter) && r.name != 0 && g->view.nameHashes[r.name] == nameHash(name))
                    return static_cast<int>(g->states[i].phase);
            }
            return -1;
        };
        int who = -1;
        for (std::uint32_t i = 0; i < g->view.logicCount; ++i)
            if (g->view.logic[i].kind == static_cast<std::uint8_t>(LogicKind::HitCounter))
                who = static_cast<int>(g->view.logic[i].extra[2]) - 1;
        check(who >= 0, "lesson: has its figure");
        if (who < 0)
            return;
        for (int i = 0; i < 5; ++i)
            g->frame();
        const auto shoot = [&]
        {
            monsterHurt(g->logic, who, 50, true, kHitBody);
            g->frame();
        };
        Held h;
        h.run(*g, 1, true, false);
        shoot(), shoot(), shoot();
        check(counted("done") == 0 && counted("missed") == 3, "lesson: a shot without Lock-On says so, and doesn't count");
        h.run(*g, 5, true, true);
        check(h.lock.target == who, "lesson: it holds on to the figure");
        fx lo[3], hi[3];
        targetBox(g->actorStates[static_cast<std::size_t>(who)], lo, hi);
        const fx at = g->actorStates[static_cast<std::size_t>(who)].pos[2];
        check(lo[2] == at - fxFromInt(36) && hi[2] == at + fxFromInt(36), "lesson: ... whose place is its middle");
        shoot(), shoot();
        check(counted("done") == 1 && counted("missed") == 3, "lesson: ... and those shots count");
    }
} // namespace

int main()
{
    activeGame = kGameHalfLife;
    testMark();
    testLock();
    testHidden();
    testLesson(); // (last: it plays the disc's edition)
    if (g_failures == 0)
        std::printf("test_aimmarks: ok\n");
    return g_failures == 0 ? 0 : 1;
}
