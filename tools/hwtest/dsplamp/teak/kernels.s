// The lamp's two kinds of arithmetic as a DSP job would do them: the light
// at the grid's crossings, and where a polygon's side crosses a grid line.
// What each works out is checked against the ARM9's (the probe compares
// them word for word; sim/ does it on the host, in teakra).
//
// Saturation is left as the start-up code sets it; nothing here comes near
// sixteen bits' end but the product, which is taken whole from p.

#include <teak/asminc.h>

#include "proto.h"

    .section .bss.dl_kernels, "aw", %nobits
    .align 2
gr_s:   .space 2 // this column's |sd|: where
gr_out: .space 2 // this column's first word out: where

// The game's light at each crossing (shared/HlLampGrid.hpp's lampAdd): rad16
// less the octagon's distance, max(|sd|, |td|) + min(|sd|, |td|) / 2; none
// if that is 0 or less, else it times the gain (unsigned) over 2^16.
//
// Registers: r0, r1 where read; r2 where written; r3 |sd|; r4 rad16; r5
// the gain; r6, r7 the rows and the columns left.
BEGIN_ASM_FUNC dlGrid

    // |sd| and |td|, one after the other into dlAbs.
    mov     dlGridIn+DL_GRID_SD, r0
    mov     dlAbs, r1
    mov     2*DL_LINES, r6
.Lgr_abs:
    mov     [r0++], a0
    cmp     0x0u8, a0
    brr     1f, ge
    neg     a0, always
1:
    mov     a0l, [r1++]
    subv    0x1, r6
    br      .Lgr_abs, neq

    mov     [dlGridIn+DL_GRID_RAD], a0
    mov     a0l, r4
    mov     [dlGridIn+DL_GRID_GAIN], a0
    mov     a0l, r5
    mov     dlAbs, a0
    mov     a0l, [gr_s]
    mov     dlGridOut, a0
    mov     a0l, [gr_out]
    mov     [dlGridIn+DL_GRID_COLUMNS], a0
    mov     a0l, r7

.Lgr_column:
    mov     [gr_s], a0
    mov     a0l, r0
    add     0x1, a0
    mov     a0l, [gr_s]
    mov     [r0], a0
    mov     a0l, r3
    mov     [gr_out], a0
    mov     a0l, r2
    add     DL_LINES, a0
    mov     a0l, [gr_out]
    mov     dlAbs+DL_LINES, r1
    mov     [dlGridIn+DL_GRID_ROWS], a0
    mov     a0l, r6

.Lgr_point:
    mov     [r1++], a0              // |td|
    mov     r3, a1                  // |sd|
    cmp     a1, a0
    brr     1f, ge
    shfi    a0, a0, -1              // |sd| the more: and half of |td|
    add     a1, a0
    brr     2f, always
1:
    shfi    a1, a1, -1              // |td| the more: and half of |sd|
    add     a1, a0
2:
    mov     r4, a1
    sub     a0, a1                  // what is left of the radius
    brr     3f, gt
    clr     a1, always
    brr     4f, always
3:
    mov     a1l, y0
    mpysu   y0, r5, a1              // p = it times the gain (unsigned)
    clr     a1, always
    add     p*, a1
    shfi    a1, a1, -16
4:
    mov     a1l, [r2++]
    subv    0x1, r6
    br      .Lgr_point, neq
    subv    0x1, r7
    br      .Lgr_column, neq
    ret     always

// Where a side crosses a line, as SideCut::run has it: from + (to - from) *
// along / whole, rounded to the nearest, halves away from nothing -- here
// in sixteen bits (whole up to 32767, along no more than whole, the ends
// within 16000 of nothing), the divide sixteen of the Teak's divide steps.
// The ARM9 does the same in 64 bits.
//
// Registers: r0 where read, r2 where written, r3 from, r6 the items left.
BEGIN_ASM_FUNC dlCross

    .short  0x0400                  // load_page 0: the divide step's divisor is there
    mov     dlCrossIn, r0
    mov     dlCrossOut, r2
    mov     [dlCount], a0
    mov     a0l, r6

.Lcr_item:
    mov     [r0++], a0              // from
    mov     a0l, r3
    mov     [r0++], a1              // to
    sub     a0, a1
    mov     a1l, y0
    mov     [r0++], a0              // along
    mpy     y0, a0l, a1             // p = (to - from) * along
    mov     [r0++], a0              // whole
    mov     a0l, [DL_DIVISOR]
    shfi    a0, a0, -1              // half of it, to round by
    clr     a1, always
    add     p*, a1
    cmp     0x0u8, a1
    brr     1f, lt
    add     a0, a1
    rep     0xf
    .short  0x0F00 | DL_DIVISOR     // divs [DL_DIVISOR], a1: sixteen of them
    mov     a1l, a0                 // the quotient
    mov     r3, a1
    add     a0, a1
    brr     2f, always
1:
    neg     a1, always              // (a negative one: its size, divided)
    add     a0, a1
    rep     0xf
    .short  0x0F00 | DL_DIVISOR
    mov     a1l, a0
    mov     r3, a1
    sub     a0, a1
2:
    mov     a1l, [r2++]
    subv    0x1, r6
    br      .Lcr_item, neq
    ret     always
