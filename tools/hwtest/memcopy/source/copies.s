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
