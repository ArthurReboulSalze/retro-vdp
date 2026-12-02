# Credits

## What the chips were written from

- **Texas Instruments**, *TMS9918A, TMS9928A, TMS9929A Video Display Processors* data manual.
- **Sean Young**, *The TMS9918A Video Display Processor*, notes on its undocumented behaviour (the address latch, the fifth-sprite flag, the
  mode-bit mixes).
- **Yamaha** (with ASCII Corporation), *V9938 MSX-VIDEO Technical Data Book* (August 1985): the registers, the screen modes, the sprite modes, the
  palette and the command engine, including the reset palette, the register masks and the sprite colours of Graphic 7, which are the book's tables.
- **Yamaha**, *V9958 MSX-VIDEO* technical data, and ASCII Corporation's *MSX2 Technical Handbook* and the MSX2+ technical documents.

The command engine's timing numbers are not from a book: they are averages measured from the outside (see the README, "Known limits").

## openMSX

[openMSX](https://openmsx.org) (GPL-2.0) was used as a **reference program**, not as a source of code.

- It was **run as a separate program** to compare behaviour the books leave open (status and flag rules, how the command registers read back, sprite
  mode 2's details, the display-mode change at a line boundary), and its command timing was **measured from the outside** with authored MSX2 software,
  one status read per run.
- While the chips were being specified, parts of openMSX's **source were also read** to learn what the chip does (for example register masks and
  flag rules; the VDP, command engine and sprite checker files). That was reading for facts about the hardware.
- **No code, table or data file of openMSX is in this repository.** On 2 December 2026 the sources here were compared with openMSX 22.0's video sources
  (and with the sources of four other projects that were at hand) by sequences of ten consecutive tokens: 1.5 % of ours occur in openMSX's, and what
  they are is hardware constants (the register masks, the reset palette, the Graphic 7 sprite colours, the VRAM address formulas of the bitmap modes) and
  ordinary loop idioms; no routine is shared. Our comments share 9 of 11,608 six-word sequences with openMSX's text, all of them common phrases.
  The other sources share 0.0 to 0.4 %.

If you need a stricter guarantee than that, treat the behaviours listed under "Rules that follow openMSX" in the README as the places to re-derive
independently.

## Licence of this work

MIT, Copyright (c) 2026 ArthurReboulSalze, as in [LICENSE](LICENSE). No ROM, BIOS or game data is in this repository; the checks use authored
values only.
