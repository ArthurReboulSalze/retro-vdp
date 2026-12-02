/* The pieces of the V9938 that its source files share (not part of the interface). MIT, Retro-Recomp. */
#ifndef RETRO_VDP_V9938_INTERNAL_H
#define RETRO_VDP_V9938_INTERNAL_H

#include "retro_vdp/v9938.h"

/* The command engine (v9938_cmd.c): it moves only inside v9938_cmd_sync(v, cycle), which runs every unit whose tick is at or
 * before `cycle`; every event that can see the engine or change what it sees syncs first. */
void v9938_cmd_write(V9938 *v, int index, uint8_t value);   /* R#32-R#46 as index 0-14 */
uint8_t v9938_cmd_status(V9938 *v);                         /* S#2's TR, BD and CE */
uint8_t v9938_cmd_read_colour(V9938 *v);                    /* S#7 */
uint16_t v9938_cmd_border_x(V9938 *v, int clear);           /* S#8 and S#9 (clear: the S#9 read, which clears BD) */
void v9938_cmd_sync(V9938 *v, uint64_t cycle);
void v9938_cmd_reset(V9938 *v);
void v9938_cmd_line(V9938 *v);                              /* a line boundary: the engine's screen is latched */

#endif
