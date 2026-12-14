// The kernels' copy for main RAM, as the game's code that is not in ITCM.
#define HL_HOT static inline __attribute__((target("arm")))
#define KERNELS kmain
#include "kernels.inc"
