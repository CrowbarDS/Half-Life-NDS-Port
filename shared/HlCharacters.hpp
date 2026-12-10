#pragma once

// Who a player may be seen as (NetProfile::model, Settings::playerModel). The
// first is the game's player in the suit, which every multiplayer map has;
// the rest are in the common archive (chr/<name>.hmd, chr/<name>.htx), for a
// console with the game. (Not the game's ivan, bbbbarney and skeleton: their
// skins are in several pieces, and a player's colours would not go over them.)
// Each game has its own, as many of them: Opposing Force's are its folder's,
// Shephard first (not its Capture the Flag ones, which are its teams').

#include <cstdint>

#include "HlGame.hpp"

namespace hldata
{
    inline constexpr int kCharacterCount = 11;
    inline constexpr const char *kCharacterFiles[kCharacterCount] = {
        "gordon", "barney", "gina", "gman", "helmet", "hgrunt", "recon", "robo", "scientist", "tmcm", "zombie"};
    inline constexpr const char *kCharacterNames[kCharacterCount] = {
        "HEV suit", "Barney", "Gina", "G-Man", "Helmet", "Soldier", "Recon", "Robo", "Scientist", "Tmcm", "Zombie"};
    inline constexpr const char *kOpForCharacterFiles[kCharacterCount] = {
        "shephard", "beret", "cl_suit", "drill", "fassn", "grunt", "massn", "otis", "recruit", "tower", "zombie"};
    inline constexpr const char *kOpForCharacterNames[kCharacterCount] = {
        "Shephard", "Beret", "Cleansuit", "Drill", "Assassin F", "Grunt", "Assassin", "Otis", "Recruit", "Tower", "Zombie"};
#if HLDS_WITH(OPFOR)
    /// Opposing Force's Capture the Flag characters that no profile
    /// chooses: who its teams are seen as besides those that one may
    /// (characters kCharacterCount on).
    inline constexpr int kOpForTeamCharacterCount = 4;
    inline constexpr const char *kOpForTeamCharacterFiles[kOpForTeamCharacterCount] = {"ctf_barney", "ctf_gina",
                                                                                      "ctf_gordon", "ctf_scientist"};
    /// Each team's characters, as the game lists them: Black Mesa's
    /// (ctf_barney, cl_suit, ctf_gina, ctf_gordon, otis, ctf_scientist) and
    /// Opposing Force's (beret, drill, grunt, recruit, Shephard, tower).
    inline constexpr int kCtfTeamCharacterCount = 6;
    inline constexpr std::uint8_t kCtfTeamCharacters[2][kCtfTeamCharacterCount] = {{11, 2, 12, 13, 7, 14},
                                                                                   {1, 3, 5, 8, 0, 9}};
    /// Who a player who chose `chosen` is seen as on `team` (1, 2): their
    /// choice if it is the team's, else the team's at its place in the
    /// list, taken round. With no team, their choice.
    inline int ctfCharacter(int chosen, int team)
    {
        if (team != 1 && team != 2)
            return chosen;
        const std::uint8_t *list = kCtfTeamCharacters[team - 1];
        for (int n = 0; n < kCtfTeamCharacterCount; ++n)
        {
            if (list[n] == chosen)
                return chosen;
        }
        return list[(chosen < 0 ? 0 : chosen) % kCtfTeamCharacterCount];
    }
#endif
    /// How many characters the game being played has: those a profile
    /// chooses from, and Opposing Force's teams' own after them.
    inline int characterTotal()
    {
#if HLDS_WITH(OPFOR)
        if (activeGame == kGameOpFor)
            return kCharacterCount + kOpForTeamCharacterCount;
#endif
        return kCharacterCount;
    }
    /// Character `c`'s file name (models/player/<name>/<name>.mdl), and its
    /// name as the profile shows it, in the game being played. (Opposing
    /// Force's only in a program with that game.)
    inline const char *characterFile(int c)
    {
#if HLDS_WITH(OPFOR)
        if (activeGame == kGameOpFor)
            return c >= kCharacterCount ? kOpForTeamCharacterFiles[c - kCharacterCount] : kOpForCharacterFiles[c];
#endif
        return kCharacterFiles[c];
    }
    inline const char *characterName(int c)
    {
#if HLDS_WITH(OPFOR)
        if (activeGame == kGameOpFor)
            return kOpForCharacterNames[c];
#endif
        return kCharacterNames[c];
    }
    /// A player's skin at its finest, where the memory is there (a DSi): as
    /// wide as the plain ones', twice as tall a share of what video memory has.
    inline constexpr int kFinePlayerSkinTexels = 256 * 128;
    /// How many besides the suit a match has in memory at once.
    inline constexpr int kCharacterSlots = 4;
} // namespace hldata
