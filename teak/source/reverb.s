// The room: the game's reverb and echo on one sample of the mix (hlLowSample),
// the room's numbers taken (hlApply), and the next sample of the mix read off
// the send as far behind as it should be (hlSendNext). What they work out is
// shared/dsp/hl_dsp.h's functions of the same names, bit for bit: the
// simulator holds the two against each other (tools/dspsim).
//
// Saturation is off (the start-up code's mod0): a sum wraps as the model's
// does, and a store is the low word.

#include <teak/asminc.h>

#include "hl_dsp_proto.h"
#include "macros.inc"

    .section .bss.hl_reverb, "aw", %nobits
    .align 2
    .global rv_m, rv_out
rv_m:       .space 2    // the sample in
rv_out:     .space 2    // ... what the room adds to it
rv_in1:     .space 2
rv_in2:     .space 2
rv_rvb:     .space 2    // what the reverb adds
rv_echo:    .space 2    // ... the echo
rv_zero:    .space 2    // ... and what of it is the mix at once
rv_old:     .space 2
rv_was:     .space 2
sn_behind:  .space 2
sn_wrong:   .space 2

// Line `pos` on by one, round its length (at `len`).
.macro ADVANCE pos, len
    mov     [\pos], a0
    add     0x1, a0
    mov     [\len], a1
    sub     a0, a1
    brr     1f, gt
    clr     a0, always
1:
    mov     a0l, [\pos]
.endm

// a1 = (y0 * r3) over 2^8, towards minus infinity (a0 used up).
.macro MULQ8
    clr     a1, always
    mpy     y0, r3, a1
    add     p*, a1
    SHIFTF  a1, 8
.endm

// What comes round a reverb line, dulled -- `new` 256ths of it, the rest of
// the last -- into r3 and `last`; then what the line takes in, the mix and
// that much of it again, into `in` and the line (r1 left at its place).
.macro REVERB line, at, last, in
    mov     0x100, a1
    mov     [hlRoom+HL_DSP_ROOM_RVB_NEW], a0
    sub     a0, a1
    mov     a1l, [rv_old]
    mov     [\at], a0
    add     \line, a0
    mov     a0l, r1
    mov     [r1], a0
    mov     a0l, r3
    mov     [hlRoom+HL_DSP_ROOM_RVB_NEW], a0
    mov     a0l, y0
    clr     a1, always
    mpy     y0, r3, a1              // p = new * it
    mov     [rv_old], a0
    mov     a0l, y0
    mov     [\last], a0
    mac     y0, a0l, a1             // a1 = p; p = (256 - new) * the last
    add     p*, a1
    SHIFTF  a1, 8
    mov     a1l, [\last]
    mov     a1l, r3
    mov     [hlRoom+HL_DSP_ROOM_RVB_FB], a0
    mov     a0l, y0
    MULQ8
    mov     [rv_m], a0
    add     a0, a1
    CLAMP16
    mov     a1l, [\in]
    mov     a1l, [r1]
.endm

// One more time the send was found empty, or its lag put right.
.macro SLIP
    mov     [hlSlips], a0
    cmp     0x7fff, a0
    brr     1f, ge
    add     0x1, a0
    mov     a0l, [hlSlips]
1:
.endm

// The room's numbers taken: copied from those the ARM9 last sent, each
// line's length held within its line, and the lines emptied.
BEGIN_ASM_FUNC hlApply

    push    r0
.irp i, 0, 1, 2, 3, 4, 5, 6, 7, 8
    mov     [hlRoomNext+\i], a0
    mov     a0l, [hlRoom+\i]
.endr
    mov     [hlRoom+HL_DSP_ROOM_RVB_LEN1], a0
    cmp     0x1, a0
    br      .Lap_norvb, lt
    cmp     HL_DSP_RVB_WORDS, a0
    br      .Lap_norvb, gt
    mov     [hlRoom+HL_DSP_ROOM_RVB_LEN2], a0
    cmp     0x1, a0
    br      .Lap_norvb, lt
    cmp     HL_DSP_RVB_WORDS, a0
    br      .Lap_rvbok, le
.Lap_norvb:
    clr     a0, always
    mov     a0l, [hlRoom+HL_DSP_ROOM_RVB_LEN1]
    mov     a0l, [hlRoom+HL_DSP_ROOM_RVB_LEN2]
.Lap_rvbok:
    mov     [hlRoom+HL_DSP_ROOM_DLY_LEN], a0
    cmp     0x0u8, a0
    br      .Lap_dlybad, lt
    cmp     HL_DSP_DLY_WORDS, a0
    br      .Lap_dlyok, le
.Lap_dlybad:
    clr     a0, always
    mov     a0l, [hlRoom+HL_DSP_ROOM_DLY_LEN]
.Lap_dlyok:
    mov     [hlRoom+HL_DSP_ROOM_LEFT_LEN], a0
    cmp     0x0u8, a0
    br      .Lap_leftbad, lt
    cmp     HL_DSP_LEFT_WORDS, a0
    br      .Lap_leftok, lt
