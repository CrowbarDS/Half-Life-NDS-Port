// The kernels' copy for NWRAM: built into the one section nwk (the Makefile), copied there at run time.
#define HL_HOT static inline __attribute__((target("arm")))
#define KERNELS knw
#include "kernels.inc"
