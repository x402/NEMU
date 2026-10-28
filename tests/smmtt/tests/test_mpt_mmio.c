// Description: MPT permissions over IMSIC interrupt-file MMIO pages
#include "test_main.h"

// NEMU platform IMSIC layout (phase-6 spike): base 0x30000000, one
// machine-level file per hart, hart0 at +0 and hart1 at +0x1000. Loads
// from an IMSIC file page are side-effect free; stores would inject MSIs,
// so this module only loads.
#define IMSIC_HART1_FILE 0x30001000ULL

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

// Revoke only the IMSIC page: pn[0] of 0x30001000 under Smmpt43 is
// (0x30001000 >> 16) & 0x1FF = 0, so it lives in leaf group mpt_leaf[0],
// page index (0x30001000 >> 12) & 0xF = 1. That same group also covers
// the test image's first page (0x80000000, group page 0), so the patch
// keeps page 0 executable and clears only page 1's XWR — the load then
// faults with EX_LAF, which is exactly the revocation convert_aia_imsic
// applies to the host domain.
static void mmio_02_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
    extern volatile uint64_t mpt_leaf[];
    mpt_leaf[0] = MPTE_V | MPTE_L | (XWR_RWX << 8) | (XWR_NONE << 11);
}

static void mmio_teardown(void) {
    mpt_teardown();
}

BEGIN_TEST_MODULE(mpt_mmio)

ADD_TEST_CASE_HOOKS(s_mode_load_mmio, "mpt_mmio.01 rwx mmio load succeeds", TEST_MODE_S, 0, mmio_01_setup, mmio_teardown)
ADD_TEST_CASE_HOOKS(s_mode_load_mmio, "mpt_mmio.02 xwr-none mmio load faults", TEST_MODE_S, EX_LAF, mmio_02_setup, mmio_teardown)

END_TEST_MODULE(mpt_mmio, "MPT permission enforcement over IMSIC MMIO pages")
