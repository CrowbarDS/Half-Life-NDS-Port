// The achievements (shared/HlAchievements.hpp): the table, the file they are
// kept in, and every rule that earns one -- from the events the game reports
// (shared/HlAchEvents.hpp), made up here. With HLDS_VALVE_DIR, against the
// game's maps besides: every name and place the rules go by is in the map
// they name, and the game reports what it should (a button's target used, a
// kill by the player) and nothing it should not (a name not listened for,
// one whose entities are gone, a cheat's kills).

#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <set>
#include <string>

#include "HlAchievements.hpp"
#include "TestGame.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    AchEvents eventOf(AchEventType type, std::uint32_t hash, std::uint8_t kind = 0, std::uint8_t flags = 0)
    {
        AchEvents events;
        events.push(type, hash, kind, flags);
        return events;
    }

    void testTable()
    {
        // (Their names and what they ask are UI text: tools/uitext.py holds
        // those to one each, never empty, in the ids' order.)
        std::set<std::string> apis;
        int hidden = 0, counted = 0;
        for (const AchievementInfo &info : kAchievements)
        {
            apis.insert(kAchievementApis[&info - kAchievements]);
            hidden += info.hidden ? 1 : 0;
            counted += info.goal != 0 ? 1 : 0;
        }
        check(kAchievementCount == 68, "the mod's 68");
        check(apis.size() == 68, "each named once");
        check(hidden == 4, "four hidden (both ends of the game, Cheater, Signature move)");
        check(counted == 5, "five that count");
        check(std::string(kAchievementApis[kAchInit]) == "INIT", "the ids are the table's rows");
        check(std::string(kAchievementApis[kAch5Tur]) == "5TUR" && kAchievements[kAch5Tur].goal == 5,
              "the turrets: five");
        for (int c = 0; c < kAchCounterCount; ++c)
            check(kAchievements[kCounterAchievement[c]].goal != 0, "a counter counts towards one with a goal");

        // By chapter: each once, no chapter empty, the general ones last.
        std::set<int> listed;
        for (int id : kAchByChapter)
            listed.insert(id);
        check(listed.size() == kAchievementCount && *listed.rbegin() == kAchievementCount - 1,
              "every achievement is in one chapter");
        check(kAchChapterStart[0] == 0 && kAchChapterStart[kAchChapterCount] == kAchievementCount,
              "the chapters cover the list");
        for (int c = 0; c < kAchChapterCount; ++c)
            check(kAchChapterStart[c + 1] > kAchChapterStart[c], "no chapter is empty");
        check(kAchByChapter[kAchChapterStart[kAchChapterCount - 1]] == kAchInit, "the general ones are last");
    }

    void testFile()
    {
        AchievementTracker t;
        t.unlock(kAchInit);
        t.unlock(kAchC4a1eSpiral);
        t.data.counts[kCountHeadcrabs] = 321;
        const std::vector<std::uint8_t> bytes = writeAchievements(t.data);
        check(bytes.size() <= kAchievementsMostBytes, "the file fits what the console reads");
        AchievementData back;
        check(readAchievements(bytes.data(), bytes.size(), back), "read back");
        // (Field by field: the struct's padding is not part of what is written.)
        check(std::memcmp(back.unlocked, t.data.unlocked, sizeof(back.unlocked)) == 0 &&
                  std::memcmp(back.counts, t.data.counts, sizeof(back.counts)) == 0,
              "as written");

        std::vector<std::uint8_t> bad = bytes;
        bad.back() ^= 1;
        AchievementData kept;
        kept.counts[0] = 7;
        check(!readAchievements(bad.data(), bad.size(), kept) && kept.counts[0] == 7,
              "a damaged file is refused, and nothing changed");
        check(!readAchievements(bytes.data(), bytes.size() - 1, kept), "a short one too");
        check(!readAchievements(bytes.data(), 4, kept), "and a stub");
        bad = bytes;
        bad[0] = 'X';
        check(!readAchievements(bad.data(), bad.size(), kept), "and another file");
    }

    void testUnlock()
    {
        AchievementTracker t;
        check(t.unlock(kAchInit) && !t.unlock(kAchInit), "once only");
        check(t.unsaved && t.has(kAchInit) && t.earned() == 1, "earned, and to be written");
        check(t.next() == kAchInit && t.next() == -1, "shown once");
        t.unlock(kAchBeverages);
        t.unlock(kAchFemdead);
        const int first = t.next();
        t.showLater(first);
        check(t.next() == kAchBeverages && t.next() == kAchFemdead, "one put back is shown first");
        check(!t.unlock(-1) && !t.unlock(kAchievementCount), "no such achievement");
    }

    void testChapters()
    {
        for (const ach::ChapterEnd &end : ach::kChapterEnds)
        {
            AchievementTracker t;
            t.travelled(end.entered, end.left);
            check(!t.has(end.id), "going back does not finish a chapter");
            t.travelled(end.left, end.entered);
            check(t.has(end.id), "the way into the next chapter finishes one");
        }
        AchievementTracker t;
        t.travelled(nameHash("c1a0"), nameHash("c1a0d"));
        check(t.earned() == 0, "a way within a chapter finishes nothing");
        std::set<int> ids;
        for (const ach::ChapterEnd &end : ach::kChapterEnds)
            ids.insert(end.id);
        check(ids.size() == 18, "eighteen chapters end by a way out");
    }

    void testFired()
    {
        for (const ach::FireRule &rule : ach::kFireRules)
        {
            AchievementTracker t;
            AchContext context;
            context.minesIntact = true;
            t.apply(rule.map, eventOf(AchEventType::Fired, rule.name), context);
            check(t.has(rule.id), "a name used in its map");
            AchievementTracker other;
            other.apply(nameHash("nowhere"), eventOf(AchEventType::Fired, rule.name), context);
            check(other.earned() == 0, "... not in another");
        }
        // The tripmines: only past every one.
        AchievementTracker t;
        AchContext context;
        t.apply(nameHash("c2a5d"), eventOf(AchEventType::Fired, nameHash("lift_1")), context);
        check(!t.has(kAchC2a5dLift), "not with a tripmine set off");
        context.minesIntact = true;
        t.apply(nameHash("c2a5d"), eventOf(AchEventType::Fired, nameHash("lift_1")), context);
        check(t.has(kAchC2a5dLift), "with none");

        std::uint32_t watched[AchEvents::kWatchMost];
        int most = 0;
        for (const ach::FireRule &rule : ach::kFireRules)
        {
            const int n = achievementsWatched(rule.map, watched, AchEvents::kWatchMost);
            most = n > most ? n : most;
            bool has = false;
            for (int i = 0; i < n; ++i)
                has = has || watched[i] == rule.name;
            check(has, "its map listens for its name");
        }
        check(most < AchEvents::kWatchMost, "no map listens for more than there is room for");
    }

    void testKills()
    {
        const AchContext context;
        for (const ach::KillRule &rule : ach::kKillRules)
        {
            const std::uint32_t map = rule.map != 0 ? rule.map : nameHash("c1a1");
            AchievementTracker t;
            t.apply(map, eventOf(AchEventType::Killed, rule.name, static_cast<std::uint8_t>(rule.kind), kAchByPlayer),
                    context);
            check(t.has(rule.id), "killed by the player");
            AchievementTracker other;
            other.apply(map, eventOf(AchEventType::Killed, rule.name, static_cast<std::uint8_t>(rule.kind), 0), context);
            check(other.has(rule.id) == !rule.byPlayer, "killed by someone else: only if anyone may");
        }
        AchievementTracker t;
        t.apply(nameHash("c1a1"),
                eventOf(AchEventType::Killed, nameHash("someone"), static_cast<std::uint8_t>(ActorKind::Guard), kAchByPlayer),
                context);
        check(!t.has(kAchC1a1BarnDie), "not any guard");

        // What counts, and when it is enough.
        AchievementTracker c;
        for (int i = 0; i < 14; ++i)
            c.apply(1, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Barnacle), kAchByPlayer),
                    context);
        check(!c.has(kAch5Barn) && c.progress(kAch5Barn) == 14 && c.counted, "fourteen barnacles");
        c.apply(1, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Barnacle), 0), context);
        check(!c.has(kAch5Barn), "one the player did not kill is not counted");
        c.apply(1, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Barnacle), kAchByPlayer),
                context);
        check(c.has(kAch5Barn), "fifteen");
        for (int i = 0; i < 5; ++i)
            c.apply(1, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Turret), kAchByPlayer),
                    context);
        check(!c.has(kAch5Tur), "a ceiling's turrets are not counted");
        for (int i = 0; i < 5; ++i)
            c.apply(1, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Sentry), kAchByPlayer),
                    context);
        check(c.has(kAch5Tur), "the floor's are");
        for (int i = 0; i < 499; ++i)
            c.apply(1,
                    eventOf(AchEventType::Killed, 0,
                            static_cast<std::uint8_t>(i % 2 ? ActorKind::Headcrab : ActorKind::BabyCrab), kAchByPlayer),
                    context);
        check(!c.has(kAchHeadhumpers), "499 headcrabs");
        c.apply(1, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Headcrab), kAchByPlayer),
                context);
        check(c.has(kAchHeadhumpers), "500");
        for (int i = 0; i < 250; ++i)
            c.apply(1, eventOf(AchEventType::Broke, 0), context);
        check(c.has(kAchLoperEggz) && c.progress(kAchLoperEggz) == 250, "250 broken");
    }

    void testOthers()
    {
        const AchContext context;
        AchievementTracker t;
        t.apply(1, eventOf(AchEventType::Soda, 0), context);
        check(t.has(kAchBeverages), "a soda");
        t.apply(nameHash("c2a4e"), eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::Gauss)), context);
        check(!t.has(kAchC2a4fGauss), "the tau cannon, not there");
        t.apply(nameHash("c2a4f"), eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::Glock)), context);
        check(!t.has(kAchC2a4fGauss), "nor another gun");
        t.apply(nameHash("c2a4f"), eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::Gauss)), context);
        check(t.has(kAchC2a4fGauss), "the tau cannon, there");

        for (const ach::BoxRule &rule : ach::kBoxRules)
        {
            AchievementTracker in;
            fx middle[3];
            for (int k = 0; k < 3; ++k)
                middle[k] = fxFromInt((rule.mins[k] + rule.maxs[k]) / 2);
            in.standing(nameHash("nowhere"), middle);
            check(in.earned() == 0, "a place in another map");
            fx outside[3] = {middle[0], middle[1], fxFromInt(rule.maxs[2] + 37)};
            in.standing(rule.map, outside);
            check(in.earned() == 0, "above it");
            fx touching[3] = {middle[0], middle[1], fxFromInt(rule.maxs[2] + 35)};
            in.standing(rule.map, touching);
            check(in.has(rule.id), "a place, touched");
        }

        AchievementTracker m;
        m.unlock(kAchTrainingComplete);
        m.unlock(kAchC5a1Failed);
        check(!m.has(kAchMarathon), "the course and the game: not yet");
        m.unlock(kAchUplinkComplete);
        check(m.has(kAchMarathon), "and Uplink: the marathon");
        int shown = 0;
        while (m.next() >= 0)
            ++shown;
        check(shown == 4, "the marathon is shown as well");
    }

    /// A set's table, any game's: each achievement in one chapter, none
    /// empty, every rule's achievement one of the set's, each counter
    /// towards one with a goal.
    void testSetTable(const AchSet &set, const char *what)
    {
        const std::string w(what);
        std::set<int> listed;
        for (int i = 0; i < set.count; ++i)
            listed.insert(set.byChapter[i]);
        check(static_cast<int>(listed.size()) == set.count && *listed.rbegin() == set.count - 1,
              (w + ": every achievement is in one chapter").c_str());
        check(set.chapterStart[0] == 0 && set.chapterStart[set.chapterCount] == set.count,
              (w + ": the chapters cover the list").c_str());
        for (int c = 0; c < set.chapterCount; ++c)
            check(set.chapterStart[c + 1] > set.chapterStart[c], (w + ": no chapter is empty").c_str());
        for (int c = 0; c < set.counterCount; ++c)
            check(set.infos[set.counterAchievement[c]].goal != 0,
                  (w + ": a counter counts towards one with a goal").c_str());
        auto ours = [&](int id, bool none) { return id < set.count || (none && id == kAchNone); };
        bool all = true;
        for (const ach::ChapterEnd &r : set.chapterEnds)
            all = all && ours(r.id, true);
        for (const ach::FireRule &r : set.fires)
            all = all && ours(r.id, false);
        for (const ach::KillRule &r : set.kills)
            all = all && ours(r.id, false);
        for (const ach::PickRule &r : set.picks)
            all = all && ours(r.id, false);
        for (const ach::KindsRule &r : set.kindRules)
            all = all && ours(r.id, false);
        for (const ach::MapClearRule &r : set.mapClears)
            all = all && ours(r.id, false);
        for (const ach::SurviveRule &r : set.survivors)
            all = all && ours(r.id, false);
        check(all, (w + ": every rule earns one of the set's").c_str());
        check(set.mapClears.count <= kAchMapClearsMost && set.survivors.count <= 8,
              (w + ": the journey has room for its tallies").c_str());
    }

    // ------------------------------------------------- the game's own maps

    std::string mapOf(const std::filesystem::path &maps, std::uint32_t hash)
    {
        for (const auto &file : std::filesystem::directory_iterator(maps))
        {
            const std::string stem = file.path().stem().string();
            if (file.path().extension() == ".bsp" && nameHash(stem.c_str()) == hash)
                return stem;
        }
        return {};
    }

    bool entitiesOf(const std::filesystem::path &maps, const std::string &map, std::vector<Entity> &out)
    {
        BspFile bsp;
        std::string error;
        out.clear();
        return bsp.load(maps / (map + ".bsp"), error) && parseEntities(bsp.entities, out, error);
    }

    bool named(const std::vector<Entity> &entities, std::uint32_t hash, const char *classPrefix = "")
    {
        for (const Entity &e : entities)
        {
            const std::string name(e.value("targetname"));
            if (!name.empty() && nameHash(name.c_str()) == hash && e.className().starts_with(classPrefix))
                return true;
        }
        return false;
    }

    void testMaps(const char *dir)
    {
        const std::filesystem::path maps = std::filesystem::path(dir) / "maps";
        std::vector<Entity> entities;
        for (const ach::ChapterEnd &end : ach::kChapterEnds)
        {
            const std::string left = mapOf(maps, end.left), entered = mapOf(maps, end.entered);
            check(!left.empty() && !entered.empty() && entitiesOf(maps, left, entities), "a chapter's maps");
            bool way = false;
            for (const Entity &e : entities)
                way = way || (e.className() == "trigger_changelevel" && e.value("map") == entered);
            check(way, ("a way from " + left + " to " + entered).c_str());
        }
        for (const ach::FireRule &rule : ach::kFireRules)
        {
            const std::string map = mapOf(maps, rule.map);
            check(!map.empty() && entitiesOf(maps, map, entities) && named(entities, rule.name),
                  ("a name listened for is in " + map + ": " + kAchievementApis[rule.id]).c_str());
        }
        for (const ach::KillRule &rule : ach::kKillRules)
        {
            if (rule.map == 0)
                continue;
            const std::string map = mapOf(maps, rule.map);
            check(!map.empty() && entitiesOf(maps, map, entities), "a monster's map");
            if (rule.name != 0)
                check(named(entities, rule.name, "monster_"),
                      ("the monster is in " + map + ": " + kAchievementApis[rule.id]).c_str());
        }
        for (const ach::BoxRule &rule : ach::kBoxRules)
        {
            // Something the place is known by (what lies in it) is in it.
            const std::string map = mapOf(maps, rule.map);
            check(!map.empty() && entitiesOf(maps, map, entities), "a place's map");
            bool found = false;
            for (const Entity &e : entities)
            {
                int o[3];
                const std::string origin(e.value("origin"));
                if (origin.empty() || std::sscanf(origin.c_str(), "%d %d %d", &o[0], &o[1], &o[2]) != 3)
                    continue;
                bool in = true;
                for (int k = 0; k < 3; ++k)
                    in = in && o[k] >= rule.mins[k] && o[k] <= rule.maxs[k];
                found = found || in;
            }
            check(found, ("something lies in the place in " + map + ": " + kAchievementApis[rule.id]).c_str());
        }
    }

    /// Every map, way and name a set's rules go by is in the game's maps.
    void testSetMaps(const AchSet &set, const std::filesystem::path &maps, const char *what)
    {
        const std::string w(what);
        std::vector<Entity> entities;
        for (const ach::ChapterEnd &end : set.chapterEnds)
        {
            const std::string left = mapOf(maps, end.left), entered = mapOf(maps, end.entered);
            check(!left.empty() && !entered.empty() && entitiesOf(maps, left, entities),
                  (w + ": a chapter's maps").c_str());
            bool way = false;
            for (const Entity &e : entities)
                way = way || (e.className() == "trigger_changelevel" && e.value("map") == entered);
            check(way, (w + ": a way from " + left + " to " + entered).c_str());
        }
        for (const ach::FireRule &rule : set.fires)
        {
            const std::string map = mapOf(maps, rule.map);
            check(!map.empty() && entitiesOf(maps, map, entities) && named(entities, rule.name),
                  (w + ": a name listened for is in " + map + ", #" + std::to_string(rule.id)).c_str());
        }
        for (const ach::SurviveRule &rule : set.survivors)
        {
            const std::string left = mapOf(maps, rule.left), entered = mapOf(maps, rule.entered);
            check(!left.empty() && !entered.empty() && entitiesOf(maps, left, entities) &&
                      named(entities, rule.name, "monster_"),
                  (w + ": the one to keep alive is in " + left).c_str());
            bool way = false;
            for (const Entity &e : entities)
                way = way || (e.className() == "trigger_changelevel" && e.value("map") == entered);
            check(way, (w + ": a way from " + left + " to " + entered).c_str());
        }
        for (const ach::DeathRule &rule : set.deaths)
            check(rule.map == 0 || !mapOf(maps, rule.map).empty(), (w + ": a death's map").c_str());
    }

    std::unique_ptr<Game> play(const char *dir, const char *map, AchEvents &events)
    {
        auto game = std::make_unique<Game>();
        std::string error;
        if (!game->bsp.load(std::string(dir) + "/maps/" + map + ".bsp", error))
        {
            check(false, (std::string(dir) + "/maps/" + map + ".bsp loads").c_str());
            return nullptr;
        }
        static Globals globals;
        finish(*game, &globals, dir);
        if (!game->ok)
            return nullptr;
        events = AchEvents();
        events.watchedCount = achievementsWatched(nameHash(map), events.watched, AchEvents::kWatchMost);
        game->logic.achievements = &events;
        return game;
    }

    std::uint16_t nameId(const Game &g, const char *name)
    {
        for (int n = 1; n < g.logic.nameCount; ++n)
        {
            if (g.logic.nameHashes[n] == nameHash(name))
                return static_cast<std::uint16_t>(n);
        }
        return 0;
    }

    void testReports(const char *dir)
    {
        AchEvents events;
        // A button's target: told; another name: not.
        auto g = play(dir, "c1a0d", events);
        check(g != nullptr, "c1a0d");
        if (g != nullptr)
        {
            logicFire(g->logic, g->player, nameId(*g, "hand_dryermm"), -1, kUseToggle, 0);
            check(events.count == 1 && events.list[0].type == AchEventType::Fired &&
                      events.list[0].hash == nameHash("hand_dryermm"),
                  "the hand dryer is told of");
            events.count = 0;
            logicFire(g->logic, g->player, nameId(*g, "scientist1"), -1, kUseToggle, 0);
            check(events.count == 0, "a name not listened for is not");
        }
        // The G-Man's offer taken: what would have told of the other end is
        // gone, and firing its name tells of nothing.
        g = play(dir, "c5a1", events);
        check(g != nullptr, "c5a1");
        if (g != nullptr)
        {
            logicKill(g->logic, nameId(*g, "loser_mm"));
            logicFire(g->logic, g->player, nameId(*g, "loser_mm"), -1, kUseToggle, 0);
            check(events.count == 0, "a name whose entities are gone is not told of");
        }
        // The guard fighting the zombie, killed by the player; and the cheat
        // that kills every zombie, not told of.
        g = play(dir, "c1a1", events);
        check(g != nullptr, "c1a1");
        if (g != nullptr)
        {
            int guard = -1;
            for (int i = 0; i < g->actors.count && guard < 0; ++i)
            {
                if (g->actors.states[i].active && g->actors.states[i].name == nameId(*g, "fighting_barney"))
                    guard = i;
            }
            check(guard >= 0, "the guard is there");
            if (guard >= 0)
            {
                for (int i = 0; i < 4 && events.count == 0; ++i)
                    monsterHurt(g->logic, guard, 200, false);
                check(events.count == 1 && events.list[0].type == AchEventType::Killed &&
                          events.list[0].kind == static_cast<std::uint8_t>(ActorKind::Guard) &&
                          events.list[0].hash == nameHash("fighting_barney") && events.list[0].flags == kAchByPlayer,
                      "the guard's death is told of, as the player's doing");
                AchievementTracker t;
                t.apply(nameHash("c1a1"), events, AchContext());
                check(t.has(kAchC1a1BarnDie), "and earns it");
            }
            events.count = 0;
            check(killAllOfKind(g->logic, ActorKind::Zombie) > 0 && events.count == 0 && events.muted == 0,
                  "a cheat's kills are not told of");
        }
    }

    // The rules the expansions' sets use, on a set made up for them.
    namespace madeup
    {
        enum : std::uint8_t
        {
            kEnd, kEndHard, kEndNoCrowbar, kEndQuick, kClean, kWrench, kHeads, kTripped, kFall, kAnyDeath,
            kKinds, kCleared, kAllMine, kBoth, kCount
        };
        constexpr AchievementInfo kInfos[kCount] = {
            {false, 0}, {false, 0}, {false, 0}, {false, 0}, {false, 0}, {false, 0}, {false, 3}, {false, 0},
            {false, 0}, {false, 0}, {false, 0}, {false, 0}, {false, 0}, {false, 0}};
        constexpr std::uint8_t kByChapter[kCount] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
        constexpr std::uint8_t kChapterStart[2] = {0, kCount};
        constexpr ach::ChapterEnd kEnds[] = {
            {nameHash("a2"), nameHash("b1"), kEnd},
            {nameHash("a2"), nameHash("b1"), kEndHard, ach::kEndHard},
            {nameHash("a2"), nameHash("b1"), kEndNoCrowbar, ach::kEndUnused},
            {nameHash("a2"), nameHash("b1"), kEndQuick, 0, 60},
            {nameHash("b2"), nameHash("c1"), kAchNone},
        };
        constexpr ach::KillRule kKills[] = {
            {0, ActorKind::Scientist, 0, true, kWrench, kWeaponPipeWrench, kAchClub},
        };
        constexpr ach::CountRule kCounts[] = {{ach::kAnyKind, 0, kWeaponEagle, kAchHead}};
        constexpr std::uint8_t kCounterIds[1] = {kHeads};
        constexpr ach::DeathRule kDeaths[] = {{nameHash("a1"), kDmgFall, kFall}, {0, 0, kAnyDeath}};
        constexpr ach::KindsRule kKindRules[] = {
            {ach::kindBit(ActorKind::Headcrab) | ach::kindBit(ActorKind::Zombie), kKinds}};
        constexpr ach::MapClearRule kClears[] = {{ach::kindBit(ActorKind::Grunt), 2, false, kCleared},
                                                 {ach::kindBit(ActorKind::Scientist), 1, true, kAllMine}};
        constexpr ach::PickBothRule kBoth2[] = {{ItemKind::ArmorVest, ItemKind::Helmet, kBoth}};
        constexpr AchSet kSet = {kInfos, kCount, kByChapter, kChapterStart, 1, AchList<ach::ChapterEnd>(kEnds),
                                 {}, AchList<ach::KillRule>(kKills), AchList<ach::CountRule>(kCounts), {}, {}, {},
                                 kCounterIds, 1, kAchNone, kAchNone, kAchNone, kAchNone, 0, true,
                                 AchList<ach::PickBothRule>(kBoth2), AchList<ach::DeathRule>(kDeaths),
                                 AchList<ach::KindsRule>(kKindRules), AchList<ach::MapClearRule>(kClears), kTripped,
                                 kWeaponCrowbar, kClean, ach::kindBit(ActorKind::Scientist), {}, kAchNone,
                                 {'T', 'T', 'A', 'C'}};
    } // namespace madeup

    void testRules()
    {
        using namespace madeup;
        const std::uint32_t a2 = nameHash("a2"), b1 = nameHash("b1");
        AchJourney easy, hard;
        hard.hard = true;
        easy.playMs = hard.playMs = 59 * 60000;

        // A chapter's end: on Hard only when begun on Hard; quick enough;
        // without the crowbar, unless a save was loaded in it.
        {
            AchievementTracker t(kSet);
            t.entered(false, true, true);
            t.travelled(a2, b1, hard);
            check(t.has(kEnd) && t.has(kEndHard) && t.has(kEndNoCrowbar) && t.has(kEndQuick) && t.has(kClean),
                  "a chapter played through on Hard, quickly, cleanly, without the crowbar");
        }
        {
            AchievementTracker t(kSet);
            t.entered(false, true, false);
            AchJourney slow = hard;
            slow.playMs = 61 * 60000;
            t.travelled(a2, b1, slow);
            check(t.has(kEnd) && !t.has(kEndHard) && !t.has(kEndQuick), "begun on Easy, or too slow, is not");
        }
        {
            AchievementTracker t(kSet);
            t.entered(false, true, true);
            t.apply(nameHash("a1"), eventOf(AchEventType::Used, 0, kWeaponCrowbar), AchContext());
            t.entered(true, false, true);
            t.travelled(a2, b1, hard);
            check(t.has(kEndHard) && !t.has(kEndNoCrowbar) && !t.has(kClean),
                  "the crowbar used, or a save loaded: the chapter's tallies spoilt; Hard by the save");
        }
        {
            AchievementTracker t(kSet);
            t.entered(false, true, false);
            t.travelled(nameHash("b2"), nameHash("c1"), easy);
            t.travelled(a2, b1, easy);
            check(t.has(kEndNoCrowbar) && t.has(kClean), "a chapter's end that earns nothing begins the next");
            AchievementTracker d(kSet);
            d.entered(false, true, false);
            d.apply(nameHash("a1"), eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Scientist)),
                    AchContext());
            d.travelled(a2, b1, easy);
            check(!d.has(kClean), "an ally dead in the chapter spoils it");
        }

        // How the player killed: the weapon held, a blow, the head.
        {
            AchievementTracker t(kSet);
            AchContext wrench, eagle;
            wrench.weapon = kWeaponPipeWrench;
            eagle.weapon = kWeaponEagle;
            const std::uint8_t scientist = static_cast<std::uint8_t>(ActorKind::Scientist);
            t.apply(0, eventOf(AchEventType::Killed, 0, scientist, kAchByPlayer), wrench);
            check(!t.has(kWrench), "a wrench in hand, but a shot");
            t.apply(0, eventOf(AchEventType::Killed, 0, scientist, kAchByPlayer | kAchClub), wrench);
            check(t.has(kWrench), "a blow with the wrench");
            const std::uint8_t grunt = static_cast<std::uint8_t>(ActorKind::Grunt);
            for (int i = 0; i < 2; ++i)
                t.apply(0, eventOf(AchEventType::Killed, 0, grunt, kAchByPlayer | kAchHead), eagle);
            t.apply(0, eventOf(AchEventType::Killed, 0, grunt, kAchByPlayer), eagle);
            t.apply(0, eventOf(AchEventType::Killed, 0, grunt, kAchHead), eagle);
            check(t.progress(kHeads) == 2 && !t.has(kHeads), "only the player's, in the head, with the Eagle");
            t.apply(0, eventOf(AchEventType::Killed, 0, grunt, kAchByPlayer | kAchHead), eagle);
            check(t.has(kHeads), "three of them");
        }

        // One of each kind, kept in the file.
        {
            AchievementTracker t(kSet);
            t.apply(0, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Headcrab), kAchByPlayer),
                    AchContext());
            const std::vector<std::uint8_t> bytes = writeAchievements(t.data, kSet);
            AchievementTracker back(kSet);
            check(readAchievements(bytes.data(), bytes.size(), back.data, kSet), "the kinds' file read back");
            check(!readAchievements(bytes.data(), bytes.size(), back.data, kHalfLifeAchievements),
                  "... not as another set's");
            back.apply(0, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(ActorKind::Zombie), kAchByPlayer),
                       AchContext());
            check(back.has(kKinds), "the last kind killed, in another sitting");
        }

        // A map left with none standing.
        {
            AchievementTracker t(kSet);
            t.entered(false, false, false);
            const std::uint8_t grunt = static_cast<std::uint8_t>(ActorKind::Grunt);
            const std::uint8_t scientist = static_cast<std::uint8_t>(ActorKind::Scientist);
            t.apply(0, eventOf(AchEventType::Killed, 0, grunt), AchContext());
            t.apply(0, eventOf(AchEventType::Killed, 0, scientist, kAchByPlayer), AchContext());
            AchJourney left;
            t.travelled(nameHash("x"), nameHash("y"), left);
            check(!t.has(kCleared) && t.has(kAllMine), "too few dead; every one by the player");
            t.entered(false, false, false);
            t.apply(0, eventOf(AchEventType::Killed, 0, grunt), AchContext());
            t.apply(0, eventOf(AchEventType::Killed, 0, grunt), AchContext());
            left.standing[0] = 1;
            t.travelled(nameHash("x"), nameHash("y"), left);
            check(!t.has(kCleared), "one left standing");
            t.apply(0, eventOf(AchEventType::Killed, 0, grunt), AchContext());
            t.apply(0, eventOf(AchEventType::Killed, 0, grunt), AchContext());
            left.standing[0] = 0;
            t.travelled(nameHash("x"), nameHash("y"), left);
            check(t.has(kCleared), "none standing");
        }

        // Deaths, a tripmine, two items.
        {
            AchievementTracker t(kSet);
            t.died(nameHash("a1"), kDmgBlast | kDmgKilled);
            check(t.has(kAnyDeath) && !t.has(kFall), "a death, not a fall");
            t.died(nameHash("a2"), kDmgFall | kDmgKilled);
            check(!t.has(kFall), "a fall elsewhere");
            t.died(nameHash("a1"), kDmgFall | kDmgKilled);
            check(t.has(kFall), "a fall there");
            t.apply(0, eventOf(AchEventType::Tripped, 0), AchContext());
            check(t.has(kTripped), "a mine of theirs");
            t.apply(0, eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::Helmet)), AchContext());
            check(!t.has(kBoth), "the helmet alone");
            t.apply(0, eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::ArmorVest)), AchContext());
            check(t.has(kBoth), "and the vest");
        }
    }

    // ------------------------------------------------------ Opposing Force

    void testOpfor()
    {
        const AchSet &set = kOpforAchievements;
        testSetTable(set, "Opposing Force");
        check(set.count == 17 && kAchOpforInfos[kAchOfOneShot].goal == 15, "the guide's 17; fifteen heads");
        check(std::memcmp(set.magic, kHalfLifeAchievements.magic, 4) != 0, "a file of its own");
        auto kill = [](AchievementTracker &t, ActorKind kind, std::uint8_t flags, std::uint8_t weapon = 0)
        {
            AchContext context;
            context.weapon = weapon;
            t.apply(0, eventOf(AchEventType::Killed, 0, static_cast<std::uint8_t>(kind), flags), context);
        };
        {
            AchievementTracker t(set);
            kill(t, ActorKind::Scientist, kAchByPlayer | kAchClub, kWeaponCrowbar);
            check(!t.has(kAchOfWrench), "a scientist, but not with the wrench");
            kill(t, ActorKind::Scientist, kAchByPlayer | kAchClub, kWeaponPipeWrench);
            check(t.has(kAchOfWrench), "a scientist with the wrench");
            kill(t, ActorKind::GruntAlly, 0);
            check(!t.has(kAchOfOpposingForce), "a marine, not by the player");
            kill(t, ActorKind::TorchAlly, kAchByPlayer);
            check(t.has(kAchOfOpposingForce), "a marine by the player");
            kill(t, ActorKind::GeneWorm, 0);
            check(t.has(kAchOfForgottenHero), "the Gene Worm, however");
            for (int i = 0; i < 14; ++i)
                kill(t, ActorKind::Grunt, kAchByPlayer | kAchHead, kWeaponEagle);
            kill(t, ActorKind::Grunt, kAchByPlayer | kAchHead, kWeaponGlock);
            check(t.progress(kAchOfOneShot) == 14 && !t.has(kAchOfOneShot), "fourteen with the Eagle");
            kill(t, ActorKind::MaleAssassin, kAchByPlayer | kAchHead, kWeaponEagle);
            check(t.has(kAchOfOneShot), "fifteen");
            t.apply(0, eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::M249)), AchContext());
            t.apply(0, eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::Sniper)), AchContext());
            check(t.has(kAchOfUnstoppable) && t.has(kAchOfDeathFromAbove), "the M249 and the sniper rifle");
            t.apply(0, eventOf(AchEventType::Tripped, 0), AchContext());
            check(t.has(kAchOfBlueLaser), "a tripmine of the player's");
        }
        {
            // Every alien kind but the bosses.
            AchievementTracker t(set);
            int kinds = 0;
            for (int k = 0; k < static_cast<int>(ActorKind::Count); ++k)
                if (achof::kAliens >> k & 1u)
                {
                    check(!t.has(kAchOfAlienKiller), "not before the last kind");
                    kill(t, static_cast<ActorKind>(k), kAchByPlayer);
                    ++kinds;
                }
            check(kinds == 15 && t.has(kAchOfAlienKiller), "one of each of the fifteen");
        }
        {
            // The chapters: We Are Not Alone, Freeman's portal, the game's
            // end in time, a chapter with no ally dead.
            AchievementTracker t(set);
            AchJourney journey;
            journey.playMs = 100 * 60000;
            t.entered(false, true, false);
            t.travelled(nameHash("of2a6"), nameHash("of3a1"), journey);
            check(t.has(kAchOfGoodShepherd), "a chapter played through with no ally dead");
            t.travelled(nameHash("of3a1"), nameHash("of3a1b"), journey);
            check(t.has(kAchOfFollowFreeman), "Freeman's portal");
            t.travelled(nameHash("of3a2"), nameHash("of3a4"), journey);
            check(!t.has(kAchOfNotAlone), "not by a chapter's end");
            t.apply(0, eventOf(AchEventType::Displaced, 0), AchContext());
            check(t.has(kAchOfNotAlone), "sent away by the displacer");
            t.travelled(nameHash("of6a5"), nameHash("of7a0"), journey);
            check(t.has(kAchOfInAndOut), "the end within two hours");
            AchievementTracker slow(set);
            journey.playMs = 121 * 60000;
            slow.travelled(nameHash("of6a5"), nameHash("of7a0"), journey);
            check(!slow.has(kAchOfInAndOut), "not in two hours and one minute");
        }
        {
            // Otis kept alive; the Black Ops all killed; every ally killed.
            AchievementTracker t(set);
            AchJourney journey;
            t.entered(false, false, false);
            t.travelled(nameHash("of1a5b"), nameHash("of1a6"), journey);
            check(!t.has(kAchOfOneAndOnly), "Otis dead");
            journey.alive = 1;
            t.travelled(nameHash("of1a5b"), nameHash("of1a6"), journey);
            check(t.has(kAchOfOneAndOnly), "Otis alive");
            journey.alive = 0;
            for (int i = 0; i < 5; ++i)
                kill(t, i % 2 ? ActorKind::Assassin : ActorKind::MaleAssassin, 0);
            for (int i = 0; i < 4; ++i)
                kill(t, ActorKind::Scientist, kAchByPlayer);
            t.travelled(nameHash("x"), nameHash("y"), journey);
            check(t.has(kAchOfFriendlyFire) && t.has(kAchOfBadShepherd), "five Black Ops, four allies");
        }
    }

    // ---------------------------------------------------------- Blue Shift

    void testShift()
    {
        const AchSet &set = kShiftAchievements;
        testSetTable(set, "Blue Shift");
        check(set.count == 19, "RetroAchievements' 22 but three");
        check(std::memcmp(set.magic, kHalfLifeAchievements.magic, 4) != 0 &&
                  std::memcmp(set.magic, kOpforAchievements.magic, 4) != 0,
              "a file of its own");
        const std::uint32_t canal2 = nameHash("ba_canal2"), yard1 = nameHash("ba_yard1");
        AchJourney easy, hard;
        hard.hard = true;
        {
            // Duty Calls: on any skill; on Hard from its start; and without
            // the crowbar, unless a save was loaded in it.
            AchievementTracker t(set);
            t.entered(false, true, false);
            t.travelled(nameHash("ba_elevator"), nameHash("ba_canal1"), easy);
            check(t.has(kAchBsRiseAndShine), "Insecurity's end");
            t.travelled(canal2, yard1, hard);
            check(t.has(kAchBsWorkingOvertime) && !t.has(kAchBsGraveyardShift), "Duty Calls begun on Easy");
            AchievementTracker h(set);
            h.entered(false, true, true);
            h.travelled(nameHash("ba_elevator"), nameHash("ba_canal1"), hard);
            h.used(kWeaponGlock);
            h.travelled(canal2, yard1, hard);
            check(h.has(kAchBsGraveyardShift) && h.has(kAchBsGuyWithTheGuns), "on Hard, no crowbar");
            AchievementTracker c(set);
            c.entered(false, true, true);
            c.travelled(nameHash("ba_elevator"), nameHash("ba_canal1"), hard);
            c.used(kWeaponCrowbar);
            c.travelled(canal2, yard1, hard);
            check(c.has(kAchBsGraveyardShift) && !c.has(kAchBsGuyWithTheGuns), "the crowbar swung");
            AchievementTracker l(set);
            l.entered(false, true, true);
            l.travelled(nameHash("ba_elevator"), nameHash("ba_canal1"), hard);
            l.entered(true, false, true);
            l.travelled(canal2, yard1, hard);
            check(l.has(kAchBsGraveyardShift) && !l.has(kAchBsGuyWithTheGuns), "a save loaded in it");
        }
        {
            // The game's end: on Hard, and within the hour.
            AchievementTracker t(set);
            t.entered(false, true, true);
            t.travelled(nameHash("ba_power1"), nameHash("ba_teleport2"), hard);
            AchJourney late = hard;
            late.playMs = 61 * 60000;
            t.travelled(nameHash("ba_teleport2"), nameHash("ba_outro"), late);
            check(t.has(kAchBsClockingOut) && t.has(kAchBsOnlyFreeMen) && !t.has(kAchBsBeer), "on Hard, late");
            AchievementTracker q(set);
            q.entered(false, true, true);
            AchJourney quick = hard;
            quick.playMs = 59 * 60000;
            q.travelled(nameHash("ba_teleport2"), nameHash("ba_outro"), quick);
            check(q.has(kAchBsBeer), "on Hard, within the hour");
            AchievementTracker e(set);
            e.entered(false, true, false);
            e.travelled(nameHash("ba_teleport2"), nameHash("ba_outro"), easy);
            check(e.has(kAchBsClockingOut) && !e.has(kAchBsOnlyFreeMen) && !e.has(kAchBsBeer), "on Easy");
        }
        {
            AchievementTracker t(set);
            t.died(nameHash("ba_security2"), kDmgFall | kDmgKilled);
            check(!t.has(kAchBsInjuryLawyers), "a fall in the second map");
            t.died(nameHash("ba_security1"), kDmgFall | kDmgKilled);
            check(t.has(kAchBsInjuryLawyers), "a fall in the first");
            t.apply(nameHash("ba_maint"), eventOf(AchEventType::Fired, nameHash("reload_game")), AchContext());
            check(t.has(kAchBsDischarged), "GAME OVER");
            t.apply(0, eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::Glock)), AchContext());
            t.apply(0, eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::ArmorVest)), AchContext());
            check(t.has(kAchBsStandardIssue) && !t.has(kAchBsNoHevSuit), "the pistol, the vest alone");
            t.apply(0, eventOf(AchEventType::Picked, 0, static_cast<std::uint8_t>(ItemKind::Helmet)), AchContext());
            check(t.has(kAchBsNoHevSuit), "and the helmet");
        }
    }
} // namespace

int main()
{
    testTable();
    testFile();
    testUnlock();
    testChapters();
    testFired();
    testKills();
    testOthers();
    testRules();
    testSetTable(kHalfLifeAchievements, "Half-Life");
    testOpfor();
    testShift();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || dir[0] == '\0')
    {
        std::printf("test_achievements: HLDS_VALVE_DIR not set, the maps were not looked at\n");
    }
    else
    {
        testMaps(dir);
        testReports(dir);
        const std::filesystem::path gearbox = std::filesystem::path(dir) / ".." / "gearbox" / "maps";
        if (std::filesystem::is_directory(gearbox))
            testSetMaps(kOpforAchievements, gearbox, "Opposing Force");
        else
            std::printf("test_achievements: no gearbox folder beside it, Opposing Force's maps not looked at\n");
        const std::filesystem::path bshift = std::filesystem::path(dir) / ".." / "bshift" / "maps";
        if (std::filesystem::is_directory(bshift))
            testSetMaps(kShiftAchievements, bshift, "Blue Shift");
        else
            std::printf("test_achievements: no bshift folder beside it, Blue Shift's maps not looked at\n");
    }
    if (g_failures == 0)
        std::printf("test_achievements: ok\n");
    return g_failures == 0 ? 0 : 1;
}
