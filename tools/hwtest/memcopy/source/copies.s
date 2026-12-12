@ The copies the copy probe times, each memcpy's contract: destination in
@ r0, source in r1, length in r2; the destination back in r0. All in main
@ RAM, where the library's is: the game's ITCM has no room for one.
@
@ Each takes a word-aligned pair itself and leaves any other to the
@ library's memcpy. The tail (under one burst) is the length's low bits,
@ read through the flags, no loop.

    .syntax unified
    .arch   armv5te
    .cpu    arm946e-s
    .arm

    .text
    .align  2

@ uint32_t timeCopy(const void *routine, void *to, const void *from, uint32_t n)
@ Bus-clock ticks of one call, on timer 0. The write buffer is drained
@ before the clock starts, not after: the figure is what the caller waits.
    .global timeCopy
    .type   timeCopy, %function
timeCopy:
    push    {r4-r7, lr}
    mov     r4, r0
    mov     r0, r1
    mov     r1, r2
    mov     r2, r3
    mov     r3, #0
    mcr     p15, 0, r3, c7, c10, 4
    ldr     r7, =0x04000100
    ldrh    r5, [r7]
    blx     r4
    ldrh    r6, [r7]
    sub     r0, r6, r5
    lsl     r0, r0, #16
    lsr     r0, r0, #16
    pop     {r4-r7, pc}

@ For the time timeCopy itself takes.
    .global copyNull
    .type   copyNull, %function
copyNull:
    bx      lr

@ Eight words a burst in the registers the call frees or must save anyway
@ (r3, r12, lr): five more pushed, against the library's seven.
    .global copy8
    .type   copy8, %function
copy8:
    orr     r3, r0, r1
    tst     r3, #3
    bne     __real_memcpy
    push    {r0, r4-r8, lr}
    subs    r2, r2, #32
    blt     2f
1:  ldm     r1!, {r3-r8, r12, lr}
    stm     r0!, {r3-r8, r12, lr}
    subs    r2, r2, #32
    bge     1b
2:  lsls    r3, r2, #28             @ (the low bits are the length's still)
    ldmcs   r1!, {r3-r6}
    stmcs   r0!, {r3-r6}
    ldmmi   r1!, {r3-r4}
    stmmi   r0!, {r3-r4}
    lsls    r3, r2, #30
    ldrcs   r3, [r1], #4
    strcs   r3, [r0], #4
    lsls    r3, r2, #31
    ldrhcs  r3, [r1], #2
    strhcs  r3, [r0], #2
    ldrbmi  r3, [r1]
    strbmi  r3, [r0]
    pop     {r0, r4-r8, pc}

