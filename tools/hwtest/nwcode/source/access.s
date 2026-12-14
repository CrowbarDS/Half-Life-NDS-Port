@ The switches for MPU region 3 (0x03000000, 8 MB on a DSi: all of NWRAM),
@ which libnds sets up with neither cache nor write buffer, and the reads of
@ what the MPU says of each region.

    .syntax unified
    .arch   armv5te
    .cpu    arm946e-s
    .arm

    .section .text.access, "ax", %progbits
    .balign 32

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

@ uint32_t hlCodeAccess(void): the instruction access permissions, four
@ bits a region (c5, the extended form).
    .global hlCodeAccess
    .type   hlCodeAccess, %function
hlCodeAccess:
    mrc     p15, 0, r0, c5, c0, 3
    bx      lr
    .size   hlCodeAccess, . - hlCodeAccess

@ uint32_t hlDataAccess(void): the same for data.
    .global hlDataAccess
    .type   hlDataAccess, %function
hlDataAccess:
    mrc     p15, 0, r0, c5, c0, 2
    bx      lr
    .size   hlDataAccess, . - hlDataAccess

@ uint32_t hlControl(void): the control register (c1): caches, TCMs and
@ the round-robin replacement bit (14).
    .global hlControl
    .type   hlControl, %function
hlControl:
    mrc     p15, 0, r0, c1, c0, 0
    bx      lr
    .size   hlControl, . - hlControl

@ void hlSetRegion3(uint32_t dataCached, uint32_t buffered, uint32_t codeCached):
@ region 3's data cache, write buffer and instruction cache bits. The caller
@ cleans and empties both caches around it, with interrupts off.
    .global hlSetRegion3
    .type   hlSetRegion3, %function
hlSetRegion3:
    mov     r3, #0
    mcr     p15, 0, r3, c7, c10, 4
    mrc     p15, 0, r12, c2, c0, 0
    bic     r12, r12, #8
    cmp     r0, #0
    orrne   r12, r12, #8
    mcr     p15, 0, r12, c2, c0, 0
    mrc     p15, 0, r12, c3, c0, 0
    bic     r12, r12, #8
    cmp     r1, #0
    orrne   r12, r12, #8
    mcr     p15, 0, r12, c3, c0, 0
    mrc     p15, 0, r12, c2, c0, 1
    bic     r12, r12, #8
    cmp     r2, #0
    orrne   r12, r12, #8
    mcr     p15, 0, r12, c2, c0, 1
    mcr     p15, 0, r3, c7, c10, 4
    bx      lr
    .size   hlSetRegion3, . - hlSetRegion3
