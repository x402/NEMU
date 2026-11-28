#include "test_main.h"

#define SERIAL_PORT (*(volatile char *)0x310b0000)

/* Linker symbols of the registry: TEST() places one test_case_t pointer per
 * case into .test_registry. */
extern const test_case_t * const _test_registry_start[];
extern const test_case_t * const _test_registry_end[];

#define MAX_MODULES 16
#define MAX_CASES_PER_MODULE 64

static int total_tests = 0;
static int passed_tests = 0;
static int failed_tests = 0;

volatile int case_failed = 0;
void (* volatile test_trap_hook)(uint64_t mcause) = 0;

/* Trap state of the running case. got_trap is set by every trap the M-mode
 * test code takes and by every S/VS-mode excursion that ends in a trap; a
 * later clean return does not clear it again. */
static volatile int got_trap = 0;
static volatile int got_mcause = 0;
/* S/VS-mode excursions of the running case that ended in a trap. */
static volatile int excursion_traps = 0;
/* mcause code of the trap that ended the latest excursion, 0 when it ended
 * with a return or an ecall. */
static volatile int excursion_trap = 0;
/* Set while a setup or teardown hook runs. A trap the hook takes is a fault
 * of the hook, not part of the case: hook_traps and hook_mcause carry the
 * last one. */
static volatile int in_hook;
static volatile int hook_traps = 0;
static volatile int hook_mcause = 0;
/* Set while a case body runs in S- or VS-mode. */
static volatile int in_excursion;
/* Traps the M-mode code of the running case took, exceptions and interrupts
 * alike. A case takes a handful; a stream of them means the code ran off
 * into garbage, or an interrupt stays pending and is taken again at the
 * same pc. */
#define MAX_M_MODE_TRAPS 64
static volatile int m_traps = 0;

/* Where trap_handler sends an S/VS-mode excursion back to. */
static volatile uint64_t s_mode_return_pc = 0;
/* M-mode state saved across an S/VS-mode excursion. */
static volatile uint64_t excursion_mstatus;
static volatile uint64_t excursion_sp;

/* Output */

void putc(char c) { SERIAL_PORT = c; }

void puts(const char *s) {
    while (*s) putc(*s++);
}

void puthex(uint64_t v) {
    puts("0x");
    for (int i = 60; i >= 0; i -= 4) {
        int digit = (v >> i) & 0xF;
        if (digit < 10) putc('0' + digit);
        else putc('a' + digit - 10);
    }
}

void putdec(uint64_t v) {
    char buf[21];  /* max 20 digits for uint64_t + NUL */
    char *p = buf + sizeof(buf) - 1;
    *p = '\0';
    if (v == 0) {
        putc('0');
        return;
    }
    while (v > 0) {
        *--p = '0' + (v % 10);
        v /= 10;
    }
    puts(p);
}

/* Failure reporting
 *
 * The case body runs through the asm block of run_in_priv, a call the
 * compiler does not see. Every variable the body reaches is therefore
 * volatile: without that the optimizer drops the stores made around the
 * excursion, and a "memory" clobber on the asm does not stop it. */
static const test_case_t * volatile current_case;
static volatile int failure_reported;

/* A check that fails while the case body runs in S- or VS-mode cannot
 * print: the serial port need not be reachable from there. The report is
 * kept here and printed once the excursion is back in M-mode. */
static volatile int defer_report;
static volatile struct {
    const char *file;
    int line;
    const char *expr;
    uint64_t got, want;
    int has_values;
} deferred;

/* The first failure of a case gets the [FAIL] line, later ones are
 * indented: the number of [FAIL] lines is the number of failed cases. */
static void failure_line(const char *text) {
    if (failure_reported) {
        puts("       also (");
    } else {
        failure_reported = 1;
        puts("[FAIL] ");
        if (current_case) puts(current_case->name);
        else puts("<no case>");
        puts(" (");
    }
    puts(text);
    puts(")\n");
}

static void print_check_failure(const char *file, int line, const char *expr,
                                const uint64_t *got, const uint64_t *want) {
    failure_line(expr);
    puts("       at ");
    puts(file);
    putc(':');
    putdec(line);
    putc('\n');
    if (got) {
        puts("       got ");
        puthex(*got);
        puts(" want ");
        puthex(*want);
        putc('\n');
    }
}