@ Four words a burst (Kuratius's cpy16): one register pushed beyond the
@ answer and the return.
    .global copy4
    .type   copy4, %function
copy4:
    orr     r3, r0, r1
    tst     r3, #3
    bne     __real_memcpy
    push    {r0, r4, lr}
    subs    r2, r2, #16
    blt     2f
1:  ldm     r1!, {r3, r4, r12, lr}
    stm     r0!, {r3, r4, r12, lr}
    subs    r2, r2, #16
    bge     1b
2:  lsls    r3, r2, #29
    ldmcs   r1!, {r3-r4}
    stmcs   r0!, {r3-r4}
    ldrmi   r3, [r1], #4
    strmi   r3, [r0], #4
    lsls    r3, r2, #31
    ldrhcs  r3, [r1], #2
    strhcs  r3, [r0], #2
    ldrbmi  r3, [r1]
    strbmi  r3, [r0]
    pop     {r0, r4, pc}

@ Eight words a burst in FIQ mode (Kuratius's idea): FIQ mode has r8-r14
@ of its own, so seven of the eight registers a burst needs cost no push,
@ and r3 is the eighth. Nothing is pushed at all: the answer waits in the
@ caller's r12 (FIQ mode's is another), the caller's mode in FIQ mode's
@ SPSR. Interrupts are off in FIQ mode, so it goes back to the caller's
@ mode for a moment every 256 bytes of the source (8 bursts): an interrupt
@ waiting comes in there. Its handler may copy this way too and so change
@ FIQ mode's SPSR: the caller's mode is written there again each time.
@ Nothing on a DS or a DSi raises an FIQ; F is set while in it anyway.
    .global copyFiq
    .type   copyFiq, %function
copyFiq:
    orr     r3, r0, r1
    tst     r3, #3
    bne     __real_memcpy
    mov     r12, r0
    mrs     r3, cpsr
1:  msr     cpsr_c, #0xD1           @ FIQ mode, IRQ and FIQ off
    msr     spsr_c, r3
    subs    r2, r2, #32
    blt     3f
2:  ldm     r1!, {r3, r8-r14}
    stm     r0!, {r3, r8-r14}
    subs    r2, r2, #32
    blt     3f
    tst     r1, #0xE0               @ (on a 256-byte step of the source: a chunk done)
    bne     2b
    add     r2, r2, #32
    mrs     r3, spsr
    msr     cpsr_c, r3              @ the caller's mode: an interrupt waiting comes in
    b       1b
3:  lsls    r3, r2, #28             @ (the low bits are the length's still)
    ldmcs   r1!, {r3, r8-r10}
    stmcs   r0!, {r3, r8-r10}
    ldmmi   r1!, {r3, r8}
    stmmi   r0!, {r3, r8}
    lsls    r3, r2, #30
    ldrcs   r3, [r1], #4
    strcs   r3, [r0], #4
    lsls    r3, r2, #31
    ldrhcs  r3, [r1], #2
    strhcs  r3, [r0], #2
    ldrbmi  r3, [r1]
    strbmi  r3, [r0]
    mrs     r3, spsr
    msr     cpsr_c, r3
    mov     r0, r12
    bx      lr

    .pool

@ The fills, each memset's contract: destination in r0, the byte in r1's
@ low bits, length in r2; the destination back in r0. Each takes a
@ word-aligned destination itself and leaves any other to the library's
@ memset. The tail is the length's low bits shifted through the flags.

@ Eight words a store, the byte in r1, r3, r12, lr and r4-r7: four pushed.
    .global set8
    .type   set8, %function
set8:
    tst     r0, #3
    bne     __real_memset
    push    {r0, r4-r7, lr}
    and     r1, r1, #255
    orr     r1, r1, r1, lsl #8
    orr     r1, r1, r1, lsl #16
    mov     r3, r1
    mov     r12, r1
    mov     lr, r1
    mov     r4, r1
    mov     r5, r1
    mov     r6, r1
    mov     r7, r1
    subs    r2, r2, #32
    blt     2f
1:  stm     r0!, {r1, r3-r7, r12, lr}
    subs    r2, r2, #32
    bge     1b
2:  lsls    r2, r2, #28             @ C: 16 left, N: 8
    stmcs   r0!, {r1, r3, r12, lr}
    stmmi   r0!, {r1, r3}
    lsls    r2, r2, #2              @ C: 4, N: 2
    strcs   r1, [r0], #4
    strhmi  r1, [r0], #2
    lsls    r2, r2, #2              @ C: 1
    strbcs  r1, [r0]
    pop     {r0, r4-r7, pc}

@ Four words a store, the byte in r1, r3, r12, lr: nothing pushed beyond
@ the answer and the return.
    .global set4
    .type   set4, %function
set4:
    tst     r0, #3
    bne     __real_memset
    push    {r0, lr}
    and     r1, r1, #255
    orr     r1, r1, r1, lsl #8
    orr     r1, r1, r1, lsl #16
    mov     r3, r1
    mov     r12, r1
    mov     lr, r1
    subs    r2, r2, #16
    blt     2f
1:  stm     r0!, {r1, r3, r12, lr}
    subs    r2, r2, #16
    bge     1b
2:  lsls    r2, r2, #29             @ C: 8 left, N: 4
    stmcs   r0!, {r1, r3}
    strmi   r1, [r0], #4
    lsls    r2, r2, #2              @ C: 2, N: 1
    strhcs  r1, [r0], #2
    strbmi  r1, [r0]
    pop     {r0, pc}

    .pool

@ The compares, each memcmp's contract: two addresses in r0 and r1, length
@ in r2; back in r0 the first differing byte of the first less that of the
@ second (both unsigned), or 0. Each takes a word-aligned pair itself in
@ its bursts and goes on a word at a time, then a byte; any other pair a
@ byte at a time. Where a burst differs, it steps back and the word loop
@ finds the word; in a word the first byte is the lowest (little-endian).

@ The word loop, the bytes and the word that differs: each compare's own
@ copy (a branch into another's would cost a cold call another line).
.macro cmpTail
8:  subs    r2, r2, #4
    blt     5f
1:  ldr     r3, [r0], #4
    ldr     r12, [r1], #4
    cmp     r3, r12
    bne     7f
    subs    r2, r2, #4
    bge     1b
5:  adds    r2, r2, #4
6:  subs    r2, r2, #1
    movlt   r0, #0
    bxlt    lr
    ldrb    r3, [r0], #1
    ldrb    r12, [r1], #1
    subs    r3, r3, r12
    beq     6b
    mov     r0, r3
    bx      lr
7:  and     r0, r3, #255
    and     r2, r12, #255
    subs    r0, r0, r2
    bxne    lr
    lsr     r3, r3, #8
    lsr     r12, r12, #8
    b       7b
.endm

@ A word a turn: nothing pushed.
    .balign 32
    .global cmp1
    .type   cmp1, %function
cmp1:
    orr     r3, r0, r1
    tst     r3, #3
    bne     6f
    cmpTail

@ Four words of each a turn, in r3-r8, r12 and lr: six pushed.
    .balign 32
    .global cmp4
    .type   cmp4, %function
cmp4:
    orr     r3, r0, r1
    tst     r3, #3
    bne     6f
    push    {r4-r8, lr}
    subs    r2, r2, #16
    blt     4f
2:  ldm     r0!, {r3-r6}
    ldm     r1!, {r7, r8, r12, lr}
    cmp     r3, r7
    cmpeq   r4, r8
    cmpeq   r5, r12
    cmpeq   r6, lr
    bne     3f
    subs    r2, r2, #16
    bge     2b
    b       4f
3:  sub     r0, r0, #16
    sub     r1, r1, #16
4:  add     r2, r2, #16
    pop     {r4-r8, lr}
    cmpTail

@ The lengths, each strlen's contract: a string's address in r0; its
@ length back in r0. The word ones go a byte at a time to the first word
@ boundary, then a word a turn: reading the rest of the word the string
@ ends in, never past it. In the word, the first zero byte is the lowest.

@ Which byte of the word in r2 is the first zero; r1 is past the word.
.macro lenWord
    sub     r0, r1, r0
    sub     r0, r0, #4
    tst     r2, #0xff
    bxeq    lr
    add     r0, r0, #1
    tst     r2, #0xff00
    bxeq    lr
    add     r0, r0, #1
    tst     r2, #0xff0000
    addne   r0, r0, #1
    bx      lr
.endm

@ To the first word boundary a byte at a time; to 9 if the string ends.
.macro lenHead
    mov     r1, r0
1:  tst     r1, #3
    beq     2f
    ldrb    r2, [r1], #1
    cmp     r2, #0
    bne     1b
    sub     r0, r1, r0
    sub     r0, r0, #1
    bx      lr
2:
.endm

@ A word a turn, each byte tested.
    .balign 32
    .global lenTst
    .type   lenTst, %function
lenTst:
    lenHead
3:  ldr     r2, [r1], #4
    tst     r2, #0xff
    tstne   r2, #0xff00
    tstne   r2, #0xff0000
    tstne   r2, #0xff000000
    bne     3b
    lenWord

@ A word a turn, (x - 0x01010101) & ~x & 0x80808080: not 0 if a byte is 0.
    .balign 32
    .global lenMagic
    .type   lenMagic, %function
lenMagic:
    lenHead
    mov     r12, #1
    orr     r12, r12, r12, lsl #8
    orr     r12, r12, r12, lsl #16
3:  ldr     r2, [r1], #4
    sub     r3, r2, r12
    bic     r3, r3, r2
    tst     r3, r12, lsl #7
    beq     3b
    lenWord

@ The string compares, each strcmp's contract: two strings in r0 and r1;
@ back in r0 the first differing byte of the first less that of the second
@ (both unsigned), or 0 where the first ends with the second. The word ones
@ take two strings that start alike in their words: from the word each
@ starts in, the bytes before the start made 0xFF in both (equal, not 0),
@ a word of each a turn, to the word either ends in, never past it. Any
@ other pair a byte at a time.

@ A byte of each a turn: on to the next while that of the first is not 0
@ and the same as that of the second.
.macro scmpBytes
4:  ldrb    r2, [r0], #1
    ldrb    r3, [r1], #1
    cmp     r2, #1
    cmpcs   r2, r3
    beq     4b
    sub     r0, r2, r3
    bx      lr
.endm

@ The words in r2 and r3 differ: their first bytes that do, or the first's
@ end, from the lowest.
.macro scmpWord
3:  and     r0, r2, #255
    and     r12, r3, #255
    cmp     r0, #1
    cmpcs   r0, r12
    subne   r0, r0, r12
    bxne    lr
    lsr     r2, r2, #8
    lsr     r3, r3, #8
    b       3b
.endm

@ To the words they start in, the bytes before the start 0xFF in both.
.macro scmpHead
    eor     r2, r0, r1
    tst     r2, #3
    bne     4f
    and     r12, r0, #3
    lsl     r12, r12, #3
    mvn     r2, #0
    mvn     r12, r2, lsl r12
    bic     r0, r0, #3
    bic     r1, r1, #3
    ldr     r2, [r0], #4
    ldr     r3, [r1], #4
    orr     r2, r2, r12
    orr     r3, r3, r12
.endm

@ A byte a turn, in ARM.
    .balign 32
    .global scmpByte
    .type   scmpByte, %function
scmpByte:
    scmpBytes

@ A word a turn, its end found at once: (x - 0x01010101) & ~x & 0x80808080.
    .balign 32
    .global scmpMagic
    .type   scmpMagic, %function
scmpMagic:
    scmpHead
    mov     r12, #1
    orr     r12, r12, r12, lsl #8
    orr     r12, r12, r12, lsl #16
1:  cmp     r2, r3
    bne     3f
    sub     r3, r2, r12             @ (r3 is r2: free)
    bic     r3, r3, r2
    tst     r3, r12, lsl #7
    movne   r0, #0
    bxne    lr
    ldr     r2, [r0], #4
    ldr     r3, [r1], #4
    b       1b
    scmpWord
    scmpBytes
