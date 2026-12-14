// What the routines share. (Saturation is off -- the start-up code's mod0 --
// so a sum wraps as the model's does, and a store is an accumulator's low
// word.)

// The words cleared at the start (data.s: from hlState to its end), and
// those emptied with the lines (hlRvbAt1 to hlDlyLast2).
#define HL_STATE_WORDS (HL_DSP_OUT_WORDS + 5 + 6 + 6 + 2 * HL_DSP_ROOM_WORDS + 2 + 8 + 4)
#define HL_LINE_STATE_WORDS 8
#define HL_LINE_WORDS (HL_DSP_RVB1_WORDS + HL_DSP_RVB2_WORDS + HL_DSP_DLY_WORDS + HL_DSP_LEFT_WORDS)

// `acc` over two to the `bits`, towards nothing (a negative number is
// shifted as its size is: the speakers' port dies away to silence, not to
// minus one).
.macro SHIFTZ acc, bits
    cmp     0x0u8, \acc
    brr     1f, ge
    neg     \acc, always
    shfi    \acc, \acc, -\bits
    neg     \acc, always
    brr     2f, always
1:
    shfi    \acc, \acc, -\bits
2:
.endm

// `acc` over two to the `bits`, towards minus infinity: the ARM's `>>`, and
// the model's. (Worked out on the size, so that it is the same whatever the
// shifter does with a sign.)
.macro SHIFTF acc, bits
    cmp     0x0u8, \acc
    brr     1f, ge
    neg     \acc, always
    add     (1 << \bits) - 1, \acc
    shfi    \acc, \acc, -\bits
    neg     \acc, always
    brr     2f, always
1:
    shfi    \acc, \acc, -\bits
2:
.endm

// a1 held between -32767 and 32767 (a0 is used up).
.macro CLAMP
    mov     a1, a0
    sub     0x7fff, a0
    brr     1f, le
    mov     0x7fff, a1
    brr     2f, always
1:
    mov     a1, a0
    add     0x7fff, a0
    brr     2f, ge
    mov     0x7fff, a1
    neg     a1, always
2:
.endm

// a1 held between -32768 and 32767, the model's hlClamp (a0 is used up).
.macro CLAMP16
    mov     a1, a0
    sub     0x7fff, a0
    brr     1f, le
    mov     0x7fff, a1
    brr     2f, always
1:
    mov     a1, a0
    add     0x7fff, a0
    brr     2f, ge
    mov     0x7fff, a1
    neg     a1, always
    sub     0x1, a1
2:
.endm
