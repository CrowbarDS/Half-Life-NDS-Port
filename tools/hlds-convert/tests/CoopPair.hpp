#pragma once
// Two consoles in one Decay mission, joined as they are in a game: for the
// tests of what each shows the other, and of the missions themselves.

#include <cstdint>
#include <memory>
#include <string>

#include "HlCoopSync.hpp"
#include "NetHarness.hpp"
#include "TestGame.hpp"

namespace hldstest
{
    using namespace hldata;

    inline void put(PlayerState &player, const fx *at)
    {
        for (int k = 0; k < 3; ++k)
        {
            player.origin[k] = at[k];
            player.velocity[k] = 0;
        }
        player.onGround = true;
    }

    /// Two consoles, each with the map, joined as they are in a game: every
    /// frame and event through the match's own code (HlNetGame.hpp).
    struct Pair
    {
        std::unique_ptr<Console> c[2];
        CoopGame coop[2];
        Globals globals[2];
        Air down, up;
        int now = 0;
        std::int64_t bytes = 0;
        int most = 0, frames = 0;

        bool load(const std::string &decay, const char *map, int loss)
        {
            down.lossPercent = up.lossPercent = loss;
            down.mostDelay = up.mostDelay = 1;
            for (int n = 0; n < 2; ++n)
            {
                c[n] = console(decay.c_str(), map, NetMatch::Role::Client, n, n == 0 ? "Gina" : "Colette");
                if (c[n] == nullptr || !c[n]->g().ok)
                    return false;
                const LevelView &v = c[n]->g().view;
                for (std::uint32_t e = 0; e < v.entityCount; ++e)
                {
                    if (v.entities[e].classId != static_cast<std::uint16_t>(EntityClass::InfoPlayerStart))
                        continue;
                    NetSpawn spawn;
                    for (int k = 0; k < 3; ++k)
                        spawn.pos[k] = v.entities[e].origin[k];
                    spawn.yaw = v.entities[e].angles[1];
                    c[n]->spawns.push_back(spawn);
                }
                for (std::uint32_t m = 0; m < v.modelRefCount && c[n]->model < 0; ++m)
                    if (std::strcmp(v.modelRefs[m].name, "player") == 0)
                        c[n]->model = static_cast<int>(m);
            }
            netBegin(*c[0]->match, testLinks(), NetMatch::Role::Host, 0, "Gina");
            if (swapped)
                c[0]->match->rules.flags |= kRuleSwapped;
            netHostJoin(c[0]->match->host(), 1);
            return true;
        }
        void begin(int n)
        {
            Game &g = c[n]->g();
            c[n]->match->coop = &coop[n];
            netStart(*c[n]->match, g.logic, g.player, static_cast<int>(g.view.actorCount), c[n]->model < 0 ? 0 : c[n]->model,
                     c[n]->spawns.data(), static_cast<int>(c[n]->spawns.size()), 77u);
        }
        bool swapped = false;                ///< (before load) the host is Colette
        bool away = false;                   ///< the partner's console is not there at all
        bool cutDown = false, cutUp = false; ///< nothing gets to the partner; to the host
        bool loading = false;                ///< (the partner) linked, and its map not begun
        int steps[2] = {0, 0};               ///< each console's of the game
        void tick()
        {
            ++now;
            for (int n = 0; n < (away ? 1 : 2); ++n)
            {
                Game &g = c[n]->g();
                if (!coopHeld(*c[n]->match))
                {
                    logicTick(g.logic, g.player, 33);
                    g.logic.viewTurn = 0;
                    monstersTick(g.logic, g.player, 33);
                    ++steps[n];
                }
                if (n == 1 && !c[1]->match->playing && netPlaced(*c[1]->match) && !loading)
                    begin(1);
                netTick(*c[n]->match, g.logic, g.player, 0, 0, c[n]->did, false, 33);
                c[n]->did = 0;
                g.drain();
                g.player.hurt = 0;
            }
            std::uint8_t frame[kNetCmdBytes];
            const int size = netWrite(*c[0]->match, frame);
            bytes += size;
            most = size > most ? size : most;
            ++frames;
            down.now = up.now = now;
            if (away)
            {
                down.land(), up.land();
                return;
            }
            if (!cutDown)
                down.send(frame, size);
            for (const auto &heard : down.land())
                netRead(*c[1]->match, heard.data(), static_cast<int>(heard.size()));
            std::uint8_t reply[kNetReplyBytes];
            const int answer = netWrite(*c[1]->match, reply, 200);
            if (!cutUp)
                up.send(reply, answer);
            for (const auto &heard : up.land())
                netRead(*c[0]->match, heard.data(), static_cast<int>(heard.size()), 1);
        }
    };
} // namespace hldstest
