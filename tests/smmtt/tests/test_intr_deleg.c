// Description: interrupt delivery targets with the AIA model enabled - an
// interrupt that mideleg hands to S is taken by HS (stvec) unless hideleg
// passes it on to VS, from HS-mode and from VS-mode alike.
//
// Requires NEMU built with CONFIG_RVH + CONFIG_RV_IMSIC + CONFIG_RV_SMSDIA
// + CONFIG_RV_SSTC and the supervisor-domain MMIO array at
// CONFIG_IMSIC_S_ADDRESS.

#include "test_main.h"

/* Must match CONFIG_IMSIC_S_ADDRESS (NEMU src/isa/riscv64/Kconfig).
 * Layout per SmmTT v0.49 section 6.1: B + n*2^14 + h*2^13 + f*2^12. */
#define IMSIC_S_BASE 0x30008000ULL
#define IMSIC_S_DOMAIN_SPAN 0x4000ULL
#define IMSIC_S_HART_SPAN 0x2000ULL
#define S_FILE(sidn, hart) (IMSIC_S_BASE + (sidn) * IMSIC_S_DOMAIN_SPAN + (hart) * IMSIC_S_HART_SPAN)

/* Indirect CSR selectors of one interrupt file (AIA v1.0) */
#define ISELECT_EIDELIVERY 0x70
#define ISELECT_EITHRESHOLD 0x72
#define ISELECT_EIE0 0xC0

/* CSR addresses not carried by csr_defs.h */
#define CSR_STVEC 0x105
#define CSR_SCAUSE 0x142
#define CSR_STOPEI 0x15C
#define CSR_SISELECT 0x150
#define CSR_SIREG 0x151
#define CSR_STIMECMP 0x14D

#define IRQ_S_TIMER 5
#define IRQ_S_EXT 9
#define IRQ_VS_EXT 10
#define MIP_SEIP (1ULL << IRQ_S_EXT)
#define HSTATUS_SPV (1ULL << 7)
#define SSTATUS_SIE 2ULL

static struct {
    uint64_t mideleg, hideleg, mie, stvec, hstatus, msdcfg, stimecmp;
} saved;

static volatile uint64_t hs_trap_cause;
static volatile uint64_t hs_trap_hstatus;

static void save_state(void) {
    saved.mideleg = read_csr(CSR_MIDELEG);
    saved.hideleg = read_csr(CSR_HIDELEG);
    saved.mie = read_csr(CSR_MIE);
    saved.stvec = read_csr(CSR_STVEC);
    saved.hstatus = read_csr(CSR_HSTATUS);
    saved.msdcfg = read_csr(CSR_MSDCFG);
    saved.stimecmp = read_csr(CSR_STIMECMP);
    hs_trap_cause = 0;
    hs_trap_hstatus = 0;
}

/* Delegation goes back first, so a still-pending interrupt cannot fire
 * while the remaining registers return to their saved values. */
static void restore_state(void) {
    write_csr(CSR_MIDELEG, saved.mideleg);
    write_csr(CSR_HIDELEG, saved.hideleg);
    write_csr(CSR_MIE, saved.mie);
    write_csr(CSR_STIMECMP, saved.stimecmp);
    write_csr(CSR_STVEC, saved.stvec);
    write_csr(CSR_HSTATUS, saved.hstatus);
    write_csr(CSR_MSDCFG, saved.msdcfg);
}

/* Runs in HS-mode. It records why it was entered and hands control back to
 * the M-mode harness; the S ecall is the harness's return path from
 * S-level. Claiming the interrupt is left to the teardown in M-mode, where
 * stopei is accessible without the menvcfg gate. */
__attribute__((aligned(16), naked)) static void hs_trap_handler(void) {
    asm volatile(
        "addi sp, sp, -32\n"
        "sd a0, 0(sp)\n"
        "sd a1, 8(sp)\n"
        "sd t0, 16(sp)\n"
        "sd t1, 24(sp)\n"
        "csrr a0, 0x142\n"          /* scause */
        "la a1, hs_trap_cause\n"
        "sd a0, 0(a1)\n"
        "csrr a0, 0x600\n"          /* hstatus */
        "la a1, hs_trap_hstatus\n"
        "sd a0, 0(a1)\n"
        "ld a0, 0(sp)\n"
        "ld a1, 8(sp)\n"
        "ld t0, 16(sp)\n"
        "ld t1, 24(sp)\n"
        "addi sp, sp, 32\n"
        "ecall\n"
    );
}

/* Arms S-level delivery in HS-mode. The interrupt under test is already
 * pending, so it must be taken at this boundary and vector to stvec; the
 * instructions after the csrs only run when it was not. */
static void arm_s_delivery(void) {
    asm volatile("csrs sstatus, %0" :: "r"(SSTATUS_SIE));
    asm volatile("csrc sstatus, %0" :: "r"(SSTATUS_SIE));
    asm volatile("ecall");
}

