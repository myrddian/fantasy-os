#ifndef CONS32_KERNEL_H
#define CONS32_KERNEL_H

/* The CONS-32 kernel interface for programs (spec/abi/kernel-v1.md). Plain C, so C and HolyC32
 * programs can both include it. Every call reaches the kernel through its shim in the symbol
 * table. The runtime functions (string.h, stdlib.h and the console calls of cons32.h) are kernel
 * exports too and keep their own headers. */

#include <stdint.h>

/* A kernel call that fails returns one of these negative codes. */
#define KERR_NOT_FOUND -1
#define KERR_EXISTS -2
#define KERR_NO_SPACE -3
#define KERR_INVALID -4
#define KERR_IO -5
#define KERR_BUSY -6
#define KERR_TOO_MANY -7
#define KERR_CORRUPT -8
#define KERR_NOT_PROGRAM -9
#define KERR_UNRESOLVED -10

/* TODO(kernel-v1): the task, time, file, directory, input and symbol calls are declared here as
 * each one is exported. */

#endif
