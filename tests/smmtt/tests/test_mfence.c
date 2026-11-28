// Description: MFENCE.PA & MINVAL.PA invalidation tests
#include "test_main.h"

#define TEST_DATA_ADDR 0x80100000ULL

/* S-mode load helper for cache flush functional tests */
static void s_mode_load_from_test(void) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    uint64_t val = *ptr;
    (void)val;
}

TEST_MODULE(mfence, "MFENCE.PA & MINVAL.PA")

TEST(mfence, 01, M, NO_TRAP, "m-mode mfence.pa ok") { asm volatile (".word 0x1C000073"); }

TEST(mfence, 02, M, NO_TRAP, "m-mode mfence.pa with operands ok") {
    asm volatile ("li a0, 0x80000000\n"
                  "li a1, 1\n"
                  ".word 0x1CB50073\n");
}

TEST(mfence, 03, S, EX_II, "s-mode mfence.pa fault") { asm volatile (".word 0x1C000073"); }

TEST(mfence, 04, M, NO_TRAP, "m-mode minval.pa ok") { asm volatile (".word 0x1E000073"); }

TEST(mfence, 05, S, EX_II, "s-mode minval.pa fault") { asm volatile (".word 0x1E000073"); }

/* MFENCE.PA with rs1!=x0, rs2=x0 (address-only fence) */
TEST(mfence, 06, M, NO_TRAP, "m-mode mfence.pa rs1!=x0,rs2=x0 ok") {
    asm volatile ("li a0, 0x80000000\n"
                  ".word 0x1C050073\n");   // rs1=a0(10), rs2=x0(0)
}

/* MFENCE.PA with rs1=x0, rs2!=x0 (SDID-only fence) */
TEST(mfence, 07, M, NO_TRAP, "m-mode mfence.pa rs1=x0,rs2!=x0 ok") {
    asm volatile ("li a1, 1\n"
                  ".word 0x1CB00073\n");   // rs1=x0(0), rs2=a1(11)
}

/* MFENCE.PA with rs1!=x0, rs2!=x0 using values different from mfence.02 */
TEST(mfence, 08, M, NO_TRAP, "m-mode mfence.pa rs1!=x0,rs2!=x0 (diff vals) ok") {
    asm volatile ("li a0, 0x90000000\n"
                  "li a1, 7\n"
                  ".word 0x1CB50073\n");   // rs1=a0(10), rs2=a1(11)
}

/* MINVAL.PA with operands a0,a1 */
TEST(mfence, 09, M, NO_TRAP, "m-mode minval.pa with operands ok") {
    asm volatile ("li a0, 0x80000000\n"
                  "li a1, 1\n"
                  ".word 0x1EB50073\n");
}

TEST(mfence, 10, S, EX_II, "s-mode mfence.pa with operands fault") {
    asm volatile ("li a0, 0x80000000\n"
                  "li a1, 1\n"
                  ".word 0x1CB50073\n");
}

TEST(mfence, 11, S, EX_II, "s-mode minval.pa with operands fault") {
    asm volatile ("li a0, 0x80000000\n"
                  "li a1, 1\n"
                  ".word 0x1EB50073\n");
}

/* ------------------------------------------------------------------ */
/*  Setup for cache flush tests                                       */
/* ------------------------------------------------------------------ */
static void cache_flush_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
}

/* MFENCE.PA flushes MPT cache — functional test */
TEST(mfence, 12, M, EX_LAF, "mfence.pa flushes mpt cache",
     .setup = cache_flush_setup, .teardown = mpt_teardown) {
    /* First S-mode load caches the PTE with read permission */
    run_in_s_mode(s_mode_load_from_test);
    /* Modify leaf PTE to remove all permissions */
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    /* Execute MFENCE.PA to flush the stale cached PTE */
    asm volatile (".word 0x1C000073");
    /* Second S-mode load should fault (new permissions took effect) */
    run_in_s_mode(s_mode_load_from_test);
}

/* MINVAL.PA flushes MPT cache — functional test */
TEST(mfence, 13, M, EX_LAF, "minval.pa flushes mpt cache",
     .setup = cache_flush_setup, .teardown = mpt_teardown) {
    /* First S-mode load caches the PTE with read permission */
    run_in_s_mode(s_mode_load_from_test);
    /* Modify leaf PTE to remove all permissions */
    mpt_leaf[16] = MPTE_V | MPTE_L | (XWR_NONE << 8);
    /* Execute MINVAL.PA to flush the stale cached PTE */
    asm volatile (".word 0x1E000073");
    /* Second S-mode load should fault (new permissions took effect) */
    run_in_s_mode(s_mode_load_from_test);
}
