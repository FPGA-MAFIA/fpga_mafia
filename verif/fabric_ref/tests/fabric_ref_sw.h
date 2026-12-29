//-----------------------------------------------------------------------------
// Title            : fabric reference model software helpers
// Project          : mafia_asap
//-----------------------------------------------------------------------------
// File             : fabric_ref_sw.h
// Original Author  : Noam Rahat
// Code Owner       : Noam Rahat
// Created          : 12/2026
//-----------------------------------------------------------------------------
// Description :
// The parameters and small helpers shared by the fabric reference model tests.
//
// All nine cores run the same binary. A test asks "which tile am I?" once, and
// everything that differs between the cores follows from the answer:
//
//   int me  = my_tile_id();      // 0x11 .. 0x33, answered by the hardware
//   int idx = tile_index(me);    // 0 .. 8, my share of the work
//
// The helpers have no branches or loops, so calling them keeps the cores in
// step. non_local_rd_wr relies on that.
//-----------------------------------------------------------------------------
#ifndef FABRIC_REF_SW_H
#define FABRIC_REF_SW_H

#include "fabric_defines.h"

// ---- fabric size ------------------------------------------------------
// Must match N_COL and N_ROW in fabric_ref_pkg.sv.
#define FABRIC_COLS 3
#define FABRIC_ROWS 3
#define NUM_TILES   (FABRIC_COLS * FABRIC_ROWS)

// ---- tile id <-> position ---------------------------------------------
// A tile id is {col,row}, one nibble each, and both count from 1.
static inline int my_tile_id(void) { return WHO_AM_I[0]; }
static inline int tile_col(int id) { return (id >> 4) & 0xF; }
static inline int tile_row(int id) { return id & 0xF; }

// Flat index 0 .. NUM_TILES-1, same order as tile_idx_from_id() in the model.
static inline int tile_index(int id) {
    return (tile_col(id) - 1) * FABRIC_ROWS + (tile_row(id) - 1);
}

#endif // FABRIC_REF_SW_H
