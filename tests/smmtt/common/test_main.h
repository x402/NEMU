#ifndef __TEST_MAIN_H__
#define __TEST_MAIN_H__

#include <stdint.h>
#include <stddef.h>
#include "csr_defs.h"

/* Set when a check of the running case fails; cleared when the next case
 * starts. */
extern volatile int case_failed;

/* Optional hook invoked at trap entry with the mcause code (for example to
 * claim xtopei from an interrupt handler before mret re-enables MIE).
 * NULL = no hook. Volatile: the handler reads it while test code installs
 * it, and the store must not move behind the CSR write that lets the
 * interrupt fire. */
extern void (* volatile test_trap_hook)(uint64_t mcause);

/* Runs fn in S-mode or VS-mode and returns once control is back in M-mode.
 * fn may end with a plain return, with the S ecall, or with a trap; the
 * M-mode caller's registers and mstatus.MIE/MPIE are restored either way.
 * The return value is 0 for a clean return and otherwise the mcause code of
 * the trap that ended the excursion. */
int run_in_s_mode(void (*fn)(void));
int run_in_vs_mode(void (*fn)(void));

void report_check_failure(const char *file, int line, const char *expr,
                          const uint64_t *got, const uint64_t *want);
void putc(char c);
void puts(const char *s);
void puthex(uint64_t v);
void putdec(uint64_t v);

/* Records the failure and leaves the test function or hook. Usable in M-,
 * S- and VS-mode bodies and in every hook. */
#define ASSERT(cond) do { if (!(cond)) { \
    report_check_failure(__FILE__, __LINE__, #cond, NULL, NULL); \
    return; \
} } while (0)

/* ASSERT for two values; the report shows both of them. */
#define ASSERT_EQ(got, want) do { \
    uint64_t _got = (uint64_t)(got), _want = (uint64_t)(want); \
    if (_got != _want) { \
        report_check_failure(__FILE__, __LINE__, #got " == " #want, &_got, &_want); \
        return; \
    } \
} while (0)

void mpt_setup(uint8_t code_xwr, uint8_t test_xwr, uint8_t nox_xwr);
void mpt_teardown(void);
/* Leaf MPTE with xwr in each of its 16 page slots: the page index selects
 * the slot from pa[15:12], so a single-slot entry would leave every other
 * 4 KiB page of the leaf without permission. */
uint64_t mpte_leaf(uint8_t xwr);

extern volatile uint64_t mpt_root[];
extern volatile uint64_t mpt_l2[];
extern volatile uint64_t mpt_leaf[];

/* Test registry
 *
 * A test file has three parts. The helpers come first, then TEST_MODULE
 * declares the module together with the hooks every case of the module runs,
 * then one TEST per case defines the case function and registers it.
 *
 * Per case the harness runs module setup, case setup, the case body, case
 * teardown, module teardown. The module hooks carry the environment the
 * cases share (page tables, saved CSRs), the case hooks only what is
 * specific to one case.
 */

typedef enum {
    TEST_MODE_M = 0,
    TEST_MODE_S = 1,
    TEST_MODE_VS = 2,
} test_priv_mode_t;

typedef struct {
    const char *name;             /* Module id, e.g. "mmpt" */
    const char *description;
    void (*setup)(void);
    void (*teardown)(void);
} test_module_t;

typedef struct {
    const test_module_t *mod;
    const char *name;             /* "<module>.<num> <description>" */
    void (*fn)(void);
    test_priv_mode_t run_mode;
    int expected_trap;            /* mcause code, NO_TRAP when none may occur */
    void (*setup)(void);
    void (*teardown)(void);
    const char *file;
    int line;
} test_case_t;

#define NO_TRAP 0

/* Declares a module. Optional designated fields: .setup, .teardown.
 * The parameter names must differ from the member names: the arguments are
 * substituted in the whole initializer, so a parameter named setup would
 * turn the designator .setup into garbage as well. */
#define TEST_MODULE(module, desc, ...) \
    const test_module_t module##_module = { \
        .name = #module, \
        .description = desc, \
        __VA_ARGS__ \
    };

/* Defines one case function and registers it with its module; the function
 * body follows the invocation. The generated function is
 * test_<module>_<num>, the printed name "<module>.<num> <description>".
 * Cases run in source order, the number itself is only a label. Optional
 * designated fields: .setup, .teardown. */
#define TEST(module, num, mode, trap, desc, ...) \
    extern const test_module_t module##_module; \
    static void test_##module##_##num(void); \
    static const test_case_t module##_case_##num = { \
        .mod = &module##_module, \
        .name = #module "." #num " " desc, \
        .fn = test_##module##_##num, \
        .run_mode = TEST_MODE_##mode, \
        .expected_trap = trap, \
        .file = __FILE__, \
        .line = __LINE__, \
        __VA_ARGS__ \
    }; \
    static const test_case_t * const module##_case_ptr_##num \
    __attribute__((used, section(".test_registry"))) = &module##_case_##num; \
    static void test_##module##_##num(void)

/* Returns 0 when every case passed and the registry is sound. */
int test_main(void);

#endif // __TEST_MAIN_H__
