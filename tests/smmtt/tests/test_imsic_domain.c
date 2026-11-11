// Description: Smsdia supervisor-domain interrupt files - S/guest indirect
// CSRs, MSI injection into domain files, hgeip/hgeie per-SIDN arrays,
// invalid SIDN/VGEIN semantics, background-domain msideip summary and
// direct guest-file MSI injection into VS-mode.
//
// Requires NEMU built with CONFIG_RV_IMSIC + CONFIG_RV_SMSDIA and the
// supervisor-domain MMIO array at CONFIG_IMSIC_S_ADDRESS. Layout mirrors
// the ISA model (SmmTT v0.49 section 6.1): B + n*2^14 + h*2^13 + f*2^12.

#include "test_main.h"

/* Must match CONFIG_IMSIC_S_ADDRESS (NEMU src/isa/riscv64/Kconfig) */
#define IMSIC_S_BASE 0x30008000ULL
#define IMSIC_S_DOMAIN_SPAN 0x4000ULL /* 2^I, I = 14 */
#define IMSIC_S_HART_SPAN 0x2000ULL   /* 2^D, D = 13 */
#define IMSIC_S_FILE_SPAN 0x1000ULL
#define IMSIC_SETEIPNUM_LE 0x000

#define S_FILE(sidn, hart)  (IMSIC_S_BASE + (sidn) * IMSIC_S_DOMAIN_SPAN + (hart) * IMSIC_S_HART_SPAN)
#define G_FILE(sidn, hart, g) (S_FILE(sidn, hart) + ((g) + 1) * IMSIC_S_FILE_SPAN)

/* Indirect CSR selectors of one interrupt file (AIA v1.0) */
#define ISELECT_EIDELIVERY 0x70
#define ISELECT_EITHRESHOLD 0x72
#define ISELECT_EIP0 0x80
#define ISELECT_EIE0 0xC0

/* CSR addresses not carried by csr_defs.h */
#define CSR_SIREG 0x151
#define CSR_SISELECT 0x150
#define CSR_STOPEI 0x15C
#define CSR_HGEIE 0x607
#define CSR_HGEIP 0xE12
#define CSR_VSISELECT 0x250
#define CSR_VSIREG 0x251
#define CSR_VSTOPEI 0x25C
#define CSR_VSIE 0x204
#define CSR_VSTVEC 0x205
#define CSR_VSEPC 0x241
#define CSR_VSCAUSE 0x242

#define MIP_SEIP (1ULL << 9)
#define MIP_SGEIP (1ULL << 12)
#define IRQ_VS_EXT 10
#define EX_VI 22
/* NEMU decodes the VS-mode xret as `sret` executed with cpu.v=1
 * (riscv64_priv_sret); the dedicated vsret encoding is not in its
 * decode table. */
#define VSRET_WORD ".word 0x10200073"

static void s_file_setup(int sidn, uint64_t eie) {
    write_csr(CSR_MSDCFG, sidn);
    write_csr(CSR_SISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_SIREG, 1);
    write_csr(CSR_SISELECT, ISELECT_EITHRESHOLD);
    write_csr(CSR_SIREG, 0);
    write_csr(CSR_SISELECT, ISELECT_EIE0);
    write_csr(CSR_SIREG, eie);
}

static void guest_file_setup(int sidn, uint64_t vgein, uint64_t eie) {
    write_csr(CSR_MSDCFG, sidn);
    write_csr(CSR_HSTATUS, (read_csr(CSR_HSTATUS) & ~(0x3FULL << 12)) | (vgein << 12));
    write_csr(CSR_VSISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_VSIREG, 1); /* guest files do not support 0x40000000 */
    write_csr(CSR_VSISELECT, ISELECT_EIE0);
    write_csr(CSR_VSIREG, eie);
}

