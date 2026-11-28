// Description: MPT Caching & flushes
#include "test_main.h"

#define TEST_DATA_ADDR 0x80100000ULL

/* ------------------------------------------------------------------ */
/*  S-mode trap helpers                                                */
/* ------------------------------------------------------------------ */
static void s_mode_load_data(void) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    uint64_t val = *ptr;
    (void)val;
}

static void s_mode_store_data(void) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    *ptr = 0xCAFEBABE;
}

/* Every case starts with the test data page read-only; the module teardown
 * returns to bare mode. */
static void read_only_test_page_setup(void) { mpt_setup(XWR_RWX, XWR_R, XWR_R); }

TEST_MODULE(mpt_cache, "MPT Caching & flushes",
            .setup = read_only_test_page_setup, .teardown = mpt_teardown)

/* Load the same address twice in S-mode — second access is a cache hit */
/* (no table walk needed). */
TEST(mpt_cache, 01, M, NO_TRAP, "cache hit repeated access") {
    run_in_s_mode(s_mode_load_data);
    run_in_s_mode(s_mode_load_data);
}

/* Load (caches XWR_R), revoke permissions, MFENCE.PA, then store. */
/* MFENCE.PA flushes the cache, so the store re-walks and faults. */
TEST(mpt_cache, 02, M, EX_SAF, "mfence.pa flushes cache") {
    run_in_s_mode(s_mode_load_data);
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    asm volatile (".word 0x1C000073"); // MFENCE.PA rs1=x0, rs2=x0
    run_in_s_mode(s_mode_store_data);
}

/* Load (caches entry), revoke permissions, re-write MMPT (flush), then */
/* load — cache miss forces re-walk, finds XWR_NONE -> fault. */
TEST(mpt_cache, 03, M, EX_LAF, "mmpt write flushes cache") {
    run_in_s_mode(s_mode_load_data);
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    uint64_t mmpt_val = read_csr(CSR_MMPT);
    write_csr(CSR_MMPT, mmpt_val);
    run_in_s_mode(s_mode_load_data);
}

/* Same pattern: load, revoke, sfence.vma, re-load -> fault. sfence.vma */
/* is architecturally required to flush the MPT cache. */
TEST(mpt_cache, 04, M, EX_LAF, "sfence.vma flushes cache") {
    run_in_s_mode(s_mode_load_data);
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    asm volatile ("sfence.vma");
    run_in_s_mode(s_mode_load_data);
}

/* Load (caches XWR_R), revoke permissions with NO fence, re-load. The */
/* cache still has the old (XWR_R) entry, so the load succeeds (stale */
/* cache hit). */
/* NOTE: This test is implementation-dependent. In NEMU, the MPT cache is */
/* only flushed by MFENCE.PA, MINVAL.PA, MMPT CSR write, or sfence.vma. */
/* Since none of these occur between the leaf modification and the second */
/* load, the stale cached entry is used. Other implementations may differ */
/* — e.g., hardware may automatically invalidate cache entries on leaf */
/* modification. */
TEST(mpt_cache, 05, M, NO_TRAP, "stale cache without fence") {
    run_in_s_mode(s_mode_load_data);
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    run_in_s_mode(s_mode_load_data);
}

/* Like test 02 but uses MFENCE.PA with non-zero rs1 and rs2 (selective */
/* invalidation by address and SDID). In NEMU, the operand-based form */
/* still performs a full cache flush. */
TEST(mpt_cache, 06, M, EX_SAF, "mfence.pa with operands flush") {
    run_in_s_mode(s_mode_load_data);
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    /* MFENCE.PA rs1=a0 (paddr), rs2=a1 (sdid) */
    asm volatile ("li a0, 0x80100000\n"
                  "li a1, 1\n"
                  ".word 0x1CB50073\n");
    run_in_s_mode(s_mode_store_data);
}

/* Like test 02 but uses MINVAL.PA instead of MFENCE.PA. MINVAL.PA is */
/* also architecturally required to flush the MPT cache. */
TEST(mpt_cache, 07, M, EX_SAF, "minval.pa flushes cache") {
    run_in_s_mode(s_mode_load_data);
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    asm volatile (".word 0x1E000073"); // MINVAL.PA rs1=x0, rs2=x0
    run_in_s_mode(s_mode_store_data);
}

/* Load (caches XWR_R), upgrade to XWR_RW, MFENCE.PA (flush), then store */
/* — the cache is repopulated with the new permissions and the store */
/* succeeds. */
TEST(mpt_cache, 08, M, NO_TRAP, "flush then re-access") {
    run_in_s_mode(s_mode_load_data);      /* Cache populated with XWR_R */
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_RW << 8);  /* Add write permission */
    asm volatile (".word 0x1C000073");    /* MFENCE.PA — flush cache */
    run_in_s_mode(s_mode_store_data);     /* Re-walk, cache repopulated, store OK */
}

/* Load (caches entry tagged with SDID=1), revoke permissions, change */
/* MMPT to SDID=2 (same root PPN). The MMPT write flushes the cache, so */
/* the second load re-walks and finds XWR_NONE -> fault. Without the */
/* flush or SDID tag, the stale cache entry would match. */
TEST(mpt_cache, 09, M, EX_LAF, "sdid change forces re-walk") {
    run_in_s_mode(s_mode_load_data);      /* Cache with SDID=1, XWR_R */

    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);  /* Remove perms */

    /* Change MMPT to SDID=2, same root PPN — flushes cache */
    uint64_t new_mmpt = (1ULL << 60) | (2ULL << 52)
                      | (((uint64_t)mpt_root >> 12) & 0xFFFFFFFFFFFULL);
    write_csr(CSR_MMPT, new_mmpt);

    run_in_s_mode(s_mode_load_data);      /* Re-walk with SDID=2 -> EX_LAF */
}

/* The V=0 -> V=1 transition case starts with an invalid test leaf. */
static void invalidate_test_leaf(void) {
    mpt_leaf[16] = 0;
}

/*
 * Per spec: "A change from Invalid to Valid eventually becomes visible
 * within bounded time without explicit fence." The access to the invalid
 * leaf faults; after the leaf is made valid, the next access succeeds
 * without any fence.
 */
TEST(mpt_cache, 10, M, EX_LAF, "invalid leaf faults, then valid leaf needs no fence",
     .setup = invalidate_test_leaf) {
    /* The leaf is invalid (V=0) from setup: the access faults. */
    ASSERT_EQ(run_in_s_mode(s_mode_load_data), EX_LAF);
    /* Making the leaf valid is seen by the next access without any fence. */
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_R << 8);
    ASSERT_EQ(run_in_s_mode(s_mode_load_data), NO_TRAP);
}
