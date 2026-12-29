//-----------------------------------------------------------------------------
// Title            : fabric reference model cross region read/write test
// Project          : mafia_asap
//-----------------------------------------------------------------------------
// File             : non_local_rd_wr.c
// Original Author  : Noam Rahat
// Code Owner       : Noam Rahat
// Created          : 10/2026
//-----------------------------------------------------------------------------
// Description :
// Cross region access on the fabric reference model (github issue #454).
//
// fabric_alive proved each core can reach its OWN memory. This test proves the
// other half of the issue: every core can read and write memory that belongs
// to a different core, and doing so from nine cores at once does not cause
// collisions.
//
// All nine cores run this same binary. Each one works out its own slot from
// its hardware tile id, so nine cores write nine DIFFERENT slots of the same
// remote tile. If the address translation were wrong, two cores would land on
// the same slot and the checker would see a missing id.
//
// Two separate remote tiles are used, 1,1 and 3,3, to prove the model is not
// accidentally hardwired to a single destination.
//
// Memory layout inside a tile's scratch pad (scratch is at offset 0xF000 of
// that tile's DMEM):
//
//   scratch[0..8]   mailbox, one slot per tile, written by REMOTE cores
//   scratch[16..19] private results, written by the owning core only
//
// The two ranges are kept apart on purpose. For tile 1,1 the LOCAL_SCRATCH and
// TILE_1_1_SCRATCH pointers refer to the very same memory, so overlapping them
// would have tile 1,1 overwrite another core's mailbox slot.
//
// Ordering note: there is no barrier here, and in the model none is needed.
// Nothing before the mailbox stores depends on the tile id in a way that changes
// control flow, so all nine cores reach the stores together and every mailbox
// slot is already populated by the time any core issues its loads. The test that
// really exercises a barrier is the distributed sum.
//
// This holds in the model only (S5 in fabric_ref_sw.h). On the real fabric the
// stores arrive at different times and a core could read a slot too early. The
// check at the end then reports SW_ERR_NOT_IN_STEP, so the failure says that the
// assumption broke and not that the memory is wrong.
//-----------------------------------------------------------------------------

#include "fabric_ref_sw.h"

// The two remote mailboxes, one slot per tile in each
#define MAILBOX_A TILE_1_1_SCRATCH
#define MAILBOX_B TILE_3_3_SCRATCH

// The slots of the two tiles that own the mailboxes
#define FIRST_SLOT 0               // tile 1,1
#define LAST_SLOT  (NUM_TILES - 1) // tile 3,3

// What each core writes, so the checker can tell the sources apart
#define MAILBOX_B_TAG 0x100
#define LOCAL_TAG     0x2000

// Private results. The first slot is clear of the mailbox (see the layout above)
#define LOCAL_SLOT     16
#define FROM_A_SLOT    17
#define FROM_B_SLOT    18
#define READ_BACK_SLOT 19

_Static_assert(LOCAL_SLOT >= NUM_TILES, "private results must not overlap the mailbox");
_Static_assert(READ_BACK_SLOT < TEST_SLOTS, "the slots must fit in the scratch pad");

int main() {
    int idx = sw_start();
    int me  = my_tile_id();

    // write to the memory of other tiles, each core into its own slot
    MAILBOX_A[idx] = me;
    MAILBOX_B[idx] = me + MAILBOX_B_TAG;

    // write locally, must stay untouched by all the remote traffic
    LOCAL_SCRATCH[LOCAL_SLOT] = me + LOCAL_TAG;

    // read what other tiles wrote. All nine cores read the same two slots
    LOCAL_SCRATCH[FROM_A_SLOT] = MAILBOX_A[FIRST_SLOT];
    LOCAL_SCRATCH[FROM_B_SLOT] = MAILBOX_B[LAST_SLOT];

    // read my own slot back from the remote tile
    LOCAL_SCRATCH[READ_BACK_SLOT] = MAILBOX_A[idx];

    // both slots were written before I read them
    SW_CHECK(LOCAL_SCRATCH[FROM_A_SLOT] != 0, SW_ERR_NOT_IN_STEP, LOCAL_SCRATCH[FROM_A_SLOT]);
    SW_CHECK(LOCAL_SCRATCH[FROM_B_SLOT] != 0, SW_ERR_NOT_IN_STEP, LOCAL_SCRATCH[FROM_B_SLOT]);

    sw_finish();
    return 0;
}