.Lap_leftbad:
    clr     a0, always
    mov     a0l, [hlRoom+HL_DSP_ROOM_LEFT_LEN]
.Lap_leftok:
    // The lines (hlRvb1 to hlLeft, one after another), then where each is
    // and what its dulling holds (hlRvbAt1 to hlDlyLast).
    mov     hlRvb1, r0
    mov     HL_LINE_WORDS, a0
    clr     a1, always
.Lap_clear:
    mov     a1l, [r0++]
    sub     0x1, a0
    br      .Lap_clear, neq
    mov     hlRvbAt1, r0
    mov     HL_LINE_STATE_WORDS, a0
.Lap_clear_at:
    mov     a1l, [r0++]
    sub     0x1, a0
    br      .Lap_clear_at, neq
    pop     r0
    ret     always

// One sample of the mix ([rv_m]) through the reverb and the echo: what they
// add, faded, less what of it is the mix at once, into [rv_out].
BEGIN_ASM_FUNC hlLowSample

    push    y0
    push    r1
    push    r3

    // A room changing: what is added fades, the room is taken, it comes
    // back.
    mov     [hlPending], a0
    cmp     0x0u8, a0
    br      .Llow_up, eq
    mov     [hlWetGain], a0
    sub     0x10, a0
    br      .Llow_down, gt
    clr     a0, always
    mov     a0l, [hlWetGain]
    call    hlApply, always
    clr     a0, always
    mov     a0l, [hlPending]
    br      .Llow_faded, always
.Llow_down:
    mov     a0l, [hlWetGain]
    br      .Llow_faded, always
.Llow_up:
    mov     [hlWetGain], a0
    cmp     0x100, a0
    br      .Llow_faded, ge
    add     0x10, a0
    mov     a0l, [hlWetGain]
.Llow_faded:
    clr     a0, always
    mov     a0l, [rv_rvb]
    mov     a0l, [rv_echo]

    // The reverb: two lines, what each takes in at 11/64.
    mov     [hlRoom+HL_DSP_ROOM_RVB_LEN1], a0
    cmp     0x0u8, a0
    br      .Llow_echo, eq
    REVERB  hlRvb1, hlRvbAt1, hlRvbLast1, rv_in1
    REVERB  hlRvb2, hlRvbAt2, hlRvbLast2, rv_in2
    ADVANCE hlRvbAt1, hlRoom+HL_DSP_ROOM_RVB_LEN1
    ADVANCE hlRvbAt2, hlRoom+HL_DSP_ROOM_RVB_LEN2
    mov     0xb, a0
    mov     a0l, y0
    mov     [rv_in1], a0
    mov     a0l, r3
    clr     a1, always
    mpy     y0, r3, a1
    mov     [rv_in2], a0
    mac     y0, a0l, a1
    add     p*, a1
    SHIFTF  a1, 6
    mov     a1l, [rv_rvb]

    // The echo: fed with the mix and the reverb, what comes back dulled --
    // `new` 256ths of it, the rest of the one before -- and what it takes in
    // at a quarter.
.Llow_echo:
    mov     [hlRoom+HL_DSP_ROOM_DLY_LEN], a0
    cmp     0x0u8, a0
    br      .Llow_zero, eq
    mov     0x100, a1
    mov     [hlRoom+HL_DSP_ROOM_DLY_NEW], a0
    sub     a0, a1
    mov     a1l, [rv_old]
    mov     [hlDlyAt], a0
    add     hlDly, a0
    mov     a0l, r1
    mov     [r1], a0
    mov     a0l, [rv_was]
    mov     a0l, r3
    mov     [hlRoom+HL_DSP_ROOM_DLY_NEW], a0
    mov     a0l, y0
    clr     a1, always
    mpy     y0, r3, a1              // p = new * it
    mov     [rv_old], a0
    mov     a0l, y0
    mov     [hlDlyLast], a0
    mac     y0, a0l, a1             // a1 = p; p = (256 - new) * the one before
    add     p*, a1
    SHIFTF  a1, 8
    mov     a1l, r3
    mov     [rv_was], a0
    mov     a0l, [hlDlyLast]
    mov     [hlRoom+HL_DSP_ROOM_DLY_FB], a0
    mov     a0l, y0
    MULQ8
    mov     [rv_m], a0
    add     a0, a1
    mov     [rv_rvb], a0
    add     a0, a1
    CLAMP16
    mov     a1l, [r1]
    SHIFTF  a1, 2
    mov     a1l, [rv_echo]
    ADVANCE hlDlyAt, hlRoom+HL_DSP_ROOM_DLY_LEN

    // What of it is the mix at once, taken away (the ARM7 has it); and all
    // of it as loud as the fade has it.
