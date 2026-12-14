/* What the DSi's DSP does for the game's sound: the room's reverb and echo
 * (the room effects' Enhanced).
 *
 * This file is the DSP program's MODEL. The program itself is assembly
 * (the .s files in teak/source), written to give the same samples as this,
 * bit for bit: the host tests run this, and the simulator's harness (tools/dspsim) runs
 * both -- the real program in an emulated DSP -- and compares every pair
 * that comes out. Anything the program is to do is written here first.
 * (What the two share by name -- the numbers of the commands, the sizes of
 * the rings -- is in hl_dsp_proto.h, which both include.) On the DSP the
 * pairs are worked out by the main loop into a small ring (hlDspFill) and
 * only handed to the speakers by the interrupt (hlDspPull): a pair that
 * takes long to work out is then a moment's delay, not a missed sample. It
 * is plain C in the DSP's own terms: 16-bit words, 32-bit sums.
 *
 * It is the game's rooms' reverb and echo, as the ARM7 works them out for
 * Classic (shared/HlRoomDsp.hpp, RoomDsp::lowSample), sample for sample:
 * two reverb lines, an echo fed with the mix and the reverb, each dulled
 * as the game's are, what of them is the mix at once taken away (the ARM7
 * makes the sound itself that much louder), all of it faded out and in
 * again when the room changes. The ARM7 sends the mix, as it has it, at
 * half the output rate (23802 Hz); the ARM9 passes it on every few
 * milliseconds. What comes out is drawn back up in straight lines, as the
 * ARM7's is, the left side late by the room's lateness, and four times as
 * loud: the DSi gives the DSP a quarter of the speakers. Only the room is
 * put out: the sound itself is coming out of the ordinary channels.
 */
#ifndef HL_DSP_H
#define HL_DSP_H

#include <stdint.h>

#include "hl_dsp_proto.h"

static int16_t hlSendRing[HL_DSP_SEND_WORDS];
static int16_t hlOutRing[HL_DSP_OUT_WORDS];
static volatile uint16_t hlOutRead, hlOutWrite;
static int16_t hlPortL, hlPortR;
static uint16_t hlStarved;

/* The send: where the ARM9 has written to (it writes this itself), where
 * the room reads; the most found behind over a window, how far into it, and
 * samples to wait before reading on. */
static volatile uint16_t hlSendWrite;
static uint16_t hlSendRead, hlLagMost, hlLagAt, hlLagHold;
static int16_t hlSendLast;
static uint16_t hlTick, hlHeard, hlClipped, hlSlips;
static int16_t hlOutL, hlOutR;

/* The room: its numbers as the ARM9 writes them, as copied when it said
 * so, and as taken; whether one is waiting, and how loud what is added is
 * (out of 256: faded on a change). */
static uint16_t hlRoomBlock[HL_DSP_ROOM_WORDS];
static int16_t hlRoomNext[HL_DSP_ROOM_WORDS];
static int16_t hlRoom[HL_DSP_ROOM_WORDS];
static int16_t hlPending, hlWetGain;
/* Its lines (emptied when a room is taken), where each is, and what each
 * one's dulling holds. */
static int16_t hlRvb1[HL_DSP_RVB1_WORDS], hlRvb2[HL_DSP_RVB2_WORDS];
static int16_t hlDly[HL_DSP_DLY_WORDS];
static int16_t hlLeft[HL_DSP_LEFT_WORDS];
static uint16_t hlRvbAt1, hlRvbAt2, hlDlyAt, hlLeftAt;
static int16_t hlRvbLast1, hlRvbLast2, hlDlyLast, hlDlyLast2;
/* What it puts out, at the room's rate: the last and the new, each side. */
static int16_t hlWetFrom, hlWetTo, hlLeftFrom, hlLeftTo;

static void hlRoomClear(void)
{
    uint16_t i;
    for (i = 0; i < HL_DSP_RVB1_WORDS; i++)
        hlRvb1[i] = 0;
    for (i = 0; i < HL_DSP_RVB2_WORDS; i++)
        hlRvb2[i] = 0;
    for (i = 0; i < HL_DSP_DLY_WORDS; i++)
        hlDly[i] = 0;
    for (i = 0; i < HL_DSP_LEFT_WORDS; i++)
        hlLeft[i] = 0;
    hlRvbAt1 = hlRvbAt2 = hlDlyAt = hlLeftAt = 0;
    hlRvbLast1 = hlRvbLast2 = hlDlyLast = hlDlyLast2 = 0;
}

