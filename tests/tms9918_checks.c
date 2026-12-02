/* TMS9918A fixtures: the picture and the status flags, programmed through the CPU ports on a fresh chip and compared with values worked
 * out by hand from the TMS9918A data manual (the expected number is written next to each check). One line per check; exits 1 if
 * any fails. MIT, Retro-Recomp. */
#include "retro_vdp/tms9918.h"

#include <stdio.h>
#include <string.h>

static Tms9918 vdp;
static unsigned line;
static int failures;

static void check(const char *name, long got, long want)
{
    printf("%s %s: %ld (expected %ld)\n", got == want ? "ok  " : "FAIL", name, got, want);
    failures += got != want;
}

static void reg(int r, uint8_t v) { tms9918_write_control(&vdp, v); tms9918_write_control(&vdp, (uint8_t)(0x80 | r)); }

static void poke(uint16_t address, const uint8_t *bytes, int n)
{
    tms9918_write_control(&vdp, (uint8_t)(address & 0xFF));
    tms9918_write_control(&vdp, (uint8_t)(0x40 | (address >> 8)));
    for (int i = 0; i < n; ++i) tms9918_write_data(&vdp, bytes[i]);
}

static void poke1(uint16_t address, uint8_t value) { poke(address, &value, 1); }

/* One whole frame of the NTSC chip: 262 line ends (the host's clock does this every 228 cycles). */
static void frame(void)
{
    for (int i = 0; i < 262; ++i) tms9918_line_end(&vdp, &line, 262);
}

static uint8_t px(int x, int y) { return vdp.frame[y][x]; }

/* Graphic 1, names 1800h, colours 2000h, patterns 0000h, sprite attributes 1B00h, sprite patterns 3800h, backdrop 4,
 * all names 0 (pattern 0 empty, colour byte 00h: the backdrop), the sprite list ended at entry 0. */
static void fresh(uint8_t r1)
{
    memset(&vdp, 0, sizeof vdp);
    line = 0;
    reg(0, 0x00); reg(1, r1); reg(2, 0x06); reg(3, 0x80); reg(4, 0x00); reg(5, 0x36); reg(6, 0x07); reg(7, 0x04);
    poke1(0x1B00, 208);
}

static void sprite(int n, uint8_t y, uint8_t x, uint8_t pattern, uint8_t colour)
{
    uint8_t a[4] = { y, x, pattern, colour };
    poke((uint16_t)(0x1B00 + n * 4), a, 4);
}

