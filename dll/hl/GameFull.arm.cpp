// The game's rules a DS guest leaves out (HlFullGuest.hpp's HL_FULL_PART and
// HL_FULL_APART): in Half-Life's Download Play child, their bodies are here
// alone, out of Game.arm.cpp (where they are only declared), so that this
// DSi code does not change how the DS code there is inlined. Anywhere else
// they are in their callers, and this file is empty.

#include "HlGameBuild.hpp"

#if defined(HLDS_CHILD) && !HLDS_WITH(OPFOR)
// (Before HlFullGuest.hpp, which every header below includes.)
#define HL_FULL_BODIES 1

#include "game/Game.hpp"

#include "HlSaveState.hpp"
#include "HlVisitorCarry.hpp"
#include "HlWalk.hpp"
#endif