__attribute__((unused)) static void hlDspInit(void)
{
    uint16_t i;
    for (i = 0; i < HL_DSP_ROOM_WORDS; i++)
        hlRoom[i] = hlRoomNext[i] = 0;
    hlRoomClear();
    hlOutRead = 0;
    hlOutWrite = 0;
    hlPortL = hlPortR = 0;
    hlStarved = 0;
    hlSendRead = 0;
    hlSendWrite = 0;
    hlLagMost = hlLagAt = hlLagHold = 0;
    hlSendLast = 0;
    hlTick = hlHeard = hlClipped = hlSlips = 0;
    hlOutL = hlOutR = 0;
    hlPending = 0;
    hlWetGain = 256;
    hlWetFrom = hlWetTo = hlLeftFrom = hlLeftTo = 0;
}

#define HL16(wide) ((int16_t)(wide))

/* Held within sixteen bits, as the ARM7's is. */
static int32_t hlClamp(int32_t value)
{
    if (value > 32767)
        value = 32767;
    if (value < -32768)
        value = -32768;
    return value;
}

/* The room's numbers taken: each line's length held within its line, and
 * the lines emptied. */
static void hlApply(void)
{
    uint16_t i;
    for (i = 0; i < HL_DSP_ROOM_WORDS; i++)
        hlRoom[i] = hlRoomNext[i];
    if (hlRoom[HL_DSP_ROOM_RVB_LEN1] < 1 || hlRoom[HL_DSP_ROOM_RVB_LEN1] > HL_DSP_RVB1_WORDS ||
        hlRoom[HL_DSP_ROOM_RVB_LEN2] < 1 || hlRoom[HL_DSP_ROOM_RVB_LEN2] > HL_DSP_RVB2_WORDS)
        hlRoom[HL_DSP_ROOM_RVB_LEN1] = hlRoom[HL_DSP_ROOM_RVB_LEN2] = 0;
    if (hlRoom[HL_DSP_ROOM_DLY_LEN] < 0 || hlRoom[HL_DSP_ROOM_DLY_LEN] > HL_DSP_DLY_WORDS)
        hlRoom[HL_DSP_ROOM_DLY_LEN] = 0;
    if (hlRoom[HL_DSP_ROOM_LEFT_LEN] < 0 || hlRoom[HL_DSP_ROOM_LEFT_LEN] >= HL_DSP_LEFT_WORDS)
        hlRoom[HL_DSP_ROOM_LEFT_LEN] = 0;
    hlRoomClear();
}

/* One sample of the mix through the reverb and the echo: what they add,
 * faded, less what of it is the mix at once. RoomDsp::lowSample's, to the
 * bit (shifts down are a division towards minus infinity, as the ARM's). */
static int16_t hlLowSample(int16_t m)
{
    int32_t added = 0, d1, d2, in1, in2, d, was, in;
    if (hlPending != 0)
    {
        hlWetGain -= HL_DSP_FADE_Q8;
        if (hlWetGain <= 0)
        {
            hlWetGain = 0;
            hlApply();
            hlPending = 0;
        }
    }
    else if (hlWetGain < 256)
    {
        hlWetGain += HL_DSP_FADE_Q8;
    }
    if (hlRoom[HL_DSP_ROOM_RVB_LEN1] != 0)
    {
        d1 = hlRvb1[hlRvbAt1];
        d2 = hlRvb2[hlRvbAt2];
        d1 = ((int32_t)hlRoom[HL_DSP_ROOM_RVB_NEW] * d1 + (int32_t)(256 - hlRoom[HL_DSP_ROOM_RVB_NEW]) * hlRvbLast1) >> 8;
        d2 = ((int32_t)hlRoom[HL_DSP_ROOM_RVB_NEW] * d2 + (int32_t)(256 - hlRoom[HL_DSP_ROOM_RVB_NEW]) * hlRvbLast2) >> 8;
        hlRvbLast1 = HL16(d1);
        hlRvbLast2 = HL16(d2);
        in1 = hlClamp(m + ((d1 * hlRoom[HL_DSP_ROOM_RVB_FB]) >> 8));
        in2 = hlClamp(m + ((d2 * hlRoom[HL_DSP_ROOM_RVB_FB]) >> 8));
        hlRvb1[hlRvbAt1] = HL16(in1);
        hlRvb2[hlRvbAt2] = HL16(in2);
        hlRvbAt1++;
        if (hlRvbAt1 >= (uint16_t)hlRoom[HL_DSP_ROOM_RVB_LEN1])
            hlRvbAt1 = 0;
        hlRvbAt2++;
        if (hlRvbAt2 >= (uint16_t)hlRoom[HL_DSP_ROOM_RVB_LEN2])
            hlRvbAt2 = 0;
        added += (in1 * 11 + in2 * 11) >> 6;
    }
    if (hlRoom[HL_DSP_ROOM_DLY_LEN] != 0)
    {
        d = hlDly[hlDlyAt];
        was = d;
        if (hlRoom[HL_DSP_ROOM_DLY_LOW] != 0)
            d = (2 * d + hlDlyLast + hlDlyLast2) >> 2;
        hlDlyLast2 = hlDlyLast;
        hlDlyLast = HL16(was);
        in = hlClamp(m + added + ((d * hlRoom[HL_DSP_ROOM_DLY_FB]) >> 8));
        hlDly[hlDlyAt] = HL16(in);
        hlDlyAt++;
        if (hlDlyAt >= (uint16_t)hlRoom[HL_DSP_ROOM_DLY_LEN])
            hlDlyAt = 0;
        added += in >> 2;
    }
    added -= ((int32_t)m * hlRoom[HL_DSP_ROOM_ZERO]) >> 8;
    return HL16((hlClamp(added) * hlWetGain) >> 8);
}

