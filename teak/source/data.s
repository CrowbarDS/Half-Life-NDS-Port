// The program's memory: everything shared/dsp/hl_dsp.h (its model) keeps,
// under the same names -- the simulator reads some of it by name. A symbol
// is a word's address; `.space` counts bytes, two to a word.

#include "hl_dsp_proto.h"

    .section .bss.hl_state, "aw", %nobits
    .align 2

// What the ARM9 writes into: asked for by address (HL_DSP_CMD_INFO). The
// send is the bottom of the stack's room (words 0 to 0x4ff, the stack
// growing down from the top), which leaves the stack 256 words: tools/dspsim
// checks it never goes so deep.
    .global hlSendRing, hlRoomBlock
    .set    hlSendRing, 0
hlRoomBlock:    .space HL_DSP_ROOM_WORDS * 2

// The room's lines, one after another: emptied when a room is taken
// (reverb.s, hlApply).
    .global hlRvb1, hlRvb2, hlDly, hlLeft
hlRvb1:         .space HL_DSP_RVB1_WORDS * 2
hlRvb2:         .space HL_DSP_RVB2_WORDS * 2
hlDly:          .space HL_DSP_DLY_WORDS * 2
hlLeft:         .space HL_DSP_LEFT_WORDS * 2

// Everything from here to the end is cleared at the start (main.s):
// HL_STATE_WORDS words of it.
    .global hlState
hlState:
    .global hlOutRing, hlOutRead, hlOutWrite, hlPortL, hlPortR, hlStarved
hlOutRing:      .space HL_DSP_OUT_WORDS * 2
hlOutRead:      .space 2
hlOutWrite:     .space 2
hlPortL:        .space 2
hlPortR:        .space 2
hlStarved:      .space 2

// The send: where the ARM9 has written to (it writes this word itself,
// HL_DSP_INFO_SEND_WRITE), where the room reads; the most found behind over a
// window, how far into it, samples to wait, and the last read.
    .global hlSendWrite, hlSendRead, hlLagMost, hlLagAt, hlLagHold, hlSendLast
hlSendWrite:    .space 2
hlSendRead:     .space 2
hlLagMost:      .space 2
hlLagAt:        .space 2
hlLagHold:      .space 2
hlSendLast:     .space 2

    .global hlTick, hlHeard, hlClipped, hlSlips, hlOutL, hlOutR
hlTick:         .space 2
hlHeard:        .space 2
hlClipped:      .space 2
hlSlips:        .space 2
hlOutL:         .space 2
hlOutR:         .space 2

// The room: its numbers as copied when the ARM9 said, and as taken; whether
// one is waiting; how loud what is added is (out of 256).
    .global hlRoomNext, hlRoom, hlPending, hlWetGain
hlRoomNext:     .space HL_DSP_ROOM_WORDS * 2
hlRoom:         .space HL_DSP_ROOM_WORDS * 2
hlPending:      .space 2
hlWetGain:      .space 2

// Where each line is and what its dulling holds: HL_LINE_STATE_WORDS words,
// emptied with the lines.
    .global hlRvbAt1, hlRvbAt2, hlDlyAt, hlLeftAt, hlRvbLast1, hlRvbLast2, hlDlyLast, hlDlyLast2
hlRvbAt1:       .space 2
hlRvbAt2:       .space 2
hlDlyAt:        .space 2
hlLeftAt:       .space 2
hlRvbLast1:     .space 2
hlRvbLast2:     .space 2
hlDlyLast:      .space 2
hlDlyLast2:     .space 2

// What it puts out, at the room's rate: the last and the new, each side.
    .global hlWetFrom, hlWetTo, hlLeftFrom, hlLeftTo
hlWetFrom:      .space 2
hlWetTo:        .space 2
hlLeftFrom:     .space 2
hlLeftTo:       .space 2
