# Rules for coding agents

These apply to any coding agent working in this repository.

## Commits

- Ask for the owner's approval before every commit and every push. Show the full message first. Approval covers only what was shown.
- One commit is one topic. If the description would go over its limit, split the commit.
- Title: 128 characters at most, aim for about 72. Format `<area>: <what>`, imperative mood, no trailing period.
- Description: 256 characters at most in total, 1 to 3 short bullets. Optional if the title is enough.
- Say why, or what changes visibly, not how the code does it.
- No `Co-Authored-By` or other attribution lines. No "Generated with" lines.
- No file lists, memory sizes, format version numbers or step-by-step narration of the code.
- Count the characters before committing.

Example:

    net: add end-of-match intermission screen

    - Camera on info_intermission point, scores and stats shown
    - Duration set by host

## Game data

- Never add game files to the repository: Valve or mod assets, or anything converted from them. `sdroot/`, `sdroot-stage/` and `build/` are ignored for this reason.
- Never publish a build made with `HLDS_CHILD_TESTPACK`: it puts a map's data in the child ROM.
- The one exception is the owner's real captures in `docs/screenshots/`.

## Art and AI

- AI may help with the user interface only: menu layout, frames, buttons, simple icons.
- Every other visual or audio asset must not be AI-generated: textures, models, sprites, illustrations, title or loading pictures, logos, cover or banner art, sounds, music, voices, and any screenshot, preview or video of the game.
- Such assets are made by a person, or come from the player's own game files through the converter.

## Code

- No heap allocation during gameplay. Use static pools.
- Fixed point in hot paths.
- No runtime division in hot paths. `tools/arm9-report.sh` lists what the hot list calls.
- Nothing in a DS guest's match peak that a menu uses.
- No interrupt handler may use the divider or the square-root unit, directly or through any call: that covers our root, and libnds's `div32`, `sqrt32`, `normalizef32` and the like. Each unit holds one sum, and libnds's routines don't hold interrupts off. Our 64-bit divide (`source/HwMath.s`, Kuratius's) uses neither unit and may be used anywhere. `tools/irq-divider.py` fails the build otherwise; a new handler goes in its list.
- Inline asm tells the compiler all it reads and writes. Each register goes in as an operand or a clobber, and `"cc"` goes in if it changes the flags. Each piece of memory goes in as a memory operand of its exact size: `"m"(*(const std::uint32_t (*)[8])from)`, or `(*(const char (*)[])p)` when the size is not known.
  - With that done, the block needs no `volatile` and no `"memory"` clobber. A block that only works with them has wrong constraints.
  - `volatile` is for an effect no operand can state: a system register (`mrs`/`msr`), a delay, a compiler barrier. For a barrier, prefer `std::atomic_signal_fence`.
  - Put one step in asm and the loop in C++, so the compiler can unroll it.
  - An address the step moves on goes in as `"+r"`, and the instruction moves it: `ldmia %[in]!, {...}`. That spares the compiler an add, and is right in Thumb too, where the assembler gives an LDM without `!` its writeback anyway.
  - GCC sizes a block by its lines. Keep labels on an instruction's line, and don't end the string with a newline.
  - Write it in unified syntax, as the `.s` files are: the build passes `-masm-syntax-unified`. In Thumb, a flag-setting instruction takes its `s`: `adds`, `movs`.
- `volatile` data is for hardware registers, memory another processor or DMA uses, a variable shared with an interrupt handler, or keeping a benchmark's work from being removed. Anywhere else it hides a bug: find the real one.
- Settings are written when leaving a page, not on every change.
- Check integer maths with integers: a root by `r*r <= v < (r+1)*(r+1)`, a quotient by Python's `//` or `math.isqrt`, never through a double. melonDS is not the reference for the console's divider and root units: `tools/hwtest/` probes are.
- A product of two 16-bit values in ARM code: `shared/HlDsp.hpp` (SMULxy, SMULWy, SMLAxy). A 64-bit divide by a constant whose numerator fits 32 bits: divide in 32 bits, which is a multiply.
- `shared/` is compiled into the ROM and the converter, so it stays free of console-only code unless guarded.
- Code for one game only goes under its flag, `#if HLDS_WITH(OPFOR)` (or `SHIFT`, `HALFLIFE`: `shared/HlGameBuild.hpp`), so the other games' ROMs leave it out.
- `helpSrc/` is reference material and is git-ignored. Write new code from the behaviour you need; do not copy or translate code from it.
- NPC walking, routes and scripts: on a console the think worker answers late, and the host replays plan in the frame, so they hide it. After any change there, run the scripted diags with `DIAG_DEFERRED=ds DIAG_DEFER_EVERY=6 DIAG_DEFER_MOST=1` (and `dsi`) and check nobody stands in a walk or run. Never leave a walker in a state where it "moves" without getting on; a route is planned round people as well as walls, and on its way the look ahead decides about whoever steps into it. `docs/TECHNICAL.md` (the think worker) has the rules.

## Before any commit

Build both ROMs and the converter, then run the host suites:

```sh
HLDS_JOBS=2 ./make.sh
cmake -S tools/hlds-convert -B build/convert
cmake --build build/convert -j2
ctest --test-dir build/convert
```

- Say what was checked on hardware and what was not. An emulator run isn't a hardware check.
- Without `HLDS_VALVE_DIR`, many suites skip their real work and still pass. Set it to a Half-Life `valve` folder to run the checks that play the maps, and say which way you ran them.
- Rebuilds are memory-hungry. Run one build at a time, and use `HLDS_JOBS=1` after changing a widely included `shared/` header.
- Emulator runs (`tools/emu/`) use the repository's `sdroot/`, which the owner also plays from. Back up its saves and settings first, and restore them afterwards.

## Where things live

| Folder | What it is |
|---|---|
| `shared/` | File formats, fixed-point maths, game rules: compiled by the ROM and the converter, so host tests run the console's code |
| `source/` | The ARM9 engine |
| `dll/` | The game: its core linked into both programs; its families (bosses, soldiers, match rules) register with it |
| `child/` | The Download Play child: the same engine and game core in one program; the host sends the families a demo needs |
| `arm7/` | The ARM7 program |
| `teak/` | The DSi's DSP program |
| `tools/hlds-convert/` | The converter: `core` (no Qt), `cli`, `gui`, `tests` |
| `tools/emu/`, `tools/ref/`, `tools/hwtest/` | Emulator runs, reference runs of the real game, hardware probes |
| `architectds_nea_mod/` | The ROM build system |
| `docs/TECHNICAL.md` | How and why things work |

## Forks the build needs

Installed under `$BLOCKSDSEXT`, on top of BlocksDS and the Wonderful Toolchain:

| Fork | Installed as | Used for |
|---|---|---|
| [nitro-engine](https://github.com/Warioware64/nitro-engine) | `nitro-engine-advanced` | Graphics engine |
| [dswifi](https://github.com/Warioware64/dswifi) | `dswifi_dl` | Wireless and Download Play |
| [teak-llvm](https://github.com/Warioware64/teak-llvm) | `llvm-teak` | DSP compiler (optional) |
| [libteak](https://github.com/Warioware64/libteak) | `libteak` | DSP library (optional) |

Without the DSP toolchain the ROM still builds, with no DSP audio.
