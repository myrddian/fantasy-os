#ifndef CONS32_TESTS_ELF_TEXT_CHECK_H
#define CONS32_TESTS_ELF_TEXT_CHECK_H

#include "reference.h"

/* main.c: reports the first difference and exits 1. */
void fail(const char *what, uint32_t size, uint32_t offset);
/* main.c: scans with both decoders, fails on a difference and returns the verdict. With full it
 * also compares the decoding of every offset and, after an acceptance, the starts. */
int compare(const uint8_t *bytes, uint32_t size, int full);

/* cases.c */
void expect(const uint8_t *bytes, uint32_t size, int accepted, const char *what);
void check_every_opcode(void);
void check_relocation_offsets(void);
void check_branches(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