/* ------------------------------------------------------------------ */
/*  intr_deleg.01 mideleg external interrupt traps into HS            */
/* ------------------------------------------------------------------ */

static void ext_pending_setup(void) {
    save_state();
    /* Host domain's S interrupt file delivers identity 1. The pending SEIP
     * follows mideleg into S, and hideleg keeps it in HS. */
    write_csr(CSR_MSDCFG, 0);
    write_csr(CSR_SISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_SIREG, 1);
    write_csr(CSR_SISELECT, ISELECT_EITHRESHOLD);
    write_csr(CSR_SIREG, 0);
    write_csr(CSR_SISELECT, ISELECT_EIE0);
    write_csr(CSR_SIREG, 1ULL << 1);
    write_csr(CSR_HIDELEG, saved.hideleg & ~(1ULL << IRQ_VS_EXT));
    write_csr(CSR_MIDELEG, saved.mideleg | (1ULL << IRQ_S_EXT));
    write_csr(CSR_MIE, saved.mie | (1ULL << IRQ_S_EXT));
    write_csr(CSR_STVEC, (uint64_t)hs_trap_handler);
    *(volatile uint32_t *)(uint64_t)S_FILE(0, 0) = 1;
}

/* The handler leaves the identity pending: claim it and quiesce the file so
 * later modules start from silence. Returns what stopei reported. */
static uint64_t claim_ext_residue(void) {
    uint64_t topei = read_csr(CSR_STOPEI);
    write_csr(CSR_STOPEI, 0);
    write_csr(CSR_SISELECT, ISELECT_EIE0);
    write_csr(CSR_SIREG, 0);
    write_csr(CSR_SISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_SIREG, 0);
    return topei;
}

static void hs_ext_teardown(void) {
    uint64_t topei = claim_ext_residue();
    restore_state();
    ASSERT(hs_trap_cause == ((1ULL << 63) | IRQ_S_EXT));
    ASSERT(((topei >> 16) & 0x7FF) == 1);
    ASSERT((read_csr(CSR_MIP) & MIP_SEIP) == 0);
}

/* ------------------------------------------------------------------ */
/*  intr_deleg.02 interrupt left to HS traps there out of VS-mode      */
/* ------------------------------------------------------------------ */

static void vs_undelivered_fn(void) {
    /* A trap in VS-mode goes to HS once mideleg delegates it and hideleg
     * does not pass it on, so the interrupt must be taken into HS before
     * the first VS instruction executes. */
    asm volatile("ecall");
}

static void vs_undelivered_teardown(void) {
    uint64_t topei = claim_ext_residue();
    restore_state();
    ASSERT(hs_trap_cause == ((1ULL << 63) | IRQ_S_EXT));
    ASSERT((hs_trap_hstatus & HSTATUS_SPV) != 0);
    ASSERT(((topei >> 16) & 0x7FF) == 1);
    ASSERT((read_csr(CSR_MIP) & MIP_SEIP) == 0);
}

/* ------------------------------------------------------------------ */
/*  intr_deleg.03 stimecmp timer interrupt traps into HS              */
/* ------------------------------------------------------------------ */

static void timer_pending_setup(void) {
    save_state();
    /* With menvcfg.STCE set, STIP reflects stimecmp (Privileged ISA 3.1.9):
     * a compare value at or below the current time keeps the supervisor
     * timer interrupt pending. mideleg hands it to S and hideleg leaves it
     * with the hypervisor. */
    write_csr(CSR_HIDELEG, 0);
    write_csr(CSR_MIDELEG, saved.mideleg | (1ULL << IRQ_S_TIMER));
    write_csr(CSR_MIE, saved.mie | (1ULL << IRQ_S_TIMER));
    write_csr(CSR_STVEC, (uint64_t)hs_trap_handler);
    write_csr(CSR_STIMECMP, 0);
}

static void hs_timer_teardown(void) {
    restore_state();
    ASSERT(hs_trap_cause == ((1ULL << 63) | IRQ_S_TIMER));
    ASSERT((hs_trap_hstatus & HSTATUS_SPV) == 0);
}

/* ------------------------------------------------------------------ */

BEGIN_TEST_MODULE(intr_deleg)
ADD_TEST_CASE_HOOKS(arm_s_delivery, "intr_deleg.01 mideleg external interrupt traps into hs", TEST_MODE_S, 0, ext_pending_setup, hs_ext_teardown)
ADD_TEST_CASE_HOOKS(vs_undelivered_fn, "intr_deleg.02 interrupt left to hs traps there out of vs", TEST_MODE_VS, 0, ext_pending_setup, vs_undelivered_teardown)
ADD_TEST_CASE_HOOKS(arm_s_delivery, "intr_deleg.03 stimecmp timer interrupt traps into hs", TEST_MODE_S, 0, timer_pending_setup, hs_timer_teardown)
END_TEST_MODULE(intr_deleg, "Interrupt delivery targets: mideleg hands interrupts to HS, hideleg decides whether VS takes them")
