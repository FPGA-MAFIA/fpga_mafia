//-----------------------------------------------------------------------------
// Title            : fabric reference model alive test
// Project          : mafia_asap
//-----------------------------------------------------------------------------
// File             : fabric_alive.c
// Original Author  : Noam Rahat
// Code Owner       : Noam Rahat
// Created          : 8/2026
//-----------------------------------------------------------------------------
// Description :
// The first piece of real software to run on the fabric reference model
// (github issue #454).
//
// All nine cores execute this exact same binary at the same time. Nothing in
// it is tile specific, and yet every core must end up with a different answer,
// because:
//   - WHO_AM_I is answered by the core itself with its own hardware tile id
//   - LOCAL_SCRATCH has a tile field of 0x00, which the address translation
//     resolves to the memory of whichever core is asking
//
// So if this test passes, one binary really is running on nine cores without
// them treading on each other.
//
// Everything that crosses the core boundary is volatile, otherwise the
// compiler is free to keep it in a register and the memory would never be
// touched at all.
//-----------------------------------------------------------------------------

#include "fabric_ref_sw.h"

// Where the results go in each core's own scratch pad
#define ID_SLOT       0
#define ID_PLUS1_SLOT 1
#define DONE_SLOT     2

#define DONE_MARK 0x0A11CE00 // same on every tile, so a tile that never ran is obvious

_Static_assert(DONE_SLOT < TEST_SLOTS, "the slots must fit in the scratch pad");

int main() {
    sw_start();

    LOCAL_SCRATCH[ID_SLOT]       = my_tile_id();               // I know who I am
    LOCAL_SCRATCH[ID_PLUS1_SLOT] = LOCAL_SCRATCH[ID_SLOT] + 1; // I can read back my own memory
    LOCAL_SCRATCH[DONE_SLOT]     = DONE_MARK;

    sw_finish();

    return 0;
}
