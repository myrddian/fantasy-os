#ifndef CONS32_CPU_TEST_H
#define CONS32_CPU_TEST_H

#include "components.h"

/* Component checks must run in release builds too. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

void test_alu_v1(void);
void test_decode_v1(void);
void test_memory_endpoint(void);
void test_sequencer(void);

#endif
