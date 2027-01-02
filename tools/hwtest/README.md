# Hardware probes

Small ROMs that answer questions only real hardware can answer (melonDS
emulates neither sound capture faithfully, nor the DSP's DMA, nor the bus
jams). Each is its own BlocksDS project:

    cd tools/hwtest/<probe>
    BLOCKSDS=/opt/wonderful/thirdparty/blocksds/core \
    BLOCKSDSEXT=/opt/wonderful/thirdparty/blocksds/external \
    WONDERFUL_TOOLCHAIN=/opt/wonderful make -j4

They were made for the custom ARM7 audio core (phase P0 of the audio plan).

## routing/ — the DS sound routing the room effect depends on

The ARM7 drives the channels, capture units and SOUNDCNT itself; the
automatic tests run at start, the listening ones on buttons (the screen says
which). Results on a DSi and a DS, 2026-10-28 (the same on both):

| Test | Result |
|---|---|
| 1. Capture of the left mixer with SOUNDCNT bit 12 set (Ch1 out of the mixer) | Ch1 in: mean 4096; Ch1 out: mean 0 -- **the capture is dry only** |
| 2. Capture into ARM7 WRAM | 512/512 words written, mean 4096 -- **works** |
| 3. Capture against Ch1's timer | always **8 samples ahead** (100/96 … 800/808): a fixed offset |
| 4. Pan with the speakers taking Ch1/Ch3 directly | by ear: fine (the core pans Ch1 hard left and Ch3 hard right either way) |
| 5. A tone through capture and Ch1/Ch3 against the plain mixer | by ear: the same |
| 6. Block timer (64 samples) and capture lock over minutes | DSi 232 s, DS 201 s: **0 late blocks**, the click never moved; gaps 57959..73113 ticks on a DSi, 62858..68214 on a DS (65536 ideal): at most ~0.23 ms (7 samples) of wobble |

A ring two or three 64-sample blocks deep has room to spare for that wobble.
So on a DS the room effect plays its wet signal on Ch1/Ch3, kept out of the
mixer, and takes the dry mix from the capture units: it never hears itself.

## dsp_bus/ — does feeding the DSP jam the bus? (DSi only)

The game feeds the DSP by writing words into the PDATA FIFO (the DSP's own
DMA moves them into its memory); NEA measured a jam with transfers the DSP
pulls itself through AHBM while a DMA feeds the geometry FIFO
(nitro-engine NEADisplayList.c). This probe runs the game's DSP program and
does 4 x 512 words written and read back per frame, alone, after, and during
a geometry-FIFO DMA (legacy and NDMA) of ~4000 4x4 matrix multiplies (a list
that makes no polygons: the first version drew more triangles than polygon
memory holds, and that choked the geometry engine on its own).

Results on a DSi, 2026-10-28, about 500 frames per condition:

| Condition | Fails |
|---|---|
| PDATA alone | 0 |
| DMA display list alone (DSP running) | 0 |
| NDMA display list alone | 0 |
| DMA list, then PDATA | 0 |
| NDMA list, then PDATA | 0 |
| PDATA **during** an NDMA list | 0 |
| PDATA **during** a legacy DMA list | 0 |

No stalls, no wrong data, no restarts. **The PDATA path does not jam**, even
fully overlapping. The rule that follows: the DSP is only ever given data by
the ARM9 through PDATA, never through AHBM -- and then the world's NDMA
display list can stay on while the DSP runs.

Note for writing such code: on hardware the PDATA registers must be driven
exactly as libnds does (PCFG before PADR for writes, PADR before PCFG for
reads, a short wait before each access, no waiting on the write-busy bit);
the probe's first version did not, and every transfer stalled on a DSi while
melonDS accepted it.

## divmath/ — what the divider and the square-root unit cost

Times each way of driving the units, in bus-clock ticks per call, and counts
wrong answers (the count must be 0). A goes to the next page:

1. The 64-bit divide: the old code, then STM/LDM with the IME guard, with the
   CPSR guard, and with no guard (about what an inline divide would run).
2. The root, and both units left in the wrong mode, which must restart cleanly.
3. 32-bit divides: the library's routine against the unit's 32-by-32 mode, by
   size of number.
4. A fixed wait instead of polling: the fewest idle loops that still give right
   answers, what that costs, and what one loop fewer does.

The "cold" column empties the instruction cache before each call. melonDS does
not charge for that, so only a console's cold column means anything, and it is
what decides whether 32-bit divides should move to the hardware.

Results on a DSi, 2026-11-02, in bus ticks per call, every answer right. Not
yet run on a DS.

| 64-bit divide | Ticks |
|---|---|
| Old code | 78 |
| STM/LDM, IME guard | 61 |
| STM/LDM, CPSR guard | 54 |
| ... address by MOV and ADD, not a literal | 54 |
| ... and returning by `pop {r4, pc}` (2026-11-03, warm and cold) | 54 |
| STM/LDM, no guard | 52 |
| Left in the wrong mode (CPSR guard) | 61 |
| Fixed wait of 31 loops, no polling, no guard | 45 |

| 64-bit root | Ticks |
|---|---|
| Old code | 41 |
| STM, CPSR guard | 28 |
| ... address by MOV and ADD, not a literal | 28 |
| Left in the wrong mode | 36 |

| 32-bit divide, numerator/denominator bits | Library warm | Library cold | Hardware |
|---|---|---|---|
| 12/6 | 10.1 | 170.2 | 38 |
| 20/10 | 13.6 | 208.7 | 38 |
| 30/16 | 16.6 | 244.0 | 38 |
| 30/4 | 22.5 | 313.7 | 38 |
| 20/10 with the remainder | 17.6 | 232.9 | 38 |

What follows:

- The game uses STM/LDM with the CPSR guard: about 30% off both units.
- Polling stays. A fixed wait saves 7 ticks of 52, needs a count for each kind
  of console and has no margin: 30 loops gave wrong answers on the DSi, and
  melonDS needs 35, so a count right for the console is wrong in the emulator.
- Inlining would save little: without the guard the routine, called, is only 2
  ticks quicker, and that figure already leaves out the cost of a bare call.
- 32-bit divides stay in the library. It is 2 to 4 times quicker when in the
  cache and 4 to 8 times slower when not, so the unit only wins where the
  library's code is out of the cache often (about 1 call in 8 at 20/10).

## divcontract/ — the game's 64-bit divide against the library's

The routines of `source/HwMath.s`, reached through `--wrap` as in the game,
beside the library's: quotient and remainder, word for word, on the edge cases
(by zero, by -1, the largest and smallest numbers, top bits set) and on random
numbers of every width. It also checks that r4-r11 are kept, that the CPU's
interrupt bit comes back as it went in (on or off), and the root against one
worked out bit by bit. Every root is checked by integers alone, `r*r <= v <
(r+1)*(r+1)`, never through a double (53 bits cannot hold every 64-bit value:
a double's root of 9007199326062755 is one too high). The screen ends in PASS
or FAIL, with the first differences above it.

Roots of 2^62 and above are also counted apart. 2026-11-03: on a console,
PASS, 0 of 20439 wrong from 2^62 up, so `isqrt64` gives the unit the whole
range. melonDS gets every root below 2^62 right and 6997 of those 20439 one
too high: there the probe says FAIL, and the emulator is wrong, not the game.

## softdiv/ — a divide without the divider (Kuratius's method)

Times the game's 64-bit divide three ways, in bus-clock ticks per call, and
counts wrong answers (the count must be 0):

- **hardware**: the divider, as the game drove it until 2026-11-24;
- **C++**: `shared/HlSoftDiv.hpp`, by multiplies and shifts alone, as the
  compiler makes it, behind the same registers;
- **game**: the game's divide now (`source/HwMath.s`, linked as the game
  links it): the same steps written by hand;
- **library**: the compiler's `__aeabi_ldivmod` / `__aeabi_uldivmod`, which
  also gives the answers the others are checked against.

On the game's shapes of divide: a trace's fraction `(t << 30) / d`, a vector
made unit `(v << 12) / length`, a clip's place in its span (unsigned), and the
divider probe's mix of long numbers by short ones, some of whose quotients
have more than 32 bits (those the soft divide leaves to the library: the line
under the mix says how many). Everything under test is in ITCM, as the game's
is; the "cold" column empties the instruction cache before each call. A runs
the page again.

The host checks every answer against its own divide (`test_softdiv`: 51
million divides, all right; the estimate is put right by 5 steps at most, and
by none for 88% of them).

