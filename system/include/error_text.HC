/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// What a kernel error code means, as the shell and the tools word it in their error lines
// (spec/abi/kernel-v1.md#shell). It is included by each program that prints them, so it is static
// and no program exports it.
#ifndef ERROR_TEXT_HC
#define ERROR_TEXT_HC

#include <kernel.h>

static U8 *ErrorText(I32 code)
{
    switch (code) {
    case KERR_NOT_FOUND:
        return "not found";
    case KERR_EXISTS:
        return "already exists";
    case KERR_NO_SPACE:
        return "no space left";
    case KERR_INVALID:
        return "not valid here";
    case KERR_IO:
        return "disk error";
    case KERR_BUSY:
        return "busy";
    case KERR_TOO_MANY:
        return "too many tasks";
    case KERR_CORRUPT:
        return "corrupt data";
    case KERR_NOT_PROGRAM:
        return "not a program";
    case KERR_UNRESOLVED:
        return "it needs a symbol nobody exports";
    }
    return "unexpected error";
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
