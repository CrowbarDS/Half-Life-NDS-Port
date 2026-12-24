#pragma once

// Several games in one process, joined by a link that loses frames: what the
// tests of a match between consoles are played with.

#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "HlNet.hpp"
#include "HlNetGame.hpp"
#include "TestGame.hpp"

namespace hldstest
{
    using namespace hldata;

    // (A match's exchanges, which the console keeps only while there is a match:
    // here each match its own, kept as long as the tests run.)
    inline NetLinks &testLinks()
    {
        static std::deque<NetLinks> kept;
        return kept.emplace_back();
    }

    inline std::uint32_t g_seed = 2024;
    inline std::uint32_t rnd()
    {
        g_seed = g_seed * 1664525u + 1013904223u;
        return g_seed >> 8;
    }

    /// The air: a frame put in comes out some frames later, or not at all.
    struct Air
    {
        int lossPercent = 20;
        int mostDelay = 5;
        struct Frame
        {
            int due;
            std::vector<std::uint8_t> bytes;
        };
        std::deque<Frame> flying;
        int now = 0;
        void send(const std::uint8_t *bytes, int size)
        {
            if (size <= 0 || static_cast<int>(rnd() % 100) < lossPercent)
                return;
            flying.push_back({now + 1 + static_cast<int>(rnd() % (mostDelay + 1)),
                              std::vector<std::uint8_t>(bytes, bytes + size)});
        }
        /// The frames that land this tick, oldest first (a later one may
        /// overtake an earlier: the radio does not do that, but nothing
        /// here may depend on it).
        std::vector<std::vector<std::uint8_t>> land()
        {
            std::vector<std::vector<std::uint8_t>> out;
            for (auto it = flying.begin(); it != flying.end();)
            {
                if (it->due <= now)
                {
                    out.push_back(std::move(it->bytes));
                    it = flying.erase(it);
                }
                else
                    ++it;
            }
            return out;
        }
    };

    /// One console: a whole game of its own, and its account of the match.
    struct Console
    {
        std::unique_ptr<Game> game;
        std::unique_ptr<NetMatch> match = std::make_unique<NetMatch>();
        std::vector<NetSpawn> spawns;
        std::uint32_t did = 0; ///< what its player's weapon did this tick, as weaponsTick would say
        int model = -1;
        bool gone = false;

        Game &g() { return *game; }
        PlayerState &player() { return game->player; }
        ActorState &other(int p) { return game->actorStates[match->firstActor + p]; }
    };

    inline std::unique_ptr<Console> console(const char *dir, const char *map, NetMatch::Role role, int me, const char *name)
    {
        auto c = std::make_unique<Console>();
        c->game = std::make_unique<Game>();
        std::string error;
        if (!c->game->bsp.load(std::string(dir) + "/maps/" + map + ".bsp", error))
        {
            check(false, (std::string(dir) + "/maps/" + map + ".bsp loads").c_str());
            return nullptr;
        }
        finish(*c->game, nullptr, dir);
        const LevelView &v = c->game->view;
        for (std::uint32_t e = 0; e < v.entityCount; ++e)
        {
            if (v.entities[e].classId != static_cast<std::uint16_t>(EntityClass::InfoPlayerDeathmatch))
                continue;
            NetSpawn spawn;
            for (int i = 0; i < 3; ++i)
                spawn.pos[i] = v.entities[e].origin[i];
            spawn.yaw = v.entities[e].angles[1];
            spawn.team = kNetSpawnAny;
            c->spawns.push_back(spawn);
        }
        // (Capture the Flag's own, as NetGame::mapLoaded has them.)
        for (std::uint32_t e = 0; e < v.entityCount; ++e)
        {
            if (v.entities[e].classId != static_cast<std::uint16_t>(EntityClass::CtfSpawn))
                continue;
            NetSpawn spawn;
            for (int i = 0; i < 3; ++i)
                spawn.pos[i] = v.entities[e].origin[i];
            spawn.yaw = v.entities[e].angles[1];
            spawn.team = static_cast<std::uint8_t>(v.entities[e].flags <= 2 ? v.entities[e].flags : 0);
            c->spawns.push_back(spawn);
        }
        int model = -1;
        for (std::uint32_t m = 0; m < v.modelRefCount; ++m)
            if (std::strcmp(v.modelRefs[m].name, "player") == 0)
                model = static_cast<int>(m);
        netBegin(*c->match, testLinks(), role, static_cast<std::uint16_t>(500 + me), name);
        c->model = model;
        if (role == NetMatch::Role::Host)
            netStart(*c->match, c->game->logic, c->game->player, static_cast<int>(v.actorCount), model, c->spawns.data(),
                 static_cast<int>(c->spawns.size()), 77u * static_cast<unsigned>(me + 1));
        return c;
    }

    /// Consoles (three, unless said) and the air between them.
    struct Room
    {
        int count = 3;
        /// More than four: the host's frames every other tick (NetGame's
        /// rate), each client answering what it has.
        bool halfRate = false;
        /// A client's match begins once the host has said which player it
        /// is; or, as on a console, when it is told to (startAll).
        bool startWhenPlaced = true;
        std::unique_ptr<Console> c[kNetPlayers];
        Air down[kNetPlayers], up[kNetPlayers];
        int now = 0;

        void tick(int ms = 33)
        {
            ++now;
            for (int n = 0; n < count; ++n)
            {
                if (c[n]->gone)
                    continue;
                Game &g = c[n]->g();
                g.player.onGround = true; // (nobody is walking: they stand where they are put)
                logicTick(g.logic, g.player, ms);
                monstersTick(g.logic, g.player, ms);
                // (A client's match begins when the host has said which player it is.)
                if (startWhenPlaced && !c[n]->match->playing && netPlaced(*c[n]->match))
                    netStart(*c[n]->match, g.logic, g.player, static_cast<int>(g.view.actorCount), c[n]->model,
                             c[n]->spawns.data(), static_cast<int>(c[n]->spawns.size()), 77u * static_cast<unsigned>(n + 1));
                netTick(*c[n]->match, g.logic, g.player, static_cast<std::uint16_t>(n * 1000), 0, c[n]->did, false, ms);
                c[n]->did = 0;
                g.heard.count = 0;
                g.player.hurt = 0;
            }
            std::uint8_t frame[kNetCmdBytes];
            const int size = halfRate && (now & 1) ? 0 : netWrite(*c[0]->match, frame);
            for (int n = 1; n < count; ++n)
            {
                down[n].now = up[n].now = now;
                if (c[n]->gone)
                    continue;
                down[n].send(frame, size);
                for (const auto &bytes : down[n].land())
                    netRead(*c[n]->match, bytes.data(), static_cast<int>(bytes.size()));
                std::uint8_t reply[kNetReplyBytes];
                up[n].send(reply, netWrite(*c[n]->match, reply));
                for (const auto &bytes : up[n].land())
                    netRead(*c[0]->match, bytes.data(), static_cast<int>(bytes.size()), n);
            }
        }
        void run(int ticks)
        {
            for (int n = 0; n < ticks; ++n)
                tick();
        }
        /// Every console's match begins (the host's again: with the rules
        /// as they are now).
        void startAll()
        {
            for (int n = 0; n < count; ++n)
            {
                Game &g = c[n]->g();
                netStart(*c[n]->match, g.logic, g.player, static_cast<int>(g.view.actorCount), c[n]->model,
                         c[n]->spawns.data(), static_cast<int>(c[n]->spawns.size()), 77u * static_cast<unsigned>(n + 1));
            }
        }
    };
} // namespace hldstest
