@ The game's memcpy, memset, memmove, memcmp, strlen and strcmp.
@
@ NOT LINKED INTO THE GAME NOW: on a DSi, reads off its own SD were some
@ twenty times slower with them, through a libnds fault they only uncovered
@ (build.py, HW_COPY_WRAPS). Kept for tools/hwtest/memcopy, which times
@ them. What follows says how they were used.
@
@ The library's memcpy goes through a stub to __aeabi_memcpy, which sorts out the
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
    .balign 32                      @ (a cold call fetches as few lines as it can)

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

@ The library's memset goes through a stub to __aeabi_memset, which aligns
@ the destination a byte at a time, spreads the byte over a word, pushes six
@ registers and stores eight words a turn. --wrap on memset sends every call
@ here; a destination not word-aligned goes on to the library's.
@
@ Here the byte is spread over r1, r3, r12 and lr, which the call frees or
@ saves anyway, and stored four words at a time: nothing pushed beyond the
@ answer and the return, and the path from the entry to the return in a
@ straight line. From 128 bytes on, four more registers are pushed and it
@ stores eight words a turn, out of that line. tools/hwtest/memcopy timed
@ both on the console: four-word stores took 20-30 ticks less than the
@ library up to 90 bytes, cache cold, and about a quarter more than eight
@ at 4096 bytes; eight-word ones were ahead from 256 bytes on, cache warm.
@ (Each stored apart, a branch from one to the other cost a cold call the
@ fetch of another line, most of the gain: hence one routine.) It takes 8
@ bytes of the stack, 24 from 128 bytes on; the library's path 32.

    .balign 32

@ void *memset(void *to, int c, size_t n)
    .global __wrap_memset
    .type   __wrap_memset, %function
__wrap_memset:
    tst     r0, #3
    bne     __real_memset
    push    {r0, lr}
    and     r1, r1, #255
    orr     r1, r1, r1, lsl #8
    orr     r1, r1, r1, lsl #16
    mov     r3, r1
    mov     r12, r1
    mov     lr, r1
    cmp     r2, #128
    bge     3f
    subs    r2, r2, #16
    blt     2f
1:  stm     r0!, {r1, r3, r12, lr}
    subs    r2, r2, #16
    bge     1b
2:  lsls    r2, r2, #29             @ C: 8 left, N: 4 (the low bits are the length's still)
    stmcs   r0!, {r1, r3}
    strmi   r1, [r0], #4
    lsls    r2, r2, #2              @ C: 2, N: 1
    strhcs  r1, [r0], #2
    strbmi  r1, [r0]
    pop     {r0, pc}
3:  push    {r4-r7}
    mov     r4, r1
    mov     r5, r1
    mov     r6, r1
    mov     r7, r1
    sub     r2, r2, #32
4:  stm     r0!, {r1, r3-r7, r12, lr}
    subs    r2, r2, #32
    bge     4b
    pop     {r4-r7}
    tst     r2, #16
    stmne   r0!, {r1, r3, r12, lr}
    b       2b
    .size   __wrap_memset, . - __wrap_memset

@ The library's memmove goes through a stub to __aeabi_memmove: down, to
@ its memcpy (not this one: that call is inside the library); up over
@ itself, a copy from the end that pushes nine registers. --wrap on
@ memmove sends every call here.
@
@ A move the forward copy can do (a destination below the source, or
@ apart from it) goes to the memcpy above: a burst reads its words before
@ it writes any, and below the source it never writes where it has yet to
@ read. A word-aligned pair moved up over itself is copied here from the
@ end, eight words a burst as the memcpy above; any other goes to the
@ library's. From the end the odd bytes come first (the length's low bits,
@ the byte, then the halfword, then a word, two and four), so every store
@ after them is aligned. It takes 28 bytes of the stack, as the memcpy.
@ tools/hwtest/memcopy: up over itself, half the library's time up to 90
@ bytes with the code cold, level at 4096; down, a quarter less up to 90
@ bytes cold, level from 256.

    .balign 32

@ void *memmove(void *to, const void *from, size_t n)
    .global __wrap_memmove
    .type   __wrap_memmove, %function
