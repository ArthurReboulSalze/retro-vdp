/* The V9938: ports, registers, status, palette, the VRAM pointer and the line events. MIT, Retro-Recomp.
 *
 * Written from the V9938 Technical Data Book and the MSX2 Technical Handbook; behaviour the books leave open was
 * checked against openMSX 22.0 run as a separate program (see CREDITS.md; no code or table of it is here). The picture is
 * drawn in v9938_draw.c, the command engine runs in v9938_cmd.c (synced before every event that can see it or change
 * what it sees).
 *
 * Time: two events per line of 228 clock cycles. The line boundary (the start of the left border) moves the line
 * counter, raises F at the first line after the picture and wraps the frame; the draw point, V9938_DRAW_AT cycles later
 * (the start of the right border), draws the line with the registers, palette and VRAM of that instant, evaluates its
 * sprites and raises FH when the line matches R#19. A register written in the horizontal blank takes effect on the next
 * line; inside the displayed part of a line it acts on the whole line (line granularity).
 *
 * Not modelled (README.md, "Not modelled"): the access-slot timing of port 98h, the F and FH "lost" windows, the frame-length change
 * when R#9 LN switches between 192 and 212 lines, mid-line effects, interlace's half-line field offset, the
 * superimpose and digitise bits, the expansion RAM (R#45 bit 6: reads FFh, writes dropped).
 *
 * The V9958 (MSX2+; Yamaha's V9958 technical data and the MSX2+ technical documents): R#25 (CMD, VDS, YAE, YJK, WTE, MSK,
 * SP2), R#26 and R#27 (the horizontal scroll in 8-dot and 1-dot steps) and the ID 2 in S#1 bits 1-5. Not modelled: WTE's
 * wait states (no access slots here) and VDS (a pin function). */
#include "retro_vdp/v9938.h"

#include <string.h>

#include "v9938_internal.h"

/* Bits each register keeps (R#0-R#23). */
static const uint8_t reg_masks[24] = {
    0x7E, 0x7F, 0x7F, 0xFF, 0x3F, 0xFF, 0x3F, 0xFF,
    0xFB, 0xBF, 0x07, 0x03, 0xFF, 0xFF, 0x07, 0x0F,
    0x0F, 0xBF, 0xFF, 0xFF, 0x3F, 0x3F, 0x3F, 0xFF,
};

/* The colours after a reset (V9938 Technical Data Book, appendix: the initial palette), 0GGG0RRR0BBB. */
static const uint16_t reset_palette[16] = {
    0x000, 0x000, 0x611, 0x733, 0x117, 0x327, 0x151, 0x627,
    0x171, 0x373, 0x661, 0x664, 0x411, 0x265, 0x555, 0x777,
};

void v9938_reset(V9938 *v)
{
    v->line = 0;
    v->cycles = 0;
    v->next_line = V9938_CYCLES_PER_LINE;
    v->next_draw = V9938_DRAW_AT;
    v->frames = 0;
    memset(v->reg, 0, sizeof v->reg);
    v->status0 = v->status1 = 0;
    v->status2 = 0x0C;
    v->pointer = 0;
    v->latch = v->first = v->readahead = 0;
    v->pal_latch = v->pal_first = 0;
    memcpy(v->palette, reset_palette, sizeof v->palette);
    v->collision_x = v->collision_y = 0;
    v->blink_on = v->blink_count = 0;
    v->lines_latched = 192;
    v->adjust_h = v->adjust_v = 0;
    memset(v->line_adjust, 0, sizeof v->line_adjust);
    v9938_cmd_reset(v);
    v->lines_per_frame = V9938_LINES_NTSC;              /* R#9 is 0 after a reset: 60 Hz until the BIOS sets PAL */
    v->vblank_line = 192;
}

void v9938_init(V9938 *v, int v9958)
{
    memset(v, 0, sizeof *v);
    v->v9958 = v9958 != 0;
    v9938_reset(v);
}

/* The physical cell the CPU port reaches: the logical address (R#14, the pointer) through the layout of the screen latched
 * at the last line boundary (the engine's too): a switch between G4/G5 and G6/G7 takes effect at the next line. */
static uint32_t vram_address(const V9938 *v)
{
    int interleaved = v->cmd.mode == 2 || v->cmd.mode == 3;
    return v9938_physical(((uint32_t)(v->reg[14] & 7) << 14) | v->pointer, interleaved);
}

