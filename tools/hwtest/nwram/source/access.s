@ The probe's memory access kernels, one kind of access each, eight to a
@ turn so the loop costs little beside them. Counts are in words (loads
@ for hlChase) and must be a multiple of eight. Each returns its pointer
@ moved past what it touched (hlChase: the last address it read).
@
@ And the switch for MPU region 3 (0x03000000, 8 MB on a DSi: all of NWRAM),
@ which libnds sets up neither cached nor buffered.

    .syntax unified
    .arch   armv5te
    .cpu    arm946e-s
    .arm

    .section .text.access, "ax", %progbits
    .balign 32

@ const void *hlChase(const void *p, uint32_t loads): each load's address is
@ the word the last one read, so each waits for the one before it.
    .global hlChase
    .type   hlChase, %function
hlChase:
1:  ldr     r0, [r0]
    ldr     r0, [r0]
    ldr     r0, [r0]
    ldr     r0, [r0]
    ldr     r0, [r0]
    ldr     r0, [r0]
    ldr     r0, [r0]
    ldr     r0, [r0]
    subs    r1, r1, #8
    bne     1b
    bx      lr
    .size   hlChase, . - hlChase

@ const void *hlLoads(const void *p, uint32_t words): single loads in order,
@ none waiting for another's data.
    .global hlLoads
    .type   hlLoads, %function
hlLoads:
1:  ldr     r2, [r0], #4
    ldr     r3, [r0], #4
    ldr     r12, [r0], #4
    ldr     r2, [r0], #4
    ldr     r3, [r0], #4
    ldr     r12, [r0], #4
    ldr     r2, [r0], #4
    ldr     r3, [r0], #4
    subs    r1, r1, #8
    bne     1b
    bx      lr
    .size   hlLoads, . - hlLoads

@ const void *hlLoadBursts(const void *p, uint32_t words): eight words a load.
    .global hlLoadBursts
    .type   hlLoadBursts, %function
hlLoadBursts:
    push    {r4-r9}
1:  ldm     r0!, {r2-r9}
    subs    r1, r1, #8
    bne     1b
    pop     {r4-r9}
    bx      lr
    .size   hlLoadBursts, . - hlLoadBursts

@ void *hlStores(void *p, uint32_t words): single stores in order.
    .global hlStores
    .type   hlStores, %function
hlStores:
    mov     r2, r1
1:  str     r2, [r0], #4
    str     r2, [r0], #4
    str     r2, [r0], #4
    str     r2, [r0], #4
    str     r2, [r0], #4
    str     r2, [r0], #4
    str     r2, [r0], #4
    str     r2, [r0], #4
    subs    r1, r1, #8
    bne     1b
    bx      lr
    .size   hlStores, . - hlStores

@ void *hlStoreBursts(void *p, uint32_t words): eight words a store.
    .global hlStoreBursts
    .type   hlStoreBursts, %function
hlStoreBursts:
    push    {r4-r9}
    mov     r2, r1
    mov     r3, r1
    mov     r4, r1
    mov     r5, r1
    mov     r6, r1
    mov     r7, r1
    mov     r8, r1
    mov     r9, r1
1:  stm     r0!, {r2-r9}
    subs    r1, r1, #8
    bne     1b
    pop     {r4-r9}
    bx      lr
    .size   hlStoreBursts, . - hlStoreBursts

@ void hlDrainWriteBuffer(void): returns once every buffered store is done.
    .global hlDrainWriteBuffer
    .type   hlDrainWriteBuffer, %function
hlDrainWriteBuffer:
    mov     r0, #0
    mcr     p15, 0, r0, c7, c10, 4
    bx      lr
    .size   hlDrainWriteBuffer, . - hlDrainWriteBuffer

@ uint32_t hlRegionBits(void): the data cache bits (c2) in 0-7, the write
@ buffer bits (c3) in 8-15, the instruction cache bits in 16-23.
    .global hlRegionBits
    .type   hlRegionBits, %function
hlRegionBits:
    mrc     p15, 0, r0, c2, c0, 0
    mrc     p15, 0, r1, c3, c0, 0
    mrc     p15, 0, r2, c2, c0, 1
    and     r0, r0, #0xFF
    and     r1, r1, #0xFF
    and     r2, r2, #0xFF
    orr     r0, r0, r1, lsl #8
    orr     r0, r0, r2, lsl #16
    bx      lr
    .size   hlRegionBits, . - hlRegionBits

@ void hlSetRegion3(uint32_t cached, uint32_t buffered): region 3's data
@ cache and write buffer bits. The caller cleans and empties the data cache
@ around it, with interrupts off. (C1 B1 write-back, C1 B0 write-through,
@ C0 B1 uncached but buffered, C0 B0 uncached and unbuffered.)
    .global hlSetRegion3
    .type   hlSetRegion3, %function
hlSetRegion3:
    mov     r3, #0
    mcr     p15, 0, r3, c7, c10, 4
    mrc     p15, 0, r2, c2, c0, 0
    bic     r2, r2, #8
    cmp     r0, #0
    orrne   r2, r2, #8
    mcr     p15, 0, r2, c2, c0, 0
    mrc     p15, 0, r2, c3, c0, 0
    bic     r2, r2, #8
    cmp     r1, #0
    orrne   r2, r2, #8
    mcr     p15, 0, r2, c3, c0, 0
    mcr     p15, 0, r3, c7, c10, 4
    bx      lr
    .size   hlSetRegion3, . - hlSetRegion3
