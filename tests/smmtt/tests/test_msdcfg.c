// Description: CSR MSDCFG privilege & fields
#include "test_main.h"

/* ------------------------------------------------------------------ */
/*  Teardown                                                           */
/* ------------------------------------------------------------------ */
static void msdcfg_teardown(void) {
    write_csr(CSR_MSDCFG, 0);
}

TEST_MODULE(msdcfg, "CSR MSDCFG privilege & fields", .teardown = msdcfg_teardown)

TEST(msdcfg, 01, M, NO_TRAP, "msdcfg initial value") {
    uint64_t val = read_csr(CSR_MSDCFG);
    ASSERT(val == 0);
}

TEST(msdcfg, 02, M, NO_TRAP, "wpri fields cleared") {
    uint64_t write_val = (0xFFULL << 8) | (0x3FULL << 16);
    write_csr(CSR_MSDCFG, write_val);
    uint64_t val = read_csr(CSR_MSDCFG);
    ASSERT((val & (0xFFULL << 8)) == 0);
    ASSERT((val & (0x3FULL << 16)) == 0);
}

TEST(msdcfg, 03, M, NO_TRAP, "valid fields preserved") {
    uint64_t write_val = 0x3F | (1ULL << 6) | (1ULL << 7);
    write_csr(CSR_MSDCFG, write_val);
    uint64_t val = read_csr(CSR_MSDCFG);
    ASSERT(msdcfg_sidn(val) == 0x3F);
    ASSERT(msdcfg_seda(val) == 1);
    ASSERT(msdcfg_seta(val) == 1);
}

TEST(msdcfg, 04, S, EX_II, "s-mode csrr msdcfg traps") {
    uint64_t val;
    asm volatile ("csrr %0, 0x74E" : "=r"(val));
    (void)val;
}

TEST(msdcfg, 05, S, EX_II, "s-mode csrw msdcfg traps") {
    uint64_t val = 0x1;
    asm volatile ("csrw %0, %1" :: "i"(CSR_MSDCFG), "r"(val));
}

TEST(msdcfg, 06, S, EX_II, "s-mode csrrs msdcfg traps") {
    uint64_t val = 0x1;
    asm volatile ("csrrs zero, %0, %1" :: "i"(CSR_MSDCFG), "r"(val));
}

TEST(msdcfg, 07, S, EX_II, "s-mode csrrc msdcfg traps") {
    uint64_t val = 0x1;
    asm volatile ("csrrc zero, %0, %1" :: "i"(CSR_MSDCFG), "r"(val));
}

TEST(msdcfg, 08, M, NO_TRAP, "sidn=0 boundary") {
    /* Write SEDA=1, SETA=1 with SIDN=0 — verify SIDN stays 0 */
    uint64_t write_val = (1ULL << 6) | (1ULL << 7); /* SEDA=1, SETA=1, SIDN=0 */
    write_csr(CSR_MSDCFG, write_val);
    uint64_t val = read_csr(CSR_MSDCFG);
    ASSERT(msdcfg_sidn(val) == 0);
    ASSERT(msdcfg_seda(val) == 1);
    ASSERT(msdcfg_seta(val) == 1);
}

TEST(msdcfg, 09, M, NO_TRAP, "sidn=63 boundary") {
    /* Write SIDN=63, SEDA=1, SETA=1 — verify all three are preserved */
    uint64_t write_val = 0x3F | (1ULL << 6) | (1ULL << 7);
    write_csr(CSR_MSDCFG, write_val);
    uint64_t val = read_csr(CSR_MSDCFG);
    ASSERT(msdcfg_sidn(val) == 0x3F);
    ASSERT(msdcfg_seda(val) == 1);
    ASSERT(msdcfg_seta(val) == 1);
}

TEST(msdcfg, 10, M, NO_TRAP, "seda=1 only") {
    uint64_t write_val = (1ULL << 6); /* SEDA=1 only */
    write_csr(CSR_MSDCFG, write_val);
    uint64_t val = read_csr(CSR_MSDCFG);
    ASSERT(msdcfg_seda(val) == 1);
    ASSERT(msdcfg_seta(val) == 0);
    ASSERT(msdcfg_sidn(val) == 0);
}

TEST(msdcfg, 11, M, NO_TRAP, "seta=1 only") {
    uint64_t write_val = (1ULL << 7); /* SETA=1 only */
    write_csr(CSR_MSDCFG, write_val);
    uint64_t val = read_csr(CSR_MSDCFG);
    ASSERT(msdcfg_seta(val) == 1);
    ASSERT(msdcfg_seda(val) == 0);
    ASSERT(msdcfg_sidn(val) == 0);
}

TEST(msdcfg, 12, M, NO_TRAP, "upper bits pad0 cleared") {
    /* Write all-ones to upper 32 bits — pad0 field must be cleared */
    uint64_t write_val = 0xFFFFFFFF00000000ULL;
    write_csr(CSR_MSDCFG, write_val);
    uint64_t val = read_csr(CSR_MSDCFG);
    ASSERT((val >> 32) == 0);
}

TEST(msdcfg, 13, M, NO_TRAP, "csrrs rs1=0 reads without trap") {
    /* csrrs with rs1=x0 is a pure read — must NOT trap even on a
       writable CSR. Reads current value (0 from teardown). */
    uint64_t val;
    asm volatile ("csrrs %0, %1, x0" : "=r"(val) : "i"(CSR_MSDCFG));
    ASSERT(val == 0);
}

TEST(msdcfg, 14, M, NO_TRAP, "csrrs rs1!=0 sets bits and reads old") {
    /* Setup: write known value */
    write_csr(CSR_MSDCFG, 0x3F); /* SIDN=0x3F, SEDA=0, SETA=0 */

    /* csrrs with rs1 = SEDA (bit 6) — should set SEDA, return old value */
    uint64_t old;
    asm volatile ("csrrs %0, %1, %2" : "=r"(old) : "i"(CSR_MSDCFG), "r"((uint64_t)(1ULL << 6)));

    ASSERT(msdcfg_sidn(old) == 0x3F); /* old value preserved SIDN */
    ASSERT(msdcfg_seda(old) == 0);    /* old value had SEDA=0 */

    uint64_t new_val = read_csr(CSR_MSDCFG);
    ASSERT(msdcfg_seda(new_val) == 1); /* new value has SEDA=1 set */
    ASSERT(msdcfg_sidn(new_val) == 0x3F); /* SIDN unchanged */
}
