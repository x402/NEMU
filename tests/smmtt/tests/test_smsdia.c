// Description: Smsdia extension - msideip/msideie CSRs and MSDEI interrupt
#include "test_main.h"

/* ------------------------------------------------------------------ */
/*  Teardown: clear all smsdia state                                   */
/* ------------------------------------------------------------------ */
static void smsdia_teardown(void) {
    write_csr(CSR_MSIDEIE, 0);
    /* msideip is read-only, no need to clear */
    clear_csr(CSR_MIE, MIE_MSDEIE);
    clear_csr(CSR_MIDELEG, (1ULL << IRQ_MSDEI));
}

TEST_MODULE(smsdia, "Smsdia extension - msideip/msideie CSRs and MSDEI interrupt", .teardown = smsdia_teardown)

TEST(smsdia, 01, M, NO_TRAP, "msideip initial value is zero") {
    /* msideip is read-only; initial value should be 0 (no interrupts pending) */
    uint64_t val = read_csr(CSR_MSIDEIP);
    ASSERT(val == 0);
}

/* After the M-mode trap handler resumes, msideip must still be 0. */
TEST(smsdia, 02, M, EX_II, "m-mode csrw msideip triggers EX_II") {
    /* msideip at 0xF4F has bits[11:10]=0b11 = read-only.
       csrw (write) from M-mode triggers EX_II.
       After trap handler resumes, msideip remains 0. */
    write_csr(CSR_MSIDEIP, 0xFF);
    uint64_t val = read_csr(CSR_MSIDEIP);
    ASSERT(val == 0);
}

TEST(smsdia, 03, M, NO_TRAP, "csrrs msideip rs1=0 reads ok") {
    /* Per RISC-V spec, csrrs with rs1=x0 is a pure read — even for
       read-only CSRs, it should NOT trap. The is_write flag is false
       when rs1=0, so csr_readonly_permit_check passes. */
    uint64_t val;
    asm volatile ("csrrs %0, %1, x0" : "=r"(val) : "i"(CSR_MSIDEIP));
    ASSERT(val == 0);
}

TEST(smsdia, 04, M, EX_II, "csrrs msideip rs1!=0 triggers EX_II") {
    /* csrrs with non-zero rs1 attempts to set bits on a read-only CSR.
       csr_permit_check(csrid, rs1!=0) → is_write=true → EX_II.
       After M-mode trap handler resumes, msideip remains 0. */
    uint64_t val = 0x1;
    asm volatile ("csrrs zero, %0, %1" :: "i"(CSR_MSIDEIP), "r"(val));
    /* If we reach here, the csrrs did NOT trap — verify value unchanged */
    val = read_csr(CSR_MSIDEIP);
    ASSERT(val == 0);
}

TEST(smsdia, 05, M, NO_TRAP, "msideie initial value is zero") {
    uint64_t val = read_csr(CSR_MSIDEIE);
    ASSERT(val == 0);
}

TEST(smsdia, 06, M, NO_TRAP, "msideie read-write byte") {
    uint64_t write_val = 0xFF;
    write_csr(CSR_MSIDEIE, write_val);
    uint64_t val = read_csr(CSR_MSIDEIE);
    ASSERT(val == write_val);
}

TEST(smsdia, 07, M, NO_TRAP, "msideie read-write 64-bit") {
    uint64_t write_val = 0xAAAAAAAAAAAAAAAAULL;
    write_csr(CSR_MSIDEIE, write_val);
    uint64_t val = read_csr(CSR_MSIDEIE);
    ASSERT(val == write_val);
}

TEST(smsdia, 08, M, NO_TRAP, "msideie all-ones boundary") {
    uint64_t write_val = 0xFFFFFFFFFFFFFFFFULL;
    write_csr(CSR_MSIDEIE, write_val);
    uint64_t val = read_csr(CSR_MSIDEIE);
    ASSERT(val == write_val);
}

TEST(smsdia, 09, M, NO_TRAP, "msideie clear to zero") {
    write_csr(CSR_MSIDEIE, 0xFFFF);
    uint64_t val = read_csr(CSR_MSIDEIE);
    ASSERT(val == 0xFFFF);

    write_csr(CSR_MSIDEIE, 0);
    val = read_csr(CSR_MSIDEIE);
    ASSERT(val == 0);
}

TEST(smsdia, 10, M, NO_TRAP, "mip.MSDEIP zero when msideie zero") {
    /* When msideie is 0, mip.MSDEIP should be 0 regardless of msideip */
    write_csr(CSR_MSIDEIE, 0);
    uint64_t mip_val = read_csr(CSR_MIP);
    ASSERT((mip_val & MIP_MSDEIP) == 0);
}

