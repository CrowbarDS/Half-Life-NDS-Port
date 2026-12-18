#pragma once

// Whether this program does all the game does (fullGuest()).
//
// Half-Life's Download Play child (HLDS_CHILD) is sent to a DS as well as to
// a DSi, and on a DS it has the program's room alone for code: a DS's guest
// leaves out what the card's game draws and does beyond the game's needs
// (chrome, ripples, the long top text...). On a DSi in DSi mode (16 MB) the
// child does it all, as the card's game does: that code is DSi code
// (HL_FULL_CODE), which Download Play puts after the program, where a DS
// guest's heap begins -- so it costs a DS guest no room at all, and is only
// ever called where fullGuest() says so.
//
// Anywhere else -- the card's game, Opposing Force's child (DSi mode only),
// the converter -- fullGuest() is a constant true, and HL_FULL_CODE keeps
// the function out of its callers only (some are in ITCM).
// A shared/ header may include this one: the child's part is console code,
// and is in the child alone.

#include "HlGameBuild.hpp"

#if defined(HLDS_CHILD) && !HLDS_WITH(OPFOR)
#include <nds/ndstypes.h>
/// A function a DS guest never calls (behind fullGuest()), out of a DS
/// guest's room; never folded into a caller that is not. Only in a source
/// file, not in a header's inline function.
#define HL_FULL_CODE TWL_CODE __attribute__((noinline))
/// Such a function in a header (inline: each program keeps one copy), and
/// a table only such functions read: likewise.
#define HL_FULL_INLINE TWL_CODE __attribute__((noinline))
#define HL_FULL_RODATA __attribute__((section(".twl.rodata." __FILE__ "." LIBNDS_STRINGIFY(__LINE__))))
/// What such a function calls, copied into it: none of it a DS guest's.
#define HL_FULL_FLAT __attribute__((flatten))
/// Data such a function alone uses, likewise.
#define HL_FULL_BSS TWL_BSS
namespace hldata
{
    /// Set at start-up (Global::Init): this child runs in DSi mode, its DSi
    /// code with it.
    extern bool gFullGuest;
    inline bool fullGuest()
    {
        return gFullGuest;
    }
} // namespace hldata
#else
#define HL_FULL_CODE __attribute__((noinline))
#define HL_FULL_INLINE
#define HL_FULL_RODATA
#define HL_FULL_FLAT
#define HL_FULL_BSS
namespace hldata
{
    inline constexpr bool fullGuest()
    {
        return true;
    }
} // namespace hldata
#endif
