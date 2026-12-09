#pragma once

// Who a player may be seen as (NetProfile::model, Settings::playerModel). The
// first is the game's player in the suit, which every multiplayer map has;
// the rest are in the common archive (chr/<name>.hmd, chr/<name>.htx), for a
// console with the game. (Not the game's ivan, bbbbarney and skeleton: their
// skins are in several pieces, and a player's colours would not go over them.)
// Each game has its own, as many of them: Opposing Force's are its folder's,
// Shephard first (not its Capture the Flag ones, which are its teams').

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
    /// Character `c`'s file name (models/player/<name>/<name>.mdl), and its
    /// name as the profile shows it, in the game being played. (Opposing
    /// Force's only in a program with that game.)
    inline const char *characterFile(int c)
    {
#if HLDS_WITH(OPFOR)
        if (activeGame == kGameOpFor)
            return kOpForCharacterFiles[c];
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
