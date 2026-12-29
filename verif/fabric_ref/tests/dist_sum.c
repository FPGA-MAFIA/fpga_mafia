//-----------------------------------------------------------------------------
// Title            : fabric reference model distributed sum test
// Project          : mafia_asap
//-----------------------------------------------------------------------------
// File             : dist_sum.c
// Original Author  : Noam Rahat
// Code Owner       : Noam Rahat
// Created          : 10/2026
//-----------------------------------------------------------------------------
// Description :
// Distributed calculation with a real barrier, on the fabric reference model
// (github issue #454).
//
// The earlier tests only ever had the cores run in step, because nothing in
// them branched on the tile id. This one deliberately breaks that: tile 1,1
// takes a different path from the other eight and has to WAIT for them. It is
// the first test where the cores genuinely cooperate rather than just coexist.
//
// The job: sum the integers 1..90, split nine ways.
//   tile with flat index i sums the ten integers (10*i + 1) .. (10*i + 10)
//   so its partial is 100*i + 55
//   and the nine partials add up to 4095 (0xFFF)
//
// The protocol:
//   1. every core computes its own partial and keeps a local copy
//   2. every core burns a delay proportional to its tile index, so the nine
//      cores arrive at the mailbox at nine different times
//   3. every core publishes the partial into tile 1,1's mailbox, then raises
//      its done flag. The flag is written AFTER the data, so a flag that is
//      set always means the partial next to it is already valid.
//   4. tile 1,1 spins on the nine flags, then adds the nine partials and
//      writes the total. The other eight cores just finish.
//
// Step 2 is what makes this a real test. Without it the nine cores stay in
// lockstep, every partial is already in place by the time the aggregator
// looks, and the test passes whether the barrier is there or not. With it,
// deleting the barrier makes the test fail, which is what we want.
//
// Scratch pad layout, all offsets relative to a tile's scratch at 0xF000:
//   scratch[0..8]   partial results, one slot per tile
//   scratch[16..24] done flags, one slot per tile
//   scratch[32]     the final total, written only by tile 1,1
//   scratch[40]     each core's private copy of its own partial
//   scratch[48]     role marker, proving the cores really did diverge
//
// Everything crossing a core boundary goes through the volatile pointers in
// fabric_defines.h, so the spin loop really re-reads memory each time instead
// of being hoisted into a register, which would hang forever.
//-----------------------------------------------------------------------------

#include "fabric_ref_sw.h"

// ---- parameters -------------------------------------------------------
// dist_sum_chk.sv holds the matching expected values, change them together.
#define NUMS_PER_TILE  10 // each tile sums this many integers
#define DELAY_PER_TILE 64 // delay loop iterations, multiplied by the tile index

// How many times the aggregator polls, over the whole barrier, before it gives up.
// Far more than the slowest core needs, and it still ends before the 500us timeout
// of the test bench, so a missing core gives an error code and not a TIMEOUT.
#define BARRIER_MAX_POLLS 2000

// 1 + 2 + ... + N
#define LAST_NUM       (NUM_TILES * NUMS_PER_TILE)
#define EXPECTED_TOTAL (LAST_NUM * (LAST_NUM + 1) / 2)

// ---- scratch pad layout -------------------------------------------------
#define SHARED_SCRATCH TILE_1_1_SCRATCH // where the cores meet
#define AGGREGATOR_IDX 0                // tile 1,1, the owner of SHARED_SCRATCH

#define PARTIAL_BASE 0  // shared,  one slot per tile
#define FLAG_BASE    16 // shared,  one slot per tile
#define TOTAL_SLOT   32 // shared,  written only by the aggregator
#define MY_SUM_SLOT  40 // private, a copy of my own partial
#define ROLE_SLOT    48 // private, which path this core took

#define ROLE_AGGREGATOR 0x0A66
#define ROLE_WORKER     0x0B0B

// Tile 1,1 sees SHARED_SCRATCH and LOCAL_SCRATCH as the same memory, so none of
// these areas may overlap.
_Static_assert(PARTIAL_BASE + NUM_TILES <= FLAG_BASE,  "partials overlap the flags");
_Static_assert(FLAG_BASE    + NUM_TILES <= TOTAL_SLOT, "flags overlap the total");
_Static_assert(TOTAL_SLOT < MY_SUM_SLOT && MY_SUM_SLOT < ROLE_SLOT, "result slots overlap");
_Static_assert(ROLE_SLOT < TEST_SLOTS, "the slots must fit in the scratch pad");

// Sum my share of the integers: idx*N + 1 .. idx*N + N
static int sum_my_share(int idx) {
    int base = idx * NUMS_PER_TILE;
    int sum  = 0;
    for (int k = 1; k <= NUMS_PER_TILE; k++) {
        sum += base + k;
    }
    return sum;
}

// Make the cores arrive at different times, tile 1,1 first
static void delay_by_index(int idx) {
    volatile int spin = 0;
    for (int d = 0; d < idx * DELAY_PER_TILE; d++) {
        spin = spin + 1;
    }
}

// A flag left over from an earlier run would open the barrier too early (H6).
// Only I write my flag, so nobody can raise it while I look.
static void check_my_flag_is_clear(int idx) {
    int flag = SHARED_SCRATCH[FLAG_BASE + idx];
    SW_CHECK(flag == 0, SW_ERR_STALE_FLAG, flag);
}

// The data goes first and the flag second. A raised flag means valid data.
// Both are in the same tile, otherwise the fabric could deliver the flag first (H4).
static void publish(int idx, int partial) {
    SHARED_SCRATCH[PARTIAL_BASE + idx] = partial;
    SHARED_SCRATCH[FLAG_BASE    + idx] = 1;
}

// The barrier. Bounded, so a core that never arrives cannot hang us (F3).
static void wait_for_all_tiles(void) {
    int polls = 0;
    for (int t = 0; t < NUM_TILES; t++) {
        while (SHARED_SCRATCH[FLAG_BASE + t] == 0) {
            polls++;
            SW_CHECK(polls < BARRIER_MAX_POLLS, SW_ERR_BARRIER_TIMEOUT, t);
        }
    }
}

static int add_partials(void) {
    int total = 0;
    for (int t = 0; t < NUM_TILES; t++) {
        total += SHARED_SCRATCH[PARTIAL_BASE + t];
    }
    return total;
}

int main() {
    int idx     = sw_start();
    int partial = sum_my_share(idx);
    check_my_flag_is_clear(idx);
    LOCAL_SCRATCH[MY_SUM_SLOT] = partial;

    delay_by_index(idx);
    publish(idx, partial);

    if (idx == AGGREGATOR_IDX) {
        LOCAL_SCRATCH[ROLE_SLOT] = ROLE_AGGREGATOR;
        wait_for_all_tiles();
        int total = add_partials();
        SHARED_SCRATCH[TOTAL_SLOT] = total;
        SW_CHECK(total == EXPECTED_TOTAL, SW_ERR_BAD_TOTAL, total);
    }
    else {
        LOCAL_SCRATCH[ROLE_SLOT] = ROLE_WORKER;
    }

    sw_finish();
    return 0;
}
