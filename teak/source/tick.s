// One pair of samples out (hlDspTick): the room, a new sample of it every
// HL_DSP_TICKS (and the left side's, from so far back), drawn in straight lines
// between; and the main loop's part: pairs worked out until the ring
// between it and the interrupt is full (hlDspFill). What they work out is
// shared/dsp/hl_dsp.h's, bit for bit (tools/dspsim holds the two against
// each other).

#include <teak/asminc.h>

#include "hl_dsp_proto.h"
#include "macros.inc"

    .section .bss.hl_tick, "aw", %nobits
    .align 2
tk_k:       .space 2
tk_next:    .space 2

// A straight line from `from` to `to`, (k + 1) quarters of the way, four
// times as loud, held within sixteen bits (counted if it had to be): `out`.
.macro LINE from, to, out
    mov     [tk_k], a0
    add     0x1, a0
    mov     a0l, y0
    mov     [\to], a0
    mov     a0l, r3
    clr     a1, always
    mpy     y0, r3, a1              // p = (k + 1) * to
    mov     [tk_k], a0
    add     0x1, a0
    neg     a0, always
    mov     a0l, y0
    mov     [\from], a0
    mac     y0, a0l, a1             // a1 = p; p = -(k + 1) * from
    add     p*, a1
    SHIFTF  a1, HL_DSP_TICK_SHIFT
    mov     [\from], a0
    add     a0, a1
    shfi    a1, a1, 2
    mov     a1, a0
    sub     0x7fff, a0
    brr     3f, gt
    mov     a1, a0
    add     0x7fff, a0
    add     0x1, a0
    brr     4f, ge
3:
    CLAMP16
    mov     [hlClipped], a0
    cmp     0x7fff, a0
    brr     4f, ge
    add     0x1, a0
    mov     a0l, [hlClipped]
4:
    mov     a1l, [\out]
.endm

// One pair of samples out: hlOutL and hlOutR.
BEGIN_ASM_FUNC hlDspTick

    push    y0
    push    r1
    push    r3

    mov     [hlTick], a0
    and     HL_DSP_TICKS - 1, a0
    mov     a0l, [tk_k]
    cmp     0x0u8, a0
    br      .Ltick_line, neq

    // A new sample of the room every HL_DSP_TICKS ticks...
    call    hlSendNext, always
    mov     [hlWetTo], a0
    mov     a0l, [hlWetFrom]
    call    hlLowSample, always
    mov     [rv_out], a0
    mov     a0l, [hlWetTo]
    // ... and the left side's, from so far back.
    mov     [hlLeftAt], a1
    add     hlLeft, a1
    mov     a1l, r1
    mov     a0l, [r1]
    mov     [hlLeftTo], a0
    mov     a0l, [hlLeftFrom]
    mov     [hlLeftAt], a0
    mov     [hlRoom+HL_DSP_ROOM_LEFT_LEN], a1
    sub     a1, a0
    br      .Ltick_back, ge
    add     HL_DSP_LEFT_WORDS, a0
.Ltick_back:
    add     hlLeft, a0
    mov     a0l, r1
    mov     [r1], a0
    mov     a0l, [hlLeftTo]
    mov     [hlLeftAt], a0
    add     0x1, a0
    cmp     HL_DSP_LEFT_WORDS, a0
    br      .Ltick_at, lt
    clr     a0, always
.Ltick_at:
    mov     a0l, [hlLeftAt]

.Ltick_line:
    LINE    hlWetFrom, hlWetTo, hlOutR
    LINE    hlLeftFrom, hlLeftTo, hlOutL
    mov     [hlTick], a0
    addv    0x1, a0l
    mov     a0l, [hlTick]

    pop     r3
    pop     r1
    pop     y0
    ret     always

// The main loop's part: pairs worked out until the ring between it and the
// interrupt is full.
BEGIN_ASM_FUNC hlDspFill

    push    r0
.Lfill_more:
    mov     [hlOutWrite], a0
    addv    0x2, a0l
    cmp     HL_DSP_OUT_WORDS, a0
    br      .Lfill_next, lt
    clr     a0, always
.Lfill_next:
    mov     [hlOutRead], a1
    sub     a0, a1
    br      .Lfill_full, eq
    mov     a0l, [tk_next]
    call    hlDspTick, always
    mov     [hlOutWrite], a0
    add     hlOutRing, a0
    mov     a0l, r0
    mov     [hlOutL], a1
    mov     a1l, [r0++]
    mov     [hlOutR], a1
    mov     a1l, [r0]
    mov     [tk_next], a0
    mov     a0l, [hlOutWrite]
    br      .Lfill_more, always
.Lfill_full:
    pop     r0
    ret     always
