// The game's DSP program (DSi): the room's reverb and echo (the room effects'
// Enhanced).
//
// All of it is assembly: this file is the start and the loop that takes the
// ARM9's commands; tick.s works a pair of samples out, reverb.s the room
// in it, irq.s hands the pairs to the speakers, data.s is its memory. What it must work out is written down in C in
// shared/dsp/hl_dsp.h, its model, and tools/dspsim holds the two against
// each other, sample for sample.
//
// (The library's own start-up code and its few set-up routines are called,
// once, at the start; nothing of theirs runs for a sample.)

#include <teak/asminc.h>

#include "hl_dsp_proto.h"
#include "macros.inc"

#define PORT_STAT 0x82c2
#define PORT_DATA 0x82c6
#define PORT_NOT_EMPTY 0x10
#define APBP_STAT 0x80d6
#define APBP_CMD0_NEW 0x100

    .section .bss.hl_main, "aw", %nobits
    .align 2
mn_command: .space 2
mn_arg1:    .space 2
mn_arg2:    .space 2
mn_answer:  .space 2

BEGIN_ASM_FUNC main

    call    teakInit, always

    // Nothing is anything yet. (Not the rings the ARM9 fills: what is in
    // them is not looked at until it says there is something.)
    mov     hlState, r0
    mov     HL_STATE_WORDS, a0
    clr     a1, always
.Lmain_clear:
    mov     a1l, [r0++]
    sub     0x1, a0
    br      .Lmain_clear, neq
    // (What a room adds, at its full: there is none yet.)
    mov     0x100, a0
    mov     a0l, [hlWetGain]

    // The speakers' port, asking for samples through CPU interrupt 1. One
    // pair of silence to start with: the interrupt is "the port has just
    // run out", and a port that has never had anything never runs out.
    clr     a0, always
    mov     0x1, a1
    call    btdmpSetupOutputSpeakers, always
    clr     a0, always
    mov     a0l, [PORT_DATA]
    mov     a0l, [PORT_DATA]
    call    cpuEnableInt1, always
    call    cpuEnableIrqs, always

.Lmain_loop:
    // Working out what is to be heard comes first, always; a command is
    // taken between two fillings of the ring.
    call    hlDspFill, always
    // The port found empty: it ran out before the interrupt got to it, and
    // it asks only when it runs out. It is started again from here.
    mov     PORT_STAT, r0
    tst0    PORT_NOT_EMPTY, [r0]
    br      .Lmain_fed, neq
    call    cpuDisableIrqs, always
    call    hlSendPair, always
    call    cpuEnableIrqs, always
.Lmain_fed:
    mov     APBP_STAT, r0
    tst0    APBP_CMD0_NEW, [r0]
    br      .Lmain_loop, eq

    // The arguments are written before the command, so they are there.
    clr     a0, always
    call    apbpReceiveData, always
    mov     a0l, [mn_command]
    mov     0x1, a0
    call    apbpReceiveData, always
    mov     a0l, [mn_arg1]
    mov     0x2, a0
    call    apbpReceiveData, always
    mov     a0l, [mn_arg2]
    clr     a0, always
    mov     a0l, [mn_answer]

    mov     [mn_command], a0
    cmp     HL_DSP_CMD_PING, a0
    br      .Lcmd_ping, eq
    cmp     HL_DSP_CMD_INFO, a0
    br      .Lcmd_info, eq
    cmp     HL_DSP_CMD_ROOM, a0
    br      .Lcmd_room, eq
    cmp     HL_DSP_CMD_STATUS, a0
    br      .Lcmd_status, eq
    cmp     HL_DSP_CMD_HEARD, a0
    br      .Lcmd_heard, eq
    cmp     HL_DSP_CMD_CLIPPED, a0
    br      .Lcmd_clipped, eq
    cmp     HL_DSP_CMD_SLIPS, a0
    br      .Lcmd_slips, eq
    br      .Lcmd_done, always

.Lcmd_ping:
    mov     HL_DSP_MAGIC, a0
    mov     a0l, [mn_answer]
    br      .Lcmd_done, always

// Where the ARM9 is to write: addresses in the DSP's data memory.
.Lcmd_info:
    mov     [mn_arg1], a0
    mov     hlRoomBlock, a1
    cmp     HL_DSP_INFO_ROOM, a0
    br      .Lcmd_info_is, eq
    mov     hlSendWrite, a1
    cmp     HL_DSP_INFO_SEND_WRITE, a0
    br      .Lcmd_info_is, eq
    mov     hlSendRing, a1
.Lcmd_info_is:
    mov     a1l, [mn_answer]
    br      .Lcmd_done, always

// The room: its numbers copied from where the ARM9 wrote them (it may write
// another before they are taken), taken once what is added has faded out
// (reverb.s).
.Lcmd_room:
.irp i, 0, 1, 2, 3, 4, 5, 6, 7, 8
    mov     [hlRoomBlock+\i], a0
    mov     a0l, [hlRoomNext+\i]
.endr
    mov     0x1, a0
    mov     a0l, [hlPending]
    br      .Lcmd_done, always

// How often the speakers went short since last asked.
.Lcmd_status:
    mov     [hlStarved], a0
    mov     a0l, [mn_answer]
    clr     a0, always
    mov     a0l, [hlStarved]
    br      .Lcmd_done, always

.Lcmd_heard:
    mov     [hlHeard], a0
    mov     a0l, [mn_answer]
    clr     a0, always
    mov     a0l, [hlHeard]
    br      .Lcmd_done, always

.Lcmd_clipped:
    mov     [hlClipped], a0
    mov     a0l, [mn_answer]
    clr     a0, always
    mov     a0l, [hlClipped]
    br      .Lcmd_done, always

.Lcmd_slips:
    mov     [hlSlips], a0
    mov     a0l, [mn_answer]
    clr     a0, always
    mov     a0l, [hlSlips]

// Answered: in register 1 the tick it took effect before (how the tests
// line the model up with the program), then the answer itself.
.Lcmd_done:
    mov     0x1, a0
    mov     [hlTick], a1
    call    apbpSendData, always
    clr     a0, always
    mov     [mn_answer], a1
    call    apbpSendData, always
    br      .Lmain_loop, always