void report_check_failure(const char *file, int line, const char *expr,
                          const uint64_t *got, const uint64_t *want) {
    case_failed = 1;
    if (defer_report) {
        deferred.file = file;
        deferred.line = line;
        deferred.expr = expr;
        deferred.got = got ? *got : 0;
        deferred.want = want ? *want : 0;
        deferred.has_values = got != NULL;
        return;
    }
    print_check_failure(file, line, expr, got, want);
}

static void print_deferred_failure(void) {
    if (deferred.expr) {
        uint64_t got = deferred.got, want = deferred.want;
        print_check_failure(deferred.file, deferred.line, deferred.expr,
                            deferred.has_values ? &got : NULL,
                            deferred.has_values ? &want : NULL);
    }
    deferred.expr = NULL;
}

/* Traps */

/* Length of the instruction at pc: bits [1:0] == 11 select a 4-byte
 * encoding, anything else a 2-byte compressed one. */
static inline uint64_t insn_len(uint64_t pc) {
    return ((*(volatile uint16_t *)pc) & 3) == 3 ? 4 : 2;
}

static void print_mcause(uint64_t code) {
    puts("       mcause code ");
    putdec(code);
    putc('\n');
}

/* Where the handler sends a trap M-mode code cannot resume from. */
__attribute__((naked)) static void halt_with_failure(void) {
    asm volatile("li a0, 1\n\t.word 0x0000006b");
}

/* M-mode code cannot resume from an instruction address fault: the handler
 * would be entered again at the same pc. A long stream of traps, exceptions
 * or an interrupt that stays pending, means the same thing in practice.
 * Say what happened and end the run: returns to trap_entry, whose mret
 * goes to halt_with_failure. */
static void report_unrecoverable(const char *what, uint64_t code, uint64_t mepc) {
    puts("\n[ABORT] ");
    puts(what);
    puts(", mcause code ");
    putdec(code);
    puts(" at mepc ");
    puthex(mepc);
    if (current_case) {
        puts(" while running ");
        puts(current_case->name);
    }
    putc('\n');
    /* mret would bring MIE back from MPIE, and an interrupt that is still
     * pending would be taken again at the first instruction of
     * halt_with_failure. */
    write_csr(0x300, read_csr(0x300) & ~MSTATUS_MPIE);
    write_csr(0x341, (uint64_t)halt_with_failure);
}

void trap_handler(void) {
    uint64_t mcause = read_csr(0x342);
    uint64_t code = mcause & MCAUSE_CODE_MASK;
    if (test_trap_hook) test_trap_hook(code);
    uint64_t mepc = read_csr(0x341);
    uint64_t mstatus = read_csr(0x300);
    int prev_mode = (mstatus >> 11) & 0x3;

    if (prev_mode == 0x1) {
        /* Control comes back from an S/VS-mode excursion. An ecall is its
         * return path; the cause code of an interrupt can equal an ecall
         * code once the interrupt bit is masked off (SEIP and the S ecall
         * are both 9). */
        int is_ecall = !(mcause & MCAUSE_MASK) && (code == EX_ECALL_S || code == EX_ECALL_VS);
        excursion_trap = is_ecall ? 0 : code;
        if (!is_ecall) {
            got_trap = 1;
            got_mcause = code;
            excursion_traps++;
        }
        write_csr(0x341, s_mode_return_pc);
        mstatus = (mstatus & ~MSTATUS_MPP_MASK) | (MSTATUS_MPP_M << 11);
        mstatus &= ~MSTATUS_MPV;
        write_csr(0x300, mstatus);
    } else {
        int is_exception = !(mcause & MCAUSE_MASK);
        if (is_exception && (code == EX_IAM || code == EX_IAF)) {
            report_unrecoverable("M-mode instruction address exception", code, mepc);
            return;
        }
        /* An interrupt resumes at the same pc, so one that stays pending
         * comes back here until something clears it. */
        if (++m_traps > MAX_M_MODE_TRAPS) {
            report_unrecoverable("M-mode trap storm in one case", code, mepc);
            return;
        }
        got_trap = 1;
        got_mcause = code;
        if (in_hook) {
            hook_traps = 1;
            hook_mcause = code;
        }
        /* Resume after the faulting instruction. The length comes from the
         * encoding, so a 2-byte compressed instruction is not over-skipped.
         * For every exception left the instruction at mepc is readable. */
        if (is_exception) {
            write_csr(0x341, mepc + insn_len(mepc));
        }
    }
}

