// Description: G-stage (hgatp) two-stage translation and MPT permission interaction
#include "test_main.h"

#define SPA_PAGE_A     0x80100000ULL
#define SPA_PAGE_B     0x80200000ULL

#define GPA_PAGE_A     0x40000000ULL
#define GPA_PAGE_B     0x40001000ULL

__attribute__((aligned(16384))) static volatile uint64_t gstage_root[2048];
__attribute__((aligned(4096)))  static volatile uint64_t gstage_l1[512];
__attribute__((aligned(4096)))  static volatile uint64_t gstage_l0[512];

static void hgatp_mpt_setup(void) {
    // 1. Setup MPT: Code = RWX, SPA_PAGE_A = RWX, SPA_PAGE_B = NONE
    mpt_setup(XWR_RWX, XWR_RWX, XWR_NONE);

    // 2. Clear G-stage page tables
    for (int i = 0; i < 2048; i++) gstage_root[i] = 0;
    for (int i = 0; i < 512; i++) gstage_l1[i] = 0;
    for (int i = 0; i < 512; i++) gstage_l0[i] = 0;

    // 3. Root Level-2 mapping:
    // GPA 0x80000000..0xbfffffff (1GB gigapage) -> SPA 0x80000000 (RWX) for harness execution
    // VPN[2] = 0x80000000 >> 30 = 2
    gstage_root[2] = ((0x80000000ULL >> 12) << 10) | PTE_V | PTE_R | PTE_W | PTE_X | PTE_U | PTE_A | PTE_D;

    // GPA 0x40000000..0x7fffffff -> Level 1 table
    // VPN[2] = 0x40000000 >> 30 = 1
    gstage_root[1] = (((uint64_t)gstage_l1 >> 12) << 10) | PTE_V;

    // 4. Level-1 mapping:
    // GPA 0x40000000..0x401fffff -> Level 0 table
    // VPN[1] = 0
    gstage_l1[0] = (((uint64_t)gstage_l0 >> 12) << 10) | PTE_V;

    // 5. Level-0 mapping (4KiB leaves):
    // GPA_PAGE_A (0x40000000) -> SPA_PAGE_A (0x80100000)
    gstage_l0[0] = ((SPA_PAGE_A >> 12) << 10) | PTE_V | PTE_R | PTE_W | PTE_X | PTE_U | PTE_A | PTE_D;

    // GPA_PAGE_B (0x40001000) -> SPA_PAGE_B (0x80200000)
    gstage_l0[1] = ((SPA_PAGE_B >> 12) << 10) | PTE_V | PTE_R | PTE_W | PTE_X | PTE_U | PTE_A | PTE_D;

    // 6. Program CSR hgatp (Mode = Sv39x4, VMID = 1, PPN = gstage_root >> 12)
    uint64_t hgatp_val = ((uint64_t)HGATP_MODE_Sv39x4 << 60)
                       | ((uint64_t)1 << 44)
                       | (((uint64_t)gstage_root >> 12) & 0xFFFFFFFFFFFULL);
    write_csr(CSR_HGATP, hgatp_val);

    // Fence G-stage TLB
    asm volatile ("hfence.gvma" ::: "memory");
}

static void hgatp_mpt_teardown(void) {
    write_csr(CSR_HGATP, 0);
    asm volatile ("hfence.gvma" ::: "memory");
    mpt_teardown();
}

/* ================================================================== */
/*  VS-mode test functions                                            */
/* ================================================================== */

static void vs_load_page_a_ok(void) {
    volatile uint64_t *ptr = (uint64_t *)GPA_PAGE_A;
    uint64_t val = *ptr;
    (void)val;
    asm volatile ("ecall");
}

static void vs_store_page_a_ok(void) {
    volatile uint64_t *ptr = (uint64_t *)GPA_PAGE_A;
    *ptr = 0xCAFEBABEDEADBEEFULL;
    asm volatile ("ecall");
}

static void vs_load_page_b_fault(void) {
    volatile uint64_t *ptr = (uint64_t *)GPA_PAGE_B;
    uint64_t val = *ptr;
    (void)val;
    asm volatile ("ecall");
}

static void vs_store_page_b_fault(void) {
    volatile uint64_t *ptr = (uint64_t *)GPA_PAGE_B;
    *ptr = 0xDEADBEEFCAFEBABEULL;
    asm volatile ("ecall");
}

BEGIN_TEST_MODULE(hgatp_mpt)
    ADD_TEST_CASE_HOOKS(vs_load_page_a_ok,    "hgatp_mpt.01 VS load GPA mapped to allowed SPA succeeds",       TEST_MODE_VS, 0,      hgatp_mpt_setup, hgatp_mpt_teardown)
    ADD_TEST_CASE_HOOKS(vs_store_page_a_ok,   "hgatp_mpt.02 VS store GPA mapped to allowed SPA succeeds",      TEST_MODE_VS, 0,      hgatp_mpt_setup, hgatp_mpt_teardown)
    ADD_TEST_CASE_HOOKS(vs_load_page_b_fault, "hgatp_mpt.03 VS load GPA mapped to forbidden SPA triggers LAF", TEST_MODE_VS, EX_LAF, hgatp_mpt_setup, hgatp_mpt_teardown)
    ADD_TEST_CASE_HOOKS(vs_store_page_b_fault,"hgatp_mpt.04 VS store GPA mapped to forbidden SPA triggers SAF",TEST_MODE_VS, EX_SAF, hgatp_mpt_setup, hgatp_mpt_teardown)
END_TEST_MODULE(hgatp_mpt, "HGATP G-stage translation x MPT permission check interaction")