static void video_checks(void)
{
    /* Graphic 1: name 1 at (0,0), its pattern row 0 = 80h, colours F0h for names 0-7. */
    fresh(0x40);
    poke1(0x1800, 1); poke1(0x0008, 0x80); poke1(0x2000, 0xF0);
    frame();
    check("graphic 1: foreground pixel (0,0)", px(0, 0), 15);
    check("graphic 1: background colour 0 shows the backdrop (1,0)", px(1, 0), 4);
    check("graphic 1: pattern row 1 empty (0,1)", px(0, 1), 4);
    check("graphic 1: border colour of line 0", vdp.border[0], 4);
    poke1(0x1800 + 32 + 1, 9); poke1(9 * 8, 0x80); poke1(0x2001, 0x70);   /* name 9: second colour byte, second row */
    frame();
    check("graphic 1: name 9 at column 1, row 1 takes colour byte 1 (8,8)", px(8, 8), 7);

    /* Graphic 2 with the table masks: R#3 = 9Fh and R#4 = 00h make the lower thirds reuse the first third's tables. */
    fresh(0x40);
    reg(0, 0x02); reg(3, 0x9F); reg(4, 0x00);
    poke1(0x1800 + 16 * 32, 5); poke1(5 * 8, 0xFF); poke1(0x2000 + 5 * 8, 0x20);
    frame();
    check("graphic 2 masked: third 2 draws from third 0's pattern and colour (0,128)", px(0, 128), 2);
    reg(3, 0xFF); reg(4, 0x03);
    poke1(0x1028, 0x80); poke1(0x3028, 0x30);   /* third 2, name 5: its own pattern 1028h and colour 3028h */
    frame();
    check("graphic 2 unmasked: third 2 reads its own pattern and colour (0,128)", px(0, 128), 3);
    /* TMS99xx: R#3's low five bits also mask pattern address bits 6-10. R#3 = 80h, R#4 = 03h, name 45h in third 2:
     * pattern 1228h masked to 1028h, colour 2000h | (1228h & 3Fh) = 2028h. */
    reg(3, 0x80);
    poke1(0x1800 + 16 * 32, 0x45); poke1(0x1028, 0xFF); poke1(0x1228, 0x00); poke1(0x2028, 0x50);
    frame();
    check("graphic 2: R#3's low bits mask the pattern address too (0,128)", px(0, 128), 5);

    /* Text 1: names 0000h, patterns 0800h, colours from R#7 = F4h; 40 columns of 6 pixels from x = 8. */
    fresh(0x50);
    reg(2, 0x00); reg(4, 0x01); reg(7, 0xF4);
    poke1(0x0000, 2); poke1(0x0027, 2); poke1(0x0800 + 2 * 8, 0x84);
    frame();
    check("text 1: left border (5,0)", px(5, 0), 4);
    check("text 1: first pixel of column 0 at x = 6 (6,0)", px(6, 0), 15);
    check("text 1: bit 2 of the pattern is the sixth pixel (11,0)", px(11, 0), 15);
    check("text 1: the next column starts at x = 12 (12,0)", px(12, 0), 4);
    check("text 1: column 39 starts at x = 240 (240,0)", px(240, 0), 15);
    check("text 1: column 39's sixth pixel (245,0)", px(245, 0), 15);
    reg(7, 0xF6);
    frame();
    check("text 1: right border from x = 246, backdrop 6 (246,0)", px(246, 0), 6);

    /* Multicolor: name 3 at (0,0); pattern byte 3*8 + 0 = 9Ah gives colours 9 and 10 for lines 0-3. */
    fresh(0x48);
    poke1(0x1800, 3); poke1(0x1800 + 32, 3); poke1(24, 0x9A); poke1(26, 0xC0);
    frame();
    check("multicolor: left block (0,0)", px(0, 0), 9);
    check("multicolor: right block (4,0)", px(4, 0), 10);
    check("multicolor: next block row reads byte 25, empty (0,4)", px(0, 4), 4);
    check("multicolor: name row 1 reads byte 3 x 8 + 2 (0,8)", px(0, 8), 12);

    /* Sprites, 8 x 8: pattern 0 row 0 = 80h (one pixel), pattern 1 row 0 = FFh. Y = 9 shows from line 10. */
    fresh(0x40);
    poke1(0x3800, 0x80); poke1(0x3808, 0xFF);
    sprite(0, 9, 20, 0, 6); poke1(0x1B04, 208);
    frame();
    check("sprite: drawn one line below its Y (20,10)", px(20, 10), 6);
    check("sprite: nothing on line Y (20,9)", px(20, 9), 4);
    check("sprite: one pixel wide (21,10)", px(21, 10), 4);
    sprite(0, 9, 40, 0, 0x86);
    frame();
    check("sprite: early clock moves it 32 pixels left (8,10)", px(8, 10), 6);
    sprite(0, 255, 20, 0, 6);
    frame();
    check("sprite: Y = 255 shows on line 0 (20,0)", px(20, 0), 6);

    fresh(0x41);                               /* magnified */
    poke1(0x3800, 0x80);
    sprite(0, 9, 20, 0, 6); poke1(0x1B04, 208);
    frame();
    check("magnified: pixel doubled across (21,10)", px(21, 10), 6);
    check("magnified: pixel doubled down (20,11)", px(20, 11), 6);
    check("magnified: pattern row 1 starts at line 12 (20,12)", px(20, 12), 4);

    fresh(0x42);                               /* 16 x 16: pattern 5 masked to 4, right half row 0 = 01h */
    poke1(0x3800 + 4 * 8 + 16, 0x01);
    sprite(0, 9, 20, 5, 6); poke1(0x1B04, 208);
    frame();
    check("16 x 16: right half's last pixel (35,10)", px(35, 10), 6);

    /* Five sprites on one line: four drawn, the fifth-sprite flag with number 4. */
    fresh(0x40);
    poke1(0x3800, 0x80);
    for (int i = 0; i < 5; ++i) sprite(i, 9, (uint8_t)(i * 10), 0, 6);
    poke1(0x1B00 + 5 * 4, 208);
    frame();
    check("four per line: the fourth is drawn (30,10)", px(30, 10), 6);
    check("four per line: the fifth is not (40,10)", px(40, 10), 4);
    check("fifth-sprite flag and number, frame flag set (status)", tms9918_read_status(&vdp), 0xC4);
    check("status read clears F, 5S and C, keeps the number", tms9918_read_status(&vdp), 0x04);

    fresh(0x40);                               /* three sprites, list ended at 3: the number of the last processed */
    poke1(0x3800, 0x80);
    for (int i = 0; i < 3; ++i) sprite(i, 9, (uint8_t)(i * 10), 0, 6);
    poke1(0x1B0C, 208);
    frame();
    check("no fifth sprite: low bits hold the entry that ended the list (status)", tms9918_read_status(&vdp), 0x83);

    /* Collision: colour 0 sprites collide; a colour 0 sprite in front leaves the one behind visible. */
    fresh(0x40);
    poke1(0x3800, 0x80); poke1(0x3808, 0xFF);
    sprite(0, 9, 50, 0, 0); sprite(1, 9, 50, 0, 7); poke1(0x1B08, 208);
    frame();
    check("collision: colour 0 in front, the sprite behind shows (50,10)", px(50, 10), 7);
    check("collision: flag set by a colour 0 sprite (status & 20h)", tms9918_read_status(&vdp) & 0x20, 0x20);
    sprite(0, 9, 0, 1, 0x86); sprite(1, 9, 4, 1, 0x87);   /* both at x = -32 and -28: they meet only off screen */
    frame();
    check("collision: none outside the 256 visible columns (status & 20h)", tms9918_read_status(&vdp) & 0x20, 0);
    sprite(0, 100, 50, 0, 6); sprite(1, 9, 60, 0, 7);
    frame();
    check("Y = 208 control: sprite 1 drawn while sprite 0 is elsewhere (60,10)", px(60, 10), 7);
    sprite(0, 208, 50, 0, 6);                  /* Y = 208 ends the list: sprite 1 is not drawn either */
    frame();
    check("Y = 208 ends the list (60,10)", px(60, 10), 4);

    fresh(0x41);                               /* magnified pixels collide: x = 20-21 and 21-22 meet at 21 */
    poke1(0x3800, 0x80);
    sprite(0, 9, 20, 0, 6); sprite(1, 9, 21, 0, 7); poke1(0x1B08, 208);
    frame();
    check("magnified collision (status & 20h)", tms9918_read_status(&vdp) & 0x20, 0x20);

    fresh(0x40);                               /* the fifth-sprite flag is refused while the frame flag is set */
    poke1(0x3800, 0x80);
    frame();                                   /* frame flag set at line 192, not read */
    for (int i = 0; i < 5; ++i) sprite(i, 9, (uint8_t)(i * 10), 0, 6);
    poke1(0x1B00 + 5 * 4, 208);
    frame();
    check("fifth sprite while F is set: no 5S, low bits = the entry that ended the list (status)", tms9918_read_status(&vdp), 0x85);

    fresh(0x40);                               /* sprites on line 192 are evaluated for the flags, not drawn */
    poke1(0x3800, 0x80);
    for (int i = 0; i < 5; ++i) sprite(i, 191, (uint8_t)(i * 10), 0, 6);
    poke1(0x1B00 + 5 * 4, 208);
    frame();
    check("five sprites on line 192 raise 5S before F (status)", tms9918_read_status(&vdp), 0xC4);

    fresh(0x00);                               /* display off: border colour, no sprite processing */
    poke1(0x3800, 0x80); poke1(0x1800, 1); poke1(0x0008, 0xFF); poke1(0x2000, 0xF0);
    sprite(0, 9, 50, 0, 6); sprite(1, 9, 50, 0, 7); poke1(0x1B08, 208);
    frame();
    check("display off: background not drawn (0,0)", px(0, 0), 4);
    check("display off: no collision (status & 20h)", tms9918_read_status(&vdp) & 0x20, 0);
}


int main(void)
{
    video_checks();
    printf("%s: %d failure(s)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