/* Runs fn in S-mode (to_vs = 0) or VS-mode (to_vs = 1) and comes back here.
 *
 * fn is entered by mret with ra pointing at the ecall below, so fn may end
 * with a plain return; a trap in fn returns through trap_handler instead.
 * Both paths land on label 2 in M-mode, where the M-mode caller's
 * callee-saved registers, sp and the MIE/MPIE pair are restored: fn's frame
 * is abandoned when it traps, which leaves those undefined. Floating-point
 * registers are neither used nor saved.
 *
 * One level only: the saved state below covers a single excursion. A call
 * from inside an S/VS-mode body would overwrite it and the CSR writes would
 * trap there, so it is reported and left alone. */
static void run_in_priv(void (*fn)(void), int to_vs) {
    if (in_excursion) {
        report_check_failure(__FILE__, __LINE__,
                             "run_in_s_mode()/run_in_vs_mode() called inside an S/VS-mode body",
                             NULL, NULL);
        return;
    }
    in_excursion = 1;
    asm volatile (
        "addi sp, sp, -96\n"
        "sd s0, 0(sp)\n"
        "sd s1, 8(sp)\n"
        "sd s2, 16(sp)\n"
        "sd s3, 24(sp)\n"
        "sd s4, 32(sp)\n"
        "sd s5, 40(sp)\n"
        "sd s6, 48(sp)\n"
        "sd s7, 56(sp)\n"
        "sd s8, 64(sp)\n"
        "sd s9, 72(sp)\n"
        "sd s10, 80(sp)\n"
        "sd s11, 88(sp)\n"
        "la t0, excursion_sp\n"
        "sd sp, 0(t0)\n"
        "la t1, 2f\n"
        "la t0, s_mode_return_pc\n"
        "sd t1, 0(t0)\n"
        "csrr t0, mstatus\n"
        "la t1, excursion_mstatus\n"
        "sd t0, 0(t1)\n"
        /* mret copies MPIE into MIE: the lower mode gets the MIE M-mode has. */
        "andi t2, t0, 8\n"
        "slli t2, t2, 4\n"
        "li t1, -129\n"
        "and t0, t0, t1\n"
        "or t0, t0, t2\n"
        "li t1, ~0x1800\n"
        "and t0, t0, t1\n"
        "li t1, 0x800\n"
        "or t0, t0, t1\n"
        "beqz %1, 1f\n"
        "li t1, 1\n"
        "slli t1, t1, 39\n"
        "or t0, t0, t1\n"
        "1:\n"
        "csrw mstatus, t0\n"
        "la ra, 3f\n"
        "csrw mepc, %0\n"
        "mret\n"
        "3:\n"
        "ecall\n"
        "j 3b\n"
        "2:\n"
        "la t0, excursion_mstatus\n"
        "ld t1, 0(t0)\n"
        "csrr t2, mstatus\n"
        "li t0, 0x88\n"
        "not t3, t0\n"
        "and t2, t2, t3\n"
        "and t1, t1, t0\n"
        "or t2, t2, t1\n"
        "csrw mstatus, t2\n"
        "la t0, excursion_sp\n"
        "ld sp, 0(t0)\n"
        "ld s0, 0(sp)\n"
        "ld s1, 8(sp)\n"
        "ld s2, 16(sp)\n"
        "ld s3, 24(sp)\n"
        "ld s4, 32(sp)\n"
        "ld s5, 40(sp)\n"
        "ld s6, 48(sp)\n"
        "ld s7, 56(sp)\n"
        "ld s8, 64(sp)\n"
        "ld s9, 72(sp)\n"
        "ld s10, 80(sp)\n"
        "ld s11, 88(sp)\n"
        "addi sp, sp, 96\n"
        :
        : "r"(fn), "r"(to_vs)
        : "t0", "t1", "t2", "t3", "t4", "t5", "t6",
          "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7", "ra", "memory"
    );
    in_excursion = 0;
}

int run_in_s_mode(void (*fn)(void)) {
    run_in_priv(fn, 0);
    return excursion_trap;
}

