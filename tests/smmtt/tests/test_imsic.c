// Description: AIA/IMSIC spike - machine interrupt file via indirect CSRs,
// MSI MMIO injection (seteipnum_le) and mtopei claim.
//
// Requires NEMU built with CONFIG_RV_AIA/CONFIG_RV_IMSIC and the DTB/MMIO
// device at CONFIG_IMSIC_ADDRESS (default 0x30000000), one 4 KiB machine
// interrupt file per advertised hart.

#include "test_main.h"
#include "imsic.h"

#define MIP_MEIP (1ULL << 11)
#define FW_IPI_IID 1

static void imsic_teardown(void) {
    /* restore a quiet machine state for the following modules */
    write_csr(CSR_MISELECT, ISELECT_EIE0);
    write_csr(CSR_MIREG, 0);
    write_csr(CSR_MISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_MIREG, 0);
    write_csr(CSR_MIE, read_csr(CSR_MIE) & ~MIP_MEIP);
    write_csr(0x300, read_csr(0x300) & ~MSTATUS_MIE);
    test_trap_hook = 0;
}

static void imsic_file_setup(void) {
    write_csr(CSR_MISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_MIREG, 1);                 /* eidelivery = enabled */
    write_csr(CSR_MISELECT, ISELECT_EITHRESHOLD);
    write_csr(CSR_MIREG, 0);                 /* eithreshold = none */
    write_csr(CSR_MISELECT, ISELECT_EIP0);
    write_csr(CSR_MIREG, 0);                 /* eip read-only, stays 0 */
    write_csr(CSR_MISELECT, ISELECT_EIE0);
    write_csr(CSR_MIREG, 1ULL << FW_IPI_IID); /* enable identity 1 */
}

static void imsic_trigger_msi(uint64_t iid) {
    *(volatile uint32_t *)(IMSIC_MMIO_BASE + IMSIC_SETEIPNUM_LE) = (uint32_t)iid;
}

/* mtopei as claimed by the trap hook of imsic.05 */
static volatile uint64_t handler_claimed_topei;

static void meip_claim_hook(uint64_t mcause) {
    if (mcause == 11) { /* IRQ_M_EXT */
        handler_claimed_topei = read_csr(CSR_MTOPEI);
    }
}

TEST_MODULE(imsic, "AIA/IMSIC spike - machine file indirect CSRs, MSI injection, "
                  "mtopei claim", .teardown = imsic_teardown)

TEST(imsic, 01, M, NO_TRAP, "indirect window file CSRs rw") {
    uint64_t v;
    write_csr(CSR_MISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_MIREG, 1);
    v = read_csr(CSR_MIREG);
    ASSERT(v == 1);

    write_csr(CSR_MISELECT, ISELECT_EITHRESHOLD);
    write_csr(CSR_MIREG, 3);
    v = read_csr(CSR_MIREG);
    ASSERT(v == 3);

    write_csr(CSR_MISELECT, ISELECT_EIE0);
    write_csr(CSR_MIREG, 1ULL << FW_IPI_IID);
    v = read_csr(CSR_MIREG);
    ASSERT(v == (1ULL << FW_IPI_IID));

    write_csr(CSR_MISELECT, ISELECT_EIP0);
    v = read_csr(CSR_MIREG);
    ASSERT(v == 0);
}

TEST(imsic, 02, M, NO_TRAP, "msi pending and mtopei claim") {
    imsic_file_setup();
    /* quiet baseline: no pending, no visible meip */
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) == 0);

    imsic_trigger_msi(FW_IPI_IID);

    /* the file's pending bit signals meip at machine level */
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) != 0);

    /* claim through xtopei: iid field [26:16], iprio [10:0] */
    uint64_t topei = read_csr(CSR_MTOPEI);
    ASSERT(((topei >> 16) & 0x7FF) == FW_IPI_IID);
    ASSERT((topei & 0x3FF) == 1);

    /* claim was destructive: pending bit and meip are gone */
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) == 0);
    ASSERT(read_csr(CSR_MTOPEI) == 0);
}

TEST(imsic, 03, M, NO_TRAP, "eidelivery gates delivery not file") {
    imsic_file_setup();
    write_csr(CSR_MISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_MIREG, 0);                 /* delivery disabled */
    imsic_trigger_msi(FW_IPI_IID);
    /* pending stays inside the file but is not signaled to the hart */
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) == 0);
    ASSERT(read_csr(CSR_MTOPEI) != 0);       /* file-level top exists */
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) == 0);
    /* re-enabling delivery lets fresh MSIs signal again */
    write_csr(CSR_MISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_MIREG, 1);
    imsic_trigger_msi(FW_IPI_IID);
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) != 0);
    ASSERT(read_csr(CSR_MTOPEI) != 0);       /* drain */
}

TEST(imsic, 04, M, NO_TRAP, "eithreshold filters identity") {
    imsic_file_setup();
    write_csr(CSR_MISELECT, ISELECT_EITHRESHOLD);
    write_csr(CSR_MIREG, FW_IPI_IID);        /* identity 1 excluded */
    imsic_trigger_msi(FW_IPI_IID);
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) == 0);
    ASSERT(read_csr(CSR_MTOPEI) == 0);
    /* clearing the threshold lets the retained pending identity signal */
    write_csr(CSR_MIREG, 0);
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) != 0);
    ASSERT(read_csr(CSR_MTOPEI) != 0);       /* drain */
}

TEST(imsic, 05, M, 11, "meip trap with handler claim") {
    handler_claimed_topei = 0;
    test_trap_hook = meip_claim_hook;
    imsic_file_setup();

    /* arm machine externals and enable global MIE */
    write_csr(CSR_MIE, read_csr(CSR_MIE) | MIP_MEIP);
    imsic_trigger_msi(FW_IPI_IID);
    write_csr(0x300, read_csr(0x300) | MSTATUS_MIE);
    /* the trap fires here; the hook claims identity 1 before mret */

    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) == 0);
    /* global MIE was armed after the MSI: trap must have been taken */
    ASSERT(handler_claimed_topei != 0);
    ASSERT(((handler_claimed_topei >> 16) & 0x7FF) == FW_IPI_IID);
    /* claimed in the handler: no pending left after return */
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) == 0);
}

TEST(imsic, 06, M, NO_TRAP, "machine msi leaves msideip clear") {
    imsic_file_setup();
    imsic_trigger_msi(FW_IPI_IID);
    ASSERT((read_csr(CSR_MIP) & MIP_MEIP) != 0);
    /* msideip summarizes supervisor interrupt domains (smmtt spec 6.3.3);
       machine-level MSIs must not raise it */
    ASSERT(read_csr(CSR_MSIDEIP) == 0);
    ASSERT(read_csr(CSR_MTOPEI) != 0); /* drain */
}
