// Description: Table permissions & walks
#include "test_main.h"

#define TEST_DATA_ADDR 0x80100000ULL
#define NOX_ADDR       0x80200000ULL

/* ================================================================== */
/*  S-mode access helpers: whether an access succeeds or faults depends  */
/*  on the setup of the case that runs it                               */
/* ================================================================== */
static void s_mode_load(void) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    uint64_t val = *ptr;
    (void)val;
}

static void s_mode_store(void) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    *ptr = 0xDEADBEEF;
}

/*
 * Fetch tests run the two-instruction stub planted at the page whose fetch
 * permission is under test: `li a0, 0x5A; ret`. The helper records the return
 * value, so a passing case proves the instructions came from that page and
 * not from the S-mode code itself.
 */
#define STUB_LI_A0  0x05A00513
#define STUB_RET    0x00008067
#define STUB_RETVAL 0x5A

static volatile uint64_t fetch_result;

static void plant_stub(uint64_t addr) {
    *(volatile uint32_t *)addr = STUB_LI_A0;
    *(volatile uint32_t *)(addr + 4) = STUB_RET;
}

static void s_mode_fetch_test_page(void) {
    uint64_t (*fn)(void) = (uint64_t (*)(void))TEST_DATA_ADDR;
    fetch_result = fn();
}

TEST_MODULE(mpt_perm, "Table permissions & walks", .teardown = mpt_teardown)

/* Test 01: Bare mode (MMPT=0) — no permission checks */
static void mpt_perm_01_setup(void) { write_csr(CSR_MMPT, 0); }

TEST(mpt_perm, 01, S, NO_TRAP, "bare mode allows access", .setup = mpt_perm_01_setup) { s_mode_load(); }

/* Test 02: M-mode bypass — all permissions XWR_NONE, verify M-mode ignores MPT */
static void mpt_perm_02_setup(void) { mpt_setup(XWR_NONE, XWR_NONE, XWR_NONE); }

TEST(mpt_perm, 02, M, NO_TRAP, "m-mode bypasses mpt", .setup = mpt_perm_02_setup) {
    /* M-mode should bypass MPT entirely, even with XWR_NONE on all pages */
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    uint64_t val = *ptr;       /* load should work despite XWR_NONE */
    (void)val;
    *ptr = 0xDEADBEEF;         /* store should also work despite XWR_NONE */
    *ptr = 0;                  /* reset for subsequent tests */
}

/* Tests 03–06: Basic permission checks */
static void mpt_perm_03_setup(void) { mpt_setup(XWR_RWX, XWR_R,   XWR_R); }

TEST(mpt_perm, 03, S, NO_TRAP, "read permission allows load", .setup = mpt_perm_03_setup) { s_mode_load(); }

static void mpt_perm_04_setup(void) { mpt_setup(XWR_RWX, XWR_RW,  XWR_R); }

TEST(mpt_perm, 04, S, NO_TRAP, "rw permission allows store", .setup = mpt_perm_04_setup) { s_mode_store(); }

static void mpt_perm_05_setup(void) {
    mpt_setup(XWR_RWX, XWR_RX, XWR_R);
    plant_stub(TEST_DATA_ADDR);
}

TEST(mpt_perm, 05, S, NO_TRAP, "rx permission allows fetch", .setup = mpt_perm_05_setup) {
    fetch_result = 0;
    s_mode_fetch_test_page();
    ASSERT_EQ(fetch_result, STUB_RETVAL);
}

static void mpt_perm_06_setup(void) { mpt_setup(XWR_RWX, XWR_RWX, XWR_R); }

/*
 * Test 06: Orchestrate multiple S-mode accesses from a single M-mode test.
 *
 * The case runs in M-mode and uses run_in_s_mode() for the individual
 * S-mode operations, so several accesses share one setup.
 */
TEST(mpt_perm, 06, M, NO_TRAP, "rwx permission allows all", .setup = mpt_perm_06_setup) {
    run_in_s_mode(s_mode_load);
    run_in_s_mode(s_mode_store);
    plant_stub(TEST_DATA_ADDR); /* replaces the pattern the store left */
    fetch_result = 0;
    run_in_s_mode(s_mode_fetch_test_page);
    ASSERT_EQ(fetch_result, STUB_RETVAL);
}

/* Test 07: XWR_NONE on test data — all access types denied */
static void mpt_perm_07_setup(void) { mpt_setup(XWR_RWX, XWR_NONE, XWR_R); }

TEST(mpt_perm, 07, S, EX_LAF, "no access triggers laf", .setup = mpt_perm_07_setup) { s_mode_load(); }

TEST(mpt_perm, 08, S, EX_SAF, "read-only denies store", .setup = mpt_perm_03_setup) { s_mode_store(); }

/* Test 09: Read-only page — execute a fetch to the no-execute region */
static void mpt_perm_09_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
    plant_stub(NOX_ADDR);
}