__wrap_memmove:
    sub     r3, r0, r1
    cmp     r3, r2
    bhs     __wrap_memcpy           @ (to - from, unsigned, not under n)
    orr     r3, r0, r1
    tst     r3, #3
    bne     __real_memmove
    push    {r0, r4-r8, lr}
    add     r0, r0, r2
    add     r1, r1, r2
    lsls    r3, r2, #31             @ N: 1 byte, C: 2
    ldrbmi  r3, [r1, #-1]!
    strbmi  r3, [r0, #-1]!
    ldrhcs  r3, [r1, #-2]!
    strhcs  r3, [r0, #-2]!
    lsls    r3, r2, #29             @ N: 4, C: 8
    ldrmi   r3, [r1, #-4]!
    strmi   r3, [r0, #-4]!
    ldmdbcs r1!, {r3-r4}
    stmdbcs r0!, {r3-r4}
    lsls    r3, r2, #28             @ C: 16
    ldmdbcs r1!, {r3-r6}
    stmdbcs r0!, {r3-r6}
    bics    r2, r2, #31
    beq     2f
1:  ldmdb   r1!, {r3-r8, r12, lr}
    stmdb   r0!, {r3-r8, r12, lr}
    subs    r2, r2, #32
    bne     1b
2:  pop     {r0, r4-r8, pc}
    .size   __wrap_memmove, . - __wrap_memmove

@ The library's memcmp is a small one in Thumb, a byte a turn: about seven
@ instructions a byte. --wrap on memcmp sends every call here (the
@ program's and its families'; not the Download Play child's, which has no
@ room left for it, and drops this section).
@
@ A word-aligned pair is compared a word a turn, nothing pushed, the path
@ from the entry to the answer in a straight line; from 128 bytes on, four
@ words of each a turn, in r3-r8, r12 and lr, out of that line. Where a
@ burst differs it steps back and the word loop finds the word; in a word
@ the first byte is the lowest (little-endian). Any other pair goes a byte
@ at a time. The answer is the library's: the difference of the first
@ bytes that differ (unsigned), or 0. tools/hwtest/memcopy on a DS and a
@ DSi, the code cold: a word a turn took from three quarters of the
@ library's time at 16 bytes to a third at 90; four a turn, a fifth to a
@ third of it at 4096, and a quarter less than a word a turn from 256. It
@ takes no stack up to 128 bytes, 24 bytes from there.

    .section .text.hwcopy_cmp, "ax", %progbits
    .balign 32

@ int memcmp(const void *a, const void *b, size_t n)
    .global __wrap_memcmp
    .type   __wrap_memcmp, %function
__wrap_memcmp:
    orr     r3, r0, r1
    tst     r3, #3
    bne     6f
    cmp     r2, #128
    bge     9f
8:  subs    r2, r2, #4
    blt     5f
1:  ldr     r3, [r0], #4
    ldr     r12, [r1], #4
    cmp     r3, r12
    bne     7f
    subs    r2, r2, #4
    bge     1b
5:  adds    r2, r2, #4
6:  subs    r2, r2, #1              @ (a byte a turn: the last few, or an unaligned pair)
    movlt   r0, #0
    bxlt    lr
    ldrb    r3, [r0], #1
    ldrb    r12, [r1], #1
    subs    r3, r3, r12
    beq     6b
    mov     r0, r3
    bx      lr
7:  and     r0, r3, #255            @ (the words differ: from their lowest byte)
    and     r2, r12, #255
    subs    r0, r0, r2
    bxne    lr
    lsr     r3, r3, #8
    lsr     r12, r12, #8
    b       7b
9:  push    {r4-r8, lr}
    sub     r2, r2, #16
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
    b       8b
    .size   __wrap_memcmp, . - __wrap_memcmp

@ The library's strlen is a small one in Thumb, a byte a turn: about four
@ instructions a byte. --wrap on strlen sends every call here (the
@ program's and its families'; not the Download Play child's, which has no
@ room left for it, and drops this section).
@
@ Here a word a turn, tested at once: (x - 0x01010101) & ~x & 0x80808080 is
@ not 0 if a byte of x is 0, and its first zero byte is its lowest. It
@ reads from the word the string starts in, the bytes before the start
@ made not 0, to the word it ends in, never past it: no byte at a time to
@ a word boundary first, so a string costs the same wherever it starts.
@ tools/hwtest/memcopy on a DS and a DSi: the word test took a third of
@ the library's time or less from 90 bytes on, and was ahead of a test of
@ each byte; a head a byte at a time cost a short string from off a word
@ 20 ticks more with the code cold, hence the mask. It takes no stack.

    .section .text.hwcopy_len, "ax", %progbits
    .balign 32

@ size_t strlen(const char *s)
    .global __wrap_strlen
    .type   __wrap_strlen, %function
__wrap_strlen:
    bic     r1, r0, #3
    and     r3, r0, #3
    lsl     r3, r3, #3
    mvn     r12, #0
    mvn     r12, r12, lsl r3        @ (the bytes before the start)
    ldr     r2, [r1], #4
    orr     r2, r2, r12
    mov     r12, #1
    orr     r12, r12, r12, lsl #8
    orr     r12, r12, r12, lsl #16
1:  sub     r3, r2, r12
    bic     r3, r3, r2
    tst     r3, r12, lsl #7
    ldreq   r2, [r1], #4
    beq     1b
    sub     r0, r1, r0              @ (past the word, less the start)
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
    .size   __wrap_strlen, . - __wrap_strlen

@ The library's strcmp is a small one in Thumb, a byte of each a turn:
@ about eight instructions a byte. --wrap on strcmp sends every call here
@ (the program's and its families'; not the Download Play child's, which
@ has no room left for it, and drops this section).
@
@ The game's compares mostly look a name up in a list, and stop in the
@ first bytes. So a byte of each a turn first, until the first string is
@ on a word: one to four bytes, the way out of it in the first cache line.
@ Then, if the second is on a word too, a word of each a turn, the end
@ tested at once: (x - 0x01010101) & ~x & 0x80808080 is not 0 if a byte
@ of x is 0. It reads to the word either string ends in, never past it.
@ Any other pair goes on a byte at a time.
@
@ tools/hwtest/memcopy on a DS and a DSi: a byte a turn in ARM took about
@ 70% of the library's time on strings that differ early; a word a turn
@ took a third of it or less on equal ones from 90 bytes, and four times
@ a byte's on those that differ at once. With the code cold, the library's
@ took half the byte loop's time where they differ at once: the byte loop
@ returns from the last word of its line, and likely has the next line
@ fetched before it leaves, so this one returns mid-line. It takes no
@ stack.

    .section .text.hwcopy_scmp, "ax", %progbits
    .balign 32

@ int strcmp(const char *a, const char *b)
    .global __wrap_strcmp
    .type   __wrap_strcmp, %function
__wrap_strcmp:
1:  ldrb    r2, [r0], #1
    ldrb    r3, [r1], #1
    cmp     r2, #1
    cmpcs   r2, r3
    subne   r0, r2, r3
    bxne    lr                      @ (mid-line: see above)
    tst     r0, #3
    bne     1b
    tst     r1, #3
    bne     4f
    mov     r12, #1
    orr     r12, r12, r12, lsl #8
    orr     r12, r12, r12, lsl #16
2:  ldr     r2, [r0], #4
    ldr     r3, [r1], #4
    cmp     r2, r3
    bne     3f
    sub     r3, r2, r12             @ (r3 is r2: free)
    bic     r3, r3, r2
    tst     r3, r12, lsl #7
    beq     2b
    mov     r0, #0
    bx      lr
3:  and     r0, r2, #255            @ (the words differ: from their lowest byte)
    and     r12, r3, #255
    cmp     r0, #1
    cmpcs   r0, r12
    subne   r0, r0, r12
    bxne    lr
    lsr     r2, r2, #8
    lsr     r3, r3, #8
    b       3b
4:  ldrb    r2, [r0], #1
    ldrb    r3, [r1], #1
    cmp     r2, #1
    cmpcs   r2, r3
    beq     4b
    sub     r0, r2, r3
    bx      lr
    .size   __wrap_strcmp, . - __wrap_strcmp