/* After an access: the pointer counts in 16 KB; in the modes of the V9938 (M4 or M5 set) its carry moves R#14. */
static void step_pointer(V9938 *v)
{
    v->pointer = (uint16_t)((v->pointer + 1) & 0x3FFF);
    if (v->pointer == 0 && (v->reg[0] & 0x0C))
        v->reg[14] = (uint8_t)((v->reg[14] + 1) & 7);
}

static uint8_t read_data(V9938 *v)
{
    v9938_cmd_sync(v, v->cycles);
    uint8_t value = v->readahead;
    v->readahead = (v->reg[45] & 0x40) ? 0xFF : v->vram[vram_address(v)];
    step_pointer(v);
    return value;
}

static void write_data(V9938 *v, uint8_t value)
{
    v9938_cmd_sync(v, v->cycles);
    if (!(v->reg[45] & 0x40))
        v->vram[vram_address(v)] = value;
    v->readahead = value;
    step_pointer(v);
}

/* The cycle inside the current line, 0 at the line boundary. */
static unsigned line_cycle(const V9938 *v)
{
    uint64_t start = v->next_line - V9938_CYCLES_PER_LINE;
    return v->cycles >= start ? (unsigned)(v->cycles - start) : 0;
}

/* The line R#19 asks for, in display lines from line 0: (R#19 - R#23) mod 256. */
static unsigned line_irq_line(const V9938 *v)
{
    return (unsigned)((v->reg[19] - v->reg[23]) & 0xFF);
}

/* The last line a line interrupt can match before the counter resets (the lines between the picture's start and the
 * next frame's: 17 at 60 Hz, 44 at 50 Hz, ten more with 192 lines; the data book's section on R#19). */
static int line_irq_possible(const V9938 *v, unsigned line)
{
    unsigned to_display = (v->lines_per_frame == V9938_LINES_PAL ? 44u : 17u) + (v->lines_latched == 192 ? 10u : 0u);
    return line < v->lines_per_frame - to_display;
}

static uint8_t read_status(V9938 *v)
{
    unsigned index = v->reg[15] & 0x0F;
    uint8_t value;
    switch (index) {
    case 0:
        value = v->status0;
        v->status0 &= 0x1F;                    /* F, the ninth-sprite flag and the collision flag clear on a read */
        break;
    case 1:
        if (v->reg[0] & 0x10) {                /* line interrupt enabled: FH is a latch, cleared by this read */
            value = v->status1 & 1;
            v->status1 &= (uint8_t)~1;
        } else {                               /* disabled: FH is live, from the match line's draw point to its end */
            value = (v->line == line_irq_line(v) && line_cycle(v) >= V9938_DRAW_AT) ? 1 : 0;
        }
        value |= v->v9958 ? 0x04 : 0x00;       /* ID bits 1-5: 0 on the V9938, 2 on the V9958; light pen bits: 0 */
        break;
    case 2: {
        v9938_cmd_sync(v, v->cycles);
        unsigned c = line_cycle(v);
        int hr = !(c >= 9 && c < V9938_DRAW_AT);
        int vr = v->line >= v->vblank_line && v->line + 1 < v->lines_per_frame;
        value = (uint8_t)((v->status2 & 0x02) | 0x0C | (hr ? 0x20 : 0) | (vr ? 0x40 : 0) | v9938_cmd_status(v));
        break;
    }
    case 3: value = (uint8_t)(v->collision_x & 0xFF); break;
    case 4: value = (uint8_t)(0xFE | ((v->collision_x >> 8) & 1)); break;
    case 5:
        value = (uint8_t)(v->collision_y & 0xFF);
        v->collision_x = v->collision_y = 0;   /* a read of S#5 clears the coordinates */
        break;
    case 6: value = (uint8_t)(0xFC | ((v->collision_y >> 8) & 3)); break;
    case 7: value = v9938_cmd_read_colour(v); break;
    case 8: value = (uint8_t)(v9938_cmd_border_x(v, 0) & 0xFF); break;
    case 9: value = (uint8_t)(0xFE | ((v9938_cmd_border_x(v, 1) >> 8) & 1)); break;
    default: value = 0xFF; break;
    }
    return value;
}

