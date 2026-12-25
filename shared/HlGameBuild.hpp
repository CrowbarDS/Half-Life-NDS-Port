#pragma once

// Which games a program is built for (build.py: one ROM a game).
//
// A console's program plays one game: HLDS_GAME, its GameId (HlGame.hpp:
// 0 Half-Life, 1 Blue Shift, 2 Opposing Force, 3 They Hunger, 4 Decay), given by build.py to the
// program, its families and its online library alike. The Download Play
// children are Half-Life's (child/: HLDS_GAME 0 unless given) and Opposing
// Force's (roms/gearbox/child/). The converter and the host suites are
// built for every game.
//
// Code of one game's only is under its flag:
//
//     #if HLDS_WITH(OPFOR)
//     ...
//     #endif
//
// Always so, as a call: a file that forgot this header fails to compile
// ("missing binary operator") rather than reading the flag as 0.
//
// HALFLIFE, SHIFT, OPFOR, HUNGER, DECAY: the game's own code. NET: matches between
// consoles, Download Play, online play: Half-Life's and Opposing Force's;
// and Decay's missions, played by two consoles (HlCoop.hpp).
// ACHIEVEMENTS: every game's that has a set (HlAchievements.hpp: achSet),
// not They Hunger's nor Decay's, nor a Download Play child's, which has no card to keep
// them on.
//
// Preprocessor only, and includes nothing: any header may include it.

#if defined(HLDS_CHILD) && !defined(HLDS_GAME)
#define HLDS_GAME 0
#endif

#ifdef HLDS_GAME
#define HLDS_WITH_HALFLIFE (HLDS_GAME == 0)
#define HLDS_WITH_SHIFT (HLDS_GAME == 1)
#define HLDS_WITH_OPFOR (HLDS_GAME == 2)
#define HLDS_WITH_HUNGER (HLDS_GAME == 3)
#define HLDS_WITH_DECAY (HLDS_GAME == 4)
#define HLDS_WITH_NET (HLDS_GAME == 0 || HLDS_GAME == 2 || HLDS_GAME == 4)
#if defined(HLDS_CHILD) || HLDS_GAME == 3 || HLDS_GAME == 4
#define HLDS_WITH_ACHIEVEMENTS 0
#else
#define HLDS_WITH_ACHIEVEMENTS 1
#endif
#else
#define HLDS_WITH_HALFLIFE 1
#define HLDS_WITH_SHIFT 1
#define HLDS_WITH_OPFOR 1
#define HLDS_WITH_HUNGER 1
#define HLDS_WITH_DECAY 1
#define HLDS_WITH_NET 1
#define HLDS_WITH_ACHIEVEMENTS 1
#endif

#define HLDS_WITH(f) HLDS_WITH_##f
