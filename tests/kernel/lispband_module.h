/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LISPBAND_MODULE_H
#define CONS32_TEST_LISPBAND_MODULE_H

#include "band.h"

enum BandFixtureShape { BAND_FIXTURE_STUB, BAND_FIXTURE_CAPTURE, BAND_FIXTURE_LITERAL };

LispModule *lispband_install(LispWorld *, const char *, uint32_t, uint32_t,
                            enum BandFixtureShape);
bool lispband_damage_relocation(BandBuffer *);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
