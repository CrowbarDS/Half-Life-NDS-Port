// The lamp-on-the-DSP probe's DSP program: the start, the loop that takes
// the ARM9's commands, and its memory. The kernels are in kernels.s. No
// sound: the DSP does nothing else while it is timed.

#include <teak/asminc.h>

#include "proto.h"

#define APBP_STAT 0x80d6
#define APBP_CMD0_NEW 0x100

    .section .bss.dl_main, "aw", %nobits
    .align 2
dl_command: .space 2
dl_arg1:    .space 2
dl_arg2:    .space 2
dl_answer:  .space 2
dl_left:    .space 2

// What the ARM9 writes and reads, by PDATA (asked for by DL_CMD_INFO).
    .section .bss.dl_data, "aw", %nobits
    .align 2
    .global dlGridIn, dlGridOut, dlCrossIn, dlCrossOut, dlAbs, dlCount
dlGridIn:   .space DL_GRID_IN_WORDS * 2
dlGridOut:  .space DL_GRID_OUT_WORDS * 2
dlCrossIn:  .space DL_CROSS_IN_WORDS * 2
dlCrossOut: .space DL_CROSS_MOST * 2
dlAbs:      .space 2 * DL_LINES * 2
dlCount:    .space 2

BEGIN_ASM_FUNC main

    call    teakInit, always

.Lmain_loop:
    mov     APBP_STAT, r0
    tst0    APBP_CMD0_NEW, [r0]
    br      .Lmain_loop, eq

    // The arguments are written before the command, so they are there.
    clr     a0, always
    call    apbpReceiveData, always
    mov     a0l, [dl_command]
    mov     0x1, a0
    call    apbpReceiveData, always
    mov     a0l, [dl_arg1]
    mov     0x2, a0
    call    apbpReceiveData, always
    mov     a0l, [dl_arg2]
    clr     a0, always
    mov     a0l, [dl_answer]

    mov     [dl_command], a0
    cmp     DL_CMD_PING, a0
    br      .Lcmd_ping, eq
    cmp     DL_CMD_INFO, a0
    br      .Lcmd_info, eq
    cmp     DL_CMD_GRID, a0
    br      .Lcmd_grid, eq
    cmp     DL_CMD_CROSS, a0
    br      .Lcmd_cross, eq
    br      .Lcmd_done, always

.Lcmd_ping:
    mov     DL_MAGIC, a0
    mov     a0l, [dl_answer]
    br      .Lcmd_done, always

.Lcmd_info:
    mov     [dl_arg1], a0
    mov     dlGridIn, a1
    cmp     DL_INFO_GRID_IN, a0
    br      .Lcmd_info_is, eq
    mov     dlGridOut, a1
    cmp     DL_INFO_GRID_OUT, a0
    br      .Lcmd_info_is, eq
    mov     dlCrossIn, a1
    cmp     DL_INFO_CROSS_IN, a0
    br      .Lcmd_info_is, eq
    mov     dlCrossOut, a1
.Lcmd_info_is:
    mov     a1l, [dl_answer]
    br      .Lcmd_done, always

// The grid's light, arg1 times over.
.Lcmd_grid:
    mov     [dl_arg1], a0
.Lgrid_more:
    cmp     0x0u8, a0
    br      .Lcmd_done, le
    mov     a0l, [dl_left]
    call    dlGrid, always
    mov     [dl_left], a0
    sub     0x1, a0
    br      .Lgrid_more, always

// The crossings: arg1 of them, arg2 times over.
.Lcmd_cross:
    mov     [dl_arg1], a0
    cmp     0x1, a0
    br      .Lcmd_done, lt
    cmp     DL_CROSS_MOST, a0
    br      .Lcmd_done, gt
    mov     a0l, [dlCount]
    mov     [dl_arg2], a0
.Lcross_more:
    cmp     0x0u8, a0
    br      .Lcmd_done, le
    mov     a0l, [dl_left]
    call    dlCross, always
    mov     [dl_left], a0
    sub     0x1, a0
    br      .Lcross_more, always

// Answered: register 1 first (nothing in it), then the answer.
.Lcmd_done:
    mov     0x1, a0
    clr     a1, always
    call    apbpSendData, always
    clr     a0, always
    mov     [dl_answer], a1
    call    apbpSendData, always
    br      .Lmain_loop, always