int run_in_vs_mode(void (*fn)(void)) {
    run_in_priv(fn, 1);
    return excursion_trap;
}

/* MPT tables of mpt_setup(): one root, one L2 and one leaf page */

__attribute__((aligned(4096))) volatile uint64_t mpt_root[512];
__attribute__((aligned(4096))) volatile uint64_t mpt_l2[512];
__attribute__((aligned(4096))) volatile uint64_t mpt_leaf[512];

static inline uint64_t mpte_nonleaf(uint64_t next_pa) {
    return MPTE_V | ((next_pa >> 12) << 10);
}

uint64_t mpte_leaf(uint8_t xwr) {
    uint64_t val = MPTE_V | MPTE_L;
    for (int pi = 0; pi < 16; pi++) {
        val |= ((uint64_t)(xwr & 0x7) << (8 + pi * 3));
    }
    return val;
}

void mpt_setup(uint8_t code_xwr, uint8_t test_xwr, uint8_t nox_xwr) {
    for (int i = 0; i < 512; i++) {
        mpt_root[i] = 0;
        mpt_l2[i] = 0;
        mpt_leaf[i] = 0;
    }
    mpt_root[0] = mpte_nonleaf((uint64_t)mpt_l2);
    for (int i = 0; i < 512; i++) {
        mpt_l2[i] = mpte_nonleaf((uint64_t)mpt_leaf);
    }
    for (int i = 0; i < 512; i++) {
        mpt_leaf[i] = mpte_leaf(XWR_RWX);
    }
    mpt_leaf[0] = mpte_leaf(code_xwr);
    mpt_leaf[16] = mpte_leaf(test_xwr);
    mpt_leaf[32] = mpte_leaf(nox_xwr);
    uint64_t mmpt_val = ((uint64_t)1 << 60) | ((uint64_t)1 << 52)
                      | (((uint64_t)mpt_root >> 12) & 0xFFFFFFFFFFFULL);
    write_csr(CSR_MMPT, mmpt_val);
}

void mpt_teardown(void) {
    write_csr(CSR_MMPT, 0);
}

/* Case execution */

static void run_test_case(const test_case_t *tc) {
    const test_module_t *mod = tc->mod;

    total_tests++;
    current_case = tc;
    failure_reported = 0;
    case_failed = 0;
    got_trap = 0;
    got_mcause = 0;
    excursion_traps = 0;
    hook_traps = 0;
    m_traps = 0;

    /* Module hooks are the environment every case of the module runs in,
     * case hooks add what one case needs on top: module setup, case setup,
     * body, case teardown, module teardown. A failed check in a setup leaves
     * the body without its premise; the teardowns run regardless.
     * Hooks run in M-mode: a trap inside one is a fault of the hook and is
     * reported on its own, the verdict below is about the body only. */
    in_hook = 1;
    if (mod->setup) {
        mod->setup();
    }
    if (!case_failed && tc->setup) {
        tc->setup();
    }
    in_hook = 0;
    int setup_trapped = hook_traps;
    uint64_t setup_trap_mcause = hook_mcause;
    got_trap = 0;
    got_mcause = 0;

    if (!case_failed) {
        if (tc->run_mode == TEST_MODE_VS) {
            defer_report = 1;
            run_in_vs_mode(tc->fn);
            defer_report = 0;
        } else if (tc->run_mode == TEST_MODE_S) {
            defer_report = 1;
            run_in_s_mode(tc->fn);
            defer_report = 0;
        } else {
            tc->fn();
        }
        print_deferred_failure();
    }

    if (setup_trapped) {
        failure_line("trap in a setup hook");
        print_mcause(setup_trap_mcause);
    }

    int verdict_ok = 1;
    if (tc->expected_trap == NO_TRAP) {
        if (got_trap) {
            verdict_ok = 0;
            failure_line("unexpected trap occurred");
            print_mcause(got_mcause);
        }
    } else if (!got_trap) {
        verdict_ok = 0;
        failure_line("expected trap but none occurred");
    } else if (got_mcause != tc->expected_trap) {
        verdict_ok = 0;
        failure_line("trap mcause mismatch");
        puts("       got ");
        putdec(got_mcause);
        puts(" want ");
        putdec(tc->expected_trap);
        putc('\n');
    } else if (excursion_traps > 1) {
        /* The verdict compares the last trap only; an earlier trapping
         * excursion would hide behind it. */
        verdict_ok = 0;
        failure_line("more than one S/VS excursion trapped");
        puts("       count ");
        putdec(excursion_traps);
        putc('\n');
    }

    hook_traps = 0;
    in_hook = 1;
    if (tc->teardown) {
        tc->teardown();
    }
    if (mod->teardown) {
        mod->teardown();
    }
    in_hook = 0;
    if (hook_traps) {
        failure_line("trap in a teardown hook");
        print_mcause(hook_mcause);
    }

    /* One case counts once, whatever the number of failed checks. */
    if (verdict_ok && !case_failed && !setup_trapped && !hook_traps) {
        puts("[PASS] ");
        puts(tc->name);
        putc('\n');
        passed_tests++;
    } else {
        failed_tests++;
    }
    current_case = NULL;
}

