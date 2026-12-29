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
// Every test starts with sw_start(), which checks the assumptions it can check,
// and ends with sw_finish(). A check that fails calls sw_fail(), which leaves an
// error code in the scratch pad and stops that core. The test bench checks the
// status of all nine cores (check_sw_status in fabric_ref_sw_tasks.vh).
//
// When every check passes, the helpers take the same path on every core, so
// they keep the cores in step. non_local_rd_wr relies on that.
//
//-----------------------------------------------------------------------------
// What the software assumes. "Checked" names who catches a violation.
//
// Hardware
//   H1. WHO_AM_I returns {col,row}, both counting from 1.
//       Checked: sw_start().
//   H2. A tile field of 0x00 means "my own tile". This is why one binary runs
//       on every tile.                              Checked: fabric_alive.
//   H3. The core executes in order, and a load from another tile holds the core
//       until the data is back.                     Not checked.
//   H4. Two stores from one core to the SAME tile arrive in program order: they
//       share one route through FIFOs. Stores to two DIFFERENT tiles have no
//       order between them.                         Not checked.
//   H5. An aligned word is written in one piece, never half old and half new.
//       A byte or halfword store to ANOTHER tile is different: the RTL ignores
//       its byte enables and writes the whole word, while the model writes only
//       the bytes asked for. So shared data between tiles is always an int.
//                                                   Not checked.
//   H6. The scratch pads are zero before the program starts. Loading the program
//       gives that, a reset alone does not, and crt0 clears only .bss.
//                                                   Checked: dist_sum, its flags.
//   H7. There is one VGA memory for the whole fabric. True in the model only: in
//       the RTL the VGA address carries no tile id. Not checked.
//
// Synchronization
//   S1. There are no atomic instructions, no locks and no cache. The cores
//       cooperate with plain loads and stores.
//   S2. Every shared word has exactly ONE writer. Two cores writing the same byte
//       is a software bug. The model reports it when both writes fall in the same
//       cycle (and the higher tile index wins). The hardware reports nothing and
//       the result is undefined.                    Checked: model, same cycle only.
//   S3. To hand over data, write the data first and the flag second, both in the
//       SAME tile (see H4). The reader waits for the flag and only then reads.
//   S4. volatile keeps the compiler from dropping or reordering these accesses.
//       It does nothing in the hardware. The order there comes from H3 and H4.
//   S5. The cores run in lockstep in the model only. On the fabric, code without
//       a barrier must not rely on it.              Checked: non_local_rd_wr.
//
// Safety
//   F1. There is no memory protection. A wrong pointer can overwrite any tile.
//       The model asserts on an illegal address, but not on a legal address that
//       belongs to someone else.
//   F2. The stack grows down from 0x1F000, right below the scratch pad, and
//       nothing stops it from running into the data.
//                                                   Checked: room at start only.
//   F3. A wait must be bounded, so that one stuck core gives an error code and
//       not a hang.                                 Checked: dist_sum.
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

// ---- scratch pad --------------------------------------------------------
// 4KB per tile. The last two words belong to the helpers below.
#define SCRATCH_ADDR    0x1F000u
#define SCRATCH_WORDS   1024
#define SW_DETAIL_SLOT  (SCRATCH_WORDS - 2) // the value that broke the check
#define SW_STATUS_SLOT  (SCRATCH_WORDS - 1) // one of the codes below
#define TEST_SLOTS      SW_DETAIL_SLOT      // a test may use slots 0 .. TEST_SLOTS-1

// ---- status codes ---------------------------------------------------------
// SW_PASS must match SW_STATUS_PASS in fabric_ref_sw_tasks.vh.
#define SW_RUNNING             0x00000B07
#define SW_PASS                0x0000900D
#define SW_ERR_TILE_ID         0xBAD00001 // H1, detail: the id
#define SW_ERR_MEM_LAYOUT      0xBAD00002 // F2, detail: the top of the stack
#define SW_ERR_STALE_FLAG      0xBAD00003 // H6, detail: the flag
#define SW_ERR_BARRIER_TIMEOUT 0xBAD00004 // F3, detail: index of the missing tile
#define SW_ERR_NOT_IN_STEP     0xBAD00005 // S5, detail: the value that was read
#define SW_ERR_BAD_TOTAL       0xBAD00006 // detail: the total

#define MIN_STACK_BYTES 1024

// From link.common.ld
extern char _stack_start[];
extern char __bss_end[];

// ---- compile time checks --------------------------------------------------
_Static_assert(sizeof(int) == 4, "a scratch slot is one 32 bit word");
_Static_assert(FABRIC_COLS <= 15 && FABRIC_ROWS <= 15, "col and row are 4 bits each");

// ---- run time checks ------------------------------------------------------
// Record what went wrong and stop this core. The other cores keep running.
static inline void sw_fail(unsigned code, int detail) {
    LOCAL_SCRATCH[SW_DETAIL_SLOT] = detail;
    LOCAL_SCRATCH[SW_STATUS_SLOT] = (int) code; // last, so the detail is valid
    __asm__ volatile ("ebreak");
    for (;;) { }                                // a real core runs past an ebreak
}

#define SW_CHECK(cond, code, detail) \
    do { if (!(cond)) sw_fail((code), (int) (detail)); } while (0)

// Call first. Returns my flat index, 0 .. NUM_TILES-1.
static inline int sw_start(void) {
    unsigned stack_top = (unsigned) _stack_start;
    int      id        = my_tile_id();

    LOCAL_SCRATCH[SW_STATUS_SLOT] = SW_RUNNING; // clears a result of an earlier run

    SW_CHECK(tile_col(id) >= 1 && tile_col(id) <= FABRIC_COLS &&
             tile_row(id) >= 1 && tile_row(id) <= FABRIC_ROWS && (id >> 8) == 0,
             SW_ERR_TILE_ID, id);
    SW_CHECK(stack_top <= SCRATCH_ADDR &&
             (unsigned) __bss_end + MIN_STACK_BYTES <= stack_top,
             SW_ERR_MEM_LAYOUT, stack_top);

    return tile_index(id);
}

// Call last. Only a core that got here reports a pass.
static inline void sw_finish(void) { LOCAL_SCRATCH[SW_STATUS_SLOT] = SW_PASS; }

#endif // FABRIC_REF_SW_H