/* The next sample of the send, read as far behind the newest as it should
 * be (HL_DSP_SEND_LAG): over each window, the most found behind is held to
 * it, a sample at a time (one read twice, or one passed over), or at once
 * if it is far out. Found empty, the last fades. */
static int16_t hlSendNext(void)
{
    int16_t behind, wrong, m;
    int32_t wide;
    behind = (int16_t)((hlSendWrite - hlSendRead) & (HL_DSP_SEND_WORDS - 1));
    if ((uint16_t)behind > hlLagMost)
        hlLagMost = (uint16_t)behind;
    if (hlLagHold != 0)
    {
        hlLagHold--;
        m = hlSendLast;
    }
    else if (behind == 0)
    {
        /* Nothing new: three quarters of the last, towards nothing -- dying
         * to silence; held, it would build up round the echo. */
        if (hlSlips < 0x7FFF)
            hlSlips++;
        wide = 3 * (int32_t)hlSendLast;
        m = (int16_t)(wide < 0 ? -((-wide) >> 2) : wide >> 2);
    }
    else
    {
        m = hlSendRing[hlSendRead];
        hlSendRead = (hlSendRead + 1) & (HL_DSP_SEND_WORDS - 1);
        behind--;
    }
    hlLagAt++;
    if (hlLagAt >= HL_DSP_LAG_WINDOW)
    {
        wrong = (int16_t)(hlLagMost - HL_DSP_SEND_LAG);
        hlLagAt = 0;
        hlLagMost = 0;
        if (wrong > 1 || wrong < -1)
        {
            if (hlSlips < 0x7FFF)
                hlSlips++;
            if (wrong > HL_DSP_LAG_JUMP || wrong < -HL_DSP_LAG_JUMP)
            {
                if (wrong < 0)
                    hlLagHold = (uint16_t)(-wrong);
                else
                {
                    if (wrong > behind)
                        wrong = behind;
                    hlSendRead = (hlSendRead + wrong) & (HL_DSP_SEND_WORDS - 1);
                }
            }
            else if (wrong < 0)
                hlLagHold = 1;
            else if (behind != 0)
                hlSendRead = (hlSendRead + 1) & (HL_DSP_SEND_WORDS - 1);
        }
    }
    hlSendLast = m;
    if (m > (int16_t)hlHeard)
        hlHeard = (uint16_t)m;
    return m;
}

/* What is put out: four times as loud (the DSi gives the DSP a quarter of
 * the speakers), at the limit counted. */
static int16_t hlOut(int32_t value)
{
    value *= 4;
    if (value > 32767 || value < -32768)
    {
        if (hlClipped < 0x7FFF)
            hlClipped++;
        value = hlClamp(value);
    }
    return HL16(value);
}

