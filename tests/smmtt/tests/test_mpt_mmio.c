// Description: MPT permissions over IMSIC interrupt-file MMIO pages
#include "test_main.h"

// NEMU platform IMSIC layout (phase-6 spike): base 0x30000000, one
// machine-level file per hart, hart0 at +0 and hart1 at +0x1000. Loads
// from an IMSIC file page are side-effect free; stores would inject MSIs,
// so this module only loads.
#define IMSIC_HART1_FILE 0x30001000ULL

// Smmpt43 slice of the interrupt-file page under the test tree: l2 index
// (pa >> 25) & 0x1FF, leaf entry (pa >> 16) & 0x1FF, page (pa >> 12) & 0xF.
#define IMSIC_L2_IDX ((IMSIC_HART1_FILE >> 25) & 0x1FF)

static volatile uint64_t mmio_ptr = IMSIC_HART1_FILE;

static void s_mode_load_mmio(void) {
    volatile uint64_t *ptr = (uint64_t *)mmio_ptr;
    uint64_t val = *ptr;
    (void)val;
    asm volatile ("ecall");
}

// The default mpt_setup grants RWX over the whole walkable space, so a
// load from the IMSIC MMIO page succeeds: the MPT walk applies to MMIO
// physical addresses just like to RAM.
static void mmio_01_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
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

static void mmio_02_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
    extern volatile uint64_t mpt_l2[];
    for (int entry = 0; entry < 512; entry++) {
        imsic_leaf[entry] = imsic_leaf_entry(entry);
    }
    mpt_l2[IMSIC_L2_IDX] = MPTE_V | (((uint64_t)imsic_leaf >> 12) << 10);
}

static void mmio_teardown(void) {
    mpt_teardown();
}

BEGIN_TEST_MODULE(mpt_mmio)

ADD_TEST_CASE_HOOKS(s_mode_load_mmio, "mpt_mmio.01 rwx mmio load succeeds", TEST_MODE_S, 0, mmio_01_setup, mmio_teardown)
ADD_TEST_CASE_HOOKS(s_mode_load_mmio, "mpt_mmio.02 xwr-none mmio load faults", TEST_MODE_S, EX_LAF, mmio_02_setup, mmio_teardown)

END_TEST_MODULE(mpt_mmio, "MPT permission enforcement over IMSIC MMIO pages")
