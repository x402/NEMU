// Description: MPT cache coherence across SDID switches & MFENCE.PA
#include "test_main.h"

#define TEST_DATA_ADDR 0x80100000ULL

/*
 * Independent second MPT tree (its own root / L2 / leaf pages), so that a
 * different SDID can be programmed with a *different* permission at the
 * same GPA. The mmpt CSR write itself flushes the NEMU MPT cache (priv.c),
 * so these cases lock the *observable* isolation semantics (an access after
 * an SDID switch must use the new SDID's table, never a stale entry from
 * the previous SDID) rather than the tag-matching microarchitecture.
 */
__attribute__((aligned(4096))) volatile uint64_t mpt2_root[512];
__attribute__((aligned(4096))) volatile uint64_t mpt2_l2[512];
__attribute__((aligned(4096))) volatile uint64_t mpt2_leaf[512];

/* S-mode helpers ---------------------------------------------------------- */
static void s_mode_load_data(void) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    uint64_t val = *ptr;
    (void)val;
}

static void s_mode_store_data(void) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    *ptr = 0xCAFEBABE;
}

static void mpt2_build(uint8_t test_xwr) {
    for (int i = 0; i < 512; i++) {
        mpt2_root[i] = 0;
        mpt2_l2[i] = 0;
        mpt2_leaf[i] = 0;
    }
    mpt2_root[0] = MPTE_V | (((uint64_t)mpt2_l2 >> 12) << 10);
    for (int i = 0; i < 512; i++) {
        mpt2_l2[i] = MPTE_V | (((uint64_t)mpt2_leaf >> 12) << 10);
    }
    for (int i = 0; i < 512; i++) {
        mpt2_leaf[i] = mpte_leaf(XWR_RWX);
    }
    /* Same GPA offset as the SDID=1 tree's test leaf (mpt_leaf[16]) but a
     * different permission, so a stale cross-SDID hit would be observable. */
    mpt2_leaf[16] = mpte_leaf(test_xwr);
}

static void write_mmpt(uint8_t sdid, volatile uint64_t *root) {
    uint64_t mmpt_val = ((uint64_t)1 << 60) | ((uint64_t)sdid << 52)
                      | (((uint64_t)root >> 12) & 0xFFFFFFFFFFFULL);
    write_csr(CSR_MMPT, mmpt_val);
}

TEST_MODULE(mpt_cache_coherence, "MPT cache coherence across SDID switches & MFENCE.PA", .teardown = mpt_teardown)

/*
 * SDID=1 tree with XWR_R at the test GPA; SDID=2 tree with XWR_NONE there.
 * Leaves mmpt pointing at SDID=1 after one cached S-mode load.
 */
static void coherence_cross_sdid_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
    mpt2_build(XWR_NONE);
    /* Fill the cache with an SDID=1-tagged entry for the test GPA. */
    run_in_s_mode(s_mode_load_data);
}

/*
 * C1: cross-SDID isolation. The cache holds an SDID=1 entry for the test
 * GPA; after switching mmpt to an independent SDID=2 root whose leaf at the
 * same GPA is invalid, an S-mode load must fault — the access must use the
 * SDID=2 table's permissions, never the cached SDID=1 entry.
 */
TEST(mpt_cache_coherence, 01, M, EX_LAF, "cross-sdid isolation",
     .setup = coherence_cross_sdid_setup) {
    write_mmpt(2, mpt2_root);
    run_in_s_mode(s_mode_load_data);
}

/*
 * SDID=1 tree with XWR_R at the test GPA (store would fault); SDID=2 tree
 * with XWR_RW there. Leaves mmpt pointing at SDID=2.
 */
static void coherence_sdid2_store_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
    mpt2_build(XWR_RW);
    write_mmpt(2, mpt2_root);
}

/*
 * C2a: the SDID=2 table grants write at the test GPA where the SDID=1
 * table only grants read — the store succeeds only if the active table is
 * the SDID=2 one.
 */
TEST(mpt_cache_coherence, 02, M, NO_TRAP, "sdid=2 perms active",
     .setup = coherence_sdid2_store_setup) {
    run_in_s_mode(s_mode_store_data);
}

/*
 * SDID=1 tree with XWR_R at the test GPA; SDID=2 tree with XWR_RW there.
 * Exercises the SDID=2 -> SDID=1 switch (mmpt write) before the store.
 */
static void coherence_switch_back_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
    mpt2_build(XWR_RW);
    write_mmpt(2, mpt2_root);
    write_mmpt(1, mpt_root);
}

/*
 * C2b: switching back to the SDID=1 root restores the SDID=1 permissions —
 * the same store now faults against the SDID=1 leaf (XWR_R).
 */
TEST(mpt_cache_coherence, 03, M, EX_SAF, "switch back restores",
     .setup = coherence_switch_back_setup) {
    run_in_s_mode(s_mode_store_data);
}

/*
 * SDID=1 tree only (XWR_R at the test GPA); no SDID switch involved.
 */
static void coherence_leaf_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
}

/*
 * C3: MFENCE.PA invalidation after a direct leaf modification.
 * Direct M-mode stores to MPT leaf entries do NOT automatically invalidate
 * cached translations (NEMU implementation detail, see test_mpt_cache.02/05):
 * the second S-mode load below still hits the stale cached entry. Only the
 * explicit MFENCE.PA forces the following access to re-walk and observe the
 * revoked leaf. If the implementation ever gains precise invalidation on
 * leaf writes, the stale-hit half of this case must be revisited.
 */
TEST(mpt_cache_coherence, 04, M, EX_LAF, "mfence.pa after leaf write",
     .setup = coherence_leaf_setup) {
    run_in_s_mode(s_mode_load_data);
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    run_in_s_mode(s_mode_load_data);            /* stale cache hit (no fence) */
    asm volatile (".word 0x1C000073");          /* MFENCE.PA rs1=x0, rs2=x0 */
    run_in_s_mode(s_mode_load_data);            /* re-walk -> access fault */
}
