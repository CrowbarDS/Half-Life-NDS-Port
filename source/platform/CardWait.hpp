#pragma once

// A build to test the card with (HLDS_CARD_TEST, build.py): what goes wrong
// on it made to happen, and written down in the card's data/cardtest.txt.

#ifdef HLDS_CARD_TEST
namespace hlrt::cardtest
{
    extern int timeouts; ///< times libnds gave the card's lock up
    extern int failReads; ///< the next reads of the card that are to fail
    /// A line for the file, with the time and those timeouts, and the lines
    /// written once the save thread is out of the card.
    void say(const char *what, int a = 0, int b = 0);
    void write();
}
#endif