static void domain_teardown(void) {
    /* Claim every modeled file's pending identities so later cases start
     * from silence: a pending identity is only claimable while enabled
     * (topei reports pending AND enabled), so eie goes to all-ones
     * first — delivery stays off, so claiming never signals the hart. */
    for (int sidn = 0; sidn < 2; sidn++) {
        write_csr(CSR_MSDCFG, sidn);
        write_csr(CSR_SISELECT, ISELECT_EITHRESHOLD);
        write_csr(CSR_SIREG, 0);
        write_csr(CSR_SISELECT, ISELECT_EIE0);
        write_csr(CSR_SIREG, ~0ULL);
        for (int i = 0; i < 64; i++) {
            if (read_csr(CSR_STOPEI) == 0) break;
            write_csr(CSR_STOPEI, 0);
        }
        write_csr(CSR_HSTATUS, (read_csr(CSR_HSTATUS) & ~(0x3FULL << 12)) | (1ULL << 12));
        write_csr(CSR_VSISELECT, ISELECT_EIE0);
        write_csr(CSR_VSIREG, ~0ULL);
        for (int i = 0; i < 64; i++) {
            if (read_csr(CSR_VSTOPEI) == 0) break;
            write_csr(CSR_VSTOPEI, 0);
        }
    }
    /* quiesce every modeled file so later modules start from silence */
    for (int sidn = 0; sidn < 2; sidn++) {
        s_file_setup(sidn, 0);
        write_csr(CSR_SISELECT, ISELECT_EIDELIVERY);
        write_csr(CSR_SIREG, 0);
        guest_file_setup(sidn, 1, 0);
        write_csr(CSR_VSISELECT, ISELECT_EIDELIVERY);
        write_csr(CSR_VSIREG, 0);
    }
    write_csr(CSR_MSDCFG, 0);
    write_csr(CSR_HSTATUS, read_csr(CSR_HSTATUS) & ~(0x3FULL << 12));
    write_csr(CSR_HGEIE, 0);
    write_csr(CSR_MSIDEIE, 0);
    write_csr(CSR_MIE, read_csr(CSR_MIE) & ~((1ULL << IRQ_VS_EXT) | MIP_SGEIP | (1ULL << 9) | MIE_MSDEIE));
    write_csr(CSR_HIDELEG, read_csr(CSR_HIDELEG) & ~(1ULL << IRQ_VS_EXT));
    write_csr(CSR_VSTVEC, 0);
    /* prior modules may leave a G-stage mapping behind: the VS excursion
     * below needs bare translation for its MMIO store */
    write_csr(CSR_HGATP, HGATP_MODE_BARE);
    test_trap_hook = 0;
}

/* VS-mode AIA CSR accesses require the Smstateen CSRIND/AIA/IMSIC bits */
#define MST_AIA_EN 0x1C00000000000000ULL /* CSRIND[60]|AIA[59]|IMSIC[58] */

static void mstateen_aia_enable(void) {
    write_csr(0x30C, read_csr(0x30C) | MST_AIA_EN); /* mstateen0 */
    write_csr(0x60C, read_csr(0x60C) | MST_AIA_EN); /* hstateen0 */
}

/* ------------------------------------------------------------------ */
/*  domain.01 active-domain S file via sireg                          */
/* ------------------------------------------------------------------ */

static void domain_01_fn(void) {
    s_file_setup(0, 1ULL << 1);

    write_csr(CSR_SISELECT, ISELECT_EIDELIVERY);
    ASSERT(read_csr(CSR_SIREG) == 1);
    write_csr(CSR_SISELECT, ISELECT_EITHRESHOLD);
    write_csr(CSR_SIREG, 3);
    ASSERT(read_csr(CSR_SIREG) == 3);
    write_csr(CSR_SISELECT, ISELECT_EIE0);
    ASSERT(read_csr(CSR_SIREG) == (1ULL << 1));
    write_csr(CSR_SISELECT, ISELECT_EIP0);
    ASSERT(read_csr(CSR_SIREG) == 0); /* eip is read-only zero until an MSI */
}

/* ------------------------------------------------------------------ */
/*  domain.02 MSI to the active domain's S file: mip.SEIP + stopei    */
/* ------------------------------------------------------------------ */

static void domain_02_fn(void) {
    s_file_setup(0, 1ULL << 1);
    ASSERT((read_csr(CSR_MIP) & MIP_SEIP) == 0);

    *(volatile uint32_t *)(uint64_t)S_FILE(0, 0) = 1;

    ASSERT((read_csr(CSR_MIP) & MIP_SEIP) != 0);
    uint64_t topei = read_csr(CSR_STOPEI);
    ASSERT(((topei >> 16) & 0x7FF) == 1);
    /* write claims the reported identity (AIA v1.0 section 3.9) */
    write_csr(CSR_STOPEI, 0);
    ASSERT((read_csr(CSR_MIP) & MIP_SEIP) == 0);
    ASSERT(read_csr(CSR_STOPEI) == 0);
}

