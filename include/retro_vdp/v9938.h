/* The Yamaha V9938 video chip (the MSX2's VDP) and its V9958 successor (the MSX2+'s), with the command engine.
 * MIT. See README.md for what is modelled and what is not.
 *
 * The chip knows nothing of the machine around it. The host
 *   - calls v9938_write / v9938_read for the four CPU ports (data, control, palette, register-indirect),
 *   - moves time with v9938_advance (or sets `cycles` itself and calls v9938_run), in cycles of a 3.579545 MHz clock
 *     (228 per line, six VDP ticks each), and lets the chip run the line events that time crosses,
 *   - reads the interrupt request with v9938_irq (a level, held until the status register is read),
 *   - takes the picture from `frame` (9-bit colours, 512 wide, one line per drawn line) and `border`.
 * Everything the chip owns is in the one V9938 structure: it can be copied with an assignment (a save state, a rollback
 * snapshot), and equal states fed equal inputs give equal results. */
#ifndef RETRO_VDP_V9938_H
#define RETRO_VDP_V9938_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    V9938_CYCLES_PER_LINE = 228,   /* clock cycles a line lasts (1368 VDP ticks) */
    V9938_LINES_NTSC = 262,        /* lines of a frame at 60 Hz (R#9 bit 1 clear) */
    V9938_LINES_PAL = 313,         /* and at 50 Hz */
    V9938_WIDTH = 512,             /* half-pixels a picture line holds: a 256-pixel mode is doubled */
    V9938_LINES = 212,             /* the most picture lines (R#9 bit 7 set); 192 otherwise */
    V9938_VRAM = 0x20000,          /* 128 KB */
    V9938_DRAW_AT = 180,           /* clock cycles after a line's start at which it is drawn (the start of the right border) */
    V9938_CLOCK_HZ = 3579545       /* the clock the cycle counts are in (the MSX's Z80 clock) */
};

/* A picture point is a 9-bit colour, 0GGG0RRR0BBB, or, with this bit set, a 15-bit colour 0GGGGGRRRRRBBBBB (the V9958's YJK
 * modes). No 9-bit colour has the bit. */
enum { V9938_COLOUR15 = 0x8000 };

/* The command engine's registers and working state (R#32-R#46 live; the rest is internal). */
typedef struct {
    uint16_t sx, sy, dx, dy, nx, ny;   /* R#32-R#43 (9, 10, 9, 10, 10, 10 bits) */
    uint8_t col, arg, cmd;             /* R#44 (also S#7), R#45, R#46 (0 when no command runs) */
    uint8_t status;                    /* S#2's TR 80h, BD 10h, CE 01h */
    uint8_t transfer;                  /* HMMC/LMMC: a byte given by R#44 not yet used; LMCM: the first dot still to fetch */
    uint8_t mode;                      /* the engine's screen (0 G4, 1 G5, 2 G6, 3 G7, FFh none), latched at line boundaries */
    uint16_t asx, adx, anx;            /* working source X (S#8/S#9), destination X, units left in the line */
    uint64_t next;                     /* the VDP tick (6 per clock cycle) of the next unit while CE is set */
    uint64_t writes;                   /* writes to R#46 */
    uint64_t started[16];              /* commands started, by R#46's high nibble */
} V9938Cmd;

/* VRAM is kept as the chip holds it: two banks, so Graphic 6 and 7 see their logical addresses interleaved (even bytes in
 * the first 64 KB, odd bytes in the second), while every other mode sees them in order. */
static inline uint32_t v9938_physical(uint32_t logical, int interleaved)
{
    logical &= 0x1FFFF;
    return interleaved ? (logical >> 1) | ((logical & 1) << 16) : logical;
}
/* Whether R#0 and R#1 select Graphic 6 (mode 14h) or Graphic 7 (1Ch). */
static inline int v9938_interleaved(const uint8_t *reg)
{
    int mode = ((reg[0] & 0x0E) << 1) | ((reg[1] >> 2) & 2) | ((reg[1] >> 4) & 1);
    return mode == 0x14 || mode == 0x1C;
}