TEST(mpt_perm, 09, S, EX_IAF, "read-only denies fetch", .setup = mpt_perm_09_setup) {
    void (*fn)(void) = (void (*)(void))NOX_ADDR;
    fn();
}

/* Test 10: Invalid leaf entry (V=0) should cause access fault */
static void mpt_perm_10_setup(void) {
    mpt_setup(XWR_RWX, XWR_R, XWR_R);
    mpt_leaf[16] = 0;
}

TEST(mpt_perm, 10, S, EX_LAF, "invalid mpte triggers fault", .setup = mpt_perm_10_setup) { s_mode_load(); }

TEST(mpt_perm, 11, S, NO_TRAP, "multi-level walk succeeds", .setup = mpt_perm_04_setup) { s_mode_store(); }

/* Test 12: NAPOT superpage at leaf[16] covering test data */
static void mpt_perm_12_setup(void) {
    mpt_setup(XWR_RWX, XWR_NONE, XWR_R);
    mpt_leaf[16] = MPTE_V | MPTE_L | MPTE_N | (NAPOT_G_4 << NAPOT_G_SHIFT) | (XWR_RW << 8);
}

TEST(mpt_perm, 12, S, NO_TRAP, "napot superpage works", .setup = mpt_perm_12_setup) { s_mode_store(); }

TEST(mpt_perm, 13, S, EX_SAF, "no access store still faults", .setup = mpt_perm_07_setup) { s_mode_store(); }

TEST(mpt_perm, 14, S, NO_TRAP, "amo operation checks write", .setup = mpt_perm_04_setup) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    uint64_t old;
    asm volatile ("amoadd.d %0, %1, (%2)" : "=r"(old) : "r"(1ULL), "r"(ptr) : "memory");
    (void)old;
}

TEST(mpt_perm, 15, S, EX_SAF, "amo denied without write", .setup = mpt_perm_03_setup) {
    volatile uint64_t *ptr = (uint64_t *)TEST_DATA_ADDR;
    uint64_t old;
    asm volatile ("amoadd.d %0, %1, (%2)" : "=r"(old) : "r"(1ULL), "r"(ptr) : "memory");
    (void)old;
}

/*
 * Tests 16–17: XWR_W (Reserved encoding = 2).
 *
 * The spec lists XWR=010 (W-only) as Reserved; no meaningful
 * permission is granted.  Loads should always fault because R=0.
 * Stores have W=1 but the encoding is reserved — test that the
 * reserved encoding also denies stores.
 */
static void mpt_perm_16_17_setup(void) { mpt_setup(XWR_RWX, XWR_W, XWR_R); }

TEST(mpt_perm, 16, S, EX_LAF, "reserved XWR_W denies load", .setup = mpt_perm_16_17_setup) { s_mode_load(); }

TEST(mpt_perm, 17, S, EX_SAF, "reserved XWR_W denies store", .setup = mpt_perm_16_17_setup) {
    s_mode_store();
}

/*
 * Tests 18–20: XWR_X (Execute-only = 4).
 *
 * Execute-only pages allow instruction fetch (X=1) but deny
 * loads (R=0) and stores (W=0).
 */
static void mpt_perm_18_19_setup(void) { mpt_setup(XWR_RWX, XWR_X, XWR_R); }

TEST(mpt_perm, 18, S, EX_LAF, "execute-only denies load", .setup = mpt_perm_18_19_setup) { s_mode_load(); }

TEST(mpt_perm, 19, S, EX_SAF, "execute-only denies store", .setup = mpt_perm_18_19_setup) { s_mode_store(); }

/* Test 20: Execute-only code region — verify fetch succeeds */
static void mpt_perm_20_setup(void) {
    mpt_setup(XWR_RWX, XWR_X, XWR_R);
    plant_stub(TEST_DATA_ADDR);
}

TEST(mpt_perm, 20, S, NO_TRAP, "execute-only allows fetch", .setup = mpt_perm_20_setup) {
    fetch_result = 0;
    s_mode_fetch_test_page();
    ASSERT_EQ(fetch_result, STUB_RETVAL);
}

/*
 * Tests 21–22: XWR_WX (Reserved encoding = 6).
 *
 * The spec lists XWR=110 (WX without R) as Reserved; no meaningful
 * permission is granted.  Loads should always fault because R=0.
 * Stores have W=1 but the encoding is reserved — test that the
 * reserved encoding also denies stores.
 */
static void mpt_perm_21_22_setup(void) { mpt_setup(XWR_RWX, XWR_WX, XWR_R); }

TEST(mpt_perm, 21, S, EX_LAF, "reserved WX denies load", .setup = mpt_perm_21_22_setup) { s_mode_load(); }

TEST(mpt_perm, 22, S, EX_SAF, "reserved WX denies store", .setup = mpt_perm_21_22_setup) { s_mode_store(); }