/* ------------------------------------------------------------------ */
/*  domain.03 guest MSI: hgeip bit1, SGEI via hgeie, vstopei claim    */
/* ------------------------------------------------------------------ */

static void domain_03_fn(void) {
    guest_file_setup(0, 1, 1ULL << 1);
    write_csr(CSR_HGEIE, 1ULL << 1);
    ASSERT(read_csr(CSR_HGEIP) == 0);
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) == 0);

    *(volatile uint32_t *)(uint64_t)G_FILE(0, 0, 0) = 1;

    ASSERT(read_csr(CSR_HGEIP) == (1ULL << 1));
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) != 0);
    uint64_t topei = read_csr(CSR_VSTOPEI);
    ASSERT(((topei >> 16) & 0x7FF) == 1);
    write_csr(CSR_VSTOPEI, 0);
    ASSERT(read_csr(CSR_HGEIP) == 0);
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) == 0);
}

/* ------------------------------------------------------------------ */
/*  domain.04 per-SIDN isolation of hgeip/hgeie and msideip summary   */
/* ------------------------------------------------------------------ */

static void domain_04_fn(void) {
    /* arm SIDN1's guest file and its own hgeie element */
    guest_file_setup(1, 1, 1ULL << 1);
    write_csr(CSR_HGEIE, 1ULL << 1);
    ASSERT(read_csr(CSR_HGEIE) == (1ULL << 1));
    ASSERT(read_csr(CSR_MSIDEIP) == 0);

    *(volatile uint32_t *)(uint64_t)G_FILE(1, 0, 0) = 1;

    /* pending shows in hgeip only while SIDN1 is the active domain */
    ASSERT(read_csr(CSR_HGEIP) == (1ULL << 1));
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) != 0);
    ASSERT((read_csr(CSR_MIP) & MIP_SEIP) == 0);
    /* msideip summarizes every implemented domain (SmmTT v0.49 6.3.3) */
    ASSERT(read_csr(CSR_MSIDEIP) == (1ULL << 1));

    write_csr(CSR_MSDCFG, 0);
    ASSERT(read_csr(CSR_HGEIP) == 0);      /* SIDN0's array element */
    ASSERT(read_csr(CSR_HGEIE) == 0);
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) == 0);
    ASSERT((read_csr(CSR_MIP) & MIP_SEIP) == 0);
    ASSERT(read_csr(CSR_MSIDEIP) == (1ULL << 1)); /* summary persists */

    write_csr(CSR_MSDCFG, 1);
    ASSERT(read_csr(CSR_HGEIE) == (1ULL << 1));
    ASSERT(read_csr(CSR_HGEIP) == (1ULL << 1));
    /* SIDN0's files were never touched and stay quiet */
    write_csr(CSR_MSDCFG, 0);
    ASSERT((read_csr(CSR_MIP) & MIP_SEIP) == 0);
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) == 0);
}

static void domain_05a_fn(void) {
    write_csr(CSR_MSDCFG, 63); /* not an implemented domain */
    ASSERT(read_csr(CSR_HGEIP) == 0); /* read-only zero */
    ASSERT(read_csr(CSR_HGEIE) == 0);
    /* hstatus.vgein is read-only zero (SmmTT v0.49 6.3.1) */
    write_csr(CSR_HSTATUS, (read_csr(CSR_HSTATUS) & ~(0x3FULL << 12)) | (1ULL << 12));
    ASSERT(((read_csr(CSR_HSTATUS) >> 12) & 0x3F) == 0);
    read_csr(CSR_STOPEI); /* must trap with EX_II */
}

static void domain_05b_fn(void) {
    write_csr(CSR_MSDCFG, 63);
    write_csr(CSR_SISELECT, ISELECT_EIDELIVERY);
    read_csr(CSR_SIREG); /* file-window sireg must trap with EX_II */
}

/* ------------------------------------------------------------------ */
/*  domain.06 vsireg file window with vgein=0: virtual instruction    */
/* ------------------------------------------------------------------ */

static void domain_06_setup(void) {
    domain_teardown();
    mstateen_aia_enable();
}

static void domain_06_fn(void) {
    /* vgein = 0 while SIDN0 is implemented: a vsireg access to a
     * guest-file register raises a virtual instruction (AIA v1.0 6.1);
     * the trap surfaces at HS through the harness handler */
    write_csr(CSR_VSISELECT, ISELECT_EIE0);
    write_csr(CSR_VSIREG, 1);
}

