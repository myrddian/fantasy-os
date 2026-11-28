#ifndef CONS32_COMPILER_ISA_H
#define CONS32_COMPILER_ISA_H

#include <stdint.h>

/* C32N carries the major in byte 4 and the profile in byte 5. */
#define CONS32_ISA_V5_1 0x105

int isa_context_code_valid(int isa, int is_read, uint32_t code);
const char *isa_context_code_range(int isa, int is_read);

#endif
