/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// A HolyC32 program of top-level statements, so __cc_entry returns 0 (spec/abi/elf-v1.md#entry).
// Print reaches the kernel's console export through its shim.
"HELLO from HolyC32\n";

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