/* ------------------------------------------------------------------ */
/*  domain.07 direct guest-file MSI injects into VS-mode              */
/* ------------------------------------------------------------------ */

static volatile uint64_t vs_trap_count;
static volatile uint64_t vs_trap_cause;
static volatile uint64_t vs_claimed_topei;

__attribute__((aligned(16), naked)) static void vs_domain_trap_handler(void) {
    asm volatile(
        "addi sp, sp, -48\n"
        "sd a0, 0(sp)\n"
        "sd a1, 8(sp)\n"
        "sd t0, 16(sp)\n"
        "sd t1, 24(sp)\n"
        "csrr a0, 0x242\n"          /* vscause */
        "la a1, vs_trap_cause\n"
        "sd a0, 0(a1)\n"
        "bgez a0, 1f\n"             /* interrupt: keep vsepc; exception: advance */
        "j 2f\n"
        "1:\n"
        "csrr t0, 0x241\n"          /* vsepc */
        "addi t0, t0, 4\n"
        "csrw 0x241, t0\n"
        "2:\n"
        "la a1, vs_trap_count\n"
        "li t0, 1\n"
        "sd t0, 0(a1)\n"
        "csrrw a0, 0x25C, x0\n"     /* vstopei: claim the reported identity */
        "la a1, vs_claimed_topei\n"
        "sd a0, 0(a1)\n"
        "ld a0, 0(sp)\n"
        "ld a1, 8(sp)\n"
        "ld t0, 16(sp)\n"
        "ld t1, 24(sp)\n"
        "addi sp, sp, 48\n"
        VSRET_WORD "\n"
    );
}

static void domain_07_setup(void) {
    domain_teardown();
    mstateen_aia_enable();
    /* Route the VS external interrupt into VS (vstvec/vsie/hideleg). */
    guest_file_setup(1, 1, 1ULL << 1);
    write_csr(CSR_HGEIE, 0); /* keep the HS-level SGEI quiet: this MSI targets VS */
    write_csr(CSR_HIDELEG, read_csr(CSR_HIDELEG) | (1ULL << IRQ_VS_EXT));
    set_csr(CSR_MIDELEG, 1ULL << IRQ_VS_EXT);
    write_csr(CSR_VSIE, 1ULL << 9); /* VSEIE (maps onto mie bit 10) */
    write_csr(CSR_VSTVEC, (uint64_t)vs_domain_trap_handler);
    vs_trap_count = 0;
    vs_trap_cause = 0;
    vs_claimed_topei = 0;
}

static void domain_07_fn(void) {
    /* arm global VS delivery, then inject straight into the file. The
     * verdict asserts live in the teardown (M-mode): a mid-fn ASSERT
     * would return at VS and derail the harness. */
    asm volatile("csrs sstatus, %0" :: "r"(2ULL)); /* SIE (VS view) */
    *(volatile uint32_t *)(uint64_t)G_FILE(1, 0, 0) = 1;
    while (vs_trap_count == 0) {
    }
    /* claim any pending identity the handler did not consume (bounded) */
    for (int i = 0; i < 8; i++) {
        if (read_csr(CSR_VSTOPEI) == 0) break;
        write_csr(CSR_VSTOPEI, 0);
    }
    asm volatile("csrc sstatus, %0" :: "r"(2ULL));
    /* clean VS exit: the VS ecall hands control back to M (the harness
     * treats VS-ecall as the return path and clears got_trap) */
    asm volatile("ecall");
}

static void domain_07_teardown(void) {
    /* claim residue first so later modules start quiet */
    write_csr(CSR_VSTOPEI, 0);
    /* verdict asserts (M-mode): the VS excursion took a VSEIP interrupt
     * in VS, whose handler claimed identity 1 through vstopei */
    ASSERT((vs_trap_cause >> 63) == 1);
    ASSERT((vs_trap_cause & 0x7FFF) == 9); /* VSEIP cause in VS */
    ASSERT(((vs_claimed_topei >> 16) & 0x7FF) == 1);
    ASSERT(read_csr(CSR_VSTOPEI) == 0);
    domain_teardown();
}

/* ------------------------------------------------------------------ */
/*  domain.08 background-domain MSDEI                                 */
/* ------------------------------------------------------------------ */

static volatile uint64_t msdei_hook_cause;