TEST(smsdia, 11, M, NO_TRAP, "mip.MSDEIP zero when msideip zero") {
    /* Set msideie to enable SID 0; msideip is always 0 in NEMU
       (no external interrupt injection), so MSDEIP remains 0. */
    write_csr(CSR_MSIDEIE, 0x1);
    uint64_t mip_val = read_csr(CSR_MIP);
    ASSERT((mip_val & MIP_MSDEIP) == 0);
}

TEST(smsdia, 12, M, NO_TRAP, "mie.MSDEIE read-write") {
    set_csr(CSR_MIE, MIE_MSDEIE);
    uint64_t new_mie = read_csr(CSR_MIE);
    ASSERT((new_mie & MIE_MSDEIE) != 0);

    clear_csr(CSR_MIE, MIE_MSDEIE);
    new_mie = read_csr(CSR_MIE);
    ASSERT((new_mie & MIE_MSDEIE) == 0);
}

TEST(smsdia, 13, M, NO_TRAP, "mideleg.MSDEI delegation") {
    set_csr(CSR_MIDELEG, (1ULL << IRQ_MSDEI));
    uint64_t new_mideleg = read_csr(CSR_MIDELEG);
    ASSERT((new_mideleg & (1ULL << IRQ_MSDEI)) != 0);

    clear_csr(CSR_MIDELEG, (1ULL << IRQ_MSDEI));
    new_mideleg = read_csr(CSR_MIDELEG);
    ASSERT((new_mideleg & (1ULL << IRQ_MSDEI)) == 0);
}

TEST(smsdia, 14, M, NO_TRAP, "sie.MSDEIE visible after delegation") {
    /* After delegating MSDEI to S-mode via mideleg, the MSDEI bit
       should be visible in sie (S-mode interrupt enable register).
       We read sie from M-mode to verify the bit is present. */
    set_csr(CSR_MIDELEG, (1ULL << IRQ_MSDEI));
    set_csr(CSR_MIE, MIE_MSDEIE);

    /* sie = mie & mideleg (for delegated bits) */
    uint64_t sie_val = read_csr(CSR_SIE);
    ASSERT((sie_val & MIE_MSDEIE) != 0);

    /* Clear */
    clear_csr(CSR_MIE, MIE_MSDEIE);
    clear_csr(CSR_MIDELEG, (1ULL << IRQ_MSDEI));
}

TEST(smsdia, 15, M, NO_TRAP, "hideleg bit14 read-only zero") {
    /* Per spec: MSDEI cannot be delegated to VS-mode.
       hideleg bit 14 must be read-only zero. */
    uint64_t hideleg_val = read_csr(CSR_HIDELEG);
    ASSERT((hideleg_val & (1ULL << IRQ_MSDEI)) == 0);

    /* Attempt to set bit 14 — should remain 0 */
    set_csr(CSR_HIDELEG, (1ULL << IRQ_MSDEI));
    hideleg_val = read_csr(CSR_HIDELEG);
    ASSERT((hideleg_val & (1ULL << IRQ_MSDEI)) == 0);
}

TEST(smsdia, 16, S, EX_II, "s-mode csrr msideip traps") {
    uint64_t val;
    asm volatile ("csrr %0, %1" : "=r"(val) : "i"(CSR_MSIDEIP));
    (void)val;
}

TEST(smsdia, 17, S, EX_II, "s-mode csrr msideie traps") {
    uint64_t val;
    asm volatile ("csrr %0, %1" : "=r"(val) : "i"(CSR_MSIDEIE));
    (void)val;
}

TEST(smsdia, 18, S, EX_II, "s-mode csrw msideie traps") {
    uint64_t val = 0x1;
    asm volatile ("csrw %0, %1" :: "i"(CSR_MSIDEIE), "r"(val));
}

TEST(smsdia, 19, S, EX_II, "s-mode csrrs msideie traps") {
    /* csrrs with non-zero rs1 from S-mode should trap */
    uint64_t val = 0x1;
    asm volatile ("csrrs zero, %0, %1" :: "i"(CSR_MSIDEIE), "r"(val));
}

TEST(smsdia, 20, S, EX_II, "s-mode csrrc msideie traps") {
    /* csrrc with non-zero rs1 from S-mode should trap */
    uint64_t val = 0x1;
    asm volatile ("csrrc zero, %0, %1" :: "i"(CSR_MSIDEIE), "r"(val));
}
