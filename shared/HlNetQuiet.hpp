// The host's watch on players it no longer hears: a console switched off, out
// of range, or whose network dropped. The radio can go on calling it joined
// for a long time; the others would see its player standing there, and the
// stream of events would wait for it. Used by NetGame::hostLinks.
#pragma once

#include <cstdint>

namespace hldata
{
    /// How long a silence may last, in vblanks (60 a second), before each
    /// step. `gone` is `settling` for the first half minute after a player has
    /// come, or the match has begun: it has files to read yet.
    struct NetQuietTimes
    {
        std::uint32_t say;      ///< everyone is told ("NAME: no signal")
        std::uint32_t out;      ///< its body leaves the world, and nothing waits for it (from `gone` up: never)
        std::uint32_t gone;     ///< it is let go
        std::uint32_t settling;
    };
    inline constexpr std::uint32_t kNetQuietNever = 0xFFFFFFFFu;
    /// A match by local wireless: let go soon, as its place is kept for it and
    /// it comes back by itself.
    inline constexpr NetQuietTimes kNetQuietLocal = {3 * 60, kNetQuietNever, 5 * 60, 10 * 60};
    /// ... of a console sent the game, which has no place kept: it is only
    /// taken out of the world first.
    inline constexpr NetQuietTimes kNetQuietGuest = {3 * 60, 5 * 60, 10 * 60, 10 * 60};
    /// Online, one let go does not come back to its place: it is only taken
    /// out of the world first, while its console joins its network again and
    /// takes its session up -- which it tries for a minute.
    inline constexpr std::uint32_t kNetQuietRejoin = 65 * 60;
    inline constexpr NetQuietTimes kNetQuietOnline = {3 * 60, 5 * 60, kNetQuietRejoin, kNetQuietRejoin};
    /// In the host's lobby.
    inline constexpr NetQuietTimes kNetQuietLobby = {3 * 60, kNetQuietNever, 10 * 60, 30 * 60};
    inline constexpr NetQuietTimes kNetQuietLobbyOnline = {3 * 60, kNetQuietNever, kNetQuietRejoin, kNetQuietRejoin};
    /// Come back in a match, its map to load.
    inline constexpr NetQuietTimes kNetQuietLoading = {kNetQuietNever, kNetQuietNever, 90 * 60, 90 * 60};
    /// How long a player is "just come".
    inline constexpr std::uint32_t kNetQuietSettle = 30 * 60;

    /// What a player's silence has come to, this time it was looked at.
    enum class NetQuiet : std::uint8_t
    {
        None,     ///< nothing new
        Silent,   ///< past `say`
        Out,      ///< past `out`
        Gone,     ///< past `gone` (said each time until it is let go)
        Back,     ///< heard again after Silent
        Returned, ///< heard again after Out: it missed what was said meanwhile
    };

    /// One player's.
    struct NetQuietWatch
    {
        std::uint32_t heardAt = 0; ///< when it was last heard (or was not counted)
        std::uint32_t since = 0;   ///< when it came
        bool silent = false, out = false;

        /// It has just come, or is not to be counted now.
        void reset(std::uint32_t now)
        {
            heardAt = since = now;
            silent = out = false;
        }
        void heard(std::uint32_t now) { heardAt = now; }
        /// This console was busy itself for `time`, until `now`: it could
        /// hear nobody.
        void excuse(std::uint32_t now, std::uint32_t time)
        {
            heardAt = time < now - heardAt ? heardAt + time : now;
        }

        NetQuiet step(std::uint32_t now, const NetQuietTimes &times)
        {
            const std::uint32_t quiet = now - heardAt;
            if (quiet >= (now - since < kNetQuietSettle ? times.settling : times.gone))
                return NetQuiet::Gone;
            if (quiet < times.say)
            {
                const NetQuiet was = out ? NetQuiet::Returned : (silent ? NetQuiet::Back : NetQuiet::None);
                silent = out = false;
                return was;
            }
            if (quiet >= times.out && !out)
            {
                silent = out = true;
                return NetQuiet::Out;
            }
            if (!silent)
            {
                silent = true;
                return NetQuiet::Silent;
            }
            return NetQuiet::None;
        }
    };
} // namespace hldata
