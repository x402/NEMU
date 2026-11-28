// Description: MPT permissions over IMSIC interrupt-file MMIO pages
#include "test_main.h"
#include "imsic.h"

// The machine-level interrupt file of hart 1. Loads from an IMSIC file
// page are side-effect free; stores would inject MSIs, so this module
// only loads.
#define IMSIC_HART1_FILE (IMSIC_MMIO_BASE + 0x1000)

// Smmpt43 slice of the interrupt-file page under the test tree: l2 index
// (pa >> 25) & 0x1FF, leaf entry (pa >> 16) & 0x1FF, page (pa >> 12) & 0xF.
#define IMSIC_L2_IDX ((IMSIC_HART1_FILE >> 25) & 0x1FF)

static volatile uint64_t mmio_ptr = IMSIC_HART1_FILE;

static void s_mode_load_mmio(void) {
    volatile uint64_t *ptr = (uint64_t *)mmio_ptr;
    uint64_t val = *ptr;
    (void)val;
}

// The default mpt_setup aliases every l2 slice onto mpt_leaf, so page 1 of
// leaf group 0 covers both the interrupt-file page and the test image's
// own code/data page 0x80001000 — revoking one revokes the other. Give
// the IMSIC slice its own leaf table instead: every page stays RWX except
// page 1 of entry 0 (0x30001000), whose XWR is cleared. The load then
// faults with EX_LAF, which is exactly the revocation convert_aia_imsic
// applies to the host domain, while the image pages keep executing.
__attribute__((aligned(4096))) volatile uint64_t imsic_leaf[512];

static uint64_t imsic_leaf_entry(int entry) {
    uint64_t val = MPTE_V | MPTE_L;
    for (int pi = 0; pi < 16; pi++) {
        uint8_t xwr = (entry == 0 && pi == 1) ? XWR_NONE : XWR_RWX;
        val |= ((uint64_t)xwr << (8 + pi * 3));
    }
    return val;
}

TEST_MODULE(mpt_mmio, "MPT permission enforcement over IMSIC MMIO pages", .teardown = mpt_teardown)

// The default mpt_setup grants RWX over the whole walkable space, so a
// load from the IMSIC MMIO page succeeds: the MPT walk applies to MMIO
// physical addresses just like to RAM.
static void mmio_01_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
}

TEST(mpt_mmio, 01, S, NO_TRAP, "rwx mmio load succeeds", .setup = mmio_01_setup) { s_mode_load_mmio(); }

static void mmio_02_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
    for (int entry = 0; entry < 512; entry++) {
        imsic_leaf[entry] = imsic_leaf_entry(entry);
    }
    mpt_l2[IMSIC_L2_IDX] = MPTE_V | (((uint64_t)imsic_leaf >> 12) << 10);
}

TEST(mpt_mmio, 02, S, EX_LAF, "xwr-none mmio load faults", .setup = mmio_02_setup) { s_mode_load_mmio(); }
