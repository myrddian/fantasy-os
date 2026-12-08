/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"
#include "kernel-version.h"

#define KERNEL_RELEASE "0.1.0"

const char *KernelRelease(void)
{
    return KERNEL_RELEASE "+" CONS32_BUILD_NUMBER;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
