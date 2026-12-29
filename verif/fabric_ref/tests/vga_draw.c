//-----------------------------------------------------------------------------
// Title            : fabric reference model shared VGA test
// Project          : mafia_asap
//-----------------------------------------------------------------------------
// File             : vga_draw.c
// Original Author  : Noam Rahat
// Code Owner       : Noam Rahat
// Created          : 10/2026
//-----------------------------------------------------------------------------
// Description :
// Nine cores drawing into the one shared VGA frame buffer at the same time
// (github issue #454).
//
// The scratch pads used by the earlier tests are per tile: nine separate
// slices of memory that merely happen to be reachable from anywhere. The VGA
// region is the opposite, and is the more interesting case. There is exactly
// one of it in the whole fabric, every core reaches it through the very same
// address, and the address carries no tile id at all. Nine cores writing one
// physical memory concurrently is the case where a bad model would alias or
// drop writes.
//
// Each core draws a filled box into its own cell of a 3x3 grid laid over the
// 640x480 screen, positioned to match where that core sits in the mesh. So
// the picture that comes out is a map of the fabric itself: the box drawn by
// tile 2,3 appears in the middle column, bottom row.
//
// The boxes are deliberately laid out so that no two cores ever touch the
// same BYTE. That matters because a byte holds eight horizontally adjacent
// pixels, so two cores sharing a byte would be a genuine read modify write
// race. Here the cells are split on byte column boundaries, which keeps the
// writes to whole bytes: no read modify write, and the memory model's
// collision assertion stands as proof that the nine cores never overlapped.
//
// Each core fills with a value unique to it, 0x11 * (index + 1), so the
// checker can tell not just that a byte was written but WHICH core wrote it.
// A core spilling outside its own cell would be caught immediately.
//-----------------------------------------------------------------------------

#include "fabric_ref_sw.h"

// ---- screen -------------------------------------------------------------
// 640x480, one bit per pixel, so one byte is 8 pixels side by side.
#define SCREEN_BYTE_COLS 80
#define SCREEN_ROWS      480
#define ROWS_PER_BLOCK   4 // four rows are interleaved in memory
#define BYTES_PER_BLOCK  (ROWS_PER_BLOCK * SCREEN_BYTE_COLS)

// ---- one cell of the screen per tile --------------------------------------
#define CELL_BYTE_COLS (SCREEN_BYTE_COLS / FABRIC_COLS) // 26
#define CELL_ROWS      (SCREEN_ROWS      / FABRIC_ROWS) // 160

// ---- the box inside the cell ----------------------------------------------
// vga_draw_chk.sv holds the same numbers, change them together.
#define BOX_BYTE_COLS        8
#define BOX_ROWS             24
#define BOX_MARGIN_BYTE_COLS 2
#define BOX_MARGIN_ROWS      20

#define PATTERN_STEP 0x11    // tile index i fills its box with 0x11 * (i + 1)
#define DONE_MARK    0x7D02E

// Every core stays inside its own cell, and every cell inside the screen. That is
// what makes the shared screen safe without a lock: no byte has two writers (S2).
_Static_assert(SCREEN_BYTE_COLS * SCREEN_ROWS == FABRIC_VGA_BYTES, "wrong screen size");
_Static_assert(BOX_MARGIN_BYTE_COLS + BOX_BYTE_COLS <= CELL_BYTE_COLS, "box wider than its cell");
_Static_assert(BOX_MARGIN_ROWS + BOX_ROWS <= CELL_ROWS, "box taller than its cell");
_Static_assert(PATTERN_STEP * NUM_TILES <= 0xFF, "the pattern must fit in a byte");

// Offset in the VGA memory of the byte at (row, byte_col)
static inline int vga_offset(int row, int byte_col) {
    return (row / ROWS_PER_BLOCK) * BYTES_PER_BLOCK
         + byte_col * ROWS_PER_BLOCK
         + (row % ROWS_PER_BLOCK);
}

static void draw_box(int first_row, int first_byte_col, unsigned char pattern) {
    for (int r = 0; r < BOX_ROWS; r++) {
        volatile unsigned char *line = &FABRIC_VGA_MEM[vga_offset(first_row + r, first_byte_col)];
        for (int b = 0; b < BOX_BYTE_COLS; b++) {
            line[b * ROWS_PER_BLOCK] = pattern;
        }
    }
}

int main() {
    int idx = sw_start();
    int me  = my_tile_id();

    // my place in the mesh is my place on the screen
    int first_row      = (tile_row(me) - 1) * CELL_ROWS      + BOX_MARGIN_ROWS;
    int first_byte_col = (tile_col(me) - 1) * CELL_BYTE_COLS + BOX_MARGIN_BYTE_COLS;

    draw_box(first_row, first_byte_col, PATTERN_STEP * (idx + 1));

    LOCAL_SCRATCH[0] = DONE_MARK; // every core really ran this

    sw_finish();

    return 0;
}