static void msdei_hook(uint64_t mcause) {
    msdei_hook_cause = mcause;
    write_csr(CSR_MSIDEIE, 0); /* acknowledge: clear the enable */
    write_csr(0x300, read_csr(0x300) & ~MSTATUS_MIE);
}

static void domain_08_fn(void) {
    /* enable hgeie of the BACKGROUND domain, then let a guest MSI in it
     * raise the machine-level MSDEI summary (SmmTT v0.49 6.3.3/6.3.5) */
    guest_file_setup(1, 1, 1ULL << 1);
    write_csr(CSR_HGEIE, 1ULL << 1);
    *(volatile uint32_t *)(uint64_t)G_FILE(1, 0, 0) = 1;
    ASSERT(read_csr(CSR_MSIDEIP) == (1ULL << 1));
    /* the pending file is in the ACTIVE domain here: its signal drives SGEI */
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) != 0);

    msdei_hook_cause = 0;
    test_trap_hook = msdei_hook;
    write_csr(CSR_MSIDEIE, 1ULL << 1);
    set_csr(CSR_MIE, MIE_MSDEIE);
    write_csr(0x300, read_csr(0x300) | MSTATUS_MIE);
    /* MSDEI fires here; the hook acknowledges before mret */

    ASSERT(msdei_hook_cause == 14); /* hook receives the mcause code */
    ASSERT((read_csr(CSR_MIP) & MIP_MSDEIP) == 0);
}

/* ------------------------------------------------------------------ */
/*  domain.10 tsm scrub sequence claims guest-file pending             */
/* ------------------------------------------------------------------ */

static void domain_09_fn(void) {
    /* Tenant state: guest file with eie = identity 1 only and delivery
     * on, holding a pending identity 2 that nothing enables or claims —
     * the state a destroyed TVM can leave behind. */
    guest_file_setup(1, 1, 1ULL << 1);
    *(volatile uint32_t *)(uint64_t)G_FILE(1, 0, 0) = 2;
    write_csr(CSR_VSISELECT, ISELECT_EIP0);
    ASSERT(read_csr(CSR_VSIREG) == (1ULL << 2)); /* MSI landed as pending bit 2 */
    ASSERT(read_csr(CSR_HGEIP) == 0ULL); /* identity 2 is not enabled: no signal */
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) == 0);

    /* TSM scrub sequence (destroy unbind, CoVE v0.7 §5.2.4): clear
     * eithreshold, enable every identity so pending bits become
     * claimable (AIA v1.0 §3.9: writing xtopei claims the reported
     * identity), claim until topei reads 0, restore the reset state
     * (eie = 0, eidelivery = 0). */
    write_csr(CSR_VSISELECT, ISELECT_EITHRESHOLD);
    write_csr(CSR_VSIREG, 0);
    write_csr(CSR_VSISELECT, ISELECT_EIE0);
    write_csr(CSR_VSIREG, ~0ULL);
    for (int i = 0; i < 64; i++) {
        if (read_csr(CSR_VSTOPEI) == 0) break;
        write_csr(CSR_VSTOPEI, 0);
    }
    write_csr(CSR_VSISELECT, ISELECT_EIE0);
    write_csr(CSR_VSIREG, 0);
    write_csr(CSR_VSISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_VSIREG, 0);

    /* A later tenant reading the same file sees no trace of identity 2 */
    write_csr(CSR_VSISELECT, ISELECT_EIP0);
    ASSERT(read_csr(CSR_VSIREG) == 0); /* raw pending array is empty */
    write_csr(CSR_VSISELECT, ISELECT_EIE0);
    write_csr(CSR_VSIREG, ~0ULL);
    ASSERT(read_csr(CSR_VSTOPEI) == 0); /* topei stays 0 */
    write_csr(CSR_VSISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_VSIREG, 1);
    write_csr(CSR_HGEIE, 1ULL << 1);
    ASSERT(read_csr(CSR_HGEIP) == 0); /* no signal reaches the hart */
    ASSERT((read_csr(CSR_MIP) & MIP_SGEIP) == 0);
    write_csr(CSR_HGEIE, 0);
    write_csr(CSR_VSISELECT, ISELECT_EIE0);
    write_csr(CSR_VSIREG, 0);
    write_csr(CSR_VSISELECT, ISELECT_EIDELIVERY);
    write_csr(CSR_VSIREG, 0);
}

