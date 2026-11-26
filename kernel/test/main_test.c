#include "test.h"

#include "cons32.h"

/* The test kernel's KernelMain: it runs every unit test, prints PASS or FAIL with the test's name
 * and halts with TOS 600D when all passed, BAD otherwise. */

#define ALL_PASSED 0x600Du
#define SOME_FAILED 0xBADu

typedef struct KTest {
    const char *name;
    bool (*run)(void);
} KTest;

static const KTest tests[] = {
    { "pages_lowest_run", &test_pages_lowest_run },
    { "pages_exhaustion", &test_pages_exhaustion },
    { "pages_free_realloc", &test_pages_free_realloc },
    { "pages_free_middle", &test_pages_free_middle },
    { "sym_info_count", &test_sym_info_count },
    { "sym_shim_jumps", &test_sym_shim_jumps },
    { "sym_export_duplicate", &test_sym_export_duplicate },
    { "sym_withdraw", &test_sym_withdraw },
    { "sym_reexport", &test_sym_reexport },
    { "sym_invalid", &test_sym_invalid },
    { "sym_name", &test_sym_name },
};

void KernelMain(void)
{
    uint32_t count = sizeof tests / sizeof tests[0];
    uint32_t failed = 0;
    uint32_t i;

    for (i = 0; i < count; i++) {
        bool ok = tests[i].run();

        Print("%s %s\n", ok ? "PASS" : "FAIL", tests[i].name);
        if (!ok) {
            failed++;
        }
    }
    kernel_halt(failed == 0 ? ALL_PASSED : SOME_FAILED);
}