Results on the owner's consoles, 2026-11-24, in bus ticks per call, every
answer right (3 of the mix's 1024 left to the library):

| Warm (cold) | hardware | soft | library |
|---|---|---|---|
| DSi: trace | 54 (54) | 45 (45) | 152 (554) |
| DSi: unit | 54 (54) | 44 (44) | 95 (487) |
| DSi: anim | 54 (54) | 40 (40) | 94 (468) |
| DSi: mix | 54 (54) | 45 (46) | 137 (539) |
| DS mode: trace | 62 (62) | 91 (91) | 305 (684) |
| DS mode: unit | 62 (62) | 89 (89) | 191 (564) |
| DS mode: anim | 62 (62) | 80 (80) | 188 (546) |
| DS mode: mix | 62 (62) | 91 (92) | 274 (655) |

(The "soft" column is the C++ form; this run had no "game" line yet.) So
on a DSi the C++ form is a fifth faster than the hardware's, and on a DS a
half slower: its ARM9 runs at half the DSi's clock and the bus at the same,
so the same instructions cost it twice the ticks. On both it is two to six
times the library's, and cold it costs what it costs warm (in ITCM).

The hand-written form (the "game" line), in melonDS, warm: about 24 ticks on
a DSi and 45-49 on a DS, where melonDS gives the hardware 50 and 52. **Its
console figures are still to come.** `divcontract/` passes it in melonDS on
both (every answer, every register kept, the interrupt bit left alone).

## divtricks/ — Kuratius's tricks for the divider and the root

Ideas from Kuratius (2026-11-25), each timed on the game's shapes, in bus
ticks per call, with a count of wrong answers that must be 0:

- **a dirty count**: a word in DTCM that a user of a unit adds 1 to before it
  writes the unit and reads again after; if it moved, someone used the unit
  in between, and the sum is done again. The mode is always written, so that
  a sum's time never hangs on what the last user left;
- **a timed read**: the answer taken after a set wait instead of polling the
  busy bit. At start, with interrupts off, the probe finds the shortest wait
  after which every answer is right (as the game's boot test would), and the
  pages use it;
- **two divides at once**: a walk's step (two numbers by one distance) with
  the divider doing one while the soft divide does the other;
- **a bit at a time**: three instructions a bit, entered by a jump the
  numbers' sizes make (`shared/HlSoftDiv.hpp`'s `shiftDivide`), against the
  soft divide by the quotient's size; "smart" takes it up to the size where
  it stops being quicker;
- **roots without the unit**: `shared/HlSoftRoot.hpp` (`test_softroot` holds
  it to every 32-bit value), against the unit as the game drives it, polled
  with the count, and timed.

Page 1 is the single divides, 2 the curve by quotient size, 3 the pairs and
the roots, 4 what the wait sweep found ("a turn" is 2 instructions).

In melonDS (2026-11-26, not the reference), DS / DSi: the pair 85 / 36
against 111 / 56 for two soft divides; the soft root 49 / 25 for lengths and
29 / 15 for 32 bits, against the game's 38 / 34; the timed root 31 / 27. The
lone divider loses to the soft divide (DSi 50 against 24), and "smart" loses
on the game's shapes. **The console's figures are still to come.**

Page 5 (2026-11-26, Kuratius's idea) writes the root's value and mode in
three orders, interrupts off as in the game, each with its own wait: the
value then the mode always, the mode then the value, and the value then the
mode only if the unit is not in it. On the owner's consoles, turns of the
wait / bus ticks a root:

| | DS, left in 32 bits | DS, in 64 | DSi, in 32 | DSi, in 64 |
|---|---|---|---|---|
| value, mode | 5 / 31 | 5 / 31 | 10 / 25 | 10 / 25 |
| mode, value | 5 / 32 | 5 / 32 | 10 / 25 | 10 / 25 |
| value, mode if not in it | 5 / 37 | 2 / 27 | 10 / 29 | 6 / 22 |

The game's unit stays in 64 bits (nothing else takes roots): the last way,
13% quicker on a DS and 12% on a DSi, is the game's since.

## divsafe/ — keeping the divider and the root unit safe (libnds #413)

Five ways of keeping the units safe from whoever else uses them, for every
sum (divide 32/32, 64/32, 64/64; root of 32 and of 64 bits): (a) none, the
baseline; (b) a comutex held from operands to answer; (c) interrupts off
(the CPU's I bit) from operands to answer; (d) the user's id stored before
the operands and compared after the answer, done again if it changed
(software after 8 tries); (e) the answer checked by multiplying back,
software if it is wrong.

Each is timed quiet, then contended: a timer interrupt at 4 kHz (divide
32/32 + root of 32) and a second thread woken at 3 kHz (4 divides 64/64 + 4
roots of 64) use the units all the time, the same way; libnds switches
threads at every interrupt, so the thread cuts into the main one mid-sum.
In (b) the interrupt handler cannot wait for the mutex: it tries, and
leaves the sum if the mutex is held (counted as skips). It counts wrong
answers (main and the others'; 0 for b-e), retries and fallbacks, the
longest time (c) holds interrupts off, and each way with the sum started,
other work done, then read.

The tables are written to the card as `divsafe_DS.md` / `divsafe_DSi.md`,
ready to paste into the issue; the screen shows them a sum per page.

## dspmath/ — the ARM9's 16-bit multiplies

`shared/HlDsp.hpp`'s SMULxy, SMULWy, SMLAxy and SMLAWy, as ARM code, against
the plain arithmetic the host's tests check (`test_dsp`): over a million
answers on edge values and random numbers, "wrong" must be 0. Then, in CPU
cycles an item, warm: a Q12 value times a Q16 step >> 16 by SMULL or SMULWB,
and three Q14 products summed through 64 bits, in 32 bits, or by SMLABB.

On a console, 2026-11-03: PASS, 0 wrong, and in cycles an item:

| Loop | Cycles |
|---|---|
| scale, SMULL | 20.34 |
| scale, SMULWB | 18.03 |
| dot3, through 64 bits | 17.68 |
| dot3, in 32 bits | 16.73 |
| dot3, SMULBB and SMLABB | 16.53 |

So the game uses them: about a tenth off a time step's product and a sixteenth
off a bone's rotation.

## itcmswap/ — what bringing code into ITCM would cost

The two numbers `tools/icache_rank.py --by-phase` models an ITCM region
swapped by phase with: what copying code into ITCM costs, and what one miss
of the instruction cache costs. On the console, not the emulator, whose
timings are not the console's (melonDS does not even model the instruction
cache: its "one miss" is 0). In CPU cycles: a byte copied, or a line of the
cache.

- **memcpy warm**, **ldm/stm warm / cold / uncached** (4, 8, 16 KB): main
  RAM into ITCM, with libc's copy and with an LDM/STM of eight registers;
  the source in the data cache, out of it (cleaned and emptied first), and
  read through the uncached mirror.
- **chain cold / warm, one miss**: a chain of branches, one to each 32-byte
  line of main RAM, run with the instruction cache emptied and again warm;
  the difference per line is what a miss costs, to pass as `--miss-cycles`.

| Where | copy, cycles a byte | chain cold / warm, a line | one miss |
|---|---|---|---|
| DSi, 134 MHz (2026-11-21, first probe) | 3.18-3.30 (2.85 once), warm, cold or uncached alike | 93.1 / 54.6 | 38.5: too low, see below |
| DSi, 134 MHz (2026-11-21, a chain of 64) | 3.1-3.3 alike | 95.4 / 6.5 | **88.8** (0.66 us) |

A copy into ITCM runs at the speed of main RAM, cached or not: 8 KB is
about 0.2 ms on a DSi. The first probe's chain ran 192 lines through a cache
of 64 sets of 4: lines 64 apart fell in the same way (the replacement counter
is the whole cache's, it seems) and pushed each other out, so its warm run
still missed -- 54.6 cycles a line, where a cached branch takes a few. The
chain is now 64 lines, one to each set: warm, 6.5 cycles a line, and a miss
88.8 cycles, 0.66 us. A DS is not measured yet: its main RAM is the same, so
the same time is likely, half as many of its cycles.

## rtcom/ — can the game reach the 3DS's side? (3DS only)

On a 3DS, DS(i) mode is shown by TwlBg, the 3DS's own program. TWPatch makes
one from the console's own firmware; its builds keep **rtcom** on by default:
a byte channel from the DS's ARM7 to the 3DS's ARM11, through the clock's
serial port, that can upload a small ARM11 program and call it. This probe
asks what the 3DS features need (circle pad, gyroscope, widescreen):

1. Is it a 3DS (TWiLight's MCU test, DSi mode only), and does TwlBg answer
   rtcom? (`ping` must read `82`. Nothing is tried on a DSi or a DS: there the
   clock is a real chip.)
2. Does our ARM11 program (`arm11/payload.c`) upload and run, and do the
   three extra bytes in the clock's second alarm go both ways? How long does
   one exchange take, with the long and the short bit delay?
3. The top screen's scaler and window registers, read on the ARM11's side:
   once with the plain TwlBg, once with `Widescreen.cxi` (the probe's header
   is marked wide-capable, so TWiLight offers it 16:10 like the game). What
   differs tells the game which one is loaded.
4. The gyroscope on the ARM11's third I2C bus: which address (`D0`, `D2`)
   answers, its kind (ITG: WHO_AM_I at 0x00, MPU: at 0x75), its registers
   (R), its rates while the console turns (L).
5. The circle pad from the ARM7 itself, through the codec: the 3DS's stream
   (page 0xFB, register 0x01, 0x34 bytes, as Linux for the 3DS reads it; pad
   Y at 0x14, X at 0x24, 12 bits, 2048 the middle), as found (Up) and after
   setting page 0x67's sampling bits (Right; touch may stop until restart).
   If X and Y follow the pad, the game reads it with no rtcom at all.

Build it like the others (the ARM11 program is built and embedded first).
Buttons: A all of 1-4, L gyroscope live, R the bus check and the gyroscope's
registers (the infrared bridge's scratch register written and read back,
then 0xD0's registers), Up and Right the circle pad, Left every address of
I2C bus 3, Down the 3DS's own buttons live, B stop, SELECT next page.
Photograph each page.

First run on an Old 3DS, 2026-11-08 (TWPatch TwlBg, plain, not wide):

| Question | Answer |
|---|---|
| 3DS, rtcom | yes; ping `82` in 6 ms (one TwlBg frame at most) |
| Upload, echo | 1120 B in 714 ms; echo and the alarm's three bytes right both ways |
| One exchange | 0.85 ms with the long bit delay, 0.15 ms with the short |
| ARM11 reads | right (both paths agree); `0x1EC46000` gives the 3DS's buttons |
| Display, plain | window `0x28`..`0x167` (320 wide, centred in 400); scaler +4 `0x00C700FF` |
| Bus 3 | `0x9A` (infrared) and `0xD0` answer; `0xD2` does not |
| Gyroscope at `0xD0` | answers, but reads `00` at 0x00 and 0x75 (with SCL `1<<8`) |
| Codec, read register by register | nothing moved (that read the stream one byte, not 0x34) |

Still to run: the wide TwlBg, the bus check and dump with SCL `5<<8`, the
codec stream. melonDS (no 3DS) only checks the DSi path: `3DS: no`, the
MCU's 0x71 keeps `D2`, nothing sent to the clock.

## cardread/ — what a read of a map's archive costs during play

For the DS-mode map archives (docs/ds-memory-phase0.md): whether the world's
geometry can be read from the card a 4 KB page at a time while a map is
played. A DS reads its card on the ARM9 (DLDI), so the game waits for every
read; what matters is the worst read, not the mean.

The probe takes the card's biggest map archives (and c1a3, c2a5, c1a3a,
c2a2b1 when there), says how many fragments each file is in, and times
4 KB reads with FatFs's fast seek off and on: at random sector-aligned
places near the start (`near`) and in the last quarter (`far`), the same 4
bytes past a sector (`far+4`, a member on a word as archives are now),
one after the other (`seq`), 16 KB at once (`16K`), and the first read
after opening (`cold`). Least, mean, 95th percentile and most, in µs.
Everything is appended to `_nds/hl_nds/cardread.txt`; nothing else on the
card is written.

Fast seek is compiled into BlocksDS's FatFs (`FF_USE_FASTSEEK 1`) and is on
for a file only once it has a lookup table (`fatInitLookupCache`). NEA gives
each mounted archive a 2 KB one (NEANPAC.c), which holds 255 fragments.
For a file in more fragments than its table holds, `fatInitLookupCache`
returns the size it would need and leaves the half-made table on the file
(libnds 1.25.0, checked in its object code): seeks past the 255th fragment
would then follow it astray. The probe counts each archive's fragments on
a descriptor it closes at once, for that reason.

It also times the archives NEA's fragmented-archive test left in
`_nds/hl_nds/fragtest/` (nitro-engine `tests/npac_frag`, run with
`FRAGTEST_KEEP` beside `FRAGTEST_OK`): archives in 1, 200, 400 and 600
pieces, which a card written to over time may hold. Their far reads with
fast seek off are what a map archive costs when NEA falls back to no table.

NEA now looks at what `fatInitLookupCache` answers (NEANPAC.c): an archive in
more pieces than its table may hold -- 2 KB, 255 pieces, in DS mode; 4 KB,
511, in DSi mode -- is opened again with no table and seeks the slow way.
`tools/emu/fragcard.sh` runs that test in melonDS on a card image of its own.

Results: to be filled in (docs/ds-memory-phase0.md).

## fxprobe/ — the tricks the effects plan leans on

Each test captures the picture into bank D and reads it back, so the answers
are numbers on the bottom screen. After them, A shows each scene live and B
runs the tests again.

1. **Lines**: a triangle with two equal vertices: its width, alpha 15, fog
   (with a fogged quad beside it as a control), cut at the right edge of the
   screen, and one running through the near plane.
2. **A blended sprite over the 3D layer** with `BLDALPHA` 16/16 (the head-up
   display's setting): is it added, clamped at 31; does the back one of two
   sprites over each other show; is the backdrop added to as well?
3. **A DMA started by each horizontal blank writing `BG0HOFS`** from a table
   (`y % 16` left, then right): lines moved by their own amount, a line late,
   or other; and, moved right, whether the edge wraps or shows the backdrop.
   Then on DMA 1 (`dma1`), and on DMA 1 while the geometry FIFO is kept fed
   (`fed`) as the game feeds it: DMA 0 in its FIFO mode on a DS (NEA's
   display lists), NDMA 0 on a DSi (the world's). The underwater wobble
   (`source/render/WaterWobble`) is on DMA 1, and on a DSi only until the
   `fed` line on a DS says it can be on one. Two ways round it after: the
   scroll on DMA 0 (`fd0`; a DS fed by DMA 1, as NEA would have to be), and
   on a DSi the feed in blocks of 16 words, not 112 (`f16`). The number at
   the end of each fed line is how many times 2048 words were fed while the
   picture was caught (what short blocks cost). The title scrolls off the
   top of the screen to make room.

In melonDS (DS and DSi modes alike; the emulator is not the reference):

| Test | melonDS |
|---|---|
| Line width, slanted run | 1 pixel; 80 pixels for an 81-long run |
| Line at alpha 15 | red 15: blended |
| Fogged line, fogged quad | both fogged (an earlier run without the quad read the line unfogged) |
| Line over the edge, through the near plane | 56 of 56 pixels; drawn to the bottom row |
| Sprite 12 over 3D 10 / 25 | 22 / 31: added, clamped |
| Two sprites over each other | 22: the front one only |
| Sprite over the backdrop (6) | 18 |
| Per-line scroll | 190 lines right, 0 late (the 2 others: the bar's last rows) |
| ... on DMA 1 | the same |
| ... on DMA 1, the FIFO fed | DS: 19 right, 6 late, 167 other (DMA 0 holds it back); DSi: 190 right |
| ... on DMA 0, fed by DMA 1 (DS) or NDMA 0 (DSi) | 190 right on both; 8 to 10 times 2048 words fed |
| ... on DMA 1, a DSi fed 16 words at a time | 190 right; 8 times |
| Scrolled right | no wrap: the backdrop shows |

On the owner's DSi (2026-11-19): every line and sprite figure as in melonDS
(the lines' width, alpha, fog, edge and near plane; the sprite added and
clamped, the front one winning, the backdrop added to). The per-line scroll:
190 right on DMA 0 and on DMA 1 alone; **fed: 11 right, 13 late, 168 other**
-- unlike melonDS, the DSi's NDMA 0 feeding the FIFO holds DMA 1 back too.
Two more runs with the variants: fed 16 and 19 right; `fd0` (the scroll on
DMA 0) 13 and 14 -- no better; **`f16` (NDMA 0 in blocks of 16) 190 right**,
8 times 2048 words fed as in every run. The game and NEA feed the DSi's
FIFO 16 words at a time since. On a DS: not yet run.

## markpull/ — wall marks pulled toward the eye

A wall mark is drawn today with the "same depth" test (polygon bit 14), which
eats marks on a wall seen at a low angle (the mark probe's findings, measured
on a DSi: one pixel spans tens of units of depth there). This probe draws the
same marks pulled toward the eye along each corner's line of sight -- the
same pixels on the screen, only nearer -- with the ordinary depth test, and
measures what it costs: a mark drawn over something standing in front of its
wall by less than the pull.

- **P1 coverage**: five marks along a wall 1024 long, the eye 256 from its
  middle, at 90, 45, 20, 10 and 5 degrees: by the "same depth" test (`eq`),
  pulled 1/256, 1/128 or 1/64 of their distance, or by as much as the depth
  changes across two pixels there and 1/128 more (`2px`). The worst mark,
  the average, then each mark at 20 and 10 degrees with its size in pixels.
- **P2 bleed**: a surface 1 to 16 units in front of the wall over half a
  mark, at 45 and 20 degrees: how much of it the mark is drawn on (0 is
  right).

Results also go to `markpull.txt` at the root of the card. In melonDS (DSi
mode; it matched the DSi's W-buffer depth almost exactly in the mark probe):

| Coverage (worst / average) | eq | 1/256 | 1/128 | 1/64 | 2px |
|---|---|---|---|---|---|
| 90 degrees | 100 / 100 | 93 / 99 | 100 | 100 | 100 |
| 45 | 100 | 100 | 100 | 100 | 100 |
| 20 | 0 / 96 | 0 / 92 | 0 / 87 | 0 / 94 | 95 / 95 |
| 10 | 33 / 93 | 50 / 92 | 50 / 93 | 83 / 98 | 50 / 99 |
| 5 | 0 / 90 | 86 / 89 | 89 / 90 | 94 / 95 | 97 / 98 |

At 20 degrees the far marks (110, 48 and 26 pixels) are 60, 0, 0 by `eq`
and 0 pulled by a fixed part: one pixel there spans about 13 units of depth.
`2px`, whose pull grows with that, keeps them whole.

| Bleed onto a surface d in front | eq | 1/256 | 1/128 | 1/64 | 2px |
|---|---|---|---|---|---|
| 45 degrees, d 1 / 2 / 4 / 8 | 100 / 100 / 100 / 0 | 91 / 0 / 0 / 0 | 100 / 0 / 0 / 0 | 100 / 100 / 0 / 0 | 100 / 100 / 100 / 0 |
| 20 degrees, d 1 / 2 / 4 / 8 | 100 / 100 / 0 / 0 | 32 / 0 / 0 / 0 | 65 / 0 / 0 / 0 | 100 / 2 / 0 / 0 | 100 / 100 / 99 / 0 |

None bleed at 16. On the owner's DSi (DSi mode, 2026-11-19): every figure as
in melonDS within a point (worst at 5 degrees, 1/256: 87; 1/128: 90; 1/64:
95). On a DS: not yet run.

## ovlprobe/ — overlays: code that shares a region, read when it is wanted

The overlays of `tools/ovl.py` and `source/Overlay.*`, on their own: two
overlays in one region (`overlays.json`), `one` in Thumb and `two` in ARM,
each with code, constants, data and zeroed data. The linker script is the
installed BlocksDS one with the region put in (`ovl.py ld`), the link is
checked (`ovl.py check`), the overlays packed into NitroFS (`ovl.py pack`),
and the ROM checked to hold none of them in its ARM9 image (`ovl.py
romcheck`). `make`, then run `hl_ovlprobe.nds`; `./negative.sh` builds what
must be refused. `make OVL_MODE=rom` builds `hl_ovlprobe_rom.nds` instead,
with the overlays in the ROM's own ARM9 overlay table and its files, as
retail games have them (`ovl.py rom`, ndstool `-y9` and `-y`; the sums
stamped into the program by `ovl.py stamp`), and a file of NitroFS's own.

On the top screen, each a PASS or a FAIL:

- **pack**: the pack is found (`nitro:/ovl/arm9.ovl`) and is the program's.
- **table** (`OVL_MODE=rom`, in place of pack): each overlay's file is found
  by its id in the ROM's FAT and is of its size; how many overlays the
  header's table holds.
- **path** (`OVL_MODE=rom`): a file of NitroFS's own, read by its name: its
  id, after the overlays', still found.
- **one, two**: each answers as itself once loaded.
- **swaps**: 1000 loads, one then the other, every answer right. A stale
  instruction cache answers as the overlay before.
- **zeroed**: each load's zeroed data starts at 0, and its data as built.
- **heap**: no heap taken by a load.
- **irq**: a timer's interrupt went on through the loads.
- **twl** (DSi): DSi-only code calls into an overlay through its gate.
- **loads**: how fast a load reads (1000 of the larger overlay's size).

Then A calls `two` through its gate with `one` loaded: it must stop on
`HALT: A gate found its overlay not loaded: two`.

| Where | pack | one, two | swaps | zeroed | heap | irq | twl | loads | A |
|---|---|---|---|---|---|---|---|---|---|
| melonDS, DS mode (2026-11-19) | PASS | PASS | 0 wrong | PASS | 0 bytes | 352 ticks | — | 6.0 MB/s | halts, names `two` |
| melonDS, DSi mode | PASS | PASS | 0 wrong | PASS | 0 bytes | 321 ticks | PASS | 6.6 MB/s | halts, names `two` |
| melonDS, DS mode, BlocksDS v1.25.0's script | PASS | PASS | 0 wrong | PASS | 0 bytes | 351 ticks | — | 6.1 MB/s | |
| DSi, TWiLight Menu++, from SD (2026-11-19) | PASS | PASS | 0 wrong | PASS | 0 bytes | 921 ticks | PASS | 2.3 MB/s | halts, names `two` |

`OVL_MODE=rom` (the ROM's own overlay table), where **table** and **path**
stand in for pack:

| Where | table | path | one, two | swaps | zeroed | heap | irq | twl | loads |
|---|---|---|---|---|---|---|---|---|---|
| melonDS, DS mode (2026-11-20) | PASS, 2 in the header | PASS | PASS | 0 wrong | PASS | 0 bytes | 353 ticks | — | 6.0 MB/s |
| melonDS, DSi mode | PASS, 2 in the header | PASS | PASS | 0 wrong | PASS | 0 bytes | 322 ticks | PASS | 6.6 MB/s |
| DSi, TWiLight Menu++, from SD (2026-11-21) | PASS, 2 in the header | PASS | PASS | 0 wrong | PASS | 0 bytes | 888 ticks | PASS | 2.4 MB/s |

On the DSi, A then halted naming `two`, by `twoCompute` (`one` there), as it
must.

`negative.sh` (2026-11-19): a call into an overlay outside a gate (R1), a
static constructor in an overlay (R0), and an overlay larger than its
region's sizer (the link's assertion) are each refused; and (2026-11-20) a
program that reads the ROM's overlay table, in a ROM made without one
(`romcheck`). No DS with a
flashcart was at hand: the DS's card read is checked in melonDS only.

On the console the loads read at 2.3 MB/s (928 ms for 1000 loads of 2.1 KB):
a 32 KB overlay is about 14 ms, a phase change's work, not a frame's. The 3DS in TWL mode: not yet run.

## lamppatch/ — the lamp's light as a patch of the wall's own texture

The game ADDS its flashlight's light to a wall's light (R_AddDynamicLights);
the DS cannot add one picture to another. The plan: draw the lit part of the
wall again in its own texture, its corners as bright as the game makes them
(shared/HlLampPatch.hpp, the game's own code, which this probe runs). The
wall is two triangles, 240 square (the largest face the map compiler leaves),
its corners four colours apart; the light 8 units off its middle. The patch
is drawn three ways: solid by the "same depth" test (eq), the same at alpha
30 (eq30), and solid, pulled two pixels' depth toward the eye (2px, as the
marks are).

- P1 coverage: how much of the patch shows over its wall.
- P2 unseen: a patch that adds no light: how many of its pixels differ from
  the wall alone, and by most how much (its edge would show as a seam).
- P3 by eye: a brick wall with the lamp on it at 90, 45, 20 and 10 degrees.

On the owner's console (2026-11-22; melonDS gives the same coverage):

| g | eq | eq30 | 2px |
|---|---|---|---|
| 90 | 0 | 100 | 100 |
| 60 | 0 | 100 | 99 |
| 45 | 0 | 100 | 100 |
| 30 | 0 | 99 | 99 |
| 20 | 0 | 96 | 99 |
| 10 | 0 | 69 | 99 |
| 5 | 0 | 62 | 100 |

Unseen, on the console: eq30 7, 8, 3 and 4% of the patch's pixels one level
off the wall at 90, 45, 20 and 10 degrees; 2px 16, 18, 33 and 32%; none by
more than one. (melonDS: 6..31% for both.) By eye: the bricks stay as they
are, brighter in the pool, by both ways.

A solid patch by the same-depth test draws nothing: the hardware draws solid
polygons in its own order, by where they are on the screen, so the patch can
come before its wall. At alpha 30 it is see-through, drawn after every solid
polygon, and the test holds as the marks' does: whole down to 20 degrees.
So the game draws a patch at alpha 30 by the same-depth test where the wall
is met at 30 degrees or more, and solid and pulled below that.

Added 2026-11-26, after holes on brushes and a wall's light over the panel in
front of it (hldemo1) on a DSi:

- P4 how near "same depth" is: a square on a wall moved off it a quarter
  unit at a time, at 64, 256, 1024 and 3000 units, by W and by Z: the
  offsets where all of it passes, and any.
- P5 a panel 4 units in front of the wall: how much of the wall the patch
  covers, and how much of the panel it wrongly lands on, drawn as the game
  does today, solid and pulled one pixel's depth (s1px) or two (s2px) by the
  ordinary test, or at alpha 30 by the same-depth test pushed 5 units back.
- P6 by eye: the patch in highlight shading beside the ordinary one.

melonDS (DSi mode): by W, "same depth" passes from 7.75 units behind to 7.75
in front at every distance -- its ±0xFF of W, 32 to a unit here -- so the
patch lands on anything that near its wall. By Z, nothing off at 64 units,
16 units at 1024. P5, wall/panel %:

| g | today | s1px | s2px | back |
|---|---|---|---|---|
| 90 | 100/100 | 100/0 | 100/0 | 100/0 |
| 60 | 100/100 | 98/0 | 99/0 | 99/0 |
| 45 | 100/100 | 99/0 | 98/3 | 99/0 |
| 30 | 99/79 | 97/0 | 99/35 | 99/0 |
| 20 | 99/82 | 99/0 | 99/51 | 95/0 |
| 10 | 99/100 | 99/4 | 99/93 | 72/0 |

On the owner's DSi (DSi mode, 2026-11-26): by W and in P5 the same as
melonDS to the figure. By Z: nothing off at 64 units, half a unit behind at
256, 8.5 units behind at 1024 (melonDS: 16 behind to 4 in front). So the
game draws the patch s1px (`lampPull`), except over a DSi's own light over a
surface, which is see-through and drawn after it. DS mode not yet run.

- P7 by eye, after the question whether highlight shading could give the
  25th anniversary's over-bright: a warm-lit wall of bricks in eight shades
  with the patch drawn solid as the game does, in highlight shading with a
  table of 0 up to a threshold and rising after (D-pad sets both, Select
  grey or warm), and with the texture's palette doubled and the patch's
  colours halved (over 31 kept).

Highlight's colour is ((Rt+1)(Rs+1)-1)/64 + Rs (6-bit), Rs the table's entry
at the vertex's red: the one entry both multiplies the texture and is added,
and the vertex's green and blue are not used. So a 0 entry draws the texture
black (it is not "no light added"), a patch can't meet its wall without a
step, and above the threshold the texels are crushed together (an entry of
8 turns texels 4..31 into 19..34) and take the table's hue. melonDS: a grey,
washed octagon. The doubled palette keeps the multiply, but doubling stops
the brightest channel first: on warm bricks the patch turns greenish and
dimmer. Neither is used.

- P8, far and side-on, and at an edge: the light by a wall's edge from 64
  to 3000 units and 90 to 5 degrees, pulled a pixel's depth vertex by
  vertex or by scaling the view before the projection: how much of the
  wall it covers, the pixels of a panel it lands on, and pixels off the
  wall (in the air), beside those of the patch drawn alone, not pulled.
  Then a floor 64 below the eye to 1600 ahead, a box on it 168 ahead, and
  a DSi's light over the floor drawn four ways.

melonDS and the owner's DSi (DSi mode, 2026-11-26, the same to the
pixel): both pulls cover the wall whole and land on the panel
by 5 pixels at most, except one: vertex by vertex, at 64 units square on,
half the wall is lost (a pull that small is undone by rounding to quarter
units). Off the wall: 19 pixels at 1024 units and 5 degrees, 7 at 3000 --
the same as the patch drawn alone, not pulled: the edge's own rasterizing,
not the pull. The floor's light, of the floor seen / pixels on the box:

| way | cover | box |
|---|---|---|
| alpha 30, same depth | 91% | 48 |
| solid, pulled as its far end wants | 99% | 216 |
| solid, pulled as its near end wants | 76% | 0 |
| solid; the floor under it pushed 1/8 away | 99% | 0 |

So the game pulls the lamp by the projection, and draws a DSi's light solid
over its surface pushed away under it.
Results go to lamppatch.txt at the root of the card.

## slot3/ — a texture in Bank D while Bank D is lent out

The plan is to keep every texture that is not 4x4 compressed in Bank D
(texture slot 3) during play. A map change captures the last picture into
Bank D, and display capture can write nowhere but Banks A to D. So the frame
being captured is drawn while D is the capture's and not a texture slot.
What do its polygons textured from D show then?

Four quads: A3I5 (colour 2, red, alpha 7), PAL4 (colour 1, green), PAL256
(colour 5, yellow), all 8x8 in Bank D, and an untextured white one. Colour 0
of the palette is blue; the clear colour magenta. Each case is drawn 30
frames running and each quad's inner 2880 pixels counted: its own colour,
clear, colour 0, other, and in how many frames the count changed.

1. D slot 3: what is right.
2. D in LCD mode while the frame is drawn, captured into Bank B.
3. D in LCD mode, captured into D itself: the game's freeze.
4. D mapped as a main-screen background.
5. D switched off.

In melonDS (DS mode), case 1 is right. In cases 2 to 5 every texel reads as
0: the A3I5 quad is not drawn (alpha 0), the PAL4 and PAL256 quads are
palette colour 0, and nothing changes from frame to frame. On the owner's
console (2026-11-22): the same. So the frame a freeze captures needs nothing
done to it: what is textured from D is simply missing from it (or drawn in
its palette's colour 0). Results go to slot3.txt at the root of the card.

## nwram/ — NWRAM B and C as fast data memory (DSi only)

The DSi's NWRAM is uncached on the ARM9 (MPU region 3) and has a 32-bit bus.
Could the world's display list, built there, skip its cache flush before the
DMA? And could the traces read the map's clip nodes and planes faster from
there than from main RAM? The probe prints SCFG_EXT and MBK1-9 against the
ROM's header, takes slots B1-B7 and C1-C7, and checks it can read back what
it writes. B0 and C0 are left alone because the DSP program uses them. It then
times a 1500-triangle list (46 KB, built 60 times):

- first in main RAM, then in NWRAM;
- each built by memcpy or by single word stores;
- each flushed (main RAM only) and sent to the geometry FIFO by NDMA.

It also times cold main-RAM reads by the CPU, both alone and while a list is
being sent. The hull test needs a map's hull on the card as `nwram_hull.bin`.
Make it with `host/dumphull.cpp` from a cooked `.hlm`.

Results on a DSi launched from SD, 2026-12-04 (60 frames, µs):

| List | build | flush | sent |
|---|---|---|---|
| main RAM, memcpy | 126411 | 7467 | 104998 |
| NWRAM, memcpy | 91497 | 37 | 105024 |
| main RAM, stores | 258006 | 7467 | 104997 |
| NWRAM, stores | 147892 | 38 | 105024 |

4096 cold reads of main RAM take 169105 µs alone. They take 227351 µs while a
list is sent from main RAM, and 212052 µs while one is sent from NWRAM.

The header's MBK settings were applied, and the slots could be taken. The
list builds faster in NWRAM and needs no flush. The send takes the same time
from either memory, because the geometry engine sets its pace. The owner
stopped the study there (2026-12-04): problems showed up on the console, and
the gain was not worth them.

### Version two (2026-12-13)

Kuratius asked whether the write buffer was on for NWRAM. It was not: libnds
sets up MPU region 3 (0x03000000, 8 MB on a DSi, all of NWRAM) neither cached
nor buffered, and the first version left it so. Each store to NWRAM waited for
the bus, so its build figures are the worst NWRAM can do. Its source list
(47 KB) was also read cold from main RAM in both arms, and it copied with the
library's `memcpy`. The hull test ran only in melonDS.

The second version switches region 3 between four settings, with the data
cache cleaned and emptied around each change:

- `U`: uncached, unbuffered (libnds's);
- `UB`: uncached, write buffer on. No flush before a DMA; a drain of the
  write buffer instead;
- `CT`: cached, write-through;
- `CB`: cached, write-back. A flush before a DMA, as main RAM needs.

It then measures:

1. The cost of each kind of access, in CPU cycles per word: dependent loads a
   line apart (`chase`), single loads, 8-word loads, single stores, 8-word
   stores. In DTCM, main RAM (cached warm and cold, uncached) and NWRAM under
   each setting. Stores count until the write buffer has drained.
2. The 1500-triangle list built with the game's `memcpy` (`HwCopy`, linked as
   the game links it), made ready (flush or drain) and sent by NDMA, into
   main RAM and NWRAM `U`, `UB` and `CB`, from a warm source (a 2 KB piece
   copied over and over) and from a cold one. In µs a frame. `poly` is the
   geometry engine's polygon count, which must be 1500. Then a cold source
   0, 4, 16 and 28 bytes from a cache line (Kuratius: copies from a source on
   a line ran about 11% faster).
3. The CPU's work during a send: main RAM read a line at a time, and NWRAM
   loads, alone and while a list goes from main RAM or from NWRAM.
4. The hulls in main RAM (warm, cold) and NWRAM `U` and `CB` (warm, cold).

Each part is added to nwram_probe.txt at the root of the card as soon as it
is done, so a halt keeps the parts before it. Region 3 goes back to libnds's
setting at the end.

Results on a DSi at 133 MHz, launched from SD, 2026-12-13. The cold-source
build into main RAM and into NWRAM `U` give the first version's figures again
(2107 and 1525 µs a frame).

CPU cycles per word (`chase`: per load, each a line from the last; `w` warm
2 KB, `c` cold 64 KB):

| | chase | ldr | ldm8 | str | stm8 |
|---|---|---|---|---|---|
| DTCM | 2.4 | 1.5 | 1.6 | 1.5 | 1.6 |
| main RAM cached, w | 2.4 | 1.5 | 1.5 | 2.4 | 1.5 |
| main RAM cached, c | 92.1 | 12.5 | 11.5 | 36.0 | 11.5 |
| main RAM uncached | 36.1 | 36.0 | 11.5 | 36.0 | 11.5 |
| NWRAM U | 12.6 | 12.5 | 5.5 | 12.5 | 5.5 |
| NWRAM UB | 12.6 | 12.5 | 5.5 | 8.0 | 4.5 |
| NWRAM CT, w | 2.4 | 1.5 | 1.5 | 8.0 | 4.5 |
| NWRAM CT, c | 40.1 | 6.5 | 5.5 | 8.0 | 4.5 |
| NWRAM CB, w | 2.4 | 1.5 | 1.5 | 2.4 | 1.5 |
| NWRAM CB, c | 40.1 | 6.5 | 5.5 | 8.0 | 4.5 |

The list, µs a frame (1500 polygons came through in every row):

| Into | source | build | ready | sent |
|---|---|---|---|---|
| main RAM | warm | 1074 | 124 | 1859 |
| | cold | 2107 | 124 | 1750 |
| NWRAM U | warm | 637 | 0 | 1749 |
| | cold | 1525 | 0 | 1750 |
| NWRAM UB | warm | 449 | 0 | 1749 |
| | cold | 1435 | 0 | 1750 |
| NWRAM CB | warm | 449 | 123 | 1749 |
| | cold | 1436 | 124 | 1750 |

A cold source 0, 4, 16 or 28 bytes from a line built in the same time, to
within 3 µs, in both memories.

CPU work during a send, µs a frame: main RAM read a line at a time takes 2861
alone, 3816 while a list goes from main RAM, 3570 while one goes from NWRAM.
NWRAM loads take 1573 alone, 2401 and 2262. Either list slows either work.

Hulls (c1a3a, 102 KB; 4096 points, 1024 moves), µs:

| | points | moves |
|---|---|---|
| main RAM warm | 23809 | 16771 |
| main RAM cold | 23892 | 16867 |
| NWRAM U | 21280 | 14669 |
| NWRAM CB warm | 14865 | 13313 |
| NWRAM CB cold | 14979 | 13304 |

What it says:

- A load from NWRAM takes a third of the time of one from uncached main RAM
  (12.6 cycles against 36). A cache line fills from NWRAM in 40 cycles, from
  main RAM in 92.
- The write buffer takes a single store from 12.5 cycles to 8, and an 8-word
  store from 5.5 to 4.5 a word. With a warm source the list then builds in
  449 µs with nothing to flush, against 1074 + 124 in main RAM: 750 µs a
  frame saved on a list of 47 KB. The send itself does not change.
- Cached write-back, the hulls answer points 38% faster and traces 21% faster
  than from main RAM. A hull of 102 KB never stays in the 4 KB data cache, so
  main RAM warm and cold are the same.
- The source's place in its line made no difference to this copy.
- Counted from the BSPs (clip nodes and the planes they use), every one of the
  125 maps' hulls is under 420 KB (B1-B7 and C1-C7 hold 448 KB), and 116 fit
  in C1-C7 alone.

## nwcode/ — NWRAM as code memory beside ITCM (DSi only)

ITCM is full. The hot code that has no room there runs from main RAM through
the 8 KB instruction cache, and each miss fetches a line from main RAM. The
profiling scenes of the ITCM rounds (tools/icache_rank.py) put those misses
at 3,500 to 5,900 a frame, and ITCM keeps only about a fifth of all misses.
NWRAM filled a data line in 40 cycles against main RAM's 92 (nwram/ above).
If code fills from it as fast, that code would miss for less there. libnds
lets the CPU run code from region 3, but with neither cache on.

The probe takes B1-B7 and C1-C7 as nwram/ does, then times:

1. Code written at run time (relative branches only, so it runs wherever it
   is copied), cold (both caches emptied) and warm (just run), in CPU
   cycles:
   - `line chain 2 KB`: a branch at the start of each 32-byte line to the
     next. It fits the cache: cold minus warm is one miss.
   - `ARM straight 4 KB`, `Thumb straight 4 KB`: a cost per instruction.
   - `scatter 64 KB`: a branch on each line to another, in a scattered order,
     over 8 times the cache, so every line misses.
   - `literal 64 KB`: the same, with a load from its own line, as from a
     literal pool. That is a code miss and a data miss.
   - `stream 64 KB`: straight code, its lines one after another.

   It runs them in ITCM, in main RAM cached and through its uncached mirror,
   and in NWRAM three ways: as libnds leaves it (`NW`, no cache), with the
   instruction cache on (`NW I$`), and with both caches on, data write-back
   (`NW ID$`). Then it times copying 16 KB of code into NWRAM and making it
   ready to run.
2. Game code: the hull's point contents and traces in three copies of one
   source. One is in ITCM, one in main RAM, and one is moved into NWRAM.
   `check_nwk.py` fails the build unless the moved copy runs on its own: no
   branch out of it, no address of itself left pointing at main RAM, nothing
   called outside it but the divide, which the game keeps in ITCM. The hull
   is in cached main RAM, as the game has it. Each copy runs warm, cold, and
   thrashed: 16 KB of other code is run from main RAM before each call, as
   the rest of a frame does to the cache.
3. The scattered chain and the thrashed traces again, while an NDMA feeds the
   geometry engine from main RAM in blocks of 112 words, as the world's draw
   does. Do misses from NWRAM keep clear of the main bus?
4. With the game's DSP program running: the loader takes all of B and C, the
   probe takes B1-B7 and C1-C7 back, and runs the chains and the thrashed
   traces again. It then checks that the DSP still answers. This part is left
   out of a build without `source/audio/DspProgram.gen.cpp` (made by
   `make.sh`).

It needs `nwram_hull.bin` at the card's root, made as for nwram/. Each part is
added to `nwcode_probe.txt` there as soon as it is done. melonDS runs it to
the end, but it models neither cache, so only the console's figures count.

Results on a DSi at 133 MHz, launched from SD, 2026-12-14. The MPU's
replacement is random (control bit 14 clear), and region 3 may run code.

Code made at run time, CPU cycles (cold / warm):

| | line chain, a line | ARM, an instr | Thumb, an instr | scatter, a line | literal, a line | stream, a line |
|---|---|---|---|---|---|---|
| ITCM | 2.9 / 2.9 | 0.9 / 0.9 | 0.9 / 0.9 | - | - | - |
| main RAM cached | 91.8 / 2.9 | 11.5 / 0.9 | 5.7 / 0.9 | 91.9 / 89.9 | 183.9 / 175.9 | 92.0 / 89.4 |
| main RAM uncached | 107.8 | 36.0 | 18.0 | 107.9 | 179.9 | 288.0 |
| NWRAM, no cache | 35.9 | 12.0 | 6.0 | 35.9 | 51.9 | 96.0 |
| NWRAM, I$ | 39.9 / 2.9 | 5.0 / 0.9 | 2.5 / 0.9 | 39.9 / 39.2 | 43.9 / 41.9 | 40.0 / 39.3 |
| NWRAM, I$ and D$ | 39.9 / 2.9 | 5.0 / 0.9 | 2.5 / 0.9 | 39.9 / 39.2 | 67.9 / 65.3 | 40.0 / 39.1 |

A miss of the instruction cache costs 88.9 cycles from main RAM and 37.0 from
NWRAM. Copying code into NWRAM takes about 4 cycles a byte (main RAM: 5.7),
and making it ready to run 0.3-0.6.

The hull code (c1a3a), cycles a call:

| | points warm | cold | thrashed | moves warm | cold | thrashed |
|---|---|---|---|---|---|---|
| ITCM | 776 | 777 | 929 | 1705 | 1716 | 1738 |
| main RAM | 775 | 780 | 1715 | 1767 | 1791 | 5087 |
| NWRAM, no cache | 2748 | 2744 | 2992 | 7541 | 7537 | 7537 |
| NWRAM, I$ | 778 | 778 | 1362 | 1743 | 1753 | 3694 |
| NWRAM, I$ and D$ | 776 | 775 | 1339 | 1757 | 1757 | 3775 |

The three copies gave the same results. Beside a list sent from main RAM, a
scattered line took 195.4 cycles from main RAM and 81.4 from NWRAM with I$ on
(alone: 91.9 and 39.9). Thrashed traces took 10215 cycles from main RAM and
7178 from NWRAM with I$ on (ITCM: 3102). With the DSP running, everything was
within 5%, and it still answered after B1-B7 and C1-C7 were taken back.

What it says:

- With its instruction cache on, NWRAM fills a line of code in 37-40 cycles,
  as it fills a line of data. Main RAM takes 89-92. Code that stays in the
  cache runs the same from all three places.
- Without the cache (libnds's setting), each word of code is fetched again:
  12 cycles an ARM instruction. Code must not run from NWRAM like that.
- Thrashed, as hot code is in a frame, the traces run 27% faster from NWRAM
  than from main RAM, and the point tests 21% faster. That is about 40% of
  what ITCM gives them.
- A literal read through the data cache costs a second line fill. With the
  data cache off for region 3, it is a single read of about 4 cycles. The
  hull code ran a little faster that way (3694 against 3775 thrashed).
- A DMA from main RAM doubles every miss, from either memory. NWRAM does not
  escape it, but each miss saves 114 cycles there instead of 52.
- The DSP program in B0 and C0 does not slow NWRAM code down.

Against the six profiling scenes of the ITCM rounds (c1a3a, c3a1, c1a0,
c2a5f, ba_elevator, of1a1), with the code chosen from the other five scenes
each time, the game's code outside ITCM moved into NWRAM would save, in ms a
frame without a DMA:

| NWRAM for code | 32 KB | 64 KB | 128 KB | 224 KB |
|---|---|---|---|---|
| saved | 0.24-0.42 | 0.45-0.75 | 0.68-1.08 | 0.82-1.31 |

Beside the geometry DMA those misses save about twice as much. The last
ITCM refill saved 0.1-0.25 ms. A DS has no NWRAM: this would be the DSi's
alone.

## ndma/ — feeding the geometry engine and writing video memory by NDMA (DSi)

How should the DSi's own DMA feed the world's list, and would it beat the CPU
at VramWriter's copies? The probe sends a list like the world's every frame
for 60 frames: 1200 quads, each vertex a colour, a texture coordinate and a
position, 89 KB. It tries each of these ways:

- `cpu`: written by the CPU, as a DS sends the world and the models;
- `dma0`: DMA 0 in its FIFO mode, 112 words a request;
- `nN bB`: NDMA 0 in its FIFO mode, N words a request (the game: 16), the bus
  held 2^B words at a time;
- `rrC`: round robin, C bus cycles for the CPU in each round.

While a feed runs, the CPU reads main RAM a cache line at a time. DMA 1,
started by each horizontal blank, writes the 3D layer's scroll (the
underwater wobble's way), and one frame is captured to count the lines that
moved by their own amount.

Then come two more parts:

- The DSi's mended DMA circuit (SCFG_EXT bit 0) is turned off for `dma0`,
  `n112` and `n16`, then on again.
- 32 KB is written into video memory in 256-byte pieces, as VramWriter writes
  them: by the CPU, eight registers at a time (NEA_VramWrite's way), and by
  NDMA 1, a piece at a time (each flushed from the data cache first) or all
  at once.

The results go to ndma_probe.txt at the card's root, after each part.

Results on the owner's DSi, 2026-12-05. The revision bits were all set
(8307B100 → 8307B19F). Each figure is per frame: µs until the feed was done,
then until the geometry engine was. CPU is the CPU's reads while the feed
ran, against the reads with nothing else on the bus. Lines is the lines
right of 192.

| Way | Feed | Engine | CPU | Lines |
|---|---|---|---|---|
| `cpu` | 4645 | 4647 | — | 190 |
| `dma0` | 1491 | 1492 | 6% | 190 |
| `n112 b1` | 1487 | 1488 | 6% | 190 |
| `n64 b1` | 1589 | 1591 | 8% | 190 |
| `n32 b1` | 1825 | 1827 | 12% | 190 |
| `n16 b1` (the game's) | 2297 | 2298 | 19% | 190 |
| `n16 b16` | 2297 | 2299 | 19% | 190 |
| `n112 b16` | 1486 | 1487 | 6% | 190 |
| `n16 rr0` | 2298 | 2299 | 19% | 190 |
| `n16 rr16` | 2855 | 2857 | 30% | 190 |
| `n16 rr64` | 4686 | 4687 | 57% | 190 |
| `n16 rr256` | 12977 | 12979 | 84% | 190 |
| `n16 rr1k` | 45434 | 45435 | 95% | 190 |
| `n112 rr256` | 3030 | 3032 | 51% | 190 |
| `n112 b16r` | 3029 | 3031 | 51% | 190 |

No frame lost a polygon. The two lines not counted right are the bar's last
rows, as in fxprobe.

- At 112 words a request the feed is as fast as the geometry engine takes
  the list. At 16 it is 54% slower. For CPU work that misses the cache, 112
  is still ahead over the same 2.3 ms: about 900 µs of reads against 440.
- The burst length (`b16`) changes nothing. Round robin only trades feed
  time for CPU time, at a worse rate than 112 words and then the CPU alone.
- The scroll kept every line at every setting, 112 words included. fxprobe
  kept 11 to 19 lines at 112, but it fed packed matrix commands that the
  engine takes at once, so its DMA held the bus all the time. A vertex list
  sets the pace from the engine and leaves room between requests.
- With the DMA revision off, `dma0`, `n112` and `n16` gave the same figures
  and the same 190 lines, with no run-away in 60 frames.

Video memory, 32 KB in 256-byte pieces (µs, all checked):

| Way | µs |
|---|---|
| CPU, eight registers at a time | 1151 |
| Data cache flush alone | 126 |
| NDMA, a piece at a time, flush included | 823 |
| ... the bus held 64 words at a time | 825 |
| NDMA, all at once, range flush included | 688 |
| NDMA, all at once, after a whole-cache flush | 634 |

That is 6.4 µs a piece against the CPU's 9.0. VramWriter is left as it is,
since the gain shows only while textures stream.

melonDS runs it through (the code path only: its bus is not the console's).
Not yet run on a DS, whose `cpu` and `dma0` rows would say whether the
wobble can work there.

## dsplamp/ — could the DSi's DSP make the lamp's light? (DSi only)

The lamp's light is made on the ARM9 (`shared/HlLampGrid.hpp`): on a DSi in
c1a2, 9.7 ms a pass while the view moves. The probe times what a DSP job
would have to do against the ARM9 doing it. Its DSP program is its own
(`teak/`, Teak assembly, no sound), built and embedded by the Makefile.

- The ARM9's whole builder over `test_ui`'s 3000 random surfaces, by kind
  and grid, and `test_ui`'s hash of everything made: it must be the host's.
- The light at a 13x13 grid's crossings (`lampAdd`), on both.
- Where a side crosses a grid line (`SideCut::run`: a multiply and a
  rounded divide): the ARM9 in 32 bits and in 64 (the game's, through
  `HwMath.s`), the DSP in 16 by sixteen of its divide steps (`divs`, which
  the Teak assembler has not got: written as its word).
- PDATA, the only way the game gives the DSP data (`dsp_bus/`), 1000 words
  each way: what it costs the ARM9.

Every DSP answer is compared word for word with the ARM9's. A DSP time is
the command's round trip less a ping's. `sim/run.sh` runs the DSP program in
teakra on the host against the same arithmetic (all words the same; 20
cycles a grid crossing, 39 a side crossing, by teakra's count). The ARM9's
builder takes about two minutes over the 3000 surfaces.

On the owner's DSi, 2026-12-05 (run 1 and run 12 the same to a few tenths):

| | ARM9 | DSP |
|---|---|---|
| Hash of the 3000 surfaces | `ef1cd9fb8a5cd938`, the host's | |
| Grid light, 13x13 | 39.5 µs | 34.2 µs, same words |
| A side's crossing | 937 ns (64-bit), 675 ns (32-bit) | 340 ns (16-bit), same words |
| PDATA, 1000 words | write 402 µs, read 449 µs of the ARM9's | |
| A ping's round trip | | 6.2 µs |

The ARM9's builder took 12.8 to 19.9 ms a surface on the DSi's grid and 8.3
to 11.1 on a DS's. These random surfaces are far heavier than a map's: 468
words in, about 1000 out each.

What it says. The DSP is no quicker at the light itself, and 2.8 times as
quick at a crossing, but only in 16 bits, where the lamp works in 64. The
data is the cost. Each word to the DSP or back takes 0.4 to 0.45 µs of the
ARM9's. One c1a2 pass reads back about 3000 halfwords (346 corners, four
words each) and sends the surfaces' streams. That is about 2.5 to 3 ms of
the ARM9's every pass, and the ARM9 waits a frame for the light. It would
save perhaps 3 to 7 ms of a moving pass. Standing still, the ARM9 sends its
kept light again in 0.8 ms (`WorldDraw::lampPass`), less than the transfer
alone. For that it would need the whole builder written again in Teak
assembly, in 16 bits, cut into pieces small enough for the speakers' 1.3 ms
of slack, and the DSP running whatever the room effects are set to.

## twopass/ — two 3D passes shown as one picture (DSi)

Could of0a0's Osprey be drawn in two passes, the outside in one frame and the
cabin in the next, shown together at 30 pictures a second? The frames go in
pairs:

- **Outside.** The 3D layer draws a field of textured triangles, their
  textures in bank C (texture slot 2). The screen shows the last whole
  picture out of main RAM (main-memory display, a DMA feeding it). The 3D
  layer is captured into bank D.
- **Cabin.** Bank D is a background behind the 3D layer, which draws a frame
  round a window and two people. The whole picture is captured into bank C.
  Before line 214 of the next blank, where the 3D engine starts on the
  outside again, bank C's picture must be in main RAM and bank C a texture
  slot.

The capture writes 96 KB of bank C every cabin frame: only its last 32 KB
keep textures (the probe's triangles on the left wear a checker kept there;
those on the right one in the first 96 KB, and show the picture instead).

The probe goes through each way by itself, six seconds each, and adds a line
every 120 frames to `twopass_probe.txt` at the card's root: the copy's mean
and worst time, the worst line it ended on, the copies that ended at or after
line 214 (late), and the outside frames whose feed was not done.

- Copy: `vblank` (NDMA, all at the blank), `chase` (NDMA started by each
  horizontal blank of the cabin frame, a line behind the capture; the last
  line at the blank), `cpu`.
- Feed: NDMA in start mode 9, or DMA 2 in its main-memory display mode.

In melonDS (DSi), 2026-12-07: `vblank` 2217 us and `cpu` 1547 us both end
past line 214 every time, and the outside's textured triangles are not drawn;
`chase` leaves 13 us for the blank, ends on line 192, and both kinds of frame
show the same picture. The 3D engine's clear is not switched between the
passes: melonDS takes a clear written in the blank a frame late. Both clear
to nothing, and the sky is the backdrop.

On a DSi, 2026-12-07 (the same with either feed):

| Copy | Time | Ends on line | Late (of 60) |
|---|---|---|---|
| `vblank` (NDMA) | 2270 us | 228 | 60 |
| `cpu` | 2863 us | 237 | 60 |
| `chase` (NDMA) | 16-21 us at the blank | 192 | 0 |

Late, the top of the outside is drawn without its textures: the lines the 3D
engine made before bank C was a texture slot again. Chasing the capture, the
picture is whole and steady. NDMA's start mode 9 is the main-memory display's
(it kept up every frame, as DMA 2 did).

## memcopy/ — copies in bursts of four or eight words (Kuratius)

Every `memcpy` in the game goes to the library's: a stub that calls
`__aeabi_memcpy`, which sorts out the alignment and copies 32 bytes a turn
through eight registers, seven of them pushed first, then the rest a word at
a time. Kuratius suggested carrying the data in the registers the call frees
or saves anyway (r3, r12, lr), and bursts of four words: the most the DS's
instruction fetch keeps up with from a cold cache (perhaps eight on a DSi),
and what the write buffer takes without stopping the CPU.

The probe times, in bus-clock ticks per call, at 16, 32, 90, 256 and 4096
bytes, all from main RAM:

- `lib`: the library's `memcpy`.
- `8reg`: eight words a burst in r3-r8, r12, lr.
- `4reg`: four words a burst in r3, r4, r12, lr (his `cpy16`).
- `4x2` (as first run): the same, two bursts a turn.

Each of the last three takes a word-aligned pair itself (any other goes to
the library), and copies the tail under one burst branch-free, from the
length's low bits. Page one copies into main RAM, page two into VRAM (not
cached). Each is "warm" (code and data cached), "cold code" (instruction
cache emptied before each call) and "cold all" (both caches emptied). "bad"
counts wrong copies over every length 0..95 at every alignment of both ends,
and the timed ones: it must be 0.

melonDS, 2026-12-10: bad 0 everywhere. It doesn't model the caches (warm and
cold come out the same), so its timings say nothing of the bursts.

On a DS and a DSi, 2026-12-10 (bad 0 on both), ticks per call:

| Into main RAM | | DS lib | 8reg | 4reg | 4x2 | DSi lib | 8reg | 4reg | 4x2 |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 35.5 | 22.7 | 20.5 | 22.2 | 23.0 | 15.6 | 13.2 | 14.5 |
| | 90 | 84.1 | 55.0 | 56.6 | 51.9 | 50.7 | 34.7 | 38.2 | 35.7 |
| | 256 | 149.8 | 140.3 | 153.4 | 142.0 | 106.3 | 104.0 | 111.7 | 102.9 |
| | 4096 | 5400 | 5354 | 6093 | 6051 | 5264 | 5315 | 5999 | 5928 |
| cold code | 16 | 199.2 | 101.2 | 118.0 | 118.4 | 190.7 | 93.8 | 119.8 | 117.4 |
| | 90 | 269.2 | 127.3 | 154.4 | 153.4 | 246.7 | 115.3 | 142.0 | 140.9 |
| | 256 | 291.9 | 218.6 | 257.2 | 246.4 | 248.6 | 186.7 | 218.0 | 220.4 |
| | 4096 | 5597 | 5563 | 6291 | 6259 | 5519 | 5453 | 6210 | 6190 |
| cold all | 16 | 229.0 | 132.0 | 149.0 | 151.0 | 229.0 | 128.0 | 148.0 | 147.2 |
| | 256 | 532.2 | 468.2 | 540.5 | 541.2 | 513.2 | 447.9 | 516.5 | 519.9 |
| | 4096 | 5846 | 5795 | 6683 | 6685 | 5507 | 5451 | 6328 | 6349 |

| Into VRAM | | DS lib | 8reg | 4reg | 4x2 | DSi lib | 8reg | 4reg | 4x2 |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 46.0 | 29.0 | 24.6 | 25.0 | 28.2 | 15.5 | 13.0 | 13.6 |
| | 4096 | 3280 | 3273 | 3923 | 3666 | 1738 | 1734 | 2120 | 2007 |
| cold code | 16 | 208.0 | 103.0 | 118.0 | 122.0 | 196.0 | 94.0 | 113.0 | 114.0 |
| | 256 | 359.1 | 291.0 | 343.0 | 328.0 | 258.2 | 188.0 | 233.0 | 226.0 |
| cold all | 90 | 374.0 | 227.0 | 253.0 | 254.0 | 326.0 | 192.0 | 215.0 | 218.0 |
| | 4096 | 5793 | 5723 | 6636 | 6381 | 4382 | 4313 | 4845 | 4718 |

Eight-word bursts win: four-word ones are 10-20% slower on long copies,
cache warm or cold, on both consoles, and win only warm copies of 16 bytes,
by about two ticks. Against the library, eight words in r3, r12 and lr with
a tail of no loop take about half the time up to 90 bytes (the stub, the
alignment checks and the word loop it skips), a quarter less at 256, the
same at 4096. So the game's memcpy is `8reg` (source/HwCopy.s).

Then Kuratius's FIQ mode (2026-12-12): FIQ mode has r8-r14 of its own, so
a burst of eight words (r3 and those seven) needs nothing pushed. `fiq`
(in place of `4reg` on the copy pages) keeps the answer in the caller's
r12 and the caller's mode in FIQ mode's SPSR, and goes back to the
caller's mode every 256 bytes of the source so that an interrupt waiting
comes in (FIQ mode has interrupts off). A handler may copy that way too,
so the caller's mode is written to the SPSR again each time. A timer's
interrupt every ~18 us (the run below; ~90 us now, which melonDS keeps up
with), its handler copying 40 bytes the same way, runs over 64 copies of
about 4 KB: both checked.

On a DS and a DSi, 2026-12-12: bad 0 on both, and under the interrupt 0
bad (DS 1215 taken, 184 in a copy; DSi 672 and 154). Ticks per call:

| Into main RAM | | DS lib | 8reg | fiq | game | DSi lib | 8reg | fiq | game |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 30.2 | 25.5 | 25.5 | 23.4 | 21.5 | 17.3 | 15.7 | 13.5 |
| | 90 | 86.3 | 54.0 | 60.0 | 55.6 | 49.5 | 36.5 | 40.7 | 29.9 |
| | 256 | 149.0 | 143.0 | 157.1 | 144.1 | 101.0 | 99.9 | 105.9 | 86.1 |
| | 4096 | 5416 | 5395 | 5417 | 5444 | 5248 | 5262 | 5289 | 5322 |
| cold code | 16 | 180.6 | 97.5 | 122.0 | 99.0 | 175.0 | 94.7 | 119.1 | 94.3 |
| | 90 | 220.8 | 129.5 | 168.1 | 132.7 | 195.8 | 120.2 | 160.9 | 127.0 |
| | 256 | 285.5 | 223.2 | 268.3 | 219.1 | 228.9 | 185.6 | 252.2 | 183.0 |
| cold all | 16 | 205.0 | 131.0 | 153.0 | 131.0 | 196.0 | 127.2 | 151.0 | 128.0 |
| | 256 | 514.1 | 467.2 | 515.8 | 462.7 | 495.5 | 435.7 | 486.3 | 441.4 |

| Into VRAM | | DS lib | 8reg | fiq | game | DSi lib | 8reg | fiq | game |
|---|---|---|---|---|---|---|---|---|---|
| warm | 4096 | 3306 | 3289 | 3538 | 3300 | 1760 | 1751 | 1935 | 1752 |
| cold all | 4096 | 5774 | 5724 | 6009 | 5724 | 4363 | 4314 | 4535 | 4314 |

It works, and it is slower: 20-60 ticks more than `8reg` with the code
cold, up to 10% more at 4096 bytes into VRAM, and ahead only warm at 16
bytes on a DSi (by under 2 ticks). The pushes it saves cost less than
what it adds: the moves in and out of FIQ mode, the 256-byte check on
every burst, and more code to fetch cold. The game's memcpy stays `8reg`.

Then memset, the same way: the library's goes through a stub to
`__aeabi_memset`, which aligns the destination a byte at a time, spreads the
byte over a word, pushes six registers and stores eight words a turn. Pages
three and four fill main RAM and VRAM:

- `lib`: the library's `memset`.
- `8reg`: eight words a store, the byte in r1, r3-r7, r12, lr (four pushed).
- `4reg`: four words a store in r1, r3, r12, lr (none pushed beyond the
  answer and the return).
- `mix` (as first run): `4reg` under 64 bytes, `8reg` from 64 on, each
  reached by a branch.

Each takes a word-aligned destination itself (any other goes to the
library) and stores the tail from the length's low bits, shifted through
the flags. "bad" counts wrong fills over every length 0..95 at every
alignment, with bits above the byte that must be left out.

On a DS and a DSi, 2026-12-10 (bad 0 on both), ticks per call:

| Fill main RAM | | DS lib | 8reg | 4reg | mix | DSi lib | 8reg | 4reg | mix |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 20.2 | 20.0 | 13.0 | 16.0 | 10.0 | 10.0 | 6.0 | 8.0 |
| | 90 | 52.0 | 30.0 | 30.0 | 32.0 | 26.0 | 15.0 | 15.0 | 16.0 |
| | 256 | 71.0 | 64.5 | 73.0 | 66.3 | 35.9 | 32.8 | 36.3 | 33.0 |
| | 4096 | 1197 | 1138 | 1500 | 1121 | 1023 | 996.3 | 1289 | 984.5 |
| cold code | 16 | 186.4 | 138.0 | 110.0 | 138.0 | 182.0 | 133.0 | 110.0 | 135.0 |
| | 90 | 210.0 | 144.0 | 127.0 | 167.0 | 192.0 | 135.0 | 116.0 | 158.0 |
| | 4096 | 1315 | 1263 | 1565 | 1287 | 1136 | 1100 | 1415 | 1104 |
| cold all | 16 | 200.0 | 153.0 | 125.0 | 147.0 | 190.0 | 148.0 | 125.0 | 148.0 |
| | 90 | 226.0 | 197.0 | 169.0 | 220.0 | 225.0 | 194.0 | 155.0 | 217.0 |
| | 4096 | 3078 | 3081 | 3919 | 3104 | 3077 | 3077 | 3920 | 3100 |

| Fill VRAM | | DS lib | 8reg | 4reg | mix | DSi lib | 8reg | 4reg | mix |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 32.5 | 29.0 | 22.0 | 25.7 | 17.0 | 15.0 | 12.0 | 13.0 |
| | 256 | 190.0 | 184.0 | 217.0 | 186.0 | 99.0 | 96.0 | 117.0 | 97.0 |
| | 4096 | 2710 | 2704 | 3337 | 2706 | 1419 | 1416 | 1797 | 1417 |
| cold code | 16 | 195.0 | 148.0 | 119.0 | 146.0 | 187.0 | 137.0 | 114.0 | 139.0 |
| | 90 | 258.0 | 194.0 | 182.0 | 217.0 | 219.0 | 162.0 | 149.0 | 185.0 |
| | 4096 | 2847 | 2820 | 3434 | 2843 | 1564 | 1537 | 1899 | 1560 |

A fill reads no registers, so four-word stores push nothing and are short:
they win every fill up to 90 bytes, by 20-30 ticks cache cold and a few
warm; eight-word stores win from 256 bytes on, and four-word ones are a
quarter slower at 4096. `mix` lost most of the short fills' gain to its
branch: a cold call fetched one more line of code. So the game's memset
(source/HwCopy.s) is one routine, the four-word path from the entry to the
return in a straight line, the eight-word loop out of it from 128 bytes on.

Since then the probe links the game's own copy and fill (source/HwCopy.s,
wrapped as the game wraps them) as a fourth column, `game`, in place of
`4x2` and `mix`; `lib` is the library's by its `__real_` name. melonDS: bad
0 on all four pages.

Then memmove. The library's goes through a stub to `__aeabi_memmove`: down,
to its own memcpy (not the game's: that call is inside the library); up
over itself, a copy from the end that pushes nine registers. The game's
sends a move the forward copy can do to the game's memcpy, and copies a
word-aligned pair moved up over itself from the end, eight words a burst,
the odd bytes first so that every store after them is aligned
(source/HwCopy.s). Page five moves main RAM over itself by 4 bytes: `u.`
up (both copy from the end), `d.` down (both copy forward), the library's
and the game's. "bad" counts wrong moves against one a byte at a time,
over every length 0..95, every alignment and overlaps of -36..36 bytes and
apart.

melonDS, 2026-12-10: bad 0 on all four. On a DS and a DSi, 2026-12-10 (bad
0 on both), ticks per call:

| Move by 4 | | DS u.lib | u.gam | d.lib | d.gam | DSi u.lib | u.gam | d.lib | d.gam |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 29.0 | 23.0 | 31.0 | 23.0 | 14.0 | 11.0 | 15.0 | 11.0 |
| | 90 | 69.0 | 43.0 | 73.0 | 43.0 | 34.0 | 21.0 | 36.0 | 21.0 |
| | 256 | 104.0 | 98.0 | 102.0 | 98.0 | 52.0 | 49.0 | 51.0 | 49.0 |
| | 4096 | 1390 | 1376 | 1384 | 1382 | 736.5 | 731.2 | 735.0 | 744.5 |
| cold code | 16 | 175.0 | 101.0 | 154.0 | 115.0 | 167.0 | 93.0 | 144.0 | 113.0 |
| | 90 | 213.0 | 115.0 | 215.0 | 136.0 | 184.0 | 97.0 | 182.0 | 120.0 |
| | 256 | 226.0 | 174.0 | 201.0 | 192.0 | 180.9 | 127.6 | 154.0 | 148.0 |
| | 4096 | 1562 | 1510 | 1534 | 1540 | 962.8 | 892.9 | 906.5 | 891.0 |
| cold all | 16 | 198.0 | 125.0 | 177.0 | 140.0 | 189.0 | 116.0 | 167.0 | 136.0 |
| | 90 | 296.0 | 209.0 | 304.0 | 227.2 | 268.0 | 192.0 | 274.4 | 213.2 |
| | 4096 | 4669 | 4611 | 4818 | 4794 | 4321 | 4259 | 4364 | 4380 |

Up, the game's takes half the library's time up to 90 bytes with the code
cold, and is level at 4096; down, where both copy forward, a quarter less
up to 90 bytes cold and level from 256 (the down move pays for its jump
into the memcpy: another line of code, cold). Nothing the game does each
frame calls memmove (saves, text, fetches): the game gains little from it.

Then memcmp. The library's is picolibc's small one, in Thumb: a byte a
turn, about seven instructions a byte. Page six compares equal bytes in
main RAM (the whole length read, the most a compare costs):

- `lib`: the library's `memcmp`.
- `1w`: a word a turn, nothing pushed.
- `2w`: two words of each a turn, two pushed.
- `4w`: four words of each a turn, in r3-r8, r12 and lr, six pushed.

Each takes a word-aligned pair itself, else a byte at a time; where a burst
differs it steps back and the word loop finds the word, whose first byte is
its lowest. The answer is the library's: the difference of the first bytes
that differ. "bad" counts wrong answers over every length 0..95, every
alignment of both, equal bytes and one that differs (both ways, a little
and a lot) at eleven places, with a later one that differs too.

On a DS and a DSi, 2026-12-10 (bad 0 on both), ticks per call:

| Compare | | DS lib | 1w | 2w | 4w | DSi lib | 1w | 2w | 4w |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 111.0 | 21.0 | 20.0 | 21.0 | 55.0 | 10.0 | 10.0 | 10.0 |
| | 256 | 1671 | 291.0 | 185.0 | 149.0 | 835.0 | 145.0 | 92.0 | 74.0 |
| | 4096 | 30833 | 9043 | 7152 | 6211 | 17732 | 6828 | 5944 | 5480 |
| cold code | 16 | 153.7 | 83.0 | 97.0 | 121.0 | 98.0 | 74.0 | 92.0 | 115.0 |
| | 32 | 257.0 | 101.0 | 108.0 | 130.0 | 150.0 | 83.0 | 98.0 | 120.0 |
| | 90 | 635.4 | 172.0 | 178.0 | 168.0 | 341.0 | 118.0 | 144.0 | 138.0 |
| | 256 | 1715 | 353.0 | 262.6 | 249.0 | 882.6 | 211.0 | 175.0 | 179.0 |
| | 4096 | 30891 | 9106 | 7235 | 6321 | 17806 | 6894 | 6014 | 5598 |
| cold all | 16 | 193.0 | 128.0 | 142.0 | 167.0 | 140.0 | 119.0 | 138.0 | 161.0 |
| | 90 | 754.0 | 301.0 | 304.0 | 290.0 | 465.0 | 250.0 | 275.0 | 266.0 |
| | 4096 | 31793 | 10051 | 8153 | 7160 | 18734 | 7871 | 6999 | 6510 |

Every word compare takes well under half the library's time, but at 16
and 32 bytes with the code cold (from half to three quarters of it). As with the fills, a word a turn (nothing pushed,
the least code) wins the short ones with the code cold, and four words of
each a turn the long ones, a quarter less than a word a turn from 256. So
the game's memcmp (source/HwCopy.s) is one routine: a word a turn in a
straight line from the entry, four words a turn out of it from 128 bytes
on, an unaligned pair a byte at a time. The probe's page six now has it as
`game`, in place of `2w`: melonDS, bad 0. (Nothing the game does each
frame calls memcmp: saves, menus, the card's paths, wireless. The
Download Play child keeps the library's: it has no room for it.)

Then strlen. The library's is picolibc's small one in Thumb, a byte a turn:
about four instructions a byte. Pages seven and eight time strings of
16 to 4096 bytes that start on a word boundary, then a byte past one:

- `lib`: the library's `strlen`.
- `byte`: a byte a turn, in ARM.
- `tst`: to the first word boundary a byte at a time, then a word a turn,
  each of its bytes tested.
- `magic`: the same, but a word tested at once:
  `(x - 0x01010101) & ~x & 0x80808080` is not 0 if a byte is 0.

The word ones read the rest of the word the string ends in, never past it;
the first zero byte of a word is its lowest. "bad" counts wrong lengths
over every length 0..95 at every alignment, the string's bytes and what
follows its end of every kind (1, 0x80, 0xFF and the like, those the word
test could be fooled by).

On a DS and a DSi, 2026-12-10 (bad 0 on both), ticks per call:

| strlen on a word | | DS lib | byte | tst | magic | DSi lib | byte | tst | magic |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 59.0 | 60.0 | 25.0 | 24.0 | 29.0 | 30.0 | 12.0 | 12.0 |
| | 90 | 318.0 | 319.0 | 110.0 | 100.0 | 159.0 | 159.0 | 55.0 | 50.0 |
| | 4096 | 14539 | 14560 | 4803 | 4295 | 7397 | 7397 | 2532 | 2275 |
| cold code | 16 | 102.0 | 102.0 | 88.0 | 86.0 | 72.6 | 72.0 | 77.0 | 76.0 |
| | 32 | 158.0 | 158.0 | 106.0 | 102.0 | 100.0 | 100.0 | 86.0 | 84.0 |
| | 256 | 943.8 | 943.8 | 358.5 | 326.0 | 494.6 | 493.2 | 213.8 | 196.6 |
| cold all | 16 | 123.0 | 124.0 | 111.0 | 109.0 | 94.0 | 94.0 | 100.0 | 99.0 |
| | 4096 | 16964 | 16964 | 7130 | 6619 | 9923 | 9923 | 4954 | 4698 |

| strlen a byte past | | DS lib | byte | tst | magic | DSi lib | byte | tst | magic |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 59.0 | 60.0 | 36.0 | 35.0 | 29.0 | 30.0 | 18.0 | 17.0 |
| | 4096 | 14529 | 14547 | 4813 | 4327 | 7399 | 7369 | 2507 | 2281 |
| cold code | 16 | 102.6 | 102.0 | 96.0 | 117.0 | 72.6 | 72.0 | 81.0 | 102.0 |
| | 32 | 158.0 | 158.0 | 114.0 | 133.0 | 100.0 | 100.0 | 90.0 | 110.0 |
| | 90 | 361.0 | 361.0 | 200.0 | 189.0 | 201.0 | 201.0 | 143.0 | 138.0 |
| cold all | 16 | 123.0 | 124.0 | 117.0 | 138.0 | 94.0 | 94.0 | 103.0 | 124.0 |
| | 4096 | 16963 | 16963 | 7135 | 6649 | 9922 | 9922 | 4956 | 4724 |

A byte a turn in ARM is no faster than the library's in Thumb. A word a
turn takes a third of the library's time or less from 90 bytes on, and the
word tested at once (`magic`) is about a tenth ahead of each byte tested,
but for short strings from off a word with the code cold: there its head,
a byte at a time to a word boundary, and the constant made after it cost
about 20 ticks more. So the game's strlen (source/HwCopy.s) has no head:
it reads from the word the string starts in, the bytes before the start
made not 0 by a mask, then tests a word at once. The pages now have it as
`game`, in place of `byte`. (Nothing the game does each frame calls
strlen: strings, saves, menus, settings files, models loaded. The Download
Play child keeps the library's: it has no room for it.)

Then strcmp. The library's is picolibc's small one in Thumb, a byte of each
a turn: about eight instructions a byte. Most of the game's compares stop
early (a command, a drive, a name looked up in a list), so page nine times
equal strings (the whole length read) and page ten strings of 32 bytes that
differ first at byte 0, 1, 3, 7 or 31:

- `lib`: the library's `strcmp`.
- `byte`: a byte of each a turn, in ARM (five instructions a byte).
- `tst`: a word of each a turn, its end found by testing each byte.
- `magic`: the same, its end found by testing the word at once.

The word ones take two strings that start alike in their words: from the
word each starts in, the bytes before the start made 0xFF in both (equal,
not 0), to the word either ends in, never past it; any other pair goes a
byte at a time. "bad" counts wrong answers against a compare by the book
over every pair of lengths 0..40 at every alignment of both, equal, one
ending first, and one byte different at every place and both ways.

On a DS and a DSi, 2026-12-10 (bad 0 on both), ticks per call:

| strcmp, equal | | DS lib | byte | tst | magic | DSi lib | byte | tst | magic |
|---|---|---|---|---|---|---|---|---|---|
| warm | 16 | 92.0 | 67.0 | 37.0 | 37.0 | 46.0 | 33.0 | 18.0 | 18.0 |
| | 32 | 180.0 | 131.0 | 63.0 | 61.0 | 90.0 | 65.0 | 31.0 | 30.0 |
| | 90 | 499.6 | 363.0 | 165.0 | 156.0 | 249.0 | 181.0 | 82.0 | 78.0 |
| | 4096 | 26975 | 20913 | 11008 | 10488 | 15892 | 12812 | 7861 | 7605 |
| cold code | 16 | 110.6 | 110.0 | 115.0 | 113.0 | 66.4 | 76.0 | 102.0 | 101.0 |
| | 32 | 198.6 | 174.0 | 141.0 | 137.0 | 109.0 | 108.0 | 115.0 | 113.0 |
| | 90 | 518.2 | 406.0 | 232.0 | 221.0 | 270.3 | 224.0 | 161.0 | 155.0 |
| cold all | 16 | 154.0 | 154.0 | 161.0 | 159.0 | 110.0 | 121.0 | 148.0 | 147.0 |
| | 256 | 1802 | 1451 | 870.0 | 838.0 | 1114 | 946.4 | 679.0 | 663.0 |

| strcmp of 32, differ at | | DS lib | byte | tst | magic | DSi lib | byte | tst | magic |
|---|---|---|---|---|---|---|---|---|---|
| warm | 0 | 5.0 | 3.0 | 11.0 | 13.0 | 2.0 | 1.0 | 5.0 | 6.0 |
| | 1 | 10.0 | 7.0 | 17.0 | 18.0 | 5.0 | 3.0 | 8.0 | 9.0 |
| | 3 | 21.0 | 15.0 | 28.0 | 29.0 | 10.0 | 7.0 | 14.0 | 14.0 |
| | 7 | 43.0 | 31.0 | 34.0 | 35.0 | 21.0 | 15.0 | 17.0 | 17.0 |
| | 31 | 175.0 | 127.0 | 73.0 | 71.0 | 87.0 | 63.0 | 36.0 | 35.0 |
| cold code | 0 | 22.0 | 45.0 | 91.0 | 114.0 | 21.0 | 44.0 | 90.0 | 113.0 |
| | 3 | 39.0 | 58.0 | 129.0 | 129.0 | 30.0 | 50.0 | 121.0 | 121.0 |
| | 31 | 193.0 | 170.0 | 174.0 | 170.0 | 107.0 | 106.0 | 143.0 | 141.0 |
| cold all | 0 | 66.0 | 91.0 | 137.0 | 160.0 | 66.0 | 90.0 | 136.0 | 159.0 |
| | 7 | 106.0 | 118.0 | 181.0 | 180.0 | 86.0 | 103.0 | 169.0 | 169.0 |

Warm, a byte a turn in ARM takes about 70% of the library's time where the
strings differ early, and a word a turn a third of it or less on equal
strings from 90 bytes, but four times a byte's where they differ at once.
With the code cold the library's is the cheapest where they differ in the
first bytes: at byte 0, half the byte loop's time, though each is in one
cache line. The byte loop returns from the last word of its line, the
library's mid-line: likely the next line is fetched before the return
leaves. So the game's strcmp (source/HwCopy.s) goes a byte at a time until
the first string is on a word, its return mid-line, then a word at a time,
the end tested at once, if the second is on a word too; any other pair on
a byte at a time. The pages now have it as `game`, in place of `tst`
(within a few ticks of `magic` throughout): melonDS, bad 0; not yet timed
on a console. (Nothing the game does each frame calls strcmp: names looked
up at a level's load or a weapon change, sound paths, menus, wireless. The
Download Play child keeps the library's: it has no room for it.)

## udp/ — what the Wi-Fi carries through the IP stack (DS and DSi)

Packets of several sizes and rates, both ways, against a program on a
computer of the same network:

    python3 tools/hwtest/udp/udp_echo.py

On the console: B for what a match would be (1,200 bytes 20 times a second
down, 100 bytes 30 times a second up, each frame busy for 25 ms), X for
packets in bunches, A for everything (4 minutes). The computer is found by a
broadcast; where that fails (melonDS: its network answers from 127.0.0.1),
its address goes in `_nds/hl_nds/udpprobe.txt` (melonDS: `10.64.0.1`). The
results are added to `_nds/hl_nds/udpspeed.txt`.

The ARM7 runs the wireless as the game's does: in its thread, woken every
2 ms. A first version, which woke it once a screen and never started libnds's
clock, lost all but a few packets on a DSi (not in melonDS); which of the
differences did it was not looked for.

Results on a DSi, 2027-01-02, WPA2 network at home:

| Test | Lost | |
|---|---|---|
| the match | 0 of 600, twice | 23.4 KB/s |
| down, 1,200 bytes 80 a second, busy | 0 of 240 | 94 KB/s |
| down, 1,200 bytes 120 a second, busy | 33 of 480 | 131 KB/s |
| down, 1,200 bytes 240 a second, idle | 0 of 720 | 281 KB/s |
| sent back, 64 to 1,400 bytes, idle | 0 to 4.1% | 6 to 38 ms (middle) |
| datagrams of 2,900 bytes | 0 of 60 | |
| datagrams of 4,000 bytes | all | |

- Nothing comes for 100 to 170 ms now and then, then all of it at once: what
  is shown from the network has to be that far behind, or stutter.
- With the library keeping two datagrams between two reads (lwIP's
  `MEMP_NUM_NETBUF`, never raised), and a frame of 50 ms, the match lost 41 of
  600, though all had reached the console. In melonDS, 120 a second and a read
  every 33 ms: 53% lost with 2, none with 32, which is what it keeps now.
