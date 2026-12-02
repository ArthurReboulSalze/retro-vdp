# retro-vdp

Small, deterministic C models of the video chips of the MSX family:

- the **TMS9918A** (MSX1, SG-1000, ColecoVision; the TMS9928A and TMS9929A differ only in their outputs),
- the **Yamaha V9938** (MSX2), with its **command engine** (the twelve blitter commands),
- the **Yamaha V9958** (MSX2+) as a switch on the V9938: R#25-R#27, the horizontal scroll, the YJK colour modes.

MIT licence. Plain C11, no dependencies, no allocation, no global state, no file or screen access: the chips are structures you
drive through their ports and read the picture from. Two chips with equal state and equal accesses end in equal states, byte for byte.

A permissive V9938 is rare; this one was written from the Yamaha and Texas Instruments data books (see [CREDITS.md](CREDITS.md)) for
Retro-Recomp's MSX machines, where it has run MSX2 and MSX2+ software.
**It is not validated against silicon.** Its checks are worked out by hand from the data books and compared with a reference emulator
run as a separate program; read "Known limits" before trusting a timing.

## What is modelled

| | TMS9918A | V9938 | V9958 |
|---|---|---|---|
| Ports | data, control/status | data, status, palette, register-indirect | same |
| Registers and status | R#0-R#7, S#0 | R#0-R#23, R#32-R#46, S#0-S#9 | + R#25-R#27, ID 2 in S#1 |
| Screen modes | Graphic 1, Graphic 2, Text 1, Multicolor | those, Graphic 3, Text 2 (80 columns, blink), Graphic 4-7 | + YJK and YJK+YAE in Graphic 7 |
| Sprites | mode 1: 4 a line, 5th-sprite flag, collisions | mode 1 and mode 2 (8 a line, per-line colours, CC/IC/EC, collisions with coordinates) | same |
| Picture | colour indices 0-15, one line at a time | 9-bit colours with the palette applied, a line at a time, 256-pixel modes doubled | + 15-bit YJK points |
| Interrupts | frame flag (level) | frame flag and line interrupt (R#19, R#23, FH) | same |
| Other | VRAM read-ahead, address latch quirks | 128 KB VRAM with the Graphic 6/7 interleave, palette (R#16, port 2), R#14 pointer, vertical scroll (R#23), horizontal adjust (R#18), page select, blink (R#13), even/odd page interchange (R#9 EO) | + horizontal scroll (R#26/R#27), SP2, MSK |
| Commands | | POINT, PSET, SRCH, LINE, LMMV, LMMM, LMCM, LMMC, HMMV, HMMM, YMMM, HMMC with the logical operations (IMP, AND, OR, XOR, NOT and the T variants), clipping, direction bits, S#7-S#9 | commands in every mode (R#25 CMD) |

## Known limits

- **Line granularity.** A line is drawn once, at its draw point (`V9938_DRAW_AT`, 180 cycles into the line), with the registers, palette and VRAM of that
  instant. A register written in the horizontal blank acts from the next line; one written in the displayed part acts on the whole line.
  Effects that change inside a line (raster tricks at pixel level) are not reproduced.
- **Command timing is approximate.** The engine runs through `v9938_cmd_sync`, deterministically, but each command has a start delay and an
  average cost per byte or dot in three classes (display off or beyond the picture; picture with sprites off; with sprites on), plus a cost at
  each line end. The access slots of the chip and the slots the CPU takes are not modelled. The numbers were measured on 12 November 2026
  from the outside with openMSX 22.0 run as a separate program: an authored cartridge started each command and read S#2 once, at a time found by
  bisection (4,370 runs, 200 commands per class). Against those 600 durations the model is within 4 % with the display off, 1 to 7 % on
  average in the picture, and up to about 40 % on some shapes with sprites on: real durations follow the access slots, not a straight line.
  A program that waits for a command to finish (the usual way) works; one that depends on its exact duration may not.
- **Not hardware-verified.** The expected values of the checks come from the data books; where the books are silent the behaviour was compared
  with openMSX 22.0 (below). Nothing here claims to be exact.

## Deliberately not modelled

- VRAM access slots: the speed of port 0 reads and writes against the beam (the model serves every access at once).
- The F and FH "lost" windows (a flag set a few ticks before its status read), and the frame-length change when R#9's LN bit switches between
  192 and 212 lines in the middle of a frame.
- Mid-line effects, interlace's half-line field offset, the superimpose and digitise bits, the light-pen status bits (read as 0).
- Expansion RAM (R#45 bit 6): a read gives FFh and a write is dropped.
- V9958: the wait states of WTE and the VDS pin.
- TMS9918A: the undocumented mode-bit mixes are drawn as the first documented mode their bits select; no VRAM access slots.
- Any video *output*: composite, colour burst, scanlines. The picture is data: colour indices, or 9-bit/15-bit RGB-like words. The TMS9918A's
  fixed palette is the host's to choose.

## Rules that follow openMSX

Where the data books leave a point open, the behaviour was compared with openMSX 22.0 run as a separate program and this library follows what it does. They are:
how the command registers read back; TR after a command paced by the CPU (HMMC, LMMC, LMCM); clipping at the edge of a line; LINE's step; the
EQ bit of SRCH; the horizontal adjust (R#18) taken at each line boundary and the vertical one at frame start; a change of display mode
taking effect at the next line (the CPU port's VRAM layout and the engine's screen are latched at the line boundary); the details of sprite mode 2
(CC sprites OR their colour into the sprite before them, CC and IC sprites take no part in collisions, the coordinates x + 12, y + 8 in S#3-S#6);
the fifth-sprite flag's number rules on the TMS9918A (set only while the frame and fifth-sprite flags are clear, otherwise the low bits hold the
last sprite processed). They can be revisited against another reference without touching the rest.

## Using it

```c
#include "retro_vdp/v9938.h"

static V9938 vdp;                       /* about 0.4 MB: keep it static or on the heap */

static void reg(unsigned r, uint8_t value)
{
    v9938_write(&vdp, 1, value);        /* port 1 is the control port: the value, then 80h + register */
    v9938_write(&vdp, 1, (uint8_t)(0x80 | r));
}

int main(void)
{
    v9938_init(&vdp, 0);                /* 0: V9938, 1: V9958 */
    reg(0, 0x06);                       /* Graphic 4 */
    reg(1, 0x40);                       /* display on */
    /* ... write VRAM through port 0 after setting its address through port 1 ... */
    v9938_advance(&vdp, 228 * 262);     /* one NTSC frame: 228 clock cycles a line, 262 lines */
    uint16_t colour = vdp.frame[10][20];/* 0GGG0RRR0BBB; a 256-pixel mode is doubled, so the picture is 512 wide */
    return v9938_irq(&vdp) ? 1 : (int)(colour & 1);
}
```

The host owns the clock. `v9938_advance(v, n)` adds `n` cycles of a 3.579545 MHz clock (the MSX's Z80 clock; `V9938_CLOCK_HZ`) and runs the line events
it crosses; a CPU access happens at the chip's current `cycles`. A host that advances lazily sets `cycles` itself, calls `v9938_run`, and never goes
past `v9938_next_event`. `on_line` is an optional callback at each line boundary; `v9938_irq` is the interrupt level. A picture point is a 9-bit colour
`0GGG0RRR0BBB`, or, with `V9938_COLOUR15` set (the V9958's YJK modes), `0GGGGGRRRRRBBBBB`; the border colour of each line is in `border`, the horizontal
adjust it was drawn with in `line_adjust`. `show_all_sprites` is a presentation switch (draw the sprites the chip drops from a line, behind the others);
the status flags and collisions are the same with or without it.

The TMS9918A is the same idea with `Tms9918`, `tms9918_read_data`, `tms9918_write_data`, `tms9918_read_status`, `tms9918_write_control` and
`tms9918_line_end` (call it each time the line counter runs out, 228 cycles; it draws the line, raises the frame flag at line 192 and says when the frame
wrapped). Zero the structure to reset it.

## Building and checking

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Plain C11 on a compiler with `uint64_t`: it builds with clang and gcc (checked on Windows with llvm-mingw clang and on Debian 13 with gcc 14). Each check
program prints one line per check, with the value worked out by hand next to the value found, and exits 1 on any failure.

| Program | What it checks |
|---|---|
| `tms9918_checks` | TMS9918A picture modes, sprites, flags (43 checks) |
| `tms9918_sprite_checks` | the sprite switch leaves the status and collisions alone (44) |
| `v9938_checks_regs` | ports, registers, status, palette, VRAM pointer, line and frame timing, line interrupt, adjust, blink (100) |
| `v9938_checks_modes` | the picture modes, doubling, border colours, pages, the Graphic 6/7 interleave (74) |
| `v9938_checks_sprites` | sprite mode 2: eight a line, colours, CC/IC/EC, collisions, the switch (84) |
| `v9938_checks_cmd_bytes` | HMMV, HMMM, YMMM, HMMC and the cost table (120) |
| `v9938_checks_cmd_dots` | PSET, POINT, LMMV, LMMM, LMMC, LMCM, logical operations, Graphic 5-7 (134) |
| `v9938_checks_cmd_line` | LINE, SRCH and the proof that syncing at any granularity gives the same result (111) |
| `v9958_checks` | YJK colours, the scroll, MSK (20) |
| `v9938_api_checks` | the clock calls, the callback, determinism of a copied structure (72) |

No ROM, BIOS or game data is needed or present: every check programs a fresh chip with authored values.

## Layout

```
include/retro_vdp/   tms9918.h, v9938.h        the interface
src/                 tms9918.c, v9938.c         ports, registers, status, palette and the line events
                     v9938_draw.c, v9938_cmd.c  the picture and the command engine
                     tms_tiles.inc              the legacy modes and mode-1 sprites, shared by both chips
tests/               the check programs
```

## Licence

MIT, Copyright (c) 2026 ArthurReboulSalze. See [LICENSE](LICENSE); sources and what they stand on are in [CREDITS.md](CREDITS.md).
