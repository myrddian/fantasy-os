/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_IMAGE_PADS_H
#define CONS32_COMPILER_IMAGE_PADS_H

#include "emit.h"

/* Where the pads of the aligned label runs go (Symbol.align): for each, just after the nearest
 * earlier JMP, JMPI, RET, IRET or HALT, where no path runs it, or before the run when there is none
 * near. Sets site[i], for count + 1 entries, to 1 + the parity of the instructions between a pad
 * that goes before entry i and its run, which sizes the pad, or to 0. Returns the number of pads. */
int image_pad_sites(const Image *im, char *site);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
