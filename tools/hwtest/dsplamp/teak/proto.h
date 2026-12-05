/* The lamp-on-the-DSP probe: what the ARM9 and the DSP program agree on.
 * Read by the Teak assembly (through the C preprocessor), the ARM9 probe and
 * the host's simulator alike: defines only. */
#ifndef DSPLAMP_PROTO_H
#define DSPLAMP_PROTO_H

#define DL_MAGIC 0x4C41 /* the answer to a ping */

/* Commands, in the command register; arguments in registers 1 and 2. The
 * answer comes back in register 0 (register 1 first: 0). */
#define DL_CMD_PING 1
#define DL_CMD_INFO 2  /* arg1: which buffer (DL_INFO_*): its address */
#define DL_CMD_GRID 3  /* arg1: how many times */
#define DL_CMD_CROSS 4 /* arg1: how many items, arg2: how many times */

#define DL_INFO_GRID_IN 0
#define DL_INFO_GRID_OUT 1
#define DL_INFO_CROSS_IN 2
#define DL_INFO_CROSS_OUT 3

/* The grid's light: columns, rows, rad16, gain, then sd[DL_LINES] and
 * td[DL_LINES] (shared/HlLampGrid.hpp's begin and lampAdd). Out: a word a
 * crossing, DL_LINES to a column, as LampGrid's add_[m][k]. */
#define DL_LINES 13
#define DL_GRID_COLUMNS 0
#define DL_GRID_ROWS 1
#define DL_GRID_RAD 2
#define DL_GRID_GAIN 3
#define DL_GRID_SD 4
#define DL_GRID_TD (DL_GRID_SD + DL_LINES)
#define DL_GRID_IN_WORDS (DL_GRID_TD + DL_LINES)
#define DL_GRID_OUT_WORDS (DL_LINES * DL_LINES)

/* The crossings: four words an item (from, to, along, whole), one out. */
#define DL_CROSS_MOST 256
#define DL_CROSS_IN_WORDS (4 * DL_CROSS_MOST)

/* The data word (page 0, in the bottom of the stack's room, which a stack
 * this shallow never reaches) the divide steps read their divisor from. */
#define DL_DIVISOR 0x10

#endif