/* ------------------------------------------------------------------ */
/*  domain.11 odd file-window selects read zero / ignore writes        */
/* ------------------------------------------------------------------ */

static void domain_10_fn(void) {
    /* AIA v1.0 section 3.7: selects 0x80-0xFF are the eip/eie array
     * words (0x81 = eip1, 0xC1 = eie1, ..., 0xFF = eie63) and only
     * 0x71 / 0x73-0x7F are reserved — none of them traps. The model
     * collapses eip/eie into one 64-bit word, so the odd words read
     * zero and ignore writes, same as the reserved selects; mireg,
     * sireg and vsireg follow the same rule. */
    static const uint64_t selects[] = { 0x75, 0x81, 0xC1, 0xFF };
    guest_file_setup(1, 1, 1ULL << 1); /* vgein = 1 for the vsireg leg */

    for (size_t i = 0; i < sizeof(selects) / sizeof(selects[0]); i++) {
        uint64_t sel = selects[i];
        write_csr(CSR_MISELECT, sel);
        ASSERT(read_csr(CSR_MIREG) == 0);
        write_csr(CSR_MIREG, ~0ULL); /* must not trap */
        ASSERT(read_csr(CSR_MIREG) == 0); /* write was ignored */
        write_csr(CSR_SISELECT, sel);
        ASSERT(read_csr(CSR_SIREG) == 0);
        write_csr(CSR_SIREG, ~0ULL);
        ASSERT(read_csr(CSR_SIREG) == 0);
        write_csr(CSR_VSISELECT, sel);
        ASSERT(read_csr(CSR_VSIREG) == 0);
        write_csr(CSR_VSIREG, ~0ULL);
        ASSERT(read_csr(CSR_VSIREG) == 0);
    }
}

/* ------------------------------------------------------------------ */
/*  domain.12 vsireg with vgein zero still traps on file selects       */
/* ------------------------------------------------------------------ */

static void domain_11_fn(void) {
    /* The vgein gate is independent of the select parity: with
     * hstatus.VGEIN = 0 every file-window select (here the odd eie1
     * word 0xC1) is inaccessible and the access traps. */
    write_csr(CSR_MSDCFG, 1);
    write_csr(CSR_HSTATUS, read_csr(CSR_HSTATUS) & ~(0x3FULL << 12));
    write_csr(CSR_VSISELECT, 0xC1);
    read_csr(CSR_VSIREG); /* must trap with EX_II */
}

/* ------------------------------------------------------------------ */

BEGIN_TEST_MODULE(imsic_domain)
ADD_TEST_CASE_HOOKS(domain_01_fn, "imsic_domain.01 active-domain s-file indirect window", TEST_MODE_M, 0, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_02_fn, "imsic_domain.02 s-file msi raises seip and stopei claims", TEST_MODE_M, 0, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_03_fn, "imsic_domain.03 guest msi raises sgei and vstopei claims", TEST_MODE_M, 0, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_04_fn, "imsic_domain.04 per-sidn hgeip/hgeie isolation and msideip", TEST_MODE_M, 0, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_05a_fn, "imsic_domain.05 invalid sidn quiesces hgeip/hgeie/vgein and traps stopei", TEST_MODE_M, EX_II, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_05b_fn, "imsic_domain.06 invalid sidn blocks sireg file window", TEST_MODE_M, EX_II, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_06_fn, "imsic_domain.07 vsireg with vgein zero raises virtual instruction", TEST_MODE_VS, EX_VI, domain_06_setup, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_07_fn, "imsic_domain.08 direct guest msi injects into vs", TEST_MODE_VS, 0, domain_07_setup, domain_07_teardown)
ADD_TEST_CASE_HOOKS(domain_08_fn, "imsic_domain.09 background-domain msi raises msdei", TEST_MODE_M, 14, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_09_fn, "imsic_domain.10 tsm scrub sequence claims guest-file pending", TEST_MODE_M, 0, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_10_fn, "imsic_domain.11 odd file-window selects read zero and ignore writes", TEST_MODE_M, 0, NULL, domain_teardown)
ADD_TEST_CASE_HOOKS(domain_11_fn, "imsic_domain.12 vsireg with vgein zero still traps on file selects", TEST_MODE_M, EX_II, NULL, domain_teardown)
END_TEST_MODULE(imsic_domain, "Smsdia supervisor-domain interrupt files: indirect CSRs, MSI, hgeip/hgeie, VS injection, MSDEI, guest-file scrub")
