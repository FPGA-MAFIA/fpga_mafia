//-----------------------------------------------------------------------------
// Title            : fabric reference model VGA banner test
// Project          : mafia_asap
//-----------------------------------------------------------------------------
// File             : vga_banner.c
// Original Author  : Noam Rahat
// Code Owner       : Noam Rahat
// Created          : 10/2026
//-----------------------------------------------------------------------------
// Description :
// Prints a readable banner on the shared VGA frame buffer, using the same
// letter glyphs the rest of the project uses (draw_char / rvc_printf in
// graphic_vga.h). The snapshot lands in ref_screen.log.
//
// The glyphs are 8x8 pixels, one character per text column. "Final Project
// Done" is 18 characters, so it occupies columns 31..48 of text row 2, which
// puts it near the middle of the 80 column screen and one text row down from
// the top.
//
// Only tile 1,1 draws. The font writes a whole character cell with one store,
// so if all nine cores printed the same string they would write the same
// bytes in the same cycle and the memory model would flag a collision. The
// other eight cores record that they stayed off the screen and finish.
//-----------------------------------------------------------------------------

#include "big_core_defines.h"
#include "graphic_vga.h"
#include "fabric_ref_sw.h"

// vga_banner_chk.sv holds the same text and position, change them together.
#define BANNER_TEXT  "Final Project Done"
#define BANNER_CHARS ((int) sizeof(BANNER_TEXT) - 1)
#define BANNER_ROW   2
#define BANNER_COL   ((COLUMN - BANNER_CHARS) / 2) // centered, COLUMN is 80

#define WRITER_IDX 0 // tile 1,1, the only core that prints

#define PRINTED  0x00F1A1
#define STOOD_BY 0x00D1D0

_Static_assert(BANNER_CHARS <= COLUMN, "the banner must fit in one line");
_Static_assert(WRITER_IDX < NUM_TILES, "the writer must be a real tile");

int main() {
    // one writer for the whole screen, so no lock is needed (S2)
    if (sw_start() == WRITER_IDX) {
        set_cursor(BANNER_ROW, BANNER_COL);
        rvc_printf(BANNER_TEXT);
        LOCAL_SCRATCH[0] = PRINTED;
    }
    else {
        LOCAL_SCRATCH[0] = STOOD_BY;
    }

    sw_finish();
    return 0;
}
