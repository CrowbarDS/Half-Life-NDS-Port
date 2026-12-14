/* What the DSi's DSP program and everything that talks to it agree on: the
 * commands, the sizes of the rings. Nothing but numbers: the
 * program's assembly includes this as well as the C that models it
 * (hl_dsp.h) and the ARM9 that feeds it. */
#ifndef HL_DSP_PROTO_H
#define HL_DSP_PROTO_H

#define HL_DSP_MAGIC 0x484D /* "HM": the answer to a ping (the game's rooms) */

/* The speakers' port takes two pairs from the program for each of the
 * speakers' samples (measured on a DSi: 65,448 a second with them at 32,728
 * Hz), so the program's tick is twice their rate: 95,210 a second at 47,605
 * Hz. A sample of the room, at half the speakers' rate (23,802 Hz: the
 * game's own is 22,050), is then worked out every 2^HL_DSP_TICK_SHIFT
 * ticks, and drawn across them. */
#define HL_DSP_TICK_SHIFT 2
#define HL_DSP_TICKS (1 << HL_DSP_TICK_SHIFT)

/* The mix the room is fed (mono, at the room's rate), in a ring: the ARM9
 * writes samples into it, then the place it has written to (at
 * HL_DSP_INFO_SEND_WRITE), straight into the DSP's memory -- no command --
 * every few milliseconds. */
#define HL_DSP_SEND_WORDS 1024 /* 43 ms (a power of two) */

/* How far behind the newest sample sent the room reads, in samples: so that
 * what it adds reaches the speakers as late after the sound itself as it
 * should. The sound itself is played 512 output samples (256 here) after it
 * was captured; what the program works out goes through a ring of
 * HL_DSP_OUT_WORDS / 2 pairs (16 here) and the speakers' port's 8 pairs (2). The
 * program holds the most it sees behind over each HL_DSP_LAG_WINDOW samples
 * to this, a sample at a time, or at once if it is far out. (The most: when
 * the ARM9 passed the send on just after the ARM7 made it. The window is
 * long enough for that to happen in each, the ARM9's period being no whole
 * number of the ARM7's blocks.) */
#define HL_DSP_SEND_LAG 238
#define HL_DSP_LAG_WINDOW 4096
#define HL_DSP_LAG_JUMP 16

/* Commands: the number in register 0, its arguments in registers 1 and 2
 * (written first). Every command is answered in register 0, with the number
 * of the tick it took effect before in register 1 (which is how the tests
 * line the model up with the program). */
#define HL_DSP_CMD_PING 1    /* -> HL_DSP_MAGIC */
#define HL_DSP_CMD_INFO 2    /* arg1: HL_DSP_INFO_* -> a DSP data address */
#define HL_DSP_CMD_ROOM 7    /* the room's numbers, written first at HL_DSP_INFO_ROOM: copied, and taken once
                              * what the last room adds has faded out */
#define HL_DSP_CMD_STATUS 8  /* -> times the speakers' port went short since last asked */
#define HL_DSP_CMD_HEARD 9   /* -> the loudest sample sent since last asked */
#define HL_DSP_CMD_CLIPPED 10 /* -> samples put out at the limit since last asked */
#define HL_DSP_CMD_SLIPS 11  /* -> times the send was found empty or its lag put right since last asked */

#define HL_DSP_INFO_SEND 1
#define HL_DSP_INFO_ROOM 2
#define HL_DSP_INFO_SEND_WRITE 3

/* The room's numbers (HlDspRoom.hpp works them out as the ARM7's own rooms
 * have them: HlRoomDsp.hpp), HL_DSP_ROOM_WORDS words at HL_DSP_INFO_ROOM, in
 * this order: */
#define HL_DSP_ROOM_RVB_LEN1 0 /* the reverb's two lines (samples; 0: no reverb) */
#define HL_DSP_ROOM_RVB_LEN2 1
#define HL_DSP_ROOM_RVB_FB 2   /* ... how much goes round (256ths) */
#define HL_DSP_ROOM_RVB_NEW 3  /* ... dulled: 256ths of what comes round, the rest of the last (256: not) */
#define HL_DSP_ROOM_DLY_LEN 4  /* the echo's line (samples; 0: none) */
#define HL_DSP_ROOM_DLY_FB 5   /* ... how much comes back (256ths) */
#define HL_DSP_ROOM_DLY_LOW 6  /* ... dulled (1) -- the game's own: half of what comes back, a quarter of each of the
                                * two before -- or not (0) */
#define HL_DSP_ROOM_ZERO 7     /* what of the lines is the mix at once (256ths): the ARM7's, taken away here */
#define HL_DSP_ROOM_LEFT_LEN 8 /* the left side late by this (samples) */
#define HL_DSP_ROOM_WORDS 9

/* The lines' room: the most the game's rooms ask, at 23,802 Hz. */
#define HL_DSP_RVB1_WORDS 2142 /* 90 ms (cavern large) */
#define HL_DSP_RVB2_WORDS 1521 /* ... the second, 0.71 of the first */
#define HL_DSP_DLY_WORDS 9045  /* 380 ms (big 3) */
#define HL_DSP_LEFT_WORDS 1200 /* more than 50 ms (weirdo 1-3, water 3) */

/* What a room adds fades by this (256ths) a sample of it, on a change. */
#define HL_DSP_FADE_Q8 8

/* What has been worked out and not yet sent to the speakers: pairs, in a
 * ring between the program's main loop (which fills it) and the interrupt
 * that feeds the speakers' port (which only empties it). */
#define HL_DSP_OUT_WORDS 128

#endif