static void write_register(V9938 *v, unsigned index, uint8_t value)
{
    if (index >= 32 && index <= 46) {
        v9938_cmd_write(v, (int)index - 32, value);
        return;
    }
    if (index >= 25 && index <= 27 && v->v9958) {
        static const uint8_t v9958_masks[3] = { 0x7F, 0x3F, 0x07 };
        v9938_cmd_sync(v, v->cycles);      /* R#25 CMD changes which modes the engine draws in */
        v->reg[index] = value & v9958_masks[index - 25];
        return;
    }
    if (index >= 24)
        return;                                /* R#24-R#31 and R#47-R#63 do not exist (R#25-R#27 on the V9958) */
    value &= reg_masks[index];
    if (index == 0 || index == 1 || index == 8 || index == 9)
        v9938_cmd_sync(v, v->cycles);      /* the engine's screen and cost class come from these */
    uint8_t old = v->reg[index];
    v->reg[index] = value;
    switch (index) {
    case 0:
        if ((old & 0x10) && !(value & 0x10))
            v->status1 &= (uint8_t)~1;         /* line interrupt disabled: its pending flag goes */
        break;
    case 13:                                   /* writing R#13 restarts blinking, even with the same value */
        v->blink_on = (value & 0xF0) != 0;
        v->blink_count = ((value & 0xF0) && (value & 0x0F)) ? (uint8_t)((value >> 4) * 10) : 0;
        break;
    case 16:
        v->pal_latch = 0;                      /* a half-written palette entry is abandoned */
        break;
    default:
        break;
    }
}

static void write_control(V9938 *v, uint8_t value)
{
    if (!v->latch) {
        v->first = value;
        v->latch = 1;
        return;
    }
    v->latch = 0;
    if (value & 0x80) {
        if (!(value & 0x40))
            write_register(v, value & 0x3F, v->first);
        return;                                /* bits 7 and 6 both set: ignored */
    }
    v->pointer = (uint16_t)(((value & 0x3F) << 8) | v->first);
    if (!(value & 0x40)) {                     /* read setup: the VDP prefetches the first byte */
        v9938_cmd_sync(v, v->cycles);
        v->readahead = (v->reg[45] & 0x40) ? 0xFF : v->vram[vram_address(v)];
        step_pointer(v);
    }
}

static void write_palette(V9938 *v, uint8_t value)
{
    if (!v->pal_latch) {
        v->pal_first = value;
        v->pal_latch = 1;
        return;
    }
    v->pal_latch = 0;
    v->palette[v->reg[16] & 0x0F] = (uint16_t)(((value << 8) | v->pal_first) & 0x777);
    v->reg[16] = (uint8_t)((v->reg[16] + 1) & 0x0F);
}

uint8_t v9938_read(V9938 *v, unsigned port)
{
    switch (port & 3) {
    case 0: v->latch = 0; return read_data(v);   /* a read of the data or the status port abandons a half-written control pair */
    case 1: v->latch = 0; return read_status(v);
    default: return 0xFF;                      /* the palette and register ports are write-only: a read does not reach the VDP */
    }
}

void v9938_write(V9938 *v, unsigned port, uint8_t value)
{
    switch (port & 3) {
    case 0:
        v->latch = 0;
        write_data(v, value);
        break;
    case 1:
        write_control(v, value);
        break;
    case 2:
        write_palette(v, value);
        break;
    default: {                                 /* port 3: the register R#17 points at, then R#17 moves on unless bit 7 */
        uint8_t pointer = v->reg[17], target = pointer & 0x3F;
        write_register(v, target, value);
        if (!(pointer & 0x80))
            v->reg[17] = (uint8_t)((target + 1) & 0x3F);
        break;
    }
    }
}

int v9938_irq(const V9938 *v)
{
    return ((v->status0 & 0x80) && (v->reg[1] & 0x20)) || ((v->status1 & 1) && (v->reg[0] & 0x10));
}

/* The frame starts: what the V9938 takes once per frame: the standard (R#9 bit 1), the
 * picture height (R#9 bit 7), the adjust (R#18), the even/odd field, the blink counter. */