typedef struct V9938 {
    uint8_t vram[V9938_VRAM];          /* physical: see v9938_physical */
    uint8_t reg[48];                   /* R#0-R#23 masked (R#25-R#27 on the V9958); R#32-R#46 mirror cmd */
    uint8_t status0, status1, status2; /* S#0; S#1 FH latch; S#2 EO in bit 1 */
    uint16_t pointer;                  /* 14 bits */
    uint8_t latch, first, readahead;   /* port 1 latch and its first byte; the data buffer of port 0 */
    uint8_t pal_latch, pal_first;      /* port 2's two-byte latch */
    uint16_t palette[16];              /* 0GGG0RRR0BBB */
    uint16_t collision_x, collision_y; /* S#3-S#6 */
    uint8_t blink_on, blink_count;     /* R#13 */
    uint8_t lines_latched;             /* 192 or 212, taken at frame start */
    /* R#18: the horizontal adjust is taken at each line boundary (a write applies from the next line); the vertical one at
     * frame start. */
    int8_t adjust_h, adjust_v;
    /* The picture: 9-bit colours, palette applied when the line was drawn; 256-pixel modes doubled. The border colour of each
     * line (even and odd half-pixels: Graphic 5 pairs). */
    uint16_t frame[V9938_LINES][V9938_WIDTH];
    uint16_t border[V9938_LINES][2];
    uint8_t line_mode[V9938_LINES];
    int8_t line_adjust[V9938_LINES];   /* the horizontal adjust each picture line was drawn with (the host shifts it) */
    V9938Cmd cmd;
    uint8_t v9958;                     /* 1: the V9958 (set by v9938_init): R#25-R#27, ID 2 in S#1, scroll, YJK, CMD */

    /* Time. The host moves `cycles`; the line events happen at `next_line` and `next_draw`. */
    uint64_t cycles;
    uint64_t next_line;                /* the cycle of the next line boundary */
    uint64_t next_draw;                /* the cycle of the current line's draw point (V9938_DRAW_AT after its start) */
    unsigned line;                     /* the line the beam is on, 0 at the top of the picture */
    unsigned lines_per_frame;          /* 262 or 313, taken from R#9 at each frame */
    unsigned vblank_line;              /* the line whose start raises the frame flag: 192 or 212 */
    uint64_t frames;
    uint8_t show_all_sprites;          /* presentation only, off by default: also draw the sprites the chip leaves out of a
                                        * line (past the eighth, or the fourth in sprite mode 1), behind the others; the status
                                        * flags, the collisions and everything a program reads stay as without it */

    /* Hooks and traces. */
    void (*on_line)(void *user);       /* optional: called after each line boundary */
    void *on_line_user;
    uint8_t trace_frames;              /* comparisons: fold every frame's picture and chip state into frame_trace */
    uint32_t frame_trace;
} V9938;

/* Zero the chip, set the model (0: V9938, 1: V9958) and reset it: the registers, the palette, the clock. */
void v9938_init(V9938 *v, int v9958);
/* Reset as a power-on does: the registers, palette, status, command engine and clock; VRAM, the model, the hooks and the
 * trace switch are kept. */
void v9938_reset(V9938 *v);

/* The CPU's four ports: 0 data (98h on the MSX), 1 control or status (99h), 2 palette (9Ah, write only), 3 register-indirect
 * (9Bh, write only). A read of port 2 or 3 gives FFh. Accesses happen at the current `cycles`. */
uint8_t v9938_read(V9938 *v, unsigned port);
void v9938_write(V9938 *v, unsigned port, uint8_t value);

/* The interrupt request: the frame flag (F) with R#1 IE0, or the line flag (FH) with R#0 IE1. A level. */
int v9938_irq(const V9938 *v);

/* Add `cycles` to the clock and run the line events (the line boundary, the draw point) it crosses. */
void v9938_advance(V9938 *v, uint64_t cycles);
/* Run the line events at or before `cycles` (for a host that sets `cycles` itself). */
void v9938_run(V9938 *v);
/* The cycle of the next line event: a host that advances lazily must not move past it without running it. */
static inline uint64_t v9938_next_event(const V9938 *v)
{
    return v->next_draw < v->next_line ? v->next_draw : v->next_line;
}

/* Draw one picture line now with the chip's present registers, palette and VRAM (the draw point does this by itself). */
void v9938_draw_line(V9938 *v, int line);

/* FNV-1a of the picture (frame, border, line_adjust) and of VRAM, for comparing runs. */
uint32_t v9938_picture_hash(const V9938 *v);
uint32_t v9938_vram_hash(const V9938 *v);

#ifdef __cplusplus
}
#endif
#endif
