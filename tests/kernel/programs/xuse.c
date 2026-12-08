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
