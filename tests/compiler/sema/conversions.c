/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* Integer promotions and the usual arithmetic conversions for 8/16/32-bit types. */
_Static_assert((char)200 < 0, "char is signed");
_Static_assert((unsigned char)200 > 0, "unsigned char");
_Static_assert((unsigned char)255 + 1 == 256, "unsigned char promotes to int");
_Static_assert((unsigned short)65535 + 1 == 65536, "unsigned short promotes to int");
_Static_assert(sizeof((char)1 + (char)1) == 4, "char + char is int");
_Static_assert(sizeof(-(short)1) == 4, "unary minus promotes");
_Static_assert(-1 < 0u == 0, "int converts to unsigned");
_Static_assert(-1L + 0u > 0, "long + unsigned int is unsigned long");
_Static_assert(-1L < 1u == 0, "long and unsigned compare as unsigned long");
_Static_assert(-1 < 1L, "int and long compare as long");
_Static_assert((unsigned short)1 - 2 < 0, "unsigned short minus int is int");
_Static_assert(4294967295 == -1, "a decimal constant above INT_MAX is unsigned long");
_Static_assert(0xFFFFFFFF > 0 && 0x7FFFFFFF > 0, "hex constants");
_Static_assert(2147483647 + 0 > 0, "INT_MAX");
_Static_assert(0u - 1 == 4294967295u, "unsigned wraps");
_Static_assert(-7 / 2 == -3 && -7 % 2 == -1, "division truncates");
_Static_assert(7u / 2u == 3u && (0u - 8) / 2 == 2147483644u, "unsigned division");
_Static_assert(-8 >> 1 == -4, "signed right shift is arithmetic");
_Static_assert(0x80000000u >> 31 == 1, "unsigned right shift");
_Static_assert((1 << 31) < 0, "shift into the sign bit");
_Static_assert(sizeof(1 ? (char)1 : (short)1) == 4, "conditional converts");
_Static_assert(sizeof(1 ? 1 : 1u) == 4 && (1 ? -1 : 0u) > 0, "conditional is unsigned");
_Static_assert((_Bool)256 == 1 && (_Bool)0 == 0, "conversion to _Bool");
_Static_assert((signed char)-1 == -1 && (unsigned short)-1 == 65535, "truncation");
_Static_assert('\xff' == -1 && 'A' == 65 && sizeof('A') == 4, "char constants are int");
_Static_assert(sizeof "abc" == 4 && sizeof("ab" "cd") == 5, "string literal sizes");
_Static_assert(!0 == 1 && !5 == 0 && ~0 == -1, "logical and bitwise not");
_Static_assert((3 && 0) == 0 && (0 || 2) == 1, "logical operators");
_Static_assert((5 & 3) == 1 && (5 | 3) == 7 && (5 ^ 3) == 6, "bitwise operators");
_Static_assert(10 - 3 * 2 + 8 / 4 == 6, "precedence");
_Static_assert(sizeof(int[4]) / sizeof(int) == 4, "sizeof divides");
enum color { RED, GREEN = 5, BLUE, LAST = BLUE * 2 };
_Static_assert(RED == 0 && GREEN == 5 && BLUE == 6 && LAST == 12, "enumerators");
_Static_assert(sizeof(enum color) == 4 && sizeof(RED) == 4, "enum is int");

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
