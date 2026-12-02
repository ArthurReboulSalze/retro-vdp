#include <stddef.h>
/* Checks of the V9938's interface rather than of its picture: the clock (v9938_advance, v9938_run, v9938_next_event), the line callback, the
 * ports a CPU cannot read, and determinism (a copy of the structure, given the same accesses, ends in the same state; given different
 * ones, in a different state). Authored for this library. MIT, Retro-Recomp. */
#include "retro_vdp/v9938.h"

#include <stdio.h>
#include <string.h>

static int failures, checks;
#define REQUIRE(cond, text) do { ++checks; if (!(cond)) { printf("FAIL: %s\n", text); ++failures; } } while (0)

static V9938 a, b, copy;

static void reg(V9938 *v, unsigned r, uint8_t value) { v9938_write(v, 1, value); v9938_write(v, 1, (uint8_t)(0x80 | r)); }

/* Graphic 4, display on, sprites off, a recognisable VRAM, then an HMMV started over most of the page. */
static void scene(V9938 *v)
{
    v9938_init(v, 0);
    reg(v, 0, 0x06); reg(v, 1, 0x40); reg(v, 2, 0x1F); reg(v, 8, 0x0A);
    for (unsigned i = 0; i < 0x8000; ++i) v->vram[i] = (uint8_t)(i * 7 + (i >> 8));
    v9938_advance(v, 3 * V9938_CYCLES_PER_LINE);   /* the engine takes the screen at a line boundary */
    reg(v, 17, 36);
    const uint8_t command[11] = { 4, 0, 20, 0, 200, 0, 90, 0, 0xA5, 0, 0xC0 };   /* DX 4, DY 20, NX 200, NY 90, colour A5h, HMMV */
    for (int i = 0; i < 11; ++i) v9938_write(v, 3, command[i]);
}

static unsigned lines_seen;
static void on_line(void *user) { ++*(unsigned *)user; }

int main(void)
{
    /* Ports: the palette and register ports are write-only. */
    v9938_init(&a, 0);
    REQUIRE(v9938_read(&a, 2) == 0xFF && v9938_read(&a, 3) == 0xFF, "ports 2 and 3 read FFh");
    REQUIRE(a.lines_per_frame == V9938_LINES_NTSC && a.line == 0 && a.cycles == 0, "a reset chip is at the top of an NTSC frame");
    REQUIRE(a.next_line == V9938_CYCLES_PER_LINE && a.next_draw == V9938_DRAW_AT, "its first events: the draw point, then the line boundary");
    REQUIRE(v9938_next_event(&a) == V9938_DRAW_AT, "the next event is the draw point of line 0");

    /* advance and run: the same clock, reached two ways, gives the same chip. */
    scene(&a);
    scene(&b);
    for (int step = 0; step < 400; ++step) {
        uint64_t n = 37 + (uint64_t)(step % 11) * 53;
        v9938_advance(&a, n);
        b.cycles += n;
        v9938_run(&b);
    }
    REQUIRE(a.cycles == b.cycles && v9938_picture_hash(&a) == v9938_picture_hash(&b) && v9938_vram_hash(&a) == v9938_vram_hash(&b),
            "advancing by v9938_advance or by setting the clock and running is the same");
    REQUIRE(a.cmd.status == b.cmd.status && a.line == b.line && a.frames == b.frames, "and so are the engine and the beam");
    REQUIRE(v9938_next_event(&a) > a.cycles, "after a run, the next event lies ahead");

    /* A lazy host: stepping event by event reaches the same state as one long advance. */
    scene(&a);
    scene(&b);
    v9938_advance(&a, 300000);
    while (b.cycles < 300000) {
        uint64_t next = v9938_next_event(&b);
        b.cycles = next < 300000 ? next : 300000;
        v9938_run(&b);
    }
    REQUIRE(v9938_picture_hash(&a) == v9938_picture_hash(&b) && v9938_vram_hash(&a) == v9938_vram_hash(&b),
            "event by event equals one long advance");

    /* The line callback: once a line boundary. */
    scene(&a);
    lines_seen = 0;
    a.on_line = on_line;
    a.on_line_user = &lines_seen;
    v9938_advance(&a, (uint64_t)V9938_CYCLES_PER_LINE * 100);
    REQUIRE(lines_seen == 100 || lines_seen == 99, "the line callback runs at each line boundary");

    /* Determinism: copy a chip in the middle of a command, feed both the same accesses. */
    scene(&a);
    v9938_advance(&a, 20000);
    REQUIRE(a.cmd.status & 1, "the command is still running when the copy is taken");
    copy = a;
    for (int i = 0; i < 300; ++i) {
        uint8_t value = (uint8_t)(i * 31);
        v9938_write(&a, 0, value);
        v9938_write(&copy, 0, value);
        if (i % 17 == 0) reg(&a, 7, (uint8_t)(i >> 3));
        if (i % 17 == 0) reg(&copy, 7, (uint8_t)(i >> 3));
        v9938_advance(&a, 911);
        v9938_advance(&copy, 911);
        if (i % 5 == 0) {
            REQUIRE(v9938_read(&a, 1) == v9938_read(&copy, 1), "the status of a copy follows the original");
            if (failures) break;
        }
    }
    REQUIRE(memcmp(&a, &copy, offsetof(V9938, on_line)) == 0, "a copy given the same accesses ends in the same state, byte for byte");

    /* Positive control: a different access makes the states differ. */
    scene(&a);
    copy = a;
    v9938_advance(&a, 5000);
    v9938_advance(&copy, 6500);
    v9938_advance(&a, 30000);
    v9938_advance(&copy, 30000);
    REQUIRE(a.cycles != copy.cycles && v9938_picture_hash(&a) != v9938_picture_hash(&copy), "a different clock gives a different picture (the check can fail)");

    printf(failures ? "v9938 interface: %d of %d failed\n" : "v9938 interface: ok (%d checks)\n", failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
