#pragma once

// What someone who only watches a match sees (netWatching): a player followed,
// from behind or through their eyes, or the map flown through. The view alone:
// their body is out of the world meanwhile (netStepOut). Not on a console sent
// the game, which never watches.

#include "HlMonsters.hpp"
#include "HlNetGame.hpp"

namespace hldata
{
    /// What whoever watches asks for this frame: where to fly (Q12, along the
    /// view, to the right, straight up), and what they touched.
    struct NetWatchInput
    {
        fx forward = 0, side = 0, up = 0;
        int pick = -1; ///< this player
        int step = 0;  ///< the one before (-1) or after (1) who is looked at
        int mode = -1; ///< another way to look (a NetWatchMode)
    };

    inline constexpr int kNetWatchBack = 96;  ///< how far behind a player (units)
    inline constexpr int kNetWatchClear = 6;  ///< ... and how far off the wall that is nearer
    inline constexpr int kNetWatchSpeed = 400; ///< flying, units a second

    struct NetWatchView
    {
        NetWatchMode mode = NetWatchMode::Behind;
        std::int8_t who = -1; ///< the player looked at (-1: nobody)
        fx pos[3] = {0, 0, 0};
        std::uint16_t yaw = 0;
        std::int32_t pitch = 0; ///< (65536 to the circle)

        /// Whom there is to look at: a player with a body in the map.
        static bool seen(const NetMatch &match, const LogicWorld &w, int p)
        {
            return p != match.me && netPlays(match, p) && match.firstActor >= 0 && w.actors != nullptr &&
                   w.actors->states[match.firstActor + p].active;
        }

        /// What it comes to: with nobody to look at, it flies.
        NetWatchMode shown() const { return who < 0 ? NetWatchMode::Free : mode; }

        /// Begins at `at` (Q12), at whoever there is.
        void begin(const fx *at, std::uint16_t yawNow)
        {
            *this = NetWatchView();
            for (int i = 0; i < 3; ++i)
                pos[i] = at[i];
            yaw = yawNow;
        }

        /// Whose eyes it is through: not to be drawn (-1: nobody's).
        int eyesOf() const { return mode == NetWatchMode::Eyes ? who : -1; }

        void step(const NetMatch &match, const LogicWorld &w, const NetWatchInput &in, int ms)
        {
            const std::int8_t was = who;
            if (who >= 0 && !seen(match, w, who))
                who = -1;
            const bool picked = in.pick >= 0 && in.pick < kNetPlayers && seen(match, w, in.pick);
            if (picked)
                who = static_cast<std::int8_t>(in.pick);
            else if (who < 0 || in.step != 0)
            {
                // (Round from the one there was.)
                const int from = was >= 0 ? was : kNetPlayers - 1, step = in.step < 0 ? kNetPlayers - 1 : 1;
                for (int n = 1; n <= kNetPlayers; ++n)
                {
                    const int p = (from + n * step) % kNetPlayers;
                    if (seen(match, w, p))
                    {
                        who = static_cast<std::int8_t>(p);
                        break;
                    }
                }
            }
            const NetWatchMode before = mode;
            if (in.mode >= 0 && in.mode < static_cast<int>(NetWatchMode::Count))
                mode = static_cast<NetWatchMode>(in.mode);
            else if (picked && mode == NetWatchMode::Free)
                mode = NetWatchMode::Behind;
            const bool change = mode != before;
            // (Out of somebody's eyes: from behind them, not from inside their head.)
            const bool out = change && mode == NetWatchMode::Free;
            if ((mode == NetWatchMode::Free && !out) || who < 0)
            {
                fly(w, in, ms);
                return;
            }
            const ActorState &body = w.actors->states[match.firstActor + who];
            const NetPlayer &heard = netPlayer(match, who);
            const bool alive = (heard.flags & kNetAlive) != 0;
            // (The model's middle is its origin; dead, near the floor.)
            const int up = !alive ? -24 : (heard.flags & kNetCrouched) != 0 ? 12 : 28;
            const fx eye[3] = {body.pos[0], body.pos[1], body.pos[2] + fxFromInt(up)};
            if (mode == NetWatchMode::Eyes)
            {
                // (Half of what is left each time, as their body glides.)
                const std::int32_t to = static_cast<std::int32_t>(heard.pitch) << 8;
                const bool whole = who != was || change;
                yaw = whole ? heard.yaw : static_cast<std::uint16_t>(yaw + static_cast<std::int16_t>(heard.yaw - yaw) / 2);
                pitch = whole ? to : pitch + (to - pitch) / 2;
                for (int i = 0; i < 3; ++i)
                    pos[i] = eye[i];
                return;
            }
            if (who != was)
            {
                yaw = heard.yaw;
                pitch = 0;
            }
            fx ahead[3], right[3];
            axes(ahead, right);
            fx to[3];
            for (int i = 0; i < 3; ++i)
                to[i] = eye[i] - ahead[i] * kNetWatchBack;
            if (out && w.world != nullptr)
            {
                // (Where there is room to fly from: their middle has it.)
                const Trace room = traceAll(*w.world, true, body.pos, to);
                for (int i = 0; i < 3; ++i)
                    pos[i] = room.startSolid || room.allSolid ? body.pos[i] : room.endPos[i];
                return;
            }
            const Trace t = w.world != nullptr ? detail::pointTrace(*w.world, eye, to) : Trace();
            const bool wall = w.world != nullptr && t.fraction < kFractionOne;
            for (int i = 0; i < 3; ++i)
                pos[i] = wall ? t.endPos[i] + ahead[i] * kNetWatchClear : to[i];
        }

