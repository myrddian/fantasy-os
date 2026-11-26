#ifndef CONS32_KERNEL_TEST_H
#define CONS32_KERNEL_TEST_H

/* The test kernel's unit tests. Each returns true when it passes and leaves the kernel as it
 * found it, so the tests can run in any order. */

#include "../kernel.h"

bool test_pages_lowest_run(void);
bool test_pages_exhaustion(void);
bool test_pages_free_realloc(void);
bool test_pages_free_middle(void);

bool test_sym_shim_jumps(void);
bool test_sym_export_duplicate(void);
bool test_sym_withdraw(void);
bool test_sym_reexport(void);
bool test_sym_invalid(void);
bool test_sym_name(void);
bool test_sym_info_count(void);

#endif