/* Registry */

static const test_module_t *modules[MAX_MODULES];
static const test_case_t *cases[MAX_MODULES][MAX_CASES_PER_MODULE];
static size_t num_modules;
static size_t num_cases[MAX_MODULES];
static int registry_errors;

static void registry_error(const char *msg, const test_case_t *tc) {
    puts("[REGISTRY] ");
    puts(msg);
    puts(": ");
    puts(tc->name);
    puts("\n       at ");
    puts(tc->file);
    putc(':');
    putdec(tc->line);
    putc('\n');
    registry_errors++;
}

static void register_case(const test_case_t *tc) {
    /* Modules come up in the order their first case appears, which is the
     * link order of the files. */
    size_t m = 0;
    while (m < num_modules && modules[m] != tc->mod) {
        m++;
    }
    if (m == num_modules) {
        if (num_modules == MAX_MODULES) {
            registry_error("more modules than the registry holds", tc);
            return;
        }
        modules[num_modules++] = tc->mod;
    }
    if (num_cases[m] == MAX_CASES_PER_MODULE) {
        registry_error("more cases in the module than the registry holds", tc);
        return;
    }
    /* Cases run in source order. The compiler does not emit the registry
     * entries in definition order (GCC at -O2 emits the file-scope variables
     * of one file last-defined first), so the source line is the key. */
    size_t k = num_cases[m];
    while (k > 0 && cases[m][k - 1]->line > tc->line) {
        cases[m][k] = cases[m][k - 1];
        k--;
    }
    if (k > 0 && cases[m][k - 1]->line == tc->line) {
        registry_error("two cases start on the same source line", tc);
    }
    cases[m][k] = tc;
    num_cases[m]++;
}

static void print_summary(void) {
    puts("\n========== Summary ==========\n");
    puts("Total:  ");
    putdec(total_tests);
    puts("\n");
    puts("Passed: ");
    putdec(passed_tests);
    puts("\n");
    puts("Failed: ");
    putdec(failed_tests);
    puts("\n");
    if (registry_errors) {
        puts("Registry errors: ");
        putdec(registry_errors);
        putc('\n');
    }
    if (failed_tests == 0 && registry_errors == 0) puts("ALL TESTS PASSED\n");
    else puts("SOME TESTS FAILED\n");
    puts("=============================\n");
}

int test_main(void) {
    size_t num_entries = (size_t)(_test_registry_end - _test_registry_start);

    puts("\n============================================================\n");
    puts("            Starting Smmtt Extension Test Suite\n");
    puts("============================================================\n");

    if (num_entries == 0) {
        puts("[REGISTRY] no test case is registered\n");
        failed_tests++;
    }
    for (size_t i = 0; i < num_entries; i++) {
        register_case(_test_registry_start[i]);
    }

    for (size_t m = 0; m < num_modules; m++) {
        const test_module_t *mod = modules[m];

        puts("\n------------------------------------------------------------\n");
        puts("[MODULE] ");
        puts(mod->name);
        puts(" - ");
        puts(mod->description);
        puts("\n");
        puts("------------------------------------------------------------\n");

        for (size_t c = 0; c < num_cases[m]; c++) {
            run_test_case(cases[m][c]);
        }
    }

    print_summary();
    return (failed_tests != 0 || registry_errors != 0) ? 1 : 0;
}
