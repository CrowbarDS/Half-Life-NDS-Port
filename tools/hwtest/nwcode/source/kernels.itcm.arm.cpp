// The kernels' copy for ITCM: the linker puts all of a file named *.itcm* there.
#define HL_HOT static inline __attribute__((target("arm")))
#define KERNELS kitcm
#include "kernels.inc"
