@ The game's memcpy.
@
@ The library's goes through a stub to __aeabi_memcpy, which sorts out the
@ alignment, pushes seven registers and copies 32 bytes a turn, then the
@ rest a word at a time. The link asks for --wrap on memcpy (build.py), so
@ every call comes here first; __real_memcpy is still the library's.
@
@ A word-aligned pair is copied here: eight words a burst in the registers
@ the call frees or saves anyway (r3, r12, lr: Kuratius's choice), so five
@ more are pushed, then what is left under a burst from the length's low
@ bits, with no loop. Any other pair goes to the library.
@
@ tools/hwtest/memcopy times it on the console against the library's and
@ against bursts of four words, and checks every length 0..95 at every
@ alignment. On a DS and a DSi alike, from main RAM, as the library runs:
@ about half the library's time up to 90 bytes, a quarter less at 256, the
@ same at 4096, cache warm or cold; four-word bursts were 10-20% slower
@ than eight on the long copies, and won only warm copies of 16 bytes, by
@ two ticks.
@
@ It uses neither the divider nor the root unit: safe in an interrupt
@ handler. It takes 28 bytes of the stack, the library's path 36.

    .syntax unified
    .arch   armv5te
    .cpu    arm946e-s
    .arm

    .section .text.hwcopy, "ax", %progbits
    .align  2

@ void *memcpy(void *to, const void *from, size_t n)
    .global __wrap_memcpy
    .type   __wrap_memcpy, %function
__wrap_memcpy:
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
    .size   __wrap_memcpy, . - __wrap_memcpy