.Llow_zero:
    mov     [hlRoom+HL_DSP_ROOM_ZERO], a0
    mov     a0l, y0
    mov     [rv_m], a0
    mov     a0l, r3
    MULQ8
    mov     a1l, [rv_zero]
    mov     [rv_rvb], a1
    mov     [rv_echo], a0
    add     a0, a1
    mov     [rv_zero], a0
    sub     a0, a1
    CLAMP16
    mov     a1l, r3
    mov     [hlWetGain], a0
    mov     a0l, y0
    MULQ8
    mov     a1l, [rv_out]

    pop     r3
    pop     r1
    pop     y0
    ret     always

// The next sample of the send into [rv_m], read as far behind the newest as
// it should be: over each window, the most found behind is held to
// HL_DSP_SEND_LAG, a sample at a time (one read twice, or one passed over),
// or at once if it is far out. Found empty, the last is read again.
BEGIN_ASM_FUNC hlSendNext

    push    r1
    mov     [hlSendWrite], a0
    mov     [hlSendRead], a1
    sub     a1, a0
    and     0x7ff, a0
    mov     a0l, [sn_behind]
    mov     [hlLagMost], a1
    sub     a0, a1
    br      .Lsn_most, ge
    mov     a0l, [hlLagMost]
.Lsn_most:
    mov     [hlLagHold], a0
    cmp     0x0u8, a0
    br      .Lsn_nohold, eq
    sub     0x1, a0
    mov     a0l, [hlLagHold]
    br      .Lsn_last, always
.Lsn_nohold:
    mov     [sn_behind], a0
    cmp     0x0u8, a0
    br      .Lsn_read, neq
    SLIP
    // Nothing new: three quarters of the last, towards nothing -- dying to
    // silence; held, it would build up round the echo.
    mov     [hlSendLast], a1
    mov     a1, a0
    add     a0, a1
    add     a0, a1
    SHIFTZ  a1, 2
    mov     a1l, [rv_m]
    br      .Lsn_window, always
.Lsn_last:
    mov     [hlSendLast], a0
    mov     a0l, [rv_m]
    br      .Lsn_window, always
.Lsn_read:
    mov     [hlSendRead], a0
    add     hlSendRing, a0
    mov     a0l, r1
    mov     [r1], a0
    mov     a0l, [rv_m]
    mov     [hlSendRead], a0
    add     0x1, a0
    and     0x7ff, a0
    mov     a0l, [hlSendRead]
    mov     [sn_behind], a0
    sub     0x1, a0
    mov     a0l, [sn_behind]

.Lsn_window:
    mov     [hlLagAt], a0
    add     0x1, a0
    mov     a0l, [hlLagAt]
    cmp     HL_DSP_LAG_WINDOW, a0
    br      .Lsn_done, lt
    clr     a0, always
    mov     a0l, [hlLagAt]
    mov     [hlLagMost], a1
    sub     HL_DSP_SEND_LAG, a1
    mov     a1l, [sn_wrong]
    mov     a0l, [hlLagMost]
    // (Within one: as it should be.)
    mov     a1, a0
    add     0x1, a0
    br      .Lsn_off, lt
    mov     a1, a0
    sub     0x1, a0
    br      .Lsn_done, le
.Lsn_off:
    SLIP
    mov     [sn_wrong], a1
    mov     a1, a0
    sub     HL_DSP_LAG_JUMP, a0
    br      .Lsn_ahead, gt
    mov     a1, a0
    add     HL_DSP_LAG_JUMP, a0
    br      .Lsn_behind, lt
    // Near: one sample.
    cmp     0x0u8, a1
    br      .Lsn_skip1, gt
    mov     0x1, a0
    mov     a0l, [hlLagHold]
    br      .Lsn_done, always
.Lsn_skip1:
    mov     [sn_behind], a0
    cmp     0x0u8, a0
    br      .Lsn_done, eq
    mov     [hlSendRead], a0
    add     0x1, a0
    and     0x7ff, a0
    mov     a0l, [hlSendRead]
    br      .Lsn_done, always
    // Far: at once -- wait so many, or pass over so many (no more than
    // there are).
.Lsn_behind:
    neg     a1, always
    mov     a1l, [hlLagHold]
    br      .Lsn_done, always
.Lsn_ahead:
    mov     [sn_wrong], a0
    mov     [sn_behind], a1
    sub     a0, a1
    br      .Lsn_pass, ge
    mov     [sn_behind], a0
.Lsn_pass:
    mov     [hlSendRead], a1
    add     a0, a1
    and     0x7ff, a1
    mov     a1l, [hlSendRead]

.Lsn_done:
    mov     [rv_m], a0
    mov     a0l, [hlSendLast]
    mov     [rv_m], a1
    mov     [hlHeard], a0
    sub     a0, a1
    br      .Lsn_quiet, le
    mov     [rv_m], a0
    mov     a0l, [hlHeard]
.Lsn_quiet:
    pop     r1
    ret     always
