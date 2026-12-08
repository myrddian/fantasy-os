/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>

/* Calls XGrow and XDrop, which XLIB exports, through their shims, in this task, and exits with
 * XGrow's result. Their mallocs and frees run on XLIB's heap (spec/abi/kernel-v2.md#page-runs). */

int XGrow(void);
void XDrop(void);

int main(void)
{
    int code = XGrow();

    XDrop();
    return code;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