/* One pair of samples out: hlOutL and hlOutR. */
static void hlDspTick(void)
{
    int16_t k;
    int32_t wide;
    uint16_t back;

    k = (int16_t)(hlTick & (HL_DSP_TICKS - 1));
    if (k == 0)
    {
        /* A new sample of the room every HL_DSP_TICKS ticks (and the left
         * side's, from so far back)... */
        hlWetFrom = hlWetTo;
        hlWetTo = hlLowSample(hlSendNext());
        hlLeft[hlLeftAt] = hlWetTo;
        back = (uint16_t)(hlLeftAt - hlRoom[HL_DSP_ROOM_LEFT_LEN]);
        if ((int16_t)back < 0)
            back = (uint16_t)(back + HL_DSP_LEFT_WORDS);
        hlLeftFrom = hlLeftTo;
        hlLeftTo = hlLeft[back];
        hlLeftAt++;
        if (hlLeftAt == HL_DSP_LEFT_WORDS)
            hlLeftAt = 0;
    }
    /* ... and a straight line to it over them: (k + 1) quarters of the way,
     * as the ARM7 draws its own over its two. */
    wide = ((int32_t)hlWetTo - hlWetFrom) * (k + 1);
    hlOutR = hlOut(hlWetFrom + (wide >> HL_DSP_TICK_SHIFT));
    wide = ((int32_t)hlLeftTo - hlLeftFrom) * (k + 1);
    hlOutL = hlOut(hlLeftFrom + (wide >> HL_DSP_TICK_SHIFT));
    hlTick++;
}

/* The main loop's part: work out pairs until the ring between it and the
 * interrupt is full. */
__attribute__((unused)) static void hlDspFill(void)
{
    while (1)
    {
        uint16_t next = hlOutWrite + 2;
        if (next >= HL_DSP_OUT_WORDS)
            next = 0;
        if (next == hlOutRead)
            return;
        hlDspTick();
        hlOutRing[hlOutWrite] = hlOutL;
        hlOutRing[hlOutWrite + 1] = hlOutR;
        hlOutWrite = next;
    }
}

/* The interrupt's part: the next pair for the speakers, in hlPortL and
 * hlPortR. If the main loop has not kept up there is none; then the last
 * pair is sent again, a quarter quieter each time, so that falling behind is
 * a dip and not a bang. (Shifted towards nothing, so it dies to silence.) */
__attribute__((unused)) static void hlDspPull(void)
{
    int32_t wide;
    if (hlOutRead != hlOutWrite)
    {
        uint16_t next = hlOutRead + 2;
        hlPortL = hlOutRing[hlOutRead];
        hlPortR = hlOutRing[hlOutRead + 1];
        if (next >= HL_DSP_OUT_WORDS)
            next = 0;
        hlOutRead = next;
        return;
    }
    if (hlStarved < 0x7FFF)
        hlStarved++;
    wide = hlPortL;
    wide = wide < 0 ? -((-wide) >> 2) : wide >> 2;
    hlPortL = HL16((int32_t)hlPortL - wide);
    wide = hlPortR;
    wide = wide < 0 ? -((-wide) >> 2) : wide >> 2;
    hlPortR = HL16((int32_t)hlPortR - wide);
}

/* What a command does, and its answer. */
__attribute__((unused)) static uint16_t hlDspCommand(uint16_t command, uint16_t arg1, uint16_t arg2)
{
    uint16_t answer = 0;
    (void)arg1;
    (void)arg2;
    if (command == HL_DSP_CMD_PING)
    {
        answer = HL_DSP_MAGIC;
    }
    else if (command == HL_DSP_CMD_ROOM)
    {
        /* Copied now (the ARM9 may write another before it is taken), taken
         * once what is added has faded out. */
        uint16_t i;
        for (i = 0; i < HL_DSP_ROOM_WORDS; i++)
            hlRoomNext[i] = (int16_t)hlRoomBlock[i];
        hlPending = 1;
    }
    else if (command == HL_DSP_CMD_STATUS)
    {
        answer = hlStarved;
        hlStarved = 0;
    }
    else if (command == HL_DSP_CMD_HEARD)
    {
        answer = hlHeard;
        hlHeard = 0;
    }
    else if (command == HL_DSP_CMD_CLIPPED)
    {
        answer = hlClipped;
        hlClipped = 0;
    }
    else if (command == HL_DSP_CMD_SLIPS)
    {
        answer = hlSlips;
        hlSlips = 0;
    }
    return answer;
}

#endif
