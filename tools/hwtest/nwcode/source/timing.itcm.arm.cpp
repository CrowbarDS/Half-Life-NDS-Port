// The timed call, in ITCM (all of a file named *.itcm* goes there): from the
// timer's start to its stop, the only code fetched from memory is the code
// timed. (libnds's cpuStartTiming and cpuEndTiming are in main RAM: with the
// instruction cache emptied for a cold run, their own misses would count.)

#include <nds.h>

#include "kernels.hpp"

std::uint32_t timedCall(CodeEntry code)
{
    TIMER_CR(0) = 0;
    TIMER_CR(1) = 0;
    TIMER_DATA(0) = 0;
    TIMER_DATA(1) = 0;
    TIMER_CR(1) = TIMER_ENABLE | TIMER_CASCADE;
    TIMER_CR(0) = TIMER_ENABLE | TIMER_DIV_1;
    code();
    TIMER_CR(0) = 0;
    return TIMER_DATA(0) | (static_cast<std::uint32_t>(TIMER_DATA(1)) << 16);
}

void emptyCode()
{
}