static void frame_start(V9938 *v)
{
    v->status2 ^= 0x02;
    v->lines_per_frame = (v->reg[9] & 0x02) ? V9938_LINES_PAL : V9938_LINES_NTSC;
    v->lines_latched = (v->reg[9] & 0x80) ? 212 : 192;
    v->adjust_v = (int8_t)((((v->reg[18] >> 4) & 0x0F) ^ 7) - 7);
    if (v->blink_count) {
        if (--v->blink_count == 0) {
            v->blink_on = !v->blink_on;
            v->blink_count = (uint8_t)((v->blink_on ? v->reg[13] >> 4 : v->reg[13] & 0x0F) * 10);
        }
    }
}

static void fold_trace(V9938 *v)
{
    uint32_t h = v->frame_trace ^ 2166136261u;
    const uint8_t *p = (const uint8_t *)v->frame;
    for (size_t i = 0; i < sizeof v->frame; ++i) h = (h ^ p[i]) * 16777619u;
    p = (const uint8_t *)v->border;
    for (size_t i = 0; i < sizeof v->border; ++i) h = (h ^ p[i]) * 16777619u;
    p = (const uint8_t *)v->line_adjust;
    for (size_t i = 0; i < sizeof v->line_adjust; ++i) h = (h ^ p[i]) * 16777619u;
    for (int i = 0; i < 24; ++i) h = (h ^ v->reg[i]) * 16777619u;
    for (int i = 32; i < 47; ++i) h = (h ^ v->reg[i]) * 16777619u;
    h = (h ^ v->cmd.status) * 16777619u;
    p = (const uint8_t *)v->palette;
    for (size_t i = 0; i < sizeof v->palette; ++i) h = (h ^ p[i]) * 16777619u;
    v->frame_trace = (h ^ v->status0) * 16777619u;
}

/* The draw point of line `line`: the picture line, its sprites, the line interrupt. */
static void draw_point(V9938 *v, unsigned line)
{
    if (line < v->lines_latched && line < V9938_LINES)
        v9938_draw_line(v, (int)line);
    if ((v->reg[0] & 0x10) && line == line_irq_line(v) && line_irq_possible(v, line))
        v->status1 |= 1;
}

/* The line boundary: the counter moves; F at the first line after the picture; the frame wraps. */
static void line_boundary(V9938 *v)
{
    ++v->line;
    v->vblank_line = (v->reg[9] & 0x80) ? 212 : 192;   /* R#9 LN as it is at this line */
    if (v->line == v->vblank_line)
        v->status0 |= 0x80;
    if (v->line >= v->lines_per_frame) {
        v->line = 0;
        ++v->frames;
        if (v->trace_frames)
            fold_trace(v);
        frame_start(v);
    }
    v->adjust_h = (int8_t)(((v->reg[18] & 0x0F) ^ 7) - 7);   /* R#18 written during the last line applies from this one */
    if (v->on_line)
        v->on_line(v->on_line_user);
}

void v9938_advance(V9938 *v, uint64_t cycles)
{
    v->cycles += cycles;
    v9938_run(v);
}

void v9938_run(V9938 *v)
{
    for (;;) {
        if (v->next_draw <= v->next_line) {
            if (v->cycles < v->next_draw)
                break;
            uint64_t at = v->next_draw;
            v->next_draw += V9938_CYCLES_PER_LINE;
            v9938_cmd_sync(v, at);
            draw_point(v, v->line);
        } else {
            if (v->cycles < v->next_line)
                break;
            uint64_t at = v->next_line;
            v->next_line += V9938_CYCLES_PER_LINE;
            v9938_cmd_sync(v, at);         /* the engine reaches the boundary with the line's cost class */
            line_boundary(v);
            v9938_cmd_line(v);
        }
    }
}

uint32_t v9938_picture_hash(const V9938 *v)
{
    uint32_t h = 2166136261u;
    const uint8_t *p = (const uint8_t *)v->frame;
    for (size_t i = 0; i < sizeof v->frame; ++i) h = (h ^ p[i]) * 16777619u;
    p = (const uint8_t *)v->border;
    for (size_t i = 0; i < sizeof v->border; ++i) h = (h ^ p[i]) * 16777619u;
    p = (const uint8_t *)v->line_adjust;
    for (size_t i = 0; i < sizeof v->line_adjust; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}

uint32_t v9938_vram_hash(const V9938 *v)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof v->vram; ++i) h = (h ^ v->vram[i]) * 16777619u;
    return h;
}
