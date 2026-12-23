@ ChaCha20 (RFC 8439), whole blocks of 64 bytes.
@
@ void hlDlCipherWords(std::uint32_t state[16], const void *in, void *out, std::uint32_t blocks)
@
@ `out` = `in` XOR the keystream from state[12] on, which is moved past what
@ was used. Both on a word; `out` may be `in`.
@
@ The rotations are left for the next use of the word, where the barrel
@ shifter does them for nothing: between quarter rounds a b word waits for a
@ ror #25 and a d word for a ror #24.
@
@ (In the DSi part of the program, by its section.)
    .syntax unified
    .cpu arm946e-s
    .arm
    .section .twl.text.hlDlCipherWords, "ax", %progbits
    .align 5
    .global hlDlCipherWords
    .type hlDlCipherWords, %function

    .macro QR a, b, c, d
    add \a, \a, \b, ror #25
    eor \d, \a, \d, ror #24
    add \c, \c, \d, ror #16
    eor \b, \c, \b, ror #25
    add \a, \a, \b, ror #20
    eor \d, \a, \d, ror #16
    add \c, \c, \d, ror #24
    eor \b, \c, \b, ror #20
    .endm

    .set STATE, 64
    .set IN, 68
    .set OUT, 72
    .set LEFT, 76

hlDlCipherWords:
    cmp r3, #0
    bxeq lr
    push {r3-r11, lr}
    sub sp, sp, #80
    str r0, [sp, #STATE]
    str r1, [sp, #IN]
    str r2, [sp, #OUT]
    str r3, [sp, #LEFT]
.Lblock:
    ldr r12, [sp, #STATE]
    add lr, r12, #32
    ldmia lr!, {r4-r7}              @ c
    add r8, sp, #32
    stmia r8!, {r4-r7}
    ldmia lr, {r4-r7}               @ d, waiting for its ror #24
    mov r4, r4, ror #8
    mov r5, r5, ror #8
    mov r6, r6, ror #8
    mov r7, r7, ror #8
    stmia r8, {r4-r7}
    ldmia r12, {r0-r7}
    mov r4, r4, ror #7
    mov r5, r5, ror #7
    mov r6, r6, ror #7
    mov r7, r7, ror #7
    ldrd r8, r9, [sp, #32]
    ldrd r10, r11, [sp, #48]
    mov r12, #10
    .align 5
.Lround:
    QR r0, r4, r8, r10
    QR r1, r5, r9, r11
    strd r8, r9, [sp, #32]
    strd r10, r11, [sp, #48]
    ldrd r8, r9, [sp, #40]
    ldrd r10, r11, [sp, #56]
    QR r2, r6, r8, r10
    QR r3, r7, r9, r11
    str r10, [sp, #56]
    ldr r10, [sp, #48]
    QR r0, r5, r8, r11
    QR r1, r6, r9, r10
    strd r8, r9, [sp, #40]
    str r10, [sp, #48]
    str r11, [sp, #60]
    ldrd r8, r9, [sp, #32]
    ldr r10, [sp, #52]
    ldr r11, [sp, #56]
    QR r2, r7, r8, r10
    QR r3, r4, r9, r11
    str r11, [sp, #56]
    mov r11, r10
    ldr r10, [sp, #48]
    subs r12, r12, #1
    bne .Lround
    strd r8, r9, [sp, #32]
    strd r10, r11, [sp, #48]

    ldr r12, [sp, #STATE]
    ldr lr, [sp, #IN]
    ldmia r12!, {r8-r11}
    add r0, r0, r8
    add r1, r1, r9
    add r2, r2, r10
    add r3, r3, r11
    ldmia lr!, {r8-r11}
    eor r0, r0, r8
    eor r1, r1, r9
    eor r2, r2, r10
    eor r3, r3, r11
    ldr r8, [sp, #OUT]
    stmia r8!, {r0-r3}
    ldmia r12!, {r0-r3}
    add r4, r0, r4, ror #25
    add r5, r1, r5, ror #25
    add r6, r2, r6, ror #25
    add r7, r3, r7, ror #25
    ldmia lr!, {r0-r3}
    eor r4, r4, r0
    eor r5, r5, r1
    eor r6, r6, r2
    eor r7, r7, r3
    stmia r8!, {r4-r7}
    add r9, sp, #32
    ldmia r9!, {r0-r3}
    ldmia r12!, {r4-r7}
    add r0, r0, r4
    add r1, r1, r5
    add r2, r2, r6
    add r3, r3, r7
    ldmia lr!, {r4-r7}
    eor r0, r0, r4
    eor r1, r1, r5
    eor r2, r2, r6
    eor r3, r3, r7
    stmia r8!, {r0-r3}
    ldmia r9, {r0-r3}
    ldmia r12, {r4-r7}
    add r0, r4, r0, ror #24
    add r1, r5, r1, ror #24
    add r2, r6, r2, ror #24
    add r3, r7, r3, ror #24
    add r4, r4, #1
    str r4, [r12]
    ldmia lr!, {r4-r7}
    eor r0, r0, r4
    eor r1, r1, r5
    eor r2, r2, r6
    eor r3, r3, r7
    stmia r8!, {r0-r3}
    str lr, [sp, #IN]
    str r8, [sp, #OUT]
    ldr r3, [sp, #LEFT]
    subs r3, r3, #1
    str r3, [sp, #LEFT]
    bne .Lblock
    add sp, sp, #80
    pop {r3-r11, pc}
    .size hlDlCipherWords, . - hlDlCipherWords
