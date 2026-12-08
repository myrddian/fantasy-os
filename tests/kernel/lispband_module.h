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
