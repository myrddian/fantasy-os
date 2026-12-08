/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* Program start (spec/abi/c-calling-v1.md#startup). The code at address 0 is `CALL _start`
 * then HALT, so _start's result becomes the halt TOS. The code generator supplies three
 * routines that the language cannot express:
 *   __cc_toplevel  the files' top-level statements in order. Empty for C. HolyC32 generates it.
 *   __cc_main      main(0, NULL) and its result, or 0 when the program has no main.
 *   __cc_halt      HALT with the argument as TOS. */
extern char __bss_start[];
extern char __bss_end[];
extern char __heap_start[];

void __cc_toplevel(void);
int __cc_main(void);
void __cc_halt(unsigned status);

/* The heap ends below the pair heap of the v2 layout, or for a v4 image at the reset DS_LIMIT,
 * T - 2 MiB, which RDCTX 2 reads (spec/isa/native-v4.md#memory-layout). */
#if __CONS32_ISA__ >= 4
#define HEAP_END ((void *)__builtin_rdctx(2))
#else
#define HEAP_END ((void *)0x00C00000)
#endif

int _start(void)
{
    memset(__bss_start, 0, (size_t)(__bss_end - __bss_start));
    cons32_heap_init(__heap_start, HEAP_END);
    cons32_console_init();
    __cc_toplevel();
    return __cc_main();
}

void abort(void)
{
    __cc_halt(0xDEADBEEFu);
}

void exit(int status)
{
    __cc_halt((unsigned)status);
}

int abs(int x)
{
    return x < 0 ? -x : x;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
