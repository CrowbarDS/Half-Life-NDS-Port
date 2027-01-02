#pragma once

// A home menu that opens over the waiting game (Porchlight, on a DSi: POWER
// tapped). It stops both processors where they are, shows itself, and lets
// the game go on. What it needs of the sound it can only borrow as the
// console leaves it -- 32 kHz, all of the speakers the ordinary channels',
// the DSP free -- and with the high quality or the enhanced rooms none of
// that is so: it was silent over the game.
//
// So it says so first. Its loader finds the block below in the program, by
// its tag, and when it is about to stop the game, `ask` is no longer 0; the
// game puts away what it has of that and sets `answer`. The menu waits some
// pictures for it, no longer. Back in the game `ask` is 0 again, and the game
// clears its answer and takes its sound up again. (Nobody writes there:
// nothing ever happens.)

#ifndef HLDS_CHILD
namespace hlrt::homepause
{
    /// Once a pass, between passes.
    void frame();
} // namespace hlrt::homepause
#endif