    private:
        void axes(fx *ahead, fx *right) const
        {
            fx sy, cy, sp, cp;
            fxSinCos(yaw, sy, cy);
            fxSinCos(static_cast<std::uint16_t>(pitch), sp, cp);
            ahead[0] = fxMul(cp, cy);
            ahead[1] = fxMul(cp, sy);
            ahead[2] = sp;
            right[0] = sy;
            right[1] = -cy;
            right[2] = 0;
        }

        void fly(const LogicWorld &w, const NetWatchInput &in, int ms)
        {
            fx ahead[3], right[3];
            axes(ahead, right);
            const std::int32_t far = kNetWatchSpeed * ms * 4096 / 1000; // (Q12, this frame)
            fx move[3];
            for (int i = 0; i < 3; ++i)
                move[i] = fxMul(fxMul(ahead[i], in.forward) + fxMul(right[i], in.side) + (i == 2 ? in.up : 0), far);
            if (w.world == nullptr)
            {
                for (int i = 0; i < 3; ++i)
                    pos[i] += move[i];
                return;
            }
            // (Along a wall it meets; past two, it stops. Begun in one -- a
            // place it was put -- it goes on until it is out.)
            for (int n = 0; n < 3 && (move[0] | move[1] | move[2]) != 0; ++n)
            {
                fx to[3];
                for (int i = 0; i < 3; ++i)
                    to[i] = pos[i] + move[i];
                const Trace t = traceAll(*w.world, true, pos, to);
                if (t.startSolid || t.allSolid)
                {
                    for (int i = 0; i < 3; ++i)
                        pos[i] = to[i];
                    return;
                }
                std::int64_t into = 0;
                for (int i = 0; i < 3; ++i)
                {
                    move[i] = to[i] - t.endPos[i];
                    pos[i] = t.endPos[i];
                    into += static_cast<std::int64_t>(move[i]) * t.normal[i];
                }
                if (!t.hit)
                    return;
                const auto depth = static_cast<fx>(into >> 30); // (the normal is Q30)
                for (int i = 0; i < 3; ++i)
                    move[i] -= static_cast<fx>((static_cast<std::int64_t>(depth) * t.normal[i]) >> 30);
            }
        }
    };
} // namespace hldata
